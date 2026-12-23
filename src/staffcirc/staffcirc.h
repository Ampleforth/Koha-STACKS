#pragma once

#include "kohaclient.h"
#include "staffservice.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVariant>

// Staff Circ: the reader as the RFID pad of Koha's staff interface, through
// ByWater's Koha RFID plugin. Koha does the checking in and out; STACKS
// tells it which items are on the reader (StaffService, the local service the
// plugin looks for) and turns each item's security on or off when the plugin
// asks. The reader runs the Station's "circulate" task while Staff Circ is
// open, and can rewrite older tags as ISO 28560-2 first (circRetag).
//
// After Koha turns an item's security off or on, STACKS asks Koha's API
// (when Settings → Koha has a key) whether the item really was checked out or
// in: the plugin checks out even when the security change fails, and turns
// security off even when Koha then refuses the checkout.
//
// The Manual security toggle (`manual`) hides the reader from Koha: the plugin
// sees no items, so security can be turned on or off by hand without checking
// anything in or out. Items put on the reader meanwhile stay hidden from Koha
// until they're lifted off.
//
// Nothing about what was checked in or out is kept: the list shows what is on
// the reader now. Rewrites go to retag-log.csv like Retagger's.
class StaffCirc : public QObject {
    Q_OBJECT
    // "off" (the service couldn't start: see problem), "waiting" (no page has
    // asked lately), "connected" (Koha is reading the reader) or "closed"
    // (Staff Circ isn't open).
    Q_PROPERTY(QString kohaState READ kohaState NOTIFY kohaChanged)
    // The site of the page that asked last (an origin such as
    // https://staff.example.org); empty for a program on this computer.
    Q_PROPERTY(QString kohaSite READ kohaSite NOTIFY kohaChanged)
    // A site that asked but isn't allowed yet; empty when none waits.
    Q_PROPERTY(QString askingSite READ askingSite NOTIFY kohaChanged)
    // The sites allowed: the Koha staff address from Settings → Koha, then
    // the ones allowed here.
    Q_PROPERTY(QStringList sites READ sites NOTIFY kohaChanged)
    Q_PROPERTY(QString kohaSettingsSite READ kohaSettingsSite NOTIFY kohaChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY kohaChanged)
    Q_PROPERTY(int port READ port CONSTANT)
    // Whether Koha's API can be asked whether items were checked out or in.
    Q_PROPERTY(bool kohaChecks READ kohaChecks NOTIFY kohaChanged)
    // The items on the reader, one entry per item (tags without an item ID
    // each have their own): itemId, uids, tags, formatName, fromName,
    // outcome and message (as read), afi, secured (all its tags), mixed (some
    // of them), held (hidden from Koha), action ("checkout", "checkin" or
    // "manual": the last security change), actionOutcome, actionMessage, and
    // Koha's answer: koha ("checking", "out", "notOut", "in", "stillOut",
    // "error", or "unchecked" when nobody is signed in to Koha) with kohaText.
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    // The Manual security toggle window is open.
    Q_PROPERTY(bool manual READ manual WRITE setManual NOTIFY manualChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
    // `demo` shows Koha as connected from an example site, for --demo.
    explicit StaffCirc(bool demo = false, QObject *parent = nullptr);

    // Koha, as whoever is signed in there, for checking its answer.
    void setSession(KohaSession *session);
    // The app's settings: kohaUrl (always allowed) and staffCircSites.
    void configure(const QVariantMap &settings);
    // Staff Circ opened or closed: the service runs only while it's open.
    void open();
    void close();
    // The tags on the reader (Station::padChanged).
    void setPad(const QVariantList &tags);
    // A tag the reader read for Staff Circ (Station::tagFinished).
    void handleTag(const QVariantMap &result);
    // The reader's answer to a security request (Station::securitySet).
    void securitySet(const QVariantMap &result);
    StaffService *service() { return &m_service; }
    KohaClient *koha() { return &m_koha; }
    // Tests: the waits before each question to Koha's API.
    void setCheckDelays(const QList<int> &delays) { m_checkDelays = delays; }

    QString kohaState() const;
    QString kohaSite() const { return m_kohaSite; }
    QString askingSite() const { return m_asking; }
    QStringList sites() const;
    QString kohaSettingsSite() const { return m_kohaSettingsSite; }
    QString problem() const { return m_problem; }
    int port() const;
    bool kohaChecks() const { return m_demo || m_koha.signedIn(); }
    QVariantList items() const { return m_items; }
    bool manual() const { return m_manual; }
    void setManual(bool manual);
    QString status() const { return m_status; }

    // Lets the site in askingSite use the reader (saved), or turns it away
    // for this session.
    Q_INVOKABLE void allowSite();
    Q_INVOKABLE void refuseSite();
    // Forgets the sites allowed here (not the one in Settings → Koha).
    Q_INVOKABLE void forgetSites();
    // Turns the security of an item on the reader on or off by hand: nothing
    // is checked in or out.
    Q_INVOKABLE void setSecurity(const QString &itemId, bool secure);
    Q_INVOKABLE void setAllSecurity(bool secure);
    // The simulated reader: as if Koha checked in (secure) or out every item
    // it can see on the reader.
    Q_INVOKABLE void simulateKoha(bool secure);

signals:
    void kohaChanged();
    void itemsChanged();
    void manualChanged();
    void statusChanged();
    // For the reader: turn the security of `itemId` on or off; answered by
    // securitySet() with the same id.
    void securityRequested(int id, const QString &itemId, bool secure);
    // The sites allowed here changed: save them as staffCircSites.
    void sitesChanged(const QStringList &sites);
    // Worth a sound: `error` for security that didn't change, a tag that
    // failed, or an item without security that Koha didn't check out; a
    // notice otherwise.
    void alert(bool error);

private:
    struct Request {
        QString site;
        QString itemId;
        QString action; // checkout, checkin or manual
        bool simulated = false;
    };
    // Asking Koha's API whether an item was checked out or in.
    struct Check {
        QString action;
        QString state;
        QString message;
        int asked = 0;
        int generation = 0;
        bool done = false;
        bool simulated = false;
    };

    void contacted(const QString &origin);
    void refused(const QString &origin);
    void updateService();
    void rebuild();
    void forgetLifted();
    QSet<QString> onReader() const;
    void startCheck(const QString &itemId, const QString &action, bool simulated);
    void scheduleCheck(const QString &itemId);
    void askKoha();
    void kohaAnswered(const QString &barcode, bool found, bool out, const QString &error);
    static QString kohaText(const Check &check);
    void report(const QString &message);

    bool m_demo = false;
    bool m_open = false;
    bool m_manual = false;
    StaffService m_service;
    KohaClient m_koha;
    QTimer m_tick;
    QString m_kohaSettingsSite;
    QStringList m_allowed;   // allowed here (saved as staffCircSites)
    QStringList m_refused;   // turned away this session
    QString m_asking;
    QString m_kohaSite;
    qint64 m_lastContact = 0;
    QString m_problem;
    QVariantList m_tags;     // as the Station sent them
    QVariantList m_items;
    // When each item was last known to be on the reader: kept a moment after
    // it's lifted, so a tag missed for one read doesn't lose its state.
    QHash<QString, qint64> m_lastSeen;
    QSet<QString> m_held;    // hidden from Koha until lifted off
    QHash<QString, QVariantMap> m_last; // the last security change per item
    QHash<QString, Check> m_checks;
    QStringList m_checkQueue;
    QString m_checking;      // the item Koha is being asked about
    int m_checkingGeneration = 0;
    int m_generation = 0;
    QList<int> m_checkDelays{2000, 3000, 5000, 10000, 10000};
    // Security requests waiting for the reader.
    QHash<int, Request> m_requests;
    int m_localId = 0;
    QString m_status;
};
