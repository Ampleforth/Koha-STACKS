#pragma once

#include <QEventLoopLocker>
#include <QObject>
#include <QSslSocket>
#include <QTimer>
#include <QVariantMap>

class SipLookup : public QObject {
    Q_OBJECT

public:
    SipLookup(const QVariantMap &settings, const QString &barcode, QObject *parent);
    void start();

signals:
    void finished(const QVariantMap &item, const QString &error);

private:
    void send(QByteArray command);
    void receive();
    void handle(QByteArray response);
    void finish(const QVariantMap &item, const QString &error);

    QVariantMap m_settings;
    QString m_barcode;
    QSslSocket m_socket;
    QTimer m_timeout;
    QByteArray m_buffer;
    QEventLoopLocker m_keepAlive;
    bool m_loggedIn = false;
    bool m_finished = false;
};
