#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSslSocket>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <functional>

// A SIP2 session with Koha for Self Check. It logs in once (93) and keeps the
// connection, sends one request at a time, and connects and logs in again
// when Koha has closed it. Each request is answered through its callback
// with the response's fields, or an error.
class SipClient : public QObject {
    Q_OBJECT

public:
    struct Response {
        QByteArray code;  // "64", "12" and so on; empty on error
        QByteArray fixed; // the fixed-length part after the code
        // The variable fields in order, as two-letter id and value; some
        // (AU, AS, AV) repeat.
        QList<QPair<QString, QString>> fields;
        QString error; // why there is no answer

        bool ok() const { return error.isEmpty(); }
        QString value(const QString &id) const;
        QStringList values(const QString &id) const;
        // One character of the fixed part, or a space.
        char flag(int index) const { return index < fixed.size() ? fixed.at(index) : ' '; }
    };
    using Callback = std::function<void(const Response &)>;

    explicit SipClient(QObject *parent = nullptr);
    ~SipClient() override;

    // host, port, tls, checksum, institution, username and location (CP, the
    // branch Koha checks out at); the password is given apart.
    void configure(const QVariantMap &settings, const QString &password);
    bool configured() const;
    // Drops the connection; requests waiting are answered with an error.
    void close();
    // Tests: how long a request waits for its answer.
    void setTimeout(int ms) { m_timeoutMs = ms; }

    // Logs in, or confirms the session still works.
    void login(Callback callback);
    // 63: the patron's details, with one list when `summary` is 0 to 5
    // (holds ready AS, overdue AT, charged AU, fines AV, recalls BU,
    // unavailable holds CD).
    void patronInformation(const QString &patron, const QString &pin, int summary, Callback callback);
    void checkout(const QString &patron, const QString &pin, const QString &item, Callback callback);
    void renew(const QString &patron, const QString &pin, const QString &item, Callback callback);
    void itemInformation(const QString &item, Callback callback);
    void endSession(const QString &patron, const QString &pin, Callback callback);

    // The SIP date format, as in requests.
    static QByteArray timestamp();
    // Parses one message without its terminator (exposed for the tests).
    static Response parse(const QByteArray &message);
    static QByteArray checksum(const QByteArray &message);
    // Values may not contain the field separator or line breaks.
    static bool safeValue(const QString &value);

private:
    struct Pending {
        QByteArray message; // without sequence number and checksum
        QByteArray expect;  // the response code
        Callback callback;
        bool retry = false; // may be sent again on a new connection
    };
    void enqueue(const QByteArray &message, const QByteArray &expect, Callback callback, bool retry);
    void next();
    void connectSocket();
    void transmit(const QByteArray &message);
    void receive();
    void handle(const QByteArray &message);
    void fail(const QString &error);
    void dropped(const QString &error);
    QByteArray field(const char *id, const QString &value) const;

    QVariantMap m_settings;
    QString m_password;
    QSslSocket m_socket;
    QTimer m_timer;
    QByteArray m_buffer;
    QList<Pending> m_queue;
    bool m_live = false;     // a connection was started and hasn't dropped yet
    bool m_busy = false;     // the head of the queue was sent
    bool m_loggedIn = false;
    bool m_loggingIn = false;
    int m_sequence = 0;
    int m_timeoutMs = 15000;
};
