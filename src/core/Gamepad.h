#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

class QFileSystemWatcher;
class QTimer;

enum class GamepadAction {
    Up,
    Down,
    Left,
    Right,
    Accept,
    Back,
    Favorite,
    PreviousTab,
    NextTab
};

// Turns the raw events of one controller into actions. Kept apart from the
// device handling so it can be tested without a controller.
class GamepadDecoder
{
public:
    // Index in the list is the number the kernel uses in its events; the value
    // is the BTN_* or ABS_* code behind it.
    GamepadDecoder(const QList<int> &buttonCodes, const QList<int> &axisCodes);

    // Mice, keyboards and motion sensors can show up as joysticks too.
    bool isGamepad() const;

    struct Change
    {
        GamepadAction action;
        bool pressed;
    };
    QList<Change> button(int number, bool pressed);
    QList<Change> axis(int number, int value);

private:
    QList<int> m_buttonCodes;
    QList<int> m_axisCodes;
    // -1, 0 or 1 for each axis that can point in a direction.
    QHash<int, int> m_axisDirection;
};

// Reads controllers through the kernel's joystick interface, so big-picture mode
// needs no extra library. Devices are only open while it is started.
class Gamepad : public QObject
{
    Q_OBJECT

public:
    // The directory is only ever different in tests.
    explicit Gamepad(QObject *parent = nullptr,
                     const QString &directory = QStringLiteral("/dev/input"));
    ~Gamepad() override;

    void start();
    void stop();
    bool isConnected() const { return !m_devices.isEmpty(); }

signals:
    // Directions repeat while they are held.
    void action(GamepadAction action);
    void connectedChanged(bool connected);

private:
    struct Device;

    void rescan();
    void open(const QString &path);
    void close(const QString &path);
    void read(const QString &path);
    void handle(const GamepadDecoder::Change &change);

    QString m_directory;
    QHash<QString, Device *> m_devices;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_rescanTimer = nullptr;
    QTimer *m_repeatTimer = nullptr;
    GamepadAction m_repeating = GamepadAction::Up;
};
