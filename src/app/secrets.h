#pragma once

#include <QString>

// The Koha client secret as STACKS 1.0.0 and earlier saved it in
// settings.json: on Windows "dpapi:" and a DPAPI blob for the Windows user,
// elsewhere plain text. STACKS now keeps it in the credential store
// (credentials.h) and only reads these to move them there.
namespace secrets {

// The secret, or empty if this Windows user can't decrypt it.
QString unprotect(const QString &stored);

} // namespace secrets
