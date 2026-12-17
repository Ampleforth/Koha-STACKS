#pragma once

#include "inventorydata.h"
#include "inventorymodel.h"
#include "kohaclient.h"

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
class Inventory : public QObject {
    Q_OBJECT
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

public:
    // `demo` pulls a made-up report instead of asking Koha.
    explicit Inventory(const QString &dataFolder, bool demo = false, QObject *parent = nullptr);

    // Koha connection (kohaUrl, kohaClientId, kohaClientSecret, the secret
    // already readable) and problem rules (problem...).
    void configure(const QVariantMap &settings);
    KohaClient *client() { return &m_client; }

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
    // list: "missing", "problems", "unknown" or "found".
    Q_INVOKABLE bool exportList(const QString &list, const QUrl &file);
    // All four lists into a folder, named after the date and the report.
    Q_INVOKABLE bool exportAll(const QUrl &folder);
    Q_INVOKABLE QString suggestedFileName(const QString &list) const;
    // Ends this inventory; its files are kept as the "previous" inventory.
    Q_INVOKABLE void discard();
    // For the simulated reader: a barcode from the report of the given kind
    // ("shelf": expected and not yet scanned, "problem": an item with a
    // problem status, "unknown": not in the report).
    Q_INVOKABLE QString sampleBarcode(const QString &kind) const;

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
    // A new report is ready: the reader should read every tag again.
    void reportReady();
    // list: "found", "problems", "unknown", or "failed" when the reader
    // couldn't read the tag; repeat when it was already scanned.
    void scanned(const QString &list, bool repeat);

private:
    struct Scan {
        QString time;
        QString source; // "reader" or "keyboard"
        QString itemId; // as read; empty for an unreadable tag
        QString uid;
        QString format;
        QString note;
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
    // Returns the list the scan went to.
    QString apply(const Scan &scan, bool log);
    void rebuild();
    void updateCounts();
    bool isProblem(int item) const;
    QString statusText(const QString &list, const inventory::Item *item, const Scan *scan) const;
    QVariant value(const QString &list, const InventoryModel::Row &row, int role) const;
    QStringList exportHeader(const QString &list) const;
    QStringList exportRow(const QString &list, const InventoryModel::Row &row) const;
    InventoryModel *model(const QString &list);
    void useItems(const QList<inventory::Item> &items);
    QVariantMap describeScan(const QString &list, int item, int scan, bool repeat) const;
    void demoOptions();
    QList<inventory::Item> demoItems(const inventory::Scope &scope) const;

    QString m_dataFolder;
    bool m_demo = false;
    KohaClient m_client;  // pulls
    KohaClient m_lookup;  // options and connection tests, alongside a pull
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
};
