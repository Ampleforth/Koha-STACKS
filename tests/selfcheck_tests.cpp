// Self Check: SIP2 with Koha, mail, the events feed, the kiosk's log and
// reports, a patron's whole visit, and the kiosk window. Koha and the mail
// server are fakes on local ports; every name, card and address is fictional.

#include <QGuiApplication>
#include <QPainter>
#include <QPrinter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "credentials.h"
#include "eventsfeed.h"
#include "kiosklog.h"
#include "releaseupdates.h"
#include "selfcheck.h"
#include "sipclient.h"
#include "smtpclient.h"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <initguid.h>
#include <propkey.h>
#include <propsys.h>
#include <shellapi.h>

#include <QMutex>
#include <QThread>
#include <thread>
#endif

namespace {

#ifdef Q_OS_WIN
// The keys a low-level hook set before the kiosk's saw, so the ones the
// kiosk's hook let through.
QMutex seenMutex;
QList<DWORD> seenKeys;

LRESULT CALLBACK watchKeys(int code, WPARAM message, LPARAM data) {
    if (code == HC_ACTION && (message == WM_KEYDOWN || message == WM_SYSKEYDOWN)) {
        QMutexLocker locker(&seenMutex);
        seenKeys.append(reinterpret_cast<const KBDLLHOOKSTRUCT *>(data)->vkCode);
    }
    return CallNextHookEx(nullptr, code, message, data);
}

// watchKeys on a thread of its own, which answers whatever the test's
// thread is doing.
class KeyWatcher {
public:
    KeyWatcher() {
        HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_thread = std::thread([this, ready] {
            MSG message;
            PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
            m_id = GetCurrentThreadId();
            HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, watchKeys, GetModuleHandleW(nullptr), 0);
            m_hooked = hook != nullptr;
            SetEvent(ready);
            while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            }
            if (hook)
                UnhookWindowsHookEx(hook);
        });
        WaitForSingleObject(ready, INFINITE);
        CloseHandle(ready);
    }
    ~KeyWatcher() {
        PostThreadMessageW(m_id, WM_QUIT, 0, 0);
        m_thread.join();
    }
    bool hooked() const { return m_hooked; }
    static QList<DWORD> seen() {
        QMutexLocker locker(&seenMutex);
        return seenKeys;
    }
    static void clear() {
        QMutexLocker locker(&seenMutex);
        seenKeys.clear();
    }

private:
    std::thread m_thread;
    DWORD m_id = 0;
    bool m_hooked = false;
};

// Presses and lets go of a key, as the keyboard would.
bool tapKey(WORD key) {
    INPUT input[2] = {};
    input[0].type = input[1].type = INPUT_KEYBOARD;
    input[0].ki.wVk = input[1].ki.wVk = key;
    input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(2, input, sizeof(INPUT)) == 2;
}
#endif

class MemoryCredentials final : public CredentialStore {
public:
    std::optional<QString> read(const QString &service, const QString &account) override {
        if (!secrets.contains(service + u'/' + account))
            return std::nullopt;
        return secrets.value(service + u'/' + account);
    }
    bool write(const QString &service, const QString &account, const QString &secret) override {
        secrets.insert(service + u'/' + account, secret);
        return true;
    }
    bool remove(const QString &service, const QString &account) override {
        secrets.remove(service + u'/' + account);
        return true;
    }
    QMap<QString, QString> secrets;
};

MemoryCredentials &testCredentials() {
    static MemoryCredentials store;
    return store;
}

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

// A property of an item found by its path of object names, or nothing while
// it isn't made yet (Repeaters fill in later).
QVariant propertyOf(QQuickItem *root, const QStringList &path, const char *name) {
    QQuickItem *item = root;
    for (const QString &step : path)
        if (!(item = findItem(item, step)))
            return {};
    return item->property(name);
}

// What a barcode scanner does: types the characters, one key at a time.
void typeText(QWindow *window, const QString &text) {
    for (const QChar c : text)
        QTest::sendKeyEvent(QTest::Click, window, c.isDigit() ? Qt::Key(Qt::Key_0 + c.digitValue())
                                                              : Qt::Key(c.toUpper().unicode()),
                            QString(c), Qt::NoModifier);
}

QByteArray sipDate() { return QDateTime::currentDateTime().toString("yyyyMMdd    HHmmss").toLatin1(); }

// Koha's SIP2 server, as far as Self Check uses it.
class FakeSip : public QObject {
public:
    struct Patron {
        QString pin;
        QString name;
        QString email;
        QStringList loans;
        QStringList holds;
        QStringList fines;
        bool blocked = false;
    };
    QMap<QString, Patron> patrons;
    QMap<QString, QString> titles;      // barcode -> title
    QSet<QString> onHold;               // refused at checkout
    QSet<QString> notRenewable;
    QStringList received;               // every message, without its checksum
    int logins = 0;
    bool dropAfterReply = false;
    QString username = QStringLiteral("selfcheck");
    QString password = QStringLiteral("sip-secret");

    FakeSip() {
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    quint16 port() const { return m_server.serverPort(); }
    QVariantMap settings() const {
        return {{"host", "127.0.0.1"}, {"port", port()}, {"tls", false}, {"checksum", true},
                {"institution", "FICT"}, {"username", username}, {"location", "MAIN"}};
    }
    QStringList messages(const QString &code) const {
        QStringList found;
        for (const QString &message : received)
            if (message.startsWith(code))
                found.append(message);
        return found;
    }

private:
    static QMap<QString, QString> fields(const QByteArray &part) {
        QMap<QString, QString> map;
        for (const QByteArray &field : part.split('|'))
            if (field.size() >= 2)
                map.insert(QString::fromLatin1(field.left(2)), QString::fromUtf8(field.mid(2)));
        return map;
    }
    void read(QTcpSocket *socket) {
        m_buffers[socket] += socket->readAll();
        QByteArray &buffer = m_buffers[socket];
        for (qsizetype end; (end = buffer.indexOf('\r')) >= 0;) {
            QByteArray message = buffer.left(end);
            buffer.remove(0, end + 1);
            QByteArray trailer;
            if (const qsizetype at = message.lastIndexOf("AY"); at >= 0 && message.mid(at + 3, 2) == "AZ") {
                QVERIFY2(SipClient::checksum(message.chopped(4)) == message.right(4), message.constData());
                trailer = message.mid(at, 3);
                message.truncate(at);
            }
            received.append(QString::fromUtf8(message));
            QByteArray reply = answer(message);
            if (!trailer.isEmpty()) {
                reply += trailer + "AZ";
                reply += SipClient::checksum(reply);
            }
            socket->write(reply + '\r');
            if (dropAfterReply) {
                dropAfterReply = false;
                socket->flush();
                socket->disconnectFromHost();
            }
        }
    }
    QByteArray answer(const QByteArray &message) {
        const QByteArray code = message.left(2);
        if (code == "93") {
            const auto f = fields(message.mid(4));
            ++logins;
            return f.value("CN") == username && f.value("CO") == password ? "941" : "940";
        }
        if (code == "99")
            return "98YYYNYN100003" + sipDate() + "2.00AOFICT|AMFictional Public Library|";
        if (code == "63") {
            const QByteArray summary = message.mid(23, 10);
            const auto f = fields(message.mid(33));
            const QString card = f.value("AA");
            if (!patrons.contains(card))
                return "64" + QByteArray(14, ' ') + "001" + sipDate() + "000000000000000000000000AOFICT|AA" + card.toUtf8()
                    + "|BLN|";
            const Patron &patron = patrons[card];
            QByteArray status(14, ' ');
            if (patron.blocked)
                status[0] = 'Y';
            const auto four = [](qsizetype n) { return QByteArray::number(n).rightJustified(4, '0'); };
            QByteArray reply = "64" + status + "001" + sipDate() + four(patron.holds.size()) + four(1)
                + four(patron.loans.size()) + four(patron.fines.size()) + "0000" + "0000";
            reply += "AOFICT|AA" + card.toUtf8() + "|AE" + patron.name.toUtf8() + "|BLY|";
            reply += f.contains("AD") ? (f.value("AD") == patron.pin ? "CQY|" : "CQN|") : "CQN|";
            reply += "BE" + patron.email.toUtf8() + "|BHUSD|BV" + (patron.fines.isEmpty() ? "0.00" : "2.50") + "|";
            if (summary.at(2) == 'Y')
                for (const QString &loan : patron.loans)
                    reply += "AU" + loan.toUtf8() + '|';
            if (summary.at(0) == 'Y')
                for (const QString &hold : patron.holds)
                    reply += "AS" + hold.toUtf8() + '|';
            if (summary.at(3) == 'Y')
                for (const QString &fine : patron.fines)
                    reply += "AV" + fine.toUtf8() + '|';
            return reply;
        }
        if (code == "11" || code == "29") {
            const auto f = fields(message.mid(40));
            const QString item = f.value("AB");
            const QString card = f.value("AA");
            const QByteArray head = code == "11" ? "12" : "30";
            const QByteArray common = "AOFICT|AA" + card.toUtf8() + "|AB" + item.toUtf8() + "|AJ" + titles.value(item).toUtf8() + '|';
            if (!titles.contains(item))
                return head + "0NUN" + sipDate() + "AOFICT|AA" + card.toUtf8() + "|AB" + item.toUtf8() + "|AJ|AFItem not found.|";
            if (code == "11" && onHold.contains(item))
                return head + "0NUN" + sipDate() + common + "AFThis item is on hold for another patron.|";
            if (code == "29" && notRenewable.contains(item))
                return head + "0NUN" + sipDate() + common + "AFNo more renewals.|";
            if (code == "11" && patrons.contains(card) && !patrons[card].loans.contains(item))
                patrons[card].loans.append(item);
            return head + "1YNY" + sipDate() + common + "AH20270115    235900|";
        }
        if (code == "17") {
            const auto f = fields(message.mid(20));
            const QString item = f.value("AB");
            if (!titles.contains(item))
                return "18010001" + sipDate() + "AB" + item.toUtf8() + "|AJ|AFItem not found.|";
            return "18030001" + sipDate() + "AB" + item.toUtf8() + "|AJ" + titles.value(item).toUtf8() + "|AH20200110    235900|";
        }
        if (code == "35")
            return "36Y" + sipDate() + "AOFICT|";
        return "96";
    }

    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
};

// A mail server that takes AUTH PLAIN and keeps what it's sent.
class FakeSmtp : public QObject {
public:
    struct Mail {
        QString from;
        QStringList to;
        QByteArray data;
        QString auth;
    };
    QList<Mail> mails;
    QSet<QString> refusedRecipients;

    FakeSmtp() {
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                socket->write("220 mail.example.org ESMTP\r\n");
                m_state.insert(socket, {});
            }
        });
    }
    quint16 port() const { return m_server.serverPort(); }
    QVariantMap settings() const {
        return {{"host", "127.0.0.1"}, {"port", port()}, {"security", "none"}, {"username", "kiosk@example.org"},
                {"from", "library@example.org"}, {"fromName", "Fictional Library"}};
    }
    // The text of a mail's body, as the patron reads it.
    static QString bodyText(const QByteArray &data) {
        const qsizetype split = data.indexOf("\r\n\r\n");
        QByteArray body = data.mid(split + 4);
        body.replace("\r\n", "");
        return QString::fromUtf8(QByteArray::fromBase64(body));
    }

private:
    struct State {
        Mail mail;
        bool inData = false;
    };
    void read(QTcpSocket *socket) {
        m_buffers[socket] += socket->readAll();
        QByteArray &buffer = m_buffers[socket];
        State &state = m_state[socket];
        for (qsizetype end; (end = buffer.indexOf("\r\n")) >= 0;) {
            const QByteArray line = buffer.left(end);
            buffer.remove(0, end + 2);
            if (state.inData) {
                if (line == ".") {
                    state.inData = false;
                    mails.append(state.mail);
                    state.mail = {};
                    socket->write("250 OK queued\r\n");
                } else {
                    state.mail.data += line + "\r\n";
                }
                continue;
            }
            if (line.startsWith("EHLO"))
                socket->write("250-mail.example.org\r\n250-AUTH PLAIN LOGIN\r\n250 8BITMIME\r\n");
            else if (line.startsWith("AUTH PLAIN ")) {
                state.mail.auth = QString::fromUtf8(QByteArray::fromBase64(line.mid(11)));
                socket->write("235 2.7.0 Accepted\r\n");
            } else if (line.startsWith("MAIL FROM:")) {
                state.mail.from = QString::fromLatin1(line.mid(10));
                socket->write("250 OK\r\n");
            } else if (line.startsWith("RCPT TO:")) {
                const QString to = QString::fromLatin1(line.mid(8)).remove(u'<').remove(u'>');
                if (refusedRecipients.contains(to)) {
                    socket->write("550 No such user\r\n");
                } else {
                    state.mail.to.append(to);
                    socket->write("250 OK\r\n");
                }
            } else if (line == "DATA") {
                state.inData = true;
                socket->write("354 Go ahead\r\n");
            } else if (line == "QUIT") {
                socket->write("221 Bye\r\n");
                socket->disconnectFromHost();
            } else {
                socket->write("500 What?\r\n");
            }
        }
    }
    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QHash<QTcpSocket *, State> m_state;
};

// LibraryCalendar's way of writing a date: "12/22/26 @ 10:30am".
QString calendarDate(const QDateTime &time) {
    return time.toString("MM/dd/yy @ h:mm") + (time.time().hour() < 12 ? "am" : "pm");
}

// And an all-day event's day: "12/25/26".
QString calendarDay(const QDate &day) {
    return day.toString("MM/dd/yy");
}

// The usual patron and items for a visit.
void stock(FakeSip &sip) {
    sip.patrons.insert("21234000999991", {"4321", "Avery Example", "avery@example.org", {"OLD1"},
                                          {"39999000111111"}, {"Overdue fine 2.50"}, false});
    sip.titles.insert("BOOK1", "A Fictional Field Guide");
    sip.titles.insert("BOOK2", "Wanted Elsewhere");
    sip.titles.insert("BOOK3", "Scanned, Not Placed");
    sip.titles.insert("OLD1", "Borrowed Last Month");
    sip.titles.insert("NORENEW", "Popular Title");
    sip.titles.insert("39999000111111", "The Hold Shelf Book");
    sip.onHold.insert("BOOK2");
    sip.notRenewable.insert("NORENEW");
}

} // namespace

class SelfCheckTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("StacksStyle");
        QGuiApplication::styleHints()->setUseHoverEffects(true);
        setSystemCredentialsForTests(&testCredentials());
    }

    void sipBasics() {
        // A checksum makes the message's bytes add up to zero.
        const QByteArray message = "9300CNuser|COpass|AY0AZ";
        const QByteArray sum = SipClient::checksum(message);
        quint16 total = 0;
        for (const unsigned char byte : message)
            total += byte;
        total += sum.toUShort(nullptr, 16);
        QCOMPARE(total, quint16(0));

        const auto response = SipClient::parse("64Y             001" + sipDate() + "0002000100030000"
                                               "00000000AOFICT|AAcard|AEAvery Example|BLY|AU1|AU2|AFOne|AFTwo|");
        QCOMPARE(response.code, QByteArray("64"));
        QCOMPARE(response.flag(0), 'Y');
        QCOMPARE(response.fixed.mid(35, 4), QByteArray("0002"));
        QCOMPARE(response.value("AE"), QString("Avery Example"));
        QCOMPARE(response.values("AU"), QStringList({"1", "2"}));
        QCOMPARE(response.values("AF"), QStringList({"One", "Two"}));
        QVERIFY(!SipClient::safeValue("a|b"));
        QVERIFY(!SipClient::safeValue("a\rb"));

        QDate date;
        QVERIFY(SelfCheck::dueText("20270115    235900", &date).contains("2027"));
        QCOMPARE(date, QDate(2027, 1, 15));
        SelfCheck::dueText("2027-02-03 23:59", &date);
        QCOMPARE(date, QDate(2027, 2, 3));
        QCOMPARE(SelfCheck::dueText("in a fortnight", &date), QString("in a fortnight"));
        QVERIFY(!date.isValid());
        QCOMPARE(SelfCheck::maskedCard("21234000999991"), QString("••••9991"));
        QCOMPARE(SelfCheck::maskedEmail("avery@example.org"), QString("a•••@e•••.org"));
    }

    void sipClientKeepsItsSession() {
        FakeSip koha;
        stock(koha);
        SipClient sip;
        sip.configure(koha.settings(), koha.password);
        bool done = false;
        QString library;
        sip.login([&](const SipClient::Response &response) {
            QVERIFY2(response.ok(), qPrintable(response.error));
            library = response.value("AM");
            done = true;
        });
        QTRY_VERIFY(done);
        QCOMPARE(library, QString("Fictional Public Library"));
        QCOMPARE(koha.logins, 1);
        // The branch goes with the login, as Koha checks items out there.
        QVERIFY(koha.messages("93").first().contains("CPMAIN|"));

        // Koha closes the connection; the next request logs in again.
        koha.dropAfterReply = true;
        done = false;
        sip.patronInformation("21234000999991", "4321", -1, [&](const SipClient::Response &response) {
            QVERIFY(response.ok());
            QCOMPARE(response.value("CQ"), QString("Y"));
            done = true;
        });
        QTRY_VERIFY(done);
        QTest::qWait(100);
        done = false;
        sip.itemInformation("BOOK1", [&](const SipClient::Response &response) {
            QVERIFY2(response.ok(), qPrintable(response.error));
            QCOMPARE(response.value("AJ"), QString("A Fictional Field Guide"));
            done = true;
        });
        QTRY_VERIFY(done);
        QCOMPARE(koha.logins, 2);

        // No PIN, no AD field: an empty one would be a wrong PIN.
        done = false;
        sip.patronInformation("21234000999991", {}, -1, [&](const SipClient::Response &) { done = true; });
        QTRY_VERIFY(done);
        QVERIFY(!koha.messages("63").last().contains("|AD"));

        // A wrong password: refused, and said so.
        sip.configure(koha.settings(), "wrong");
        done = false;
        sip.login([&](const SipClient::Response &response) {
            QVERIFY(!response.ok());
            QVERIFY(response.error.contains("refused"));
            done = true;
        });
        QTRY_VERIFY(done);
    }

    void smtpSendsMail() {
        QVERIFY(SmtpClient::validAddress("avery@example.org"));
        QVERIFY(!SmtpClient::validAddress("avery@example"));
        QVERIFY(!SmtpClient::validAddress("a very@example.org"));
        QVERIFY(!SmtpClient::validAddress("<avery@example.org>"));

        FakeSmtp server;
        QString error = "unset";
        auto *client = new SmtpClient(server.settings(), "mail-secret", {"a@example.org", "b@example.org"},
                                      "Your library receipt — thanks", "Checked out:\nA Fictional Field Guide\n.\nEnd");
        connect(client, &SmtpClient::finished, this, [&](const QString &result) { error = result; });
        client->start();
        QTRY_COMPARE(error, QString());
        QCOMPARE(server.mails.size(), 1);
        const auto &mail = server.mails.first();
        QCOMPARE(mail.to, QStringList({"a@example.org", "b@example.org"}));
        QCOMPARE(mail.from, QString("<library@example.org>"));
        QCOMPARE(mail.auth, QString(QChar(0)) + "kiosk@example.org" + QChar(0) + "mail-secret");
        QVERIFY(mail.data.contains("Subject: =?UTF-8?B?"));
        QVERIFY(mail.data.contains("From: Fictional Library <library@example.org>"));
        QCOMPARE(FakeSmtp::bodyText(mail.data), QString("Checked out:\r\nA Fictional Field Guide\r\n.\r\nEnd"));

        // A recipient the server refuses: an error that names it.
        server.refusedRecipients.insert("nobody@example.org");
        error = "unset";
        client = new SmtpClient(server.settings(), "mail-secret", {"nobody@example.org"}, "Hi", "Body");
        connect(client, &SmtpClient::finished, this, [&](const QString &result) { error = result; });
        client->start();
        QTRY_VERIFY(error != "unset");
        QVERIFY(error.contains("nobody@example.org"));

        // STARTTLS asked for but not offered: nothing is sent in the clear.
        QVariantMap starttls = server.settings();
        starttls.insert("security", "starttls");
        error = "unset";
        client = new SmtpClient(starttls, "mail-secret", {"a@example.org"}, "Hi", "Body");
        connect(client, &SmtpClient::finished, this, [&](const QString &result) { error = result; });
        client->start();
        QTRY_VERIFY(error != "unset");
        QVERIFY(error.contains("STARTTLS"));
        QCOMPARE(server.mails.size(), 1);
    }

    void eventsFeedReadsLibraryCalendar() {
        const QDateTime now = QDateTime::currentDateTime();
        const QDate today = now.date();
        const QDateTime tomorrowTen(today.addDays(1), QTime(10, 0));
        const auto item = [](const QString &title, const QString &description, const QStringList &categories) {
            QString xml = "<item><title>" + title.toHtmlEscaped() + "</title><link>https://calendar.example.org/event/"
                + QString::number(qHash(title)) + "</link>";
            for (const QString &category : categories)
                xml += "<category>" + category.toHtmlEscaped() + "</category>";
            return xml + "<description><![CDATA[" + description + "]]></description></item>";
        };
        QString feed = "<?xml version=\"1.0\"?><rss version=\"2.0\" xmlns:content=\"http://purl.org/rss/1.0/modules/content/\""
                       " xmlns:media=\"http://search.yahoo.com/mrss/\"><channel><title>Events</title>";
        feed += item("Toddler Storytime",
                     "<img src=\"https://calendar.example.org/pics/story.jpg?a=1&amp;b=2\" alt=\"Story\"/>\n"
                         + calendarDate(tomorrowTen) + " -\n" + calendarDate(tomorrowTen.addSecs(3600)) + "\n"
                         "Central Library - Community Room\nCentral Library\n"
                         "<p onclick=\"x()\">Songs &amp; stories for little ones.</p>"
                         "<script>alert(1)</script><p>Ages 2&ndash;3. "
                         "<a href=\"https://calendar.example.org/register\">Register</a></p>",
                     {"Storytime", "Children (0 to 4 years)", "Families"});
        feed += item("Yesterday's Book Club",
                     calendarDate(now.addDays(-1)) + " -\n" + calendarDate(now.addDays(-1).addSecs(3600))
                         + "\nWestside Branch\n<p>Over.</p>",
                     {"Book Club", "Adults"});
        feed += item("Winter Art Show",
                     calendarDate(QDateTime(today.addDays(-3), QTime(0, 0))) + " -\n"
                         + calendarDate(QDateTime(today.addDays(5), QTime(0, 0))) + "\nWestside Branch\n<p>Local artists.</p>",
                     {"Exhibit", "All Ages"});
        feed += item("Far Future Fair",
                     calendarDate(now.addDays(40)) + " -\n" + calendarDate(now.addDays(40).addSecs(3600))
                         + "\nCentral Library\n<p>Later.</p>",
                     {"Fair"});
        // All-day events have only the day, and an event at several branches
        // lists each on its own line.
        feed += item("Holiday Closure",
                     calendarDay(today) + "\nCentral Library\nNorth Branch\nWestside Branch\n<p>All branches closed.</p>",
                     {"Closure"});
        feed += item("Long Weekend Closure",
                     calendarDay(today.addDays(-1)) + " -\n" + calendarDay(today.addDays(1)) + "\nWestside Branch\n<p>Back soon.</p>",
                     {"Closure"});
        feed += item("Staff Day", calendarDay(today.addDays(3)) + "\nCentral Library\n<p>Closed for staff training.</p>",
                     {"Closure"});
        feed += item("Closed Yesterday", calendarDay(today.addDays(-1)) + "\nCentral Library\n<p>Over.</p>", {"Closure"});
        feed += item("Far Future Closure", calendarDay(today.addDays(40)) + "\nCentral Library\n<p>Later.</p>", {"Closure"});
        // Text written without HTML after the branch is part of the description.
        feed += item("Knitting Circle",
                     calendarDate(QDateTime(today.addDays(2), QTime(14, 0))) + " -\n"
                         + calendarDate(QDateTime(today.addDays(2), QTime(15, 0)))
                         + "\nCentral Library - Meeting Room A\nCentral Library\nBring a friend and your needles.\n"
                           "<p>Yarn provided.</p>",
                     {"Crafts", "Adults"});
        // An ordinary RSS item: a date, a picture as an enclosure.
        feed += "<item><title>Plain RSS Talk</title><link>https://news.example.org/talk</link><pubDate>"
            + QLocale::c().toString(QDateTime(today.addDays(2), QTime(18, 30)).toUTC(), "ddd, dd MMM yyyy HH:mm:ss") + " GMT"
            + "</pubDate><enclosure url=\"https://news.example.org/talk.png\" type=\"image/png\" length=\"1\"/>"
              "<description>&lt;p&gt;A talk.&lt;/p&gt;</description></item>";
        // Feeds also write North American zones, and the wrong weekday.
        const QDateTime lecture = QDateTime(today.addDays(4), QTime(15, 0)).toUTC().addSecs(-5 * 3600);
        feed += "<item><title>Plain RSS Lecture</title><link>https://news.example.org/lecture</link><pubDate>"
            + QLocale::c().dayName(lecture.date().dayOfWeek() % 7 + 1, QLocale::ShortFormat) + ", "
            + QLocale::c().toString(lecture, "dd MMM yyyy HH:mm:ss") + " EST"
            + "</pubDate><description>A lecture.</description></item>";
        feed += "</channel></rss>";

        EventsFeed::Filter filter;
        filter.daysAhead = 14;
        const QVariantList events = EventsFeed::parse(feed.toUtf8(), now, filter);
        QStringList titles;
        for (const QVariant &event : events)
            titles.append(event.toMap().value("title").toString());
        // Past and too-far events are left out, all-day ones too; ongoing
        // first, then by start.
        QCOMPARE(titles, QStringList({"Winter Art Show", "Long Weekend Closure", "Holiday Closure", "Toddler Storytime",
                                      "Knitting Circle", "Plain RSS Talk", "Staff Day", "Plain RSS Lecture"}));
        const auto titled = [](const QVariantList &list, const QString &title) {
            for (const QVariant &event : list)
                if (event.toMap().value("title").toString() == title)
                    return event.toMap();
            return QVariantMap();
        };

        const QVariantMap art = titled(events, "Winter Art Show");
        QCOMPARE(art.value("day").toString(), today.toString(Qt::ISODate));
        QVERIFY2(art.value("timeText").toString().startsWith("Ongoing until"), qPrintable(art.value("timeText").toString()));
        QCOMPARE(art.value("location").toString(), QString("Westside Branch"));
        QCOMPARE(art.value("ages").toStringList(), QStringList({"All Ages"}));

        const QVariantMap story = titled(events, "Toddler Storytime");
        QCOMPARE(story.value("day").toString(), today.addDays(1).toString(Qt::ISODate));
        QVERIFY(story.value("timeText").toString().contains("10:00"));
        QVERIFY(story.value("timeText").toString().contains("11:00"));
        QCOMPARE(story.value("location").toString(), QString("Central Library"));
        QCOMPARE(story.value("room").toString(), QString("Community Room"));
        QCOMPARE(story.value("image").toString(), QString("https://calendar.example.org/pics/story.jpg?a=1&b=2"));
        QCOMPARE(story.value("ages").toStringList(), QStringList({"Children (0 to 4 years)", "Families"}));
        const QString body = story.value("body").toString();
        QVERIFY(body.contains("<p>Songs &amp; stories"));
        QVERIFY(!body.contains("script") && !body.contains("alert") && !body.contains("onclick"));
        QVERIFY(!body.contains("<a") && body.contains("Register"));
        QCOMPARE(story.value("summary").toString(), QString("Songs & stories for little ones. Ages 2–3. Register"));

        const QVariantMap talk = titled(events, "Plain RSS Talk");
        QCOMPARE(talk.value("image").toString(), QString("https://news.example.org/talk.png"));
        QCOMPARE(talk.value("summary").toString(), QString("A talk."));
        QCOMPARE(talk.value("start").toString(), QDateTime(today.addDays(2), QTime(18, 30)).toString(Qt::ISODate));
        QCOMPARE(talk.value("day").toString(), today.addDays(2).toString(Qt::ISODate));
        QCOMPARE(titled(events, "Plain RSS Lecture").value("start").toString(),
                 QDateTime(today.addDays(4), QTime(15, 0)).toString(Qt::ISODate));

        // All day: today, a few days ahead, and one already going.
        const QVariantMap holiday = titled(events, "Holiday Closure");
        QCOMPARE(holiday.value("day").toString(), today.toString(Qt::ISODate));
        QCOMPARE(holiday.value("timeText").toString(), QString("All day"));
        QCOMPARE(holiday.value("places").toStringList(), QStringList({"Central Library", "North Branch", "Westside Branch"}));
        QCOMPARE(holiday.value("location").toString(), QString()); // several, and no filter to pick one
        QCOMPARE(holiday.value("room").toString(), QString());
        const QVariantMap staff = titled(events, "Staff Day");
        QCOMPARE(staff.value("day").toString(), today.addDays(3).toString(Qt::ISODate));
        QCOMPARE(staff.value("timeText").toString(), QString("All day"));
        QCOMPARE(staff.value("location").toString(), QString("Central Library"));
        const QVariantMap weekend = titled(events, "Long Weekend Closure");
        QCOMPARE(weekend.value("day").toString(), today.toString(Qt::ISODate));
        QCOMPARE(weekend.value("timeText").toString(),
                 QString("Ongoing until %1").arg(today.addDays(1).toString("MMM d")));

        const QVariantMap knitting = titled(events, "Knitting Circle");
        QCOMPARE(knitting.value("location").toString(), QString("Central Library"));
        QCOMPARE(knitting.value("room").toString(), QString("Meeting Room A"));
        QVERIFY(knitting.value("body").toString().startsWith("<p>Bring a friend and your needles.</p>"));
        QCOMPARE(knitting.value("summary").toString(), QString("Bring a friend and your needles. Yarn provided."));

        // Only some branches: an event at several shows the one asked for.
        filter.locations = {"westside"};
        const QVariantList westside = EventsFeed::parse(feed.toUtf8(), now, filter);
        titles.clear();
        for (const QVariant &event : westside)
            titles.append(event.toMap().value("title").toString());
        for (const QVariant &e : events) qDebug() << e.toMap().value("title") << e.toMap().value("start");
        QCOMPARE(titles, QStringList({"Winter Art Show", "Long Weekend Closure", "Holiday Closure"}));
        QCOMPARE(titled(westside, "Holiday Closure").value("location").toString(), QString("Westside Branch"));
        filter.locations = {"North Branch", "Central"};
        QCOMPARE(titled(EventsFeed::parse(feed.toUtf8(), now, filter), "Holiday Closure").value("location").toString(),
                 QString("Central Library"));

        // Long descriptions are cut at a word for the list.
        QVERIFY(EventsFeed::cleanHtml("<iframe src=x>bad</iframe><p style='x'>ok<img src=y></p>") == "<p>ok</p>");
    }

    void kioskLogReports() {
        QTemporaryDir dir;
        KioskLog log(dir.filePath("selfcheck-log.csv"));
        const auto at = [](int month, int day, int hour, int minute) {
            return QDateTime(QDate(2026, month, day), QTime(hour, minute));
        };
        QVERIFY(log.append("s1", "signedIn", {}, {}, {}, at(12, 14, 10, 15)));
        QVERIFY(log.append("s1", "checkedOut", "B1", "Commas, \"Quotes\" and all", "Friday", at(12, 14, 10, 16)));
        QVERIFY(log.append("s1", "checkedOut", "B2", "Two", "Friday", at(12, 14, 10, 17)));
        QVERIFY(log.append("s1", "checkoutRefused", "B3", "Three", "On hold for another patron.", at(12, 14, 10, 18)));
        QVERIFY(log.append("s1", "checkoutRefused", "B4", "=SUM(A1)", "=HYPERLINK(\"x\")", at(12, 14, 10, 19)));
        QVERIFY(log.append("s1", "renewed", "B5", "Five", "Friday", at(12, 14, 10, 20)));
        QVERIFY(log.append("s1", "receipt", {}, {}, "printed", at(12, 14, 10, 21)));
        QVERIFY(log.append("s1", "sessionEnded", {}, {}, "done", at(12, 14, 10, 21)));
        QVERIFY(log.append("s2", "signedIn", {}, {}, {}, at(12, 14, 11, 5)));
        QVERIFY(log.append("s2", "checkedOut", "B6", "Six", {}, at(12, 14, 11, 6)));
        QVERIFY(log.append("s2", "sessionEnded", {}, {}, "timed out", at(12, 14, 11, 9)));
        QVERIFY(log.append("s3", "signInFailed", {}, {}, "wrong PIN", at(12, 16, 16, 0)));
        QVERIFY(log.append("s4", "checkedOut", "B7", "Seven", {}, at(11, 30, 9, 0)));

        // Spreadsheets would run these as formulas: they're quoted as text.
        // (Read as text: the log has Windows line endings there.)
        QFile file(log.path());
        QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString csv = QString::fromUtf8(file.readAll());
        QVERIFY(csv.startsWith("time,session,action,item,title,detail\n"));
        QVERIFY(csv.contains("\"'=SUM(A1)\""));
        const QStringList fields = KioskLog::parseCsvLine(csv.split('\n').at(2));
        QCOMPARE(fields.value(4), QString("Commas, \"Quotes\" and all"));

        QVariantMap report = log.report(QDate(2026, 12, 14), QDate(2026, 12, 20), "day");
        QCOMPARE(report.value("rows").toList().size(), 7);
        const QVariantMap totals = report.value("totals").toMap();
        QCOMPARE(totals.value("sessions").toInt(), 2);
        QCOMPARE(totals.value("checkouts").toInt(), 3);
        QCOMPARE(totals.value("refused").toInt(), 2);
        QCOMPARE(totals.value("renewals").toInt(), 1);
        QCOMPARE(totals.value("receiptsPrinted").toInt(), 1);
        QCOMPARE(totals.value("timeouts").toInt(), 1);
        QCOMPARE(totals.value("signInsFailed").toInt(), 1);
        QCOMPARE(report.value("rows").toList().at(0).toMap().value("checkouts").toInt(), 3);
        QCOMPARE(report.value("rows").toList().at(2).toMap().value("signInsFailed").toInt(), 1);
        const QVariantList reasons = report.value("reasons").toList();
        QCOMPARE(reasons.size(), 2);

        // By hour: only the hours something happened.
        report = log.report(QDate(2026, 12, 14), QDate(2026, 12, 20), "hour");
        QCOMPARE(report.value("rows").toList().size(), 3);
        QCOMPARE(report.value("rows").toList().at(0).toMap().value("checkouts").toInt(), 2);
        QCOMPARE(report.value("rows").toList().at(1).toMap().value("checkouts").toInt(), 1);

        // By month: November's and December's.
        report = log.report(QDate(2026, 11, 1), QDate(2026, 12, 31), "month");
        QCOMPARE(report.value("rows").toList().size(), 2);
        QCOMPARE(report.value("rows").toList().at(0).toMap().value("checkouts").toInt(), 1);
        QCOMPARE(report.value("rows").toList().at(1).toMap().value("checkouts").toInt(), 3);

        // By week: every week the days touch, adding up to the whole.
        report = log.report(QDate(2026, 11, 30), QDate(2026, 12, 20), "week");
        int checkouts = 0;
        for (const QVariant &row : report.value("rows").toList())
            checkouts += row.toMap().value("checkouts").toInt();
        QCOMPARE(checkouts, 4);
        QVERIFY(report.value("rows").toList().size() >= 3);

        const QString text = KioskLog::reportText(log.report(QDate(2026, 12, 14), QDate(2026, 12, 14), "hour"), "Front desk");
        QVERIFY(text.contains("Self Check report: Front desk"));
        QVERIFY(text.contains("Checked out: 3"));
        const QString exported = KioskLog::reportCsv(log.report(QDate(2026, 12, 14), QDate(2026, 12, 20), "day"), "Front desk");
        QCOMPARE(exported.split("\r\n", Qt::SkipEmptyParts).size(), 1 + 7 + 1);
        QVERIFY(exported.split("\r\n").last().isEmpty());
        QVERIFY(exported.split("\r\n").at(8).startsWith("Front desk,Total,"));

        // Presets, from Saturday 19 December 2026.
        const QDate saturday(2026, 12, 19);
        using Range = QPair<QDate, QDate>;
        QCOMPARE(KioskLog::presetRange("today", saturday, Qt::Monday), Range(saturday, saturday));
        QCOMPARE(KioskLog::presetRange("yesterday", saturday, Qt::Monday), Range(QDate(2026, 12, 18), QDate(2026, 12, 18)));
        QCOMPARE(KioskLog::presetRange("thisWeek", saturday, Qt::Monday), Range(QDate(2026, 12, 14), saturday));
        QCOMPARE(KioskLog::presetRange("thisWeek", saturday, Qt::Sunday), Range(QDate(2026, 12, 13), saturday));
        QCOMPARE(KioskLog::presetRange("lastWeek", saturday, Qt::Monday), Range(QDate(2026, 12, 7), QDate(2026, 12, 13)));
        QCOMPARE(KioskLog::presetRange("thisMonth", saturday, Qt::Monday), Range(QDate(2026, 12, 1), saturday));
        QCOMPARE(KioskLog::presetRange("lastMonth", saturday, Qt::Monday), Range(QDate(2026, 11, 1), QDate(2026, 11, 30)));
        QCOMPARE(KioskLog::presetRange("thisYear", saturday, Qt::Monday), Range(QDate(2026, 1, 1), saturday));
        QCOMPARE(KioskLog::presetRange("lastYear", saturday, Qt::Monday), Range(QDate(2025, 1, 1), QDate(2025, 12, 31)));
        QCOMPARE(SelfCheck::reportPeriod("monthly", QDate(2027, 1, 1), Qt::Monday), Range(QDate(2026, 12, 1), QDate(2026, 12, 31)));
    }

    // A patron's whole visit: sign in, check out on the pad and by barcode,
    // the account, renewals, a receipt, and a session that times out.
    void selfCheckVisit() {
        QTemporaryDir dir;
        FakeSip koha;
        stock(koha);
        MemoryCredentials credentials;
        SelfCheck sc(dir.path(), nullptr, &credentials);

        QVERIFY(!sc.start());
        QVERIFY(sc.notReady().contains("SIP2"));
        QVariantMap sip = koha.settings();
        sip.insert("password", koha.password);
        QVERIFY2(sc.saveSip(sip), qPrintable(sc.status()));
        QCOMPARE(credentials.secrets.size(), 1);
        QVERIFY(credentials.secrets.firstKey().startsWith("SelfCheckSIP/"));
        // The staff PIN: required, digits, and only its hash is saved.
        QVERIFY(!sc.start());
        QVERIFY(sc.notReady().contains("staff PIN"));
        QVERIFY(!sc.setStaffPin("12"));
        QVERIFY(!sc.setStaffPin("12ab"));
        QVERIFY(sc.setStaffPin("2468"));
        QVERIFY(sc.checkStaffPin("2468"));
        QVERIFY(!sc.checkStaffPin("2469"));
        QVERIFY(!sc.checkStaffPin(""));
        // The exit keys need two modifiers, so patrons can't hit them typing.
        QVERIFY(!sc.saveSettings({{"exitKeys", "F2"}}));
        QVERIFY(!sc.saveSettings({{"exitKeys", "Ctrl+F2"}}));
        QVERIFY(sc.saveSettings({{"exitKeys", "Ctrl+Alt+F2"}, {"libraryName", "Fictional Public Library"}}));
        {
            QFile file(dir.filePath("selfcheck.json"));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray saved = file.readAll();
            QVERIFY(!saved.contains(koha.password.toUtf8()));
            QVERIFY(!saved.contains("2468"));
        }

        sc.setTimeouts(60000, 60000, 60000);
        QVERIFY2(sc.start(), qPrintable(sc.status()));
        QVERIFY(sc.running());
        QCOMPARE(sc.state(), QString("welcome"));

        // A card Koha doesn't know.
        sc.cardEntered("29999999999999");
        QCOMPARE(sc.state(), QString("pin"));
        sc.pinEntered("1111");
        QTRY_COMPARE(sc.state(), QString("welcome"));
        QVERIFY(sc.message().contains("couldn't find"));
        // The right card, a wrong PIN, then the right one.
        sc.cardEntered("21234000999991");
        sc.pinEntered("0000");
        QTRY_COMPARE(sc.state(), QString("pin"));
        QVERIFY(sc.message().contains("didn't match"));
        sc.pinEntered("4321");
        QTRY_COMPARE(sc.state(), QString("session"));
        QCOMPARE(sc.patron().value("name").toString(), QString("Avery Example"));
        QCOMPARE(sc.patron().value("email").toString(), QString("a•••@e•••.org"));
        QCOMPARE(sc.patron().value("holdsReady").toInt(), 1);
        QVERIFY(!sc.patron().value("fines").toString().isEmpty());
        QVERIFY(koha.messages("63").last().contains("AD4321|"));

        // Two items on the pad: one goes out and its security goes off, the
        // other is on hold for someone else and keeps it.
        QSignalSpy security(&sc, &SelfCheck::securityRequested);
        sc.setPad({QVariantMap{{"uid", "E001"}, {"itemId", "BOOK1"}}, QVariantMap{{"uid", "E002"}, {"itemId", "BOOK2"}}});
        QTRY_COMPARE(security.size(), 1);
        QCOMPARE(security.first().at(1).toString(), QString("BOOK1"));
        QCOMPARE(security.first().at(2).toBool(), false);
        QTRY_VERIFY([&] {
            const QVariantList items = sc.items();
            return items.size() == 2 && std::none_of(items.begin(), items.end(), [](const QVariant &item) {
                return item.toMap().value("status") == "checking";
            });
        }());
        QVERIFY(sc.busy()); // BOOK1's security is still going off
        sc.finish();
        QCOMPARE(sc.state(), QString("session")); // not while security is still going off
        sc.securitySet({{"id", security.first().at(0)}, {"outcome", "unsecured"}});
        QVERIFY(!sc.busy());
        QVariantMap book1, book2;
        for (const QVariant &entry : sc.items()) {
            const QVariantMap item = entry.toMap();
            (item.value("itemId") == "BOOK1" ? book1 : book2) = item;
        }
        QCOMPARE(book1.value("status").toString(), QString("out"));
        QCOMPARE(book1.value("title").toString(), QString("A Fictional Field Guide"));
        QVERIFY(book1.value("due").toString().contains("2027"));
        QCOMPARE(book1.value("security").toString(), QString("off"));
        QCOMPARE(book2.value("status").toString(), QString("refused"));
        QCOMPARE(book2.value("message").toString(), QString("This item is on hold for another patron."));

        // A scanned barcode: checked out, no security change while it isn't
        // on the pad; put on the pad, its security goes off, here failing:
        // tried again while it's there, then it fails.
        sc.itemEntered("BOOK3");
        QTRY_COMPARE(sc.items().first().toMap().value("status").toString(), QString("out"));
        QCOMPARE(security.size(), 1);
        sc.setPad({QVariantMap{{"uid", "E001"}, {"itemId", "BOOK1"}}, QVariantMap{{"uid", "E003"}, {"itemId", "BOOK3"}}});
        for (int attempt = 1; attempt <= 3; ++attempt) {
            QTRY_COMPARE(security.size(), 1 + attempt);
            QCOMPARE(security.last().at(1).toString(), QString("BOOK3"));
            QVERIFY(sc.busy());
            sc.securitySet({{"id", security.last().at(0)}, {"outcome", "failed"}, {"message", "Fictional RF trouble."}});
        }
        QCOMPARE(sc.items().first().toMap().value("security").toString(), QString("failed"));
        QVERIFY(sc.items().first().toMap().value("message").toString().contains("Put it back on the pad"));
        QTest::qWait(700);
        QCOMPARE(security.size(), 4); // no more tries
        QCOMPARE(sc.checkedOut(), 2);
        // Lifted and put back: tried again, and this time it works.
        sc.setPad({QVariantMap{{"uid", "E001"}, {"itemId", "BOOK1"}}});
        sc.setPad({QVariantMap{{"uid", "E001"}, {"itemId", "BOOK1"}}, QVariantMap{{"uid", "E003"}, {"itemId", "BOOK3"}}});
        QCOMPARE(security.size(), 5);
        sc.securitySet({{"id", security.last().at(0)}, {"outcome", "unsecured"}});
        QCOMPARE(sc.items().first().toMap().value("security").toString(), QString("off"));
        QVERIFY(sc.items().first().toMap().value("message").toString().isEmpty());

        // The account: loans with titles and due dates, holds ready, fines.
        sc.loadAccount();
        QTRY_VERIFY(sc.account().value("loading") == false);
        const QVariantList loans = sc.account().value("loans").toList();
        QStringList loanTitles;
        for (const QVariant &loan : loans)
            loanTitles.append(loan.toMap().value("title").toString());
        QVERIFY(loanTitles.contains("Borrowed Last Month"));
        QVERIFY(loanTitles.contains("A Fictional Field Guide"));
        QVERIFY(loans.first().toMap().value("overdue").toBool());
        QCOMPARE(sc.account().value("holds").toList().first().toMap().value("title").toString(), QString("The Hold Shelf Book"));
        QCOMPARE(sc.account().value("fines").toList().first().toMap().value("text").toString(), QString("Overdue fine 2.50"));
        sc.renew("OLD1");
        QTRY_VERIFY(sc.account().value("loans").toList().first().toMap().value("renewed").toBool());
        koha.patrons["21234000999991"].loans.append("NORENEW");
        sc.loadAccount();
        QTRY_VERIFY(sc.account().value("loading") == false);
        sc.renew("NORENEW");
        QTRY_VERIFY([&] {
            for (const QVariant &loan : sc.account().value("loans").toList())
                if (loan.toMap().value("itemId") == "NORENEW")
                    return loan.toMap().value("renewMessage").toString() == "No more renewals.";
            return false;
        }());

        // The receipt: what went out and what didn't, never who.
        const QString receipt = sc.receiptText();
        QVERIFY(receipt.contains("A Fictional Field Guide"));
        QVERIFY(receipt.contains("Scanned, Not Placed"));
        QVERIFY(receipt.contains("Wanted Elsewhere"));
        QVERIFY(receipt.contains("••••9991"));
        QVERIFY(!receipt.contains("Avery"));
        QVERIFY(!receipt.contains("21234000999991"));

        sc.finish();
        QCOMPARE(sc.state(), QString("receipt"));
        sc.receipt("none");
        QCOMPARE(sc.state(), QString("goodbye"));
        QTRY_COMPARE(koha.messages("35").size(), 1);

        // The next patron can scan straight away (with the pad cleared, or
        // what's on it would be theirs).
        sc.setPad({});
        sc.cardEntered("21234000999991");
        QCOMPARE(sc.state(), QString("pin"));
        QVERIFY(sc.items().isEmpty());
        sc.pinEntered("4321");
        QTRY_COMPARE(sc.state(), QString("session"));
        // Then walks away: asked, then signed out without a receipt.
        sc.setTimeouts(150, 150, 100);
        sc.activity();
        QTRY_VERIFY(sc.warning());
        sc.activity();
        QVERIFY(!sc.warning());
        QTRY_VERIFY(sc.warning());
        QTRY_COMPARE(sc.state(), QString("goodbye"));
        QTRY_COMPARE(sc.state(), QString("welcome"));
        QVERIFY(sc.patron().isEmpty());

        sc.stop();
        QVERIFY(!sc.running());

        // The log: what happened, by item, never by patron.
        QFile log(sc.logPath());
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QByteArray logged = log.readAll();
        QVERIFY(!logged.contains("21234000999991"));
        QVERIFY(!logged.contains("9991"));
        QVERIFY(!logged.contains("Avery"));
        QVERIFY(!logged.contains("4321"));
        QVERIFY(logged.contains("securityFailed") && logged.contains("Fictional RF trouble.")); // why, for staff
        QVERIFY(!logged.contains("avery@"));
        QVERIFY(logged.contains("kioskStarted"));
        QVERIFY(logged.contains("kioskStopped"));
        const QString today = QDate::currentDate().toString(Qt::ISODate);
        const QVariantMap totals = sc.report(today, today, "day").value("totals").toMap();
        QCOMPARE(totals.value("sessions").toInt(), 2);
        QCOMPARE(totals.value("checkouts").toInt(), 2);
        QCOMPARE(totals.value("refused").toInt(), 1);
        QCOMPARE(totals.value("renewals").toInt(), 1);
        QCOMPARE(totals.value("renewalsRefused").toInt(), 1);
        QCOMPARE(totals.value("securityFailed").toInt(), 1);
        QCOMPARE(totals.value("signInsFailed").toInt(), 2);
        QCOMPARE(totals.value("timeouts").toInt(), 1);
    }

    // Emailed receipts, and the reports staff get by email.
    // A printed receipt is as wide as the roll and only as long as its text
    // (receipt printers' drivers often default to a long page), with the
    // logo on top when there is one.
    void receiptPrintsToLength() {
        QTemporaryDir dir;
        MemoryCredentials credentials;
        SelfCheck sc(dir.path(), nullptr, &credentials);
        QStringList header{"Example Public Library", "100 Example Street", "Example City"};
        for (int i = 1; i <= 9; ++i)
            header << QStringLiteral("Open day %1, 9 to 5").arg(i);
        QVERIFY(sc.saveSettings({{"receiptHeader", header.join('\n')}}));
        const auto print = [&](const QString &name) {
            QPrinter printer(QPrinter::HighResolution);
            printer.setOutputFormat(QPrinter::PdfFormat);
            printer.setOutputFileName(dir.filePath(name));
            printer.setPageSize(QPageSize(QSizeF(58, 297), QPageSize::Millimeter, "Roll 58 x 297", QPageSize::ExactMatch));
            return sc.printReceiptOn(printer) ? printer.pageLayout().fullRect(QPageLayout::Millimeter).size() : QSizeF();
        };
        const QSizeF plain = print("plain.pdf");
        QCOMPARE(qRound(plain.width()), 58);
        QVERIFY2(plain.height() > 59 && plain.height() < 150, qPrintable(QString::number(plain.height())));

        // A wide logo with a clear background.
        QImage logo(800, 200, QImage::Format_ARGB32);
        logo.fill(Qt::transparent);
        QPainter painter(&logo);
        painter.fillRect(100, 40, 600, 120, QColor(26, 95, 180));
        painter.end();
        const QString file = dir.filePath("logo.png");
        QVERIFY(logo.save(file));
        QVERIFY(sc.setLogo(QUrl::fromLocalFile(file)));
        const QSizeF withLogo = print("logo.pdf");
        QCOMPARE(qRound(withLogo.width()), 58);
        QVERIFY2(withLogo.height() > plain.height() + 5, qPrintable(QString::number(withLogo.height())));
        if (const QString shots = qEnvironmentVariable("STACKS_TEST_SHOTS"); !shots.isEmpty())
            QFile::copy(dir.filePath("logo.pdf"), QDir(shots).filePath("receipt.pdf"));
        QVERIFY(sc.receiptHtml(QSizeF(100, 25)).startsWith(
            QStringLiteral("<html><body style=\"font-size:9pt\"><p align=\"center\"><img src=\"%1\"").arg(SelfCheck::ReceiptLogo)));

        QVERIFY(sc.saveSettings({{"receiptLogo", false}}));
        QVERIFY(qAbs(print("off.pdf").height() - plain.height()) < 0.5);
    }

    // Kiosk Mode keeps the screen on and the computer awake until it ends.
    void kioskKeepsScreenOn() {
#ifdef Q_OS_WIN
        KioskLock lock;
        constexpr EXECUTION_STATE Awake = ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED;
        lock.engage();
        // Each call returns the state before it: what the lock set.
        QCOMPARE(SetThreadExecutionState(Awake) & Awake, Awake);
        lock.release();
        QCOMPARE(SetThreadExecutionState(ES_CONTINUOUS) & Awake, EXECUTION_STATE(ES_CONTINUOUS));
#else
        QSKIP("Windows only: elsewhere the kiosk leaves the screen to the system.");
#endif
    }

    // Self Check Settings turns the Windows key's shortcuts and Ctrl+Alt+Delete's options off
    // for this Windows user, and restores them. Writing these policies takes
    // an administrator, which the CI's Windows runs as.
    void windowsOptions() {
#ifdef Q_OS_WIN
        const QString sid = KioskLock::windowsUserSid();
        QVERIFY(sid.startsWith("S-1-"));
        if (KioskLock::windowsOptionsOff() != 0)
            QSKIP("This Windows user has some of the policies set already: leaving them alone.");
        // The elevated helper takes nothing but off or restore and a SID.
        QCOMPARE(KioskLock::windowsOptionsHelper("on", sid), int(ERROR_INVALID_PARAMETER));
        QCOMPARE(KioskLock::windowsOptionsHelper("off", sid + "\\..\\x"), int(ERROR_INVALID_PARAMETER));
        QCOMPARE(KioskLock::windowsOptionsOff(), 0);
        const int helped = KioskLock::windowsOptionsHelper("off", sid);
        if (helped == ERROR_ACCESS_DENIED)
            QSKIP("Needs an administrator, as Windows' policies do.");
        QCOMPARE(helped, 0);
        QCOMPARE(KioskLock::windowsOptionsOff(), KioskLock::WindowsOptions);
        QCOMPARE(KioskLock::windowsOptionsHelper("restore", sid), 0);
        QCOMPARE(KioskLock::windowsOptionsOff(), 0);

        // As Self Check Settings does it: an administrator already, so
        // nothing asks.
        QTemporaryDir dir;
        MemoryCredentials credentials;
        SelfCheck sc(dir.path(), nullptr, &credentials);
        QSignalSpy changed(&sc, &SelfCheck::windowsOptionsChanged);
        sc.setWindowsOptionsOff(true);
        QCOMPARE(sc.windowsOptionsOff(), KioskLock::WindowsOptions);
        QVERIFY2(sc.status().contains("are off until you restore them"), qPrintable(sc.status()));
        sc.setWindowsOptionsOff(false);
        QCOMPARE(sc.windowsOptionsOff(), 0);
        QVERIFY2(sc.status().contains("are back"), qPrintable(sc.status()));
        QCOMPARE(changed.size(), 2);
#else
        QTemporaryDir dir;
        MemoryCredentials credentials;
        SelfCheck sc(dir.path(), nullptr, &credentials);
        QCOMPARE(sc.windowsOptionsOff(), -1);
        QCOMPARE(KioskLock::windowsOptionsHelper("off", "S-1-5-18"), 1);
#endif
    }

    // Kiosk Mode's keyboard hook swallows the Windows key, and keeps doing
    // so while the GUI thread is busy for longer than Windows waits for a
    // hook (at most a second): Windows removes a hook that keeps it waiting,
    // which is how Windows+S, Windows+Tab and the rest got through.
    void kioskBlocksWindowsKey() {
#ifdef Q_OS_WIN
        KeyWatcher watcher;
        QVERIFY(watcher.hooked());
        KeyWatcher::clear();
        if (!tapKey(VK_F24))
            QSKIP("Windows takes no keyboard input here.");
        QTest::qWait(500);
        if (!KeyWatcher::seen().contains(VK_F24))
            QSKIP("Windows doesn't pass this session's keys to hooks.");

        KioskLock lock;
        lock.engage();
        KeyWatcher::clear();
        QVERIFY(tapKey(VK_LWIN));
        // Busy, as loading the kiosk or printing can be.
        QThread::msleep(1500);
        QVERIFY(tapKey(VK_RWIN));
        QVERIFY(tapKey(VK_F24));
        QTRY_VERIFY(KeyWatcher::seen().contains(VK_F24));
        QVERIFY2(!KeyWatcher::seen().contains(VK_LWIN), "The Windows key got through");
        QVERIFY2(!KeyWatcher::seen().contains(VK_RWIN), "The Windows key got through after a busy spell");
        lock.release();
#else
        QSKIP("Windows only.");
#endif
    }

    // The kiosk's window takes Windows' edge swipes off while it's full
    // screen: the property Windows reads for that is set and cleared.
    void kioskTakesEdgeSwipesOff() {
#ifdef Q_OS_WIN
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        HWND window = CreateWindowExW(0, L"STATIC", L"STACKS test", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, nullptr,
                                      nullptr, GetModuleHandleW(nullptr), nullptr);
        QVERIFY(window);
        const auto edgeSwipesOff = [window]() -> int {
            IPropertyStore *store = nullptr;
            if (FAILED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(&store))))
                return -1;
            PROPVARIANT value;
            PropVariantInit(&value);
            int off = -1;
            if (SUCCEEDED(store->GetValue(PKEY_EdgeGesture_DisableTouchWhenFullscreen, &value)) && value.vt == VT_BOOL)
                off = value.boolVal == VARIANT_TRUE ? 1 : 0;
            PropVariantClear(&value);
            store->Release();
            return off;
        };
        QVERIFY(KioskLock::setEdgeSwipesOff(quintptr(window), true));
        QCOMPARE(edgeSwipesOff(), 1);
        QVERIFY(KioskLock::setEdgeSwipesOff(quintptr(window), false));
        QCOMPARE(edgeSwipesOff(), 0);
        DestroyWindow(window);
        if (SUCCEEDED(com))
            CoUninitialize();
#else
        QSKIP("Windows only.");
#endif
    }

    void selfCheckEmails() {
        QTemporaryDir dir;
        FakeSip koha;
        stock(koha);
        FakeSmtp mail;
        MemoryCredentials credentials;
        SelfCheck sc(dir.path(), nullptr, &credentials);
        QVariantMap sip = koha.settings();
        sip.insert("password", koha.password);
        QVERIFY(sc.saveSip(sip));
        QVERIFY(sc.setStaffPin("2468"));
        QVariantMap smtp = mail.settings();
        smtp.insert("password", "mail-secret");
        QVERIFY2(sc.saveSmtp(smtp), qPrintable(sc.status()));
        QVERIFY(sc.smtpPasswordSaved());
        QCOMPARE(credentials.secrets.size(), 2);
        QVERIFY(sc.saveSettings({{"emailReceipts", true}, {"printReceipts", false}}));

        sc.setTimeouts(60000, 60000, 60000);
        QVERIFY(sc.start());
        sc.cardEntered("21234000999991");
        sc.pinEntered("4321");
        QTRY_COMPARE(sc.state(), QString("session"));
        sc.itemEntered("BOOK1");
        QTRY_COMPARE(sc.checkedOut(), 1);
        sc.finish();
        QCOMPARE(sc.state(), QString("receipt"));
        sc.receipt("email");
        QTRY_COMPARE(mail.mails.size(), 1);
        QCOMPARE(mail.mails.first().to, QStringList({"avery@example.org"}));
        QVERIFY(FakeSmtp::bodyText(mail.mails.first().data).contains("A Fictional Field Guide"));
        QTRY_VERIFY(sc.message().contains("We emailed"));
        sc.stop();

        // A weekly report, sent once the week is over and the hour has come.
        QVERIFY(!sc.saveSettings({{"reportEmail", true}, {"reportTo", ""}}));
        QVERIFY(!sc.saveSettings({{"reportEmail", true}, {"reportTo", "staff@example"}}));
        QVERIFY(sc.saveSettings({{"reportEmail", true}, {"reportTo", "staff@example.org; head@example.org"},
                                 {"reportFrequency", "weekly"}, {"reportHour", 7}, {"kioskName", "Front desk"}}));
        QCOMPARE(sc.settings().value("reportTo").toString(), QString("staff@example.org, head@example.org"));
        const Qt::DayOfWeek firstDay = QLocale().firstDayOfWeek();
        const QDate weekStart = QDate::currentDate().addDays(-((QDate::currentDate().dayOfWeek() - int(firstDay) + 7) % 7));
        sc.checkReports(QDateTime(weekStart, QTime(6, 0)));
        QTest::qWait(200);
        QCOMPARE(mail.mails.size(), 1);
        sc.checkReports(QDateTime(weekStart, QTime(7, 5)));
        QTRY_COMPARE(mail.mails.size(), 2);
        const auto &report = mail.mails.last();
        QCOMPARE(report.to, QStringList({"staff@example.org", "head@example.org"}));
        QVERIFY(report.data.contains("Subject: Self Check report: Front desk"));
        QTRY_VERIFY(QFile::exists(dir.filePath("selfcheck-reports.json")));
        sc.checkReports(QDateTime(weekStart, QTime(9, 0)));
        QTest::qWait(200);
        QCOMPARE(mail.mails.size(), 2);

        // Now, from Kiosk Stats; and exported for Excel.
        const QString today = QDate::currentDate().toString(Qt::ISODate);
        sc.emailReport(today, today, "hour");
        QTRY_COMPARE(mail.mails.size(), 3);
        QVERIFY(FakeSmtp::bodyText(mail.mails.last().data).contains("Checked out: 1"));
        QVERIFY(sc.exportReport(QUrl::fromLocalFile(dir.filePath("report.csv")), today, today, "day"));
        QFile exported(dir.filePath("report.csv"));
        QVERIFY(exported.open(QIODevice::ReadOnly));
        QVERIFY(exported.readAll().startsWith("\xEF\xBB\xBFKiosk,Period,Start,Patrons,Checked out"));

        // The logo is copied in, and goes when removed.
        QImage logo(40, 10, QImage::Format_ARGB32);
        logo.fill(Qt::darkBlue);
        QVERIFY(logo.save(dir.filePath("source-logo.png")));
        QVERIFY(sc.setLogo(QUrl::fromLocalFile(dir.filePath("source-logo.png"))));
        QVERIFY(QFile::exists(dir.filePath("selfcheck-logo.png")));
        QVERIFY(sc.logo().toLocalFile().endsWith("selfcheck-logo.png"));
        QVERIFY(!sc.setLogo(QUrl::fromLocalFile(dir.filePath("report.csv"))));
        sc.removeLogo();
        QVERIFY(sc.logo().isEmpty());
        QVERIFY(!QFile::exists(dir.filePath("selfcheck-logo.png")));
    }

    // The kiosk in the window: started from the menu, used with the keyboard
    // (as a barcode scanner types) and the simulated reader, and left only
    // with the exit keys and the staff PIN.
    void kioskWindow() {
        QTemporaryDir dir;
        FakeSip koha;
        stock(koha);
        Backend backend(dir.path(), true);
        SelfCheck *sc = backend.selfCheck();
        QVariantMap sip = koha.settings();
        sip.insert("password", koha.password);
        QVERIFY(sc->saveSip(sip));
        QStringList warnings;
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
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Every Self Check settings page opens.
        QObject *editor = window->findChild<QObject *>("selfCheckEditor");
        QVERIFY(editor);
        for (int page = 0; page < 6; ++page) {
            QMetaObject::invokeMethod(window, "openSelfCheckSettings", Q_ARG(QVariant, page));
            QTRY_VERIFY(editor->property("opened").toBool());
            QTRY_VERIFY(findItem(window->contentItem(), "selfCheckPage"));
            QMetaObject::invokeMethod(window, "closeSelfCheckSettings");
            QTRY_VERIFY(!editor->property("opened").toBool());
        }

        // Without a staff PIN, Kiosk Mode says what's missing instead.
        QMetaObject::invokeMethod(window, "startKiosk");
        QObject *notReady = window->findChild<QObject *>("kioskNotReady");
        QVERIFY(notReady);
        QTRY_VERIFY(notReady->property("opened").toBool());
        QVERIFY(notReady->property("text").toString().contains("staff PIN"));
        QMetaObject::invokeMethod(notReady, "close");
        QTRY_VERIFY(!notReady->property("opened").toBool());
        QCOMPARE(backend.page(), QString("home"));

        QVERIFY(sc->setStaffPin("2468"));
        QVERIFY(sc->saveSettings({{"libraryName", "Fictional Public Library"}}));
        QMetaObject::invokeMethod(window, "startKiosk");
        QTRY_COMPARE(backend.page(), QString("selfcheck"));
        QVERIFY(window->property("inKiosk").toBool());
        QQuickItem *kiosk = nullptr;
        QTRY_VERIFY((kiosk = findItem(window->contentItem(), "kiosk")) && kiosk->isVisible());
        QTRY_COMPARE(propertyOf(kiosk, {"kioskLibraryName"}, "text").toString(), QString("Fictional Public Library"));
        QQuickItem *input = findItem(kiosk, "kioskInput");
        QVERIFY(input);
        QTRY_VERIFY(input->hasActiveFocus());

        // Upcoming events; one opens in full, and a card scanned meanwhile
        // still signs in.
        sc->events()->setEvents({QVariantMap{{"title", "Fictional Puppet Show"}, {"day", QDate::currentDate().toString(Qt::ISODate)},
                                             {"start", QDateTime::currentDateTime().toString(Qt::ISODate)},
                                             {"timeText", "4:00 pm – 5:00 pm"}, {"location", "Central Library"},
                                             {"room", "Story Room"}, {"image", ""}, {"summary", "Puppets!"},
                                             {"body", "<p>Puppets, <b>live</b>.</p>"}, {"ages", QStringList{"Families"}}}});
        QQuickItem *event = nullptr;
        QTRY_VERIFY((event = findItem(kiosk, "event")) && event->isVisible());
        QMetaObject::invokeMethod(event, "clicked");
        QObject *popup = kiosk->findChild<QObject *>("eventPopup");
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        QTRY_VERIFY(input->hasActiveFocus());
        typeText(window, "21234000999991");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(sc->state(), QString("pin"));
        QTRY_VERIFY(!popup->property("opened").toBool());
        typeText(window, "4321");
        QTRY_COMPARE(propertyOf(kiosk, {"pinDots"}, "text").toString(), QString("●●●●"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(sc->state(), QString("session"));
        QTRY_VERIFY(propertyOf(kiosk, {"patronGreeting"}, "text").toString().contains("Avery Example"));

        // An item on the simulated reader: checked out, its security turned off.
        backend.simulateItem("BOOK1", "iso");
        QTRY_VERIFY_WITH_TIMEOUT(!sc->items().isEmpty() && sc->items().first().toMap().value("security") == "off", 10000);
        QCOMPARE(sc->items().first().toMap().value("status").toString(), QString("out"));
        // A barcode scanned.
        typeText(window, "BOOK3");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(sc->checkedOut(), 2);

        // The window's own keys do nothing: no Quit, no Help, no closing.
        QTest::keyClick(window, Qt::Key_Q, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_F1);
        QTest::keyClick(window, Qt::Key_F11);
        QMetaObject::invokeMethod(window, "close");
        QTest::qWait(100);
        QVERIFY(window->isVisible());
        QCOMPARE(backend.page(), QString("selfcheck"));
        QVERIFY(!window->findChild<QObject *>("helpDialog") || !window->findChild<QObject *>("helpDialog")->property("opened").toBool());

        QQuickItem *done = findItem(kiosk, "kioskDone");
        QVERIFY(done);
        QTRY_VERIFY(done->isEnabled());
        QMetaObject::invokeMethod(done, "clicked");
        QTRY_COMPARE(sc->state(), QString("receipt"));
        QMetaObject::invokeMethod(findItem(kiosk, "receiptNone"), "clicked");
        QTRY_COMPARE(sc->state(), QString("goodbye"));

        // The screensaver: any touch ends it.
        kiosk->setProperty("saving", true);
        QQuickItem *saver = findItem(kiosk, "screensaver");
        QVERIFY(saver);
        QTRY_VERIFY(saver->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, {}, QPoint(window->width() / 2, window->height() / 2));
        QTRY_VERIFY(!saver->isVisible());
        // Nothing behind the kiosk can be clicked or tabbed to.
        for (const QPoint point : {QPoint(30, 30), QPoint(window->width() / 2, window->height() / 2),
                                   QPoint(200, window->height() / 2), QPoint(window->width() - 30, window->height() - 30)})
            QTest::mouseClick(window, Qt::LeftButton, {}, point);
        for (int i = 0; i < 30; ++i)
            QTest::keyClick(window, Qt::Key_Tab);
        QTest::keyClick(window, Qt::Key_Space);
        QTest::qWait(100);
        QCOMPARE(backend.page(), QString("selfcheck"));
        QVERIFY(input->hasActiveFocus());

        // The exit keys ask for the staff PIN; a wrong one keeps the kiosk.
        QObject *staffExit = kiosk->findChild<QObject *>("staffExit");
        QVERIFY(staffExit);
        QTest::keyClick(window, Qt::Key_F2, Qt::ControlModifier | Qt::AltModifier);
        QTRY_VERIFY(staffExit->property("opened").toBool());
        typeText(window, "1111");
        QTest::keyClick(window, Qt::Key_Return);
        QTest::qWait(50);
        QCOMPARE(backend.page(), QString("selfcheck"));
        typeText(window, "2468");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(backend.page(), QString("home"));
        QTRY_VERIFY(!window->property("inKiosk").toBool());
        QVERIFY(!sc->running());

        // Kiosk Stats shows the visit.
        backend.openPage("kioskstats");
        QQuickItem *stats = nullptr;
        QTRY_VERIFY((stats = findItem(window->contentItem(), "kioskStatsPage")) && stats->isVisible());
        QTRY_COMPARE(propertyOf(stats, {"total-checkouts", "totalValue"}, "text").toString(), QString("2"));
        QMetaObject::invokeMethod(findItem(stats, "group-hour"), "clicked");
        QTRY_COMPARE(stats->property("grouping").toString(), QString("hour"));
        QTRY_VERIFY(propertyOf(window->contentItem(), {"ribbonExportStats"}, "visible").toBool());
        backend.openPage("home");

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }

    // Pictures of the kiosk, Kiosk Stats and the settings, for looking at
    // changes: STACKS_TEST_SHOTS=folder saves them there; otherwise skipped.
    void kioskScreenshots() {
        const QString shots = qEnvironmentVariable("STACKS_TEST_SHOTS");
        if (shots.isEmpty())
            QSKIP("Set STACKS_TEST_SHOTS to a folder to save the pictures.");
        QDir().mkpath(shots);
        QTemporaryDir dir;
        FakeSip koha;
        stock(koha);
        Backend backend(dir.path(), true);
        SelfCheck *sc = backend.selfCheck();
        QVariantMap sip = koha.settings();
        sip.insert("password", koha.password);
        QVERIFY(sc->saveSip(sip));
        QVERIFY(sc->setStaffPin("2468"));
        // A wide logo, as many libraries have.
        QImage logo(900, 220, QImage::Format_ARGB32);
        logo.fill(Qt::transparent);
        {
            QPainter painter(&logo);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setBrush(QColor("#1d6fa5"));
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(QRect(10, 10, 200, 200));
            painter.setPen(QColor("#1d6fa5"));
            QFont font = painter.font();
            font.setPixelSize(96);
            font.setBold(true);
            painter.setFont(font);
            painter.drawText(QRect(240, 0, 660, 220), Qt::AlignVCenter, "Fictional");
        }
        QVERIFY(logo.save(dir.filePath("logo.png")));
        QVERIFY(sc->setLogo(QUrl::fromLocalFile(dir.filePath("logo.png"))));
        QVERIFY(sc->saveSettings({{"libraryName", "Fictional Public Library"}, {"title", "Self Check"}}));
        // Events, with pictures made here.
        QVariantList events;
        const QStringList titles{"Toddler Storytime", "Teen Game Night", "Knitting Circle", "Local History Talk",
                                 "Family Movie Afternoon"};
        const QList<QColor> tints{QColor("#e07a5f"), QColor("#3d405b"), QColor("#81b29a"), QColor("#f2cc8f"), QColor("#5e548e")};
        for (int i = 0; i < titles.size(); ++i) {
            QImage picture(640, 420, QImage::Format_RGB32);
            QPainter painter(&picture);
            QLinearGradient gradient(0, 0, 640, 420);
            gradient.setColorAt(0, tints[i].lighter(130));
            gradient.setColorAt(1, tints[i].darker(140));
            painter.fillRect(picture.rect(), gradient);
            painter.end();
            const QString file = dir.filePath(QStringLiteral("event%1.png").arg(i));
            QVERIFY(picture.save(file));
            const QDate day = QDate::currentDate().addDays(i / 2);
            events.append(QVariantMap{{"title", titles[i]}, {"day", day.toString(Qt::ISODate)},
                                      {"start", QDateTime(day, QTime(10 + i, 0)).toString(Qt::ISODate)},
                                      {"timeText", QStringLiteral("%1:00 – %2:00").arg(10 + i).arg(11 + i)},
                                      {"location", "Central Library"}, {"room", i % 2 ? "Community Room" : "Story Room"},
                                      {"image", i == 3 ? QString() : QUrl::fromLocalFile(file).toString()},
                                      {"summary", "A fictional event for everyone, with songs, stories and a craft to take home. "
                                                  "No registration needed."},
                                      {"body", "<p>A fictional event for everyone, with songs, stories and a craft to take home.</p>"
                                               "<p><b>No registration needed.</b> Ask at the desk for details.</p>"},
                                      {"ages", QStringList{i % 2 ? "Teens" : "Families"}}});
        }
        ReleaseUpdates updates(QUrl("http://127.0.0.1:9/repos/Ampleforth/Koha-STACKS/releases/latest"));
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        // The screen's size: with QT_QPA_PLATFORM=offscreen:configfile=…, any.
        const QSize screen = window->screen()->size();
        window->resize(screen);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto shot = [&](const QString &name) {
            QTest::qWait(700);
            QVERIFY(window->grabWindow().save(shots + u'/' + name + ".png"));
        };
        QMetaObject::invokeMethod(findItem(window->contentItem(), "category-selfcheck"), "clicked");
        shot("01-menu");
        QMetaObject::invokeMethod(window, "startKiosk");
        QTRY_COMPARE(backend.page(), QString("selfcheck"));
        sc->events()->setEvents(events);
        QQuickItem *kiosk = nullptr;
        QTRY_VERIFY((kiosk = findItem(window->contentItem(), "kiosk")) && kiosk->isVisible());
        shot("02-welcome");
        QObject *popup = kiosk->findChild<QObject *>("eventPopup");
        QQuickItem *event = nullptr;
        QTRY_VERIFY((event = findItem(kiosk, "event")) != nullptr);
        QMetaObject::invokeMethod(event, "clicked");
        QTRY_VERIFY(popup->property("opened").toBool());
        shot("03-event");
        QMetaObject::invokeMethod(popup, "close");
        typeText(window, "21234000999991");
        QTest::keyClick(window, Qt::Key_Return);
        typeText(window, "43");
        shot("04-pin");
        typeText(window, "21");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(sc->state(), QString("session"));
        backend.simulateItem("BOOK1", "iso");
        typeText(window, "BOOK2");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(sc->items().size(), 2);
        QTRY_VERIFY(!sc->busy());
        shot("05-session");
        QMetaObject::invokeMethod(findItem(kiosk, "tabAccount"), "clicked");
        QTRY_VERIFY(sc->account().value("loading") == false);
        shot("06-account");
        QMetaObject::invokeMethod(findItem(kiosk, "tabCheckout"), "clicked");
        QMetaObject::invokeMethod(findItem(kiosk, "kioskDone"), "clicked");
        QTRY_COMPARE(sc->state(), QString("receipt"));
        shot("07-receipt");
        QMetaObject::invokeMethod(findItem(kiosk, "receiptNone"), "clicked");
        QTRY_COMPARE(sc->state(), QString("goodbye"));
        shot("08-goodbye");
        kiosk->setProperty("saving", true);
        shot("09-screensaver");
        QTest::keyClick(window, Qt::Key_F2, Qt::ControlModifier | Qt::AltModifier);
        shot("10-staff-exit");
        typeText(window, "2468");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(backend.page(), QString("home"));
        window->resize(screen);
        // A month of visits for Kiosk Stats.
        {
            KioskLog log(sc->logPath());
            const QDate today = QDate::currentDate();
            QRandomGenerator random(7);
            for (int day = 0; day < 28; ++day) {
                const QDate date = today.addDays(-day);
                const int visits = 4 + random.bounded(18);
                for (int v = 0; v < visits; ++v) {
                    const QDateTime at(date, QTime(9 + random.bounded(11), random.bounded(60)));
                    const QString session = QString::number(day * 100 + v);
                    log.append(session, "signedIn", {}, {}, {}, at);
                    for (int n = random.bounded(1, 5); n > 0; --n)
                        log.append(session, "checkedOut", "B", "T", {}, at.addSecs(30));
                    if (random.bounded(6) == 0)
                        log.append(session, "checkoutRefused", "B", "T", "This item is on hold for another patron.", at.addSecs(40));
                    if (random.bounded(4) == 0)
                        log.append(session, "renewed", "B", "T", {}, at.addSecs(50));
                    log.append(session, "receipt", {}, {}, random.bounded(3) ? "printed" : "emailed", at.addSecs(60));
                }
            }
        }
        backend.openPage("kioskstats");
        QQuickItem *stats = nullptr;
        QTRY_VERIFY((stats = findItem(window->contentItem(), "kioskStatsPage")) && stats->isVisible());
        QMetaObject::invokeMethod(stats, "choose", Q_ARG(QVariant, "thisMonth"));
        shot("11-stats");
        QMetaObject::invokeMethod(findItem(stats, "group-hour"), "clicked");
        shot("12-stats-hours");
        backend.openPage("home");
        for (int page = 0; page < 6; ++page) {
            QMetaObject::invokeMethod(window, "openSelfCheckSettings", Q_ARG(QVariant, page));
            shot(QStringLiteral("2%1-settings").arg(page));
        }
    }
};

QTEST_MAIN(SelfCheckTests)
#include "selfcheck_tests.moc"
