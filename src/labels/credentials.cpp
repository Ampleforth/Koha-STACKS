#include "credentials.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#else
#include <QProcess>
#endif

namespace {

class SystemCredentials final : public CredentialStore {
public:
    std::optional<QString> read(const QString &account) override {
#ifdef Q_OS_WIN
        const auto target = QString("STACKS/SIP/") + account;
        PCREDENTIALW entry = nullptr;
        if (!CredReadW(reinterpret_cast<LPCWSTR>(target.utf16()), CRED_TYPE_GENERIC, 0, &entry))
            return std::nullopt;
        const auto encoded = QByteArray(reinterpret_cast<const char *>(entry->CredentialBlob), entry->CredentialBlobSize);
        CredFree(entry);
#else
        QProcess process;
        process.start("secret-tool", {"lookup", "application", "stacks", "account", account});
        if (!finish(process))
            return std::nullopt;
        const auto encoded = process.readAllStandardOutput().trimmed();
#endif
        if (!encoded.startsWith("v1:"))
            return std::nullopt;
        return QString::fromUtf8(QByteArray::fromBase64(encoded.mid(3)));
    }

    bool write(const QString &account, const QString &password) override {
        auto encoded = "v1:" + password.toUtf8().toBase64();
#ifdef Q_OS_WIN
        auto target = (QString("STACKS/SIP/") + account).toStdWString();
        CREDENTIALW entry{};
        entry.Type = CRED_TYPE_GENERIC;
        entry.TargetName = target.data();
        entry.CredentialBlobSize = static_cast<DWORD>(encoded.size());
        entry.CredentialBlob = reinterpret_cast<LPBYTE>(encoded.data());
        entry.Persist = CRED_PERSIST_LOCAL_MACHINE;
        return CredWriteW(&entry, 0);
#else
        QProcess process;
        process.start("secret-tool", {"store", "--label=STACKS SIP password", "application", "stacks", "account", account});
        if (!process.waitForStarted(2500))
            return false;
        process.write(encoded);
        process.closeWriteChannel();
        return finish(process);
#endif
    }

private:
#ifndef Q_OS_WIN
    static bool finish(QProcess &process) {
        if (!process.waitForFinished(5000)) {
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

}

CredentialStore &systemCredentials() {
    static SystemCredentials credentials;
    return credentials;
}
