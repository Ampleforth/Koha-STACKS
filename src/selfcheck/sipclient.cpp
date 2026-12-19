#include "sipclient.h"

#include <QDateTime>
#include <QStringDecoder>

namespace {

// The fixed-length part of each response STACKS reads, after its code.
int fixedLength(const QByteArray &code) {
    if (code == "94")
        return 1;
    if (code == "64")
        return 14 + 3 + 18 + 6 * 4; // status, language, date, six counts
    if (code == "24")
        return 14 + 3 + 18;
    if (code == "12" || code == "30")
        return 4 + 18; // ok, renewal ok, magnetic, desensitize, date
    if (code == "18")
        return 6 + 18; // circulation status, security marker, fee type, date
    if (code == "36")
        return 1 + 18;
    if (code == "98")
        return 6 + 3 + 3 + 18 + 4; // flags, timeout, retries, date, version
    return 0;
}

} // namespace

QString SipClient::Response::value(const QString &id) const {
    for (const auto &[key, value] : fields)
        if (key == id)
            return value;
    return {};
}

QStringList SipClient::Response::values(const QString &id) const {
    QStringList found;
    for (const auto &[key, value] : fields)
        if (key == id)
            found.append(value);
    return found;
}

SipClient::SipClient(QObject *parent) : QObject(parent) {
    m_socket.setReadBufferSize(1 << 20);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        dropped(tr("Koha didn't answer in time."));
        m_socket.abort();
    });
    connect(&m_socket, &QSslSocket::connected, this, [this] {
        if (!m_settings.value("tls").toBool())
            next();
    });
    connect(&m_socket, &QSslSocket::encrypted, this, &SipClient::next);
    connect(&m_socket, &QSslSocket::readyRead, this, &SipClient::receive);
    connect(&m_socket, &QSslSocket::disconnected, this, [this] { dropped(tr("Koha closed the SIP connection.")); });
    connect(&m_socket, &QSslSocket::errorOccurred, this, [this] {
        dropped(tr("SIP connection error: %1").arg(m_socket.errorString()));
    });
}

void SipClient::configure(const QVariantMap &settings, const QString &password) {
    if (settings == m_settings && password == m_password)
        return;
    close();
    m_settings = settings;
    m_password = password;
}

bool SipClient::configured() const {
    return !m_settings.value("host").toString().isEmpty() && m_settings.value("port").toInt() > 0
        && !m_settings.value("username").toString().isEmpty();
}

// The socket goes after the members it would report to, and a socket still
// connected says so as it goes: nothing here may hear it, and what's waiting
// is dropped unanswered, as its owner is going too.
SipClient::~SipClient() {
    m_socket.disconnect(this);
    m_timer.stop();
    m_socket.abort();
}

void SipClient::close() {
    m_live = false;
    m_loggedIn = m_loggingIn = false;
    m_timer.stop();
    m_buffer.clear();
    // Answer what's waiting first, so the disconnect below finds nothing.
    fail(tr("The SIP session was closed."));
    m_socket.abort();
}

QByteArray SipClient::timestamp() {
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd    HHmmss")).toLatin1();
}

QByteArray SipClient::checksum(const QByteArray &message) {
    quint16 sum = 0;
    for (const unsigned char byte : message)
        sum -= byte;
    return QByteArray::number(sum, 16).rightJustified(4, '0').toUpper();
}

bool SipClient::safeValue(const QString &value) {
    return !value.contains(u'|') && !value.contains(u'\r') && !value.contains(u'\n');
}

QByteArray SipClient::field(const char *id, const QString &value) const {
    return QByteArray(id) + value.toUtf8() + '|';
}

// The patron's PIN, when there is one: an empty AD would be a wrong PIN.
static QByteArray pinField(const QString &pin) {
    return pin.isEmpty() ? QByteArray() : "AD" + pin.toUtf8() + '|';
}

SipClient::Response SipClient::parse(const QByteArray &message) {
    Response response;
    response.code = message.left(2);
    const int fixed = fixedLength(response.code);
    response.fixed = message.mid(2, fixed);
    QStringDecoder decode(QStringDecoder::Utf8);
    for (const QByteArray &part : message.mid(2 + fixed).split('|')) {
        if (part.size() >= 2)
            response.fields.append({QString::fromLatin1(part.left(2)), QString(decode.decode(part.mid(2)))});
    }
    return response;
}

void SipClient::login(Callback callback) {
    // SC Status: answered once the session is logged in, so it confirms the
    // connection, the account and that Koha is up.
    enqueue("9900302.00", "98", std::move(callback), true);
}

void SipClient::patronInformation(const QString &patron, const QString &pin, int summary, Callback callback) {
    QByteArray fields(10, ' ');
    if (summary >= 0 && summary < 6)
        fields[summary] = 'Y';
    const QByteArray message = "63001" + timestamp() + fields + field("AO", m_settings.value("institution").toString())
        + field("AA", patron) + field("AC", {}) + pinField(pin) + "BP1|BQ500|";
    enqueue(message, "64", std::move(callback), true);
}

void SipClient::checkout(const QString &patron, const QString &pin, const QString &item, Callback callback) {
    // No renewal through checkout, nothing to block, no due date asked for,
    // no fee acknowledged: Koha refuses an item with a fee and says why.
    const QByteArray message = "11NN" + timestamp() + QByteArray(18, ' ')
        + field("AO", m_settings.value("institution").toString()) + field("AA", patron) + field("AB", item)
        + field("AC", {}) + pinField(pin) + "BON|";
    enqueue(message, "12", std::move(callback), false);
}

void SipClient::renew(const QString &patron, const QString &pin, const QString &item, Callback callback) {
    const QByteArray message = "29NN" + timestamp() + QByteArray(18, ' ')
        + field("AO", m_settings.value("institution").toString()) + field("AA", patron) + pinField(pin)
        + field("AB", item) + field("AC", {}) + "BON|";
    enqueue(message, "30", std::move(callback), false);
}

void SipClient::itemInformation(const QString &item, Callback callback) {
    const QByteArray message = "17" + timestamp() + field("AO", m_settings.value("institution").toString())
        + field("AB", item) + field("AC", {});
    enqueue(message, "18", std::move(callback), true);
}

void SipClient::endSession(const QString &patron, const QString &pin, Callback callback) {
    const QByteArray message = "35" + timestamp() + field("AO", m_settings.value("institution").toString())
        + field("AA", patron) + field("AC", {}) + pinField(pin);
    enqueue(message, "36", std::move(callback), true);
}

void SipClient::enqueue(const QByteArray &message, const QByteArray &expect, Callback callback, bool retry) {
    m_queue.append({message, expect, std::move(callback), retry});
    next();
}

void SipClient::next() {
    if (m_busy || m_loggingIn || m_queue.isEmpty())
        return;
    if (!configured()) {
        fail(tr("SIP2 isn't set up. Enter the server, port and account in Self Check settings."));
        return;
    }
    if (m_socket.state() == QAbstractSocket::UnconnectedState) {
        connectSocket();
        return;
    }
    if (m_socket.state() != QAbstractSocket::ConnectedState || (m_settings.value("tls").toBool() && !m_socket.isEncrypted()))
        return; // still connecting
    if (!m_loggedIn) {
        m_loggingIn = true;
        QByteArray login = "9300" + field("CN", m_settings.value("username").toString()) + field("CO", m_password);
        if (const QString location = m_settings.value("location").toString(); !location.isEmpty())
            login += field("CP", location);
        transmit(login);
        return;
    }
    m_busy = true;
    transmit(m_queue.first().message);
}

void SipClient::connectSocket() {
    m_live = true;
    m_buffer.clear();
    m_sequence = 0;
    const QString host = m_settings.value("host").toString();
    const quint16 port = quint16(m_settings.value("port").toUInt());
    m_timer.start(m_timeoutMs);
    if (m_settings.value("tls").toBool())
        m_socket.connectToHostEncrypted(host, port);
    else
        m_socket.connectToHost(host, port);
}

void SipClient::transmit(const QByteArray &message) {
    QByteArray out = message;
    if (m_settings.value("checksum").toBool()) {
        out += "AY" + QByteArray::number(m_sequence) + "AZ";
        out += checksum(out);
        m_sequence = (m_sequence + 1) % 10;
    }
    m_timer.start(m_timeoutMs);
    m_socket.write(out + '\r');
}

void SipClient::receive() {
    m_buffer += m_socket.readAll();
    for (;;) {
        while (m_buffer.startsWith('\n'))
            m_buffer.remove(0, 1);
        const qsizetype end = m_buffer.indexOf('\r');
        if (end < 0) {
            if (m_buffer.size() > (1 << 20)) {
                dropped(tr("Koha sent an oversized SIP message."));
                m_socket.abort();
            }
            return;
        }
        const QByteArray message = m_buffer.left(end);
        m_buffer.remove(0, end + 1);
        handle(message);
    }
}

void SipClient::handle(const QByteArray &raw) {
    QByteArray message = raw;
    bool badChecksum = false;
    const QByteArray trailer = message.right(9);
    if (trailer.size() == 9 && trailer.startsWith("AY") && trailer.mid(3, 2) == "AZ") {
        if (m_settings.value("checksum").toBool())
            badChecksum = checksum(message.chopped(4)) != trailer.right(4).toUpper();
        message.chop(9);
    } else if (m_settings.value("checksum").toBool()) {
        badChecksum = true;
    }
    if (m_loggingIn) {
        m_loggingIn = false;
        m_timer.stop();
        if (!message.startsWith("941")) {
            fail(tr("Koha refused the SIP login. Check the SIP username and password in Self Check settings."));
            m_socket.abort();
            return;
        }
        m_loggedIn = true;
        next();
        return;
    }
    if (!m_busy || m_queue.isEmpty())
        return;
    m_timer.stop();
    const Pending pending = m_queue.takeFirst();
    m_busy = false;
    Response response = parse(message);
    if (badChecksum)
        response.error = tr("Koha's answer had a bad SIP checksum.");
    else if (response.code != pending.expect)
        response.error = tr("Koha answered with SIP message %1 rather than %2.")
                             .arg(QString::fromLatin1(response.code), QString::fromLatin1(pending.expect));
    if (!response.ok())
        response.code.clear();
    pending.callback(response);
    next();
}

void SipClient::fail(const QString &error) {
    const QList<Pending> pending = std::exchange(m_queue, {});
    m_busy = false;
    for (const Pending &request : pending) {
        Response response;
        response.error = error;
        request.callback(response);
    }
}

void SipClient::dropped(const QString &error) {
    // An error and the disconnect after it are one drop.
    if (!m_live)
        return;
    m_live = false;
    const bool wasReady = m_loggedIn;
    m_loggedIn = m_loggingIn = false;
    m_timer.stop();
    m_buffer.clear();
    // A request that may safely go again, on a session that worked: once more
    // on a new connection. Koha closes idle SIP sessions after a while.
    if (m_busy && wasReady && !m_queue.isEmpty() && m_queue.first().retry) {
        m_queue.first().retry = false;
        m_busy = false;
        QTimer::singleShot(0, this, [this] {
            if (m_socket.state() != QAbstractSocket::UnconnectedState)
                m_socket.abort();
            next();
        });
        return;
    }
    if (m_busy && !m_queue.isEmpty()) {
        const Pending pending = m_queue.takeFirst();
        m_busy = false;
        Response response;
        response.error = error;
        pending.callback(response);
        // The rest go on a new connection.
        if (!m_queue.isEmpty())
            QTimer::singleShot(0, this, [this] {
                if (m_socket.state() != QAbstractSocket::UnconnectedState)
                    m_socket.abort();
                next();
            });
        return;
    }
    m_busy = false;
    fail(error);
}
