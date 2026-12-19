#pragma once

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QVariantMap>

class KohaApi : public QObject {
    Q_OBJECT

public:
    explicit KohaApi(QObject *parent = nullptr);
    void lookup(const QVariantMap &settings, const QString &secret, const QString &barcode);
    void invalidateToken() { m_token.clear(); }
    bool busy() const { return m_busy; }

signals:
    void finished(const QVariantMap &item, const QString &message);

private:
    QNetworkRequest request(const QString &route) const;
    void fetchItem();
    void fetchMarc(QVariantMap item);
    void finish(const QVariantMap &item, const QString &message);

    QNetworkAccessManager m_network;
    QUrl m_base;
    QString m_clientId;
    QString m_barcode;
    QByteArray m_token;
    QDateTime m_expiry;
    bool m_busy = false;
};
