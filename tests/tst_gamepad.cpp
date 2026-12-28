#include "Gamepad.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <linux/input.h>
#include <linux/joystick.h>

#include <cstdarg>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

// The tests feed joystick events through a pipe, which cannot answer the
// questions the reader asks a device first. This stands in for that part only.
extern "C" int ioctl(int descriptor, unsigned long request, ...) noexcept
{
    va_list arguments;
    va_start(arguments, request);
    void *target = va_arg(arguments, void *);
    va_end(arguments);
    switch (request) {
    case JSIOCGBUTTONS: *static_cast<__u8 *>(target) = 2; return 0;
    case JSIOCGAXES: *static_cast<__u8 *>(target) = 2; return 0;
    case JSIOCGBTNMAP: {
        const __u16 map[] = {BTN_SOUTH, BTN_EAST};
        std::memcpy(target, map, sizeof(map));
        return 0;
    }
    case JSIOCGAXMAP: {
        const __u8 map[] = {ABS_X, ABS_Y};
        std::memcpy(target, map, sizeof(map));
        return 0;
    }
    default: return static_cast<int>(syscall(SYS_ioctl, descriptor, request, target));
    }
}

class GamepadTest : public QObject
{
    Q_OBJECT

private slots:
    void ignoresDevicesWithoutGamepadButtons()
    {
        QVERIFY(!GamepadDecoder({BTN_LEFT, BTN_RIGHT}, {ABS_X, ABS_Y}).isGamepad());
        QVERIFY(!GamepadDecoder({}, {ABS_X, ABS_Y, ABS_Z}).isGamepad());
        QVERIFY(GamepadDecoder({BTN_SOUTH, BTN_EAST}, {}).isGamepad());
    }

    void mapsButtonsByCodeNotByNumber()
    {
        GamepadDecoder decoder({BTN_EAST, BTN_SOUTH, BTN_MODE}, {});
        const auto changes = decoder.button(1, true);
        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes.at(0).action, GamepadAction::Accept);
        QVERIFY(changes.at(0).pressed);
        QCOMPARE(decoder.button(0, false).at(0).action, GamepadAction::Back);
        QVERIFY(decoder.button(2, true).isEmpty());
        QVERIFY(decoder.button(9, true).isEmpty());
    }

    void sticksPressOnceAndRelease()
    {
        GamepadDecoder decoder({BTN_SOUTH}, {ABS_X, ABS_Y, ABS_Z});
        QVERIFY(decoder.axis(0, 9000).isEmpty());
        QCOMPARE(decoder.axis(0, 20000).at(0).action, GamepadAction::Right);
        // Wobbling between the thresholds is neither a release nor a press.
        QVERIFY(decoder.axis(0, 15000).isEmpty());
        QVERIFY(decoder.axis(0, 30000).isEmpty());
        // Straight to the other side releases one direction and presses another.
        const auto flipped = decoder.axis(0, -32767);
        QCOMPARE(flipped.size(), 2);
        QVERIFY(!flipped.at(0).pressed);
        QCOMPARE(flipped.at(1).action, GamepadAction::Left);
        QVERIFY(!decoder.axis(0, 0).at(0).pressed);
        QCOMPARE(decoder.axis(1, -32767).at(0).action, GamepadAction::Up);
        QVERIFY(decoder.axis(2, 32767).isEmpty());
    }

    void readsADevice()
    {
        QTemporaryDir directory;
        Gamepad gamepad(nullptr, directory.path());
        QList<GamepadAction> actions;
        QList<bool> connections;
        connect(&gamepad, &Gamepad::action, this, [&](GamepadAction action) { actions.append(action); });
        connect(&gamepad, &Gamepad::connectedChanged, this, [&](bool on) { connections.append(on); });
        gamepad.start();
        QVERIFY(!gamepad.isConnected());

        // Plugged in while big picture is already open.
        const QByteArray path = QFile::encodeName(directory.filePath(QStringLiteral("js0")));
        QCOMPARE(mkfifo(path.constData(), 0600), 0);
        QTRY_VERIFY_WITH_TIMEOUT(gamepad.isConnected(), 5000);
        const int writer = ::open(path.constData(), O_WRONLY | O_NONBLOCK);
        QVERIFY(writer >= 0);
        const auto send = [writer](int type, int number, int value) {
            js_event event = {};
            event.type = static_cast<__u8>(type);
            event.number = static_cast<__u8>(number);
            event.value = static_cast<__s16>(value);
            return ::write(writer, &event, sizeof(event)) == static_cast<ssize_t>(sizeof(event));
        };

        // The state replayed on opening is not a button press.
        QVERIFY(send(JS_EVENT_BUTTON | JS_EVENT_INIT, 0, 1));
        QVERIFY(send(JS_EVENT_BUTTON, 1, 1));
        QTRY_COMPARE(actions, QList<GamepadAction>({GamepadAction::Back}));

        // A held direction repeats until it is released.
        QVERIFY(send(JS_EVENT_AXIS, 0, 32767));
        QTRY_VERIFY_WITH_TIMEOUT(actions.count(GamepadAction::Right) >= 3, 5000);
        QVERIFY(send(JS_EVENT_AXIS, 0, 0));
        QTest::qWait(100);
        const int count = int(actions.size());
        QTest::qWait(400);
        QCOMPARE(int(actions.size()), count);

        ::close(writer);
        QTRY_VERIFY(!gamepad.isConnected());
        QCOMPARE(connections, QList<bool>({true, false}));
    }
};

QTEST_GUILESS_MAIN(GamepadTest)
#include "tst_gamepad.moc"
