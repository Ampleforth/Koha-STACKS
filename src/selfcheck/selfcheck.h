#pragma once

#include "eventsfeed.h"
#include "kiosklock.h"
#include "kiosklog.h"
#include "sipclient.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QSizeF>
#include <QTimer>
#include <QUrl>
#include <QVariant>

class CredentialStore;
class QPrinter;

// Self Check: the reader and a barcode scanner as a self-checkout kiosk.
// Patrons sign in with their library card (and PIN), check items out over
// SIP2, see their loans, holds ready and fines, renew, and take a printed or
// emailed receipt. While nobody uses it, the welcome screen lists the
// library's upcoming events, and after a while a slideshow of them (or of a
// folder of pictures) fills the screen.
//
// The kiosk is left only with the staff exit keys followed by the staff PIN,
// so it doesn't start until a staff PIN is set.
//
// What the kiosk does goes in its log (KioskLog), for Kiosk Stats and the
// report emails it can send staff daily, weekly or monthly.
//
// Settings are in selfcheck.json in the data folder; the SIP2 and mail
// passwords only in the credential store, and the staff PIN only as a salted
// hash. Nothing that identifies a patron is kept or logged: a session's
// details are forgotten when it ends.
class SelfCheck : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(bool sipPasswordSaved READ sipPasswordSaved NOTIFY settingsChanged)
    Q_PROPERTY(bool smtpPasswordSaved READ smtpPasswordSaved NOTIFY settingsChanged)
    Q_PROPERTY(bool staffPinSet READ staffPinSet NOTIFY settingsChanged)
    // Messages for the settings pages: saved, a test's result and so on.
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool testing READ testing NOTIFY statusChanged)
    // The kiosk is running.
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    // "welcome", "pin", "signingIn", "session", "receipt" or "goodbye".
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // What the patron should know now: a card that wasn't found, a tag that
    // couldn't be read, how the receipt went.
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    // name, card (all but the last four characters hidden), email (hidden
    // the same way; empty when there's none), canCheckout, screenMessage,
    // holdsReady, overdue, loans, fines (text, empty when nothing is owed).
    Q_PROPERTY(QVariantMap patron READ patron NOTIFY patronChanged)
    // This session's items: itemId, title, due, status ("checking", "out" or
    // "refused"), message, rfid, security ("", "pending", "off" or "failed").
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(int checkedOut READ checkedOut NOTIFY itemsChanged)
    // An item is still being checked out, or its security turned off: the
    // session can't end yet.
    Q_PROPERTY(bool busy READ busy NOTIFY itemsChanged)
    // The patron's account: loading, loans [itemId, title, due, overdue,
    // renewing, renewMessage, renewed], holds [title], fines [text], error.
    Q_PROPERTY(QVariantMap account READ account NOTIFY accountChanged)
    // The session is about to time out.
    Q_PROPERTY(bool warning READ warning NOTIFY warningChanged)
    Q_PROPERTY(int warningSeconds READ warningSeconds CONSTANT)
    Q_PROPERTY(EventsFeed *events READ events CONSTANT)
    // The screensaver's pictures from the chosen folder, as file URLs.
    Q_PROPERTY(QStringList slideImages READ slideImages NOTIFY slideImagesChanged)
    // The name reports give this kiosk: the setting, or the computer's name.
    Q_PROPERTY(QString kioskName READ kioskName NOTIFY settingsChanged)
    Q_PROPERTY(QString logPath READ logPath CONSTANT)
    // The library's logo for the kiosk (a file URL), or empty.
    Q_PROPERTY(QUrl logo READ logo NOTIFY settingsChanged)
    // Windows: how many of the Windows key's shortcuts, Ctrl+Alt+Delete's
    // Lock, Switch user, Sign out, Change password and Task Manager, and
    // touchscreen gestures are off, 0 to
    // windowsOptionsAll; -1 elsewhere. See KioskLock.
    Q_PROPERTY(int windowsOptionsOff READ windowsOptionsOff NOTIFY windowsOptionsChanged)
    Q_PROPERTY(int windowsOptionsAll READ windowsOptionsAll CONSTANT)

public:
    explicit SelfCheck(const QString &dataFolder, QObject *parent = nullptr, CredentialStore *credentials = nullptr);
    ~SelfCheck() override;

    static QVariantMap defaultSettings();

    QVariantMap settings() const;
    bool sipPasswordSaved() const { return m_sipPasswordSaved; }
    bool smtpPasswordSaved() const { return m_smtpPasswordSaved; }
    bool staffPinSet() const;
    QString status() const { return m_status; }
    bool testing() const { return m_testing; }
    bool running() const { return m_running; }
    int windowsOptionsOff() const { return KioskLock::windowsOptionsOff(); }
    int windowsOptionsAll() const { return KioskLock::WindowsOptions; }
    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QVariantMap patron() const { return m_patron; }
    QVariantList items() const;
    int checkedOut() const;
    bool busy() const;
    QVariantMap account() const { return m_account; }
    bool warning() const { return m_warning; }
    int warningSeconds() const { return m_warningMs / 1000; }
    EventsFeed *events() { return &m_events; }
    QStringList slideImages() const { return m_slideImages; }
    QString kioskName() const;
    QString logPath() const { return m_log.path(); }
    QUrl logo() const;

    // Settings pages. Each saves its own part and reports in status.
    // Kiosk, events, screensaver and receipt options (not the passwords).
    Q_INVOKABLE bool saveSettings(const QVariantMap &settings);
    // host, port, tls, checksum, institution, username, location, password
    // (empty: keep the saved one).
    Q_INVOKABLE bool saveSip(const QVariantMap &settings);
    Q_INVOKABLE bool forgetSipPassword();
    // host, port, security, username, from, fromName, password (empty: keep).
    Q_INVOKABLE bool saveSmtp(const QVariantMap &settings);
    Q_INVOKABLE bool forgetSmtpPassword();
    // The staff PIN: 4 to 12 digits. There's always one once set.
    Q_INVOKABLE bool setStaffPin(const QString &pin);
    // False while no staff PIN is set.
    Q_INVOKABLE bool checkStaffPin(const QString &pin) const;
    Q_INVOKABLE void testSip();
    Q_INVOKABLE void testEmail(const QString &to);
    Q_INVOKABLE QStringList printers() const;
    // The logo is copied into the data folder, so the kiosk doesn't depend
    // on the file it came from.
    Q_INVOKABLE bool setLogo(const QUrl &file);
    Q_INVOKABLE void removeLogo();
    // Turns the Windows key's shortcuts, Ctrl+Alt+Delete's options and touch gestures off for this Windows
    // user (off), or restores them, for good. Windows asks for administrator
    // permission. Reports in status.
    Q_INVOKABLE void setWindowsOptionsOff(bool off);
    // A key and its modifiers as settings write them, such as "Ctrl+Alt+F2".
    Q_INVOKABLE QString keyText(int key, int modifiers) const;
    Q_INVOKABLE void refreshSlides();
    Q_INVOKABLE void refreshEvents();

    // Kiosk Stats: a report for the days from `from` to `to` (ISO dates),
    // grouped by "hour", "day", "week" or "month" (see KioskLog::report).
    Q_INVOKABLE QVariantMap report(const QString &from, const QString &to, const QString &grouping) const;
    // A preset's days as {from, to} (see KioskLog::presetRange).
    Q_INVOKABLE QVariantMap presetRange(const QString &preset) const;
    // Saves the report as CSV; reports in status.
    Q_INVOKABLE bool exportReport(const QUrl &file, const QString &from, const QString &to, const QString &grouping);
    // Emails the report to the report recipients now.
    Q_INVOKABLE void emailReport(const QString &from, const QString &to, const QString &grouping);
    // Sends the scheduled report when one is due (exposed for the tests).
    void checkReports(const QDateTime &now = QDateTime::currentDateTime());
    // The period the scheduled report covers when sent at `now`, and the key
    // it's remembered by once sent.
    static QPair<QDate, QDate> reportPeriod(const QString &frequency, const QDate &today, Qt::DayOfWeek firstDay);

    // The kiosk (Backend starts and stops it with the page). start() refuses,
    // saying why in status, while SIP2 or the staff PIN isn't set up.
    bool start();
    void stop();
    // Why the kiosk can't start yet; empty when it can.
    Q_INVOKABLE QString notReady() const;
    // The patron's card, typed or scanned.
    Q_INVOKABLE void cardEntered(const QString &card);
    Q_INVOKABLE void pinEntered(const QString &pin);
    // Back to the welcome screen without signing in.
    Q_INVOKABLE void cancel();
    // An item's barcode, scanned or typed.
    Q_INVOKABLE void itemEntered(const QString &barcode);
    Q_INVOKABLE void loadAccount();
    Q_INVOKABLE void renew(const QString &itemId);
    // The patron is done: the receipt choice, or goodbye.
    Q_INVOKABLE void finish();
    // "print", "email" or "none".
    Q_INVOKABLE void receipt(const QString &how);
    // Someone touched the screen or typed: the session and screensaver wait.
    Q_INVOKABLE void activity();
    Q_INVOKABLE void clearMessage();

    // The tags on the reader (Station::padChanged) and the answers to
    // security requests (Station::securitySet).
    void setPad(const QVariantList &tags);
    void securitySet(const QVariantMap &result);

    // The receipt, as text (email) and HTML (print); exposed for the tests.
    // `logoSize` (in 96 dpi pixels), when valid, puts the picture named
    // ReceiptLogo at the top.
    QString receiptText() const;
    QString receiptHtml(const QSizeF &logoSize = {}) const;
    static constexpr const char *ReceiptLogo = "stacks-receipt-logo";
    // Prints the receipt on `printer`, as wide as its paper and only as long
    // as the receipt, so a roll printer doesn't feed a whole page.
    bool printReceiptOn(QPrinter &printer) const;
    SipClient *sip() { return &m_sip; }
    KioskLock *lock() { return &m_lock; }
    // Tests: shorter waits.
    void setTimeouts(int sessionMs, int warningMs, int goodbyeMs);
    static QString maskedCard(const QString &card);
    static QString maskedEmail(const QString &email);
    // A SIP date ("20261231    235900") as the patron reads it; anything
    // else as it is. `date` gets the date when there is one.
    static QString dueText(const QString &sipDate, QDate *date = nullptr);

signals:
    void settingsChanged();
    void statusChanged();
    void runningChanged();
    void stateChanged();
    void messageChanged();
    void patronChanged();
    void itemsChanged();
    void accountChanged();
    void warningChanged();
    void slideImagesChanged();
    void windowsOptionsChanged();
    // Someone used the kiosk (for the screensaver).
    void activitySeen();
    // For the reader: turn an item's security on or off; answered by
    // securitySet() with the same id.
    void securityRequested(int id, const QString &itemId, bool secure);
    // "success" for an item checked out or renewed, "error" for one that wasn't.
    void sound(const QString &name);

private:
    struct Item {
        QString itemId;
        QString title;
        QString due;
        QString status;
        QString message;
        bool rfid = false;
        QString security;
        int securityTries = 0;
    };

    bool writeSettings(const QVariantMap &settings);
    void loadSecrets();
    void configureFeed();
    void setStatus(const QString &status, bool testing = false);
    void setState(const QString &state);
    void setMessage(const QString &message);
    void setWarning(bool warning);
    void signIn();
    void checkout(const QString &itemId, bool rfid);
    void processPad();
    // `again`: another try after a failure, not a fresh start.
    void requestSecurity(const QString &itemId, bool again = false);
    void endSession(bool timedOut = false);
    void log(const QString &action, const QString &item = {}, const QString &title = {}, const QString &detail = {});
    void sendReport(const QDate &from, const QDate &to, const QString &grouping, const QString &key);
    bool loadSmtpPassword();
    void clearSession();
    void restartIdle();
    Item *itemNamed(const QString &itemId);
    void removeItem(const QString &itemId);
    bool accountCurrent(int session, int account) const;
    void loadLoans(const QStringList &barcodes, int index, int session, int account);
    void loadHolds(const QStringList &holds, int index, int session, int account);
    void loadFines(int session, int account);
    void accountFailed(const QString &error);
    bool readSecret(const QString &service, const QString &account, QString *secret);
    void configureSip();
    QVariantMap smtpSettings() const;
    void sendReceipt(const QString &to);
    bool printReceipt();

    QString m_dataFolder;
    CredentialStore &m_credentials;
    QVariantMap m_settings;
    QString m_sipPassword;
    QString m_smtpPassword;
    bool m_sipPasswordSaved = false;
    bool m_smtpPasswordSaved = false;
    QString m_status;
    bool m_testing = false;
    SipClient m_sip;
    EventsFeed m_events;
    KioskLock m_lock;
    KioskLog m_log;
    QStringList m_slideImages;
    QTimer m_reportTimer;
    QString m_reportSending;   // the scheduled report being sent
    QDateTime m_reportRetry;   // after a failure, not before this

    bool m_running = false;
    QString m_state = QStringLiteral("welcome");
    QString m_message;
    // The session: the card and PIN only until it ends.
    QString m_card;
    QString m_pin;
    QString m_email;
    QString m_sessionCode;     // ties a visit's log lines together
    int m_pinAttempts = 0;
    QVariantMap m_patron;
    QList<Item> m_items;
    QVariantMap m_account;
    QSet<QString> m_onPad;
    QSet<QString> m_unreadable;
    QHash<int, QString> m_securityRequests;
    int m_nextSecurityId = 1;
    int m_generation = 0;
    int m_accountGeneration = 0;
    bool m_warning = false;
    QTimer m_idle;
    QTimer m_warningTimer;
    QTimer m_goodbye;
    int m_sessionMs = 60000;
    int m_warningMs = 20000;
    int m_goodbyeMs = 6000;
    bool m_customTimeouts = false;
};
