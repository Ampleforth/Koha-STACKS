#pragma once

#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QVariantMap>
#include <functional>

class KohaSession;
class QNetworkReply;

// Looks items up for Spine Labels in Koha's REST API, as the librarian signed
// in to the KohaSession.
class KohaApi : public QObject {
    Q_OBJECT

public:
    explicit KohaApi(QObject *parent = nullptr);
    void setSession(KohaSession *session) { m_session = session; }
    KohaSession *session() const { return m_session; }
    void lookup(const QString &barcode);
    bool busy() const { return m_busy; }

signals:
    void finished(const QVariantMap &item, const QString &message);

private:
    QNetworkRequest request(const QString &route) const;
    // Starts the request on its turn among every module's.
    void send(const QNetworkRequest &request, const std::function<void(QNetworkReply *)> &done);
    void fetchMarc(QVariantMap item);
    // Whether Koha refused the session (HTTP 401), which ends it.
    bool sessionEnded(QNetworkReply *reply, int serial);
    void finish(const QVariantMap &item, const QString &message);

    QPointer<KohaSession> m_session;
    QString m_barcode;
    bool m_busy = false;
};
