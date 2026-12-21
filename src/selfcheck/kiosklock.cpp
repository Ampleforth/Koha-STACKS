#include "kiosklock.h"

#include <QCoreApplication>
#include <QEvent>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QShortcutEvent>

#ifdef Q_OS_WIN
#include <qt_windows.h>

namespace {

HHOOK keyboardHook = nullptr;

// Swallows the keys Windows itself acts on (the Windows key, Alt+Tab and the
// rest) before Windows sees them. Other keys reach STACKS, where no shortcut
// works but the staff exit keys, which only ask for the staff PIN.
LRESULT CALLBACK blockKeys(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION) {
        const auto *key = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
        const bool alt = key->flags & LLKHF_ALTDOWN;
        const bool ctrl = GetAsyncKeyState(VK_CONTROL) & 0x8000;
        switch (key->vkCode) {
        case VK_LWIN:
        case VK_RWIN:
        case VK_APPS:
            return 1;
        case VK_TAB:
        case VK_F4:
        case VK_SPACE:
            if (alt)
                return 1;
            break;
        case VK_ESCAPE:
            if (alt || ctrl)
                return 1;
            break;
        default:
            break;
        }
    }
    return CallNextHookEx(keyboardHook, code, wParam, lParam);
}

struct Policy {
    const wchar_t *key;
    const wchar_t *name;
};

// The per-user policies behind Group Policy's "Ctrl+Alt+Del Options".
constexpr Policy Policies[] = {
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", L"DisableTaskMgr"},
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", L"DisableLockWorkstation"},
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", L"DisableChangePassword"},
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer", L"NoLogoff"},
};

// The DWORD a policy holds, or -1 when it isn't set.
qint64 readPolicy(const Policy &policy) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    DWORD type = 0;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, policy.key, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return -1;
    const LSTATUS status = RegQueryValueExW(key, policy.name, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size);
    RegCloseKey(key);
    return status == ERROR_SUCCESS && type == REG_DWORD ? qint64(value) : -1;
}

bool writePolicy(const Policy &policy, qint64 value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, policy.key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr)
        != ERROR_SUCCESS)
        return false;
    LSTATUS status;
    if (value < 0) {
        status = RegDeleteValueW(key, policy.name);
        if (status == ERROR_FILE_NOT_FOUND)
            status = ERROR_SUCCESS;
    } else {
        const DWORD dword = DWORD(value);
        status = RegSetValueExW(key, policy.name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&dword), sizeof(dword));
    }
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

} // namespace
#endif

KioskLock::KioskLock(const QString &stateFile, QObject *parent) : QObject(parent), m_stateFile(stateFile) {}

KioskLock::~KioskLock() { release(); }

void KioskLock::engage(bool policies) {
    if (m_engaged)
        return;
    m_engaged = true;
    m_lastActivity.invalidate();
    QCoreApplication::instance()->installEventFilter(this);
#ifdef Q_OS_WIN
    keyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, blockKeys, GetModuleHandleW(nullptr), 0);
    // The screen stays on and the computer awake, whatever the power plan
    // says, until release(); Windows drops this itself if STACKS stops.
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    if (policies)
        setPolicies();
#else
    Q_UNUSED(policies)
#endif
}

void KioskLock::release() {
    if (!m_engaged)
        return;
    m_engaged = false;
    QCoreApplication::instance()->removeEventFilter(this);
#ifdef Q_OS_WIN
    if (keyboardHook) {
        UnhookWindowsHookEx(keyboardHook);
        keyboardHook = nullptr;
    }
    SetThreadExecutionState(ES_CONTINUOUS);
#endif
    restorePolicies();
}

bool KioskLock::recover() { return restorePolicies(); }

bool KioskLock::setPolicies() {
#ifdef Q_OS_WIN
    // A file left by a crash still holds the values from before it: keep it.
    if (!QFile::exists(m_stateFile)) {
        QJsonArray saved;
        for (const Policy &policy : Policies)
            saved.append(QJsonObject{{"key", QString::fromWCharArray(policy.key)},
                                     {"name", QString::fromWCharArray(policy.name)},
                                     {"value", double(readPolicy(policy))}});
        QSaveFile file(m_stateFile);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        file.write(QJsonDocument(saved).toJson());
        if (!file.commit())
            return false;
    }
    bool ok = true;
    for (const Policy &policy : Policies)
        ok = writePolicy(policy, 1) && ok;
    return ok;
#else
    return false;
#endif
}

bool KioskLock::restorePolicies() {
    QFile file(m_stateFile);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonArray saved = QJsonDocument::fromJson(file.readAll()).array();
    file.close();
#ifdef Q_OS_WIN
    bool ok = true;
    for (const Policy &policy : Policies) {
        qint64 value = -1;
        for (const QJsonValue &entry : saved)
            if (entry.toObject().value("name").toString() == QString::fromWCharArray(policy.name))
                value = qint64(entry.toObject().value("value").toDouble(-1));
        ok = writePolicy(policy, value) && ok;
    }
    if (ok)
        file.remove();
    return true;
#else
    Q_UNUSED(saved)
    file.remove();
    return true;
#endif
}

bool KioskLock::eventFilter(QObject *watched, QEvent *event) {
    switch (event->type()) {
    case QEvent::Shortcut:
        // Every shortcut is swallowed but the staff exit keys, which only
        // ask for the staff PIN.
        if (static_cast<QShortcutEvent *>(event)->key() != m_exitKeys)
            return true;
        break;
    case QEvent::KeyPress:
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::Wheel:
    case QEvent::TabletPress:
        if (!m_lastActivity.isValid() || m_lastActivity.elapsed() > 500) {
            m_lastActivity.start();
            emit activity();
        }
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}
