#include "secrets.h"

#include <QByteArray>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dpapi.h>
#endif

namespace secrets {

QString unprotect(const QString &stored) {
    static const QString prefix = QStringLiteral("dpapi:");
    if (!stored.startsWith(prefix))
        return stored;
#if defined(Q_OS_WIN)
    QByteArray sealed = QByteArray::fromBase64(stored.mid(prefix.size()).toLatin1());
    DATA_BLOB in{DWORD(sealed.size()), reinterpret_cast<BYTE *>(sealed.data())};
    DATA_BLOB out{};
    if (CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        const QString secret = QString::fromUtf8(reinterpret_cast<const char *>(out.pbData), int(out.cbData));
        SecureZeroMemory(out.pbData, out.cbData);
        LocalFree(out.pbData);
        return secret;
    }
#endif
    return {};
}

} // namespace secrets
