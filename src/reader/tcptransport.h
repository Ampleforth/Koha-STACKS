#pragma once

#include "transport.h"

#include <QTcpSocket>

// FEIG readers on a network, such as the ID ISC.PRH200 wand over Wi-Fi: the
// reader is a TCP server (usually port 10001) and takes the same protocol
// frames as over USB. Runs on the station's thread with blocking waits.
class TcpTransport final : public Transport {
public:
    TcpTransport(const QString &host, quint16 port, int timeoutMs = 3000);
    ~TcpTransport() override;

    bool open(QString *error) override;
    void close() override;
    bool isOpen() const override;
    QByteArray transceive(const QByteArray &request, QString *error, bool *lost) override;
    QString name() const override;
    QStringList details() const override;

    QString host() const { return m_host; }
    quint16 port() const { return m_port; }

private:
    QString m_host;
    quint16 m_port;
    int m_timeout;
    QTcpSocket m_socket;
};
