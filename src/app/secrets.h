#pragma once

#include <QString>

// Secrets in settings.json (the Koha client secret). On Windows they are
// encrypted for the current Windows user with DPAPI, so the file is useless
// on another account or computer; elsewhere they are stored as given.
namespace secrets {

QString protect(const QString &secret);
// Reads both protected and plain values; empty if it can't be decrypted.
QString unprotect(const QString &stored);

} // namespace secrets
