#include "siplookup.h"

#include <QDateTime>
#include <QStringConverter>

namespace {
QByteArray checksum(const QByteArray &message) {
    quint16 sum = 0;
    for (unsigned char byte : message)
        sum -= byte;
    return QByteArray::number(sum, 16).rightJustified(4, '0').toUpper();
}
}

SipLookup::SipLookup(const QVariantMap &settings, const QString &barcode, QObject *parent)
    : QObject(parent), m_settings(settings), m_barcode(barcode) {
    m_socket.setReadBufferSize(65536);
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { finish({}, tr("Koha lookup timed out.")); });
    const auto login = [this] {
        send("9300CN" + m_settings.value("username").toString().toUtf8()
             + "|CO" + m_settings.value("password").toString().toUtf8() + "|");
    };
    if (settings.value("tls").toBool())
        connect(&m_socket, &QSslSocket::encrypted, this, login);
    else
        connect(&m_socket, &QSslSocket::connected, this, login);
    connect(&m_socket, &QSslSocket::readyRead, this, &SipLookup::receive);
    connect(&m_socket, &QSslSocket::errorOccurred, this, [this] {
        finish({}, tr("SIP connection error: %1").arg(m_socket.errorString()));
    });
}

void SipLookup::start() {
    m_timeout.start(10000);
    const auto host = m_settings.value("host").toString();
    const auto port = m_settings.value("port").toUInt();
    if (m_settings.value("tls").toBool())
        m_socket.connectToHostEncrypted(host, port);
    else
        m_socket.connectToHost(host, port);
}

void SipLookup::send(QByteArray command) {
    if (m_settings.value("checksum").toBool()) {
        command += m_loggedIn ? "AY1AZ" : "AY0AZ";
        command += checksum(command);
    }
    m_socket.write(command + '\r');
}

void SipLookup::receive() {
    m_buffer += m_socket.readAll();
    while (!m_finished) {
        while (m_buffer.startsWith('\n'))
            m_buffer.remove(0, 1);
        const auto end = m_buffer.indexOf('\r');
        if (end < 0) {
            if (m_buffer.size() >= 65536)
                finish({}, tr("Koha returned an oversized SIP message."));
            return;
        }
        const auto response = m_buffer.left(end);
        m_buffer.remove(0, end + 1);
        handle(response);
    }
}

void SipLookup::handle(QByteArray response) {
    const auto trailer = response.right(9);
    const auto sequence = m_loggedIn ? '1' : '0';
    if (m_settings.value("checksum").toBool()) {
        if (trailer.size() != 9 || !trailer.startsWith("AY") || trailer.at(2) != sequence
            || trailer.mid(3, 2) != "AZ" || checksum(response.chopped(4)) != trailer.right(4).toUpper()) {
            finish({}, tr("Koha returned an invalid SIP checksum or sequence."));
            return;
        }
    }
    if (trailer.startsWith("AY") && trailer.mid(3, 2) == "AZ")
        response.chop(9);

    if (!m_loggedIn) {
        if (!response.startsWith("941")) {
            finish({}, tr("SIP login failed. Check the account and connection settings."));
            return;
        }
        m_loggedIn = true;
        const auto timestamp = QDateTime::currentDateTime().toString("yyyyMMdd    HHmmss").toLatin1();
        send("17" + timestamp + "AO" + m_settings.value("institution").toString().toUtf8()
             + "|AB" + m_barcode.toUtf8() + "|AC|");
        return;
    }

    if (!response.startsWith("18") || response.size() < 26) {
        finish({}, tr("Koha did not return SIP Item Information."));
        return;
    }
    QVariantMap fields;
    QStringDecoder decode(QStringDecoder::Utf8);
    for (const auto &field : response.mid(26).split('|')) {
        if (field.size() > 2)
            fields.insert(QString::fromLatin1(field.left(2)), QString(decode.decode(field.mid(2))));
    }
    if (decode.hasError()) {
        finish({}, tr("Koha returned invalid UTF-8. Check the SIP account encoding."));
        return;
    }
    // Koha uses status 01 and an empty title for missing items, but can also
    // use status 01 for an existing damaged item with a title.
    if (response.mid(2, 2) == "01" && fields.value("AJ").toString().isEmpty()) {
        finish({}, tr("Koha could not find this barcode."));
        return;
    }
    // Koha can normalize the scanned barcode before finding the item and
    // returns the stored barcode. Only one item request is sent on this socket.
    if (fields.value("AB").toString().trimmed().isEmpty()) {
        finish({}, tr("Koha returned no item barcode. Check that the SIP account exposes field AB."));
        return;
    }
    finish(fields, {});
}

void SipLookup::finish(const QVariantMap &item, const QString &error) {
    if (m_finished)
        return;
    m_finished = true;
    m_timeout.stop();
    m_socket.abort();
    emit finished(item, error);
    deleteLater();
}
