#include "selfcheck.h"

#include "credentials.h"
#include "smtpclient.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QImageReader>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPasswordDigestor>
#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QPrinter>
#include <QPrinterInfo>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSysInfo>
#include <QTextDocument>
#include <QUrl>
#include <algorithm>

namespace {

const QString SipService = QStringLiteral("SelfCheckSIP");
const QString SmtpService = QStringLiteral("SMTP");
constexpr int PinRounds = 100000;
constexpr int MaxLoanLookups = 200;

// The credential store's name for a password: a hash of where it's sent, so
// a saved one only ever goes there.
QString accountKey(const QVariantMap &settings, std::initializer_list<const char *> keys) {
    QVariantList parts;
    for (const char *key : keys)
        parts.append(settings.value(key));
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(parts).toJson(QJsonDocument::Compact),
                                                       QCryptographicHash::Sha256).toHex());
}

// A receipt's count, for patrons: "1 item", not "1 item(s)" (STACKS has no
// translations to choose the form).
QString checkedOutLine(int count) {
    return count == 1 ? SelfCheck::tr("Checked out: 1 item") : SelfCheck::tr("Checked out: %1 items").arg(count);
}

// How long the reader has to turn an item's security off.
constexpr int SecurityTimeoutMs = 15000;
// Tries at an item's security while it's on the pad, and the wait between them.
constexpr int SecurityTries = 3;
constexpr int SecurityRetryMs = 500;

QString sipAccount(const QVariantMap &sip) { return accountKey(sip, {"host", "port", "institution", "username", "tls"}); }

QString smtpAccount(const QVariantMap &smtp) { return accountKey(smtp, {"host", "port", "security", "username"}); }

QByteArray pinHash(const QString &pin, const QByteArray &salt) {
    return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, pin.toUtf8(), salt, PinRounds, 32);
}

bool safeText(const QString &value) { return SipClient::safeValue(value); }

int count(const SipClient::Response &response, int offset) {
    return response.fixed.mid(offset, 4).trimmed().toInt();
}

QString moneyText(const QString &amount, const QString &currency) {
    bool ok = false;
    const double value = QString(amount).remove(u',').trimmed().toDouble(&ok);
    if (!ok)
        return amount.trimmed();
    const QLocale locale;
    if (currency.isEmpty() || currency.compare(locale.currencySymbol(QLocale::CurrencyIsoCode), Qt::CaseInsensitive) == 0)
        return locale.toCurrencyString(value);
    return locale.toString(value, 'f', 2) + u' ' + currency;
}

} // namespace

SelfCheck::SelfCheck(const QString &dataFolder, QObject *parent, CredentialStore *credentials)
    : QObject(parent), m_dataFolder(dataFolder), m_credentials(credentials ? *credentials : systemCredentials()),
      m_settings(defaultSettings()), m_events(QDir(dataFolder).filePath("events-cache.xml")),
      m_log(QDir(dataFolder).filePath("selfcheck-log.csv")) {
    QFile file(QDir(m_dataFolder).filePath("selfcheck.json"));
    if (file.open(QIODevice::ReadOnly)) {
        const QVariantMap saved = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
        for (auto it = saved.begin(); it != saved.end(); ++it)
            if (m_settings.contains(it.key()))
                m_settings.insert(it.key(), it.value());
    }
    m_sipPasswordSaved = m_settings.value("sip").toMap().value("passwordSaved").toBool();
    m_smtpPasswordSaved = m_settings.value("smtp").toMap().value("passwordSaved").toBool();
    // Left by STACKS 1.2.1 and before, which tried to set Windows' policies
    // only while the kiosk ran (Self Check Settings sets them now).
    QFile::remove(QDir(m_dataFolder).filePath("kiosk-policies.json"));
    connect(&m_lock, &KioskLock::activity, this, &SelfCheck::activity);

    m_idle.setSingleShot(true);
    connect(&m_idle, &QTimer::timeout, this, [this] {
        if (m_state != u"pin" && m_state != u"session" && m_state != u"receipt")
            return;
        if (busy())
            return restartIdle();
        setWarning(true);
        m_warningTimer.start(m_warningMs);
    });
    m_warningTimer.setSingleShot(true);
    connect(&m_warningTimer, &QTimer::timeout, this, [this] {
        setWarning(false);
        if (m_state == u"pin" || m_state == u"signingIn") {
            cancel();
        } else if (m_state == u"session" || m_state == u"receipt") {
            if (busy())
                return restartIdle();
            // Walked away: no receipt, which could be left for the next patron.
            endSession(true);
        }
    });
    // Report emails go out while STACKS is open, kiosk or not; one missed
    // while it was closed goes once it opens again.
    connect(&m_reportTimer, &QTimer::timeout, this, [this] { checkReports(); });
    m_reportTimer.start(10 * 60 * 1000);
    QTimer::singleShot(30 * 1000, this, [this] { checkReports(); });
    m_goodbye.setSingleShot(true);
    connect(&m_goodbye, &QTimer::timeout, this, [this] {
        clearSession();
        setState(QStringLiteral("welcome"));
    });
}

SelfCheck::~SelfCheck() { m_lock.release(); }

QVariantMap SelfCheck::defaultSettings() {
    return {
        // The kiosk
        {"libraryName", QString()},
        {"logoFile", QString()},      // in the data folder; see setLogo
        {"logoVersion", 0},
        {"title", QObject::tr("Self Check")},
        {"welcome", QObject::tr("Scan your library card to begin")},
        {"requirePin", true},
        {"sessionTimeout", 60},       // seconds without a touch before "Still there?"
        {"exitKeys", QStringLiteral("Ctrl+Alt+F2")},
        // Receipts
        {"printReceipts", true},
        {"printer", QString()},       // empty: the default printer
        {"receiptLogo", true},        // the kiosk's logo at the top of printed receipts
        {"emailReceipts", false},
        {"receiptHeader", QString()},
        {"receiptFooter", QObject::tr("Thank you for visiting the library.")},
        {"emailSubject", QObject::tr("Your library receipt")},
        // Events and the screensaver
        {"eventsUrl", QString()},
        {"eventsLocations", QString()},
        {"eventsDays", 14},
        {"eventsRefresh", 60},        // minutes
        {"screensaverMinutes", 3},    // 0: no screensaver
        {"slideSource", QStringLiteral("events")}, // or "folder"
        {"slideFolder", QString()},
        {"slideSeconds", 8},
        // SIP2, mail and the staff PIN, saved on their own
        {"sip", QVariantMap{{"host", QString()}, {"port", 6001}, {"tls", true}, {"checksum", false},
                            {"institution", QString()}, {"username", QString()}, {"location", QString()},
                            {"passwordSaved", false}}},
        {"smtp", QVariantMap{{"host", QString()}, {"port", 587}, {"security", QStringLiteral("starttls")},
                             {"username", QString()}, {"from", QString()}, {"fromName", QString()},
                             {"passwordSaved", false}}},
        {"staffPin", QVariantMap()},
        // Reports
        {"kioskName", QString()},     // empty: the computer's name
        {"reportEmail", false},
        {"reportTo", QString()},      // addresses, separated by commas
        {"reportFrequency", QStringLiteral("weekly")}, // daily, weekly or monthly
        {"reportHour", 7},
    };
}

QVariantMap SelfCheck::settings() const {
    QVariantMap settings = m_settings;
    settings.remove("staffPin");
    return settings;
}

bool SelfCheck::staffPinSet() const { return !m_settings.value("staffPin").toMap().value("hash").toString().isEmpty(); }

void SelfCheck::setStatus(const QString &status, bool testing) {
    m_status = status;
    m_testing = testing;
    emit statusChanged();
}

bool SelfCheck::writeSettings(const QVariantMap &settings) {
    if (!QDir().mkpath(m_dataFolder)) {
        setStatus(tr("Couldn't create %1.").arg(QDir::toNativeSeparators(m_dataFolder)));
        return false;
    }
    QSaveFile file(QDir(m_dataFolder).filePath("selfcheck.json"));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(QJsonObject::fromVariantMap(settings)).toJson()) < 0 || !file.commit()) {
        setStatus(tr("Couldn't save the Self Check settings."));
        return false;
    }
    m_settings = settings;
    emit settingsChanged();
    return true;
}

bool SelfCheck::saveSettings(const QVariantMap &changes) {
    QVariantMap next = m_settings;
    const QVariantMap defaults = defaultSettings();
    for (auto it = changes.begin(); it != changes.end(); ++it) {
        if (!defaults.contains(it.key()) || it.key() == u"sip" || it.key() == u"smtp" || it.key() == u"staffPin"
            || it.key() == u"logoFile" || it.key() == u"logoVersion")
            continue;
        next.insert(it.key(), it.value());
    }
    const auto number = [&](const char *key, int low, int high) {
        bool ok = false;
        const int value = next.value(key).toInt(&ok);
        if (!ok || value < low || value > high)
            return false;
        next.insert(key, value);
        return true;
    };
    if (!number("sessionTimeout", 20, 900)) {
        setStatus(tr("The session timeout must be 20 to 900 seconds."));
        return false;
    }
    if (!number("screensaverMinutes", 0, 240)) {
        setStatus(tr("The screensaver wait must be 0 to 240 minutes."));
        return false;
    }
    if (!number("slideSeconds", 3, 120)) {
        setStatus(tr("Each slide must show for 3 to 120 seconds."));
        return false;
    }
    if (!number("eventsDays", 1, 90) || !number("eventsRefresh", 10, 1440)) {
        setStatus(tr("Show events 1 to 90 days ahead, and refresh them every 10 to 1440 minutes."));
        return false;
    }
    const QKeySequence keys = QKeySequence::fromString(next.value("exitKeys").toString(), QKeySequence::PortableText);
    const auto modifiers = keys.isEmpty() ? Qt::KeyboardModifiers() : keys[0].keyboardModifiers();
    const int modifierCount = int(bool(modifiers & Qt::ControlModifier)) + int(bool(modifiers & Qt::AltModifier))
        + int(bool(modifiers & Qt::ShiftModifier)) + int(bool(modifiers & Qt::MetaModifier));
    if (keys.count() != 1 || modifierCount < 2 || (modifiers & Qt::MetaModifier)) {
        setStatus(tr("The exit keys must be one key with at least two of Ctrl, Alt and Shift, such as Ctrl+Alt+F2."));
        return false;
    }
    next.insert("exitKeys", keys.toString(QKeySequence::PortableText));
    const QString url = next.value("eventsUrl").toString().trimmed();
    if (!url.isEmpty()) {
        const QUrl parsed(url);
        if (!parsed.isValid() || (parsed.scheme() != u"https" && parsed.scheme() != u"http") || parsed.host().isEmpty()) {
            setStatus(tr("The events feed address must start with https:// (or http://)."));
            return false;
        }
    }
    next.insert("eventsUrl", url);
    const QString source = next.value("slideSource").toString();
    if (source != u"events" && source != u"folder") {
        setStatus(tr("Choose events or a folder of pictures for the screensaver."));
        return false;
    }
    if (source == u"folder" && !QDir(next.value("slideFolder").toString()).exists()) {
        setStatus(tr("Choose a folder of pictures for the screensaver."));
        return false;
    }
    const QString frequency = next.value("reportFrequency").toString();
    if (frequency != u"daily" && frequency != u"weekly" && frequency != u"monthly") {
        setStatus(tr("Send reports daily, weekly or monthly."));
        return false;
    }
    if (!number("reportHour", 0, 23)) {
        setStatus(tr("Choose the hour reports are sent, 0 to 23."));
        return false;
    }
    QStringList recipients;
    for (const QString &address : next.value("reportTo").toString().split(QRegularExpression(QStringLiteral("[,;\\s]+")),
                                                                           Qt::SkipEmptyParts)) {
        if (!SmtpClient::validAddress(address)) {
            setStatus(tr("%1 isn't an email address.").arg(address));
            return false;
        }
        recipients.append(address);
    }
    next.insert("reportTo", recipients.join(QStringLiteral(", ")));
    next.insert("reportEmail", next.value("reportEmail").toBool());
    if (next.value("reportEmail").toBool() && recipients.isEmpty()) {
        setStatus(tr("Enter who gets the report emails."));
        return false;
    }
    next.insert("kioskName", next.value("kioskName").toString().simplified());
    next.insert("libraryName", next.value("libraryName").toString().simplified());
    for (const char *key : {"title", "welcome", "receiptHeader", "receiptFooter", "emailSubject", "eventsLocations",
                            "kioskName", "libraryName"}) {
        if (next.value(key).toString().size() > 2000) {
            setStatus(tr("A text is too long: keep it under 2000 characters."));
            return false;
        }
    }
    if (next.value("emailSubject").toString().contains(u'\n') || next.value("kioskName").toString().size() > 100) {
        setStatus(tr("The email subject must be one line, and the kiosk name at most 100 characters."));
        return false;
    }
    for (const char *key : {"requirePin", "printReceipts", "receiptLogo", "emailReceipts"})
        next.insert(key, next.value(key).toBool());
    if (!writeSettings(next))
        return false;
    if (m_running) {
        configureFeed();
        refreshSlides();
        m_lock.setExitKeys(QKeySequence::fromString(m_settings.value("exitKeys").toString(), QKeySequence::PortableText));
    }
    setStatus(tr("Self Check settings saved."));
    return true;
}

bool SelfCheck::readSecret(const QString &service, const QString &account, QString *secret) {
    const auto saved = m_credentials.read(service, account);
    if (!saved)
        return false;
    *secret = *saved;
    return true;
}

bool SelfCheck::saveSip(const QVariantMap &settings) {
    const QString host = settings.value("host").toString().trimmed();
    const QString institution = settings.value("institution").toString().trimmed();
    const QString username = settings.value("username").toString();
    const QString location = settings.value("location").toString().trimmed();
    const QString password = settings.value("password").toString();
    const int port = settings.value("port").toInt();
    if (host.isEmpty() || institution.isEmpty() || username.isEmpty() || port < 1 || port > 65535) {
        setStatus(tr("Enter the SIP server, a port from 1 to 65535, the institution and the username."));
        return false;
    }
    if (!safeText(host) || !safeText(institution) || !safeText(username) || !safeText(location) || !safeText(password)) {
        setStatus(tr("SIP values can't contain line breaks or the | character."));
        return false;
    }
    QVariantMap sip{{"host", host}, {"port", port}, {"tls", settings.value("tls").toBool()},
                    {"checksum", settings.value("checksum").toBool()}, {"institution", institution},
                    {"username", username}, {"location", location}};
    const QString key = sipAccount(sip);
    const QVariantMap old = m_settings.value("sip").toMap();
    const QString oldKey = old.value("host").toString().isEmpty() ? QString() : sipAccount(old);
    QString kept;
    if (password.isEmpty()) {
        if (!old.value("passwordSaved").toBool() || key != oldKey) {
            setStatus(tr("Enter the SIP password. A saved one is only sent to the server and user it was saved for."));
            return false;
        }
        if (!readSecret(SipService, key, &kept)) {
            setStatus(tr("Couldn't read the saved SIP password from %1. Unlock it, or enter the password again.")
                          .arg(credentialStoreName()));
            return false;
        }
    } else if (!m_credentials.write(SipService, key, password)) {
        setStatus(tr("Couldn't save the SIP password in %1, so nothing was saved. STACKS never keeps it anywhere else.")
                      .arg(credentialStoreName()));
        return false;
    }
    sip.insert("passwordSaved", true);
    QVariantMap next = m_settings;
    next.insert("sip", sip);
    if (!writeSettings(next))
        return false;
    if (!oldKey.isEmpty() && oldKey != key)
        m_credentials.remove(SipService, oldKey);
    m_sipPassword = password.isEmpty() ? kept : password;
    m_sipPasswordSaved = true;
    configureSip();
    emit settingsChanged();
    setStatus(tr("SIP2 settings saved."));
    return true;
}

bool SelfCheck::forgetSipPassword() {
    QVariantMap sip = m_settings.value("sip").toMap();
    if (!sip.value("host").toString().isEmpty() && !m_credentials.remove(SipService, sipAccount(sip))) {
        setStatus(tr("Couldn't remove the SIP password from %1.").arg(credentialStoreName()));
        return false;
    }
    sip.insert("passwordSaved", false);
    QVariantMap next = m_settings;
    next.insert("sip", sip);
    writeSettings(next);
    m_sipPassword.clear();
    m_sipPasswordSaved = false;
    m_sip.close();
    emit settingsChanged();
    setStatus(tr("The SIP password is forgotten."));
    return true;
}

bool SelfCheck::saveSmtp(const QVariantMap &settings) {
    const QString host = settings.value("host").toString().trimmed();
    const QString username = settings.value("username").toString();
    const QString from = settings.value("from").toString().trimmed();
    const QString fromName = settings.value("fromName").toString().trimmed();
    const QString security = settings.value("security").toString();
    const QString password = settings.value("password").toString();
    const int port = settings.value("port").toInt();
    if (host.isEmpty() || port < 1 || port > 65535) {
        setStatus(tr("Enter the mail server and a port from 1 to 65535."));
        return false;
    }
    if (security != u"starttls" && security != u"tls" && security != u"none") {
        setStatus(tr("Choose how the connection to the mail server is secured."));
        return false;
    }
    if (!SmtpClient::validAddress(from)) {
        setStatus(tr("Enter the address receipts come from, such as library@example.org."));
        return false;
    }
    if (host.contains(QRegularExpression(QStringLiteral("[\\s/]"))) || fromName.contains(u'\n')
        || username.contains(u'\n') || password.contains(u'\n')) {
        setStatus(tr("The mail settings can't contain line breaks."));
        return false;
    }
    QVariantMap smtp{{"host", host}, {"port", port}, {"security", security}, {"username", username},
                     {"from", from}, {"fromName", fromName}};
    const QString key = smtpAccount(smtp);
    const QVariantMap old = m_settings.value("smtp").toMap();
    const QString oldKey = old.value("host").toString().isEmpty() ? QString() : smtpAccount(old);
    QString kept;
    bool saved = false;
    if (username.isEmpty()) {
        // No login: nothing to keep.
    } else if (password.isEmpty()) {
        if (!old.value("passwordSaved").toBool() || key != oldKey) {
            setStatus(tr("Enter the mail password. A saved one is only sent to the server and user it was saved for."));
            return false;
        }
        if (!readSecret(SmtpService, key, &kept)) {
            setStatus(tr("Couldn't read the saved mail password from %1. Unlock it, or enter the password again.")
                          .arg(credentialStoreName()));
            return false;
        }
        saved = true;
    } else if (!m_credentials.write(SmtpService, key, password)) {
        setStatus(tr("Couldn't save the mail password in %1, so nothing was saved. STACKS never keeps it anywhere else.")
                      .arg(credentialStoreName()));
        return false;
    } else {
        saved = true;
    }
    smtp.insert("passwordSaved", saved);
    QVariantMap next = m_settings;
    next.insert("smtp", smtp);
    if (!writeSettings(next))
        return false;
    if (!oldKey.isEmpty() && oldKey != key)
        m_credentials.remove(SmtpService, oldKey);
    m_smtpPassword = !saved ? QString() : password.isEmpty() ? kept : password;
    m_smtpPasswordSaved = saved;
    emit settingsChanged();
    setStatus(security == u"none" && !username.isEmpty()
                  ? tr("Mail settings saved. Without STARTTLS or SSL, the password crosses the network unencrypted.")
                  : tr("Mail settings saved."));
    return true;
}

bool SelfCheck::forgetSmtpPassword() {
    QVariantMap smtp = m_settings.value("smtp").toMap();
    if (!smtp.value("host").toString().isEmpty() && !m_credentials.remove(SmtpService, smtpAccount(smtp))) {
        setStatus(tr("Couldn't remove the mail password from %1.").arg(credentialStoreName()));
        return false;
    }
    smtp.insert("passwordSaved", false);
    QVariantMap next = m_settings;
    next.insert("smtp", smtp);
    writeSettings(next);
    m_smtpPassword.clear();
    m_smtpPasswordSaved = false;
    emit settingsChanged();
    setStatus(tr("The mail password is forgotten."));
    return true;
}

bool SelfCheck::setStaffPin(const QString &pin) {
    static const QRegularExpression digits(QStringLiteral("^[0-9]{4,12}$"));
    if (!digits.match(pin).hasMatch()) {
        setStatus(tr("The staff PIN must be 4 to 12 digits."));
        return false;
    }
    QByteArray salt(16, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(salt.data()), salt.size() / 4);
    QVariantMap next = m_settings;
    next.insert("staffPin", QVariantMap{{"salt", QString::fromLatin1(salt.toBase64())},
                                        {"hash", QString::fromLatin1(pinHash(pin, salt).toBase64())},
                                        {"rounds", PinRounds}});
    if (!writeSettings(next))
        return false;
    setStatus(tr("Staff PIN saved."));
    return true;
}

bool SelfCheck::checkStaffPin(const QString &pin) const {
    const QVariantMap saved = m_settings.value("staffPin").toMap();
    const QByteArray hash = QByteArray::fromBase64(saved.value("hash").toString().toLatin1());
    if (hash.isEmpty() || pin.isEmpty())
        return false;
    const QByteArray salt = QByteArray::fromBase64(saved.value("salt").toString().toLatin1());
    const QByteArray given = pinHash(pin, salt);
    // The same time whatever matches.
    if (given.size() != hash.size())
        return false;
    unsigned char difference = 0;
    for (qsizetype i = 0; i < hash.size(); ++i)
        difference |= static_cast<unsigned char>(given.at(i) ^ hash.at(i));
    return difference == 0;
}

void SelfCheck::configureSip() {
    QVariantMap sip = m_settings.value("sip").toMap();
    sip.remove("passwordSaved");
    m_sip.configure(sip, m_sipPassword);
}

void SelfCheck::testSip() {
    const QVariantMap sip = m_settings.value("sip").toMap();
    if (sip.value("host").toString().isEmpty()) {
        setStatus(tr("Save the SIP2 settings first."));
        return;
    }
    if (m_sipPassword.isEmpty() && m_sipPasswordSaved && !readSecret(SipService, sipAccount(sip), &m_sipPassword)) {
        setStatus(tr("Couldn't read the saved SIP password from %1.").arg(credentialStoreName()));
        return;
    }
    configureSip();
    setStatus(tr("Connecting to Koha…"), true);
    m_sip.login([this](const SipClient::Response &response) {
        if (!response.ok())
            return setStatus(response.error);
        const QString library = response.value("AM");
        setStatus(library.isEmpty() ? tr("Koha answered: SIP2 works.")
                                    : tr("Koha answered for %1: SIP2 works.").arg(library));
    });
}

QVariantMap SelfCheck::smtpSettings() const {
    QVariantMap smtp = m_settings.value("smtp").toMap();
    smtp.remove("passwordSaved");
    return smtp;
}

void SelfCheck::testEmail(const QString &to) {
    const QVariantMap smtp = m_settings.value("smtp").toMap();
    if (smtp.value("host").toString().isEmpty()) {
        setStatus(tr("Save the mail settings first."));
        return;
    }
    if (!loadSmtpPassword()) {
        setStatus(tr("Couldn't read the saved mail password from %1.").arg(credentialStoreName()));
        return;
    }
    auto *client = new SmtpClient(smtpSettings(), m_smtpPassword, {to.trimmed()},
                                  m_settings.value("emailSubject").toString(),
                                  tr("This is a test from STACKS Self Check. Receipts will come from this address."), this);
    setStatus(tr("Sending a test email…"), true);
    connect(client, &SmtpClient::finished, this, [this](const QString &error) {
        setStatus(error.isEmpty() ? tr("The mail server accepted the test email.") : error);
    });
    client->start();
}

QStringList SelfCheck::printers() const { return QPrinterInfo::availablePrinterNames(); }

QUrl SelfCheck::logo() const {
    const QString name = m_settings.value("logoFile").toString();
    if (name.isEmpty() || !QFile::exists(QDir(m_dataFolder).filePath(name)))
        return {};
    QUrl url = QUrl::fromLocalFile(QDir(m_dataFolder).filePath(name));
    // A new logo under the same name is loaded again, not taken from the cache.
    url.setQuery(QStringLiteral("v=%1").arg(m_settings.value("logoVersion").toInt()));
    return url;
}

bool SelfCheck::setLogo(const QUrl &file) {
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    QImageReader reader(path);
    const QString format = QString::fromLatin1(reader.format()).toLower();
    if (!reader.canRead() || QFileInfo(path).size() > 20 * 1024 * 1024
        || !QStringList{"png", "jpg", "jpeg", "svg", "webp", "bmp", "gif"}.contains(format)) {
        setStatus(tr("Choose a PNG, JPEG, SVG, WebP, BMP or GIF picture under 20 MB for the logo."));
        return false;
    }
    const QString name = QStringLiteral("selfcheck-logo.") + (format == u"jpeg" ? QStringLiteral("jpg") : format);
    const QString target = QDir(m_dataFolder).filePath(name);
    QDir().mkpath(m_dataFolder);
    QFile source(path);
    QSaveFile copy(target);
    if (!source.open(QIODevice::ReadOnly) || !copy.open(QIODevice::WriteOnly) || copy.write(source.readAll()) < 0
        || !copy.commit()) {
        setStatus(tr("Couldn't copy the logo into %1.").arg(QDir::toNativeSeparators(m_dataFolder)));
        return false;
    }
    const QString old = m_settings.value("logoFile").toString();
    QVariantMap next = m_settings;
    next.insert("logoFile", name);
    next.insert("logoVersion", m_settings.value("logoVersion").toInt() + 1);
    if (!writeSettings(next))
        return false;
    if (!old.isEmpty() && old != name)
        QFile::remove(QDir(m_dataFolder).filePath(old));
    setStatus(tr("Logo saved."));
    return true;
}

void SelfCheck::removeLogo() {
    const QString old = m_settings.value("logoFile").toString();
    QVariantMap next = m_settings;
    next.insert("logoFile", QString());
    if (!writeSettings(next))
        return;
    if (!old.isEmpty())
        QFile::remove(QDir(m_dataFolder).filePath(old));
    setStatus(tr("Logo removed."));
}

void SelfCheck::setWindowsOptionsOff(bool off) {
    const QString error = KioskLock::setWindowsOptionsOff(off);
    const int now = KioskLock::windowsOptionsOff();
    emit windowsOptionsChanged();
    if (!error.isEmpty())
        setStatus(error);
    else if (now != (off ? KioskLock::WindowsOptions : 0))
        setStatus(tr("Windows didn't change them all. Try again."));
    else if (off)
        setStatus(tr("The Windows key's shortcuts (Windows+L too), Ctrl+Alt+Delete's Lock, Switch user, Sign out, "
                     "Change password and Task Manager, and touchscreen swipes from the edges and with three or four "
                     "fingers are off until you restore them here. Some only go once you sign out of Windows and "
                     "back in, or restart."));
    else
        setStatus(tr("The Windows key's shortcuts (Windows+L too), Ctrl+Alt+Delete's Lock, Switch user, Sign out, "
                     "Change password and Task Manager, and touchscreen swipes from the edges and with three or four "
                     "fingers are back. Some only return once you sign out of Windows and back in, or restart."));
}

QString SelfCheck::keyText(int key, int modifiers) const {
    if (key == Qt::Key_Control || key == Qt::Key_Alt || key == Qt::Key_Shift || key == Qt::Key_Meta
        || key == Qt::Key_AltGr || key == 0 || key == Qt::Key_unknown)
        return {};
    return QKeySequence(QKeyCombination(Qt::KeyboardModifiers(modifiers & (Qt::ControlModifier | Qt::AltModifier
                                                                            | Qt::ShiftModifier | Qt::MetaModifier)),
                                        Qt::Key(key)))
        .toString(QKeySequence::PortableText);
}

void SelfCheck::refreshSlides() {
    QStringList images;
    const QString folder = m_settings.value("slideFolder").toString();
    if (m_settings.value("slideSource").toString() == u"folder" && !folder.isEmpty()) {
        QDir dir(folder);
        const QStringList files = dir.entryList({"*.jpg", "*.jpeg", "*.png", "*.webp", "*.bmp", "*.gif"},
                                                QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
        for (const QString &file : files.mid(0, 500))
            images.append(QUrl::fromLocalFile(dir.filePath(file)).toString());
    }
    if (images != m_slideImages) {
        m_slideImages = images;
        emit slideImagesChanged();
    }
}

void SelfCheck::configureFeed() {
    EventsFeed::Filter filter;
    for (const QString &place : m_settings.value("eventsLocations").toString().split(QRegularExpression(QStringLiteral("[,\\n]"))))
        if (!place.trimmed().isEmpty())
            filter.locations.append(place.trimmed());
    filter.daysAhead = m_settings.value("eventsDays").toInt();
    filter.maxEvents = 60;
    m_events.configure(m_settings.value("eventsUrl").toString(), filter, m_settings.value("eventsRefresh").toInt());
}

void SelfCheck::refreshEvents() {
    if (!m_running)
        configureFeed();
    m_events.refresh();
}

QString SelfCheck::notReady() const {
    if (m_settings.value("sip").toMap().value("host").toString().isEmpty() || !m_sipPasswordSaved)
        return tr("Set up SIP2 in Self Check settings before starting the kiosk.");
    if (!staffPinSet())
        return tr("Set a staff PIN in Self Check settings before starting the kiosk: it's the only way out.");
    return {};
}

bool SelfCheck::start() {
    if (m_running)
        return true;
    if (const QString why = notReady(); !why.isEmpty()) {
        setStatus(why);
        return false;
    }
    const QVariantMap sip = m_settings.value("sip").toMap();
    if (m_sipPassword.isEmpty() && !readSecret(SipService, sipAccount(sip), &m_sipPassword)) {
        setStatus(tr("Couldn't read the saved SIP password from %1. Unlock it, or enter the password again.")
                      .arg(credentialStoreName()));
        return false;
    }
    loadSmtpPassword();
    configureSip();
    m_running = true;
    clearSession();
    setState(QStringLiteral("welcome"));
    configureFeed();
    refreshSlides();
    m_lock.setExitKeys(QKeySequence::fromString(m_settings.value("exitKeys").toString(), QKeySequence::PortableText));
    m_lock.engage();
    // Koha's session is ready before the first patron comes.
    m_sip.login([](const SipClient::Response &) {});
    log(QStringLiteral("kioskStarted"));
    setStatus({});
    emit runningChanged();
    return true;
}

void SelfCheck::stop() {
    if (!m_running)
        return;
    if (m_state == u"session" || m_state == u"receipt") {
        m_sip.endSession(m_card, m_pin, [](const SipClient::Response &) {});
        log(QStringLiteral("sessionEnded"), {}, {}, QStringLiteral("kiosk stopped"));
    }
    m_goodbye.stop();
    clearSession();
    setState(QStringLiteral("welcome"));
    m_lock.release();
    m_events.configure({}, {}, 60);
    m_sip.close();
    log(QStringLiteral("kioskStopped"));
    m_running = false;
    emit runningChanged();
}

void SelfCheck::setTimeouts(int sessionMs, int warningMs, int goodbyeMs) {
    m_sessionMs = sessionMs;
    m_warningMs = warningMs;
    m_goodbyeMs = goodbyeMs;
    m_customTimeouts = true;
}

void SelfCheck::setState(const QString &state) {
    if (state == m_state)
        return;
    m_state = state;
    emit stateChanged();
}

void SelfCheck::setMessage(const QString &message) {
    if (message == m_message)
        return;
    m_message = message;
    emit messageChanged();
}

void SelfCheck::clearMessage() { setMessage({}); }

void SelfCheck::setWarning(bool warning) {
    if (warning == m_warning)
        return;
    m_warning = warning;
    emit warningChanged();
}

void SelfCheck::restartIdle() {
    if (!m_customTimeouts)
        m_sessionMs = m_settings.value("sessionTimeout").toInt() * 1000;
    m_idle.start(m_sessionMs);
}

void SelfCheck::activity() {
    if (m_warning) {
        setWarning(false);
        m_warningTimer.stop();
    }
    if (m_state == u"pin" || m_state == u"session" || m_state == u"receipt")
        restartIdle();
    emit activitySeen();
}

void SelfCheck::clearSession() {
    ++m_generation;
    m_card.clear();
    m_pin.clear();
    m_email.clear();
    m_sessionCode.clear();
    m_pinAttempts = 0;
    m_patron.clear();
    m_items.clear();
    m_account.clear();
    m_securityRequests.clear();
    m_unreadable.clear();
    m_idle.stop();
    m_warningTimer.stop();
    setWarning(false);
    setMessage({});
    emit patronChanged();
    emit itemsChanged();
    emit accountChanged();
}

void SelfCheck::cardEntered(const QString &typed) {
    if (!m_running)
        return;
    if (m_state == u"goodbye") {
        m_goodbye.stop();
        clearSession();
        setState(QStringLiteral("welcome"));
    }
    if (m_state != u"welcome" && m_state != u"pin")
        return;
    const QString card = typed.trimmed();
    if (card.isEmpty())
        return;
    if (card.size() > 64 || !safeText(card)) {
        setMessage(tr("That doesn't look like a library card. Please try again."));
        return;
    }
    m_card = card;
    m_pin.clear();
    setMessage({});
    if (m_settings.value("requirePin").toBool()) {
        setState(QStringLiteral("pin"));
        restartIdle();
    } else {
        signIn();
    }
}

void SelfCheck::pinEntered(const QString &pin) {
    if (m_state != u"pin")
        return;
    if (pin.isEmpty() || pin.size() > 64 || !safeText(pin)) {
        setMessage(tr("Enter your PIN."));
        return;
    }
    m_pin = pin;
    signIn();
}

void SelfCheck::cancel() {
    if (m_state != u"pin" && m_state != u"signingIn")
        return;
    clearSession();
    setState(QStringLiteral("welcome"));
}

void SelfCheck::signIn() {
    setState(QStringLiteral("signingIn"));
    setMessage({});
    m_idle.stop();
    const int generation = m_generation;
    const bool pinRequired = m_settings.value("requirePin").toBool();
    m_sip.patronInformation(m_card, m_pin, -1, [this, generation, pinRequired](const SipClient::Response &response) {
        if (generation != m_generation || m_state != u"signingIn")
            return;
        const auto toWelcome = [this](const QString &message, const QString &why) {
            log(QStringLiteral("signInFailed"), {}, {}, why);
            clearSession();
            setState(QStringLiteral("welcome"));
            setMessage(message);
            emit sound(QStringLiteral("error"));
        };
        if (!response.ok())
            return toWelcome(tr("We can't reach the library system right now. Please try again in a moment, or ask staff."),
                             QStringLiteral("no answer"));
        if (response.value("BL") != u"Y")
            return toWelcome(tr("We couldn't find that card. Please try again, or ask staff."),
                             QStringLiteral("card not found"));
        if (pinRequired && response.value("CQ") != u"Y") {
            m_pin.clear();
            if (++m_pinAttempts >= 3)
                return toWelcome(tr("That PIN didn't match. Please ask staff for help with your PIN."),
                                 QStringLiteral("wrong PIN"));
            log(QStringLiteral("signInFailed"), {}, {}, QStringLiteral("wrong PIN"));
            setState(QStringLiteral("pin"));
            setMessage(tr("That PIN didn't match. Please try again."));
            emit sound(QStringLiteral("error"));
            restartIdle();
            return;
        }
        // Patron status: charge privileges denied (0) or card reported lost (4).
        const bool canCheckout = response.flag(0) != 'Y' && response.flag(4) != 'Y';
        const QString email = response.value("BE").trimmed();
        m_email = SmtpClient::validAddress(email) ? email : QString();
        const QString fee = response.value("BV");
        bool feeOk = false;
        const double owed = QString(fee).remove(u',').toDouble(&feeOk);
        m_patron = {{"name", response.value("AE").trimmed()},
                    {"card", maskedCard(m_card)},
                    {"email", maskedEmail(m_email)},
                    {"canCheckout", canCheckout},
                    {"screenMessage", response.values("AF").join(u' ').trimmed()},
                    {"holdsReady", count(response, 35)},
                    {"overdue", count(response, 39)},
                    {"loans", count(response, 43)},
                    {"fines", feeOk && owed > 0.004 ? moneyText(fee, response.value("BH")) : QString()}};
        emit patronChanged();
        m_sessionCode = QString::number(QRandomGenerator::global()->generate(), 16).rightJustified(8, u'0');
        log(QStringLiteral("signedIn"));
        setState(QStringLiteral("session"));
        restartIdle();
        processPad();
    });
}

SelfCheck::Item *SelfCheck::itemNamed(const QString &itemId) {
    for (Item &item : m_items)
        if (item.itemId == itemId)
            return &item;
    return nullptr;
}

void SelfCheck::removeItem(const QString &itemId) {
    m_items.removeIf([&](const Item &item) { return item.itemId == itemId; });
}

QVariantList SelfCheck::items() const {
    QVariantList list;
    // Newest first, as a patron watches them arrive.
    for (auto it = m_items.crbegin(); it != m_items.crend(); ++it)
        list.append(QVariantMap{{"itemId", it->itemId}, {"title", it->title}, {"due", it->due},
                                {"status", it->status}, {"message", it->message}, {"rfid", it->rfid},
                                {"security", it->security}});
    return list;
}

int SelfCheck::checkedOut() const {
    return int(std::count_if(m_items.begin(), m_items.end(), [](const Item &item) { return item.status == u"out"; }));
}

bool SelfCheck::busy() const {
    return std::any_of(m_items.begin(), m_items.end(), [](const Item &item) {
        return item.status == u"checking" || item.security == u"pending";
    });
}

void SelfCheck::itemEntered(const QString &typed) {
    if (m_state != u"session")
        return;
    const QString barcode = typed.trimmed();
    if (barcode.isEmpty())
        return;
    restartIdle();
    if (barcode.size() > 64 || !safeText(barcode)) {
        setMessage(tr("That barcode couldn't be read. Please scan it again."));
        return;
    }
    if (Item *item = itemNamed(barcode)) {
        if (item->status == u"refused") {
            removeItem(barcode);
        } else {
            if (item->status == u"out" && m_onPad.contains(barcode) && item->security.isEmpty())
                requestSecurity(barcode);
            return;
        }
    }
    checkout(barcode, m_onPad.contains(barcode));
}

void SelfCheck::checkout(const QString &itemId, bool rfid) {
    Item item;
    item.itemId = itemId;
    item.rfid = rfid;
    if (!m_patron.value("canCheckout").toBool()) {
        item.status = QStringLiteral("refused");
        item.message = tr("Your card can't check items out right now. Please see staff.");
        log(QStringLiteral("checkoutRefused"), itemId, {}, QStringLiteral("card can't check out"));
        m_items.append(item);
        emit itemsChanged();
        emit sound(QStringLiteral("error"));
        return;
    }
    item.status = QStringLiteral("checking");
    m_items.append(item);
    emit itemsChanged();
    const int generation = m_generation;
    m_sip.checkout(m_card, m_pin, itemId, [this, generation, itemId](const SipClient::Response &response) {
        if (generation != m_generation)
            return;
        Item *item = itemNamed(itemId);
        if (!item)
            return;
        const QString title = response.value("AJ").trimmed();
        if (!title.isEmpty())
            item->title = title;
        const QString screen = response.values("AF").join(u' ').trimmed();
        if (!response.ok()) {
            item->status = QStringLiteral("refused");
            item->message = tr("The library system didn't answer. Please try again, or ask staff.");
            log(QStringLiteral("checkoutRefused"), itemId, item->title, QStringLiteral("no answer"));
            emit sound(QStringLiteral("error"));
        } else if (response.flag(0) == '1') {
            item->status = QStringLiteral("out");
            item->due = dueText(response.value("AH"));
            item->message.clear();
            log(QStringLiteral("checkedOut"), itemId, item->title, item->due);
            emit sound(QStringLiteral("success"));
            if (item->rfid || m_onPad.contains(itemId))
                requestSecurity(itemId);
        } else {
            item->status = QStringLiteral("refused");
            item->message = screen.isEmpty() ? tr("This item can't be checked out here. Please ask staff.") : screen;
            log(QStringLiteral("checkoutRefused"), itemId, item->title, screen);
            emit sound(QStringLiteral("error"));
        }
        emit itemsChanged();
    });
}

void SelfCheck::requestSecurity(const QString &itemId, bool again) {
    Item *item = itemNamed(itemId);
    if (!item)
        return;
    item->rfid = true;
    item->security = QStringLiteral("pending");
    item->securityTries = again ? item->securityTries + 1 : 1;
    const int id = m_nextSecurityId++;
    m_securityRequests.insert(id, itemId);
    emit itemsChanged();
    emit securityRequested(id, itemId, false);
    // A reader that never answers (unplugged mid-write) mustn't hold the
    // session open: unanswered, it's security left on, for staff to see.
    QTimer::singleShot(SecurityTimeoutMs, this, [this, id] {
        if (m_securityRequests.contains(id))
            securitySet({{"id", id}, {"outcome", QStringLiteral("no answer")}});
    });
}

void SelfCheck::securitySet(const QVariantMap &result) {
    const int id = result.value("id").toInt();
    if (!m_securityRequests.contains(id))
        return;
    const QString itemId = m_securityRequests.take(id);
    Item *item = itemNamed(itemId);
    if (!item)
        return;
    const QString outcome = result.value("outcome").toString();
    if (outcome == u"unsecured") {
        item->security = QStringLiteral("off");
        item->message.clear();
    } else if (outcome != u"no answer" && item->securityTries < SecurityTries && m_onPad.contains(itemId)) {
        // A tag at the edge of the field, or RF noise: try again while it's
        // on the pad. It stays pending, so the session can't end meanwhile.
        QTimer::singleShot(SecurityRetryMs, this, [this, itemId, generation = m_generation] {
            if (generation != m_generation)
                return;
            if (const Item *waiting = itemNamed(itemId); waiting && waiting->security == u"pending")
                requestSecurity(itemId, true);
        });
        return;
    } else {
        item->security = QStringLiteral("failed");
        item->message = tr("It's checked out, but its security couldn't be turned off. Put it back on the pad to try "
                           "again, or show it to staff before you leave.");
        const QString reason = result.value("message").toString();
        log(QStringLiteral("securityFailed"), itemId, item->title, reason.isEmpty() ? outcome : reason);
        emit sound(QStringLiteral("error"));
    }
    emit itemsChanged();
}

void SelfCheck::setPad(const QVariantList &tags) {
    QSet<QString> onPad;
    QSet<QString> unreadable;
    for (const QVariant &entry : tags) {
        const QVariantMap tag = entry.toMap();
        const QString itemId = tag.value("itemId").toString().trimmed();
        if (!itemId.isEmpty())
            onPad.insert(itemId);
        else
            unreadable.insert(tag.value("uid").toString());
    }
    const QSet<QString> arrived = onPad - m_onPad;
    const QSet<QString> newUnreadable = unreadable - m_unreadable;
    m_onPad = onPad;
    m_unreadable = unreadable;
    if (!arrived.isEmpty() || !newUnreadable.isEmpty())
        activity();
    if (m_state != u"session")
        return;
    // Items in the order the reader found them.
    for (const QVariant &entry : tags) {
        const QString itemId = entry.toMap().value("itemId").toString().trimmed();
        if (itemId.isEmpty() || !arrived.contains(itemId))
            continue;
        if (Item *item = itemNamed(itemId)) {
            if (item->status == u"refused") {
                // Lifted and put back: try again.
                removeItem(itemId);
                checkout(itemId, true);
            } else if (item->status == u"out" && (item->security.isEmpty() || item->security == u"failed")) {
                // Scanned before it was on the pad, or put back after its
                // security failed: (try to) turn it off now.
                requestSecurity(itemId);
            }
        } else {
            checkout(itemId, true);
        }
    }
    if (!newUnreadable.isEmpty())
        setMessage(tr("We couldn't read one item's tag. Move it on the pad, or scan its barcode."));
}

void SelfCheck::processPad() {
    const QSet<QString> present = std::exchange(m_onPad, {});
    QVariantList tags;
    for (const QString &itemId : present)
        tags.append(QVariantMap{{"itemId", itemId}});
    // Sorted, so the list doesn't depend on hashing.
    std::sort(tags.begin(), tags.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("itemId").toString() < b.toMap().value("itemId").toString();
    });
    const QSet<QString> unreadable = m_unreadable;
    setPad(tags);
    m_unreadable = unreadable;
}

bool SelfCheck::accountCurrent(int session, int account) const {
    return session == m_generation && account == m_accountGeneration && m_state == u"session";
}

void SelfCheck::accountFailed(const QString &error) {
    m_account.insert("loading", false);
    m_account.insert("error", error);
    emit accountChanged();
}

void SelfCheck::loadAccount() {
    if (m_state != u"session")
        return;
    restartIdle();
    const int session = m_generation;
    const int account = ++m_accountGeneration;
    m_account = {{"loading", true}, {"loans", QVariantList()}, {"holds", QVariantList()},
                 {"fines", QVariantList()}, {"error", QString()}};
    emit accountChanged();
    // One summary list per request, as SIP2 asks: loans (2) first.
    m_sip.patronInformation(m_card, m_pin, 2, [this, session, account](const SipClient::Response &response) {
        if (!accountCurrent(session, account))
            return;
        if (!response.ok())
            return accountFailed(tr("We couldn't load your account. Please try again, or ask staff."));
        loadLoans(response.values("AU").mid(0, MaxLoanLookups), 0, session, account);
    });
}

void SelfCheck::loadLoans(const QStringList &barcodes, int index, int session, int account) {
    if (index >= barcodes.size()) {
        QVariantList loans = m_account.value("loans").toList();
        // Soonest due first; ones without a date last.
        std::stable_sort(loans.begin(), loans.end(), [](const QVariant &a, const QVariant &b) {
            const QString x = a.toMap().value("dueDate").toString(), y = b.toMap().value("dueDate").toString();
            if (x.isEmpty() != y.isEmpty())
                return y.isEmpty();
            return x < y;
        });
        m_account.insert("loans", loans);
        emit accountChanged();
        m_sip.patronInformation(m_card, m_pin, 0, [this, session, account](const SipClient::Response &response) {
            if (!accountCurrent(session, account))
                return;
            if (!response.ok())
                return accountFailed(tr("We couldn't load your holds. Please try again, or ask staff."));
            loadHolds(response.values("AS").mid(0, 100), 0, session, account);
        });
        return;
    }
    const QString barcode = barcodes.at(index);
    m_sip.itemInformation(barcode, [this, barcodes, index, session, account, barcode](const SipClient::Response &response) {
        if (!accountCurrent(session, account))
            return;
        QDate date;
        const QString title = response.value("AJ").trimmed();
        const QString due = dueText(response.value("AH"), &date);
        QVariantList loans = m_account.value("loans").toList();
        loans.append(QVariantMap{{"itemId", barcode},
                                 {"title", title.isEmpty() ? barcode : title},
                                 {"due", due},
                                 {"dueDate", date.isValid() ? date.toString(Qt::ISODate) : QString()},
                                 {"overdue", date.isValid() && date < QDate::currentDate()},
                                 {"renewing", false},
                                 {"renewed", false},
                                 {"renewMessage", QString()}});
        m_account.insert("loans", loans);
        loadLoans(barcodes, index + 1, session, account);
    });
}

void SelfCheck::loadHolds(const QStringList &holds, int index, int session, int account) {
    if (index >= holds.size()) {
        emit accountChanged();
        loadFines(session, account);
        return;
    }
    // Koha lists holds ready by barcode or by title: a barcode's title, when
    // the item can be looked up, or the value as it is.
    const QString hold = holds.at(index);
    m_sip.itemInformation(hold, [this, holds, index, session, account, hold](const SipClient::Response &response) {
        if (!accountCurrent(session, account))
            return;
        const QString title = response.ok() ? response.value("AJ").trimmed() : QString();
        QVariantList list = m_account.value("holds").toList();
        list.append(QVariantMap{{"title", title.isEmpty() ? hold : title}});
        m_account.insert("holds", list);
        loadHolds(holds, index + 1, session, account);
    });
}

void SelfCheck::loadFines(int session, int account) {
    m_sip.patronInformation(m_card, m_pin, 3, [this, session, account](const SipClient::Response &response) {
        if (!accountCurrent(session, account))
            return;
        if (!response.ok())
            return accountFailed(tr("We couldn't load your fines. Please try again, or ask staff."));
        QVariantList fines;
        for (const QString &line : response.values("AV"))
            if (!line.trimmed().isEmpty())
                fines.append(QVariantMap{{"text", line.trimmed()}});
        m_account.insert("fines", fines);
        m_account.insert("loading", false);
        emit accountChanged();
    });
}

void SelfCheck::renew(const QString &itemId) {
    if (m_state != u"session")
        return;
    restartIdle();
    QVariantList loans = m_account.value("loans").toList();
    int index = -1;
    for (int i = 0; i < loans.size(); ++i)
        if (loans.at(i).toMap().value("itemId").toString() == itemId)
            index = i;
    if (index < 0 || loans.at(index).toMap().value("renewing").toBool())
        return;
    QVariantMap loan = loans.at(index).toMap();
    loan.insert("renewing", true);
    loan.insert("renewMessage", QString());
    loans[index] = loan;
    m_account.insert("loans", loans);
    emit accountChanged();
    const int session = m_generation;
    const int account = m_accountGeneration;
    m_sip.renew(m_card, m_pin, itemId, [this, session, account, itemId](const SipClient::Response &response) {
        if (!accountCurrent(session, account))
            return;
        QVariantList loans = m_account.value("loans").toList();
        for (int i = 0; i < loans.size(); ++i) {
            QVariantMap loan = loans.at(i).toMap();
            if (loan.value("itemId").toString() != itemId)
                continue;
            loan.insert("renewing", false);
            const QString screen = response.values("AF").join(u' ').trimmed();
            if (response.ok() && response.flag(0) == '1') {
                QDate date;
                loan.insert("due", dueText(response.value("AH"), &date));
                loan.insert("dueDate", date.isValid() ? date.toString(Qt::ISODate) : QString());
                loan.insert("overdue", date.isValid() && date < QDate::currentDate());
                loan.insert("renewed", true);
                loan.insert("renewMessage", tr("Renewed"));
                log(QStringLiteral("renewed"), itemId, loan.value("title").toString(), loan.value("due").toString());
                emit sound(QStringLiteral("success"));
            } else {
                loan.insert("renewMessage", !response.ok() ? tr("The library system didn't answer. Please try again.")
                                            : screen.isEmpty() ? tr("This item can't be renewed. Please ask staff.")
                                                               : screen);
                log(QStringLiteral("renewalRefused"), itemId, loan.value("title").toString(),
                    response.ok() ? screen : QStringLiteral("no answer"));
                emit sound(QStringLiteral("error"));
            }
            loans[i] = loan;
        }
        m_account.insert("loans", loans);
        emit accountChanged();
    });
}

void SelfCheck::finish() {
    if (m_state != u"session" || busy())
        return;
    const bool print = m_settings.value("printReceipts").toBool();
    const bool email = m_settings.value("emailReceipts").toBool() && !m_email.isEmpty();
    if (checkedOut() > 0 && (print || email)) {
        setState(QStringLiteral("receipt"));
        setMessage({});
        restartIdle();
        return;
    }
    endSession();
}

void SelfCheck::receipt(const QString &how) {
    if (m_state != u"receipt")
        return;
    if (how == u"print" && m_settings.value("printReceipts").toBool()) {
        const bool printed = printReceipt();
        log(QStringLiteral("receipt"), {}, {}, printed ? QStringLiteral("printed") : QStringLiteral("print failed"));
        endSession();
        setMessage(printed ? tr("Your receipt is printing.") : tr("We couldn't print your receipt. Please ask staff."));
        if (!printed)
            emit sound(QStringLiteral("error"));
    } else if (how == u"email" && m_settings.value("emailReceipts").toBool() && !m_email.isEmpty()) {
        const QString shown = maskedEmail(m_email);
        sendReceipt(m_email);
        endSession();
        setMessage(tr("Sending your receipt to %1…").arg(shown));
    } else {
        endSession();
    }
}

void SelfCheck::endSession(bool timedOut) {
    m_sip.endSession(m_card, m_pin, [](const SipClient::Response &) {});
    log(QStringLiteral("sessionEnded"), {}, {}, timedOut ? QStringLiteral("timed out") : QStringLiteral("done"));
    m_idle.stop();
    m_warningTimer.stop();
    setWarning(false);
    setMessage({});
    setState(QStringLiteral("goodbye"));
    m_goodbye.start(m_goodbyeMs);
}

void SelfCheck::sendReceipt(const QString &to) {
    auto *client = new SmtpClient(smtpSettings(), m_smtpPassword, {to}, m_settings.value("emailSubject").toString(),
                                  receiptText(), this);
    const int generation = m_generation;
    const QString shown = maskedEmail(to);
    const QString session = m_sessionCode;
    connect(client, &SmtpClient::finished, this, [this, generation, shown, session](const QString &error) {
        m_log.append(session, QStringLiteral("receipt"), {}, {},
                     error.isEmpty() ? QStringLiteral("emailed") : QStringLiteral("email failed"));
        // Only while the patron may still be looking; nothing about it is kept.
        if (generation != m_generation || m_state != u"goodbye")
            return;
        if (error.isEmpty()) {
            setMessage(tr("We emailed your receipt to %1.").arg(shown));
        } else {
            setMessage(tr("We couldn't email your receipt. Please ask staff."));
            emit sound(QStringLiteral("error"));
        }
    });
    client->start();
}

QString SelfCheck::receiptText() const {
    QStringList lines;
    const QString header = m_settings.value("receiptHeader").toString().trimmed();
    if (!header.isEmpty())
        lines << header << QString();
    lines << QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat);
    lines << tr("Card: %1").arg(maskedCard(m_card)) << QString();
    const int out = checkedOut();
    lines << checkedOutLine(out) << QString();
    for (const Item &item : m_items) {
        if (item.status != u"out")
            continue;
        lines << (item.title.isEmpty() ? item.itemId : item.title);
        lines << tr("Barcode: %1").arg(item.itemId);
        if (!item.due.isEmpty())
            lines << tr("Due: %1").arg(item.due);
        lines << QString();
    }
    bool refusedHeading = false;
    for (const Item &item : m_items) {
        if (item.status != u"refused")
            continue;
        if (!refusedHeading) {
            lines << tr("Not checked out:") << QString();
            refusedHeading = true;
        }
        lines << (item.title.isEmpty() ? item.itemId : item.title);
        lines << item.message << QString();
    }
    const QString footer = m_settings.value("receiptFooter").toString().trimmed();
    if (!footer.isEmpty())
        lines << footer;
    while (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    return lines.join(u'\n') + u'\n';
}

QString SelfCheck::receiptHtml(const QSizeF &logoSize) const {
    const auto escaped = [](const QString &text) { return text.toHtmlEscaped().replace(u'\n', QStringLiteral("<br>")); };
    QString html = QStringLiteral("<html><body style=\"font-size:9pt\">");
    if (logoSize.isValid())
        html += QStringLiteral("<p align=\"center\"><img src=\"%1\" width=\"%2\" height=\"%3\"></p>")
                    .arg(QLatin1String(ReceiptLogo))
                    .arg(qRound(logoSize.width()))
                    .arg(qRound(logoSize.height()));
    const QString header = m_settings.value("receiptHeader").toString().trimmed();
    if (!header.isEmpty())
        html += QStringLiteral("<p align=\"center\"><b>%1</b></p>").arg(escaped(header));
    html += QStringLiteral("<p>%1<br>%2</p>")
                .arg(escaped(QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat)),
                     escaped(tr("Card: %1").arg(maskedCard(m_card))));
    html += QStringLiteral("<p><b>%1</b></p>").arg(escaped(checkedOutLine(checkedOut())));
    for (const Item &item : m_items) {
        if (item.status != u"out")
            continue;
        html += QStringLiteral("<p><b>%1</b><br>%2").arg(escaped(item.title.isEmpty() ? item.itemId : item.title),
                                                        escaped(tr("Barcode: %1").arg(item.itemId)));
        if (!item.due.isEmpty())
            html += QStringLiteral("<br>%1").arg(escaped(tr("Due: %1").arg(item.due)));
        html += QStringLiteral("</p>");
    }
    bool refusedHeading = false;
    for (const Item &item : m_items) {
        if (item.status != u"refused")
            continue;
        if (!refusedHeading) {
            html += QStringLiteral("<p><b>%1</b></p>").arg(escaped(tr("Not checked out:")));
            refusedHeading = true;
        }
        html += QStringLiteral("<p>%1<br>%2</p>").arg(escaped(item.title.isEmpty() ? item.itemId : item.title),
                                                     escaped(item.message));
    }
    const QString footer = m_settings.value("receiptFooter").toString().trimmed();
    if (!footer.isEmpty())
        html += QStringLiteral("<p align=\"center\">%1</p>").arg(escaped(footer));
    return html + QStringLiteral("</body></html>");
}

bool SelfCheck::printReceipt() {
    const QString name = m_settings.value("printer").toString();
    const QPrinterInfo info = name.isEmpty() ? QPrinterInfo::defaultPrinter() : QPrinterInfo::printerInfo(name);
    if (info.isNull())
        return false;
    QPrinter printer(info, QPrinter::HighResolution);
    printer.setDocName(tr("Library receipt"));
    return printReceiptOn(printer);
}

bool SelfCheck::printReceiptOn(QPrinter &printer) const {
    constexpr qreal MarginMm = 3;
    // Below the text, so the cutter doesn't clip the last line.
    constexpr qreal FeedMm = 5;
    constexpr qreal LogoHeightMm = 18;
    // The paper's width, as the printer's driver has it (a roll: 80 or 58 mm).
    printer.setPageOrientation(QPageLayout::Portrait);
    const qreal paperMm = printer.pageLayout().fullRect(QPageLayout::Millimeter).width();
    const qreal dpi = printer.resolution();
    const qreal textWidth = (paperMm - 2 * MarginMm) / 25.4 * dpi;

    QTextDocument document;
    document.setDocumentMargin(0);
    QFont font = document.defaultFont();
    font.setPointSizeF(9);
    document.setDefaultFont(font);
    // Laid out in the printer's own pixels, so lines break where they'll print.
    document.documentLayout()->setPaintDevice(&printer);

    QSizeF logoSize;
    const QString logoFile = m_settings.value("logoFile").toString();
    if (m_settings.value("receiptLogo").toBool() && !logoFile.isEmpty()) {
        // At most 18 mm tall and 60% of the width, in the printer's pixels.
        QImageReader reader(QDir(m_dataFolder).filePath(logoFile));
        QSizeF size = reader.size();
        if (size.isEmpty())
            size = QSizeF(400, 100);
        size.scale(QSizeF(textWidth * 0.6, LogoHeightMm / 25.4 * dpi), Qt::KeepAspectRatio);
        reader.setScaledSize(size.toSize()); // sharp, for SVG logos
        if (const QImage image = reader.read(); !image.isNull()) {
            // On white, then grey: a clear background must print as paper,
            // and receipt printers print in one colour.
            QImage flat(image.size(), QImage::Format_RGB32);
            flat.fill(Qt::white);
            QPainter painter(&flat);
            painter.drawImage(0, 0, image);
            painter.end();
            document.addResource(QTextDocument::ImageResource, QUrl(QLatin1String(ReceiptLogo)),
                                 flat.convertToFormat(QImage::Format_Grayscale8));
            // The HTML's sizes are in 96 dpi pixels; the layout scales them.
            logoSize = QSizeF(image.size()) * (96.0 / dpi);
        }
    }
    document.setHtml(receiptHtml(logoSize));
    document.setTextWidth(textWidth);

    // As long as the receipt, but never wider than long: a page that's wider
    // turns sideways.
    const qreal heightMm = document.size().height() / dpi * 25.4 + 2 * MarginMm + FeedMm;
    printer.setPageSize(QPageSize(QSizeF(paperMm, std::max(heightMm, paperMm + 1)), QPageSize::Millimeter,
                                  tr("Receipt"), QPageSize::ExactMatch));
    printer.setPageMargins(QMarginsF(MarginMm, MarginMm, MarginMm, MarginMm), QPageLayout::Millimeter);
    QPainter painter;
    if (!painter.begin(&printer))
        return false;
    // Black on the paper, whatever the screen's theme.
    QAbstractTextDocumentLayout::PaintContext context;
    context.palette.setColor(QPalette::Text, Qt::black);
    document.documentLayout()->draw(&painter, context);
    painter.end();
    return printer.printerState() != QPrinter::Error && printer.printerState() != QPrinter::Aborted;
}

QString SelfCheck::maskedCard(const QString &card) {
    if (card.size() <= 4)
        return QString(card.size(), QChar(0x2022));
    return QString(4, QChar(0x2022)) + card.right(4);
}

QString SelfCheck::maskedEmail(const QString &email) {
    const qsizetype at = email.indexOf(u'@');
    if (at < 1)
        return {};
    const QString domain = email.mid(at + 1);
    const qsizetype dot = domain.lastIndexOf(u'.');
    const QString host = dot > 0 ? domain.left(dot) : domain;
    const QString tld = dot > 0 ? domain.mid(dot) : QString();
    return email.left(1) + QString(3, QChar(0x2022)) + u'@' + host.left(1) + QString(3, QChar(0x2022)) + tld;
}

QString SelfCheck::dueText(const QString &sipDate, QDate *date) {
    const QString text = sipDate.trimmed();
    static const QRegularExpression sip(QStringLiteral("^(\\d{4})(\\d{2})(\\d{2})[ A-Z]{4}(\\d{2})(\\d{2})(\\d{2})$"));
    static const QRegularExpression iso(QStringLiteral("^(\\d{4})-(\\d{2})-(\\d{2})(?:[ T](\\d{2}):(\\d{2}))?"));
    QDate parsed;
    if (const auto match = sip.match(sipDate); match.hasMatch())
        parsed = QDate(match.captured(1).toInt(), match.captured(2).toInt(), match.captured(3).toInt());
    else if (const auto match = iso.match(text); match.hasMatch())
        parsed = QDate(match.captured(1).toInt(), match.captured(2).toInt(), match.captured(3).toInt());
    if (date)
        *date = parsed;
    if (!parsed.isValid())
        return text;
    return QLocale().toString(parsed, QStringLiteral("dddd, MMMM d, yyyy"));
}

void SelfCheck::log(const QString &action, const QString &item, const QString &title, const QString &detail) {
    m_log.append(m_sessionCode, action, item, title, detail);
}

QString SelfCheck::kioskName() const {
    const QString name = m_settings.value("kioskName").toString().trimmed();
    return name.isEmpty() ? QSysInfo::machineHostName() : name;
}

QVariantMap SelfCheck::report(const QString &from, const QString &to, const QString &grouping) const {
    QDate first = QDate::fromString(from, Qt::ISODate);
    QDate last = QDate::fromString(to, Qt::ISODate);
    if (!first.isValid() || !last.isValid())
        return {};
    if (first > last)
        std::swap(first, last);
    const QString group = QStringList{"hour", "day", "week", "month"}.contains(grouping) ? grouping : QStringLiteral("day");
    return m_log.report(first, last, group);
}

QVariantMap SelfCheck::presetRange(const QString &preset) const {
    const auto [from, to] = KioskLog::presetRange(preset, QDate::currentDate(), QLocale().firstDayOfWeek());
    return {{"from", from.toString(Qt::ISODate)}, {"to", to.toString(Qt::ISODate)}};
}

bool SelfCheck::exportReport(const QUrl &file, const QString &from, const QString &to, const QString &grouping) {
    const QVariantMap shown = report(from, to, grouping);
    if (shown.isEmpty()) {
        setStatus(tr("Choose the first and last day of the report."));
        return false;
    }
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    QSaveFile out(path);
    // With a byte order mark, so Excel reads the titles' accents right.
    if (!out.open(QIODevice::WriteOnly) || out.write("\xEF\xBB\xBF") < 0
        || out.write(KioskLog::reportCsv(shown, kioskName()).toUtf8()) < 0 || !out.commit()) {
        setStatus(tr("Couldn't save %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    setStatus(tr("Saved the report as %1.").arg(QDir::toNativeSeparators(path)));
    return true;
}

bool SelfCheck::loadSmtpPassword() {
    if (!m_smtpPassword.isEmpty() || !m_smtpPasswordSaved)
        return true;
    return readSecret(SmtpService, smtpAccount(m_settings.value("smtp").toMap()), &m_smtpPassword);
}

void SelfCheck::emailReport(const QString &from, const QString &to, const QString &grouping) {
    const QVariantMap shown = report(from, to, grouping);
    if (shown.isEmpty()) {
        setStatus(tr("Choose the first and last day of the report."));
        return;
    }
    sendReport(QDate::fromString(shown.value("from").toString(), Qt::ISODate),
               QDate::fromString(shown.value("to").toString(), Qt::ISODate), shown.value("grouping").toString(), {});
}

QPair<QDate, QDate> SelfCheck::reportPeriod(const QString &frequency, const QDate &today, Qt::DayOfWeek firstDay) {
    if (frequency == u"daily")
        return KioskLog::presetRange(QStringLiteral("yesterday"), today, firstDay);
    if (frequency == u"monthly")
        return KioskLog::presetRange(QStringLiteral("lastMonth"), today, firstDay);
    return KioskLog::presetRange(QStringLiteral("lastWeek"), today, firstDay);
}

void SelfCheck::checkReports(const QDateTime &now) {
    if (!m_settings.value("reportEmail").toBool() || !m_reportSending.isEmpty())
        return;
    if (m_reportRetry.isValid() && now < m_reportRetry)
        return;
    const QString frequency = m_settings.value("reportFrequency").toString();
    const auto [from, to] = reportPeriod(frequency, now.date(), QLocale().firstDayOfWeek());
    // Not before the hour chosen on the day after the period.
    if (now < QDateTime(to.addDays(1), QTime(m_settings.value("reportHour").toInt(), 0)))
        return;
    const QString key = frequency + u':' + from.toString(Qt::ISODate);
    QFile state(QDir(m_dataFolder).filePath("selfcheck-reports.json"));
    if (state.open(QIODevice::ReadOnly)
        && QJsonDocument::fromJson(state.readAll()).object().value("lastSent").toString() == key)
        return;
    sendReport(from, to, frequency == u"daily" ? QStringLiteral("hour") : QStringLiteral("day"), key);
}

void SelfCheck::sendReport(const QDate &from, const QDate &to, const QString &grouping, const QString &key) {
    const bool scheduled = !key.isEmpty();
    QStringList recipients;
    for (const QString &address : m_settings.value("reportTo").toString().split(u',', Qt::SkipEmptyParts))
        recipients.append(address.trimmed());
    if (recipients.isEmpty()) {
        setStatus(tr("Enter who gets the report emails in Self Check settings → Reports."));
        return;
    }
    if (m_settings.value("smtp").toMap().value("host").toString().isEmpty()) {
        setStatus(tr("Set up the mail server in Self Check settings → Email before sending reports."));
        return;
    }
    if (!loadSmtpPassword()) {
        setStatus(tr("Couldn't read the saved mail password from %1.").arg(credentialStoreName()));
        if (scheduled)
            m_reportRetry = QDateTime::currentDateTime().addSecs(3600);
        return;
    }
    const QVariantMap shown = m_log.report(from, to, grouping);
    const QLocale locale;
    const QString period = from == to ? locale.toString(from, QLocale::ShortFormat)
                                      : tr("%1 to %2").arg(locale.toString(from, QLocale::ShortFormat),
                                                           locale.toString(to, QLocale::ShortFormat));
    auto *client = new SmtpClient(smtpSettings(), m_smtpPassword, recipients,
                                  tr("Self Check report: %1, %2").arg(kioskName(), period),
                                  KioskLog::reportText(shown, kioskName()), this);
    if (scheduled)
        m_reportSending = key;
    else
        setStatus(tr("Sending the report…"), true);
    connect(client, &SmtpClient::finished, this, [this, key, scheduled](const QString &error) {
        if (scheduled) {
            m_reportSending.clear();
            if (!error.isEmpty()) {
                m_reportRetry = QDateTime::currentDateTime().addSecs(3600);
                setStatus(tr("The scheduled report wasn't sent: %1 STACKS tries again in an hour.").arg(error));
                return;
            }
            m_reportRetry = {};
            QSaveFile state(QDir(m_dataFolder).filePath("selfcheck-reports.json"));
            if (state.open(QIODevice::WriteOnly)) {
                state.write(QJsonDocument(QJsonObject{{"lastSent", key}}).toJson());
                state.commit();
            }
            return;
        }
        setStatus(error.isEmpty() ? tr("The mail server accepted the report.") : error);
    });
    client->start();
}
