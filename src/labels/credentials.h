#pragma once

#include <QString>
#include <optional>

class CredentialStore {
public:
    virtual ~CredentialStore() = default;
    virtual std::optional<QString> read(const QString &account) = 0;
    virtual bool write(const QString &account, const QString &password) = 0;
};

CredentialStore &systemCredentials();
