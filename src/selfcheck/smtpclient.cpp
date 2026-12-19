#include "smtpclient.h"

#include <QHostInfo>
#include <QRegularExpression>
#include <QUuid>

namespace {

// A header value: plain when it's printable ASCII, otherwise an RFC 2047
// encoded word. Line breaks never get through either way.
QByteArray headerText(const QString &text) {
    QString clean = text;
    clean.replace(u'\r', u' ').replace(u'\n', u' ');
    bool ascii = true;
    for (const QChar c : clean)
        ascii = ascii && c.unicode() >= 0x20 && c.unicode() < 0x7f;
    if (ascii)
        return clean.toLatin1();
    return "=?UTF-8?B?" + clean.toUtf8().toBase64() + "?=";
}

QByteArray wrapped(const QByteArray &base64) {
    QByteArray out;
    for (qsizetype i = 0; i < base64.size(); i += 76)
        out += base64.mid(i, 76) + "\r\n";
    return out;
}

// The name this computer gives in EHLO: its own, when it's a plain host
// name, or an address literal.
QByteArray helloName() {
    const QString name = QHostInfo::localHostName();
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9](?:[A-Za-z0-9.-]{0,250}[A-Za-z0-9])?$"));
    return plain.match(name).hasMatch() ? name.toLatin1() : QByteArray("[127.0.0.1]");
}

} // namespace

SmtpClient::SmtpClient(const QVariantMap &settings, const QString &password, const QStringList &to,
                       const QString &subject, const QString &body, QObject *parent)
    : QObject(parent), m_settings(settings), m_password(password), m_to(to), m_subject(subject), m_body(body) {
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { finish(tr("The mail server didn't answer in time.")); });
    connect(&m_socket, &QSslSocket::readyRead, this, &SmtpClient::receive);
    connect(&m_socket, &QSslSocket::encrypted, this, [this] {
        if (m_step == Step::StartTls)
            send("EHLO " + helloName(), Step::EhloAgain);
    });
    connect(&m_socket, &QSslSocket::errorOccurred, this, [this] {
        finish(tr("Couldn't reach the mail server: %1").arg(m_socket.errorString()));
    });
    connect(&m_socket, &QSslSocket::disconnected, this, [this] { finish(tr("The mail server closed the connection.")); });
}

bool SmtpClient::validAddress(const QString &address) {
    static const QRegularExpression pattern(QStringLiteral("^[^@\\s<>\"(),;:\\\\]+@[^@\\s<>\"(),;:\\\\]+\\.[^@\\s<>\"(),;:\\\\]+$"));
    return address.size() <= 254 && pattern.match(address).hasMatch();
}

QByteArray SmtpClient::message(const QVariantMap &settings, const QStringList &to, const QString &subject,
                               const QString &body, const QDateTime &date) {
    const QString from = settings.value("from").toString();
    const QString name = settings.value("fromName").toString();
    const QString domain = from.section(u'@', 1);
    QByteArray head;
    head += "From: " + (name.isEmpty() ? QByteArray() : headerText(name) + ' ') + '<' + from.toLatin1() + ">\r\n";
    QByteArrayList recipients;
    for (const QString &address : to)
        recipients.append('<' + address.toLatin1() + '>');
    head += "To: " + recipients.join(", ") + "\r\n";
    head += "Subject: " + headerText(subject) + "\r\n";
    head += "Date: " + date.toString(Qt::RFC2822Date).toLatin1() + "\r\n";
    head += "Message-ID: <" + QUuid::createUuid().toString(QUuid::WithoutBraces).toLatin1() + '@' + domain.toLatin1()
        + ">\r\n";
    head += "MIME-Version: 1.0\r\nContent-Type: text/plain; charset=UTF-8\r\nContent-Transfer-Encoding: base64\r\n\r\n";
    QString text = body;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\n', QStringLiteral("\r\n"));
    // Base64 lines never start with a dot, so nothing needs stuffing.
    return head + wrapped(text.toUtf8().toBase64()) + ".\r\n";
}

void SmtpClient::start() {
    const QString host = m_settings.value("host").toString();
    const quint16 port = quint16(m_settings.value("port").toUInt());
    const QString from = m_settings.value("from").toString();
    if (host.isEmpty() || port == 0)
        return finish(tr("Email isn't set up. Enter the mail server in Self Check settings."));
    if (!validAddress(from))
        return finish(tr("The sender address in Self Check settings isn't an email address."));
    if (m_to.isEmpty())
        return finish(tr("There's no one to send it to."));
    for (const QString &address : std::as_const(m_to))
        if (!validAddress(address))
            return finish(tr("%1 isn't an email address.").arg(address));
    m_step = Step::Greeting;
    m_timer.start(m_timeoutMs);
    if (m_settings.value("security").toString() == u"tls")
        m_socket.connectToHostEncrypted(host, port);
    else
        m_socket.connectToHost(host, port);
}

void SmtpClient::send(const QByteArray &line, Step step) {
    m_step = step;
    m_timer.start(m_timeoutMs);
    m_socket.write(line + "\r\n");
}

void SmtpClient::receive() {
    m_buffer += m_socket.readAll();
    for (;;) {
        const qsizetype end = m_buffer.indexOf("\r\n");
        if (end < 0) {
            if (m_buffer.size() > 65536)
                finish(tr("The mail server sent an oversized reply."));
            return;
        }
        const QByteArray line = m_buffer.left(end);
        m_buffer.remove(0, end + 2);
        m_lines.append(line);
        // "250-..." continues a reply; "250 ..." (or a bare code) ends it.
        if (line.size() > 3 && line.at(3) == '-')
            continue;
        bool ok = false;
        const int code = line.left(3).toInt(&ok);
        const QList<QByteArray> lines = std::exchange(m_lines, {});
        if (!ok)
            return finish(tr("The mail server sent something that isn't SMTP."));
        reply(code, lines);
        if (m_done)
            return;
    }
}

void SmtpClient::reply(int code, const QList<QByteArray> &lines) {
    QStringList text;
    for (const QByteArray &line : lines)
        text.append(QString::fromUtf8(line.mid(4)).trimmed());
    const QString said = text.join(u' ');
    const auto refused = [&](const QString &what) {
        finish(tr("The mail server refused %1: %2 %3").arg(what).arg(code).arg(said));
    };
    switch (m_step) {
    case Step::Greeting:
        if (code != 220)
            return refused(tr("the connection"));
        return send("EHLO " + helloName(), Step::Ehlo);
    case Step::Ehlo:
    case Step::EhloAgain:
        if (code != 250)
            return refused(QStringLiteral("EHLO"));
        return afterEhlo(lines);
    case Step::StartTls:
        if (code != 220)
            return refused(QStringLiteral("STARTTLS"));
        m_timer.start(m_timeoutMs);
        m_socket.startClientEncryption();
        return;
    case Step::AuthPlain:
    case Step::AuthPassword:
        if (code != 235)
            return finish(tr("The mail server didn't accept the username and password (%1 %2).").arg(code).arg(said));
        return send("MAIL FROM:<" + m_settings.value("from").toString().toLatin1() + '>', Step::MailFrom);
    case Step::AuthLogin:
        if (code != 334)
            return refused(QStringLiteral("AUTH LOGIN"));
        return send(m_settings.value("username").toString().toUtf8().toBase64(), Step::AuthUser);
    case Step::AuthUser:
        if (code != 334)
            return finish(tr("The mail server didn't accept the username (%1 %2).").arg(code).arg(said));
        return send(m_password.toUtf8().toBase64(), Step::AuthPassword);
    case Step::MailFrom:
        if (code != 250)
            return refused(tr("the sender address"));
        m_recipient = 0;
        return send("RCPT TO:<" + m_to.first().toLatin1() + '>', Step::RcptTo);
    case Step::RcptTo:
        if (code != 250 && code != 251)
            return refused(tr("the recipient %1").arg(m_to.value(m_recipient)));
        if (++m_recipient < m_to.size())
            return send("RCPT TO:<" + m_to.at(m_recipient).toLatin1() + '>', Step::RcptTo);
        return send("DATA", Step::Data);
    case Step::Data:
        if (code != 354)
            return refused(QStringLiteral("DATA"));
        m_step = Step::Body;
        m_timer.start(m_timeoutMs);
        m_socket.write(message(m_settings, m_to, m_subject, m_body, QDateTime::currentDateTime()));
        return;
    case Step::Body:
        if (code != 250)
            return refused(tr("the message"));
        send("QUIT", Step::Quit);
        return finish({});
    case Step::Quit:
        return;
    }
}

void SmtpClient::afterEhlo(const QList<QByteArray> &lines) {
    m_capabilities.clear();
    for (const QByteArray &line : lines)
        m_capabilities.append(line.mid(4).trimmed().toUpper());
    const QString security = m_settings.value("security").toString();
    if (security == u"starttls" && !m_socket.isEncrypted()) {
        if (!m_capabilities.contains("STARTTLS"))
            return finish(tr("The mail server doesn't offer STARTTLS. Choose another security setting or port."));
        return send("STARTTLS", Step::StartTls);
    }
    authenticate();
}

void SmtpClient::authenticate() {
    const QString username = m_settings.value("username").toString();
    if (username.isEmpty())
        return send("MAIL FROM:<" + m_settings.value("from").toString().toLatin1() + '>', Step::MailFrom);
    QByteArray mechanisms;
    for (const QByteArray &capability : std::as_const(m_capabilities))
        if (capability.startsWith("AUTH ") || capability.startsWith("AUTH="))
            mechanisms += ' ' + capability.mid(5) + ' ';
    if (mechanisms.contains(" PLAIN ") || mechanisms.isEmpty()) {
        const QByteArray credentials = '\0' + username.toUtf8() + '\0' + m_password.toUtf8();
        return send("AUTH PLAIN " + credentials.toBase64(), Step::AuthPlain);
    }
    if (mechanisms.contains(" LOGIN "))
        return send("AUTH LOGIN", Step::AuthLogin);
    finish(tr("The mail server offers no login STACKS can use (it knows PLAIN and LOGIN)."));
}

// The socket goes after the members it would report to, and a socket still
// connected says so as it goes: nothing here may hear it.
SmtpClient::~SmtpClient() {
    m_socket.disconnect(this);
    m_socket.abort();
}

void SmtpClient::finish(const QString &error) {
    if (m_done)
        return;
    m_done = true;
    m_timer.stop();
    if (!error.isEmpty())
        m_socket.abort();
    else
        m_socket.disconnectFromHost();
    emit finished(error);
    deleteLater();
}
