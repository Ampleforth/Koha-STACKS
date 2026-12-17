#include "inventory.h"

#include "tagformats.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>
#include <QTimer>
#include <algorithm>
#include <numeric>

using inventory::Item;
using Row = InventoryModel::Row;

namespace {

constexpr int ReportFormat = 1;
const QStringList ScanColumns{"time", "source", "item_id", "uid", "format", "note"};
const QStringList Lists{"missing", "problems", "unknown", "found"};

QString now() { return QDateTime::currentDateTime().toString(Qt::ISODate); }

// One line written by inventory::csvLine (no line breaks inside fields).
QStringList parseCsvLine(const QString &line) {
    QStringList fields;
    QString field;
    bool quoted = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (quoted) {
            if (c == u'"' && i + 1 < line.size() && line.at(i + 1) == u'"') {
                field += u'"';
                ++i;
            } else if (c == u'"') {
                quoted = false;
            } else {
                field += c;
            }
        } else if (c == u'"') {
            quoted = true;
        } else if (c == u',') {
            fields.append(field);
            field.clear();
        } else {
            field += c;
        }
    }
    fields.append(field);
    return fields;
}

bool sameRules(const inventory::Rules &a, const inventory::Rules &b) {
    return a.withdrawn == b.withdrawn && a.lost == b.lost && a.checkedOut == b.checkedOut && a.damaged == b.damaged
        && a.notForLoan == b.notForLoan && a.restricted == b.restricted && a.otherLibrary == b.otherLibrary
        && a.outOfRange == b.outOfRange && a.temporaryLocation == b.temporaryLocation;
}

QString callNumberText(const Item &item) {
    QString text = item.callNumber;
    if (!item.volume.isEmpty())
        text += u' ' + item.volume;
    if (!item.copyNumber.isEmpty() && item.copyNumber != u"1")
        text += QCoreApplication::translate("Inventory", " c.%1").arg(item.copyNumber);
    return text.trimmed();
}

QString orCode(const QString &name, const QString &code) { return name.isEmpty() ? code : name; }

} // namespace

Inventory::Inventory(const QString &dataFolder, bool demo, QObject *parent)
    : QObject(parent), m_dataFolder(dataFolder), m_demo(demo),
      m_missing(QStringLiteral("missing"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }),
      m_problems(QStringLiteral("problems"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }),
      m_unknown(QStringLiteral("unknown"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }),
      m_found(QStringLiteral("found"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }) {
    connect(&m_client, &KohaClient::progress, this, [this](int done, int total) {
        m_pullDone = done;
        m_pullTotal = total;
        emit progressChanged();
    });
    connect(&m_client, &KohaClient::itemsReady, this, &Inventory::useItems);
    connect(&m_client, &KohaClient::failed, this, [this](const QString &message) {
        setState(m_items.isEmpty() ? QStringLiteral("empty") : QStringLiteral("ready"));
        setMessage(message);
    });
    connect(&m_lookup, &KohaClient::tested, this, [this](bool, const QString &message) {
        m_testResult = message;
        emit testResultChanged();
    });
    connect(&m_lookup, &KohaClient::optionsReady, this, [this](const QVariantMap &options) {
        for (auto it = options.cbegin(); it != options.cend(); ++it)
            m_options.insert(it.key(), it.value());
        m_optionsState = QStringLiteral("ready");
        m_optionsMessage.clear();
        emit optionsChanged();
    });
    connect(&m_lookup, &KohaClient::failed, this, [this](const QString &message) {
        m_optionsState = QStringLiteral("failed");
        m_optionsMessage = message;
        emit optionsChanged();
    });
    load();
}

void Inventory::configure(const QVariantMap &settings) {
    const bool wasConfigured = kohaConfigured();
    const KohaClient::Config config{settings.value("kohaUrl").toString(), settings.value("kohaClientId").toString(),
                                    settings.value("kohaClientSecret").toString()};
    m_client.setConfig(config);
    m_lookup.setConfig(config);
    if (wasConfigured != kohaConfigured())
        emit configuredChanged();
    const inventory::Rules rules = inventory::Rules::fromMap(settings);
    if (!sameRules(rules, m_rules)) {
        m_rules = rules;
        rebuild();
    }
}

// The demo keeps its made-up inventory apart, so it never touches a real one.
QString Inventory::folder() const {
    return QDir(m_dataFolder).filePath(m_demo ? QStringLiteral("inventory-demo") : QStringLiteral("inventory"));
}
QString Inventory::reportPath() const { return QDir(folder()).filePath(QStringLiteral("report.json")); }
QString Inventory::scansPath() const { return QDir(folder()).filePath(QStringLiteral("scans.csv")); }

void Inventory::setState(const QString &state) {
    if (state == m_state)
        return;
    m_state = state;
    emit stateChanged();
}

void Inventory::setMessage(const QString &message) {
    m_message = message;
    emit messageChanged();
}

void Inventory::setSearch(const QString &text) {
    if (text == m_search)
        return;
    m_search = text;
    for (InventoryModel *list : {&m_missing, &m_problems, &m_unknown, &m_found})
        list->setFilter(text);
    emit searchChanged();
}

InventoryModel *Inventory::model(const QString &list) {
    if (list == u"missing")
        return &m_missing;
    if (list == u"problems")
        return &m_problems;
    if (list == u"unknown")
        return &m_unknown;
    if (list == u"found")
        return &m_found;
    return nullptr;
}

// ---- Saved state -----------------------------------------------------------

void Inventory::load() {
    QFile last(QDir(folder()).filePath(QStringLiteral("last-scope.json")));
    if (last.open(QIODevice::ReadOnly))
        m_lastScope = QJsonDocument::fromJson(last.readAll()).object().toVariantMap();

    QFile report(reportPath());
    if (!report.open(QIODevice::ReadOnly)) {
        rebuild();
        return;
    }
    const QJsonObject json = QJsonDocument::fromJson(report.readAll()).object();
    if (json.value("format").toInt() != ReportFormat) {
        setMessage(tr("The saved inventory couldn't be read. Pull a new report."));
        rebuild();
        return;
    }
    m_scope = inventory::Scope::fromJson(json.value("scope").toObject());
    QList<Item> items;
    const QJsonArray list = json.value("items").toArray();
    items.reserve(list.size());
    for (const QJsonValue &value : list)
        items.append(Item::fromJson(value.toObject()));
    m_items = items;
    m_byBarcode.clear();
    for (int i = 0; i < m_items.size(); ++i)
        if (!m_items[i].barcode.isEmpty())
            m_byBarcode.insert(inventory::normalizeBarcode(m_items[i].barcode), i);
    m_shelfOrder.resize(m_items.size());
    std::iota(m_shelfOrder.begin(), m_shelfOrder.end(), 0);
    std::stable_sort(m_shelfOrder.begin(), m_shelfOrder.end(),
                     [this](int a, int b) { return inventory::shelfOrder(m_items[a], m_items[b]); });

    QFile scans(scansPath());
    if (scans.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&scans);
        in.readLine(); // header
        while (!in.atEnd()) {
            const QStringList fields = parseCsvLine(in.readLine());
            if (fields.size() < ScanColumns.size())
                continue;
            apply(Scan{fields[0], fields[1], fields[2], fields[3], fields[4], fields[5]}, false);
        }
    }
    m_state = QStringLiteral("ready");
    rebuild();
}

bool Inventory::saveReport() {
    QDir().mkpath(folder());
    QJsonArray items;
    for (const Item &item : std::as_const(m_items))
        items.append(item.toJson());
    QSaveFile file(reportPath());
    const QJsonObject json{{"format", ReportFormat}, {"scope", m_scope.toJson()}, {"items", items}};
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(json).toJson(QJsonDocument::Compact)) < 0
        || !file.commit())
        return false;
    QSaveFile scans(scansPath());
    if (!scans.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    scans.write((ScanColumns.join(u',') + u'\n').toUtf8());
    return scans.commit();
}

// The previous inventory's files stay until the next one is archived.
void Inventory::archive() {
    const QDir dir(folder());
    for (const QString &name : {QStringLiteral("report"), QStringLiteral("scans")}) {
        const QString extension = name == u"report" ? QStringLiteral(".json") : QStringLiteral(".csv");
        const QString current = dir.filePath(name + extension);
        if (!QFileInfo::exists(current))
            continue;
        const QString previous = dir.filePath(name + QStringLiteral("-previous") + extension);
        QFile::remove(previous);
        QFile::rename(current, previous);
    }
}

void Inventory::appendScanLog(const Scan &scan) {
    QDir().mkpath(folder());
    QFile file(scansPath());
    const bool fresh = !file.exists() || file.size() == 0;
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream out(&file);
    if (fresh)
        out << ScanColumns.join(u',') << "\n";
    out << inventory::csvLine({scan.time, scan.source, scan.itemId, scan.uid, scan.format, scan.note}) << "\n";
}

// ---- Pulling a report ------------------------------------------------------

void Inventory::loadOptions(const QString &library, bool locationsOnly) {
    if (m_demo) {
        demoOptions();
        return;
    }
    m_optionsState = QStringLiteral("loading");
    m_optionsMessage.clear();
    emit optionsChanged();
    m_lookup.fetchOptions(library, locationsOnly && m_options.contains("libraries"));
}

void Inventory::testConnection() {
    m_testResult = tr("Testing…");
    emit testResultChanged();
    if (m_demo) {
        m_testResult = tr("This is the demo: it uses a made-up report and doesn't contact Koha.");
        emit testResultChanged();
        return;
    }
    m_lookup.test();
}

void Inventory::pull(const QVariantMap &scopeMap) {
    inventory::Scope scope = inventory::Scope::fromMap(scopeMap);
    if (scope.library.isEmpty()) {
        setMessage(tr("Choose a library."));
        return;
    }
    m_pending = scope;
    m_lastScope = scope.toMap();
    m_lastScope.remove("pulledAt");
    m_lastScope.remove("description");
    QDir().mkpath(folder());
    QSaveFile last(QDir(folder()).filePath(QStringLiteral("last-scope.json")));
    if (last.open(QIODevice::WriteOnly)) {
        last.write(QJsonDocument(QJsonObject::fromVariantMap(m_lastScope)).toJson());
        last.commit();
    }
    m_pullDone = 0;
    m_pullTotal = 0;
    emit progressChanged();
    setMessage({});
    setState(QStringLiteral("pulling"));
    if (m_demo) {
        QTimer::singleShot(qEnvironmentVariableIsSet("TAGMAGIC_TEST") ? 0 : 600, this,
                           [this, scope] { useItems(demoItems(scope)); });
        return;
    }
    m_client.pullItems(scope);
}

void Inventory::cancelPull() {
    m_client.cancel();
    setState(m_items.isEmpty() ? QStringLiteral("empty") : QStringLiteral("ready"));
    setMessage(tr("Stopped pulling the report."));
}

void Inventory::useItems(const QList<Item> &items) {
    if (m_state != u"pulling")
        return;
    if (items.isEmpty()) {
        setState(m_items.isEmpty() ? QStringLiteral("empty") : QStringLiteral("ready"));
        setMessage(tr("Koha has no items for %1.").arg(m_pending.describe()));
        return;
    }
    archive();
    m_scope = m_pending;
    m_scope.pulledAt = now();
    m_items = items;
    m_byBarcode.clear();
    for (int i = 0; i < m_items.size(); ++i)
        if (!m_items[i].barcode.isEmpty())
            m_byBarcode.insert(inventory::normalizeBarcode(m_items[i].barcode), i);
    m_shelfOrder.resize(m_items.size());
    std::iota(m_shelfOrder.begin(), m_shelfOrder.end(), 0);
    std::stable_sort(m_shelfOrder.begin(), m_shelfOrder.end(),
                     [this](int a, int b) { return inventory::shelfOrder(m_items[a], m_items[b]); });
    m_scanOf.clear();
    m_unknownScans.clear();
    m_unreadable.clear();
    m_scans.clear();
    m_lastScan.clear();
    if (!saveReport())
        setMessage(tr("The report couldn't be saved in %1, so it will be lost when Tag Magic closes.")
                       .arg(QDir::toNativeSeparators(folder())));
    else
        setMessage(tr("Pulled %n item(s) from Koha.", nullptr, int(m_items.size())));
    rebuild();
    setState(QStringLiteral("ready"));
    emit stateChanged(); // the scope changed even if the state didn't
    emit lastScanChanged();
    emit reportReady();
}

void Inventory::discard() {
    m_client.cancel();
    archive();
    m_scope = {};
    m_items.clear();
    m_byBarcode.clear();
    m_shelfOrder.clear();
    m_scanOf.clear();
    m_unknownScans.clear();
    m_unreadable.clear();
    m_scans.clear();
    m_lastScan.clear();
    rebuild();
    setState(QStringLiteral("empty"));
    setMessage(tr("The inventory is closed. Its files are kept as the previous inventory in %1.")
                   .arg(QDir::toNativeSeparators(folder())));
    emit lastScanChanged();
}

// ---- Scanning --------------------------------------------------------------

void Inventory::handleTag(const QVariantMap &result) {
    if (m_state != u"ready")
        return;
    const QString outcome = result.value("outcome").toString();
    if (outcome == u"failed") {
        // Nothing was read: say so, but there is nothing to record.
        m_lastScan = {{"list", "failed"},
                      {"status", result.value("message").toString()},
                      {"uid", result.value("uid").toString()},
                      {"time", result.value("time").toString()}};
        emit lastScanChanged();
        emit scanned(QStringLiteral("failed"), false);
        return;
    }
    apply(Scan{result.value("time", now()).toString(), QStringLiteral("reader"), result.value("itemId").toString().trimmed(),
               result.value("uid").toString(), result.value("fromName").toString(),
               outcome == u"unreadable" ? result.value("message").toString() : QString()},
          true);
}

void Inventory::addBarcode(const QString &text) {
    if (m_state != u"ready")
        return;
    // A pasted list works too: one scan per barcode.
    static const QRegularExpression separators(QStringLiteral("[\\s,;]+"));
    for (const QString &barcode : text.split(separators, Qt::SkipEmptyParts))
        apply(Scan{now(), QStringLiteral("keyboard"), barcode, {}, tr("Barcode"), {}}, true);
}

QString Inventory::apply(const Scan &scan, bool live) {
    const int index = int(m_scans.size());
    int item = -1;
    int shown = index;
    bool repeat = false;
    QString list;
    if (scan.itemId.isEmpty()) {
        list = QStringLiteral("problems");
        if (const auto known = m_unreadable.constFind(scan.uid); !scan.uid.isEmpty() && known != m_unreadable.cend()) {
            repeat = true;
            shown = *known;
        } else {
            m_scans.append(scan);
            if (!scan.uid.isEmpty())
                m_unreadable.insert(scan.uid, index);
            if (live)
                m_problems.prepend({-1, index});
        }
    } else if (const auto found = m_byBarcode.constFind(inventory::normalizeBarcode(scan.itemId)); found != m_byBarcode.cend()) {
        item = *found;
        list = isProblem(item) ? QStringLiteral("problems") : QStringLiteral("found");
        if (const auto first = m_scanOf.constFind(item); first != m_scanOf.cend()) {
            repeat = true;
            shown = *first;
        } else {
            m_scans.append(scan);
            m_scanOf.insert(item, index);
            if (live) {
                m_missing.removeItem(item);
                (list == u"problems" ? m_problems : m_found).prepend({item, index});
            }
        }
    } else {
        list = QStringLiteral("unknown");
        const QString key = inventory::normalizeBarcode(scan.itemId);
        if (const auto known = m_unknownScans.constFind(key); known != m_unknownScans.cend()) {
            repeat = true;
            shown = *known;
        } else {
            m_scans.append(scan);
            m_unknownScans.insert(key, index);
            if (live)
                m_unknown.prepend({-1, index});
        }
    }
    if (!live)
        return list;
    if (!repeat) {
        appendScanLog(scan);
        updateCounts();
    }
    m_lastScan = describeScan(list, item, shown, repeat);
    m_lastScan.insert("time", scan.time);
    m_lastScan.insert("source", scan.source);
    emit lastScanChanged();
    emit scanned(list, repeat);
    return list;
}

bool Inventory::isProblem(int item) const { return !inventory::problems(m_items.at(item), m_scope, m_rules).isEmpty(); }

void Inventory::rebuild() {
    QList<Row> missing, problems, unknown, found;
    for (const int item : std::as_const(m_shelfOrder))
        if (!m_scanOf.contains(item) && inventory::expectedOnShelf(m_items.at(item), m_scope))
            missing.append({item, -1});
    // Scans newest first; m_scans holds each item's or tag's first scan only.
    for (int scan = int(m_scans.size()) - 1; scan >= 0; --scan) {
        const Scan &entry = m_scans.at(scan);
        if (entry.itemId.isEmpty()) {
            problems.append({-1, scan});
            continue;
        }
        const int item = m_byBarcode.value(inventory::normalizeBarcode(entry.itemId), -1);
        if (item < 0)
            unknown.append({-1, scan});
        else
            (isProblem(item) ? problems : found).append({item, scan});
    }
    m_missing.reset(missing);
    m_problems.reset(problems);
    m_unknown.reset(unknown);
    m_found.reset(found);
    updateCounts();
}

void Inventory::updateCounts() {
    int expected = 0;
    int foundExpected = 0;
    int away = 0;
    for (int i = 0; i < m_items.size(); ++i) {
        const bool onShelf = inventory::expectedOnShelf(m_items.at(i), m_scope);
        const bool scanned = m_scanOf.contains(i);
        expected += onShelf;
        foundExpected += onShelf && scanned;
        away += !onShelf && !scanned;
    }
    m_counts = {{"items", int(m_items.size())},     {"expected", expected},
                {"foundExpected", foundExpected},   {"away", away},
                {"missing", m_missing.total()},     {"problems", m_problems.total()},
                {"unknown", m_unknown.total()},     {"found", m_found.total()},
                {"scans", int(m_scans.size())}};
    emit countsChanged();
}

// ---- What the lists show ---------------------------------------------------

QString Inventory::statusText(const QString &list, const Item *item, const Scan *scan) const {
    if (list == u"missing")
        return item->lastSeen.isEmpty() ? tr("Never") : item->lastSeen.left(10); // under "Last seen"
    if (list == u"problems") {
        if (item)
            return inventory::problems(*item, m_scope, m_rules).join(QStringLiteral("; "));
        if (scan && !scan->note.isEmpty())
            return scan->note;
        return tr("The tag has no item ID (%1).").arg(scan ? scan->format : QString());
    }
    if (list == u"unknown")
        return scan && scan->source == u"keyboard" ? tr("Barcode typed or scanned; it isn't in this report.")
                                                     : tr("Read from a %1 tag; it isn't in this report.").arg(scan ? scan->format : QString());
    return tr("On the shelf");
}

QVariant Inventory::value(const QString &list, const Row &row, int role) const {
    const Item *item = row.item >= 0 && row.item < m_items.size() ? &m_items.at(row.item) : nullptr;
    const Scan *scan = row.scan >= 0 && row.scan < m_scans.size() ? &m_scans.at(row.scan) : nullptr;
    switch (role) {
    case InventoryModel::BarcodeRole:
        return item ? item->barcode : scan ? scan->itemId : QString();
    case InventoryModel::TitleRole:
        if (item)
            return item->title.isEmpty() ? tr("(no title)") : item->title;
        return scan && scan->itemId.isEmpty() ? tr("Tag with no readable item ID") : tr("Not in the Koha report");
    case InventoryModel::AuthorRole:
        return item ? item->author : QString();
    case InventoryModel::CallNumberRole:
        return item ? callNumberText(*item) : QString();
    case InventoryModel::LocationRole:
        return item ? orCode(item->locationName, item->location) : QString();
    case InventoryModel::StatusRole:
        return statusText(list, item, scan);
    case InventoryModel::TimeRole:
        return scan ? scan->time : QString();
    case InventoryModel::UidRole:
        return scan ? scan->uid : QString();
    case InventoryModel::DetailRole: {
        if (!item)
            return scan ? scan->format : QString();
        QStringList parts;
        for (const QString &part : {orCode(item->collectionName, item->collection), orCode(item->itemTypeName, item->itemType)})
            if (!part.isEmpty())
                parts << part;
        return parts.join(QStringLiteral(" · "));
    }
    case InventoryModel::SearchRole: {
        QStringList text;
        for (const int r : {int(InventoryModel::BarcodeRole), int(InventoryModel::TitleRole), int(InventoryModel::AuthorRole),
                            int(InventoryModel::CallNumberRole), int(InventoryModel::LocationRole), int(InventoryModel::StatusRole)})
            text << value(list, row, r).toString();
        return text.join(u' ').toLower();
    }
    default:
        return {};
    }
}

QVariantMap Inventory::describeScan(const QString &list, int item, int scan, bool repeat) const {
    const Row row{item, scan};
    QVariantMap map{{"list", list}, {"repeat", repeat}};
    for (const auto &[key, role] : std::initializer_list<std::pair<const char *, int>>{
             {"barcode", InventoryModel::BarcodeRole},       {"title", InventoryModel::TitleRole},
             {"author", InventoryModel::AuthorRole},         {"callNumber", InventoryModel::CallNumberRole},
             {"location", InventoryModel::LocationRole},     {"status", InventoryModel::StatusRole},
             {"uid", InventoryModel::UidRole},               {"detail", InventoryModel::DetailRole}})
        map.insert(QLatin1String(key), value(list, row, role));
    return map;
}

// ---- Export ----------------------------------------------------------------

QStringList Inventory::exportHeader(const QString &list) const {
    if (list == u"missing")
        return {"barcode", "title", "author", "call_number", "copy", "volume", "location", "collection", "item_type",
                "home_library", "current_library", "last_seen", "koha_item_id", "koha_biblio_id"};
    if (list == u"problems")
        return {"problem", "barcode", "title", "author", "call_number", "location", "collection", "item_type",
                "home_library", "current_library", "due_date", "last_seen", "scanned_at", "source", "tag_uid",
                "tag_format", "koha_item_id", "koha_biblio_id"};
    if (list == u"unknown")
        return {"barcode", "scanned_at", "source", "tag_uid", "tag_format"};
    return {"barcode", "title", "author", "call_number", "location", "collection", "item_type", "scanned_at", "source",
            "koha_item_id", "koha_biblio_id"};
}

QStringList Inventory::exportRow(const QString &list, const Row &row) const {
    static const Item none;
    const Item &item = row.item >= 0 ? m_items.at(row.item) : none;
    const Scan scan = row.scan >= 0 ? m_scans.at(row.scan) : Scan{};
    const QString id = row.item >= 0 ? QString::number(item.itemId) : QString();
    const QString biblio = row.item >= 0 ? QString::number(item.biblioId) : QString();
    const QString location = orCode(item.locationName, item.location);
    const QString collection = orCode(item.collectionName, item.collection);
    const QString type = orCode(item.itemTypeName, item.itemType);
    const QString home = orCode(item.homeLibraryName, item.homeLibrary);
    const QString current = orCode(item.holdingLibraryName, item.holdingLibrary);
    if (list == u"missing")
        return {item.barcode, item.title, item.author, item.callNumber, item.copyNumber, item.volume, location, collection,
                type, home, current, item.lastSeen.left(10), id, biblio};
    if (list == u"problems")
        return {statusText(list, row.item >= 0 ? &item : nullptr, &scan), row.item >= 0 ? item.barcode : scan.itemId,
                item.title, item.author, item.callNumber, location, collection, type, home, current, item.dueDate.left(10),
                item.lastSeen.left(10), scan.time, scan.source, scan.uid, scan.format, id, biblio};
    if (list == u"unknown")
        return {scan.itemId, scan.time, scan.source, scan.uid, scan.format};
    return {item.barcode, item.title, item.author, item.callNumber, location, collection, type, scan.time, scan.source, id, biblio};
}

QString Inventory::suggestedFileName(const QString &list) const {
    const QString label = list == u"unknown" ? QStringLiteral("not in report") : list;
    QStringList parts{QDate::currentDate().toString(Qt::ISODate), m_scope.library};
    parts << m_scope.locations;
    if (!m_scope.collection.isEmpty())
        parts << m_scope.collection;
    parts << label;
    QString name = parts.join(u' ').simplified();
    static const QRegularExpression unsafe(QStringLiteral("[\\\\/:*?\"<>|]"));
    name.replace(unsafe, QStringLiteral("-"));
    return name + QStringLiteral(".csv");
}

bool Inventory::exportList(const QString &list, const QUrl &file) {
    InventoryModel *source = model(list);
    if (!source)
        return false;
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        setMessage(tr("Couldn't write %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    // A byte order mark so Excel reads the file as UTF-8.
    QByteArray data("\xEF\xBB\xBF");
    data += (inventory::csvLine(exportHeader(list)) + QStringLiteral("\r\n")).toUtf8();
    for (const Row &row : source->rows())
        data += (inventory::csvLine(exportRow(list, row)) + QStringLiteral("\r\n")).toUtf8();
    if (out.write(data) < 0 || !out.commit()) {
        setMessage(tr("Couldn't write %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    setMessage(tr("Saved %n row(s) to %1.", nullptr, source->total()).arg(QDir::toNativeSeparators(path)));
    return true;
}

bool Inventory::exportAll(const QUrl &folderUrl) {
    const QString path = folderUrl.isLocalFile() ? folderUrl.toLocalFile() : folderUrl.toString();
    QStringList saved;
    for (const QString &list : Lists) {
        if (!exportList(list, QUrl::fromLocalFile(QDir(path).filePath(suggestedFileName(list)))))
            return false;
        saved << suggestedFileName(list);
    }
    setMessage(tr("Saved %1 in %2.").arg(saved.join(QStringLiteral(", ")), QDir::toNativeSeparators(path)));
    return true;
}

// ---- Demo ------------------------------------------------------------------

QString Inventory::sampleBarcode(const QString &kind) const {
    QList<int> candidates;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_scanOf.contains(i) || m_items[i].barcode.isEmpty())
            continue;
        const bool problem = isProblem(i);
        if ((kind == u"shelf" && !problem && inventory::expectedOnShelf(m_items[i], m_scope)) || (kind == u"problem" && problem))
            candidates << i;
    }
    if (kind == u"unknown") {
        for (int attempt = 0; attempt < 100; ++attempt) {
            const QString base = QStringLiteral("3999901") + QString::number(QRandomGenerator::global()->bounded(1000000)).rightJustified(6, u'0');
            const QString barcode = base + tags::checkDigitFor(base);
            if (!m_byBarcode.contains(barcode) && !m_unknownScans.contains(barcode))
                return barcode;
        }
        return {};
    }
    if (candidates.isEmpty())
        return {};
    return m_items.at(candidates.at(QRandomGenerator::global()->bounded(int(candidates.size())))).barcode;
}

void Inventory::demoOptions() {
    auto entries = [](std::initializer_list<std::pair<const char *, const char *>> list) {
        QVariantList result;
        for (const auto &[id, name] : list)
            result.append(QVariantMap{{"id", QString::fromUtf8(id)}, {"name", QString::fromUtf8(name)}});
        return result;
    };
    m_options = {{"library", QString()},
                 {"libraries", entries({{"EAST", "Eastside Branch (demo)"}, {"MAIN", "Main Library (demo)"}})},
                 {"locations", entries({{"JFIC", "JFIC - Children's Fiction"}, {"FIC", "FIC - Fiction"},
                                        {"NF", "NF - Nonfiction"}, {"REF", "REF - Reference"}})},
                 {"collections", entries({{"BK", "Books"}, {"DVD", "DVDs"}, {"LP", "Large Print"}})},
                 {"itemTypes", entries({{"BOOK", "Book"}, {"DVD", "DVD"}})}};
    m_optionsState = QStringLiteral("ready");
    m_optionsMessage.clear();
    emit optionsChanged();
}

// A made-up shelf of fiction for the demo, with some withdrawn, lost,
// checked-out and damaged items and a few Koha places at another library.
QList<Item> Inventory::demoItems(const inventory::Scope &scope) const {
    static const QStringList surnames{"Abbott", "Baker", "Castillo", "Dubois", "Eriksen", "Fairweather", "Gallagher",
                                      "Hargrove", "Ishikawa", "Jensen", "Kowalski", "Lindqvist", "Moreau", "Nakamura",
                                      "Okafor", "Petrov", "Quinlan", "Rasmussen", "Silva", "Thornbury", "Underwood",
                                      "Valdez", "Whitlock", "Yamada", "Zielinski"};
    static const QStringList givens{"Ada", "Bram", "Cora", "Dev", "Elsa", "Finn", "Greta", "Hugo", "Iris", "Jonah"};
    static const QStringList first{"The Quiet", "A Lantern for the", "Beneath the", "The Last", "Letters from the",
                                   "The Clockmaker's", "Winter at the", "The Salt", "A Map of the", "The Paper"};
    static const QStringList second{"Harbor", "Orchard", "Lighthouse", "Garden", "Archive", "River", "Observatory",
                                    "Meadow", "Station", "Library"};
    const QString library = scope.library.isEmpty() ? QStringLiteral("MAIN") : scope.library;
    const QString libraryName = scope.libraryName.isEmpty() ? library : scope.libraryName;
    const QString location = scope.locations.isEmpty() ? QStringLiteral("FIC") : scope.locations.first();
    const QString locationName = scope.locationNames.isEmpty() ? QStringLiteral("FIC - Fiction") : scope.locationNames.first();
    QRandomGenerator random(20261217);
    QList<Item> items;
    for (int i = 0; i < 140; ++i) {
        Item item;
        item.itemId = 1000 + i;
        item.biblioId = 500 + i;
        const QString base = QStringLiteral("3999900") + QString::number(i + 1).rightJustified(6, u'0');
        item.barcode = base + tags::checkDigitFor(base);
        const QString surname = surnames.at(int(random.bounded(int(surnames.size()))));
        item.author = surname + QStringLiteral(", ") + givens.at(int(random.bounded(int(givens.size()))));
        item.title = first.at(int(random.bounded(int(first.size())))) + u' ' + second.at(int(random.bounded(int(second.size()))));
        item.callNumber = QStringLiteral("FIC ") + surname.toUpper();
        item.callNumberSort = QStringLiteral("FIC_") + surname.toUpper();
        item.homeLibrary = item.holdingLibrary = library;
        item.homeLibraryName = item.holdingLibraryName = libraryName;
        item.location = item.permanentLocation = location;
        item.locationName = item.permanentLocationName = locationName;
        item.collection = QStringLiteral("BK");
        item.collectionName = QStringLiteral("Books");
        item.itemType = QStringLiteral("BOOK");
        item.itemTypeName = QStringLiteral("Book");
        item.lastSeen = QDate::currentDate().addDays(-int(random.bounded(400))).toString(Qt::ISODate);
        if (i % 23 == 4) {
            item.withdrawn = 1;
            item.withdrawnName = QStringLiteral("Withdrawn");
        } else if (i % 29 == 6) {
            item.lost = 2;
            item.lostName = QStringLiteral("Long overdue (lost)");
        } else if (i % 13 == 3) {
            item.dueDate = QDate::currentDate().addDays(int(random.bounded(3, 21))).toString(Qt::ISODate);
        } else if (i % 37 == 8) {
            item.damaged = 1;
            item.damagedName = QStringLiteral("Damaged");
        } else if (i % 31 == 9) {
            item.holdingLibrary = QStringLiteral("EAST");
            item.holdingLibraryName = QStringLiteral("Eastside Branch (demo)");
        }
        items.append(item);
    }
    return items;
}
