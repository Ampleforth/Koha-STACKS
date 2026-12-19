#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QObject>
#include <QSslSocket>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

// Sends one plain-text email, to one or more recipients, through an SMTP
// server, then deletes itself.
// Settings: host, port, security ("starttls", "tls" for SMTPS, or "none"),
// username (empty: no login), from and fromName. The password is given
// apart. Logs in with AUTH PLAIN, or AUTH LOGIN when that's all the server
// offers, and only over an encrypted connection unless security is "none".
class SmtpClient : public QObject {
    Q_OBJECT

public:
    SmtpClient(const QVariantMap &settings, const QString &password, const QStringList &to, const QString &subject,
               const QString &body, QObject *parent = nullptr);
    ~SmtpClient() override;
    void start();
    // Tests: how long each step may take.
    void setTimeout(int ms) { m_timeoutMs = ms; }

    // The whole message as sent after DATA, dot-stuffed and ending with the
    // lone dot (exposed for the tests).
    static QByteArray message(const QVariantMap &settings, const QStringList &to, const QString &subject,
                              const QString &body, const QDateTime &date);
    // An address someone could send to: one @, no spaces, quotes, angle
    // brackets or line breaks.
    static bool validAddress(const QString &address);

signals:
    // Empty when the message was accepted.
    void finished(const QString &error);

private:
    enum class Step { Greeting, Ehlo, StartTls, EhloAgain, AuthPlain, AuthLogin, AuthUser, AuthPassword, MailFrom,
                      RcptTo, Data, Body, Quit };
    void receive();
    void reply(int code, const QList<QByteArray> &lines);
    void send(const QByteArray &line, Step step);
    void afterEhlo(const QList<QByteArray> &lines);
    void authenticate();
    void finish(const QString &error);

    QVariantMap m_settings;
    QString m_password;
    QStringList m_to;
    qsizetype m_recipient = 0; // the RCPT TO being answered
    QString m_subject;
    QString m_body;
    QSslSocket m_socket;
    QTimer m_timer;
    QByteArray m_buffer;
    QList<QByteArray> m_lines;
    QList<QByteArray> m_capabilities;
    Step m_step = Step::Greeting;
    int m_timeoutMs = 30000;
    bool m_done = false;
};
