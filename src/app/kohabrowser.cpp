#include "kohabrowser.h"

#include <QNetworkCookie>
#include <QQuickWebEngineProfile>
#include <QTimer>
#include <QUrl>
#include <QWebEngineCookieStore>

#include "kohasession.h"

namespace {
// The browser reports a page and its cookies separately, in either order.
constexpr int CookieWaitMs = 500;
} // namespace

KohaBrowser::KohaBrowser(KohaSession *session, QObject *parent) : QObject(parent), m_session(session) {}

void KohaBrowser::watch(QObject *profile) {
    m_cookie.clear();
    auto *browser = qobject_cast<QQuickWebEngineProfile *>(profile);
    if (!browser)
        return;
    connect(browser->cookieStore(), &QWebEngineCookieStore::cookieAdded, this, [this](const QNetworkCookie &cookie) {
        QString domain = cookie.domain();
        if (domain.startsWith(u'.'))
            domain.remove(0, 1);
        if (cookie.name() == "CGISESSID" && domain == m_session->host())
            m_cookie = cookie.value();
    });
}

void KohaBrowser::arrived(const QUrl &page, const QVariantMap &who) {
    const QUrl koha(m_session->baseUrl());
    if (page.scheme() != koha.scheme() || page.host() != koha.host() || page.port() != koha.port()
        || who.value("user").toString().isEmpty())
        return;
    QTimer::singleShot(CookieWaitMs, this, [this, who, address = m_session->baseUrl()] {
        if (!m_cookie.isEmpty() && address == m_session->baseUrl() && m_session->state() == u"out")
            m_session->adopt(m_cookie, who.value("user").toString(), who.value("library").toString());
    });
}
