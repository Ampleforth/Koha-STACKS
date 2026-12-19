#pragma once

#include "inventorydata.h"
#include "inventorymodel.h"
#include "kohaclient.h"
#include "shelforder.h"

#include <QHash>
#include <QObject>
#include <QUrl>
#include <QVariantMap>

// A shelf inventory: one report pulled from Koha, then every scan (a tag the
// reader read, or a barcode typed or scanned) checked against it here, with
// no further Koha requests. Items are sorted into four lists: missing
// (expected on the shelf, not scanned), problems (scanned, but Koha's status
// says something is wrong, plus tags with no readable item ID), not in the
// report (scanned item IDs the report doesn't have) and found.
//
// The report and the scans are saved in <data folder>/inventory as they
// happen, so an inventory carries on after the app is closed.
//
// Shelf Order is a second Inventory in its own folder (shelf-order): the same
// report and scans, but each scan is judged by its place along the shelf
// (the sequence and misplaced lists) rather than by what's missing.
class Inventory : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool shelfOrder READ isShelfOrder CONSTANT)
    // "empty", "pulling" or "ready"
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(int pullDone READ pullDone NOTIFY progressChanged)
    Q_PROPERTY(int pullTotal READ pullTotal NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(QVariantMap scope READ scopeMap NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap lastScope READ lastScope NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY countsChanged)
    Q_PROPERTY(QVariantMap lastScan READ lastScan NOTIFY lastScanChanged)
    // "", "loading", "ready" or "failed"
    Q_PROPERTY(QString optionsState READ optionsState NOTIFY optionsChanged)
    Q_PROPERTY(QString optionsMessage READ optionsMessage NOTIFY optionsChanged)
    Q_PROPERTY(QVariantMap options READ options NOTIFY optionsChanged)
    Q_PROPERTY(QString testResult READ testResult NOTIFY testResultChanged)
    Q_PROPERTY(bool kohaConfigured READ kohaConfigured NOTIFY configuredChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(InventoryModel *missing READ missing CONSTANT)
    Q_PROPERTY(InventoryModel *problems READ problems CONSTANT)
    Q_PROPERTY(InventoryModel *unknown READ unknown CONSTANT)
    Q_PROPERTY(InventoryModel *found READ found CONSTANT)
    // Shelf Order: every scan, and the ones out of call number order.
    Q_PROPERTY(InventoryModel *sequence READ sequence CONSTANT)
    Q_PROPERTY(InventoryModel *misplaced READ misplaced CONSTANT)
    // Updating Last seen in Koha: enabled, updated, waiting, skipped, working
    // (a request is on its way) and problem (why updates stopped).
    Q_PROPERTY(QVariantMap lastSeen READ lastSeenStatus NOTIFY lastSeenChanged)

public:
    enum class Mode { Inventory, ShelfOrder };

    // `demo` pulls a made-up report instead of asking Koha.
    explicit Inventory(const QString &dataFolder, bool demo = false, QObject *parent = nullptr,
                       Mode mode = Mode::Inventory);

    // Koha connection (kohaUrl, kohaClientId, kohaClientSecret, the secret
    // already readable), problem rules (problem..., afiLoan), Last seen
    // updates (kohaUpdateLastSeen) and the sweep direction (shelfRightToLeft).
    void configure(const QVariantMap &settings);
    bool isShelfOrder() const { return m_mode == Mode::ShelfOrder; }
    KohaClient *client() { return &m_client; }
    KohaClient *updater() { return &m_updater; }

    QString state() const { return m_state; }
    int pullDone() const { return m_pullDone; }
    int pullTotal() const { return m_pullTotal; }
    QString message() const { return m_message; }
    QVariantMap scopeMap() const { return m_state == u"empty" ? QVariantMap() : m_scope.toMap(); }
    QVariantMap lastScope() const { return m_lastScope; }
    QVariantMap counts() const { return m_counts; }
    QVariantMap lastScan() const { return m_lastScan; }
    QString optionsState() const { return m_optionsState; }
    QString optionsMessage() const { return m_optionsMessage; }
    QVariantMap options() const { return m_options; }
    QString testResult() const { return m_testResult; }
    bool kohaConfigured() const { return m_demo || m_client.configured(); }
    QString search() const { return m_search; }
    void setSearch(const QString &text);
    InventoryModel *missing() { return &m_missing; }
    InventoryModel *problems() { return &m_problems; }
    InventoryModel *unknown() { return &m_unknown; }
    InventoryModel *found() { return &m_found; }
    InventoryModel *sequence() { return &m_sequence; }
    InventoryModel *misplaced() { return &m_misplaced; }
    QVariantMap lastSeenStatus() const;

    // A reader result from the station's inventory task.
    void handleTag(const QVariantMap &result);

    // Everything the inventory form offers; `locationsOnly` refreshes just the
    // shelving locations, which Koha can limit to some libraries.
    Q_INVOKABLE void loadOptions(const QString &library, bool locationsOnly = false);
    Q_INVOKABLE void pull(const QVariantMap &scope);
    Q_INVOKABLE void cancelPull();
    Q_INVOKABLE void testConnection();
    // A barcode typed or scanned with a barcode scanner.
    Q_INVOKABLE void addBarcode(const QString &barcode);
    // list: "missing", "problems", "unknown", "found", "scanned" (every
    // scan, oldest first), or for Shelf Order "sequence" and "misplaced".
    Q_INVOKABLE bool exportList(const QString &list, const QUrl &file);
    // The reports into a folder, named after the date and the report:
    // missing, problems and scanned; for Shelf Order misplaced, not in the
    // report and the whole sweep.
    Q_INVOKABLE bool exportAll(const QUrl &folder);
    Q_INVOKABLE QString suggestedFileName(const QString &list) const;
    // Ends this inventory; its files are kept as the "previous" inventory.
    Q_INVOKABLE void discard();
    // Shelf Order: forget the scans and start along the shelves again with
    // the same report.
    Q_INVOKABLE void newSweep();
    // After Last seen updates stopped on a problem.
    Q_INVOKABLE void retryLastSeen();
    // For the simulated reader: a barcode from the report of the given kind
    // ("shelf": expected and not yet scanned, for Shelf Order the next one
    // along; "problem": an item with a problem status; "misplaced": one from
    // elsewhere on the shelves; "unknown": not in the report).
    Q_INVOKABLE QString sampleBarcode(const QString &kind) const;
    // The made-up items --demo reports come from, for Tag Writer's demo.
    static QList<inventory::Item> demoCatalog() { return demoItems({}); }

signals:
    void stateChanged();
    void progressChanged();
    void messageChanged();
    void countsChanged();
    void lastScanChanged();
    void optionsChanged();
    void testResultChanged();
    void configuredChanged();
    void searchChanged();
    void lastSeenChanged();
    // A new report or sweep: the reader should read every tag again.
    void reportReady();
    // list: "found", "problems", "unknown", or "failed" when the reader
    // couldn't read the tag; repeat when it was already scanned. Shelf
    // Order's lists: "order", "misplaced" (this scan or one before it is out
    // of place), "unknown", "nocall" and "problems" (no item ID).
    void scanned(const QString &list, bool repeat);

private:
    struct Scan {
        QString time;
        QString source; // "reader" or "keyboard"
        QString itemId; // as read; empty for an unreadable tag
        QString uid;
        QString format;
        QString note;
        int afi = -1;      // the tag's AFI when the reader read it
        qint64 round = -1; // the reader round that first saw the tag
    };

    QString folder() const;
    QString reportPath() const;
    QString scansPath() const;
    void setState(const QString &state);
    void setMessage(const QString &message);
    void load();
    bool saveReport();
    void archive();
    void appendScanLog(const Scan &scan);
    bool writeScanLogHeader();
    // Returns the list the scan went to.
    QString apply(const Scan &scan, bool log);
    void rebuild();
    void updateCounts();
    // `scan` is the item's scan, for the security check; null skips it.
    bool isProblem(int item, const Scan *scan) const;
    QString securityProblem(int item, const Scan *scan) const;
    int itemOf(const Scan &scan) const;
    // "found", "problems" or "unknown"
    QString listOf(int scan) const;
    QString statusText(const QString &list, const inventory::Item *item, const Scan *scan) const;
    // Shelf Order
    void analyseShelf();
    QString shelfKind(int scan) const;
    QString shelfStatus(int scan) const;
    QString shelfName(int scan) const;
    // Last seen in Koha
    void queueLastSeen(int item);
    void queueScanned();
    void nextLastSeen();
    void recordLastSeen(int item, const QString &skipped, bool save = true);
    void resetLastSeen();
    void loadLastSeen();
    QString lastSeenText(int item) const;
    QVariant value(const QString &list, const InventoryModel::Row &row, int role) const;
    QStringList exportHeader(const QString &list) const;
    QStringList exportRow(const QString &list, const InventoryModel::Row &row) const;
    InventoryModel *model(const QString &list);
    void useItems(const QList<inventory::Item> &items);
    QVariantMap describeScan(const QString &list, int item, int scan, bool repeat) const;
    void demoOptions();
    static QList<inventory::Item> demoItems(const inventory::Scope &scope);

    QString m_dataFolder;
    bool m_demo = false;
    Mode m_mode = Mode::Inventory;
    KohaClient m_client;  // pulls
    KohaClient m_lookup;  // options and connection tests, alongside a pull
    KohaClient m_updater; // Last seen updates
    inventory::Rules m_rules;
    inventory::Scope m_scope;
    inventory::Scope m_pending; // what is being pulled
    QVariantMap m_lastScope;
    QList<inventory::Item> m_items;
    QList<int> m_shelfOrder;            // item indexes in shelf order
    QHash<QString, int> m_byBarcode;    // normalized barcode -> item
    QHash<int, int> m_scanOf;           // item -> its first scan
    QHash<QString, int> m_unknownScans; // normalized barcode -> scan
    QHash<QString, int> m_unreadable;   // UID -> scan
    QList<Scan> m_scans;
    QString m_state = QStringLiteral("empty");
    int m_pullDone = 0;
    int m_pullTotal = 0;
    QString m_message;
    QVariantMap m_counts;
    QVariantMap m_lastScan;
    QString m_optionsState;
    QString m_optionsMessage;
    QVariantMap m_options;
    QString m_testResult;
    QString m_search;
    InventoryModel m_missing;
    InventoryModel m_problems;
    InventoryModel m_unknown;
    InventoryModel m_found;
    InventoryModel m_sequence;
    InventoryModel m_misplaced;
    bool m_rightToLeft = false;
    QList<shelforder::Verdict> m_verdicts; // by scan
    bool m_updateLastSeen = false;
    QList<int> m_seenQueue;          // items waiting for their Last seen update
    QHash<int, QString> m_seenDone;  // item -> empty when updated, else why it was skipped
    int m_seenCurrent = -1;          // the item being updated
    QString m_seenProblem;           // why updates stopped
};
