#pragma once

#include <QByteArray>
#include <QObject>
#include <QVariantMap>

class KohaSession;

// Signing in on Koha's own login page, in the browser view of the sign-in
// window (KohaBrowser.qml). It's for a Koha behind a firewall such as
// Cloudflare, which asks people to show they're human, and for single
// sign-on. The librarian signs in there themselves; STACKS never sees the
// password, only takes over the session cookie once they're in.
class KohaBrowser : public QObject {
    Q_OBJECT

public:
    explicit KohaBrowser(KohaSession *session, QObject *parent = nullptr);

    // Follows Koha's session cookie in this WebEngineProfile. Each sign-in has
    // its own, in memory only.
    Q_INVOKABLE void watch(QObject *profile);
    // A page of Koha's staff interface that says who is signed in: {user,
    // library}. Pages of other sites are ignored.
    Q_INVOKABLE void arrived(const QUrl &page, const QVariantMap &who);

private:
    KohaSession *m_session;
    QByteArray m_cookie;
};
