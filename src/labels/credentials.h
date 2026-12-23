#pragma once

#include <QString>
#include <optional>

// Secrets STACKS keeps: the SIP2 passwords and the mail server's. They live only in the system's credential store, never in a file of
// STACKS's own: Windows Credential Manager, which encrypts them for the
// Windows user, or on Linux the desktop keyring (the Secret Service, through
// secret-tool). When no store is available, nothing is saved.
//
// service names what a secret is for, such as "SIP" ("Koha" held the API key
// of STACKS 1.2 and earlier, which is only removed now); account is a hash of
// the server and user it belongs to, so it's only ever sent there.
class CredentialStore {
public:
    virtual ~CredentialStore() = default;
    virtual std::optional<QString> read(const QString &service, const QString &account) = 0;
    virtual bool write(const QString &service, const QString &account, const QString &secret) = 0;
    // True when the secret is gone, including when there was none.
    virtual bool remove(const QString &service, const QString &account) = 0;
};

// The store STACKS uses: the system's, unless a test has set its own.
CredentialStore &systemCredentials();
// The system's store itself, whatever a test has set.
CredentialStore &platformCredentials();
// Tests: give every systemCredentials() user this store, so no test touches
// the real one. nullptr goes back to the system's.
void setSystemCredentialsForTests(CredentialStore *store);
// Where the secrets are kept, for messages: "Windows Credential Manager" or
// "your keyring".
QString credentialStoreName();
