#pragma once

#include <QElapsedTimer>
#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QString>

// Keeps patrons inside the kiosk while it runs, and notices when someone
// uses it (for the session and screensaver timeouts). No shortcut works
// meanwhile but the staff exit keys, and those only ask for the staff PIN.
//
// On Windows it blocks the keys that leave a full-screen program (the
// Windows key, Alt+Tab, Alt+Esc, Ctrl+Esc, Ctrl+Shift+Esc, Alt+F4 and
// Alt+Space), with a keyboard hook on a thread of its own, turns off the
// touchscreen's swipes in from the edges over its full-screen window, and
// keeps the screen on and the computer awake (engage() and release() run on
// one thread, which stays alive). Elsewhere only the activity is watched.
//
// No program can block Windows+L or Ctrl+Alt+Delete. Only Windows' per-user
// policies take Lock (and with it Windows+L), Sign out, Change password,
// Task Manager and the Windows key's shortcuts away, and only the computer's
// own take Switch user and edge swipes away, for every Windows user. Only an
// administrator can set either, even for their own Windows user. Three- and
// four-finger touchscreen gestures are a per-user setting, set with them. So Self Check Settings
// turns them off, or restores them, for good rather than with the kiosk:
// setWindowsOptionsOff asks Windows for administrator permission and runs
// STACKS.exe as windowsOptionsHelper. The power button stays, and doesn't
// open this Windows session to anyone.
class KioskLock : public QObject {
    Q_OBJECT

public:
    explicit KioskLock(QObject *parent = nullptr);
    ~KioskLock() override;

    void setExitKeys(const QKeySequence &keys) { m_exitKeys = keys; }
    void engage();
    void release();
    bool engaged() const { return m_engaged; }

    // How many of the policies are set, for this Windows user and the
    // computer: 0 (all of Windows' options there) to WindowsOptions (all
    // off); -1 off Windows.
    static constexpr int WindowsOptions = 8;
    static int windowsOptionsOff();
    // Turns them all off (off) or restores them all, as an administrator:
    // directly if STACKS is one already, or else through an elevated copy of
    // STACKS, which Windows asks permission for. Returns what went wrong, or
    // an empty string.
    static QString setWindowsOptionsOff(bool off);
    // `STACKS.exe --windows-options off|restore SID`, as an administrator:
    // sets or clears the computer's policy and those of the Windows user with
    // that SID. Returns
    // 0, or the Windows error (the elevated process's exit code).
    static constexpr const char *HelperFlag = "--windows-options";
    static int windowsOptionsHelper(const QString &action, const QString &sid);
    // This Windows user's SID; empty off Windows.
    static QString windowsUserSid();
    // Windows' edge swipes off (off) or on again for a window (an HWND)
    // while it's full screen and in front. Returns whether Windows took it.
    static bool setEdgeSwipesOff(quintptr window, bool off);

signals:
    // A key, click, touch or wheel turn; at most twice a second.
    void activity();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QKeySequence m_exitKeys;
    QList<quintptr> m_edgeSwipesOff;
    QElapsedTimer m_lastActivity;
    bool m_engaged = false;
};
