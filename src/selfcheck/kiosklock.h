#pragma once

#include <QElapsedTimer>
#include <QKeySequence>
#include <QObject>
#include <QString>

// Keeps patrons inside the kiosk while it runs, and notices when someone
// uses it (for the session and screensaver timeouts). No shortcut works
// meanwhile but the staff exit keys, and those only ask for the staff PIN.
//
// On Windows it blocks the keys that leave a full-screen program (the
// Windows key, Alt+Tab, Alt+Esc, Ctrl+Esc, Ctrl+Shift+Esc, Alt+F4 and
// Alt+Space), keeps the screen on and the computer awake (engage() and
// release() run on one thread, which stays alive) and, with `policies`, sets the per-user Windows policies that
// take Lock (which also stops Windows+L), Sign out, Change password and Task
// Manager off the Ctrl+Alt+Delete screen. No program can block Ctrl+Alt+Delete
// itself, and Switch user and the power button stay: only machine-wide policy
// removes those, and neither opens this Windows session to anyone. The policies' earlier values are written to
// `stateFile` first and put back on release(), or by recover() on the next
// start if STACKS stopped without releasing them. Elsewhere only the activity
// is watched.
class KioskLock : public QObject {
    Q_OBJECT

public:
    explicit KioskLock(const QString &stateFile, QObject *parent = nullptr);
    ~KioskLock() override;

    void setExitKeys(const QKeySequence &keys) { m_exitKeys = keys; }
    void engage(bool policies);
    void release();
    bool engaged() const { return m_engaged; }
    // Puts back policies a crash left set. Returns whether there were any.
    bool recover();

signals:
    // A key, click, touch or wheel turn; at most twice a second.
    void activity();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool setPolicies();
    bool restorePolicies();

    QString m_stateFile;
    QKeySequence m_exitKeys;
    QElapsedTimer m_lastActivity;
    bool m_engaged = false;
};
