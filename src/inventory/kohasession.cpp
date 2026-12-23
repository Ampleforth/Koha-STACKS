#include "kohasession.h"

#include "kohaclient.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QTimer>
#include <utility>

namespace {

constexpr int TimeoutMs = 30000;
constexpr int GapMs = 1100;
// Gaps between the login page and sending it: a Cloudflare rate limit was
// seen to stop the form 1.1 s after the page, but not 2.5 s after.
constexpr int SubmitGaps = 3;
const QString StaffPage = QStringLiteral("/cgi-bin/koha/mainpage.pl");

QString plainText(const QString &html) { return QTextDocumentFragment::fromHtml(html).toPlainText().simplified(); }

QString attribute(const QString &tag, const QString &name) {
    const QRegularExpression pattern(QStringLiteral("\\s%1\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)')").arg(name),
                                     QRegularExpression::CaseInsensitiveOption);
    const auto match = pattern.match(tag);
    const QString value = match.captured(match.capturedStart(1) >= 0 ? 1 : 2);
    return value.contains(u'&') ? plainText(value) : value;
}

// Percent-encoded by hand: QUrlQuery leaves '+' alone, which a form body
// would read as a space.
QByteArray formField(const QString &name, const QString &value) {
    return QUrl::toPercentEncoding(name) + '=' + QUrl::toPercentEncoding(value);
}

} // namespace

KohaSession::KohaSession(QObject *parent)
    : QObject(parent), m_gapMs(qEnvironmentVariableIsSet("STACKS_TEST") ? 0 : GapMs) {
    m_clock.start();
}

KohaSession::~KohaSession() {
    if (QNetworkReply *reply = std::exchange(m_reply, nullptr)) {
        reply->disconnect(this);
        reply->abort();
    }
}

QString KohaSession::userAgent() {
    // An honest, specific user agent: Cloudflare in front of some Koha sites
    // rejects generic library agents.
    return QStringLiteral("STACKS/%1 (Koha inventory)").arg(STACKS_VERSION);
}

int KohaSession::reserve(int gaps) {
    const qint64 now = m_clock.elapsed();
    const qint64 turn = m_lastTurn < 0 ? now : qMax(now, m_lastTurn + qint64(gaps) * m_gapMs);
    m_lastTurn = turn;
    return int(turn - now);
}

void KohaSession::setBaseUrl(const QString &text) {
    const QString url = KohaClient::normalizeBaseUrl(text);
    if (url == m_baseUrl)
        return;
    signOut();
    m_baseUrl = url;
    m_user.clear();
    emit changed();
}

QString KohaSession::state() const {
    if (m_baseUrl.isEmpty())
        return QStringLiteral("none");
    switch (m_state) {
    case State::Working: return QStringLiteral("working");
    case State::Code: return QStringLiteral("code");
    case State::In: return QStringLiteral("in");
    case State::Out: break;
    }
    return QStringLiteral("out");
}

QString KohaSession::host() const { return QUrl(m_baseUrl).host(); }

void KohaSession::setState(State state, const QString &message) {
    const bool before = signedIn();
    m_state = state;
    m_message = message;
    emit changed();
    if (before != signedIn())
        emit signedInChanged();
}

// Drops the cookies and anything still on its way.
void KohaSession::forget() {
    ++m_serial;
    if (QNetworkReply *reply = std::exchange(m_reply, nullptr))
        reply->abort();
    m_sending = false;
    m_network.setCookieJar(new QNetworkCookieJar); // deletes the old one
    m_codeForm.clear();
    m_library.clear();
    m_needsBrowser = false;
}

QNetworkRequest KohaSession::request(const QString &path) const {
    QNetworkRequest request{QUrl(m_baseUrl + path)};
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    request.setTransferTimeout(TimeoutMs);
    // Never followed: a redirect could take the password to another site.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    return request;
}

void KohaSession::send(const QString &step, const std::function<QNetworkReply *()> &start, const Finished &done,
                       int gaps) {
    m_sending = true;
    m_step = step;
    QTimer::singleShot(reserve(gaps), this, [this, start, done, serial = m_serial] {
        if (serial != m_serial)
            return; // given up meanwhile
        QNetworkReply *reply = start();
        m_reply = reply;
        connect(reply, &QNetworkReply::finished, this, [this, reply, done, serial] {
            reply->deleteLater();
            if (m_reply == reply)
                m_reply = nullptr;
            if (serial != m_serial)
                return;
            m_sending = false;
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            note(status, body, reply);
            // Not Koha's own refusals, which are 200 with its login page.
            m_needsBrowser = reply->hasRawHeader("cf-mitigated") || (status >= 300 && status < 400)
                || ((status == 403 || status == 429 || status == 503) && reply->hasRawHeader("cf-ray"));
            done(status, body, reply);
        });
    });
}

void KohaSession::note(int status, const QByteArray &body, QNetworkReply *reply) const {
    QFile file(m_logPath);
    if (m_logPath.isEmpty() || !file.open(QIODevice::Append | QIODevice::Text))
        return;
    static const QRegularExpression title(QStringLiteral("<title>([^<]*)"), QRegularExpression::CaseInsensitiveOption);
    const auto header = [reply](const char *name) { return QString::fromLatin1(reply->rawHeader(name)); };
    const QUrl location = reply->header(QNetworkRequest::LocationHeader).toUrl();
    const LoginPage page = readLoginPage(body);
    QStringList facts{QDateTime::currentDateTime().toString(Qt::ISODate), m_step, QStringLiteral("HTTP %1").arg(status),
                      QStringLiteral("%1 bytes").arg(body.size()), header("content-type")};
    const auto add = [&facts](const QString &name, const QString &value) {
        if (!value.isEmpty())
            facts << name + u'=' + value;
    };
    if (reply->error() != QNetworkReply::NoError)
        add(QStringLiteral("error"), QString::number(reply->error()));
    add(QStringLiteral("server"), header("server"));
    add(QStringLiteral("cf-ray"), header("cf-ray"));
    add(QStringLiteral("cf-mitigated"), header("cf-mitigated"));
    add(QStringLiteral("location"), location.toString(QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::RemoveUserInfo));
    add(QStringLiteral("title"), plainText(title.match(QString::fromUtf8(body)).captured(1)));
    add(QStringLiteral("login page"), page.shown ? QStringLiteral("yes") : QString());
    add(QStringLiteral("says"), page.error);
    add(QStringLiteral("api says"), QJsonDocument::fromJson(body).object().value("error").toString());
    file.write(facts.join(QStringLiteral(" | ")).toUtf8() + '\n');
}

QString KohaSession::describe(int status, const QByteArray &body, QNetworkReply *reply) const {
    // Cloudflare's own page, rather than Koha's answer passed on by it. The
    // Ray ID finds the block, and the rule behind it, in Cloudflare's log.
    if (reply->hasRawHeader("cf-mitigated") || (status >= 400 && reply->hasRawHeader("cf-ray")
            && (body.contains("cf-error-details") || body.contains("cf-wrapper") || body.startsWith("error code: 1"))))
        return tr("Cloudflare, the firewall in front of Koha, blocked STACKS while %1 (HTTP %2, Ray ID %3). Sign in on "
                  "Koha's own page instead.")
            .arg(m_step).arg(status).arg(QString::fromLatin1(reply->rawHeader("cf-ray")));
    if (status == 0)
        return tr("Couldn't reach Koha at %1: %2").arg(host(), reply->errorString());
    if (status >= 300 && status < 400)
        return tr("Koha at %1 sent the sign-in to another page, as single sign-on does. Sign in on Koha's own page "
                  "instead, or check the Koha address in Settings → Koha.").arg(host());
    if (status == 404)
        return tr("Koha's sign-in page wasn't found at %1. Enter the address of Koha's staff interface.").arg(host());
    // Koha's own words, when it's Koha that refused.
    if (const QString words = QJsonDocument::fromJson(body).object().value("error").toString(); !words.isEmpty())
        return tr("Koha refused while %1 (HTTP %2): %3").arg(m_step).arg(status).arg(words);
    if (status == 403 || status == 429 || status == 503)
        return tr("Koha's site refused STACKS while %1 (HTTP %2), without saying why.").arg(m_step).arg(status);
    return tr("Koha answered the sign-in with HTTP %1.").arg(status);
}

KohaSession::LoginPage KohaSession::readLoginPage(const QByteArray &html) {
    static const auto flags = QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption;
    static const QRegularExpression form(QStringLiteral("<form\\b[^>]*\\bid=\"loginform\"[^>]*>(.*?)</form>"), flags);
    static const QRegularExpression input(QStringLiteral("<input\\b[^>]*>"), flags);
    static const QRegularExpression error(QStringLiteral("<div\\b[^>]*\\bid=\"login_error\"[^>]*>(.*?)</div"), flags);
    static const QRegularExpression errorLabel(QStringLiteral("<strong>.*?</strong>"), flags);
    LoginPage page;
    const QString text = QString::fromUtf8(html);
    page.asksSetup = text.contains(QStringLiteral("id=\"registration-form\""));
    const auto match = form.match(text);
    page.shown = match.hasMatch() || page.asksSetup || text.contains(QStringLiteral("id=\"main_auth\""));
    if (!page.shown)
        return page;
    for (auto it = input.globalMatch(match.captured(1)); it.hasNext();) {
        const QString tag = it.next().captured();
        const QString name = attribute(tag, QStringLiteral("name"));
        const QString type = attribute(tag, QStringLiteral("type")).toLower();
        if (name.isEmpty())
            continue;
        if (type == u"hidden")
            page.hidden.addQueryItem(name, attribute(tag, QStringLiteral("value")));
        else if (type == u"password")
            page.passwordField = name; // login_password, or password before Koha 24.05
        else if (name == u"login_userid" || name == u"userid")
            page.userField = name;
        else if (name == u"otp_token")
            page.asksCode = true;
    }
    QStringList errors;
    for (auto it = error.globalMatch(text); it.hasNext();) {
        const QString words = plainText(it.next().captured(1).remove(errorLabel));
        if (!words.isEmpty() && !errors.contains(words))
            errors.append(words);
    }
    page.error = errors.join(u' ');
    return page;
}

QString KohaSession::loginPage() const { return m_baseUrl.isEmpty() ? QString() : m_baseUrl + StaffPage; }

void KohaSession::adopt(const QByteArray &cookie, const QString &user, const QString &library) {
    if (m_state == State::Working || m_baseUrl.isEmpty())
        return;
    forget();
    if (!m_logPath.isEmpty())
        QFile::remove(m_logPath);
    m_network.cookieJar()->setCookiesFromUrl({QNetworkCookie("CGISESSID", cookie)}, QUrl(m_baseUrl + u'/'));
    m_user = user;
    m_library = library;
    setState(State::Working);
    verify();
}

void KohaSession::signIn(const QString &user, const QString &password) {
    if (m_state == State::Working)
        return;
    if (m_baseUrl.isEmpty())
        return setState(State::Out, tr("Enter Koha's address in Settings → Koha first."));
    if (user.trimmed().isEmpty() || password.isEmpty())
        return fail(tr("Enter your Koha username and password."));
    forget();
    if (!m_logPath.isEmpty())
        QFile::remove(m_logPath); // only the last sign-in is kept
    m_user = user.trimmed();
    setState(State::Working);
    // The page first: since Koha 24.05 its form carries a token that the
    // sign-in must repeat.
    send(tr("opening the sign-in page"), [this] { return m_network.get(request(StaffPage)); }, [this, password](int status, const QByteArray &body, QNetworkReply *reply) {
        if (status != 200)
            return fail(describe(status, body, reply));
        const LoginPage page = readLoginPage(body);
        if (page.userField.isEmpty() || page.passwordField.isEmpty())
            return fail(tr("%1 didn't show Koha's username and password form. Check that it's the address of Koha's "
                           "staff interface. A firewall such as Cloudflare may also be blocking this computer.").arg(host()));
        postForm(page.hidden, {{page.userField, m_user}, {page.passwordField, password}});
    });
}

void KohaSession::submitCode(const QString &code) {
    if (m_state != State::Code || code.trimmed().isEmpty())
        return;
    setState(State::Working);
    postForm(m_codeForm, {{QStringLiteral("otp_token"), code.simplified().remove(u' ')}});
}

void KohaSession::emailCode() {
    if (m_state != State::Code || m_sending)
        return;
    QNetworkRequest post = request(QStringLiteral("/api/v1/auth/otp/token_delivery"));
    post.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    send(tr("asking for the code"), [this, post] { return m_network.post(post, QByteArray()); }, [this](int status, const QByteArray &, QNetworkReply *) {
        setState(State::Code, status == 200 ? tr("Koha emailed you the code.")
                                            : tr("Koha couldn't email the code (HTTP %1).").arg(status));
    });
}

// Sent once and never retried: Koha locks accounts after too many tries.
void KohaSession::postForm(const QUrlQuery &hidden, const QList<QPair<QString, QString>> &fields) {
    QList<QByteArray> body;
    for (const auto &[name, value] : hidden.queryItems(QUrl::FullyDecoded))
        body.append(formField(name, value));
    for (const auto &[name, value] : fields)
        body.append(formField(name, value));
    QNetworkRequest post = request(StaffPage);
    post.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    send(tr("sending the sign-in"), [this, post, data = body.join('&')] { return m_network.post(post, data); },
         [this](int status, const QByteArray &reply, QNetworkReply *network) { answered(status, reply, network); },
         SubmitGaps);
}

void KohaSession::answered(int status, const QByteArray &body, QNetworkReply *reply) {
    if (status != 200)
        return fail(describe(status, body, reply));
    const LoginPage page = readLoginPage(body);
    if (page.asksCode) {
        m_codeForm = page.hidden;
        return setState(State::Code, page.error);
    }
    if (page.asksSetup)
        return fail(tr("Koha wants you to set up two-factor authentication. Sign in to Koha in your browser once to do "
                       "that, then sign in here."));
    if (page.shown)
        return fail(page.error.isEmpty() ? tr("Koha didn't accept the sign-in.")
                                         : tr("Koha didn't accept the sign-in: %1").arg(page.error));
    // Koha's own name for them (they may have typed their card number), and
    // the library they're at.
    static const QRegularExpression name(QStringLiteral("class=\"loggedinusername[^>]*>([^<]*)<"));
    static const QRegularExpression library(QStringLiteral("class=\"logged-in-branch-name\"[^>]*>([^<]*)<"));
    const QString text = QString::fromUtf8(body);
    if (const QString found = plainText(name.match(text).captured(1)); !found.isEmpty())
        m_user = found;
    m_library = plainText(library.match(text).captured(1));
    verify();
}

// Signed in means the REST API takes the cookie, not just that the login page
// went away.
void KohaSession::verify() {
    QNetworkRequest get = request(QStringLiteral("/api/v1/libraries?_per_page=1"));
    get.setRawHeader("Accept", "application/json");
    send(tr("checking the session"), [this, get] { return m_network.get(get); }, [this](int status, const QByteArray &body, QNetworkReply *reply) {
        if (status == 200 && QJsonDocument::fromJson(body).isArray())
            return setState(State::In);
        if (status == 401)
            return fail(tr("Koha took the username and password, but its REST API didn't accept the session (HTTP 401)."));
        fail(status == 200 ? tr("Koha took the username and password, but %1 answered with a web page instead of its REST API.").arg(host())
                           : describe(status, body, reply));
    });
}

void KohaSession::cancelSignIn() {
    if (m_state == State::Working || m_state == State::Code)
        fail({});
}

void KohaSession::signOut() {
    if (m_state == State::In) {
        // Koha ends the session too. The answer doesn't matter, and its new
        // anonymous cookie isn't kept.
        QNetworkRequest logout = request(StaffPage + QStringLiteral("?logout.x=1"));
        logout.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        QNetworkReply *reply = m_network.get(logout);
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    }
    forget();
    m_user.clear();
    setState(State::Out);
}

void KohaSession::expire(int serial) {
    if (serial != m_serial || m_state != State::In)
        return;
    fail(tr("Your Koha session ended. Sign in again to carry on."));
}
