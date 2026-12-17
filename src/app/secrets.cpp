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

namespace {
const QString Prefix = QStringLiteral("dpapi:");
} // namespace

QString protect(const QString &secret) {
    if (secret.isEmpty())
        return {};
#if defined(Q_OS_WIN)
    QByteArray plain = secret.toUtf8();
    DATA_BLOB in{DWORD(plain.size()), reinterpret_cast<BYTE *>(plain.data())};
    DATA_BLOB out{};
    if (CryptProtectData(&in, L"Tag Magic", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        const QByteArray sealed(reinterpret_cast<const char *>(out.pbData), int(out.cbData));
        LocalFree(out.pbData);
        return Prefix + QString::fromLatin1(sealed.toBase64());
    }
#endif
    return secret;
}

QString unprotect(const QString &stored) {
    if (!stored.startsWith(Prefix))
        return stored;
#if defined(Q_OS_WIN)
    QByteArray sealed = QByteArray::fromBase64(stored.mid(Prefix.size()).toLatin1());
    DATA_BLOB in{DWORD(sealed.size()), reinterpret_cast<BYTE *>(sealed.data())};
    DATA_BLOB out{};
    if (CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        const QString secret = QString::fromUtf8(reinterpret_cast<const char *>(out.pbData), int(out.cbData));
        LocalFree(out.pbData);
        return secret;
    }
#endif
    return {};
}

} // namespace secrets
