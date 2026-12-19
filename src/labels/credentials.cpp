#include "credentials.h"

#include <QByteArray>
#include <QCoreApplication>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>
#else
#include <QProcess>
#endif

namespace {

// Each secret is stored as "v1:" and its UTF-8 in base64, so any text
// survives the store.
QByteArray encode(const QString &secret) {
    QByteArray plain = secret.toUtf8();
    QByteArray encoded = "v1:" + plain.toBase64();
    plain.fill('\0');
    return encoded;
}

std::optional<QString> decode(QByteArray &encoded) {
    std::optional<QString> secret;
    if (encoded.startsWith("v1:")) {
        QByteArray plain = QByteArray::fromBase64(encoded.mid(3));
        secret = QString::fromUtf8(plain);
        plain.fill('\0');
    }
    encoded.fill('\0');
    return secret;
}

class SystemCredentials final : public CredentialStore {
public:
#ifdef Q_OS_WIN
    // Generic credentials named STACKS/<service>/<account>, kept for this
    // Windows user on this computer only (they don't roam to others).
    std::optional<QString> read(const QString &service, const QString &account) override {
        const std::wstring target = targetName(service, account);
        PCREDENTIALW entry = nullptr;
        if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &entry))
            return std::nullopt;
        QByteArray encoded(reinterpret_cast<const char *>(entry->CredentialBlob), int(entry->CredentialBlobSize));
        SecureZeroMemory(entry->CredentialBlob, entry->CredentialBlobSize);
        CredFree(entry);
        return decode(encoded);
    }

    bool write(const QString &service, const QString &account, const QString &secret) override {
        std::wstring target = targetName(service, account);
        std::wstring user = L"STACKS";
        QByteArray encoded = encode(secret);
        CREDENTIALW entry{};
        entry.Type = CRED_TYPE_GENERIC;
        entry.TargetName = target.data();
        entry.UserName = user.data();
        entry.CredentialBlobSize = static_cast<DWORD>(encoded.size());
        entry.CredentialBlob = reinterpret_cast<LPBYTE>(encoded.data());
        entry.Persist = CRED_PERSIST_LOCAL_MACHINE;
        const bool saved = CredWriteW(&entry, 0) != FALSE;
        SecureZeroMemory(encoded.data(), size_t(encoded.size()));
        return saved;
    }

    bool remove(const QString &service, const QString &account) override {
        const std::wstring target = targetName(service, account);
        return CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) != FALSE || GetLastError() == ERROR_NOT_FOUND;
    }

private:
    static std::wstring targetName(const QString &service, const QString &account) {
        return (QStringLiteral("STACKS/") + service + u'/' + account).toStdWString();
    }
#else
    // Items with the attributes application=stacks and account=<account>
    // (and service=<service>, to tell them apart in a keyring manager). The
    // secret goes to secret-tool on its standard input, never its command line.
    std::optional<QString> read(const QString &, const QString &account) override {
        QProcess process;
        process.start(QStringLiteral("secret-tool"), {"lookup", "application", "stacks", "account", account});
        if (!finish(process))
            return std::nullopt;
        QByteArray encoded = process.readAllStandardOutput().trimmed();
        return decode(encoded);
    }

    bool write(const QString &service, const QString &account, const QString &secret) override {
        QProcess process;
        process.start(QStringLiteral("secret-tool"),
                      {"store", QStringLiteral("--label=STACKS %1 secret").arg(service), "application", "stacks",
                       "service", service.toLower(), "account", account});
        if (!process.waitForStarted(2500))
            return false;
        QByteArray encoded = encode(secret);
        process.write(encoded);
        encoded.fill('\0');
        process.closeWriteChannel();
        return finish(process);
    }

    bool remove(const QString &, const QString &account) override {
        QProcess process;
        process.start(QStringLiteral("secret-tool"), {"clear", "application", "stacks", "account", account});
        if (finish(process))
            return true;
        // secret-tool exits with 1 and says nothing when there was nothing to
        // clear; a keyring it can't reach gives a message.
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 1
            && process.readAllStandardError().trimmed().isEmpty();
    }

private:
    // Long enough for the keyring to ask to be unlocked.
    static bool finish(QProcess &process) {
        if (!process.waitForFinished(30000)) {
            if (process.state() != QProcess::NotRunning) {
                process.kill();
                process.waitForFinished(500);
            }
            return false;
        }
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    }
#endif
};

CredentialStore *testStore = nullptr;

} // namespace

CredentialStore &platformCredentials() {
    static SystemCredentials credentials;
    return credentials;
}

CredentialStore &systemCredentials() {
    return testStore ? *testStore : platformCredentials();
}

void setSystemCredentialsForTests(CredentialStore *store) {
    testStore = store;
}

QString credentialStoreName() {
#ifdef Q_OS_WIN
    return QCoreApplication::translate("Credentials", "Windows Credential Manager");
#else
    return QCoreApplication::translate("Credentials", "your keyring");
#endif
}
