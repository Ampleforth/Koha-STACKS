// Checks GitHub for a newer public release of Tag Magic.

#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>

class ReleaseUpdates : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)
    Q_PROPERTY(QUrl releaseUrl READ releaseUrl NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)

public:
    explicit ReleaseUpdates(const QUrl &endpoint = {}, QObject *parent = nullptr);

    QString version() const;
    QString latestVersion() const { return m_latestVersion; }
    QUrl releaseUrl() const { return m_releaseUrl; }
    QString status() const { return m_status; }
    bool checking() const { return m_checking; }

    Q_INVOKABLE void check();

signals:
    void changed();

private:
    void finish(QNetworkReply *reply);

    QNetworkAccessManager m_network;
    const QUrl m_endpoint;
    QString m_latestVersion;
    QUrl m_releaseUrl;
    QString m_status;
    bool m_checking = false;
};
