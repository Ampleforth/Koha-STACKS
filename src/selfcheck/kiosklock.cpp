#include "kiosklock.h"

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QGuiApplication>
#include <QShortcutEvent>
#include <QWindow>

#ifdef Q_OS_WIN
#include <qt_windows.h>
// PKEY_EdgeGesture_DisableTouchWhenFullscreen's definition, not only its name.
#include <initguid.h>
#include <propkey.h>
#include <propsys.h>
#include <sddl.h>
#include <shellapi.h>

#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace {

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
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

// Windows calls a low-level keyboard hook on the thread that set it, and
// removes the hook for good, without a word, when that thread takes longer
// than LowLevelHooksTimeout (at most a second) to answer a key. The GUI
// thread can be busy that long (loading the kiosk, printing a receipt), so
// the hook gets a thread that does nothing else, and is set again every few
// seconds in case Windows removed it all the same.
HANDLE hookThread = nullptr;
DWORD hookThreadId = 0;

HHOOK setKeyHook() { return SetWindowsHookExW(WH_KEYBOARD_LL, blockKeys, GetModuleHandleW(nullptr), 0); }

DWORD WINAPI runKeyHook(LPVOID ready) {
    MSG message;
    // The thread's message queue, so release() can post WM_QUIT to it.
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    HHOOK hook = setKeyHook();
    SetEvent(static_cast<HANDLE>(ready));
    const UINT_PTR timer = SetTimer(nullptr, 0, 5000, nullptr);
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (message.message != WM_TIMER)
            continue;
        // The new hook first, so no key slips through between the two.
        if (HHOOK again = setKeyHook()) {
            if (hook)
                UnhookWindowsHookEx(hook);
            hook = again;
        }
    }
    KillTimer(nullptr, timer);
    if (hook)
        UnhookWindowsHookEx(hook);
    return 0;
}

struct Policy {
    const wchar_t *key;
    const wchar_t *name;
    // The computer's, for every Windows user; else the Windows user's own.
    bool computer = false;
    // The value that turns the option off, and the one that restores it
    // (-1: none, Windows' default).
    DWORD off = 1;
    qint64 restore = -1;
};

// The per-user policies behind Group Policy's "Ctrl+Alt+Del Options"
// (DisableLockWorkstation also stops Windows+L), and the computer's "Hide
// entry points for Fast User Switching", which Windows offers for no single
// user and which takes Switch user off Ctrl+Alt+Delete and the Start menu.
constexpr Policy Policies[] = {
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", L"DisableTaskMgr"},
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", L"DisableLockWorkstation"},
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", L"DisableChangePassword"},
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer", L"NoLogoff"},
    // "Turn off Windows Key hotkeys": Explorer's Windows+ shortcuts, outside
    // the kiosk too (in it, the hook blocks the Windows key anyway). Explorer
    // reads it when the Windows user signs in.
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer", L"NoWinKeys"},
    {L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", L"HideFastUserSwitching", true},
    // "Allow edge swipe", off: no touchscreen swipes in from the edges, for
    // every Windows user (Windows offers it for no single user); after a
    // restart. In the kiosk, setEdgeSwipesOff covers its window anyway.
    {L"Software\\Policies\\Microsoft\\Windows\\EdgeUI", L"AllowEdgeSwipe", true, 0},
    // Settings > Bluetooth & devices > Touch > "Three- and four-finger touch
    // gestures" (Task View, other desktops), not a policy: on is restored.
    {L"Control Panel\\Desktop", L"TouchGestureSetting", false, 0, 1},
};
static_assert(std::size(Policies) == std::size_t(KioskLock::WindowsOptions));

// Whether a policy is on (a DWORD but 0) for this Windows user. Anyone may
// read them; only administrators may change them.
bool policyOn(const Policy &policy) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    return RegGetValueW(policy.computer ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, policy.key, policy.name,
                        RRF_RT_REG_DWORD, nullptr, &value, &size)
               == ERROR_SUCCESS
        && value == policy.off;
}

// Turns every option off (off) or restores it: the computer's, and those of
// the Windows user whose hive is HKEY_USERS\sid. Returns the first error.
LSTATUS writePolicies(const std::wstring &sid, bool off) {
    for (const Policy &policy : Policies) {
        const HKEY root = policy.computer ? HKEY_LOCAL_MACHINE : HKEY_USERS;
        const std::wstring path = policy.computer ? std::wstring(policy.key) : sid + L"\\" + policy.key;
        const qint64 value = off ? qint64(policy.off) : policy.restore;
        HKEY key = nullptr;
        LSTATUS status;
        if (value >= 0) {
            status = RegCreateKeyExW(root, path.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
            if (status == ERROR_SUCCESS) {
                const DWORD dword = DWORD(value);
                status = RegSetValueExW(key, policy.name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&dword),
                                        sizeof(dword));
            }
        } else {
            status = RegOpenKeyExW(root, path.c_str(), 0, KEY_SET_VALUE, &key);
            if (status == ERROR_FILE_NOT_FOUND)
                continue;
            if (status == ERROR_SUCCESS) {
                status = RegDeleteValueW(key, policy.name);
                if (status == ERROR_FILE_NOT_FOUND)
                    status = ERROR_SUCCESS;
            }
        }
        if (key)
            RegCloseKey(key);
        if (status != ERROR_SUCCESS)
            return status;
    }
    return ERROR_SUCCESS;
}

} // namespace
#endif

bool KioskLock::setEdgeSwipesOff(quintptr window, bool off) {
#ifdef Q_OS_WIN
    IPropertyStore *store = nullptr;
    if (FAILED(SHGetPropertyStoreForWindow(reinterpret_cast<HWND>(window), IID_PPV_ARGS(&store))))
        return false;
    PROPVARIANT value;
    PropVariantInit(&value);
    value.vt = VT_BOOL;
    value.boolVal = off ? VARIANT_TRUE : VARIANT_FALSE;
    const HRESULT result = store->SetValue(PKEY_EdgeGesture_DisableTouchWhenFullscreen, value);
    store->Release();
    return SUCCEEDED(result);
#else
    Q_UNUSED(window)
    Q_UNUSED(off)
    return false;
#endif
}

KioskLock::KioskLock(QObject *parent) : QObject(parent) {}

KioskLock::~KioskLock() { release(); }

void KioskLock::engage() {
    if (m_engaged)
        return;
    m_engaged = true;
    m_lastActivity.invalidate();
    QCoreApplication::instance()->installEventFilter(this);
#ifdef Q_OS_WIN
    if (HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
        hookThread = CreateThread(nullptr, 0, runKeyHook, ready, 0, &hookThreadId);
        if (hookThread) {
            SetThreadPriority(hookThread, THREAD_PRIORITY_HIGHEST);
            WaitForSingleObject(ready, INFINITE);
        }
        CloseHandle(ready);
    }
    // The screen stays on and the computer awake, whatever the power plan
    // says, until release(); Windows drops this itself if STACKS stops.
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    // No swipes in from the screen's edges over the kiosk's full-screen
    // window, whatever Windows' own setting says.
    if (qobject_cast<QGuiApplication *>(QCoreApplication::instance()) && QGuiApplication::platformName() == u"windows")
        for (QWindow *window : QGuiApplication::topLevelWindows())
            if (window->isVisible() && setEdgeSwipesOff(window->winId(), true))
                m_edgeSwipesOff.append(window->winId());
#endif
}

void KioskLock::release() {
    if (!m_engaged)
        return;
    m_engaged = false;
    QCoreApplication::instance()->removeEventFilter(this);
#ifdef Q_OS_WIN
    if (hookThread) {
        PostThreadMessageW(hookThreadId, WM_QUIT, 0, 0);
        WaitForSingleObject(hookThread, 5000);
        CloseHandle(hookThread);
        hookThread = nullptr;
    }
    SetThreadExecutionState(ES_CONTINUOUS);
    for (const quintptr window : std::as_const(m_edgeSwipesOff))
        setEdgeSwipesOff(window, false);
    m_edgeSwipesOff.clear();
#endif
}

int KioskLock::windowsOptionsOff() {
#ifdef Q_OS_WIN
    int on = 0;
    for (const Policy &policy : Policies)
        on += policyOn(policy);
    return on;
#else
    return -1;
#endif
}

QString KioskLock::windowsUserSid() {
#ifdef Q_OS_WIN
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return {};
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> buffer(size);
    QString sid;
    LPWSTR text = nullptr;
    if (size && GetTokenInformation(token, TokenUser, buffer.data(), size, &size)
        && ConvertSidToStringSidW(reinterpret_cast<const TOKEN_USER *>(buffer.data())->User.Sid, &text)) {
        sid = QString::fromWCharArray(text);
        LocalFree(text);
    }
    CloseHandle(token);
    return sid;
#else
    return {};
#endif
}

QString KioskLock::setWindowsOptionsOff(bool off) {
#ifdef Q_OS_WIN
    if (windowsOptionsOff() == (off ? WindowsOptions : 0))
        return {};
    const QString sid = windowsUserSid();
    if (sid.isEmpty())
        return tr("Windows didn't say which Windows user STACKS is running as, so nothing changed.");
    // STACKS is an administrator already (Run as administrator, or UAC is
    // off): no need to ask.
    const LSTATUS direct = writePolicies(sid.toStdWString(), off);
    if (direct == ERROR_SUCCESS)
        return {};
    if (direct != ERROR_ACCESS_DENIED)
        return tr("Windows couldn't change them (error %1).").arg(direct);

    // Otherwise a copy of STACKS does it as an administrator, for this
    // Windows user even when an administrator's password runs it as theirs.
    const std::wstring exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    const std::wstring arguments = QStringLiteral("%1 %2 %3")
                                       .arg(QLatin1String(HelperFlag),
                                            off ? QStringLiteral("off") : QStringLiteral("restore"), sid)
                                       .toStdWString();
    SHELLEXECUTEINFOW run = {};
    run.cbSize = sizeof(run);
    run.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    if (QWindow *window = QGuiApplication::focusWindow())
        run.hwnd = reinterpret_cast<HWND>(window->winId());
    run.lpVerb = L"runas";
    run.lpFile = exe.c_str();
    run.lpParameters = arguments.c_str();
    run.nShow = SW_HIDE;
    if (!ShellExecuteExW(&run)) {
        const DWORD error = GetLastError();
        return error == ERROR_CANCELLED
                   ? tr("Windows didn't give STACKS administrator permission, so nothing changed.")
                   : tr("Windows couldn't run STACKS as an administrator (error %1), so nothing changed.").arg(error);
    }
    DWORD code = ERROR_TIMEOUT;
    if (run.hProcess) {
        if (WaitForSingleObject(run.hProcess, 30000) == WAIT_OBJECT_0)
            GetExitCodeProcess(run.hProcess, &code);
        CloseHandle(run.hProcess);
    }
    return code == 0 ? QString() : tr("Windows couldn't change them (error %1).").arg(code);
#else
    Q_UNUSED(off)
    return tr("Only Windows has these options.");
#endif
}

int KioskLock::windowsOptionsHelper(const QString &action, const QString &sid) {
#ifdef Q_OS_WIN
    if (action != u"off" && action != u"restore")
        return ERROR_INVALID_PARAMETER;
    // Only a SID, written Windows' own way, names a key under HKEY_USERS.
    PSID parsed = nullptr;
    if (!ConvertStringSidToSidW(sid.toStdWString().c_str(), &parsed))
        return ERROR_INVALID_PARAMETER;
    LPWSTR text = nullptr;
    const bool written = ConvertSidToStringSidW(parsed, &text);
    LocalFree(parsed);
    if (!written)
        return ERROR_INVALID_PARAMETER;
    const std::wstring canonical(text);
    LocalFree(text);
    return int(writePolicies(canonical, action == u"off"));
#else
    Q_UNUSED(action)
    Q_UNUSED(sid)
    return 1;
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
