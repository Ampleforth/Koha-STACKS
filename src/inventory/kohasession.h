#pragma once

#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrlQuery>
#include <functional>

class QNetworkReply;

// One librarian signed in to Koha with their own staff account, as in a
// browser: STACKS fills in the staff interface's login page and keeps the
// session cookie Koha answers with (CGISESSID), which its REST API accepts
// too. Every module shares this session, so each request has the librarian's
// own permissions, and changes are made in their name.
//
// The password is only used for the sign-in request, and the cookie is only
// in memory: neither is ever saved, so STACKS starts signed out.
class KohaSession : public QObject {
    Q_OBJECT
    // "none" (no Koha address yet), "out", "working" (signing in), "code"
    // (waiting for the two-factor code) or "in"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed)
    // Who is signed in, or was until Koha ended the session, and the library
    // Koha has them at.
    Q_PROPERTY(QString user READ user NOTIFY changed)
    Q_PROPERTY(QString library READ library NOTIFY changed)
    // Koha's host name, so the sign-in form says where the password goes.
    Q_PROPERTY(QString host READ host NOTIFY changed)
    // Why the last sign-in failed or the session ended.
    Q_PROPERTY(QString message READ message NOTIFY changed)
    // The last sign-in was stopped by a firewall in front of Koha, or needs
    // single sign-on: Koha's own page in a browser is the way in.
    Q_PROPERTY(bool needsBrowser READ needsBrowser NOTIFY changed)
    Q_PROPERTY(QString loginPage READ loginPage NOTIFY changed)

public:
    explicit KohaSession(QObject *parent = nullptr);
    ~KohaSession() override;

    // The staff interface's address; another one ends the session.
    void setBaseUrl(const QString &text);
    QString baseUrl() const { return m_baseUrl; }

    QString state() const;
    bool signedIn() const { return m_state == State::In; }
    QString user() const { return m_user; }
    QString library() const { return m_library; }
    QString host() const;
    QString message() const { return m_message; }

    bool needsBrowser() const { return m_needsBrowser; }
    QString loginPage() const;

    // Takes over a session signed in to in the browser.
    void adopt(const QByteArray &cookie, const QString &user, const QString &library);
    Q_INVOKABLE void signIn(const QString &user, const QString &password);
    Q_INVOKABLE void submitCode(const QString &code);
    // Has Koha email the two-factor code.
    Q_INVOKABLE void emailCode();
    Q_INVOKABLE void cancelSignIn();
    Q_INVOKABLE void signOut();

    // For the modules' requests: this sends the session's cookie.
    QNetworkAccessManager *network() { return &m_network; }
    static QString userAgent();
    // How long the next request must wait, so that everything STACKS asks
    // Koha, from any module, is at least the gap apart: Cloudflare in front of
    // some Koha sites blocks quick requests. Each call takes the next turn,
    // this many gaps after the one before.
    int reserve(int gaps = 1);
    void setGap(int ms) { m_gapMs = ms; }
    // Where the last sign-in's answers are noted, to find out why one failed:
    // each step's status and headers, never the username, password or cookies.
    void setLogPath(const QString &path) { m_logPath = path; }
    // Which sign-in a request was made with. Koha answering it with HTTP 401
    // ends that session, but not one started since.
    int serial() const { return m_serial; }
    void expire(int serial);

signals:
    void changed();
    // Signed in, or no longer.
    void signedInChanged();

private:
    enum class State { Out, Working, Code, In };
    // Koha's login page, as much of it as signing in needs.
    struct LoginPage {
        bool shown = false;     // it's the login page, in any of its forms
        QUrlQuery hidden;       // what the form sends along (the CSRF token)
        QString userField;      // empty when it doesn't ask for a password
        QString passwordField;
        bool asksCode = false;  // two-factor code
        bool asksSetup = false; // two-factor authentication must be set up first
        QString error;          // Koha's own words
    };
    using Finished = std::function<void(int status, const QByteArray &body, QNetworkReply *reply)>;

    static LoginPage readLoginPage(const QByteArray &html);
    QNetworkRequest request(const QString &path) const;
    // Starts the request on its turn. The step is for the message if a
    // firewall blocks it.
    void send(const QString &step, const std::function<QNetworkReply *()> &start, const Finished &done,
              int gaps = 1);
    void postForm(const QUrlQuery &hidden, const QList<QPair<QString, QString>> &fields);
    void answered(int status, const QByteArray &body, QNetworkReply *reply);
    void verify();
    void note(int status, const QByteArray &body, QNetworkReply *reply) const;
    void forget();
    void setState(State state, const QString &message = {});
    void fail(const QString &message) {
        const bool browser = m_needsBrowser;
        forget();
        m_needsBrowser = browser;
        setState(State::Out, message);
    }
    QString describe(int status, const QByteArray &body, QNetworkReply *reply) const;

    QNetworkAccessManager m_network;
    QString m_baseUrl;
    State m_state = State::Out;
    QString m_user;
    QString m_library;
    QString m_message;
    QUrlQuery m_codeForm;
    QNetworkReply *m_reply = nullptr;
    bool m_sending = false; // waiting for its turn, or for the answer
    QString m_step;
    QString m_logPath;
    bool m_needsBrowser = false;
    int m_serial = 0;
    int m_gapMs;
    QElapsedTimer m_clock;
    qint64 m_lastTurn = -1; // none yet
};
