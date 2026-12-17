#include "tcptransport.h"

#include "feigprotocol.h"

#include <QCoreApplication>
#include <QElapsedTimer>

namespace {

QString tr(const char *text) { return QCoreApplication::translate("TcpTransport", text); }

} // namespace

TcpTransport::TcpTransport(const QString &host, quint16 port, int timeoutMs)
    : m_host(host.trimmed()), m_port(port), m_timeout(timeoutMs) {}

TcpTransport::~TcpTransport() {
    close();
}

bool TcpTransport::isOpen() const {
    return m_socket.state() == QAbstractSocket::ConnectedState;
}

bool TcpTransport::open(QString *error) {
    if (isOpen())
        return true;
    if (m_host.isEmpty()) {
        if (error)
            *error = tr("Enter the reader's IP address in Settings → Reader.");
        return false;
    }
    m_socket.abort();
    m_socket.connectToHost(m_host, m_port);
    if (!m_socket.waitForConnected(m_timeout)) {
        if (error)
            *error = tr("Couldn't connect to %1 port %2: %3. Check that the reader is switched on, on the network, "
                        "and not connected to other software.")
                         .arg(m_host)
                         .arg(m_port)
                         .arg(m_socket.errorString());
        m_socket.abort();
        return false;
    }
    m_socket.setSocketOption(QAbstractSocket::LowDelayOption, 1);
    m_socket.setSocketOption(QAbstractSocket::KeepAliveOption, 1);
    return true;
}

void TcpTransport::close() {
    if (m_socket.state() != QAbstractSocket::UnconnectedState) {
        m_socket.disconnectFromHost();
        if (m_socket.state() != QAbstractSocket::UnconnectedState)
            m_socket.waitForDisconnected(500);
    }
    m_socket.abort();
}

QByteArray TcpTransport::transceive(const QByteArray &request, QString *error, bool *lost) {
    if (lost)
        *lost = false;
    auto gone = [&](const QString &text) {
        if (error)
            *error = text;
        if (lost)
            *lost = true;
        m_socket.abort();
        return QByteArray();
    };
    if (!isOpen())
        return gone(tr("The connection to the reader closed."));
    // Anything left over belongs to an earlier request that timed out.
    m_socket.readAll();
    if (m_socket.write(request) != request.size() || !m_socket.waitForBytesWritten(m_timeout))
        return gone(tr("Couldn't send to the reader: %1").arg(m_socket.errorString()));

    // A reply can arrive in pieces; its own header says how long it is.
    QByteArray reply;
    QElapsedTimer clock;
    clock.start();
    while (true) {
        const int length = feig::frameLength(reply);
        if (length > 0 && reply.size() >= length)
            return reply.left(length);
        const qint64 left = m_timeout - clock.elapsed();
        if (left <= 0)
            break;
        if (!m_socket.waitForReadyRead(int(left))) {
            if (m_socket.state() != QAbstractSocket::ConnectedState)
                return gone(tr("The reader closed the connection: %1").arg(m_socket.errorString()));
            break;
        }
        reply += m_socket.readAll();
    }
    if (error)
        *error = reply.isEmpty() ? tr("No reply within %1 seconds.").arg(m_timeout / 1000.0)
                                 : tr("Only part of a reply arrived (%1 bytes).").arg(reply.size());
    return {};
}

QString TcpTransport::name() const {
    return tr("FEIG network reader at %1:%2").arg(m_host).arg(m_port);
}

QStringList TcpTransport::details() const {
    QStringList lines{tr("Address: %1, port %2").arg(m_host).arg(m_port),
                      tr("Connection: %1").arg(isOpen() ? tr("open") : tr("closed"))};
    if (isOpen())
        lines << tr("Local address: %1").arg(m_socket.localAddress().toString());
    return lines;
}
