#include <algorithm>

#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif
#include <QCryptographicHash>
#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QUrlQuery>
#include <QtTest>

#include "appearance.h"
#include "backend.h"
#include "credentials.h"
#include "feigprotocol.h"
#include "feigreader.h"
#include "inventory.h"
#include "inventorydata.h"
#include "kohaclient.h"
#include "releaseupdates.h"
#include "shelforder.h"
#include "simulatedtransport.h"
#include "sounds.h"
#include "staffcirc.h"
#include "staffservice.h"
#include "station.h"
#include "taginspection.h"
#include "tcptransport.h"
#include "tagformats.h"
#include "tagwriter.h"

using namespace tags;

namespace {

// A fictional barcode with a valid check digit.
const QString Barcode = QStringLiteral("31234000123453");

QVariantMap simulatorSettings(QVariantMap extra = {}) {
    QVariantMap settings = Backend::defaultSettings();
    settings.insert("reader", "simulator");
    for (auto it = extra.begin(); it != extra.end(); ++it)
        settings.insert(it.key(), it.value());
    return settings;
}

SimulatedTransport::Tag tagWith(const QByteArray &memory, quint8 afi = 0x9E) {
    SimulatedTransport::Tag tag = SimulatedTransport::makeTag("blank", 1);
    QByteArray padded = memory;
    padded.resize(tag.memory.size(), '\0');
    tag.memory = padded;
    tag.afi = afi;
    return tag;
}

// Items made by a Repeater aren't QObject children, so look through the item tree.
QQuickItem *findItem(QQuickItem *root, const QString &name) {
    if (!root)
        return nullptr;
    if (root->objectName() == name)
        return root;
    for (QQuickItem *child : root->childItems())
        if (QQuickItem *found = findItem(child, name))
            return found;
    return nullptr;
}

// Runs polls until a tag result arrives.
// Answer one release check on the fake GitHub API.
void respondToReleaseCheck(QTcpServer &server, const QByteArray &body, const QByteArray &status = "200 OK") {
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QByteArray request;
    QTRY_VERIFY(([&] {
        request += socket->readAll();
        return request.endsWith("\r\n\r\n");
    })());
    QVERIFY(request.startsWith("GET /repos/Ampleforth/Koha-STACKS/releases/latest "));
    QVERIFY(!request.toLower().contains("\r\nauthorization:"));
    socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "
                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    socket->disconnectFromHost();
}

QVariantMap pollForResult(Station &station) {
    QSignalSpy finished(&station, &Station::tagFinished);
    for (int i = 0; i < 6 && finished.isEmpty(); ++i)
        station.pollOnce();
    return finished.isEmpty() ? QVariantMap() : finished.last().first().toMap();
}

// One raw HTTP request to 127.0.0.1:port; the whole answer (the service
// closes the connection after it), or nothing when nobody listens.
QByteArray httpExchange(quint16 port, const QByteArray &request) {
    QTcpSocket socket;
    QByteArray response;
    QEventLoop loop;
    QObject::connect(&socket, &QTcpSocket::readyRead, &loop, [&] { response += socket.readAll(); });
    QObject::connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QObject::connect(&socket, &QTcpSocket::errorOccurred, &loop, [&](QAbstractSocket::SocketError error) {
        if (error != QAbstractSocket::RemoteHostClosedError)
            loop.quit();
    });
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    socket.connectToHost(QHostAddress::LocalHost, port);
    socket.write(request);
    loop.exec();
    return response + socket.readAll();
}

// A request as Koha's RFID plugin sends it from the staff interface.
QByteArray staffRequest(quint16 port, const QByteArray &method, const QByteArray &path, const QByteArray &origin,
                        const QByteArray &body = {}, const QByteArray &extra = {}, const QByteArray &host = {}) {
    QByteArray request = method + ' ' + path + " HTTP/1.1\r\nHost: "
                       + (host.isEmpty() ? "127.0.0.1:" + QByteArray::number(port) : host) + "\r\n";
    if (!origin.isEmpty())
        request += "Origin: " + origin + "\r\n";
    if (!body.isEmpty())
        request += "Content-Type: text/xml\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
    return httpExchange(port, request + extra + "\r\n" + body);
}

int httpStatus(const QByteArray &response) { return response.split(' ').value(1).toInt(); }

QByteArray httpHeader(const QByteArray &response, const QByteArray &name) {
    for (const QByteArray &line : response.left(response.indexOf("\r\n\r\n")).split('\n'))
        if (line.toLower().startsWith(name.toLower() + ':'))
            return line.mid(name.size() + 1).trimmed();
    return {};
}

QByteArray httpBody(const QByteArray &response) { return response.mid(response.indexOf("\r\n\r\n") + 4); }

quint16 freePort() {
    QTcpServer probe;
    probe.listen(QHostAddress::LocalHost, 0);
    return probe.serverPort();
}

// The credential store every test uses, in memory, so none touches the real
// one. available = false stands for a store that can't be reached.
class MemoryCredentials final : public CredentialStore {
public:
    std::optional<QString> read(const QString &service, const QString &account) override {
        if (!available || !secrets.contains(service + u'/' + account))
            return std::nullopt;
        return secrets.value(service + u'/' + account);
    }
    bool write(const QString &service, const QString &account, const QString &secret) override {
        if (available)
            secrets.insert(service + u'/' + account, secret);
        return available;
    }
    bool remove(const QString &service, const QString &account) override {
        if (available)
            secrets.remove(service + u'/' + account);
        return available;
    }
    QMap<QString, QString> secrets;
    bool available = true;
};

MemoryCredentials &testCredentials() {
    static MemoryCredentials store;
    return store;
}

} // namespace

// A FEIG reader on the network, answering on a local port from its own
// thread. Replies go out in two pieces, as they can over Wi-Fi.
class FakeNetworkReader : public QObject {
    Q_OBJECT
public:
    SimulatedTransport reader;

    FakeNetworkReader() {
        reader.open(nullptr);
        moveToThread(&m_thread);
        m_thread.start();
        QMetaObject::invokeMethod(this, &FakeNetworkReader::listen, Qt::BlockingQueuedConnection);
    }
    ~FakeNetworkReader() override {
        QMetaObject::invokeMethod(this, [this] { delete m_server; m_server = nullptr; }, Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
    quint16 port() const { return m_port; }

private:
    void listen() {
        m_server = new QTcpServer;
        m_server->listen(QHostAddress::LocalHost, 0);
        m_port = m_server->serverPort();
        connect(m_server, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *socket = m_server->nextPendingConnection();
            socket->setParent(m_server);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                m_buffer += socket->readAll();
                for (int length = feig::frameLength(m_buffer); length > 0 && m_buffer.size() >= length;
                     length = feig::frameLength(m_buffer)) {
                    const QByteArray reply = reader.transceive(m_buffer.left(length), nullptr, nullptr);
                    m_buffer.remove(0, length);
                    if (reply.isEmpty())
                        continue;
                    socket->write(reply.left(3));
                    socket->flush();
                    QThread::msleep(15);
                    socket->write(reply.mid(3));
                    socket->flush();
                }
            });
        });
    }

    QThread m_thread;
    QTcpServer *m_server = nullptr;
    QByteArray m_buffer;
    quint16 m_port = 0;
};

// Koha's staff login page and REST API, as much of them as STACKS uses, on a
// local port.
class FakeKoha : public QObject {
    Q_OBJECT
public:
    QList<QJsonObject> items;
    int throttle = 0;          // answer this many item requests with 429 first
    int logins = 0;            // login forms received
    int itemRequests = 0;
    QString password = "p+ss/= &wörd";
    QString otp;               // when set, the login asks for this code
    bool oldForm = false;      // field names from before Koha 24.05, no token
    bool noPermission = false; // the account isn't staff
    bool singleSignOn = false; // the login page redirects elsewhere
    QByteArray blocks;         // Cloudflare blocks requests with this method
    int tooFast = 0;           // Cloudflare answers this many login forms with its rate limit's challenge
    QList<qint64> times;       // when each request came
    bool apiRefuses = false;   // the REST API doesn't take the session
    QString session;           // the signed-in cookie's value; clear it to end the session
    QStringList loggedOut;     // sessions ended with logout.x
    QStringList filters;       // each item request's q
    QStringList locationLibraries; // x-koha-library on each LOC request
    QStringList embeds;        // x-koha-embed on each item request
    QList<QPair<QString, QJsonObject>> updates; // each item PUT: path and body
    bool refuseUpdates = false; // answer item PUTs as a key without edit_items

    FakeKoha() {
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                socket->setParent(this);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
            }
        });
    }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort()); }

    static QJsonObject item(int id, const QString &barcode, const QString &callNumber) {
        return {{"item_id", id}, {"biblio_id", 100 + id}, {"external_id", barcode}, {"callnumber", callNumber},
                {"call_number_sort", callNumber}, {"home_library_id", "MAIN"}, {"holding_library_id", "MAIN"},
                {"location", "FIC"}, {"permanent_location", "FIC"}, {"withdrawn", 0}, {"lost_status", 0},
                {"damaged_status", 0}, {"not_for_loan_status", 0}, {"restricted_status", 0},
                {"checked_out_date", QJsonValue()}, {"extended_subfields", QJsonValue()},
                {"biblio", QJsonObject{{"title", "The Quiet Harbor :"}, {"subtitle", "a novel /"}, {"author", "Baker, Ada."}}}};
    }

private:
    void read(QTcpSocket *socket) {
        QByteArray &buffer = m_buffers[socket];
        buffer += socket->readAll();
        const qsizetype end = buffer.indexOf("\r\n\r\n");
        if (end < 0)
            return;
        const QList<QByteArray> lines = buffer.left(end).split('\n');
        QHash<QByteArray, QByteArray> headers;
        for (const QByteArray &line : lines.mid(1)) {
            const qsizetype colon = line.indexOf(':');
            headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
        }
        const qsizetype length = headers.value("content-length").toLongLong();
        if (buffer.size() < end + 4 + length)
            return;
        const QList<QByteArray> request = lines.first().trimmed().split(' ');
        const QByteArray body = buffer.mid(end + 4, length);
        m_buffers.remove(socket);
        respond(socket, request.value(0), QUrl(QString::fromLatin1(request.value(1))), headers, body);
    }

    void send(QTcpSocket *socket, int status, const QJsonValue &json, const QByteArray &extra = {}) {
        const QByteArray body = json.isArray() ? QJsonDocument(json.toArray()).toJson(QJsonDocument::Compact)
                                               : QJsonDocument(json.toObject()).toJson(QJsonDocument::Compact);
        socket->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\nContent-Length: "
                      + QByteArray::number(body.size()) + "\r\nConnection: close\r\n" + extra + "\r\n" + body);
        socket->disconnectFromHost();
    }

    void sendPage(QTcpSocket *socket, const QByteArray &html, const QByteArray &cookie = {}) {
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=UTF-8\r\nContent-Length: "
                      + QByteArray::number(html.size()) + "\r\nConnection: close\r\n"
                      + (cookie.isEmpty() ? QByteArray() : "Set-Cookie: CGISESSID=" + cookie + "; path=/; HttpOnly; SameSite=Lax\r\n")
                      + "\r\n" + html);
        socket->disconnectFromHost();
    }

    // The markup of Koha's auth.tt, cut down.
    QByteArray loginPage(const QByteArray &error, bool code = false) const {
        const QByteArray hidden = oldForm ? QByteArray()
            : QByteArray("<input type=\"hidden\" name=\"csrf_token\" value=\"tok+en,1\" />\n<input type=\"hidden\" name=\"login_op\" value=\"cud-login\" />");
        const QByteArray prefix = oldForm ? "" : "login_";
        return "<html><body id=\"main_auth\" class=\"main_main-auth\"><div id=\"login\">"
             + (error.isEmpty() ? QByteArray() : "<div id=\"login_error\"><strong>Error: </strong>" + error + "</div>")
             + "<form action=\"/cgi-bin/koha/mainpage.pl\" method=\"post\" name=\"loginform\" id=\"loginform\">" + hidden
             + "<input type=\"hidden\" name=\"koha_login_context\" value=\"intranet\" />"
             + (code ? QByteArray("<input type=\"text\" name=\"otp_token\" id=\"otp_token\" value=\"\" />")
                     : "<input type=\"text\" name=\"" + prefix + "userid\" id=\"userid\" value=\"\" />"
                       "<input type=\"password\" name=\"" + prefix + "password\" id=\"password\" value=\"\" />"
                       "<select name=\"branch\"><option value=\"\">My library</option></select>")
             + "<input type=\"submit\" value=\"Log in\" /></form></div></body></html>";
    }

    void staffPage(QTcpSocket *socket, const QByteArray &method, const QUrl &url, const QByteArray &cookies, const QByteArray &body) {
        if (singleSignOn) {
            socket->write("HTTP/1.1 303 See Other\r\nLocation: https://login.example.org/\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            return socket->disconnectFromHost();
        }
        if (url.query() == u"logout.x=1") {
            loggedOut << QString::fromLatin1(cookies).section("CGISESSID=", 1).section(';', 0, 0);
            session.clear();
            return sendPage(socket, loginPage({}), "anon-2");
        }
        if (method == "GET")
            return sendPage(socket, loginPage({}), "anon-1");
        ++logins;
        QHash<QString, QString> form;
        for (const QByteArray &field : body.split('&')) {
            const auto decode = [](QByteArray text) { return QUrl::fromPercentEncoding(text.replace('+', ' ')); };
            form.insert(decode(field.left(field.indexOf('='))), decode(field.mid(field.indexOf('=') + 1)));
        }
        // As Koha::Middleware::CSRF.
        if (!oldForm && (form.value("csrf_token") != u"tok+en,1" || form.value("login_op") != u"cud-login" || !cookies.contains("CGISESSID=")))
            return send(socket, 403, QJsonObject{});
        const QByteArray home = "<html><body id=\"main_intranet-main\"><span class=\"loggedinusername 0\" data-loggedinusername=\"ada\">ada</span>"
                                "<span class=\"logged-in-branch-name\" data-logged-in-branch-name=\"Main\">Main Library</span></body></html>";
        if (form.contains("otp_token")) {
            if (form.value("otp_token") != otp || !cookies.contains("CGISESSID=waiting"))
                return sendPage(socket, loginPage("Invalid two-factor code", true));
            session = QStringLiteral("staff-%1").arg(logins);
            return sendPage(socket, home, session.toLatin1());
        }
        const QString prefix = oldForm ? QString() : QStringLiteral("login_");
        if (form.value(prefix + "userid") != u"ada" || form.value(prefix + "password") != password)
            return sendPage(socket, loginPage("Invalid username or password"), "anon-3");
        if (noPermission)
            return sendPage(socket, loginPage("You do not have permission to access this page."), "patron-1");
        if (!otp.isEmpty())
            return sendPage(socket, loginPage({}, true), "waiting");
        session = QStringLiteral("staff-%1").arg(logins);
        sendPage(socket, home, session.toLatin1());
    }

    void respond(QTcpSocket *socket, const QByteArray &method, const QUrl &url, const QHash<QByteArray, QByteArray> &headers,
                 const QByteArray &body) {
        const QString path = url.path();
        const QByteArray cookies = headers.value("cookie");
        times << QDateTime::currentMSecsSinceEpoch();
        if (method == "POST" && tooFast > 0) {
            --tooFast;
            socket->write("HTTP/1.1 429 X\r\nServer: cloudflare\r\nCF-RAY: slow1-XYZ\r\ncf-mitigated: challenge\r\nContent-Type: text/html\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            return socket->disconnectFromHost();
        }
        if (method == blocks) {
            const QByteArray page = "<html><title>Attention Required! | Cloudflare</title><div id=\"cf-wrapper\"><div id=\"cf-error-details\"></div></div></html>";
            socket->write("HTTP/1.1 403 X\r\nServer: cloudflare\r\nCF-RAY: abc123-XYZ\r\nContent-Type: text/html\r\nContent-Length: "
                          + QByteArray::number(page.size()) + "\r\nConnection: close\r\n\r\n" + page);
            return socket->disconnectFromHost();
        }
        if (path == u"/cgi-bin/koha/mainpage.pl")
            return staffPage(socket, method, url, cookies, body);
        if (path == u"/api/v1/auth/otp/token_delivery")
            return send(socket, 200, QJsonObject{{"access_token", "x"}});
        if (apiRefuses || session.isEmpty() || !cookies.contains("CGISESSID=" + session.toLatin1()) || headers.contains("authorization"))
            return send(socket, 401, QJsonObject{{"error", "Authentication failure."}});
        const QUrlQuery query(url);
        static const QRegularExpression itemPath(QStringLiteral("^/api/v1/biblios/(\\d+)/items/(\\d+)$"));
        if (const auto match = itemPath.match(path); match.hasMatch()) {
            if (method != "PUT")
                return send(socket, 404, QJsonObject{{"errors", QJsonArray{QJsonObject{{"message", "Not Found."}}}}});
            updates.append({path, QJsonDocument::fromJson(body).object()});
            if (refuseUpdates)
                return send(socket, 403, QJsonObject{{"error", "Authorization failure. Missing required permission(s)."}});
            for (const QJsonObject &item : std::as_const(items))
                if (item.value("item_id").toInteger() == match.captured(2).toLongLong())
                    return send(socket, 200, item);
            return send(socket, 404, QJsonObject{{"error", "Item not found"}, {"error_code", "not_found"}});
        }
        if (path == u"/api/v1/items") {
            ++itemRequests;
            if (throttle > 0) {
                --throttle;
                return send(socket, 429, QJsonObject{{"error", "Too many requests"}});
            }
            const QString q = query.queryItemValue("q", QUrl::FullyDecoded);
            filters << q;
            embeds << QString::fromUtf8(headers.value("x-koha-embed"));
            if (const QJsonValue barcode = QJsonDocument::fromJson(q.toUtf8()).object().value("external_id"); barcode.isString()) {
                QJsonArray matches;
                for (const QJsonObject &item : std::as_const(items))
                    if (item.value("external_id") == barcode)
                        matches.append(item);
                return send(socket, 200, matches);
            }
            qint64 after = 0;
            for (const QJsonValue &part : QJsonDocument::fromJson(q.toUtf8()).object().value("-and").toArray())
                after = qMax(after, part.toObject().value("item_id").toObject().value(">").toInteger());
            const int perPage = query.queryItemValue("_per_page").toInt();
            QJsonArray page;
            for (const QJsonObject &item : std::as_const(items))
                if (item.value("item_id").toInteger() > after && page.size() < perPage)
                    page.append(item);
            return send(socket, 200, page, "X-Total-Count: " + QByteArray::number(items.size()) + "\r\n");
        }
        auto values = [](std::initializer_list<std::pair<const char *, const char *>> list) {
            QJsonArray array;
            for (const auto &[value, description] : list)
                array.append(QJsonObject{{"value", value}, {"description", description}});
            return array;
        };
        if (path == u"/api/v1/libraries")
            return send(socket, 200, QJsonArray{QJsonObject{{"library_id", "MAIN"}, {"name", "Main Library"}},
                                                QJsonObject{{"library_id", "EAST"}, {"name", "Eastside Branch"}}},
                        "X-Total-Count: 2\r\n");
        if (path == u"/api/v1/authorised_value_categories/LOC/authorised_values") {
            locationLibraries << QString::fromUtf8(headers.value("x-koha-library"));
            return send(socket, 200, values({{"FIC", "FIC - Fiction"}, {"", "(blank)"}, {"AFIC", "AFIC - Adult Fiction"}}));
        }
        if (path == u"/api/v1/authorised_value_categories/CCODE/authorised_values")
            return send(socket, 200, values({{"BK", "Books"}}));
        if (path == u"/api/v1/authorised_value_categories/LOST/authorised_values")
            return send(socket, 200, values({{"1", "Lost"}, {"2", "Long overdue (lost)"}}));
        if (path == u"/api/v1/authorised_value_categories/WITHDRAWN/authorised_values")
            return send(socket, 403, QJsonObject{{"error", "Forbidden"}});
        if (path == u"/api/v1/item_types")
            return send(socket, 200, QJsonArray{QJsonObject{{"item_type_id", "BOOK"}, {"description", "Book"}}});
        send(socket, 404, QJsonObject{{"error", "Not found"}});
    }

    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
};

// Signs in to the fake Koha, as a librarian would.
bool signInTo(KohaSession &session, const FakeKoha &koha) {
    session.setBaseUrl(koha.url());
    session.signIn("ada", koha.password);
    return QTest::qWaitFor([&session] { return session.signedIn(); }, 5000);
}

class StacksTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("StacksStyle");
        QGuiApplication::styleHints()->setUseHoverEffects(true); // as main.cpp does
        setSystemCredentialsForTests(&testCredentials());
    }

    // STACKS 1.2 and earlier kept a Koha API key: it's removed, from the
    // credential store and from settings.json (1.0.0).
    void removesOldApiKey() {
        MemoryCredentials &store = testCredentials();
        store.secrets.clear();
        store.available = true;
        QTemporaryDir dir;
        const QString settingsPath = dir.filePath("settings.json");
        auto fileText = [&settingsPath] {
            QFile file(settingsPath);
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        auto writeFile = [&settingsPath](const QByteArray &json) {
            QFile file(settingsPath);
            return file.open(QIODevice::WriteOnly) && file.write(json) == json.size();
        };
        const QByteArray name = R"(["koha","https://koha.example.org","stacks"])";
        const QString account = QString::fromLatin1(QCryptographicHash::hash(name, QCryptographicHash::Sha256).toHex());
        const QByteArray old = R"({"kohaUrl": "https://koha.example.org", "kohaClientId": "stacks", "kohaSecretSaved": true, "sounds": false})";
        QVERIFY(store.write("Koha", account, "s3cret"));
        QVERIFY(store.write("SIP", "other", "kept"));
        QVERIFY(writeFile(old));
        // Not while the store is locked: next time.
        store.available = false;
        {
            Backend backend(dir.path());
            QVERIFY(backend.status().contains("API key"));
            QVERIFY(fileText().contains("kohaSecretSaved"));
        }
        store.available = true;
        {
            Backend backend(dir.path());
            QCOMPARE(store.secrets.size(), 1);
            QVERIFY(store.secrets.firstKey().startsWith("SIP/"));
            QVERIFY(!fileText().contains("kohaClientId"));
            QVERIFY(!fileText().contains("kohaSecretSaved"));
            // The address and the other settings stay.
            QCOMPARE(backend.settings().value("kohaUrl").toString(), QString("https://koha.example.org"));
            QCOMPARE(backend.settings().value("sounds").toBool(), false);
            QCOMPARE(backend.koha()->state(), QString("out"));
            QVERIFY(backend.inventory()->kohaConfigured());
            QVERIFY(backend.labels()->kohaConfigured());
            QVERIFY(!backend.saveSettings({{"kohaUrl", "http://koha.example.org"}}));
            QVERIFY(backend.status().contains("https"));
        }
        const QByteArray plain = R"({"kohaUrl": "https://koha.example.org", "kohaClientId": "stacks", "kohaClientSecret": "old-secret"})";
        QVERIFY(writeFile(plain));
        {
            Backend backend(dir.path());
            QVERIFY(!fileText().contains("old-secret"));
        }
        store.secrets.clear();
        // A Koha reached over plain http never gets a password.
        QVERIFY(KohaClient::plainHttp("http://koha.example.org"));
        QVERIFY(KohaClient::plainHttp("HTTP://koha.example.org:8080/cgi-bin/koha/mainpage.pl"));
        QVERIFY(!KohaClient::plainHttp("https://koha.example.org"));
        QVERIFY(!KohaClient::plainHttp("http://127.0.0.1:8080"));
        QVERIFY(!KohaClient::plainHttp("http://localhost"));
        QVERIFY(KohaClient::normalizeBaseUrl("http://koha.example.org").isEmpty());
        QCOMPARE(KohaClient::normalizeBaseUrl("koha.example.org/cgi-bin"), QString("https://koha.example.org"));
        QCOMPARE(KohaClient::normalizeBaseUrl("http://127.0.0.1:8080"), QString("http://127.0.0.1:8080"));
    }

    void kohaSignsIn() {
        FakeKoha koha;
        KohaSession session;
        QCOMPARE(session.state(), QString("none"));
        session.signIn("ada", "x");
        QVERIFY(session.message().contains("address"));
        session.setBaseUrl(koha.url() + "/cgi-bin/koha/mainpage.pl");
        QCOMPARE(session.state(), QString("out"));
        QSignalSpy signedIn(&session, &KohaSession::signedInChanged);

        // A wrong password is sent once, and Koha's own words are shown.
        session.signIn("ada", "wrong");
        QCOMPARE(session.state(), QString("working"));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), QString("out"), 5000);
        QCOMPARE(session.message(), QString("Koha didn't accept the sign-in: Invalid username or password"));
        QCOMPARE(koha.logins, 1);
        QVERIFY(signedIn.isEmpty());

        // Every character of the password arrives, and Koha names the user.
        session.signIn(" ada ", koha.password);
        QTRY_VERIFY_WITH_TIMEOUT(session.signedIn(), 5000);
        QCOMPARE(session.user(), QString("ada"));
        QCOMPARE(session.library(), QString("Main Library"));
        QVERIFY(session.message().isEmpty());
        QCOMPARE(signedIn.size(), 1);

        // Signing out ends Koha's session too.
        const QString cookie = koha.session;
        session.signOut();
        QVERIFY(!session.signedIn());
        QTRY_COMPARE_WITH_TIMEOUT(koha.loggedOut, QStringList{cookie}, 5000);

        // Two-factor codes: a wrong one can be tried again.
        koha.otp = "123456";
        session.signIn("ada", koha.password);
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), QString("code"), 5000);
        session.emailCode();
        QTRY_VERIFY_WITH_TIMEOUT(session.message().contains("emailed"), 5000);
        session.submitCode("000000");
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), QString("code"), 5000);
        QCOMPARE(session.message(), QString("Invalid two-factor code"));
        session.submitCode("123 456");
        QTRY_VERIFY_WITH_TIMEOUT(session.signedIn(), 5000);
        koha.otp.clear();

        // An answer to an earlier sign-in's request doesn't end this one.
        session.expire(session.serial() - 1);
        QVERIFY(session.signedIn());
        session.expire(session.serial());
        QCOMPARE(session.state(), QString("out"));
        QCOMPARE(session.user(), QString("ada")); // to sign in again
        QVERIFY(session.message().contains("ended"));

        // Given up on the way.
        session.signIn("ada", koha.password);
        session.cancelSignIn();
        QCOMPARE(session.state(), QString("out"));
        QTest::qWait(100);
        QVERIFY(!session.signedIn());

        // Koha before 24.05 has other field names and no token.
        koha.oldForm = true;
        QVERIFY(signInTo(session, koha));
        koha.oldForm = false;
        // Another address is another Koha.
        session.setBaseUrl("https://other.example.org");
        QCOMPARE(session.state(), QString("out"));
        QVERIFY(session.user().isEmpty());

        // Accounts and sites it can't sign in to.
        session.setBaseUrl(koha.url());
        auto refusal = [&] {
            session.signIn("ada", koha.password);
            return QTest::qWaitFor([&session] { return session.state() == u"out"; }, 5000) ? session.message() : QString("still " + session.state());
        };
        koha.noPermission = true;
        QVERIFY(refusal().contains("permission"));
        koha.noPermission = false;
        koha.apiRefuses = true;
        QVERIFY(refusal().contains("REST API"));
        koha.apiRefuses = false;
        koha.singleSignOn = true;
        QVERIFY(refusal().contains("single sign-on"));
        koha.singleSignOn = false;

        // A firewall's block says where it happened, and isn't tried again.
        koha.blocks = "POST";
        koha.times.clear();
        QTemporaryDir logs;
        session.setLogPath(logs.filePath("log"));
        const QString blocked = refusal();
        QFile log(logs.filePath("log"));
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QString noted = QString::fromUtf8(log.readAll());
        QCOMPARE(noted.count(u'\n'), 2);
        QVERIFY2(noted.contains("HTTP 403") && noted.contains("cf-ray=abc123-XYZ"), qPrintable(noted));
        for (const QString &secret : {koha.password, QString("ada"), QString("anon-1"), QString("tok+en")})
            QVERIFY2(!noted.contains(secret), qPrintable(noted));
        QVERIFY2(blocked.contains("sending the sign-in") && blocked.contains("abc123-XYZ"), qPrintable(blocked));
        QCOMPARE(koha.times.size(), 2);
        koha.blocks.clear();

        // Its rate limit: not tried again, and Koha's own page is the way in.
        koha.tooFast = 5;
        QVERIFY(refusal().contains("slow1-XYZ"));
        QCOMPARE(koha.tooFast, 4);
        QVERIFY(session.needsBrowser());
        koha.tooFast = 0;
        QVERIFY(signInTo(session, koha));
        QVERIFY(!session.needsBrowser());
        session.signOut();
        // A session from the browser: only a cookie Koha takes counts.
        session.adopt("not-a-session", "ada", "Main Library");
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), QString("out"), 5000);
        koha.session = "from-browser";
        session.adopt("from-browser", "ada", "Main Library");
        QTRY_VERIFY_WITH_TIMEOUT(session.signedIn(), 5000);
        QCOMPARE(session.library(), QString("Main Library"));
        session.signOut();
        QTRY_VERIFY_WITH_TIMEOUT(koha.loggedOut.contains("from-browser"), 5000);

        // Every request to Koha, from any module, keeps its distance.
        session.setGap(300);
        koha.times.clear();
        KohaClient client;
        client.setSession(&session);
        client.setPacing(0, 10);
        QVERIFY(signInTo(session, koha));
        client.lookupBarcode("123");
        QTRY_VERIFY_WITH_TIMEOUT(koha.times.size() >= 4, 5000);
        for (int i = 1; i < koha.times.size(); ++i)
            QVERIFY2(koha.times[i] - koha.times[i - 1] >= 250, qPrintable(QString::number(koha.times[i] - koha.times[i - 1])));
        QVERIFY(koha.times[1] - koha.times[0] >= 850); // the form waits longer
    }

    // The whole way: the form is stopped by Cloudflare, the browser opens on
    // Koha's page, someone signs in there, and STACKS carries on.
    void windowSignsInWithBrowser() {
#ifdef Q_OS_UNIX
        if (geteuid() == 0)
            QSKIP("Chromium doesn't run as root.");
#endif
        FakeKoha koha;
        QTemporaryDir folder;
        Backend backend(folder.path());
        QVERIFY(backend.saveSettings({{"reader", "simulator"}, {"kohaUrl", koha.url()}}));
        ReleaseUpdates updates;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        auto *dialog = window->findChild<QObject *>("signInDialog");
        const auto find = [&](const QString &name) { return window->findChild<QObject *>(name); };
        const auto view = [&]() -> QObject * {
            QList<QQuickItem *> items{window->contentItem()};
            while (!items.isEmpty()) {
                QQuickItem *item = items.takeFirst();
                if (item->objectName() == u"kohaView")
                    return item;
                items += item->childItems();
            }
            return nullptr;
        };
        QMetaObject::invokeMethod(dialog, "start", Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!dialog->property("browser").toBool());
        koha.tooFast = 1;
        find("signInUser")->setProperty("text", "ada");
        find("signInPassword")->setProperty("text", koha.password);
        QMetaObject::invokeMethod(find("signInButton"), "clicked");
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("browser").toBool(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(view(), 10000);
        const auto submit = [&](const QString &password) {
            const QString script = QStringLiteral("document.getElementById('userid').value='ada';"
                "document.getElementById('password').value='%1';document.getElementById('loginform').submit();").arg(password);
            QMetaObject::invokeMethod(view(), "runJavaScript", Q_ARG(QString, script));
        };
        QTRY_VERIFY_WITH_TIMEOUT(view()->property("loadProgress").toInt() == 100 && !view()->property("loading").toBool(), 20000);
        QCOMPARE(koha.logins, 0);
        submit("wrong");
        QTRY_COMPARE_WITH_TIMEOUT(koha.logins, 1, 10000);
        QTest::qWait(1000);
        QVERIFY(!backend.koha()->signedIn());
        QVERIFY(dialog->property("opened").toBool());
        if (const QString shots = qEnvironmentVariable("STACKS_TEST_SHOTS"); !shots.isEmpty())
            window->grabWindow().save(QDir(shots).filePath("browser.png"));
        submit(koha.password);
        QTRY_VERIFY_WITH_TIMEOUT(backend.koha()->signedIn(), 10000);
        QCOMPARE(backend.koha()->user(), QString("ada"));
        QCOMPARE(backend.koha()->library(), QString("Main Library"));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QTRY_VERIFY(!view()); // the browser is gone
        // Next time it opens on that page at once; another server doesn't.
        QCOMPARE(backend.settings().value("kohaBrowserUrl").toString(), koha.url());
        backend.koha()->signOut();
        QMetaObject::invokeMethod(dialog, "start", Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()));
        QTRY_VERIFY(dialog->property("browser").toBool());
        QMetaObject::invokeMethod(find("browserChangeServer"), "clicked");
        QVERIFY(!dialog->property("browser").toBool());
        QVERIFY(dialog->property("editServer").toBool());
        QMetaObject::invokeMethod(dialog, "close");
    }

    // The real store: Windows Credential Manager, or the desktop keyring on
    // Linux when STACKS_TEST_KEYRING is set (it would use the user's own).
    void platformCredentialStore() {
#ifndef Q_OS_WIN
        if (!qEnvironmentVariableIsSet("STACKS_TEST_KEYRING"))
            QSKIP("Set STACKS_TEST_KEYRING to try the desktop keyring.");
#endif
        CredentialStore &store = platformCredentials();
        const QString service = QStringLiteral("Tests");
        const QString account = QStringLiteral("stacks-test-%1").arg(QCoreApplication::applicationPid());
        const QString secret = QStringLiteral("p\u00e4ssw\u00f6rd +/= %&");
        if (!store.write(service, account, secret))
            QSKIP("No credential store here.");
        QCOMPARE(store.read(service, account).value_or(QString()), secret);
        QVERIFY(store.write(service, account, "second"));
        QCOMPARE(store.read(service, account).value_or(QString()), QString("second"));
        QVERIFY(store.remove(service, account));
        QVERIFY(!store.read(service, account));
        QVERIFY(store.remove(service, account)); // nothing left is fine
    }

    void crc() {
        QCOMPARE(feig::crc16("123456789"), quint16(0x6F91));
        QCOMPARE(feig::buildRequest(0xFF, 0x65, {}).toHex(), QByteArray("05ff65e5cb"));
        QCOMPARE(feig::buildRequest(0xFF, 0xB0, QByteArray::fromHex("0100")).toHex(), QByteArray("07ffb001001c56"));
    }

    void frames() {
        const QByteArray reply = feig::buildResponse(0x00, 0xB0, 0x00, QByteArray::fromHex("01AB"));
        const auto frame = feig::parseResponse(reply);
        QVERIFY(frame);
        QCOMPARE(frame->command, quint8(0xB0));
        QCOMPARE(frame->status, quint8(0));
        QCOMPARE(frame->data, QByteArray::fromHex("01AB"));

        QByteArray corrupt = reply;
        corrupt[4] = char(0x02);
        QString error;
        QVERIFY(!feig::parseResponse(corrupt, &error));
        QVERIFY(error.contains("checksum"));

        // Long frames switch to the advanced protocol.
        const QByteArray big = feig::buildResponse(0x00, 0xB0, 0x00, QByteArray(300, 'x'));
        QCOMPARE(quint8(big[0]), quint8(0x02));
        QCOMPARE(feig::frameLength(big), int(big.size()));
        QCOMPARE(feig::parseResponse(big)->data.size(), 300);
    }

    void checkDigit() {
        QVERIFY(checkDigitValid(Barcode));
        QVERIFY(!checkDigitValid("31234000123454"));
        QCOMPARE(checkDigitFor("3123400012345"), QChar('3'));
        BarcodeRules rules;
        QVERIFY(barcodeProblem(Barcode, rules).isEmpty());
        QVERIFY(barcodeProblem("3123400012345", rules).contains("13 characters"));
        rules.prefix = "4";
        QVERIFY(barcodeProblem(Barcode, rules).contains("start with"));
    }

    void itg16() {
        const QByteArray memory = encodeItg16(Barcode, 0x00);
        QCOMPARE(memory.mid(4, 14), Barcode.toLatin1());
        QCOMPARE(decodeItg16(memory, {0x00, 0x10, 0x16}), std::optional<QString>(Barcode));
        QCOMPARE(decodeItg16(memory, {0x10, 0x16}), std::nullopt);
        QCOMPARE(decodeItg16(encodeItg16(Barcode, 0x16), {0x00, 0x10, 0x16}), std::optional<QString>(Barcode));
        QByteArray binary = memory;
        binary[6] = char(0x05);
        QCOMPARE(decodeItg16(binary, {0x00}), std::nullopt);
    }

    void techLogic() {
        for (const bool seven : {false, true}) {
            for (const bool finalChar : {false, true}) {
                const QByteArray memory = encodeTechLogic(Barcode, seven, finalChar);
                QVERIFY(memory.left(12).count('\0') == 12);
                bool found = false;
                for (const auto &candidate : techLogicCandidates(memory))
                    found = found || (candidate.itemId == Barcode && candidate.sevenBytes == seven
                                      && candidate.finalCharacter == finalChar);
                QVERIFY2(found, qPrintable(QString("seven=%1 final=%2").arg(seven).arg(finalChar)));
            }
        }
        // Explicit 6.5-byte layout with final character, as BiblioChip DM143
        // reads it with BitShift=1: value = number << 6 | code('3' = 4).
        const QByteArray memory = encodeTechLogic(Barcode, false, true);
        const quint64 value = 3123400012345ULL << 6 | 4;
        QCOMPARE(quint8(memory[19]), quint8(value & 0xff));
        QCOMPARE(quint8(memory[13]), quint8((value >> 48) & 0x0f));

        DecodeSettings settings;
        const Reading reading = identify(memory, settings);
        QCOMPARE(reading.format, Format::TechLogic);
        QCOMPARE(reading.itemId, Barcode);
        QVERIFY2(reading.problem.isEmpty(), qPrintable(reading.problem));
        QVERIFY(reading.detail.contains("6.5"));
        QVERIFY(reading.detail.contains("final"));

        // Leading zeros are lost in the number and restored to the length.
        const QString zero = QStringLiteral("0123400012345") + checkDigitFor("0123400012345");
        const Reading padded = identify(encodeTechLogic(zero, false, false), settings);
        QCOMPARE(padded.itemId, zero);

        // Its security is in the AFI, as ITG 16's is: 00 off, 01 on. On other
        // tags 00 is no AFI.
        QVERIFY(afiOnLoan(AfiSecurityOff, 0xC2, Format::TechLogic));
        QVERIFY(!afiOnLoan(AfiSecurityOn, 0xC2, Format::TechLogic));
        QVERIFY(afiOnLoan(AfiSecurityOff, 0xC2, Format::Itg16));
        QVERIFY(!afiOnLoan(AfiSecurityOn, 0xC2, Format::Itg16));
        QVERIFY(!afiOnLoan(0x00, 0xC2, Format::ThreeM));
        // Saved keys and names lead back to the format.
        QCOMPARE(formatFromKey(formatKey(Format::Itg16)), Format::Itg16);
        QCOMPARE(formatFromName(formatName(Format::TechLogic)), Format::TechLogic);
        QCOMPARE(formatFromKey("nonsense"), Format::Unknown);
        QVERIFY(afiOnLoan(0xC2, 0xC2, Format::TechLogic)); // given ISO's values earlier
        QVERIFY(!afiOnLoan(0x00, 0xC2, Format::Iso28560));
    }

    void techLogicChosenLayout() {
        DecodeSettings settings;
        settings.techLogicLayout = TechLogicLayout::SevenBytes;
        settings.finalCharacter = FinalCharacter::Off;
        const Reading reading = identify(encodeTechLogic(Barcode, true, false), settings);
        QCOMPARE(reading.itemId, Barcode);
        settings.rules.checkDigit = false;
        settings.rules.length = 0;
        settings.techLogicLayout = TechLogicLayout::SixAndHalfBytes;
        settings.finalCharacter = FinalCharacter::Auto;
        // Without rules, a 6.5-byte tag reads both plain and with a final
        // character, which is ambiguous.
        const Reading ambiguous = identify(encodeTechLogic(Barcode, false, true), settings);
        QVERIFY(ambiguous.problem.contains("more than one"));
        QVERIFY(ambiguous.itemId.isEmpty());
    }

    void compactionRoundTrips() {
        using namespace compaction;
        const QList<QPair<Scheme, QString>> cases{
            {Integer, "31234000123453"}, {Numeric, "0012345"}, {Numeric, "001234"},
            {FiveBit, "ABCXYZ"}, {SixBit, "AB-12 3"}, {SixBit, "ABCD"}, {SevenBit, "Item-id/7a"},
            {Octets, "abc"}, {Utf8, QString::fromUtf8("Bücher")}};
        for (const auto &[scheme, text] : cases) {
            const auto bytes = encode(scheme, text);
            QVERIFY2(bytes, qPrintable(text));
            QCOMPARE(decode(scheme, *bytes), std::optional<QString>(text));
        }
        QCOMPARE(*encode(Numeric, "12345"), QByteArray::fromHex("12345F"));
        QCOMPARE(*encode(Integer, "31234000123453"), QByteArray::fromHex("1C683B7B763D"));
        QCOMPARE(choose("31234000123453"), Integer);
        QCOMPARE(choose("0012345"), Numeric);
        QCOMPARE(choose("ABCDEF"), FiveBit);
        QCOMPARE(choose("AB12-34"), SixBit);
        QCOMPARE(choose("abc123def"), SevenBit);
    }

    void isoEncoding() {
        QCOMPARE(encodeIso28560(Barcode, {}), QByteArray::fromHex("11061C683B7B763D"));
        const QByteArray withOwner = encodeIso28560(Barcode, "DK-123");
        // PII, then content parameter (OID 3 present), then the ISIL.
        QCOMPARE(withOwner, QByteArray::fromHex("11061C683B7B763D" "020180" "030422C1E123"));
        const auto decoded = decodeIso28560(withOwner + QByteArray(8, '\0'));
        QVERIFY(decoded);
        QCOMPARE(decoded->itemId, Barcode);
        QCOMPARE(decoded->ownerInstitution, QString("DK-123"));
        QCOMPARE(decoded->elements, 3);
        QCOMPARE(decoded->length, int(withOwner.size()));

        // Legacy layouts never pass as ISO.
        QVERIFY(!decodeIso28560(encodeItg16(Barcode, 0x10)));
        QVERIFY(!decodeIso28560(encodeItg16(Barcode, 0x16)));
        QVERIFY(!decodeIso28560(encodeTechLogic(Barcode, false, true)));
    }

    void isil() {
        for (const QString isil : {"DK-123", "US-abc/12", "XX-1a:B-9", "GB-UkOxU", "DE-Heu1", "CH-000134-1"}) {
            const auto bytes = compaction::encodeIsil(isil);
            QVERIFY2(bytes, qPrintable(isil));
            QCOMPARE(compaction::decodeIsil(*bytes), std::optional<QString>(isil));
        }
        QVERIFY(!validIsil("bad isil"));
        QVERIFY(!validIsil("ABCDEFGHIJKLMNOPQ"));
    }

    void identifyFormats() {
        DecodeSettings settings;
        QCOMPARE(identify(QByteArray(32, '\0'), settings).format, Format::Blank);
        QCOMPARE(identify(encodeItg16(Barcode, 0x10), settings).format, Format::Itg16);
        const Reading iso = identify(encodeIso28560(Barcode, {}) + QByteArray(24, '\0'), settings);
        QCOMPARE(iso.format, Format::Iso28560);
        QCOMPARE(iso.itemId, Barcode);
        QCOMPARE(identify(QByteArray::fromHex("A55A0F1E2D3C4B5A69788796A5B4C3D2E1F00112"), settings).format, Format::Unknown);

        const Reading badCheck = identify(encodeItg16("31234000123454", 0x10), settings);
        QCOMPARE(badCheck.format, Format::Itg16);
        QVERIFY(badCheck.problem.contains("check digit"));

        settings.itg16 = false;
        QVERIFY(identify(encodeItg16(Barcode, 0x10), settings).problem.contains("turned off"));
    }

    void danishDataModel() {
        // Annex D's example.
        QCOMPARE(danishCrc("RFID tag data model"), quint16(0x1AEE));
        DecodeSettings settings;
        const auto reverse = [](QByteArray bytes) {
            for (int i = 0; i + 4 <= bytes.size(); i += 4)
                std::reverse(bytes.begin() + i, bytes.begin() + i + 4);
            return bytes;
        };

        // A 32-byte tag: a library code of 9 characters or fewer.
        const QByteArray short32 = encodeDanish(Barcode, "DK", "710100").left(32);
        Reading reading = identify(short32, settings);
        QCOMPARE(reading.format, Format::Danish);
        QCOMPARE(reading.itemId, Barcode);
        QCOMPARE(reading.ownerInstitution, QString("DK-710100"));
        QVERIFY(reading.problem.isEmpty());
        QVERIFY(!mayNeedMoreBlocks(short32));

        // An 11-character code: the CRC needs bytes 32-33.
        const QByteArray full = encodeDanish(Barcode, "DE", "Hamburg1234") + QByteArray(2, '\0');
        QVERIFY(!decodeDanish(full.left(32)));
        QVERIFY(mayNeedMoreBlocks(full.left(32)));
        QCOMPARE(decodeDanish(full)->owner(), QString("DE-Hamburg1234"));

        // Blocks stored back to front, and both nibble orders of byte 0.
        const auto backwards = decodeDanish(reverse(full));
        QVERIFY(backwards);
        QVERIFY(backwards->reversedBlocks);
        QCOMPARE(backwards->itemId, Barcode);
        QCOMPARE(decodeDanish(encodeDanish(Barcode, "DK", "1", 0x12))->itemId, Barcode);
        QCOMPARE(decodeDanish(encodeDanish(Barcode, "DK", "1", 0x21))->itemId, Barcode);
        QCOMPARE(identify(encodeDanish(Barcode, "DK", "1", 0x71), settings).itemId, Barcode);

        // Part 2 of 3, and the details say so.
        QVERIFY(identify(encodeDanish(Barcode, "DK", "1", 0x11, 3, 2), settings).detail.contains("part 2 of 3"));

        // Patron cards are never items, whichever nibble order.
        for (const quint8 patron : {quint8(0x18), quint8(0x81)}) {
            const Reading card = identify(encodeDanish("1234567890", "DK", "1", patron), settings);
            QCOMPARE(card.format, Format::Danish);
            QVERIFY(card.itemId.isEmpty());
            QVERIFY(card.problem.contains("patron card"));
        }
        // No item ID yet, an ID in an extension block, a non-ISIL library code.
        QVERIFY(identify(encodeDanish({}, "DK", "1", 0x10), settings).problem.contains("no item ID"));
        QByteArray extension = encodeDanish(QString(QChar(1)), "DK", "1");
        QVERIFY(identify(extension, settings).problem.contains("extension"));
        QCOMPARE(decodeDanish(encodeDanish(Barcode, "DK", QString(QChar(3)) + "LOCAL"))->owner(), QString("DK-LOCAL"));

        // A wrong CRC, or parts that make no sense, isn't Danish.
        QByteArray damaged = short32;
        damaged[5] = 'X';
        QVERIFY(!decodeDanish(damaged));
        QVERIFY(!decodeDanish(encodeDanish(Barcode, "DK", "1", 0x11, 0, 0)));
        QVERIFY(!decodeDanish(encodeDanish(Barcode, "DK", "1", 0x11, 1, 2)));

        settings.danish = false;
        QVERIFY(identify(short32, settings).problem.contains("turned off"));
    }

    void threeMAlphanumeric() {
        DecodeSettings settings;
        Reading reading = identify(encodeThreeM(Barcode), settings);
        QCOMPARE(reading.format, Format::ThreeM);
        QCOMPARE(reading.itemId, Barcode);
        QVERIFY(reading.problem.isEmpty());
        QVERIFY(reading.detail.contains("book"));

        // Item 2 of 3 in a set; a 12-bit branch and 20-bit library number.
        QByteArray set = encodeThreeM(Barcode, 2, 3, 9);
        set[20] = char(0x12);
        set[21] = char(0x34);
        set[22] = char(0x56);
        set[23] = char(0x78);
        const auto decoded = decodeThreeM(set);
        QVERIFY(decoded);
        QCOMPARE(decoded->itemInSet, 2);
        QCOMPARE(decoded->setSize, 3);
        QCOMPARE(decoded->branch, 0x123);
        QCOMPARE(decoded->library, 0x45678);
        QVERIFY(identify(set, settings).detail.contains("item 2 of 3"));
        // Tools that leave the set out write 00.
        QCOMPARE(decodeThreeM(encodeThreeM(Barcode, 0, 0))->setSize, 1);

        // Without a checksum the layout must be exact.
        QByteArray noisy = encodeThreeM("31234");
        noisy[12] = 'Z'; // text after the terminating zero
        QVERIFY(!decodeThreeM(noisy));
        QVERIFY(!decodeThreeM(encodeThreeM(Barcode, 3, 2)));
        QByteArray notZero = encodeThreeM(Barcode);
        notZero[2] = 1;
        QVERIFY(!decodeThreeM(notZero));

        // 3M's factory blank.
        QByteArray blank(24, '\x55');
        blank += QByteArray(8, '\0');
        QCOMPARE(identify(blank, settings).format, Format::Blank);

        settings.threeM = false;
        QVERIFY(identify(encodeThreeM(Barcode), settings).problem.contains("turned off"));
    }

    void plainTextIds() {
        DecodeSettings settings;
        QByteArray text = Barcode.toLatin1();
        text.resize(32, '\0');
        const Reading reading = identify(text, settings);
        QCOMPARE(reading.format, Format::PlainText);
        QCOMPARE(reading.itemId, Barcode);
        QVERIFY(reading.problem.isEmpty());

        // Text that breaks the barcode rules isn't taken as an item ID.
        QByteArray wrong = QByteArray("ABCDEFG");
        wrong.resize(32, '\0');
        QCOMPARE(identify(wrong, settings).format, Format::Unknown);
        settings.rules = {0, {}, false};
        QCOMPARE(identify(wrong, settings).itemId, QString("ABCDEFG"));
        // Too short, unterminated or not letters and digits.
        QVERIFY(!decodePlainText(QByteArray("AB1\0", 4)));
        QVERIFY(!decodePlainText(QByteArray(32, 'A')));
        QVERIFY(!decodePlainText(QByteArray("12 34 56\0", 9)));

        settings = {};
        settings.plainText = false;
        QVERIFY(identify(text, settings).problem.contains("turned off"));
    }

    // Every format's tags are read as that format and nothing else.
    void formatsDontOverlap() {
        const DecodeSettings settings;
        QByteArray text = Barcode.toLatin1();
        text.resize(32, '\0');
        const QList<QPair<QByteArray, Format>> samples{
            {encodeDanish(Barcode, "DK", "710100").left(32), Format::Danish},
            {encodeDanish(Barcode, "US", "STKSDEMO123"), Format::Danish},
            {encodeIso28560(Barcode, {}) + QByteArray(24, '\0'), Format::Iso28560},
            {encodeIso28560(Barcode, "US-TM") + QByteArray(24, '\0'), Format::Iso28560},
            {encodeThreeM(Barcode), Format::ThreeM},
            {encodeItg16(Barcode, 0x00), Format::Itg16},
            {encodeItg16(Barcode, 0x10), Format::Itg16},
            {encodeItg16(Barcode, 0x16), Format::Itg16},
            {encodeTechLogic(Barcode, false, true), Format::TechLogic},
            {encodeTechLogic(Barcode, true, false), Format::TechLogic},
            {text, Format::PlainText},
        };
        for (const auto &[memory, format] : samples) {
            const Reading reading = identify(memory, settings);
            QCOMPARE(reading.format, format);
            QCOMPARE(reading.itemId, Barcode);
        }
        // Many barcodes in each legacy layout: none passes as Danish.
        for (int serial = 0; serial < 3000; ++serial) {
            const QString body = QString("3999900%1").arg(serial * 331 % 1000000, 6, 10, QChar('0'));
            const QString barcode = body + checkDigitFor(body);
            for (const QByteArray &memory : {encodeItg16(barcode, 0x10), encodeThreeM(barcode),
                                             encodeTechLogic(barcode, false, true), encodeIso28560(barcode, {}) + QByteArray(24, '\0')})
                QVERIFY2(!decodeDanish(memory), qPrintable(barcode));
        }
    }

    void readerBlockOrder() {
        SimulatedTransport transport;
        QVERIFY(transport.open(nullptr));
        transport.addTag(tagWith(encodeItg16(Barcode, 0x10)));
        FeigReader reader(transport);
        FeigReader::Error error;
        const auto found = reader.inventory(&error);
        QVERIFY(found);
        QCOMPARE(found->size(), 1);
        QCOMPARE(found->first().uid, transport.tags().first().uid);
        const auto blocks = reader.readBlocks(found->first().uid, 0, 8, &error);
        QVERIFY(blocks);
        QCOMPARE(blocks->data, transport.tags().first().memory.left(32));

        // A reader that doesn't reverse block bytes would garble the text.
        transport.setReverseBlockBytes(false);
        const auto raw = reader.readBlocks(found->first().uid, 0, 8, &error);
        QVERIFY(raw->data != blocks->data);
        QCOMPARE(raw->data.mid(4, 4), QByteArray("3213"));

        transport.clearTags();
        QCOMPARE(reader.inventory(&error)->size(), 0);
    }

    void stationConvertsLegacyTags() {
        for (const QString kind : {"itg16", "techlogic", "techlogic7"}) {
            Station station;
            station.configure(simulatorSettings());
            auto *sim = station.simulator();
            QVERIFY(sim);
            sim->addTag(SimulatedTransport::makeTag(kind, 3));
            const QString expected = *decodeItg16(SimulatedTransport::makeTag("itg16", 3).memory, {0x00, 0x10});
            const QVariantMap result = pollForResult(station);
            QCOMPARE(result.value("outcome").toString(), QString("converted"));
            QCOMPARE(result.value("itemId").toString(), expected);
            const auto tag = sim->tags().first();
            QCOMPARE(tag.dsfid, IsoDsfid);
            QCOMPARE(tag.afi, quint8(0x07));
            const auto iso = decodeIso28560(tag.memory);
            QVERIFY(iso);
            QCOMPARE(iso->itemId, expected);
            // The legacy bytes are gone.
            QCOMPARE(tag.memory.mid(iso->length, 32 - iso->length), QByteArray(32 - iso->length, '\0'));

            // The tag stays on the reader: nothing more happens to it.
            QSignalSpy again(&station, &Station::tagFinished);
            station.pollOnce();
            QCOMPARE(again.size(), 0);
            // Lifted and placed again, it isn't read or listed again.
            sim->clearTags();
            station.pollOnce();
            station.pollOnce();
            sim->addTag(tag);
            QCOMPARE(pollForResult(station), QVariantMap());
            // Clearing the list leaves it quiet while it's on the reader...
            station.forgetFinished();
            QCOMPARE(pollForResult(station), QVariantMap());
            // ...and lifted and placed again, it reads as ISO.
            sim->clearTags();
            station.pollOnce();
            station.pollOnce();
            sim->addTag(tag);
            QCOMPARE(pollForResult(station).value("outcome").toString(), QString("already"));
            sim->clearTags();
            station.pollOnce();
            station.pollOnce();
            sim->addTag(tag);
            QCOMPARE(pollForResult(station), QVariantMap());
        }
    }

    // Inspector reads every tag in full and never writes, whatever the
    // settings say about writing.
    void inspectorNeverWrites() {
        const QList<QPair<QString, QString>> kinds{
            {"itg16", "itg16"}, {"techlogic", "techlogic"}, {"iso", "iso"}, {"blank", "blank"},
            {"locked", "itg16"}, {"unknown", "unknown"}, {"danish", "danish"}, {"danish-long", "danish"},
            {"3m", "3m"}, {"text", "text"}};
        for (const auto &[kind, format] : kinds) {
            Station station;
            station.configure(simulatorSettings({{"task", "inspect"}, {"writeTags", true}, {"afiMode", "loan"}}));
            station.simulator()->addTag(SimulatedTransport::makeTag(kind, 21));
            const auto before = station.simulator()->tags().first();
            const QVariantMap result = pollForResult(station);
            QCOMPARE(result.value("outcome").toString(), QString("read"));
            QCOMPARE(result.value("from").toString(), format);
            QCOMPARE(result.value("blocks").toList().size(), 28);
            const auto after = station.simulator()->tags().first();
            QCOMPARE(after.memory, before.memory);
            QCOMPARE(after.afi, before.afi);
            QCOMPARE(after.dsfid, before.dsfid);
        }
        // Only an explicit "retag" or "write" writes.
        QCOMPARE(StationSettings::fromMap({{"task", "write"}}).task, QString("write"));
        QCOMPARE(StationSettings::fromMap({{"task", "inspect"}}).task, QString("inspect"));
        QCOMPARE(StationSettings::fromMap({{"task", "something new"}}).task, QString("inspect"));
        QCOMPARE(StationSettings::fromMap({{"task", "inventory"}}).task, QString("inventory"));
        QCOMPARE(StationSettings::fromMap({}).task, QString("retag"));
    }

    void inspectorReadsAgainAndAroundProtectedBlocks() {
        Station station;
        station.configure(simulatorSettings({{"task", "inspect"}}));
        auto tag = SimulatedTransport::makeTag("iso", 22);
        tag.readProtected = QList<bool>(28, false);
        tag.readProtected[10] = tag.readProtected[11] = true;
        tag.locked[0] = true;
        station.simulator()->addTag(tag);
        const QVariantMap first = pollForResult(station);
        QCOMPARE(first.value("outcome").toString(), QString("read"));
        const QVariantList blocks = first.value("blocks").toList();
        QCOMPARE(blocks.size(), 28);
        QVERIFY(blocks[10].toMap().value("unreadable").toBool());
        QVERIFY(blocks[11].toMap().value("unreadable").toBool());
        QVERIFY(!blocks[12].toMap().value("unreadable").toBool());
        QVERIFY(blocks[0].toMap().value("locked").toBool());
        // The ISO data in blocks 0-3 still decodes.
        QCOMPARE(first.value("itemId").toString(), decodeIso28560(tag.memory)->itemId);
        QString tagText;
        for (const auto &row : first.value("tag").toList())
            tagText += row.toMap().value("label").toString() + '=' + row.toMap().value("value").toString() + ';';
        QVERIFY2(tagText.contains("Unreadable blocks=10–11;"), qPrintable(tagText));
        QVERIFY2(tagText.contains("Locked blocks=0;"), qPrintable(tagText));

        // A tag that stays on the reader is read once, until Read again.
        QSignalSpy finished(&station, &Station::tagFinished);
        station.pollOnce();
        station.pollOnce();
        QVERIFY(finished.isEmpty());
        station.readAgain();
        station.pollOnce();
        QCOMPARE(finished.size(), 1);
    }

    void inspectionDescribesFields() {
        StationSettings settings;
        const auto describe = [&](const QByteArray &memory, const QByteArray &uid = QByteArray::fromHex("E004011000310001"),
                                  quint8 dsfid = 0x00, quint8 afi = 0x07) {
            inspection::Dump dump;
            dump.uid = uid;
            dump.info = FeigReader::SystemInfo{dsfid, afi, QByteArray::fromHex("031B"), quint8(0x01)};
            dump.memory = memory;
            dump.memory.resize(112, '\0');
            dump.locked = QList<bool>(28, false);
            dump.unreadable = QList<bool>(28, false);
            dump.blockCountKnown = true;
            return inspection::describe(dump, settings);
        };
        const auto fields = [](const QVariantMap &description) {
            QHash<QString, QVariantMap> byLabel;
            for (const auto &row : description.value("sections").toList().first().toMap().value("fields").toList())
                byLabel.insert(row.toMap().value("label").toString(), row.toMap());
            for (const auto &row : description.value("tag").toList())
                byLabel.insert("tag:" + row.toMap().value("label").toString(), row.toMap());
            return byLabel;
        };

        // ISO 28560-2 with an owner: every element, and what the content parameter lists.
        auto iso = fields(describe(encodeIso28560(Barcode, "US-TM"), QByteArray::fromHex("E004011000310001"), IsoDsfid));
        QCOMPARE(iso.value("Primary item identifier (1)").value("value").toString(), Barcode);
        QVERIFY(iso.value("Primary item identifier (1)").value("note").toString().contains("integer compaction"));
        QCOMPARE(iso.value("Owner institution (ISIL) (3)").value("value").toString(), QString("US-TM"));
        QVERIFY(iso.value("Content parameter (2)").value("note").toString().contains("Owner institution"));
        QVERIFY(!iso.contains("DSFID")); // 06, so only in the tag rows
        QCOMPARE(iso.value("tag:Chip").value("value").toString(), QString("ICODE SLIX"));
        QCOMPARE(iso.value("tag:Manufacturer").value("value").toString(), QString("NXP Semiconductors"));
        QCOMPARE(iso.value("tag:AFI").value("note").toString(), QString("ISO 28560: in the library, secured"));
        QCOMPARE(iso.value("tag:Memory").value("value").toString(), QString("28 blocks of 4 bytes, 112 in all"));
        QVERIFY(fields(describe(encodeIso28560(Barcode, {}))).value("DSFID").value("note").toString().contains("not 06"));

        // Danish: every field of the starting block, with the CRC checked.
        auto danish = fields(describe(encodeDanish(Barcode, "US", "STKSDEMO123", 0x21, 2, 1)));
        QCOMPARE(danish.value("Primary item ID").value("value").toString(), Barcode);
        QCOMPARE(danish.value("Type of usage").value("value").toString(), QString("2: item not for circulation"));
        QCOMPARE(danish.value("Parts in item").value("value").toString(), QString("2"));
        QVERIFY(danish.value("CRC").value("value").toString().endsWith("correct"));
        QCOMPARE(danish.value("Owner library").value("value").toString(), QString("STKSDEMO123"));
        QCOMPARE(danish.value("Layout").value("value").toString(), QString("34-byte starting block"));

        // 3M, with its branch, library and custom value.
        QByteArray threeM = encodeThreeM(Barcode, 1, 2, 6);
        threeM.replace(20, 8, QByteArray::fromHex("01200005FFFFFFFE"));
        auto three = fields(describe(threeM, QByteArray::fromHex("E007C00000000001"), 0, 0xDA));
        QCOMPARE(three.value("Item ID").value("value").toString(), Barcode);
        QCOMPARE(three.value("Item in set").value("value").toString(), QString("1 of 2"));
        QCOMPARE(three.value("Item type").value("value").toString(), QString("6: CD or CD-ROM"));
        QCOMPARE(three.value("Branch").value("value").toString(), QString("18"));
        QCOMPARE(three.value("Library").value("value").toString(), QString("5"));
        QCOMPARE(three.value("Custom value").value("value").toString(), QString("-2"));
        QCOMPARE(three.value("tag:Chip").value("value").toString(), QString("Tag-it HF-I Standard"));
        QCOMPARE(three.value("tag:AFI").value("note").toString(), QString("3M: checked out"));

        // Tech Logic keeps its security in the AFI: 01 on, 00 off.
        const QByteArray techLogic = encodeTechLogic(Barcode, false, true);
        const QByteArray uid = QByteArray::fromHex("E004010000000001");
        QCOMPARE(fields(describe(techLogic, uid, 0, 0x01)).value("tag:AFI").value("note").toString(),
                 QString("Tech Logic: security on"));
        QCOMPARE(fields(describe(techLogic, uid, 0, 0x00)).value("tag:AFI").value("note").toString(),
                 QString("Tech Logic: security off"));
        QCOMPARE(fields(describe(encodeItg16(Barcode, 0x10), uid, 0, 0x00)).value("tag:AFI").value("note").toString(),
                 QString("ITG 16: security off"));
        QCOMPARE(fields(describe(encodeIso28560(Barcode, {}), uid, IsoDsfid, 0x00)).value("tag:AFI").value("note").toString(),
                 QString("no AFI set"));

        // Unknown layouts show the text they hold, with where it is.
        QByteArray unknown = QByteArray::fromHex("A55A0F1E") + "ITEM-0042" + QByteArray::fromHex("FF");
        const QVariantMap other = describe(unknown);
        QCOMPARE(other.value("from").toString(), QString("unknown"));
        auto texts = fields(other);
        QCOMPARE(texts.value("Text").value("value").toString(), QString("ITEM-0042"));
        QCOMPARE(texts.value("Text").value("note").toString(), QString("bytes 4–12"));

        // Chips and makers from the UID.
        QCOMPARE(inspection::chip(QByteArray::fromHex("E004010000000000")), QString("ICODE SLI"));
        QCOMPARE(inspection::chip(QByteArray::fromHex("E004010800000000")), QString("ICODE SLIX2"));
        QCOMPARE(inspection::chip(QByteArray::fromHex("E004012000000000")), QString("ICODE 3"));
        QCOMPARE(inspection::chip(QByteArray::fromHex("E004021000000000")), QString("ICODE SLIX-S"));
        QCOMPARE(inspection::chip(QByteArray::fromHex("E007C40000000000")), QString("Tag-it HF-I Pro"));
        QVERIFY(inspection::chip(QByteArray::fromHex("E016000000000000")).isEmpty());
        QCOMPARE(inspection::manufacturer(0x16), QString("EM Microelectronic-Marin"));
        QVERIFY(inspection::manufacturer(0xEE).contains("not in"));

        // The memory size bytes come in either order.
        const auto count = [](const char *hex, int blockSize) {
            return FeigReader::SystemInfo{0, 0, QByteArray::fromHex(hex), std::nullopt}.blockCount(blockSize);
        };
        QCOMPARE(count("031B", 4), std::optional<int>(28));
        QCOMPARE(count("1B03", 4), std::optional<int>(28));
        QCOMPARE(count("4303", 4), std::optional<int>(68));
        QCOMPARE(count("0703", 8), std::optional<int>(4));
        QCOMPARE(count("071B", 4), std::nullopt);

        // As text: the tag, the fields and every block.
        const QString text = inspection::text(describe(encodeIso28560(Barcode, {})));
        QVERIFY(text.contains("Tag E004011000310001"));
        QVERIFY(text.contains(Barcode));
        QVERIFY(text.contains(" 27   108  00 00 00 00"));
    }

    void stationConvertsOtherFormats() {
        for (const QString kind : {"danish", "danish-long", "3m", "text"}) {
            Station station;
            station.configure(simulatorSettings());
            auto *sim = station.simulator();
            sim->addTag(SimulatedTransport::makeTag(kind, 11));
            const QString expected = *decodeItg16(SimulatedTransport::makeTag("itg16", 11).memory, {0x00, 0x10});
            const QVariantMap result = pollForResult(station);
            QCOMPARE(result.value("outcome").toString(), QString("converted"));
            QCOMPARE(result.value("itemId").toString(), expected);
            const auto tag = sim->tags().first();
            QCOMPARE(tag.dsfid, IsoDsfid);
            QCOMPARE(decodeIso28560(tag.memory)->itemId, expected);
            // The old data is gone, including block 8 of the long Danish block.
            QVERIFY(!decodeDanish(tag.memory));
            QCOMPARE(tag.memory.mid(32, 4), QByteArray(4, '\0'));
        }

        // Security carries over with "keep": 3M's D7 secured and DA checked
        // out, ITG 16's and Tech Logic's 01 on and 00 off.
        struct Kept {
            const char *kind;
            quint8 afi, expected;
        };
        for (const Kept &kept : {Kept{"3m", 0xD7, 0x07}, Kept{"3m", 0xDA, 0xC2}, Kept{"techlogic", AfiSecurityOn, 0x07},
                                 Kept{"techlogic", AfiSecurityOff, 0xC2}, Kept{"techlogic", 0xC2, 0xC2},
                                 Kept{"itg16", AfiSecurityOn, 0x07}, Kept{"itg16", AfiSecurityOff, 0xC2}}) {
            Station station;
            station.configure(simulatorSettings({{"afiMode", "keep"}}));
            auto tag = SimulatedTransport::makeTag(kept.kind, 12);
            tag.afi = kept.afi;
            station.simulator()->addTag(tag);
            QCOMPARE(pollForResult(station).value("outcome").toString(), QString("converted"));
            QCOMPARE(station.simulator()->tags().first().afi, kept.expected);
        }

        // Inventory reads them too, and a patron card is not an item.
        Station station;
        station.configure(simulatorSettings({{"task", "inventory"}}));
        station.simulator()->addTag(SimulatedTransport::makeTag("danish-long", 13));
        QCOMPARE(pollForResult(station).value("outcome").toString(), QString("scanned"));
        auto card = SimulatedTransport::makeTag("blank", 14);
        card.memory.replace(0, 34, encodeDanish("1234567890", "DK", "1", 0x18));
        station.simulator()->addTag(card);
        const QVariantMap patron = pollForResult(station);
        QCOMPARE(patron.value("outcome").toString(), QString("unreadable"));
        QVERIFY(patron.value("message").toString().contains("patron card"));
    }

    // ICODE SLI tags another library's system programmed: Tech Logic in
    // blocks 3-4 and "W_OK" in block 27. The chip answers 0F, not 12, for a
    // locked block and for a write with the ISO option flag set.
    void stationConvertsIcodeSliTags() {
        auto tagRows = [](const QVariantMap &inspection) {
            QString text;
            for (const auto &row : inspection.value("tag").toList())
                text += row.toMap().value("label").toString() + '=' + row.toMap().value("value").toString() + ';';
            return text;
        };
        for (const bool hidden : {false, true}) {
            // Inspector sees the locks when the tag reports them, and the reader's write option.
            Station inspector;
            inspector.configure(simulatorSettings({{"task", "inspect"}}));
            auto tag = SimulatedTransport::makeTag("sli-locked", 31);
            tag.hidesLocks = hidden;
            inspector.simulator()->addTag(tag);
            const QString rows = tagRows(pollForResult(inspector));
            QVERIFY2(rows.contains(hidden ? "Locked blocks=unknown;" : "Locked blocks=3–4, 27;"), qPrintable(rows));
            QVERIFY2(rows.contains("Reader write option=automatic;"), qPrintable(rows));

            // Retagger writes the new data and leaves the locked blocks past it.
            Station station;
            station.configure(simulatorSettings());
            station.simulator()->addTag(tag);
            const QString expected = identify(tag.memory, StationSettings::fromMap(simulatorSettings()).decode).itemId;
            QCOMPARE(expected.size(), 14);
            const QVariantMap result = pollForResult(station);
            QCOMPARE(result.value("outcome").toString(), QString("converted"));
            QVERIFY2(result.value("message").toString().contains("Blocks 3 and 4 are locked"),
                     qPrintable(result.value("message").toString()));
            const auto after = station.simulator()->tags().first();
            QCOMPARE(decodeIso28560(after.memory)->itemId, expected);
            QCOMPARE(after.memory.mid(12, 8), tag.memory.mid(12, 8));
            QCOMPARE(after.memory.mid(108, 4), QByteArray("W_OK"));
            QCOMPARE(after.dsfid, IsoDsfid);
            QCOMPARE(after.afi, quint8(0x07));
            QCOMPARE(identify(after.memory, {}).format, Format::Iso28560);
        }

        // A lock where the new data must go: nothing is written.
        {
            Station station;
            station.configure(simulatorSettings());
            auto tag = SimulatedTransport::makeTag("sli-locked", 31);
            tag.locked[1] = true;
            station.simulator()->addTag(tag);
            const QVariantMap result = pollForResult(station);
            QVERIFY2(result.value("outcome").toString() == u"failed", qPrintable(result.value("message").toString()));
            QVERIFY2(result.value("message").toString().contains("Block 1 of this tag is locked"),
                     qPrintable(result.value("message").toString()));
            QCOMPARE(station.simulator()->tags().first().memory, tag.memory);
        }

        // A reader set to write with option flag 1: the SLI refuses, and Retagger says what to change.
        Station station;
        station.configure(simulatorSettings());
        auto *sim = station.simulator();
        sim->setWriteOption(feig::WriteOptionOne);
        const auto tag = SimulatedTransport::makeTag("sli", 33);
        sim->addTag(tag);
        const QVariantMap refused = pollForResult(station);
        QCOMPARE(refused.value("outcome").toString(), QString("failed"));
        QVERIFY2(refused.value("message").toString().contains("write option to automatic"),
                 qPrintable(refused.value("message").toString()));
        QCOMPARE(sim->tags().first().memory, tag.memory);
        sim->clearTags();
        station.pollOnce();
        station.pollOnce();
        sim->setWriteOption(feig::WriteOptionAutomatic);
        sim->addTag(tag);
        const QVariantMap converted = pollForResult(station);
        QCOMPARE(converted.value("outcome").toString(), QString("converted"));
        QCOMPARE(converted.value("message").toString(), QString("Converted to ISO 28560-2."));
    }

    // Tag Writer: with no barcode a tag is only read; a barcode goes on the
    // blank tag on the reader, and on that one tag only.
    void writerWritesBlankTags() {
        auto settings = [](QVariantMap extra = {}) {
            extra.insert("task", "write");
            return simulatorSettings(extra);
        };
        const QString next = QStringLiteral("3123400012346") + checkDigitFor("3123400012346");
        Station station;
        station.configure(settings());
        auto *sim = station.simulator();
        const auto blank = SimulatedTransport::makeTag("blank", 41);
        sim->addTag(blank);
        QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("read"));
        QCOMPARE(result.value("from").toString(), QString("blank"));
        QCOMPARE(result.value("message").toString(), QString("The tag is blank."));
        QCOMPARE(sim->tags().first().memory, blank.memory);

        station.configure(settings({{"writeItemId", Barcode}, {"writeJob", 1}}));
        result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("written"));
        QCOMPARE(result.value("job").toInt(), 1);
        QCOMPARE(result.value("itemId").toString(), Barcode);
        QCOMPARE(result.value("message").toString(), QString("Written as ISO 28560-2."));
        auto tag = sim->tags().first();
        QCOMPARE(decodeIso28560(tag.memory)->itemId, Barcode);
        QCOMPARE(tag.dsfid, IsoDsfid);
        QCOMPARE(tag.afi, quint8(0x07));

        // The next barcode leaves the written tag alone while it's still on the reader.
        station.configure(settings({{"writeItemId", next}, {"writeJob", 2}}));
        QVERIFY(pollForResult(station).isEmpty());
        QCOMPARE(decodeIso28560(sim->tags().first().memory)->itemId, Barcode);
        // The next tag gets it, and the one after that is only read.
        sim->clearTags();
        sim->addTag(SimulatedTransport::makeTag("blank", 42));
        result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("written"));
        QCOMPARE(decodeIso28560(sim->tags().first().memory)->itemId, next);
        sim->clearTags();
        const auto third = SimulatedTransport::makeTag("blank", 43);
        sim->addTag(third);
        result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("read"));
        QCOMPARE(sim->tags().first().memory, third.memory);
    }

    void writerAsksBeforeOverwriting() {
        auto settings = [](QVariantMap extra) {
            extra.insert("task", "write");
            return simulatorSettings(extra);
        };
        const QString other = QStringLiteral("3123400099999") + checkDigitFor("3123400099999");
        Station station;
        station.configure(settings({{"writeItemId", Barcode}, {"writeJob", 1}}));
        auto *sim = station.simulator();
        const auto itg = tagWith(encodeItg16(other, 0x00));
        sim->addTag(itg);
        QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("occupied"));
        QCOMPARE(result.value("oldItemId").toString(), other);
        QCOMPARE(result.value("message").toString(), QString("The tag holds item %1 (ITG 16).").arg(other));
        QCOMPARE(sim->tags().first().memory, itg.memory);

        // Overwriting is allowed for that tag only.
        station.configure(settings({{"writeItemId", Barcode}, {"writeJob", 1}, {"overwriteUid", result.value("uid")}}));
        result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("written"));
        QCOMPARE(result.value("from").toString(), QString("itg16"));
        QCOMPARE(decodeIso28560(sim->tags().first().memory)->itemId, Barcode);

        // A tag that holds the barcode already is done without writing. (The
        // same UID: the written tag must be seen gone first.)
        sim->clearTags();
        station.pollOnce();
        station.pollOnce();
        station.configure(settings({{"writeItemId", Barcode}, {"writeJob", 2}}));
        auto iso = tagWith(encodeIso28560(Barcode, {}), 0x07);
        iso.dsfid = IsoDsfid;
        sim->addTag(iso);
        result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("already"));
        QCOMPARE(result.value("message").toString(), QString("The tag already holds item %1.").arg(Barcode));

        // Two tags on the reader: nothing is written until one is taken away.
        sim->clearTags();
        station.configure(settings({{"writeItemId", other}, {"writeJob", 3}}));
        const auto first = SimulatedTransport::makeTag("blank", 44);
        const auto second = SimulatedTransport::makeTag("blank", 45);
        sim->addTag(first);
        sim->addTag(second);
        QVERIFY(pollForResult(station).isEmpty());
        QCOMPARE(sim->tags().at(0).memory, first.memory);
        QCOMPARE(sim->tags().at(1).memory, second.memory);
        sim->clearTags();
        sim->addTag(second);
        QCOMPARE(pollForResult(station).value("outcome").toString(), QString("written"));

        // A barcode that breaks the barcode rules is never written.
        sim->clearTags();
        station.configure(settings({{"writeItemId", "1234"}, {"writeJob", 4}}));
        sim->addTag(first);
        result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("failed"));
        QVERIFY(result.value("message").toString().contains("4 characters"));
        QCOMPARE(sim->tags().first().memory, first.memory);
    }

    void stationWritesOwnerAndAfi() {
        Station station;
        station.configure(simulatorSettings({{"ownerInstitution", "DK-123"}, {"afiMode", "keep"}}));
        auto *sim = station.simulator();
        sim->addTag(tagWith(encodeItg16(Barcode, 0x00), 0x9D));
        QCOMPARE(pollForResult(station).value("outcome").toString(), QString("converted"));
        const auto tag = sim->tags().first();
        QCOMPARE(tag.afi, quint8(0xC2));
        QCOMPARE(decodeIso28560(tag.memory)->ownerInstitution, QString("DK-123"));
    }

    void stationProblems() {
        Station station;
        station.configure(simulatorSettings());
        auto *sim = station.simulator();

        sim->addTag(SimulatedTransport::makeTag("locked", 4));
        QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("failed"));
        QVERIFY(result.value("message").toString().contains("locked"));
        QCOMPARE(decodeItg16(sim->tags().first().memory, {0x00, 0x10}).has_value(), true);
        // A failed tag is tried again when it comes back.
        const auto locked = sim->tags().first();
        sim->clearTags();
        station.pollOnce();
        station.pollOnce();
        sim->addTag(locked);
        QCOMPARE(pollForResult(station).value("outcome").toString(), QString("failed"));
        sim->clearTags();
        station.pollOnce();
        station.pollOnce();

        sim->addTag(SimulatedTransport::makeTag("blank", 5));
        QCOMPARE(pollForResult(station).value("outcome").toString(), QString("skipped"));
        sim->clearTags();
        station.pollOnce();
        station.pollOnce();

        sim->addTag(SimulatedTransport::makeTag("unknown", 6));
        result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("skipped"));
        QCOMPARE(result.value("from").toString(), QString("unknown"));
    }

    void stationReadOnly() {
        Station station;
        station.configure(simulatorSettings({{"writeTags", false}}));
        auto *sim = station.simulator();
        const auto original = SimulatedTransport::makeTag("itg16", 7);
        sim->addTag(original);
        const QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("readonly"));
        QCOMPARE(sim->tags().first().memory, original.memory);
        QCOMPARE(sim->tags().first().afi, original.afi);
        sim->clearTags();
        station.pollOnce();
        station.pollOnce();
        sim->addTag(original);
        QCOMPARE(pollForResult(station), QVariantMap());
        // Other settings (here the sound) leave finished tags alone...
        QVariantMap quiet = simulatorSettings({{"writeTags", false}});
        quiet.insert("sounds", false);
        station.configure(quiet);
        QCOMPARE(pollForResult(station), QVariantMap());
        // ...but after switching writing on, they're handled again the next time they're read.
        station.configure(simulatorSettings({{"writeTags", true}}));
        sim->clearTags();
        station.pollOnce();
        station.pollOnce();
        sim->addTag(original);
        QCOMPARE(pollForResult(station).value("outcome").toString(), QString("converted"));
    }

    void stationFinishesInterruptedConversion() {
        Station station;
        station.configure(simulatorSettings());
        auto *sim = station.simulator();
        // ISO data with the legacy DSFID and AFI: an earlier write stopped
        // before the DSFID and AFI.
        auto tag = tagWith(encodeIso28560(Barcode, {}), 0x9E);
        tag.dsfid = 0x00;
        sim->addTag(tag);
        const QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("converted"));
        QCOMPARE(sim->tags().first().dsfid, IsoDsfid);
        QCOMPARE(sim->tags().first().afi, quint8(0x07));

        // An item lifted part way through: the tag holds old and new data
        // and is finished from the item ID remembered this session.
        Station second;
        second.configure(simulatorSettings());
        auto *sim2 = second.simulator();
        const auto legacy = SimulatedTransport::makeTag("itg16", 8);
        const QString expected = *decodeItg16(legacy.memory, {0x00, 0x10});
        sim2->addTag(legacy);
        sim2->failWritesAfter(2);
        QSignalSpy finished(&second, &Station::tagFinished);
        second.pollOnce();
        QCOMPARE(finished.size(), 0);
        const Reading partial = identify(sim2->tags().first().memory, DecodeSettings());
        QVERIFY(partial.itemId != expected);
        QVERIFY(!partial.problem.isEmpty());
        QVERIFY(!decodeIso28560(sim2->tags().first().memory));
        second.pollOnce();
        QCOMPARE(finished.size(), 1);
        const QVariantMap resumed = finished.first().first().toMap();
        QCOMPARE(resumed.value("outcome").toString(), QString("converted"));
        QCOMPARE(resumed.value("from").toString(), QString("interrupted"));
        QCOMPARE(decodeIso28560(sim2->tags().first().memory)->itemId, expected);
        QCOMPARE(sim2->tags().first().dsfid, IsoDsfid);

        // With "keep", the security the old data meant is remembered too: a
        // half-written Tech Logic tag no longer says its 00 is security off.
        Station third;
        third.configure(simulatorSettings({{"afiMode", "keep"}}));
        auto *sim3 = third.simulator();
        auto onLoan = SimulatedTransport::makeTag("techlogic", 9);
        onLoan.afi = AfiSecurityOff;
        sim3->addTag(onLoan);
        sim3->failWritesAfter(2);
        QSignalSpy finished3(&third, &Station::tagFinished);
        third.pollOnce();
        QCOMPARE(finished3.size(), 0);
        QVERIFY(identify(sim3->tags().first().memory, DecodeSettings()).format != Format::TechLogic);
        third.pollOnce();
        QCOMPARE(finished3.size(), 1);
        QCOMPARE(finished3.first().first().toMap().value("outcome").toString(), QString("converted"));
        QCOMPARE(sim3->tags().first().afi, quint8(0xC2));
    }

    void stationReportsLostReader() {
        Station station;
        station.configure(simulatorSettings());
        QSignalSpy states(&station, &Station::readerChanged);
        station.pollOnce();
        QCOMPARE(states.last().first().toString(), QString("ready"));
        station.simulator()->setUnplugged(true);
        station.pollOnce();
        QCOMPARE(states.last().first().toString(), QString("offline"));
    }

    void stationFindsTheBusAddress() {
        // A reader that only answers its own address: the station falls back
        // from FF to 00 and works normally.
        Station station;
        station.configure(simulatorSettings());
        station.simulator()->setAnswersBroadcast(false);
        QSignalSpy states(&station, &Station::readerChanged);
        station.simulator()->addTag(SimulatedTransport::makeTag("itg16", 9));
        const QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("converted"));
        QCOMPARE(states.first().first().toString(), QString("ready"));
        QVERIFY(states.first().at(1).toString().contains("bus address 00"));

        QSignalSpy tested(&station, &Station::connectionTested);
        station.testConnection();
        QCOMPARE(tested.size(), 1);
        QVERIFY(tested.first().at(0).toBool());
        const QString report = tested.first().at(2).toString();
        QVERIFY(report.contains("bus address FF, standard frames: no answer"));
        QVERIFY(report.contains("bus address 00, standard frames: answered"));
        QVERIFY(report.contains("1 tag(s) on the reader"));
    }

    void stationReportsSilentReader() {
        Station station;
        station.configure(simulatorSettings({{"busAddress", "05"}}));
        station.simulator()->setAnswersBroadcast(false);
        // Only 00 answers; 05 is tried first and fails.
        QSignalSpy tested(&station, &Station::connectionTested);
        station.testConnection();
        QVERIFY(tested.first().at(0).toBool());
        QVERIFY(tested.first().at(2).toString().contains("bus address 05, standard frames: no answer"));
    }

    void networkReader() {
        FakeNetworkReader wand;
        wand.reader.addTag(SimulatedTransport::makeTag("techlogic", 12));
        const QString expected = *decodeItg16(SimulatedTransport::makeTag("itg16", 12).memory, {0x00, 0x10});
        Station station;
        station.configure(simulatorSettings({{"reader", "tcp"}, {"networkHost", "127.0.0.1"}, {"networkPort", wand.port()}}));
        QSignalSpy states(&station, &Station::readerChanged);
        const QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("converted"));
        QCOMPARE(result.value("itemId").toString(), expected);
        QVERIFY(states.first().at(1).toString().contains("FEIG network reader at 127.0.0.1"));
        station.shutdown();
        QCOMPARE(decodeIso28560(wand.reader.tags().first().memory)->itemId, expected);
        QCOMPARE(wand.reader.tags().first().dsfid, IsoDsfid);
    }

    void networkReaderUnreachable() {
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost, 0));
        const quint16 port = closed.serverPort();
        closed.close();
        Station station;
        station.configure(simulatorSettings({{"reader", "tcp"}, {"networkHost", "127.0.0.1"}, {"networkPort", port}}));
        QSignalSpy states(&station, &Station::readerChanged);
        station.pollOnce();
        QCOMPARE(states.last().first().toString(), QString("offline"));
        QVERIFY(states.last().at(1).toString().contains("Couldn't connect"));
    }

    void networkReaderNeedsHost() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QVERIFY(!backend.saveSettings({{"reader", "tcp"}}));
        QVERIFY(backend.status().contains("IP address"));
        QVERIFY(backend.saveSettings({{"reader", "tcp"}, {"networkHost", " 192.0.2.10 "}, {"networkPort", 10001}}));
        QCOMPARE(backend.settings().value("networkHost").toString(), QString("192.0.2.10"));
    }

    void sounds() {
        const QByteArray wav = Sounds::wave("success");
        QVERIFY(wav.startsWith("RIFF"));
        QCOMPARE(wav.mid(8, 4), QByteArray("WAVE"));
        QVERIFY(wav.size() > 10000);
    }

    void backendSettings() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QVERIFY(backend.simulator());
        QVERIFY(!backend.saveSettings({{"busAddress", "XYZ"}}));
        QVERIFY(!backend.saveSettings({{"ownerInstitution", "not valid"}}));
        QVERIFY(!backend.saveSettings({{"afiSecured", "C2"}}));
        QVERIFY(backend.saveSettings({{"busAddress", "0x1"}, {"ownerInstitution", " DK-123 "}}));
        QCOMPARE(backend.settings().value("busAddress").toString(), QString("01"));
        QCOMPARE(backend.settings().value("ownerInstitution").toString(), QString("DK-123"));
        Backend reloaded(dir.path(), true);
        QCOMPARE(reloaded.settings().value("busAddress").toString(), QString("01"));
    }

    // A custom theme: saved as theme.xml, chosen, read back by a new Backend,
    // exported and imported elsewhere, and a broken file is refused.
    void makesCustomThemes() {
        QTemporaryDir dir;
        QVariantMap palette = appThemes().at(1).toMap().value("palette").toMap(); // Windows Dark
        palette.insert("name", "Branch colours");
        palette.insert("accent", "#ff8800");
        {
            Backend backend(dir.path(), true);
            backend.previewTheme(palette);
            QCOMPARE(backend.colors().value("id").toString(), QString("preview"));
            backend.endThemePreview();
            QVERIFY(backend.customTheme().isEmpty());
            QVERIFY(backend.saveCustomTheme(palette));
            QCOMPARE(backend.themeId(), QString("custom"));
            QCOMPARE(backend.colors().value("name").toString(), QString("Branch colours"));
            QCOMPARE(backend.colors().value("light").toBool(), false);
            QVERIFY(QFile::exists(QDir(dir.path()).filePath("theme.xml")));
        }
        Backend reopened(dir.path(), true);
        QCOMPARE(reopened.themeId(), QString("custom"));
        QCOMPARE(reopened.customTheme().value("accent").toString(), QString("#ff8800"));
        QCOMPARE(reopened.themes().at(1).toMap().value("id").toString(), QString("custom"));
        const QString exported = QDir(dir.path()).filePath("shared.xml");
        QVERIFY(reopened.exportTheme(QUrl::fromLocalFile(exported)));

        QTemporaryDir other;
        Backend elsewhere(other.path(), true);
        QVERIFY(elsewhere.importTheme(QUrl::fromLocalFile(exported)));
        QCOMPARE(elsewhere.colors().value("name").toString(), QString("Branch colours"));
        QFile broken(QDir(other.path()).filePath("broken.xml"));
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("<stacks-theme><color role=\"accent\">not a colour</color></stacks-theme>");
        broken.close();
        QVERIFY(!elsewhere.importTheme(QUrl::fromLocalFile(broken.fileName())));
        QCOMPARE(elsewhere.colors().value("name").toString(), QString("Branch colours"));
        QVERIFY(elsewhere.deleteCustomTheme());
        QCOMPARE(elsewhere.themeId(), QString("system"));
        QVERIFY(!QFile::exists(QDir(other.path()).filePath("theme.xml")));
    }

    void migratesOldData() {
        const auto write = [](const QString &path, const QByteArray &data) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(data);
        };
        const auto read = [](const QString &path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        // Wanddex wins over Retagger, and brings its inventory along.
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root.filePath("Wanddex/settings.json"), "{\"from\":\"wanddex\"}");
        write(root.filePath("Wanddex/retag-log.csv"), "log");
        write(root.filePath("Wanddex/inventory/report.json"), "report");
        write(root.filePath("Wanddex/inventory/scans.csv"), "scans");
        write(root.filePath("Retagger/settings.json"), "{\"from\":\"retagger\"}");
        const QString folder = root.filePath("STACKS");
        Backend::migrateOldData(folder);
        QCOMPARE(read(folder + "/settings.json"), QByteArray("{\"from\":\"wanddex\"}"));
        QCOMPARE(read(folder + "/retag-log.csv"), QByteArray("log"));
        QCOMPARE(read(folder + "/inventory/report.json"), QByteArray("report"));
        QCOMPARE(read(folder + "/inventory/scans.csv"), QByteArray("scans"));
        QVERIFY(QFile::exists(root.filePath("Wanddex/settings.json")));
        // Only once: the settings STACKS has are never replaced.
        write(root.filePath("Wanddex/settings.json"), "{\"from\":\"later\"}");
        Backend::migrateOldData(folder);
        QCOMPARE(read(folder + "/settings.json"), QByteArray("{\"from\":\"wanddex\"}"));

        // Without Wanddex, Retagger's settings come across.
        QTemporaryDir older;
        write(QDir(older.path()).filePath("Retagger/settings.json"), "{\"from\":\"retagger\"}");
        const QString fresh = QDir(older.path()).filePath("STACKS");
        Backend::migrateOldData(fresh);
        QCOMPARE(read(fresh + "/settings.json"), QByteArray("{\"from\":\"retagger\"}"));
        QVERIFY(!QFile::exists(fresh + "/inventory"));

        // Tag Magic wins over both, and brings everything: both logs, the
        // inventory and shelf reports.
        QTemporaryDir renamed;
        const QDir base(renamed.path());
        write(base.filePath("TagMagic/settings.json"), "{\"from\":\"tagmagic\"}");
        write(base.filePath("TagMagic/tag-writer-log.csv"), "written");
        write(base.filePath("TagMagic/inventory/previous/report.json"), "previous");
        write(base.filePath("Wanddex/settings.json"), "{\"from\":\"wanddex\"}");
        const QString stacks = base.filePath("STACKS");
        Backend::migrateOldData(stacks);
        QCOMPARE(read(stacks + "/settings.json"), QByteArray("{\"from\":\"tagmagic\"}"));
        QCOMPARE(read(stacks + "/tag-writer-log.csv"), QByteArray("written"));
        QCOMPARE(read(stacks + "/inventory/previous/report.json"), QByteArray("previous"));
        QVERIFY(QFile::exists(base.filePath("TagMagic/settings.json")));

        // GIFT, the newest old name, wins over Tag Magic.
        write(base.filePath("GIFT/settings.json"), "{\"from\":\"gift\"}");
        QVERIFY(QDir(base.filePath("STACKS")).removeRecursively());
        Backend::migrateOldData(stacks);
        QCOMPARE(read(stacks + "/settings.json"), QByteArray("{\"from\":\"gift\"}"));
    }

    void checksForNewReleases() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        ReleaseUpdates updates(QUrl(QString("http://127.0.0.1:%1/repos/Ampleforth/Koha-STACKS/releases/latest")
                                        .arg(server.serverPort())));
        QCOMPARE(updates.version(), QString(STACKS_VERSION));
        updates.check();
        QVERIFY(updates.checking());
        respondToReleaseCheck(server, "{\"tag_name\":\"v999.10.0\",\"html_url\":\"https://example.invalid/other-project\"}");
        QTRY_VERIFY(!updates.checking());
        QCOMPARE(updates.latestVersion(), QString("999.10.0"));
        QCOMPARE(updates.releaseUrl(), QUrl("https://github.com/Ampleforth/Koha-STACKS/releases/tag/v999.10.0"));
        QCOMPARE(updates.status(), QString("STACKS 999.10.0 is available."));

        for (const QByteArray &tag : {updates.version().toUtf8(), QByteArray("v0.0.0")}) {
            updates.check();
            respondToReleaseCheck(server, "{\"tag_name\":\"" + tag + "\"}");
            QTRY_VERIFY(!updates.checking());
            QVERIFY(updates.releaseUrl().isEmpty());
            QCOMPARE(updates.status(), QString("STACKS is up to date."));
        }

        updates.check();
        respondToReleaseCheck(server, "{\"tag_name\":\"v999.10.0-beta.1\",\"prerelease\":true}");
        QTRY_VERIFY(!updates.checking());
        QVERIFY(updates.releaseUrl().isEmpty());

        // A private repository (or one with no releases yet) answers 404.
        updates.check();
        respondToReleaseCheck(server, "{}", "404 Not Found");
        QTRY_VERIFY(!updates.checking());
        QVERIFY(updates.releaseUrl().isEmpty());
        QCOMPARE(updates.status(), QString("No public release was found on GitHub."));

        updates.check();
        respondToReleaseCheck(server, "{}");
        QTRY_VERIFY(!updates.checking());
        QVERIFY(updates.releaseUrl().isEmpty());
        QCOMPARE(updates.status(), QString("GitHub returned an unrecognized release version."));
    }

    void backendSavesConnectionReport() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QSignalSpy changed(&backend, &Backend::testResultChanged);
        backend.testConnection();
        QTRY_VERIFY_WITH_TIMEOUT(backend.testResult().contains("connection-test.txt"), 5000);
        QFile report(QDir(dir.path()).filePath("connection-test.txt"));
        QVERIFY(report.open(QIODevice::ReadOnly));
        QVERIFY(report.readAll().contains("Software version request"));
    }

    void backendConvertsAndLogs() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QCOMPARE(backend.page(), QString("home"));
        backend.openPage("retagger");
        QSignalSpy finished(&backend, &Backend::tagFinished);
        backend.simulate("itg16");
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty(), 5000);
        QCOMPARE(backend.lastResult().value("outcome").toString(), QString("converted"));
        QCOMPARE(backend.counts().value("converted").toInt(), 1);
        QFile log(QDir(dir.path()).filePath("retag-log.csv"));
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QStringList lines = QString::fromUtf8(log.readAll()).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines[1].contains("converted"));

        const QString exported = QDir(dir.path()).filePath("export.csv");
        QVERIFY(backend.exportResults(QUrl::fromLocalFile(exported)));
        QVERIFY(QFile::exists(exported));
    }

    // Tag Writer through the window's backend: the barcode box, the Koha
    // lookup (off until turned on), writing, overwriting and the log.
    void tagWriterSession() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        backend.openPage("writer");
        TagWriter *writer = backend.writer();
        QVERIFY(!writer->setBarcode("1234"));
        QVERIFY(writer->problem().contains("4 characters"));
        QVERIFY(writer->barcode().isEmpty());

        const QString barcode = writer->sampleBarcode();
        QVERIFY(writer->setBarcode(barcode));
        QVERIFY(writer->problem().isEmpty());
        QCOMPARE(writer->barcode(), barcode);
        QVERIFY(writer->lookup().isEmpty()); // off by default
        QCOMPARE(backend.settings().value("writerLookup").toBool(), false);
        backend.setWriterLookup(true);
        QCOMPARE(writer->lookup().value("state").toString(), QString("found"));
        const QString title = writer->lookup().value("title").toString();
        QVERIFY(!title.isEmpty());

        QSignalSpy handled(writer, &TagWriter::tagHandled);
        backend.simulate("blank");
        QTRY_VERIFY_WITH_TIMEOUT(!handled.isEmpty(), 5000);
        QCOMPARE(writer->lastResult().value("outcome").toString(), QString("written"));
        QCOMPARE(writer->lastResult().value("itemId").toString(), barcode);
        QCOMPARE(writer->lastResult().value("title").toString(), title);
        QVERIFY(writer->barcode().isEmpty());
        QVERIFY(writer->lookup().isEmpty());
        QCOMPARE(writer->counts().value("written").toInt(), 1);

        // A tag holding other data waits for Overwrite.
        backend.simulate("clear");
        const QString second = writer->sampleBarcode();
        QVERIFY(second != barcode);
        QVERIFY(writer->setBarcode(second));
        backend.simulate("itg16");
        QTRY_VERIFY_WITH_TIMEOUT(!writer->occupied().isEmpty(), 5000);
        QCOMPARE(writer->counts().value("written").toInt(), 1);
        writer->overwrite();
        QTRY_COMPARE_WITH_TIMEOUT(writer->counts().value("written").toInt(), 2, 5000);
        QCOMPARE(writer->lastResult().value("from").toString(), QString("itg16"));
        QCOMPARE(writer->lastResult().value("itemId").toString(), second);

        // Turned off again, the next barcode isn't looked up, and the choice is kept.
        backend.setWriterLookup(false);
        QVERIFY(writer->setBarcode(writer->sampleBarcode()));
        QVERIFY(writer->lookup().isEmpty());
        writer->cancelBarcode();
        QVERIFY(writer->barcode().isEmpty());
        QFile saved(QDir(dir.path()).filePath("settings.json"));
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(saved.readAll().contains("\"writerLookup\": false"));

        QFile log(QDir(dir.path()).filePath("tag-writer-log.csv"));
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QStringList lines = QString::fromUtf8(log.readAll()).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), 3);
        QVERIFY(lines[0].startsWith("time,uid,item_id,title"));
        QVERIFY(lines[1].contains(barcode) && lines[1].contains(title) && lines[1].contains("written"));
        const QString exported = QDir(dir.path()).filePath("written.csv");
        QVERIFY(writer->exportResults(QUrl::fromLocalFile(exported)));
        QVERIFY(QFile::exists(exported));
    }

    // Tag Writer's lookup asks Koha for the barcode, and says when Koha
    // doesn't know it.
    // The local service Koha's RFID plugin finds as MK Solutions' StaffStation.
    void staffServiceSpeaksMk() {
        StaffService service;
        QVERIFY(service.listen(0));
        const quint16 port = service.port();
        const QByteArray koha = "https://koha-staff.example.org";
        service.setAllowedOrigins({QString::fromLatin1(koha)});
        service.setItems({{Barcode, true}, {QStringLiteral("A<B"), false}});
        QSignalSpy contacted(&service, &StaffService::contacted);
        QSignalSpy refused(&service, &StaffService::refused);

        QByteArray r = staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha);
        QCOMPARE(httpStatus(r), 200);
        QCOMPARE(httpHeader(r, "Access-Control-Allow-Origin"), koha);
        QVERIFY(httpBody(r).contains("<item><barcode>" + Barcode.toLatin1() + "</barcode><is_secure>true</is_secure></item>"));
        QVERIFY(httpBody(r).contains("<item><barcode>A&lt;B</barcode><is_secure>false</is_secure></item>"));
        QCOMPARE(contacted.size(), 1);
        QCOMPARE(contacted.last().first().toString(), QString::fromLatin1(koha));

        // A program on this computer sends no origin.
        r = staffRequest(port, "GET", "/mkstaffstationapi/getitems/", {});
        QCOMPARE(httpStatus(r), 200);
        QVERIFY(httpHeader(r, "Access-Control-Allow-Origin").isEmpty());
        // Any other site is turned away, and Staff Circ hears about it.
        r = staffRequest(port, "GET", "/mkStaffStationAPI/getItems", "https://evil.example.net");
        QCOMPARE(httpStatus(r), 403);
        QVERIFY(httpHeader(r, "Access-Control-Allow-Origin").isEmpty());
        QVERIFY(!httpBody(r).contains(Barcode.toLatin1()));
        QCOMPARE(refused.size(), 1);
        QCOMPARE(refused.last().first().toString(), QString("https://evil.example.net"));
        // DNS rebinding: a name that isn't this computer's.
        r = staffRequest(port, "GET", "/mkStaffStationAPI/getItems", {}, {}, {}, "rebind.example.net:" + QByteArray::number(port));
        QCOMPARE(httpStatus(r), 403);
        QCOMPARE(refused.size(), 1);

        // The preflight before setSecurity's XML.
        r = staffRequest(port, "OPTIONS", "/mkStaffStationAPI/setSecurity", koha, {},
                         "Access-Control-Request-Method: PUT\r\nAccess-Control-Request-Headers: content-type\r\n"
                         "Access-Control-Request-Private-Network: true\r\n");
        QCOMPARE(httpStatus(r), 204);
        QCOMPARE(httpHeader(r, "Access-Control-Allow-Origin"), koha);
        QVERIFY(httpHeader(r, "Access-Control-Allow-Methods").contains("PUT"));
        QCOMPARE(httpHeader(r, "Access-Control-Allow-Headers"), QByteArray("content-type"));
        QCOMPARE(httpHeader(r, "Access-Control-Allow-Private-Network"), QByteArray("true"));

        QList<QVariantList> asked;
        connect(&service, &StaffService::securityRequested, this,
                [&](int id, const QString &barcode, bool secure, const QString &origin) {
            asked.append({barcode, secure, origin});
            const bool known = barcode == Barcode;
            service.finishSecurity(id, known, known ? QStringLiteral("Security off.") : QStringLiteral("Not on the reader."));
        });
        r = staffRequest(port, "PUT", "/mkStaffStationAPI/setSecurity", koha,
                         "<rfid><barcode>" + Barcode.toLatin1() + "</barcode><is_secure>false</is_secure></rfid>");
        QCOMPARE(httpStatus(r), 200);
        QCOMPARE(httpHeader(r, "Access-Control-Allow-Origin"), koha);
        QVERIFY(httpBody(r).contains("<status>ok</status>"));
        QCOMPARE(asked.size(), 1);
        QCOMPARE(asked.last(), (QVariantList{Barcode, false, QString::fromLatin1(koha)}));
        r = staffRequest(port, "PUT", "/mkStaffStationAPI/setSecurity", koha,
                         "<rfid><barcode>31234000000000</barcode><is_secure>true</is_secure></rfid>");
        QCOMPARE(httpStatus(r), 409);
        QVERIFY(httpBody(r).contains("<message>Not on the reader.</message>"));
        QCOMPARE(asked.last().value(1).toBool(), true);
        r = staffRequest(port, "PUT", "/mkStaffStationAPI/setSecurity", koha, "<rfid><barcode>1</barcode></rfid>");
        QCOMPARE(httpStatus(r), 400);
        r = staffRequest(port, "PUT", "/mkStaffStationAPI/setSecurity", "https://evil.example.net",
                         "<rfid><barcode>1</barcode><is_secure>false</is_secure></rfid>");
        QCOMPARE(httpStatus(r), 403);
        QCOMPARE(asked.size(), 2);
        QCOMPARE(httpStatus(staffRequest(port, "GET", "/mkStaffStationAPI/setSecurity", koha)), 405);
        QCOMPARE(httpStatus(staffRequest(port, "GET", "/", koha)), 404);

        QCOMPARE(StaffService::originOf(QUrl("https://Koha-Staff.example.org/cgi-bin/koha/")), QString(koha));
        QCOMPARE(StaffService::originOf(QUrl("http://koha.example.org:8080/")), QString("http://koha.example.org:8080"));
        QCOMPARE(StaffService::originOf(QUrl("https://koha.example.org:443")), QString("https://koha.example.org"));
        QVERIFY(StaffService::originOf(QUrl("file:///koha")).isEmpty());
        service.close();
        QVERIFY(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha).isEmpty());
    }

    void staffCircSetsSecurity() {
        Station station;
        station.configure(simulatorSettings({{"task", "circulate"}}));
        auto *sim = station.simulator();
        sim->addTag(SimulatedTransport::makeTag("iso", 51, Barcode));
        sim->addTag(SimulatedTransport::makeTag("3m", 52));
        QSignalSpy pad(&station, &Station::padChanged);
        QSignalSpy set(&station, &Station::securitySet);
        station.start();
        station.pollOnce();
        QVERIFY(!pad.isEmpty());
        QVariantList items = pad.last().first().toList();
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].toMap().value("itemId").toString(), Barcode);
        QCOMPARE(items[0].toMap().value("format").toString(), QString("iso"));
        QCOMPARE(items[0].toMap().value("afi").toString(), QString("07"));
        QCOMPARE(items[0].toMap().value("secured").toBool(), true);
        QCOMPARE(items[1].toMap().value("format").toString(), QString("3m"));
        QCOMPARE(items[1].toMap().value("afi").toString(), QString("D7"));
        const QString threeM = items[1].toMap().value("itemId").toString();
        QVERIFY(!threeM.isEmpty());
        // Reading again changes nothing, so the list isn't sent again.
        station.pollOnce();
        QCOMPARE(pad.size(), 1);

        auto answer = [&] { return set.last().first().toMap(); };
        station.setSecurity(1, Barcode, false); // checked out
        QCOMPARE(answer().value("id").toInt(), 1);
        QCOMPARE(answer().value("outcome").toString(), QString("unsecured"));
        QCOMPARE(answer().value("message").toString(), QString("AFI C2."));
        QCOMPARE(sim->tags()[0].afi, quint8(0xC2));
        QCOMPARE(pad.last().first().toList()[0].toMap().value("secured").toBool(), false);
        station.setSecurity(2, threeM, false);
        QCOMPARE(sim->tags()[1].afi, quint8(0xDA)); // 3M keeps its own pair
        station.setSecurity(3, Barcode, false);
        QCOMPARE(answer().value("message").toString(), QString("It was already off (AFI C2)."));
        station.setSecurity(4, Barcode, true); // checked in
        QCOMPARE(answer().value("outcome").toString(), QString("secured"));
        QCOMPARE(sim->tags()[0].afi, quint8(0x07));
        // RF noise fails a write now and then: it's tried again.
        sim->failAfiWrites(2);
        station.setSecurity(41, Barcode, false);
        QCOMPARE(answer().value("outcome").toString(), QString("unsecured"));
        QCOMPARE(sim->tags()[0].afi, quint8(0xC2));
        sim->failAfiWrites(3);
        station.setSecurity(42, Barcode, true);
        QCOMPARE(answer().value("outcome").toString(), QString("failed"));
        QCOMPARE(sim->tags()[0].afi, quint8(0xC2));
        sim->failAfiWrites(0);
        station.setSecurity(43, Barcode, true);
        QCOMPARE(sim->tags()[0].afi, quint8(0x07));
        station.setSecurity(5, QStringLiteral("31234000000000"), true);
        QCOMPARE(answer().value("outcome").toString(), QString("failed"));
        QCOMPARE(answer().value("message").toString(), QString("Item 31234000000000 isn't on the reader."));

        // A case and its disc: two tags with one barcode change together.
        sim->addTag(SimulatedTransport::makeTag("iso", 53, Barcode));
        station.pollOnce();
        QCOMPARE(pad.last().first().toList().size(), 3);
        station.setSecurity(6, Barcode, false);
        QCOMPARE(answer().value("message").toString(), QString("AFI C2 on 2 tags."));
        QCOMPARE(sim->tags()[0].afi, quint8(0xC2));
        QCOMPARE(sim->tags()[2].afi, quint8(0xC2));

        // A tag the reader misses for a poll stays listed (readers miss one
        // now and then); gone for about a second, it's off the list.
        sim->clearTags();
        station.pollOnce();
        QCOMPARE(pad.last().first().toList().size(), 3);
        for (int i = 0; i < 3; ++i)
            station.pollOnce();
        QVERIFY(pad.last().first().toList().isEmpty());

        // A locked AFI can't change.
        auto locked = SimulatedTransport::makeTag("iso", 54, Barcode);
        locked.afiLocked = true;
        sim->addTag(locked);
        station.pollOnce();
        station.setSecurity(7, Barcode, false);
        QCOMPARE(answer().value("outcome").toString(), QString("failed"));
        QVERIFY(answer().value("message").toString().contains("is locked"));

        // Paused: nothing is written, and the list is empty.
        station.stop();
        QVERIFY(pad.last().first().toList().isEmpty());
        station.setSecurity(8, Barcode, true);
        QCOMPARE(answer().value("outcome").toString(), QString("failed"));
        QCOMPARE(sim->tags()[0].afi, quint8(0x07));
    }

    // Some readers report a tag once, then leave it out of the inventory while
    // it stays on the reader (seen with an MR101): a listed tag the inventory
    // leaves out is asked for by its UID, and stays listed while it answers.
    void staffCircKeepsTagsReportedOnce() {
        Station station;
        station.configure(simulatorSettings({{"task", "circulate"}}));
        auto *sim = station.simulator();
        sim->setReportsOnce(true);
        sim->addTag(SimulatedTransport::makeTag("iso", 81, Barcode));
        sim->addTag(SimulatedTransport::makeTag("iso", 82));
        QSignalSpy pad(&station, &Station::padChanged);
        QSignalSpy set(&station, &Station::securitySet);
        QSignalSpy field(&station, &Station::fieldChanged);
        station.start();
        for (int i = 0; i < 12; ++i)
            station.pollOnce();
        QCOMPARE(pad.last().first().toList().size(), 2);
        QCOMPARE(field.last().first().toInt(), 2);
        station.setSecurity(1, Barcode, false);
        QCOMPARE(set.last().first().toMap().value("outcome").toString(), QString("unsecured"));
        QCOMPARE(pad.last().first().toList().size(), 2);
        QCOMPARE(pad.last().first().toList()[0].toMap().value("secured").toBool(), false);

        // Lifted off: gone about a second later; put back, listed again.
        sim->clearTags();
        for (int i = 0; i < 4; ++i)
            station.pollOnce();
        QVERIFY(pad.last().first().toList().isEmpty());
        QCOMPARE(field.last().first().toInt(), 0);
        sim->addTag(SimulatedTransport::makeTag("iso", 81, Barcode));
        for (int i = 0; i < 6; ++i)
            station.pollOnce();
        QCOMPARE(pad.last().first().toList().size(), 1);
        QCOMPARE(pad.last().first().toList()[0].toMap().value("itemId").toString(), Barcode);
    }

    void staffCircKeepsOnOffSecurity() {
        // Tags left as ITG 16 or Tech Logic use their own pair: 01 on, 00 off.
        Station station;
        station.configure(simulatorSettings({{"task", "circulate"}}));
        auto *sim = station.simulator();
        sim->addTag(SimulatedTransport::makeTag("techlogic", 71));
        auto onLoan = SimulatedTransport::makeTag("techlogic", 72);
        onLoan.afi = AfiSecurityOff;
        sim->addTag(onLoan);
        auto earlier = SimulatedTransport::makeTag("techlogic", 73); // given ISO's values before
        earlier.afi = 0xC2;
        sim->addTag(earlier);
        auto itg16 = SimulatedTransport::makeTag("itg16", 74);
        itg16.afi = AfiSecurityOff;
        sim->addTag(itg16);
        QSignalSpy pad(&station, &Station::padChanged);
        QSignalSpy set(&station, &Station::securitySet);
        station.start();
        station.pollOnce();
        const auto padItem = [&](int index) {
            const QString uid = hex(sim->tags()[index].uid, {});
            for (const QVariant &entry : pad.last().first().toList())
                if (entry.toMap().value("uid").toString() == uid)
                    return entry.toMap();
            return QVariantMap();
        };
        QCOMPARE(padItem(0).value("format").toString(), QString("techlogic"));
        QCOMPARE(padItem(0).value("afi").toString(), QString("01"));
        QCOMPARE(padItem(0).value("secured").toBool(), true);
        QCOMPARE(padItem(1).value("afi").toString(), QString("00"));
        QCOMPARE(padItem(1).value("secured").toBool(), false);
        QCOMPARE(padItem(2).value("secured").toBool(), false);

        auto answer = [&] { return set.last().first().toMap(); };
        const QString first = padItem(0).value("itemId").toString();
        station.setSecurity(1, first, false); // checked out
        QCOMPARE(answer().value("outcome").toString(), QString("unsecured"));
        QCOMPARE(answer().value("message").toString(), QString("AFI 00."));
        QCOMPARE(sim->tags()[0].afi, AfiSecurityOff);
        QCOMPARE(padItem(0).value("secured").toBool(), false);
        station.setSecurity(2, first, true); // checked in
        QCOMPARE(answer().value("outcome").toString(), QString("secured"));
        QCOMPARE(sim->tags()[0].afi, AfiSecurityOn);
        station.setSecurity(3, padItem(1).value("itemId").toString(), false);
        QCOMPARE(answer().value("message").toString(), QString("It was already off (AFI 00)."));
        station.setSecurity(4, padItem(2).value("itemId").toString(), true);
        QCOMPARE(sim->tags()[2].afi, AfiSecurityOn); // back to Tech Logic's own
        QCOMPARE(padItem(3).value("format").toString(), QString("itg16"));
        QCOMPARE(padItem(3).value("secured").toBool(), false);
        station.setSecurity(5, padItem(3).value("itemId").toString(), true);
        QCOMPARE(sim->tags()[3].afi, AfiSecurityOn);
        station.setSecurity(6, padItem(3).value("itemId").toString(), false);
        QCOMPARE(sim->tags()[3].afi, AfiSecurityOff);

        // Rewritten as ISO 28560-2, each keeps its security in ISO's values.
        station.configure(simulatorSettings({{"task", "circulate"}, {"circRetag", true}}));
        for (int i = 0; i < 4; ++i)
            station.pollOnce();
        QCOMPARE(padItem(1).value("format").toString(), QString("iso"));
        QCOMPARE(padItem(1).value("afi").toString(), QString("C2"));
        QCOMPARE(padItem(1).value("secured").toBool(), false);
        QCOMPARE(padItem(0).value("afi").toString(), QString("07"));
        QCOMPARE(padItem(3).value("afi").toString(), QString("C2"));
        station.setSecurity(7, first, false);
        QCOMPARE(sim->tags()[0].afi, quint8(0xC2));
    }

    void staffCircRewritesOlderTags() {
        Station station;
        station.configure(simulatorSettings({{"task", "circulate"}}));
        auto *sim = station.simulator();
        sim->addTag(SimulatedTransport::makeTag("itg16", 61));
        const QByteArray original = sim->tags()[0].memory;
        QSignalSpy pad(&station, &Station::padChanged);
        QSignalSpy finished(&station, &Station::tagFinished);
        station.start();
        station.pollOnce();
        QVariantMap item = pad.last().first().toList()[0].toMap();
        QCOMPARE(item.value("format").toString(), QString("itg16"));
        QCOMPARE(item.value("outcome").toString(), QString("read"));
        const QString itemId = item.value("itemId").toString();
        QVERIFY(!itemId.isEmpty());
        QCOMPARE(sim->tags()[0].memory, original); // off by default: nothing written

        // Turned on: the older tag on the reader is rewritten, its security kept.
        station.configure(simulatorSettings({{"task", "circulate"}, {"circRetag", true}}));
        station.pollOnce();
        QCOMPARE(finished.last().first().toMap().value("outcome").toString(), QString("converted"));
        QCOMPARE(finished.last().first().toMap().value("from").toString(), QString("itg16"));
        item = pad.last().first().toList()[0].toMap();
        QCOMPARE(item.value("format").toString(), QString("iso"));
        QCOMPARE(item.value("itemId").toString(), itemId);
        QCOMPARE(item.value("afi").toString(), QString("07"));
        QCOMPARE(decodeIso28560(sim->tags()[0].memory)->itemId, itemId);
        QCOMPARE(sim->tags()[0].dsfid, IsoDsfid);

        // An item on loan stays on loan.
        auto onLoan = SimulatedTransport::makeTag("3m", 62);
        onLoan.afi = 0xDA;
        sim->addTag(onLoan);
        station.pollOnce();
        item = pad.last().first().toList()[1].toMap();
        QCOMPARE(item.value("outcome").toString(), QString("converted"));
        QCOMPARE(item.value("afi").toString(), QString("C2"));
        QCOMPARE(item.value("secured").toBool(), false);

        // A tag that can't be rewritten is still served with its old ID.
        sim->addTag(SimulatedTransport::makeTag("locked", 63));
        station.pollOnce();
        item = pad.last().first().toList()[2].toMap();
        QCOMPARE(item.value("outcome").toString(), QString("unconverted"));
        QCOMPARE(item.value("format").toString(), QString("itg16"));
        QVERIFY(!item.value("itemId").toString().isEmpty());
        QVERIFY(item.value("message").toString().contains("locked"));
    }

    void staffCircAsksKoha() {
        FakeKoha koha;
        koha.items = {FakeKoha::item(7, Barcode, "FIC BAKER")};
        const quint16 port = freePort();
        qputenv("STACKS_STAFFCIRC_PORT", QByteArray::number(port));
        StaffCirc circ;
        KohaSession session;
        circ.setSession(&session);
        circ.configure({{"kohaUrl", koha.url()}});
        QVERIFY(!circ.kohaChecks());
        QVERIFY(signInTo(session, koha));
        QVERIFY(circ.kohaChecks());
        circ.koha()->setPacing(0, 10);
        circ.setCheckDelays({30, 30, 30, 30});
        circ.open();
        // The reader, as the Station answers.
        connect(&circ, &StaffCirc::securityRequested, &circ, [&circ](int id, const QString &itemId, bool secure) {
            QTimer::singleShot(0, &circ, [&circ, id, itemId, secure] {
                circ.securitySet({{"id", id}, {"itemId", itemId}, {"secure", secure},
                                  {"outcome", secure ? "secured" : "unsecured"}, {"message", secure ? "AFI 07." : "AFI C2."}});
            });
        });
        QSignalSpy alerts(&circ, &StaffCirc::alert);
        const QString unknown = QStringLiteral("3123400099999") + checkDigitFor("3123400099999");
        auto tag = [](const QString &itemId, const QString &uid) {
            return QVariantMap{{"uid", uid}, {"itemId", itemId}, {"secured", true}, {"afi", "07"},
                               {"formatName", "ISO 28560-2"}, {"outcome", "read"}};
        };
        circ.setPad({tag(Barcode, "E004010000310001"), tag(unknown, "E004010000310002")});
        auto kohaOf = [&circ](int row) { return circ.items().value(row).toMap().value("koha").toString(); };
        auto put = [&](const QString &barcode, bool secure) {
            return staffRequest(port, "PUT", "/mkStaffStationAPI/setSecurity", koha.url().toLatin1(),
                                "<rfid><barcode>" + barcode.toLatin1() + "</barcode><is_secure>"
                                    + (secure ? "true" : "false") + "</is_secure></rfid>");
        };

        // Checked out: Koha says so.
        QCOMPARE(httpStatus(put(Barcode, false)), 200);
        QCOMPARE(kohaOf(0), QString("checking"));
        koha.items[0].insert("checked_out_date", "2026-12-30T23:59:00+00:00");
        QTRY_COMPARE_WITH_TIMEOUT(kohaOf(0), QString("out"), 5000);
        QCOMPARE(circ.items().value(0).toMap().value("kohaText").toString(), QString("Checked out"));
        QVERIFY(koha.filters.last().contains(Barcode));
        QVERIFY(alerts.isEmpty());

        // Checked in, but Koha still has it out: a notice.
        QCOMPARE(httpStatus(put(Barcode, true)), 200);
        QTRY_COMPARE_WITH_TIMEOUT(kohaOf(0), QString("stillOut"), 5000);
        QCOMPARE(alerts.size(), 1);
        QCOMPARE(alerts.first().first().toBool(), false);

        // Koha refused the checkout, so the item has no security and isn't
        // checked out: an error. Koha is still asked while it's on the reader.
        koha.items[0].insert("checked_out_date", QJsonValue());
        QCOMPARE(httpStatus(put(Barcode, false)), 200);
        QTRY_COMPARE_WITH_TIMEOUT(kohaOf(0), QString("notOut"), 5000);
        QCOMPARE(alerts.last().first().toBool(), true);
        QVERIFY(circ.status().contains("hasn't checked out"));

        // A barcode Koha doesn't know.
        QCOMPARE(httpStatus(put(unknown, false)), 200);
        QTRY_COMPARE_WITH_TIMEOUT(kohaOf(1), QString("unknown"), 5000);
        QCOMPARE(circ.items().value(1).toMap().value("kohaText").toString(), QString("Not in Koha"));

        // By hand: Koha isn't asked.
        const int asked = koha.itemRequests;
        circ.setManual(true);
        circ.setSecurity(Barcode, false);
        QTRY_COMPARE_WITH_TIMEOUT(circ.items().value(0).toMap().value("action").toString(), QString("manual"), 5000);
        QTest::qWait(200);
        QCOMPARE(koha.itemRequests, asked);
        QVERIFY(kohaOf(0).isEmpty());
        circ.close();
        QVERIFY(!circ.manual());
        qunsetenv("STACKS_STAFFCIRC_PORT");
    }

    void staffCircSession() {
        QTemporaryDir dir;
        const QString koha = QStringLiteral("https://koha-staff.example.org");
        QFile settingsFile(QDir(dir.path()).filePath("settings.json"));
        QVERIFY(settingsFile.open(QIODevice::WriteOnly));
        settingsFile.write(QJsonDocument(QJsonObject{{"reader", "simulator"}, {"kohaUrl", koha + "/"}}).toJson());
        settingsFile.close();
        const quint16 port = freePort();
        qputenv("STACKS_STAFFCIRC_PORT", QByteArray::number(port));
        Backend backend(dir.path());
        StaffCirc *circ = backend.staffCirc();
        QCOMPARE(circ->kohaState(), QString("closed"));
        QVERIFY(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha.toLatin1()).isEmpty());

        backend.openPage("staffcirc");
        QCOMPARE(circ->kohaState(), QString("waiting"));
        QCOMPARE(circ->sites(), QStringList{koha});
        backend.simulateItem(Barcode, "iso");
        QTRY_COMPARE_WITH_TIMEOUT(circ->items().size(), 1, 5000);
        QByteArray r = staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha.toLatin1());
        QCOMPARE(httpStatus(r), 200);
        QVERIFY(httpBody(r).contains("<barcode>" + Barcode.toLatin1() + "</barcode><is_secure>true</is_secure>"));
        QCOMPARE(circ->kohaState(), QString("connected"));
        QCOMPARE(circ->kohaSite(), koha);

        // Another site asks first.
        const QByteArray other = "https://koha.example.net:8443";
        QCOMPARE(httpStatus(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", other)), 403);
        QCOMPARE(circ->askingSite(), QString::fromLatin1(other));
        circ->allowSite();
        QVERIFY(circ->askingSite().isEmpty());
        QCOMPARE(backend.settings().value("staffCircSites").toStringList(), QStringList{QString::fromLatin1(other)});
        QCOMPARE(httpStatus(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", other)), 200);
        circ->forgetSites();
        QCOMPARE(httpStatus(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", other)), 403);
        circ->refuseSite();
        QCOMPARE(httpStatus(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", other)), 403);
        QVERIFY(circ->askingSite().isEmpty()); // refused for this session

        // Koha checks the item out.
        r = staffRequest(port, "PUT", "/mkStaffStationAPI/setSecurity", koha.toLatin1(),
                         "<rfid><barcode>" + Barcode.toLatin1() + "</barcode><is_secure>false</is_secure></rfid>");
        QCOMPARE(httpStatus(r), 200);
        QVERIFY(httpBody(r).contains("<status>ok</status>"));
        QTRY_VERIFY_WITH_TIMEOUT(httpBody(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha.toLatin1()))
                                     .contains("<is_secure>false</is_secure>"), 5000);
        QVariantMap item = circ->items().value(0).toMap();
        QCOMPARE(item.value("action").toString(), QString("checkout"));
        QCOMPARE(item.value("actionOutcome").toString(), QString("unsecured"));
        QCOMPARE(item.value("secured").toBool(), false);
        // With nobody signed in to Koha, its answer isn't known.
        QCOMPARE(item.value("koha").toString(), QString("unchecked"));
        QCOMPARE(item.value("kohaText").toString(), QString("Sent to Check out"));
        QVERIFY(circ->status().contains(Barcode));
        r = staffRequest(port, "PUT", "/mkStaffStationAPI/setSecurity", koha.toLatin1(),
                         "<rfid><barcode>31234000000000</barcode><is_secure>true</is_secure></rfid>");
        QCOMPARE(httpStatus(r), 409);
        QVERIFY(circ->status().contains("isn't on the reader"));

        // The Manual security toggle: Koha sees nothing, and its requests
        // are turned away.
        circ->setManual(true);
        QVERIFY(!httpBody(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha.toLatin1())).contains("<item>"));
        r = staffRequest(port, "PUT", "/mkStaffStationAPI/setSecurity", koha.toLatin1(),
                         "<rfid><barcode>" + Barcode.toLatin1() + "</barcode><is_secure>true</is_secure></rfid>");
        QCOMPARE(httpStatus(r), 409);
        QVERIFY(httpBody(r).contains("Manual security toggle"));
        QCOMPARE(circ->items().value(0).toMap().value("secured").toBool(), false);
        circ->setSecurity(Barcode, true);
        QTRY_VERIFY_WITH_TIMEOUT(circ->items().value(0).toMap().value("secured").toBool(), 5000);
        item = circ->items().value(0).toMap();
        QCOMPARE(item.value("action").toString(), QString("manual"));
        QCOMPARE(item.value("actionMessage").toString(), QString("AFI 07."));
        QVERIFY(!item.contains("koha"));
        circ->setAllSecurity(false);
        QTRY_VERIFY_WITH_TIMEOUT(!circ->items().value(0).toMap().value("secured").toBool(), 5000);
        circ->setAllSecurity(true);
        QTRY_VERIFY_WITH_TIMEOUT(circ->items().value(0).toMap().value("secured").toBool(), 5000);
        // Closed, the item stays hidden from Koha until it's lifted off.
        circ->setManual(false);
        QVERIFY(circ->items().value(0).toMap().value("held").toBool());
        QVERIFY(!httpBody(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha.toLatin1())).contains("<item>"));
        r = staffRequest(port, "PUT", "/mkStaffStationAPI/setSecurity", koha.toLatin1(),
                         "<rfid><barcode>" + Barcode.toLatin1() + "</barcode><is_secure>false</is_secure></rfid>");
        QCOMPARE(httpStatus(r), 409);
        QVERIFY(circ->items().value(0).toMap().value("secured").toBool());

        // Rewriting older tags: off by default.
        QCOMPARE(backend.settings().value("circRetag").toBool(), false);
        backend.setCircRetag(true);
        const QString older = QStringLiteral("3123400012346") + checkDigitFor("3123400012346");
        backend.simulateItem(older, "itg16");
        QTRY_COMPARE_WITH_TIMEOUT(circ->items().size(), 2, 5000);
        item = circ->items().value(1).toMap();
        QCOMPARE(item.value("itemId").toString(), older);
        QCOMPARE(item.value("outcome").toString(), QString("converted"));
        QCOMPARE(item.value("fromName").toString(), QString("ITG 16"));
        QCOMPARE(item.value("held").toBool(), false);
        r = staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha.toLatin1());
        QVERIFY(httpBody(r).contains(older.toLatin1()) && !httpBody(r).contains(Barcode.toLatin1()));
        QFile log(QDir(dir.path()).filePath("retag-log.csv"));
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QString logged = QString::fromUtf8(log.readAll());
        QVERIFY(logged.contains(older) && logged.contains("converted"));
        QVERIFY(!logged.contains(Barcode)); // check-outs aren't logged
        QFile saved(QDir(dir.path()).filePath("settings.json"));
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(saved.readAll().contains("\"circRetag\": true"));

        // Lifted off, the item is forgotten after a moment, and Koha sees it
        // when it's put back.
        backend.simulate("clear");
        QTRY_VERIFY_WITH_TIMEOUT(circ->items().isEmpty(), 5000);
        QTest::qWait(3200);
        backend.simulateItem(Barcode, "iso");
        QTRY_VERIFY_WITH_TIMEOUT(httpBody(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha.toLatin1()))
                                     .contains(Barcode.toLatin1()), 5000);
        QVERIFY(!circ->items().value(0).toMap().contains("action"));

        // Leaving Staff Circ closes the service.
        backend.openPage("home");
        QCOMPARE(circ->kohaState(), QString("closed"));
        QVERIFY(circ->items().isEmpty());
        QVERIFY(!circ->manual());
        QVERIFY(staffRequest(port, "GET", "/mkStaffStationAPI/getItems", koha.toLatin1()).isEmpty());
        qunsetenv("STACKS_STAFFCIRC_PORT");
    }

    void tagWriterLooksUpKoha() {
        FakeKoha koha;
        koha.items = {FakeKoha::item(7, Barcode, "FIC BAKER")};
        QTemporaryDir dir;
        TagWriter writer(dir.path());
        QVariantMap settings = Backend::defaultSettings();
        settings.insert("writerLookup", true);
        KohaSession session;
        writer.setSession(&session);
        writer.configure(settings);
        writer.koha()->setPacing(0, 10);
        QVERIFY(writer.setBarcode(Barcode));
        QCOMPARE(writer.lookup().value("state").toString(), QString("off"));
        // Signing in looks up the barcode that was waiting.
        QVERIFY(signInTo(session, koha));
        QCOMPARE(writer.lookup().value("state").toString(), QString("looking"));
        QTRY_COMPARE_WITH_TIMEOUT(writer.lookup().value("state").toString(), QString("found"), 5000);
        QCOMPARE(writer.lookup().value("title").toString(), QString("The Quiet Harbor: a novel"));
        QCOMPARE(writer.lookup().value("callNumber").toString(), QString("FIC BAKER"));
        QVERIFY(koha.filters.last().contains(Barcode));

        const QString unknown = QStringLiteral("3123400099999") + checkDigitFor("3123400099999");
        QVERIFY(writer.setBarcode(unknown));
        QTRY_COMPARE_WITH_TIMEOUT(writer.lookup().value("state").toString(), QString("missing"), 5000);

        // Off: Koha isn't asked at all.
        const int requests = koha.itemRequests;
        settings.insert("writerLookup", false);
        writer.configure(settings);
        QVERIFY(writer.lookup().isEmpty());
        QVERIFY(writer.setBarcode(Barcode));
        QTest::qWait(100);
        QCOMPARE(koha.itemRequests, requests);
        QVERIFY(writer.lookup().isEmpty());
    }

    void inventoryRules() {
        using namespace inventory;
        Scope scope;
        scope.library = "MAIN";
        scope.locations = {"FIC"};
        scope.callNumberFrom = "FIC B";
        scope.callNumberTo = "fic d";
        QVERIFY(scope.inCallNumberRange("FIC BAKER"));
        QVERIFY(scope.inCallNumberRange("fic  castillo"));
        QVERIFY(scope.inCallNumberRange("FIC DUBOIS")); // starts with the "to" value
        QVERIFY(!scope.inCallNumberRange("FIC ABBOTT"));
        QVERIFY(!scope.inCallNumberRange("FIC EVANS"));
        QCOMPARE(QJsonDocument(scope.kohaFilter()).toJson(QJsonDocument::Compact),
                 QByteArray(R"({"-and":[{"home_library_id":"MAIN"},{"-or":[{"location":["FIC"]},{"permanent_location":["FIC"]}]}]})"));
        Scope holding = scope;
        holding.byHoldingLibrary = true;
        holding.locations.clear();
        QCOMPARE(QJsonDocument(holding.kohaFilter()).toJson(QJsonDocument::Compact), QByteArray(R"({"holding_library_id":"MAIN"})"));

        Item shelf;
        shelf.barcode = Barcode;
        shelf.callNumber = "FIC CASTILLO";
        shelf.homeLibrary = shelf.holdingLibrary = "MAIN";
        const Rules rules;
        QVERIFY(expectedOnShelf(shelf, scope));
        QVERIFY(problems(shelf, scope, rules).isEmpty());

        Item withdrawn = shelf;
        withdrawn.withdrawn = 1;
        QVERIFY(!expectedOnShelf(withdrawn, scope));
        QCOMPARE(problems(withdrawn, scope, rules), QStringList{"Withdrawn"});
        Item out = shelf;
        out.dueDate = "2026-12-24T23:59:00+00:00";
        QVERIFY(!expectedOnShelf(out, scope));
        QCOMPARE(problems(out, scope, rules), QStringList{"Checked out, due 2026-12-24"});
        Item lost = shelf;
        lost.lost = 2;
        lost.lostName = "Long overdue";
        QCOMPARE(problems(lost, scope, rules), QStringList{"Marked lost (Long overdue)"});
        Item elsewhere = shelf;
        elsewhere.holdingLibrary = "EAST";
        QVERIFY(!expectedOnShelf(elsewhere, scope));
        QCOMPARE(problems(elsewhere, scope, rules), QStringList{"Koha shows it at EAST"});
        Item outside = shelf;
        outside.callNumber = "FIC ZIELINSKI";
        QVERIFY(!expectedOnShelf(outside, scope));
        QCOMPARE(problems(outside, scope, rules), QStringList{"Call number FIC ZIELINSKI is outside FIC B to fic d"});

        Item reference = shelf;
        reference.notForLoan = 1;
        QVERIFY(expectedOnShelf(reference, scope));
        QVERIFY(problems(reference, scope, rules).isEmpty());
        const Rules strict = Rules::fromMap({{"problemNotForLoan", true}, {"problemWithdrawn", false}});
        QCOMPARE(problems(reference, scope, strict).size(), 1);
        QVERIFY(problems(withdrawn, scope, strict).isEmpty());
        Item ordered = shelf;
        ordered.notForLoan = -1;
        QVERIFY(!expectedOnShelf(ordered, scope));

        // Saved reports keep everything the lists and exports show.
        Item full = withdrawn;
        full.title = "The Quiet Harbor: a novel";
        full.withdrawnName = "Withdrawn";
        full.lastSeen = "2026-01-02";
        const Item copy = Item::fromJson(full.toJson());
        QCOMPARE(copy.title, full.title);
        QCOMPARE(copy.withdrawn, 1);
        QCOMPARE(copy.lastSeen, full.lastSeen);
        QCOMPARE(copy.callNumber, full.callNumber);
    }

    void kohaPullsInPages() {
        FakeKoha koha;
        for (int id = 1; id <= 5; ++id)
            koha.items.append(FakeKoha::item(id * 10, QStringLiteral("3999900%1").arg(id), QStringLiteral("FIC %1").arg(id)));
        koha.items[1].insert("lost_status", 2);
        koha.items[2].insert("withdrawn", 1);
        koha.throttle = 1;
        KohaClient client;
        client.setPacing(0, 10);
        client.setPageSize(2);
        KohaSession session;
        client.setSession(&session);
        QVERIFY(!client.configured());

        QList<inventory::Item> items;
        QString failure;
        bool done = false;
        QList<int> progress;
        connect(&client, &KohaClient::itemsReady, this, [&](const QList<inventory::Item> &list) { items = list; done = true; });
        connect(&client, &KohaClient::failed, this, [&](const QString &message) { failure = message; done = true; });
        connect(&client, &KohaClient::progress, this, [&](int count, int total) { progress << count; QCOMPARE(total, 5); });
        inventory::Scope scope;
        scope.library = "MAIN";
        scope.locations = {"FIC"};
        session.setBaseUrl(koha.url());
        client.pullItems(scope);
        QVERIFY(done);
        QVERIFY(failure.contains("Sign in"));
        failure.clear();
        done = false;
        QVERIFY(signInTo(session, koha));
        client.pullItems(scope);
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
        QCOMPARE(items.size(), 5);
        QCOMPARE(items.first().barcode, QString("39999001"));
        QCOMPARE(items.first().title, QString("The Quiet Harbor: a novel"));
        QCOMPARE(items.first().author, QString("Baker, Ada"));
        QCOMPARE(items.first().locationName, QString("FIC - Fiction"));
        QCOMPARE(items.first().homeLibraryName, QString("Main Library"));
        QCOMPARE(items[1].lostName, QString("Long overdue (lost)"));
        QCOMPARE(items[2].withdrawn, 1);
        QVERIFY(items[2].withdrawnName.isEmpty()); // that list was refused: the pull goes on without it
        QCOMPARE(koha.embeds, QStringList(3, "biblio"));
        QCOMPARE(koha.locationLibraries, QStringList{"MAIN"});
        QCOMPARE(items.last().itemId, 50);
        QCOMPARE(progress, (QList<int>{2, 4, 5}));
        QCOMPARE(koha.itemRequests, 4); // one refused with 429, then three pages
        QCOMPARE(koha.filters.size(), 3);
        QVERIFY(koha.filters.first().contains(R"("home_library_id":"MAIN")"));
        QVERIFY(koha.filters.last().contains(R"({"item_id":{">":40}})"));

        // The form's lists, with shelving locations as the library sees them.
        QVariantMap options;
        connect(&client, &KohaClient::optionsReady, this, [&](const QVariantMap &map) { options = map; });
        client.fetchOptions("EAST");
        QTRY_VERIFY_WITH_TIMEOUT(!options.isEmpty(), 10000);
        QCOMPARE(options.value("libraries").toList().first().toMap().value("name").toString(), QString("Eastside Branch"));
        const QVariantList locations = options.value("locations").toList();
        QCOMPARE(locations.size(), 2);
        QCOMPARE(locations.first().toMap().value("id").toString(), QString("AFIC"));
        QCOMPARE(options.value("itemTypes").toList().first().toMap().value("name").toString(), QString("Book"));
        QCOMPARE(koha.locationLibraries, (QStringList{"MAIN", "EAST"}));

        // Koha ends the session: the next request says so, and signs out.
        koha.session.clear();
        done = false;
        client.pullItems(scope);
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        QVERIFY(failure.contains("Sign in again"));
        QVERIFY(!session.signedIn());
    }

    void inventoryScansAndExports() {
        QTemporaryDir dir;
        QString csv;
        {
            Inventory inv(dir.path(), true);
            QCOMPARE(inv.state(), QString("empty"));
            QSignalSpy ready(&inv, &Inventory::reportReady);
            inv.pull({{"library", "MAIN"}, {"libraryName", "Main Library"}, {"locations", QStringList{"FIC"}},
                      {"locationNames", QStringList{"FIC - Fiction"}}});
            QTRY_VERIFY_WITH_TIMEOUT(!ready.isEmpty(), 5000);
            QCOMPARE(inv.state(), QString("ready"));
            const QVariantMap counts = inv.counts();
            QCOMPARE(counts.value("items").toInt(), 140);
            const int expected = counts.value("expected").toInt();
            QVERIFY(expected > 100 && expected < 140);
            QCOMPARE(inv.missing()->total(), expected);
            QCOMPARE(counts.value("away").toInt(), 140 - expected);

            QSignalSpy scanned(&inv, &Inventory::scanned);
            const QString shelf = inv.sampleBarcode("shelf");
            const QString problem = inv.sampleBarcode("problem");
            const QString unknown = inv.sampleBarcode("unknown");
            QVERIFY(!shelf.isEmpty() && !problem.isEmpty() && !unknown.isEmpty());
            inv.handleTag({{"outcome", "scanned"}, {"itemId", shelf}, {"uid", "E0040100000000A1"}, {"fromName", "ISO 28560-2"},
                           {"time", "2026-12-17T10:00:00"}});
            QCOMPARE(scanned.last().at(0).toString(), QString("found"));
            QCOMPARE(inv.lastScan().value("barcode").toString(), shelf);
            inv.addBarcode(problem.toLower() + ", " + unknown);
            QCOMPARE(scanned.size(), 3);
            QCOMPARE(scanned.at(1).at(0).toString(), QString("problems"));
            QCOMPARE(scanned.at(2).at(0).toString(), QString("unknown"));
            inv.handleTag({{"outcome", "scanned"}, {"itemId", shelf}, {"uid", "E0040100000000A1"}, {"repeat", true}});
            QCOMPARE(scanned.last().at(1).toBool(), true);
            inv.handleTag({{"outcome", "unreadable"}, {"uid", "E0040100000000B2"}, {"message", "The tag is blank."}});
            QCOMPARE(scanned.last().at(0).toString(), QString("problems"));
            inv.handleTag({{"outcome", "failed"}, {"uid", "E0040100000000C3"}, {"message", "The tag was moved."}});
            QCOMPARE(scanned.last().at(0).toString(), QString("failed"));

            QCOMPARE(inv.found()->total(), 1);
            QCOMPARE(inv.problems()->total(), 2);
            QCOMPARE(inv.unknown()->total(), 1);
            // A damaged item is a problem but still belongs on the shelf.
            const int foundExpected = inv.counts().value("foundExpected").toInt();
            QVERIFY(foundExpected == 1 || foundExpected == 2);
            QCOMPARE(inv.missing()->total(), expected - foundExpected);
            QCOMPARE(inv.counts().value("scans").toInt(), 4);

            inv.setSearch(shelf);
            QCOMPARE(inv.found()->count(), 1);
            QCOMPARE(inv.missing()->count(), 0);
            inv.setSearch({});

            QVERIFY(inv.suggestedFileName("missing").endsWith("MAIN FIC missing.csv"));
            csv = QDir(dir.path()).filePath("problems.csv");
            QVERIFY(inv.exportList("problems", QUrl::fromLocalFile(csv)));
            const QString all = QDir(dir.path()).filePath("all");
            QVERIFY(QDir().mkpath(all));
            QVERIFY(inv.exportAll(QUrl::fromLocalFile(all)));
            QCOMPARE(QDir(all).entryList({"*.csv"}).size(), 3);
        }
        QFile file(csv);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        QVERIFY(bytes.startsWith("\xEF\xBB\xBF" "problem,barcode,"));
        QVERIFY(bytes.contains("\r\n"));
        QVERIFY(bytes.contains("The tag is blank."));

        // Reopening carries on where the scans left off.
        {
            Inventory inv(dir.path(), true);
            QCOMPARE(inv.state(), QString("ready"));
            QCOMPARE(inv.found()->total(), 1);
            QCOMPARE(inv.problems()->total(), 2);
            QCOMPARE(inv.unknown()->total(), 1);
            QCOMPARE(inv.counts().value("scans").toInt(), 4);
            QCOMPARE(inv.lastScope().value("library").toString(), QString("MAIN"));
            inv.discard();
            QCOMPARE(inv.state(), QString("empty"));
            QCOMPARE(inv.missing()->total(), 0);
        }
        Inventory closed(dir.path(), true);
        QCOMPARE(closed.state(), QString("empty"));
        QVERIFY(QFile::exists(QDir(dir.path()).filePath("inventory-demo/report-previous.json")));
        QVERIFY(QFile::exists(QDir(dir.path()).filePath("inventory-demo/scans-previous.csv")));
    }

    void shelfOrderAnalysis() {
        auto run = [](const QStringList &keys, const QList<qint64> &rounds = {}, bool descending = false) {
            QList<shelforder::Entry> entries;
            for (int i = 0; i < keys.size(); ++i)
                entries.append({keys.at(i), rounds.isEmpty() ? qint64(i) : rounds.at(i)});
            return shelforder::analyse(entries, descending);
        };
        auto flagged = [](const QList<shelforder::Verdict> &verdicts) {
            QList<int> list;
            for (int i = 0; i < verdicts.size(); ++i)
                if (verdicts.at(i).misplaced)
                    list << i;
            return list;
        };
        QCOMPARE(flagged(run({"a", "b", "b", "c"})), QList<int>{});
        // Far ahead: in order until the next scan shows it isn't.
        QCOMPARE(flagged(run({"a", "b", "c", "x"})), QList<int>{});
        auto verdicts = run({"a", "b", "c", "x", "d", "e"});
        QCOMPARE(flagged(verdicts), QList<int>{3});
        QCOMPARE(verdicts.at(3).after, 5);
        QCOMPARE(verdicts.at(3).before, -1);
        // Further back: it belongs between its neighbours along the shelf.
        verdicts = run({"a", "c", "d", "b", "e"});
        QCOMPARE(flagged(verdicts), QList<int>{3});
        QCOMPARE(verdicts.at(3).after, 0);
        QCOMPARE(verdicts.at(3).before, 1);
        verdicts = run({"m", "a", "b", "c"});
        QCOMPARE(flagged(verdicts), QList<int>{0});
        QCOMPARE(verdicts.at(0).after, 3);
        verdicts = run({"b", "c", "a"});
        QCOMPARE(flagged(verdicts), QList<int>{2});
        QCOMPARE(verdicts.at(2).after, -1);
        QCOMPARE(verdicts.at(2).before, 0);
        // Tags read in the same round have no order between them; typed
        // barcodes (round -1) are never grouped.
        QCOMPARE(flagged(run({"a", "c", "b", "d"}, {1, 2, 2, 3})), QList<int>{});
        QCOMPARE(flagged(run({"a", "c", "b", "d"}, {1, 2, 3, 4})).size(), 1);
        QCOMPARE(flagged(run({"a", "c", "b", "d"}, {-1, -1, -1, -1})).size(), 1);
        // No key: left out.
        verdicts = run({"a", "", "c", "b"});
        QVERIFY(!verdicts.at(1).misplaced);
        QCOMPARE(flagged(verdicts).size(), 1);
        // Right to left.
        QCOMPARE(flagged(run({"d", "c", "b", "a"}, {}, true)), QList<int>{});
        QCOMPARE(flagged(run({"a", "b", "c", "d"}, {}, true)).size(), 3);

        inventory::Item item;
        item.callNumber = "FIC  Smith";
        QCOMPARE(shelforder::key(item), QString("fic smith"));
        item.callNumberSort = "FIC_SMITH";
        QCOMPARE(shelforder::key(item), QString("fic_smith"));
    }

    void shelfOrderSweeps() {
        QTemporaryDir dir;
        {
            Inventory shelf(dir.path(), true, nullptr, Inventory::Mode::ShelfOrder);
            QVERIFY(shelf.isShelfOrder());
            // Shelf Order never writes to Koha.
            shelf.configure({{"kohaUpdateLastSeen", true}});
            QVERIFY(!shelf.lastSeenStatus().value("enabled").toBool());
            QSignalSpy ready(&shelf, &Inventory::reportReady);
            shelf.pull({{"library", "MAIN"}, {"locations", QStringList{"FIC"}}});
            QTRY_VERIFY_WITH_TIMEOUT(!ready.isEmpty(), 5000);
            QVERIFY(QFileInfo::exists(QDir(dir.path()).filePath("shelf-order-demo/report.json")));

            QSignalSpy scanned(&shelf, &Inventory::scanned);
            qint64 round = 1000;
            auto scan = [&](const QString &barcode) {
                QVERIFY(!barcode.isEmpty());
                shelf.handleTag({{"outcome", "scanned"}, {"itemId", barcode}, {"uid", "E004" + barcode},
                                 {"fromName", "ISO 28560-2"}, {"round", ++round}, {"time", "2026-12-18T09:00:00"}});
            };
            // Far enough along that a gap left behind is clearly out of
            // order (the demo has nine copies under FIC BAKER).
            for (int i = 0; i < 20; ++i)
                scan(shelf.sampleBarcode("shelf"));
            QCOMPARE(scanned.size(), 20);
            for (const QList<QVariant> &call : std::as_const(scanned))
                QCOMPARE(call.at(0).toString(), QString("order"));
            QCOMPARE(shelf.counts().value("inOrder").toInt(), 20);
            QCOMPARE(shelf.lastScan().value("status").toString(), QString("In order"));

            // One left behind, out of place as soon as it's scanned.
            scan(shelf.sampleBarcode("misplaced"));
            QCOMPARE(scanned.last().at(0).toString(), QString("misplaced"));
            QCOMPARE(shelf.lastScan().value("kind").toString(), QString("misplaced"));
            QVERIFY2(shelf.lastScan().value("status").toString().startsWith("Out of place: belongs "),
                     qPrintable(shelf.lastScan().value("status").toString()));
            QCOMPARE(shelf.misplaced()->total(), 1);
            QCOMPARE(shelf.sequence()->total(), 21);
            QCOMPARE(shelf.counts().value("misplaced").toInt(), 1);

            scan(shelf.sampleBarcode("unknown"));
            QCOMPARE(scanned.last().at(0).toString(), QString("unknown"));
            QCOMPARE(shelf.unknown()->total(), 1);

            // Far ahead (the last item on the shelves): in order at first,
            // then out of place once the next item along shows it, and the
            // scan card says so.
            QFile saved(QDir(dir.path()).filePath("shelf-order-demo/report.json"));
            QVERIFY(saved.open(QIODevice::ReadOnly));
            QString last, lastKey;
            for (const QJsonValue &value : QJsonDocument::fromJson(saved.readAll()).object().value("items").toArray())
                if (const QString key = value.toObject().value("cns").toString(); key > lastKey) {
                    lastKey = key;
                    last = value.toObject().value("bc").toString();
                }
            scan(last);
            QCOMPARE(scanned.last().at(0).toString(), QString("order"));
            scan(shelf.sampleBarcode("shelf"));
            QCOMPARE(scanned.last().at(0).toString(), QString("misplaced")); // the sound
            QCOMPARE(shelf.lastScan().value("kind").toString(), QString("order"));
            const QVariantList earlier = shelf.lastScan().value("earlier").toList();
            QCOMPARE(earlier.size(), 1);
            QVERIFY2(earlier.first().toMap().value("status").toString().startsWith("Out of place: belongs further along, after FIC "),
                     qPrintable(earlier.first().toMap().value("status").toString()));
            QCOMPARE(shelf.misplaced()->total(), 2);

            const QString reports = QDir(dir.path()).filePath("reports");
            QVERIFY(QDir().mkpath(reports));
            QVERIFY(shelf.exportAll(QUrl::fromLocalFile(reports)));
            const QStringList files = QDir(reports).entryList({"*.csv"});
            QCOMPARE(files.size(), 3);
            QCOMPARE(files.filter("out of place").size(), 1);
            QCOMPARE(files.filter("shelf order").size(), 1);
            QFile misplaced(QDir(reports).filePath(files.filter("out of place").first()));
            QVERIFY(misplaced.open(QIODevice::ReadOnly));
            const QByteArray text = misplaced.readAll();
            QVERIFY(text.startsWith("\xEF\xBB\xBF" "position,result,barcode,"));
            QCOMPARE(text.count("\r\n"), 3);
            QVERIFY(text.contains("Out of place: belongs "));
        }
        // Reopening rebuilds the verdicts from the scan log, rounds included.
        {
            Inventory shelf(dir.path(), true, nullptr, Inventory::Mode::ShelfOrder);
            QCOMPARE(shelf.state(), QString("ready"));
            QCOMPARE(shelf.sequence()->total(), 24);
            QCOMPARE(shelf.misplaced()->total(), 2);
            QSignalSpy ready(&shelf, &Inventory::reportReady);
            shelf.newSweep();
            QCOMPARE(ready.size(), 1);
            QCOMPARE(shelf.state(), QString("ready"));
            QCOMPARE(shelf.sequence()->total(), 0);
            QCOMPARE(shelf.misplaced()->total(), 0);
            QCOMPARE(shelf.counts().value("items").toInt(), 140);
        }
        QVERIFY(QFileInfo::exists(QDir(dir.path()).filePath("shelf-order-demo/scans-previous.csv")));
        // The inventory's own files are separate.
        QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath("inventory-demo/report.json")));
    }

    void inventorySecurityCheck() {
        inventory::Item item;
        item.barcode = "39999000000017";
        inventory::Rules rules;
        QVERIFY(inventory::securityProblem(item, 0x07, Format::Iso28560, rules).isEmpty());
        QVERIFY(inventory::securityProblem(item, -1, Format::Iso28560, rules).isEmpty());
        QVERIFY(inventory::securityProblem(item, 0xC2, Format::Iso28560, rules).contains("AFI C2"));
        QVERIFY(!inventory::securityProblem(item, 0xDA, Format::Iso28560, rules).isEmpty()); // 3M: checked out
        QVERIFY(inventory::securityProblem(item, 0x9E, Format::Iso28560, rules).isEmpty());
        const inventory::Rules ownLoan = inventory::Rules::fromMap({{"afiLoan", "9e"}});
        QCOMPARE(ownLoan.afiLoan, quint8(0x9E));
        QVERIFY(!inventory::securityProblem(item, 0x9E, Format::Iso28560, ownLoan).isEmpty());
        const inventory::Rules off = inventory::Rules::fromMap({{"problemSecurity", false}});
        QVERIFY(inventory::securityProblem(item, 0xC2, Format::Iso28560, off).isEmpty());
        // ITG 16 and Tech Logic: 00 is security off and 01 on; on other tags 00 is no AFI.
        QVERIFY(inventory::securityProblem(item, 0x00, Format::TechLogic, rules).contains("AFI 00"));
        QVERIFY(inventory::securityProblem(item, 0x01, Format::TechLogic, rules).isEmpty());
        QVERIFY(inventory::securityProblem(item, 0x00, Format::Iso28560, rules).isEmpty());
        QVERIFY(!inventory::securityProblem(item, 0x00, Format::Itg16, rules).isEmpty());
        item.dueDate = "2026-12-30";
        QVERIFY(inventory::securityProblem(item, 0xC2, Format::Iso28560, rules).isEmpty()); // checked out: on loan is right

        QTemporaryDir dir;
        QString shelfItem, secured;
        {
            Inventory inv(dir.path(), true);
            QSignalSpy ready(&inv, &Inventory::reportReady);
            inv.pull({{"library", "MAIN"}, {"locations", QStringList{"FIC"}}});
            QTRY_VERIFY_WITH_TIMEOUT(!ready.isEmpty(), 5000);
            QSignalSpy scanned(&inv, &Inventory::scanned);
            shelfItem = inv.sampleBarcode("shelf");
            inv.handleTag({{"outcome", "scanned"}, {"itemId", shelfItem}, {"uid", "E0040100000000D1"}, {"afi", "C2"},
                           {"fromName", "ISO 28560-2"}, {"time", "2026-12-18T09:00:00"}});
            QCOMPARE(scanned.last().at(0).toString(), QString("problems"));
            QVERIFY(inv.lastScan().value("status").toString().startsWith("Security is off"));
            secured = inv.sampleBarcode("shelf");
            inv.handleTag({{"outcome", "scanned"}, {"itemId", secured}, {"uid", "E0040100000000D2"}, {"afi", "07"},
                           {"fromName", "ISO 28560-2"}, {"time", "2026-12-18T09:01:00"}});
            QCOMPARE(scanned.last().at(0).toString(), QString("found"));
            inv.addBarcode("39999019999998");

            // The scanned report: every scan, oldest first, with its result.
            const QString path = QDir(dir.path()).filePath("scanned.csv");
            QVERIFY(inv.exportList("scanned", QUrl::fromLocalFile(path)));
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QList<QByteArray> lines = file.readAll().split('\n');
            QVERIFY(lines.at(0).startsWith("\xEF\xBB\xBF" "scanned_at,result,problem,barcode,"));
            QVERIFY(lines.at(0).contains(",tag_afi,koha_last_seen_update,"));
            QVERIFY(lines.at(1).startsWith("2026-12-18T09:00:00,Problem,\"Security is off"));
            QVERIFY(lines.at(1).contains(",C2,"));
            QVERIFY(lines.at(2).startsWith("2026-12-18T09:01:00,On the list,,"));
            QVERIFY(lines.at(3).contains(",Not in the report,"));

            // Saving the reports: missing, problems and every scan.
            const QString reports = QDir(dir.path()).filePath("reports");
            QVERIFY(QDir().mkpath(reports));
            QVERIFY(inv.exportAll(QUrl::fromLocalFile(reports)));
            const QStringList files = QDir(reports).entryList({"*.csv"});
            QCOMPARE(files.size(), 3);
            for (const char *name : {"missing.csv", "problems.csv", "scanned.csv"})
                QCOMPARE(files.filter(QLatin1String(name)).size(), 1);
        }
        // The AFI is kept in the scan log, so the problem survives a restart.
        {
            Inventory again(dir.path(), true);
            QCOMPARE(again.problems()->total(), 1);
            QCOMPARE(again.found()->total(), 1);
            // A Tech Logic tag's 00 is security off; the format is kept too.
            again.handleTag({{"outcome", "scanned"}, {"itemId", again.sampleBarcode("shelf")}, {"uid", "E0040100000000D3"},
                             {"afi", "00"}, {"fromName", "Tech Logic"}, {"time", "2026-12-18T09:02:00"}});
            QCOMPARE(again.problems()->total(), 2);
            QVERIFY(again.lastScan().value("status").toString().contains("AFI 00"));
        }
        Inventory restarted(dir.path(), true);
        QCOMPARE(restarted.problems()->total(), 2);
        // Turning the check off moves the items back.
        restarted.configure({{"problemSecurity", false}});
        QCOMPARE(restarted.problems()->total(), 0);
        QCOMPARE(restarted.found()->total(), 3);
    }

    void inventoryUpdatesLastSeen() {
        FakeKoha koha;
        for (int id = 1; id <= 4; ++id)
            koha.items.append(FakeKoha::item(id, QStringLiteral("3999900%1").arg(id), QStringLiteral("FIC %1").arg(id)));
        koha.items[2].insert("extended_subfields", "<collection><record><datafield tag=\"952\"/></record></collection>");
        koha.refuseUpdates = true;
        QTemporaryDir dir;
        const QVariantMap settings{{"kohaUpdateLastSeen", true}};
        KohaSession session;
        QVERIFY(signInTo(session, koha));
        {
            Inventory inv(dir.path());
            inv.client()->setPacing(0, 10);
            inv.updater()->setPacing(0, 10);
            inv.setSession(&session);
            inv.configure(settings);
            QVERIFY(inv.lastSeenStatus().value("enabled").toBool());
            QSignalSpy ready(&inv, &Inventory::reportReady);
            inv.pull({{"library", "MAIN"}, {"locations", QStringList{"FIC"}}});
            QTRY_VERIFY_WITH_TIMEOUT(!ready.isEmpty(), 10000);

            // Refused: the updates stop and the item waits.
            inv.handleTag({{"outcome", "scanned"}, {"itemId", "39999001"}, {"uid", "E0040100000000E1"},
                           {"fromName", "ISO 28560-2"}, {"time", "2026-12-17T10:00:00"}});
            QTRY_VERIFY_WITH_TIMEOUT(!inv.lastSeenStatus().value("problem").toString().isEmpty(), 10000);
            QVERIFY(inv.lastSeenStatus().value("problem").toString().contains("edit_items"));
            QCOMPARE(inv.lastSeenStatus().value("waiting").toInt(), 1);

            koha.refuseUpdates = false;
            inv.addBarcode("39999002 39999003 39999009"); // the last isn't in the report
            QCOMPARE(inv.lastSeenStatus().value("waiting").toInt(), 3);
            // Koha ended the session meanwhile: signing in again carries on.
            koha.session.clear();
            inv.retryLastSeen();
            QTRY_VERIFY_WITH_TIMEOUT(inv.lastSeenStatus().value("problem").toString().contains("Sign in again"), 10000);
            QVERIFY(signInTo(session, koha));
            QTRY_COMPARE_WITH_TIMEOUT(inv.lastSeenStatus().value("updated").toInt(), 2, 10000);
            QCOMPARE(inv.lastSeenStatus().value("skipped").toInt(), 1); // extended subfields
            QCOMPARE(inv.lastSeenStatus().value("waiting").toInt(), 0);
            QVERIFY(inv.lastSeenStatus().value("problem").toString().isEmpty());

            const QString path = QDir(dir.path()).filePath("scanned.csv");
            QVERIFY(inv.exportList("scanned", QUrl::fromLocalFile(path)));
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray text = file.readAll();
            QCOMPARE(text.count(",Updated,"), 2);
            QVERIFY(text.contains(",\"Skipped: Koha holds extra subfields"));
        }
        // Only last_seen_date, with a UTC offset, and never for the item
        // with extended subfields.
        QStringList paths;
        for (const auto &update : std::as_const(koha.updates)) {
            paths << update.first;
            QCOMPARE(update.second.keys(), QStringList{"last_seen_date"});
            static const QRegularExpression rfc3339(QStringLiteral("^\\d{4}-\\d\\d-\\d\\dT\\d\\d:\\d\\d:\\d\\d(Z|[+-]\\d\\d:\\d\\d)$"));
            QVERIFY2(rfc3339.match(update.second.value("last_seen_date").toString()).hasMatch(),
                     qPrintable(update.second.value("last_seen_date").toString()));
        }
        QCOMPARE(paths, QStringList({"/api/v1/biblios/101/items/1", "/api/v1/biblios/101/items/1",
                                     "/api/v1/biblios/102/items/2"}));
        QVERIFY(koha.updates.first().second.value("last_seen_date").toString().startsWith("2026-12-17T10:00:00"));

        // Reopened, nothing is sent twice.
        Inventory again(dir.path());
        again.updater()->setPacing(0, 10);
        again.setSession(&session);
        again.configure(settings);
        QCOMPARE(again.lastSeenStatus().value("updated").toInt(), 2);
        QCOMPARE(again.lastSeenStatus().value("skipped").toInt(), 1);
        QCOMPARE(again.lastSeenStatus().value("waiting").toInt(), 0);
        QTest::qWait(100);
        QCOMPARE(koha.updates.size(), 3);
    }

    void stationReadsAfiForSecurity() {
        Station station;
        station.configure(simulatorSettings({{"task", "inventory"}, {"readAfi", true}}));
        station.simulateItem(Barcode, "C2");
        const QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("scanned"));
        QCOMPARE(result.value("afi").toString(), QString("C2"));
        QVERIFY(result.value("round").toLongLong() > 0);

        Station plain;
        plain.configure(simulatorSettings({{"task", "inventory"}}));
        plain.simulateItem(Barcode);
        const QVariantMap second = pollForResult(plain);
        QVERIFY(!second.contains("afi"));
        QVERIFY(second.value("round").toLongLong() > 0);
    }

    void stationScansForInventory() {
        Station station;
        station.configure(simulatorSettings({{"task", "inventory"}}));
        station.simulateItem(Barcode);
        const QVariantMap first = pollForResult(station);
        QCOMPARE(first.value("outcome").toString(), QString("scanned"));
        QCOMPARE(first.value("itemId").toString(), Barcode);
        QVERIFY(!first.value("repeat").toBool());
        station.simulate("blank");
        const QVariantMap blank = pollForResult(station);
        QCOMPARE(blank.value("outcome").toString(), QString("unreadable"));
        station.forgetScans();
        station.simulate("clear");
        station.simulateItem(Barcode);
        QCOMPARE(pollForResult(station).value("itemId").toString(), Barcode);
    }

    // New inventory asks for a sign-in first, then carries on to its form.
    void windowSignsInToKoha() {
        FakeKoha koha;
        QTemporaryDir dir;
        Backend backend(dir.path());
        QVERIFY(backend.saveSettings({{"reader", "simulator"}}));
        ReleaseUpdates updates(QUrl("http://127.0.0.1:9/repos/Ampleforth/Koha-STACKS/releases/latest"));
        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlApplicationEngine::warnings, this, [&](const QList<QQmlError> &list) {
            for (const auto &error : list)
                warnings.append(error.toString());
        });
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *signIn = window->findChild<QObject *>("signInDialog");
        auto *pull = window->findChild<QObject *>("pullDialog");
        QVERIFY(signIn && pull);
        auto item = [window](const char *name) { return findItem(window->contentItem(), name); };
        QCOMPARE(item("railKoha")->property("text").toString(), QString("Sign in to Koha"));

        // No address yet: the sign-in form asks for it, and refuses http.
        QMetaObject::invokeMethod(item("railKoha"), "clicked");
        QTRY_VERIFY(signIn->property("opened").toBool());
        QVERIFY(item("signInServer")->isVisible());
        QMetaObject::invokeMethod(item("signInButton"), "clicked");
        QVERIFY(item("signInMessage")->property("text").toString().contains("address"));
        item("signInServer")->setProperty("text", "http://koha.example.org");
        QMetaObject::invokeMethod(item("signInButton"), "clicked");
        QVERIFY(item("signInMessage")->property("text").toString().contains("https"));
        item("signInServer")->setProperty("text", koha.url() + "/cgi-bin/koha/mainpage.pl");
        QMetaObject::invokeMethod(item("signInButton"), "clicked");
        QCOMPARE(backend.settings().value("kohaUrl").toString(), koha.url());
        QVERIFY(!item("signInServer")->isVisible());
        QMetaObject::invokeMethod(signIn, "close");
        QTRY_VERIFY(!signIn->property("opened").toBool());

        backend.openPage("inventory");
        QMetaObject::invokeMethod(item("newInventory"), "clicked");
        QTRY_VERIFY(signIn->property("opened").toBool());
        QVERIFY(!pull->property("opened").toBool());
        item("signInUser")->setProperty("text", "ada");
        item("signInPassword")->setProperty("text", "wrong");
        QMetaObject::invokeMethod(item("signInButton"), "clicked");
        QVERIFY(item("signInPassword")->property("text").toString().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(item("signInMessage")->property("text").toString().contains("Invalid username"), 5000);
        QVERIFY(signIn->property("opened").toBool());
        // STACKS_TEST_SHOTS=<folder> saves a picture of the form.
        if (const QString shots = qEnvironmentVariable("STACKS_TEST_SHOTS"); !shots.isEmpty()) {
            QTest::qWait(300);
            window->grabWindow().save(QDir(shots).filePath("sign-in.png"));
        }
        koha.otp = "123456";
        item("signInPassword")->setProperty("text", koha.password);
        QMetaObject::invokeMethod(item("signInButton"), "clicked");
        QTRY_VERIFY_WITH_TIMEOUT(item("signInCode")->isVisible(), 5000);
        item("signInCode")->setProperty("text", "123456");
        QMetaObject::invokeMethod(item("signInButton"), "clicked");
        QTRY_VERIFY_WITH_TIMEOUT(pull->property("opened").toBool(), 5000);
        QTRY_VERIFY(!signIn->property("opened").toBool());
        QVERIFY(backend.koha()->signedIn());
        QTRY_COMPARE_WITH_TIMEOUT(backend.inventory()->optionsState(), QString("ready"), 15000);
        QMetaObject::invokeMethod(pull, "close");
        QTRY_VERIFY(!pull->property("opened").toBool());
        QCOMPARE(item("kohaAccount")->property("text").toString(), QString("ada"));

        backend.openPage("home");
        QCOMPARE(item("railKoha")->property("text").toString(), QString("ada"));
        QVERIFY(item("railKoha")->property("checkMark").toBool());
        if (const QString shots = qEnvironmentVariable("STACKS_TEST_SHOTS"); !shots.isEmpty()) {
            QTest::qWait(300);
            window->grabWindow().save(QDir(shots).filePath("home.png"));
        }
        backend.openPage("inventory");

        // Signed out from the same place.
        QMetaObject::invokeMethod(item("kohaAccount"), "clicked");
        QTRY_VERIFY(signIn->property("opened").toBool());
        QCOMPARE(item("signedInName")->property("text").toString(), QString("ada"));
        if (const QString shots = qEnvironmentVariable("STACKS_TEST_SHOTS"); !shots.isEmpty()) {
            QTest::qWait(300);
            window->grabWindow().save(QDir(shots).filePath("signed-in.png"));
        }
        // Another server, while signed in: the session goes on if it's given
        // up, and ends when the new address is used.
        QMetaObject::invokeMethod(item("changeServer"), "clicked");
        QVERIFY(item("signInServer")->isVisible());
        QCOMPARE(item("signInServer")->property("text").toString(), koha.url());
        if (const QString shots = qEnvironmentVariable("STACKS_TEST_SHOTS"); !shots.isEmpty()) {
            QTest::qWait(300);
            window->grabWindow().save(QDir(shots).filePath("change-server.png"));
        }
        QMetaObject::invokeMethod(signIn, "close");
        QTRY_VERIFY(!signIn->property("opened").toBool());
        QVERIFY(backend.koha()->signedIn());
        FakeKoha second;
        QMetaObject::invokeMethod(item("kohaAccount"), "clicked");
        QTRY_VERIFY(signIn->property("opened").toBool());
        QMetaObject::invokeMethod(item("changeServer"), "clicked");
        item("signInServer")->setProperty("text", second.url());
        item("signInUser")->setProperty("text", "ada");
        item("signInPassword")->setProperty("text", second.password);
        QMetaObject::invokeMethod(item("signInButton"), "clicked");
        QTRY_COMPARE_WITH_TIMEOUT(second.logins, 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(backend.koha()->signedIn(), 5000);
        QCOMPARE(backend.koha()->baseUrl(), second.url());
        QTRY_COMPARE_WITH_TIMEOUT(koha.loggedOut.size(), 1, 5000);
        QTRY_VERIFY(!signIn->property("opened").toBool());
        // The settings page, signed in and out.
        auto *settings = window->findChild<QObject *>("settingsEditor");
        QMetaObject::invokeMethod(settings, "editOne", Q_ARG(QVariant, 1));
        QTRY_VERIFY(settings->property("opened").toBool());
        QCOMPARE(item("kohaSignedIn")->property("text").toString(), QString("ada"));
        if (const QString shots = qEnvironmentVariable("STACKS_TEST_SHOTS"); !shots.isEmpty()) {
            QTest::qWait(300);
            window->grabWindow().save(QDir(shots).filePath("koha-settings-in.png"));
            backend.saveTheme("windows-dark");
            QTest::qWait(300);
            window->grabWindow().save(QDir(shots).filePath("koha-settings-dark.png"));
            backend.saveTheme("system");
        }
        QMetaObject::invokeMethod(settings, "close");
        QTRY_VERIFY(!settings->property("opened").toBool());
        QMetaObject::invokeMethod(item("kohaAccount"), "clicked");
        QTRY_VERIFY(signIn->property("opened").toBool());
        QMetaObject::invokeMethod(item("signOut"), "clicked");
        QTRY_VERIFY(!signIn->property("opened").toBool());
        QVERIFY(!backend.koha()->signedIn());

        // Spine Labels: a barcode waits for the sign-in. Given up, it says why.
        backend.openPage("labels");
        QQuickItem *labels = item("labelsPage");
        QVERIFY(labels);
        labels->setProperty("queued", QVariantList{"123"});
        QMetaObject::invokeMethod(labels, "submit");
        QTRY_VERIFY(signIn->property("opened").toBool());
        QMetaObject::invokeMethod(signIn, "close");
        QTRY_VERIFY(!signIn->property("opened").toBool());
        const QVariantList rows = labels->property("results").toList();
        QCOMPARE(rows.size(), 1);
        QVERIFY(rows.first().toMap().value("error").toString().contains("Sign in"));

        QMetaObject::invokeMethod(settings, "editOne", Q_ARG(QVariant, 1));
        QTRY_VERIFY(settings->property("opened").toBool());
        if (const QString shots = qEnvironmentVariable("STACKS_TEST_SHOTS"); !shots.isEmpty()) {
            QTest::qWait(300);
            window->grabWindow().save(QDir(shots).filePath("koha-settings.png"));
        }
        QMetaObject::invokeMethod(item("kohaSignIn"), "clicked");
        QTRY_VERIFY(signIn->property("opened").toBool());
        QMetaObject::invokeMethod(signIn, "close");
        QMetaObject::invokeMethod(settings, "close");
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void windowLoads() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QStringList warnings;
        // Never asked to check here, so it never goes online. Made before the
        // engine, so it outlives the window's bindings.
        ReleaseUpdates updates(QUrl("http://127.0.0.1:9/repos/Ampleforth/Koha-STACKS/releases/latest"));
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlApplicationEngine::warnings, this, [&](const QList<QQmlError> &list) {
            for (const auto &error : list)
                warnings.append(error.toString());
        });
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(findItem(window->contentItem(), "open-staffcirc"));
        QVERIFY(findItem(window->contentItem(), "category-cataloging"));
        // A module card lifts up and to the left while the mouse is over it.
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QQuickItem *card = findItem(window->contentItem(), "open-staffcirc");
        const QPointF resting = card->mapToScene(QPointF(0, 0));
        QTest::mouseMove(window, card->mapToScene(QPointF(card->width() / 2, card->height() / 2)).toPoint());
        QTRY_COMPARE(card->property("lift").toReal(), 1.0);
        QCOMPARE(card->mapToScene(QPointF(0, 0)), resting - QPointF(1.5, 1.5));
        QTest::mouseMove(window, QPoint(window->width() - 2, window->height() - 2));
        QTRY_COMPARE(card->property("lift").toReal(), 0.0);
        // Alt+1 to Alt+7 open each module on its home menu, which lists it,
        // whichever menu the start screen shows: Retagger on Wand.
        const QVariantMap modules = window->property("modules").toMap();
        QVariantMap menus;
        for (const QVariant &entry : window->property("categories").toList())
            menus.insert(entry.toMap().value("id").toString(), entry.toMap().value("modules"));
        QCOMPARE(modules.value("retagger").toMap().value("home").toString(), QString("wand"));
        for (const auto &[key, id] : std::initializer_list<std::pair<const char *, const char *>>{
                 {"Alt+1", "retagger"}, {"Alt+2", "inventory"}, {"Alt+3", "shelforder"}, {"Alt+4", "inspector"},
                 {"Alt+5", "writer"}, {"Alt+6", "staffcirc"}, {"Alt+7", "labels"}}) {
            backend.openPage("home");
            window->setProperty("category", "other");
            QObject *shortcut = nullptr;
            for (QObject *object : window->findChildren<QObject *>())
                if (qstrcmp(object->metaObject()->className(), "QQuickShortcut") == 0
                    && object->property("sequence").toString() == QLatin1String(key))
                    shortcut = object;
            QVERIFY2(shortcut && shortcut->property("enabled").toBool(), key);
            QMetaObject::invokeMethod(shortcut, "activated");
            QCOMPARE(backend.property("page").toString(), QString(id));
            const QString home = modules.value(id).toMap().value("home").toString();
            QCOMPARE(window->property("category").toString(), home);
            QVERIFY2(menus.value(home).toStringList().contains(id), id);
        }
        backend.openPage("home");
        // F11 goes full screen and back to the window as it was.
        QObject *fullScreen = nullptr;
        for (QObject *object : window->findChildren<QObject *>())
            if (qstrcmp(object->metaObject()->className(), "QQuickShortcut") == 0
                && object->property("sequence").toString() == QLatin1String("F11"))
                fullScreen = object;
        QVERIFY(fullScreen);
        const QWindow::Visibility before = window->visibility();
        QMetaObject::invokeMethod(fullScreen, "activated");
        QCOMPARE(window->visibility(), QWindow::FullScreen);
        QMetaObject::invokeMethod(fullScreen, "activated");
        QCOMPARE(window->visibility(), before);
        backend.openPage("retagger");
        QSignalSpy finished(&backend, &Backend::tagFinished);
        backend.simulate("techlogic");
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty(), 5000);
        QCoreApplication::processEvents();
        auto *itemId = window->findChild<QQuickItem *>("cardItemId");
        QVERIFY(itemId);
        QVERIFY(!itemId->property("text").toString().isEmpty());
        auto *settings = window->findChild<QObject *>("settingsEditor");
        QVERIFY(settings);
        QMetaObject::invokeMethod(settings, "edit", Q_ARG(QVariant, 0));
        QTRY_VERIFY(settings->property("opened").toBool());
        // About: the license heading is centered, and the repository is linked.
        QMetaObject::invokeMethod(settings, "edit", Q_ARG(QVariant, 10));
        // About says STACKS is unofficial and experimental.
        auto *disclaimer = findItem(window->contentItem(), "aboutDisclaimerText");
        QVERIFY(disclaimer && disclaimer->isVisible());
        QVERIFY(disclaimer->property("text").toString().startsWith("Unofficial and experimental."));
        auto *heading = findItem(window->contentItem(), "gplLicenseHeading");
        QVERIFY(heading);
        QCOMPARE(heading->property("text").toString(), QString("GNU GENERAL PUBLIC LICENSE"));
        QCOMPARE(heading->property("horizontalAlignment").toInt(), int(Qt::AlignHCenter));
        auto *link = findItem(window->contentItem(), "projectLink");
        QVERIFY(link);
        QCOMPARE(link->property("repository").toUrl(), QUrl("https://www.github.com/Ampleforth/Koha-STACKS"));
        QVERIFY(!findItem(window->contentItem(), "releaseNotice")->isVisible());
        QMetaObject::invokeMethod(settings, "close");
        QTRY_VERIFY(!settings->property("opened").toBool());

        // From the ribbon, one settings page on its own.
        QMetaObject::invokeMethod(settings, "editOne", Q_ARG(QVariant, 1));
        QTRY_VERIFY(settings->property("opened").toBool());
        QCOMPARE(settings->property("title").toString(), QString("Koha settings"));
        QVERIFY(!findItem(window->contentItem(), "settingsTabs")->isVisible());
        QMetaObject::invokeMethod(settings, "close");
        QTRY_VERIFY(!settings->property("opened").toBool());

        // Pages on their own fit their popup: a long line that doesn't wrap
        // once pushed Save and Close past the edge, out of sight.
        struct FittedPage {
            int index;
            const char *save;
        };
        for (const FittedPage &fitted : {FittedPage{8, "saveSound"}, FittedPage{7, "saveSkippedTitleWords"}}) {
            QMetaObject::invokeMethod(settings, "editOne", Q_ARG(QVariant, fitted.index));
            QTRY_VERIFY(settings->property("opened").toBool());
            auto *page = qvariant_cast<QQuickItem *>(settings->property("currentPage"));
            QVERIFY(page);
            QTRY_VERIFY(findItem(page, fitted.save) && findItem(page, fitted.save)->isVisible());
            auto *save = findItem(page, fitted.save);
            const QPointF corner = save->mapToItem(page, QPointF(save->width(), save->height()));
            QVERIFY2(corner.x() <= page->width() + 0.5, fitted.save);
            QVERIFY2(corner.y() <= page->height() + 0.5, fitted.save);
            QMetaObject::invokeMethod(settings, "close");
            QTRY_VERIFY(!settings->property("opened").toBool());
        }

        // Every popup has an X at the top right, which closes it as Cancel does.
        QMetaObject::invokeMethod(settings, "editOne", Q_ARG(QVariant, 8));
        QTRY_VERIFY(settings->property("opened").toBool());
        auto *dialogHeader = qvariant_cast<QQuickItem *>(settings->property("header"));
        QVERIFY(dialogHeader && dialogHeader->isVisible());
        auto *closeX = findItem(dialogHeader, "dialogCloseButton");
        QVERIFY(closeX && closeX->isVisible());
        QSignalSpy rejected(settings, SIGNAL(rejected()));
        QMetaObject::invokeMethod(closeX, "clicked");
        QTRY_VERIFY(!settings->property("opened").toBool());
        QCOMPARE(rejected.count(), 1);

        // Help opens at its contents; a topic has a back arrow to them, and the
        // links in it go to other topics, all of which exist.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QMetaObject::invokeMethod(help, "open");
        QTRY_VERIFY(help->property("opened").toBool());
        QVERIFY(findItem(window->contentItem(), "helpContents")->isVisible());
        QMetaObject::invokeMethod(findItem(window->contentItem(), "help-staffcirc"), "clicked");
        QTRY_VERIFY(findItem(window->contentItem(), "helpTopic")->isVisible());
        QVERIFY(!findItem(window->contentItem(), "helpContents")->isVisible());
        QCOMPARE(findItem(window->contentItem(), "helpTopicTitle")->property("text").toString(), QString("Staff Circ"));
        QMetaObject::invokeMethod(help, "follow", Q_ARG(QVariant, QString("#koha")));
        QCOMPARE(findItem(window->contentItem(), "helpTopicTitle")->property("text").toString(), QString("Setting up Koha"));
        QMetaObject::invokeMethod(findItem(window->contentItem(), "helpBack"), "clicked");
        QTRY_VERIFY(findItem(window->contentItem(), "helpContents")->isVisible());
        QStringList topics;
        QString helpText;
        for (const QVariant &entry : help->property("sections").toList()) {
            const QVariantMap section = entry.toMap();
            topics << section.value("id").toString();
            helpText += QJsonDocument::fromVariant(section).toJson();
        }
        QCOMPARE(topics.last(), QString("themes")); // Themes comes last.
        static const QRegularExpression helpLink(QStringLiteral("href=\\\\\"#([a-z]+)\\\\\""));
        int links = 0;
        for (auto match = helpLink.globalMatch(helpText); match.hasNext(); ++links) {
            const QString target = match.next().captured(1);
            QVERIFY2(topics.contains(target), qPrintable(target));
        }
        QVERIFY(links > 10);
        // Any other link is a web page, which follow() opens in the browser.
        static const QRegularExpression anyLink(QStringLiteral("href=\\\\\"([^\\\\\"]*)\\\\\""));
        int webLinks = 0;
        for (auto match = anyLink.globalMatch(helpText); match.hasNext();) {
            const QString target = match.next().captured(1);
            if (target.startsWith('#'))
                continue;
            QVERIFY2(target.startsWith(QStringLiteral("https://")), qPrintable(target));
            ++webLinks;
        }
        QVERIFY(webLinks >= 2); // FEIG's drivers page and its USB driver ZIP.
        for (const QVariant &group : help->property("groups").toList())
            for (const QVariant &id : group.toMap().value("ids").toList())
                QVERIFY2(topics.contains(id.toString()), qPrintable(id.toString()));
        QMetaObject::invokeMethod(help, "close");
        QTRY_VERIFY(!help->property("opened").toBool());

        // Spine Labels: no reader, and its own commands on the ribbon.
        backend.openPage("labels");
        QVERIFY(!backend.usesReader());
        QTRY_VERIFY(findItem(window->contentItem(), "labelsPage")->isVisible());
        QVERIFY(findItem(window->contentItem(), "ribbonNewBatch")->isVisible());
        QVERIFY(!findItem(window->contentItem(), "ribbonReading")->isVisible());
        QVERIFY(findItem(window->contentItem(), "barcode"));

        // Inventory: pull the demo report through the form and scan an item.
        // The converted tag leaves the reader first, so it isn't scanned too.
        backend.simulate("clear");
        backend.openPage("inventory");
        Inventory *inv = backend.inventory();
        auto *pull = window->findChild<QObject *>("pullDialog");
        QVERIFY(pull);
        QMetaObject::invokeMethod(pull, "start", Q_ARG(QVariant, QVariant::fromValue<QObject *>(inv)));
        QTRY_VERIFY(pull->property("opened").toBool());
        QTRY_COMPARE(inv->optionsState(), QString("ready"));
        pull->setProperty("library", "MAIN");
        pull->setProperty("locationCodes", QVariantList{"FIC"});
        inv->loadOptions("MAIN", true); // as when another library is chosen
        auto *libraryBox = window->findChild<QQuickItem *>("libraryBox");
        QVERIFY(libraryBox);
        QTRY_COMPARE(libraryBox->property("currentText").toString(), QString("Main Library (demo)"));
        auto *locationBox = findItem(window->contentItem(), "locationBox0");
        QVERIFY(locationBox);
        QTRY_COMPARE(locationBox->property("currentText").toString(), QString("FIC - Fiction"));
        QVariant scope;
        QMetaObject::invokeMethod(pull, "scope", Q_RETURN_ARG(QVariant, scope));
        QCOMPARE(scope.toMap().value("locationNames").toStringList(), QStringList{"FIC - Fiction"});
        QSignalSpy ready(inv, &Inventory::reportReady);
        inv->pull(scope.toMap());
        QTRY_VERIFY_WITH_TIMEOUT(!ready.isEmpty(), 5000);
        QMetaObject::invokeMethod(pull, "close");
        QTRY_VERIFY(backend.running());
        QSignalSpy scanned(inv, &Inventory::scanned);
        backend.simulateScan("shelf");
        QTRY_VERIFY_WITH_TIMEOUT(!scanned.isEmpty(), 5000);
        QCoreApplication::processEvents();
        auto *headline = window->findChild<QQuickItem *>("scanHeadline");
        QVERIFY(headline);
        QCOMPARE(headline->property("text").toString(), QString("On the list"));
        auto *list = window->findChild<QQuickItem *>("inventoryList");
        QVERIFY(list);
        QCOMPARE(list->property("count").toInt(), inv->missing()->count());

        // Ending offers to save the reports first.
        auto *endDialog = window->findChild<QObject *>("endDialog");
        QVERIFY(endDialog);
        QMetaObject::invokeMethod(endDialog, "open");
        QTRY_VERIFY(endDialog->property("opened").toBool());
        QVERIFY(findItem(window->contentItem(), "saveAndEnd")->isVisible());
        QVERIFY(!findItem(window->contentItem(), "endWaiting")->isVisible());
        QMetaObject::invokeMethod(endDialog, "close");
        QTRY_VERIFY(!endDialog->property("opened").toBool());
        QCOMPARE(inv->state(), QString("ready"));

        // Shelf Order: its own report, through the same form, then a sweep.
        backend.simulate("clear");
        backend.openPage("shelforder");
        Inventory *shelf = backend.shelf();
        QVERIFY(findItem(window->contentItem(), "shelfPage")->isVisible());
        QMetaObject::invokeMethod(pull, "start", Q_ARG(QVariant, QVariant::fromValue<QObject *>(shelf)));
        QTRY_VERIFY(pull->property("opened").toBool());
        QCOMPARE(pull->property("title").toString(), QString("New shelf order report"));
        QTRY_COMPARE(shelf->optionsState(), QString("ready"));
        QSignalSpy shelfReady(shelf, &Inventory::reportReady);
        shelf->pull(scope.toMap());
        QTRY_VERIFY_WITH_TIMEOUT(!shelfReady.isEmpty(), 5000);
        QMetaObject::invokeMethod(pull, "close");
        QTRY_VERIFY(backend.running());
        QSignalSpy swept(shelf, &Inventory::scanned);
        backend.simulateScan("shelf");
        QTRY_VERIFY_WITH_TIMEOUT(!swept.isEmpty(), 5000);
        QCoreApplication::processEvents();
        QCOMPARE(window->findChild<QQuickItem *>("shelfHeadline")->property("text").toString(), QString("In order"));
        QCOMPARE(inv->counts().value("scans").toInt(), 1); // the inventory didn't see it
        auto *sweepList = window->findChild<QQuickItem *>("shelfList");
        QVERIFY(sweepList);
        QCOMPARE(sweepList->property("count").toInt(), 0); // nothing out of place
        findItem(window->contentItem(), "shelfList-sequence")->setProperty("checked", true);
        QMetaObject::invokeMethod(findItem(window->contentItem(), "shelfList-sequence"), "clicked");
        QTRY_COMPARE(sweepList->property("count").toInt(), 1);

        // Inspector: the tag in full, nothing written, and its details copied.
        backend.simulate("clear");
        backend.openPage("inspector");
        QTRY_VERIFY(backend.running());
        backend.simulate("danish");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.inspections().isEmpty(), 5000);
        QCoreApplication::processEvents();
        const QVariantMap inspected = backend.inspections().first().toMap();
        QCOMPARE(inspected.value("outcome").toString(), QString("read"));
        QCOMPARE(inspected.value("from").toString(), QString("danish"));
        auto *inspectedId = findItem(window->contentItem(), "inspectedItemId");
        QVERIFY(inspectedId);
        QCOMPARE(inspectedId->property("text").toString(), inspected.value("itemId").toString());
        QVERIFY(findItem(window->contentItem(), "memoryDump")->isVisible());
        QVERIFY(backend.copyInspection(0));
        QCOMPARE(QGuiApplication::clipboard()->text(), backend.inspectionText(0));
        const QString saved = dir.filePath("tags.txt");
        QVERIFY(backend.saveInspections(QUrl::fromLocalFile(saved)));
        QFile savedFile(saved);
        QVERIFY(savedFile.open(QIODevice::ReadOnly));
        QVERIFY(savedFile.readAll().contains(inspected.value("uid").toString().toLatin1()));

        // Tag Writer: a barcode typed into the box goes on the next blank tag.
        backend.simulate("clear");
        backend.openPage("writer");
        QTRY_VERIFY(backend.running());
        QVERIFY(findItem(window->contentItem(), "writerPage")->isVisible());
        QVERIFY(!findItem(window->contentItem(), "writerLookup")->property("checked").toBool());
        auto *writerBox = findItem(window->contentItem(), "writerBarcode");
        QVERIFY(writerBox);
        const QString nextBarcode = backend.writer()->sampleBarcode();
        writerBox->setProperty("text", nextBarcode);
        QMetaObject::invokeMethod(writerBox, "accepted");
        QCOMPARE(backend.writer()->barcode(), nextBarcode);
        QCOMPARE(writerBox->property("text").toString(), QString());
        auto *writerHeadline = findItem(window->contentItem(), "writerHeadline");
        QVERIFY(writerHeadline);
        QTRY_COMPARE(writerHeadline->property("text").toString(), QString("Place the item's tag on the reader"));
        QSignalSpy written(backend.writer(), &TagWriter::tagHandled);
        backend.simulate("blank");
        QTRY_VERIFY_WITH_TIMEOUT(!written.isEmpty(), 5000);
        QTRY_COMPARE(writerHeadline->property("text").toString(), QString("Written"));
        QCOMPARE(findItem(window->contentItem(), "writerItemId")->property("text").toString(), nextBarcode);
        QCOMPARE(findItem(window->contentItem(), "writerList")->property("count").toInt(), 1);

        // Staff Circ: an item on the reader, and its security turned off by
        // hand in the Manual security toggle.
        qputenv("STACKS_STAFFCIRC_PORT", QByteArray::number(freePort()));
        backend.simulate("clear");
        backend.openPage("staffcirc");
        QTRY_VERIFY(backend.running());
        QVERIFY(findItem(window->contentItem(), "staffCircPage")->isVisible());
        QVERIFY(!findItem(window->contentItem(), "circRetag")->property("checked").toBool());
        auto *circHeadline = findItem(window->contentItem(), "circHeadline");
        QVERIFY(circHeadline);
        QVERIFY(!circHeadline->property("text").toString().isEmpty());
        backend.simulateItem(Barcode, "iso");
        QTRY_COMPARE_WITH_TIMEOUT(findItem(window->contentItem(), "circItems")->property("count").toInt(), 1, 5000);
        auto *manualButton = findItem(window->contentItem(), "manualToggle");
        QVERIFY(manualButton && manualButton->isEnabled());
        QMetaObject::invokeMethod(manualButton, "clicked");
        QTRY_VERIFY(backend.staffCirc()->manual());
        QQuickItem *toggle = nullptr;
        QTRY_VERIFY((toggle = findItem(window->contentItem(), "manualToggleSecurity")) && toggle->isVisible()
                    && toggle->isEnabled());
        QCOMPARE(toggle->property("text").toString(), QString("Turn off"));
        QMetaObject::invokeMethod(toggle, "clicked");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.staffCirc()->items().value(0).toMap().value("secured").toBool(), 5000);
        QTRY_COMPARE(findItem(window->contentItem(), "manualToggleSecurity")->property("text").toString(),
                     QString("Turn on"));
        QCOMPARE(backend.staffCirc()->items().value(0).toMap().value("action").toString(), QString("manual"));
        QObject *manualDialog = window->findChild<QObject *>("manualDialog");
        QVERIFY(manualDialog);
        QMetaObject::invokeMethod(manualDialog, "close");
        QTRY_VERIFY(!backend.staffCirc()->manual());
        QVERIFY(backend.staffCirc()->items().value(0).toMap().value("held").toBool());
        qunsetenv("STACKS_STAFFCIRC_PORT");
        backend.openPage("home");
        QTRY_VERIFY(!backend.running());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }
};

int main(int argc, char *argv[]) {
    QtWebEngineQuick::initialize(); // before the app, as in main.cpp
    QApplication app(argc, argv);
    StacksTests tests;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&tests, argc, argv);
}
#include "stacks_tests.moc"
