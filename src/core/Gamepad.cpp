#include "Gamepad.h"

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QSocketNotifier>
#include <QTimer>

#include <cerrno>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/joystick.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

constexpr int kRepeatDelayMs = 420;
constexpr int kRepeatIntervalMs = 130;
// Two thresholds keep a stick resting near one of them from flickering.
constexpr int kPressThreshold = 18000;
constexpr int kReleaseThreshold = 11000;

bool isDirection(GamepadAction action)
{
    return action == GamepadAction::Up || action == GamepadAction::Down
        || action == GamepadAction::Left || action == GamepadAction::Right;
}

bool actionForButton(int code, GamepadAction *action)
{
    switch (code) {
    case BTN_SOUTH: *action = GamepadAction::Accept; return true;
    case BTN_EAST: *action = GamepadAction::Back; return true;
    // Drivers disagree on which of these two is on the left, so both do the
    // same thing.
    case BTN_NORTH:
    case BTN_WEST: *action = GamepadAction::Favorite; return true;
    case BTN_TL: *action = GamepadAction::PreviousTab; return true;
    case BTN_TR: *action = GamepadAction::NextTab; return true;
    case BTN_DPAD_UP: *action = GamepadAction::Up; return true;
    case BTN_DPAD_DOWN: *action = GamepadAction::Down; return true;
    case BTN_DPAD_LEFT: *action = GamepadAction::Left; return true;
    case BTN_DPAD_RIGHT: *action = GamepadAction::Right; return true;
    default: return false;
    }
}

} // namespace

GamepadDecoder::GamepadDecoder(const QList<int> &buttonCodes, const QList<int> &axisCodes)
    : m_buttonCodes(buttonCodes)
    , m_axisCodes(axisCodes)
{
}

bool GamepadDecoder::isGamepad() const
{
    return m_buttonCodes.contains(BTN_SOUTH);
}

QList<GamepadDecoder::Change> GamepadDecoder::button(int number, bool pressed)
{
    GamepadAction action;
    if (number < 0 || number >= m_buttonCodes.size() || !actionForButton(m_buttonCodes.at(number), &action))
        return {};
    return {{action, pressed}};
}

QList<GamepadDecoder::Change> GamepadDecoder::axis(int number, int value)
{
    if (number < 0 || number >= m_axisCodes.size())
        return {};
    const int code = m_axisCodes.at(number);
    const bool horizontal = code == ABS_X || code == ABS_HAT0X;
    if (!horizontal && code != ABS_Y && code != ABS_HAT0Y)
        return {};

    const int previous = m_axisDirection.value(code, 0);
    int direction = value < 0 ? -1 : 1;
    const int threshold = direction == previous ? kReleaseThreshold : kPressThreshold;
    if (qAbs(value) < threshold)
        direction = 0;
    if (direction == previous)
        return {};
    m_axisDirection.insert(code, direction);

    const auto actionFor = [horizontal](int side) {
        if (horizontal)
            return side < 0 ? GamepadAction::Left : GamepadAction::Right;
        return side < 0 ? GamepadAction::Up : GamepadAction::Down;
    };
    QList<Change> changes;
    if (previous != 0)
        changes.append({actionFor(previous), false});
    if (direction != 0)
        changes.append({actionFor(direction), true});
    return changes;
}

struct Gamepad::Device
{
    int descriptor = -1;
    QSocketNotifier *notifier = nullptr;
    GamepadDecoder decoder{{}, {}};
};

Gamepad::Gamepad(QObject *parent, const QString &directory)
    : QObject(parent)
    , m_directory(directory)
{
    m_repeatTimer = new QTimer(this);
    connect(m_repeatTimer, &QTimer::timeout, this, [this] {
        m_repeatTimer->setInterval(kRepeatIntervalMs);
        emit action(m_repeating);
    });
    // udev grants access a moment after the device appears, so a plug-in event
    // is followed up instead of tried once.
    m_rescanTimer = new QTimer(this);
    m_rescanTimer->setSingleShot(true);
    m_rescanTimer->setInterval(600);
    connect(m_rescanTimer, &QTimer::timeout, this, &Gamepad::rescan);
}

Gamepad::~Gamepad()
{
    stop();
}

void Gamepad::start()
{
    if (m_watcher)
        return;
    m_watcher = new QFileSystemWatcher(this);
    m_watcher->addPath(m_directory);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, m_rescanTimer,
            QOverload<>::of(&QTimer::start));
    rescan();
}

void Gamepad::stop()
{
    delete m_watcher;
    m_watcher = nullptr;
    m_rescanTimer->stop();
    m_repeatTimer->stop();
    const QStringList paths = m_devices.keys();
    for (const QString &path : paths)
        close(path);
}

void Gamepad::rescan()
{
    const QDir directory(m_directory);
    const QStringList names = directory.entryList({QStringLiteral("js*")}, QDir::System | QDir::Files);
    for (const QString &name : names) {
        const QString path = directory.filePath(name);
        if (!m_devices.contains(path))
            open(path);
    }
}

void Gamepad::open(const QString &path)
{
    const int descriptor = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (descriptor < 0)
        return;

    __u8 buttonCount = 0;
    __u8 axisCount = 0;
    __u16 buttonMap[KEY_MAX - BTN_MISC + 1] = {};
    __u8 axisMap[ABS_CNT] = {};
    if (ioctl(descriptor, JSIOCGBUTTONS, &buttonCount) < 0 || ioctl(descriptor, JSIOCGAXES, &axisCount) < 0
        || ioctl(descriptor, JSIOCGBTNMAP, buttonMap) < 0 || ioctl(descriptor, JSIOCGAXMAP, axisMap) < 0) {
        ::close(descriptor);
        return;
    }
    QList<int> buttons;
    for (int index = 0; index < buttonCount; ++index)
        buttons.append(buttonMap[index]);
    QList<int> axes;
    for (int index = 0; index < axisCount && index < ABS_CNT; ++index)
        axes.append(axisMap[index]);

    const GamepadDecoder decoder(buttons, axes);
    if (!decoder.isGamepad()) {
        ::close(descriptor);
        return;
    }

    auto *device = new Device;
    device->descriptor = descriptor;
    device->decoder = decoder;
    device->notifier = new QSocketNotifier(descriptor, QSocketNotifier::Read, this);
    connect(device->notifier, &QSocketNotifier::activated, this, [this, path] { read(path); });
    m_devices.insert(path, device);
    if (m_devices.size() == 1)
        emit connectedChanged(true);
}

void Gamepad::close(const QString &path)
{
    Device *device = m_devices.take(path);
    if (!device)
        return;
    device->notifier->setEnabled(false);
    // This can run from the notifier's own signal.
    device->notifier->deleteLater();
    ::close(device->descriptor);
    delete device;
    // Nobody will report the release of a direction held during an unplug.
    m_repeatTimer->stop();
    if (m_devices.isEmpty())
        emit connectedChanged(false);
}

void Gamepad::read(const QString &path)
{
    QList<GamepadDecoder::Change> changes;
    Device *device = m_devices.value(path);
    if (!device)
        return;
    js_event event;
    while (true) {
        const ssize_t size = ::read(device->descriptor, &event, sizeof(event));
        if (size != static_cast<ssize_t>(sizeof(event))) {
            const bool drained = size < 0 && (errno == EAGAIN || errno == EINTR);
            if (!drained)
                close(path);
            break;
        }
        // The kernel first replays the current state, which nobody pressed just
        // now. It still goes through the decoder so releases match up.
        const bool initial = event.type & JS_EVENT_INIT;
        const int type = event.type & ~JS_EVENT_INIT;
        QList<GamepadDecoder::Change> decoded;
        if (type == JS_EVENT_BUTTON)
            decoded = device->decoder.button(event.number, event.value != 0);
        else if (type == JS_EVENT_AXIS)
            decoded = device->decoder.axis(event.number, event.value);
        if (!initial)
            changes.append(decoded);
    }
    // Handled last: an action may stop this object and close the device.
    for (const GamepadDecoder::Change &change : changes)
        handle(change);
}

void Gamepad::handle(const GamepadDecoder::Change &change)
{
    if (!change.pressed) {
        if (isDirection(change.action) && change.action == m_repeating)
            m_repeatTimer->stop();
        return;
    }
    if (isDirection(change.action)) {
        m_repeating = change.action;
        m_repeatTimer->start(kRepeatDelayMs);
    }
    emit action(change.action);
}
