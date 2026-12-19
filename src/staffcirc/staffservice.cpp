#include "staffservice.h"

#include <QHostAddress>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>
#include <QXmlStreamReader>

namespace {

// A request line and headers longer than this, or a body, is refused.
constexpr qsizetype MaxHeader = 16 * 1024;
constexpr qsizetype MaxBody = 16 * 1024;
// A connection that never finishes its request is dropped.
constexpr int IdleMs = 10000;
// Koha waits for setSecurity (the plugin asks synchronously); past this it
// gets an error rather than a hanging page.
constexpr int SecurityTimeoutMs = 8000;

QByteArray reason(int status) {
    switch (status) {
    case 200: return "OK";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 431: return "Request Header Fields Too Large";
    case 501: return "Not Implemented";
    case 504: return "Gateway Timeout";
    default: return "Error";
    }
}

QByteArray xmlText(const QString &text) { return text.toHtmlEscaped().toUtf8(); }

QByteArray errorXml(const QString &message) {
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<rfid><error>" + xmlText(message) + "</error></rfid>\n";
}

} // namespace

StaffService::StaffService(QObject *parent) : QObject(parent) {
    connect(&m_server, &QTcpServer::newConnection, this, &StaffService::accept);
}

StaffService::~StaffService() { close(); }

QString StaffService::originOf(const QUrl &url) {
    const QString scheme = url.scheme().toLower();
    if ((scheme != u"http" && scheme != u"https") || url.host().isEmpty())
        return {};
    const int port = url.port();
    const bool defaultPort = port == -1 || (scheme == u"http" && port == 80) || (scheme == u"https" && port == 443);
    return scheme + QStringLiteral("://") + url.host().toLower() + (defaultPort ? QString() : u':' + QString::number(port));
}

bool StaffService::listen(quint16 port, QString *error) {
    if (m_server.isListening() && m_server.serverPort() == port)
        return true;
    close();
    // Only this computer can connect.
    if (m_server.listen(QHostAddress::LocalHost, port))
        return true;
    if (error)
        *error = m_server.errorString();
    return false;
}

void StaffService::close() {
    m_server.close();
    const QList<QTcpSocket *> sockets = m_buffers.keys();
    m_buffers.clear();
    for (QTcpSocket *socket : sockets) {
        socket->abort();
        socket->deleteLater();
    }
    for (const Pending &pending : std::as_const(m_pending))
        if (pending.socket) {
            pending.socket->abort();
            pending.socket->deleteLater();
        }
    m_pending.clear();
}

void StaffService::accept() {
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        m_buffers.insert(socket, {});
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readFrom(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            m_buffers.remove(socket);
            socket->deleteLater();
        });
        QTimer::singleShot(IdleMs, socket, [this, socket] {
            // Still reading its request (an answered one is already closing).
            if (m_buffers.contains(socket))
                socket->abort();
        });
    }
}

void StaffService::readFrom(QTcpSocket *socket) {
    if (!m_buffers.contains(socket))
        return;
    QByteArray &buffer = m_buffers[socket];
    buffer += socket->readAll();
    const qsizetype headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        if (buffer.size() > MaxHeader) {
            m_buffers.remove(socket);
            respond(socket, 431, errorXml(QStringLiteral("Request too large.")), {});
        }
        return;
    }
    Request request;
    const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
    const QList<QByteArray> start = lines.value(0).trimmed().split(' ');
    if (start.size() != 3 || !start.at(2).startsWith("HTTP/1.")) {
        m_buffers.remove(socket);
        respond(socket, 400, errorXml(QStringLiteral("Not an HTTP request.")), {});
        return;
    }
    request.method = start.at(0).toUpper();
    request.path = start.at(1);
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon > 0)
            request.headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
    }
    if (request.headers.contains("transfer-encoding")) {
        m_buffers.remove(socket);
        respond(socket, 501, errorXml(QStringLiteral("Chunked requests aren't supported.")), {});
        return;
    }
    bool ok = true;
    const qsizetype length = request.headers.contains("content-length")
        ? request.headers.value("content-length").toLongLong(&ok) : 0;
    if (!ok || length < 0 || length > MaxBody) {
        m_buffers.remove(socket);
        respond(socket, 413, errorXml(QStringLiteral("Request too large.")), {});
        return;
    }
    if (buffer.size() < headerEnd + 4 + length)
        return;
    request.body = buffer.mid(headerEnd + 4, length);
    // One request per connection: the answer closes it.
    m_buffers.remove(socket);
    handle(socket, request);
}

void StaffService::handle(QTcpSocket *socket, const Request &request) {
    // DNS rebinding: a page on another site that resolves its own name to
    // 127.0.0.1 still sends that name as the Host.
    const QByteArray host = request.headers.value("host").toLower();
    const QByteArray port = QByteArray::number(m_server.serverPort());
    if (host != "127.0.0.1:" + port && host != "localhost:" + port) {
        respond(socket, 403, errorXml(QStringLiteral("Unknown host.")), {});
        return;
    }
    const QString origin = QString::fromLatin1(request.headers.value("origin")).trimmed().toLower();
    if (!origin.isEmpty() && !m_allowed.contains(origin)) {
        if (origin != u"null")
            emit refused(origin);
        respond(socket, 403, errorXml(QStringLiteral("This site may not use the reader. Allow it in Staff Circ in STACKS.")), {});
        return;
    }

    QByteArray path = request.path;
    if (const qsizetype query = path.indexOf('?'); query >= 0)
        path.truncate(query);
    path = QUrl::fromPercentEncoding(path).toLower().toUtf8();
    while (path.size() > 1 && path.endsWith('/'))
        path.chop(1);
    const QByteArray &method = request.method;

    if (method == "OPTIONS") {
        // CORS preflight: setSecurity sends XML, which needs one.
        QList<QPair<QByteArray, QByteArray>> headers{{"Access-Control-Allow-Methods", "GET, PUT, POST, OPTIONS"},
                                                     {"Access-Control-Max-Age", "600"}};
        static const QRegularExpression token(QStringLiteral("^[A-Za-z0-9\\-, ]*$"));
        const QByteArray asked = request.headers.value("access-control-request-headers");
        const bool plain = !asked.isEmpty() && token.match(QString::fromLatin1(asked)).hasMatch();
        headers.append(qMakePair(QByteArray("Access-Control-Allow-Headers"), plain ? asked : QByteArray("Content-Type")));
        // Chrome's Private Network Access preflight, for pages on other hosts.
        if (request.headers.value("access-control-request-private-network").toLower() == "true")
            headers.append(qMakePair(QByteArray("Access-Control-Allow-Private-Network"), QByteArray("true")));
        respond(socket, 204, {}, origin, headers);
        return;
    }
    if (path == "/mkstaffstationapi/getitems") {
        if (method != "GET" && method != "HEAD") {
            respond(socket, 405, errorXml(QStringLiteral("Use GET.")), origin, {{"Allow", "GET, HEAD, OPTIONS"}});
            return;
        }
        emit contacted(origin);
        respond(socket, 200, method == "HEAD" ? QByteArray() : itemsXml(), origin);
        return;
    }
    if (path == "/mkstaffstationapi/setsecurity") {
        if (method != "PUT" && method != "POST") {
            respond(socket, 405, errorXml(QStringLiteral("Use PUT.")), origin, {{"Allow", "PUT, POST, OPTIONS"}});
            return;
        }
        // <rfid><barcode>…</barcode><is_secure>true</is_secure></rfid>
        QString barcode;
        QString secureText;
        QXmlStreamReader xml(request.body);
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement)
                continue;
            const QString name = xml.name().toString().toLower();
            if (name == u"barcode")
                barcode = xml.readElementText().trimmed();
            else if (name == u"is_secure")
                secureText = xml.readElementText().trimmed().toLower();
        }
        const bool secure = secureText == u"true" || secureText == u"1";
        if (xml.hasError() || barcode.isEmpty() || (!secure && secureText != u"false" && secureText != u"0")) {
            respond(socket, 400, errorXml(QStringLiteral("Expected <rfid><barcode>…</barcode><is_secure>true or false</is_secure></rfid>.")),
                    origin);
            return;
        }
        emit contacted(origin);
        const int id = m_nextId++;
        m_pending.insert(id, Pending{socket, origin, barcode, secure});
        QTimer::singleShot(SecurityTimeoutMs, this, [this, id] {
            finishSecurity(id, false, tr("STACKS didn't hear back from the reader in time."));
        });
        emit securityRequested(id, barcode, secure, origin);
        return;
    }
    respond(socket, 404, errorXml(QStringLiteral("Not found.")), origin);
}

void StaffService::finishSecurity(int id, bool ok, const QString &message) {
    const auto it = m_pending.find(id);
    if (it == m_pending.end())
        return;
    const Pending pending = it.value();
    m_pending.erase(it);
    if (!pending.socket)
        return;
    const QByteArray body = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<rfid><barcode>" + xmlText(pending.barcode)
        + "</barcode><is_secure>" + (pending.secure ? "true" : "false") + "</is_secure><status>"
        + (ok ? "ok" : "error") + "</status><message>" + xmlText(message) + "</message></rfid>\n";
    respond(pending.socket, ok ? 200 : 409, body, pending.origin);
}

void StaffService::respond(QTcpSocket *socket, int status, const QByteArray &body, const QString &origin,
                           const QList<QPair<QByteArray, QByteArray>> &extraHeaders) {
    QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason(status) + "\r\n";
    if (!body.isEmpty())
        head += "Content-Type: application/xml; charset=utf-8\r\n";
    head += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    head += "Cache-Control: no-store\r\nConnection: close\r\n";
    if (!origin.isEmpty())
        head += "Access-Control-Allow-Origin: " + origin.toLatin1() + "\r\nVary: Origin\r\n";
    for (const auto &[name, value] : extraHeaders)
        head += name + ": " + value + "\r\n";
    socket->write(head + "\r\n" + body);
    socket->disconnectFromHost();
}

QByteArray StaffService::itemsXml() const {
    QByteArray xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<rfid><items>";
    for (const Item &item : m_items)
        xml += "<item><barcode>" + xmlText(item.barcode) + "</barcode><is_secure>"
             + (item.secure ? "true" : "false") + "</is_secure></item>";
    return xml + "</items></rfid>\n";
}
