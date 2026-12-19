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
#include <QTimeZone>
#include <QTimer>
#include <algorithm>
#include <numeric>

using inventory::Item;
using Row = InventoryModel::Row;

namespace {

constexpr int ReportFormat = 1;
// Logs from before 0.7 stop after "note".
const QStringList ScanColumns{"time", "source", "item_id", "uid", "format", "note", "afi", "round"};
constexpr int OldScanColumns = 6;
const QStringList SeenColumns{"koha_item_id", "time", "result", "reason"};

QString now() { return QDateTime::currentDateTime().toString(Qt::ISODate); }

QString afiText(int afi) { return afi < 0 ? QString() : QStringLiteral("%1").arg(afi, 2, 16, QChar(u'0')).toUpper(); }

int afiValue(const QString &text) {
    bool ok = false;
    const uint value = text.trimmed().toUInt(&ok, 16);
    return ok && !text.trimmed().isEmpty() && value <= 0xff ? int(value) : -1;
}

// A scan time (local, as saved) with its UTC offset, as Koha's API wants.
QString withOffset(const QString &localTime) {
    QDateTime time = QDateTime::fromString(localTime, Qt::ISODate);
    if (!time.isValid())
        time = QDateTime::currentDateTime();
    return time.toTimeZone(QTimeZone::fromSecondsAheadOfUtc(time.offsetFromUtc())).toString(Qt::ISODate);
}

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
        && a.outOfRange == b.outOfRange && a.temporaryLocation == b.temporaryLocation && a.security == b.security
        && a.afiLoan == b.afiLoan;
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

Inventory::Inventory(const QString &dataFolder, bool demo, QObject *parent, Mode mode)
    : QObject(parent), m_dataFolder(dataFolder), m_demo(demo), m_mode(mode),
      m_missing(QStringLiteral("missing"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }),
      m_problems(QStringLiteral("problems"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }),
      m_unknown(QStringLiteral("unknown"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }),
      m_found(QStringLiteral("found"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }),
      m_sequence(QStringLiteral("sequence"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }),
      m_misplaced(QStringLiteral("misplaced"), [this](const QString &l, const Row &r, int role) { return value(l, r, role); }) {
    connect(&m_updater, &KohaClient::lastSeenUpdated, this, [this](qint64 itemId) {
        if (m_seenCurrent >= 0 && m_items.at(m_seenCurrent).itemId == itemId)
            recordLastSeen(std::exchange(m_seenCurrent, -1), {});
        nextLastSeen();
    });
    connect(&m_updater, &KohaClient::lastSeenSkipped, this, [this](qint64 itemId, const QString &reason) {
        if (m_seenCurrent >= 0 && m_items.at(m_seenCurrent).itemId == itemId)
            recordLastSeen(std::exchange(m_seenCurrent, -1), reason);
        nextLastSeen();
    });
    connect(&m_updater, &KohaClient::failed, this, [this](const QString &message) {
        // Stop, and keep the item for when updates start again.
        if (m_seenCurrent >= 0)
            m_seenQueue.prepend(std::exchange(m_seenCurrent, -1));
        m_seenProblem = message;
        emit lastSeenChanged();
    });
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
    m_updater.setConfig(config);
    if (wasConfigured != kohaConfigured())
        emit configuredChanged();
    const inventory::Rules rules = inventory::Rules::fromMap(settings);
    const bool rightToLeft = settings.value("shelfRightToLeft").toBool();
    if (!sameRules(rules, m_rules) || rightToLeft != m_rightToLeft) {
        m_rules = rules;
        m_rightToLeft = rightToLeft;
        rebuild();
    }
    // Shelf Order only looks; Last seen is the inventory's to update.
    const bool update = m_mode == Mode::Inventory && settings.value("kohaUpdateLastSeen").toBool();
    if (update != m_updateLastSeen) {
        m_updateLastSeen = update;
        if (!update)
            m_seenQueue.clear();
        else
            queueScanned();
    }
    // Saved settings may have fixed whatever stopped the updates.
    m_seenProblem.clear();
    nextLastSeen();
}

// The demo keeps its made-up inventory apart, so it never touches a real one.
QString Inventory::folder() const {
    const QString name = m_mode == Mode::ShelfOrder ? QStringLiteral("shelf-order") : QStringLiteral("inventory");
    return QDir(m_dataFolder).filePath(m_demo ? name + QStringLiteral("-demo") : name);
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
    for (InventoryModel *list : {&m_missing, &m_problems, &m_unknown, &m_found, &m_sequence, &m_misplaced})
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
    if (list == u"sequence")
        return &m_sequence;
    if (list == u"misplaced")
        return &m_misplaced;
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
            if (fields.size() < OldScanColumns)
                continue;
            bool ok = false;
            const qint64 round = fields.value(7).toLongLong(&ok);
            apply(Scan{fields[0], fields[1], fields[2], fields[3], fields[4], fields[5], afiValue(fields.value(6)),
                       ok ? round : -1},
                  false);
        }
    }
    m_state = QStringLiteral("ready");
    rebuild();
    loadLastSeen();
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
    return writeScanLogHeader();
}

// An empty scan log, ready for the first scan.
bool Inventory::writeScanLogHeader() {
    QDir().mkpath(folder());
    QSaveFile scans(scansPath());
    if (!scans.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    scans.write((ScanColumns.join(u',') + u'\n').toUtf8());
    return scans.commit();
}

// The previous inventory's files stay until the next one is archived.
void Inventory::archive() {
    const QDir dir(folder());
    for (const QString &name : {QStringLiteral("report"), QStringLiteral("scans"), QStringLiteral("last-seen")}) {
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
    out << inventory::csvLine({scan.time, scan.source, scan.itemId, scan.uid, scan.format, scan.note, afiText(scan.afi),
                               scan.round >= 0 ? QString::number(scan.round) : QString()})
        << "\n";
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
        QTimer::singleShot(qEnvironmentVariableIsSet("STACKS_TEST") ? 0 : 600, this,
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
    resetLastSeen();
    if (!saveReport())
        setMessage(tr("The report couldn't be saved in %1, so it will be lost when STACKS closes.")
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
    resetLastSeen();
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
    bool ok = false;
    const qint64 round = result.value("round").toLongLong(&ok);
    apply(Scan{result.value("time", now()).toString(), QStringLiteral("reader"), result.value("itemId").toString().trimmed(),
               result.value("uid").toString(), result.value("fromName").toString(),
               outcome == u"unreadable" ? result.value("message").toString() : QString(),
               afiValue(result.value("afi").toString()), ok ? round : -1},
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
        if (const auto first = m_scanOf.constFind(item); first != m_scanOf.cend()) {
            repeat = true;
            shown = *first;
            list = isProblem(item, &m_scans.at(shown)) ? QStringLiteral("problems") : QStringLiteral("found");
        } else {
            list = isProblem(item, &scan) ? QStringLiteral("problems") : QStringLiteral("found");
            m_scans.append(scan);
            m_scanOf.insert(item, index);
            if (live) {
                m_missing.removeItem(item);
                (list == u"problems" ? m_problems : m_found).prepend({item, index});
                queueLastSeen(item);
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
    QVariantList earlier; // Shelf Order: scans before this one that this one shows are out of place
    if (!repeat) {
        appendScanLog(scan);
        if (m_mode == Mode::ShelfOrder) {
            const QList<shelforder::Verdict> before = m_verdicts;
            m_sequence.prepend({item, index});
            analyseShelf();
            for (int i = 0; i < index; ++i)
                if (m_verdicts.at(i).misplaced && (i >= before.size() || !before.at(i).misplaced))
                    earlier.append(describeScan(QStringLiteral("sequence"), itemOf(m_scans.at(i)), i, false));
        }
        updateCounts();
    }
    if (m_mode == Mode::ShelfOrder) {
        list = shelfKind(shown);
        if (!earlier.isEmpty() && list == u"order")
            list = QStringLiteral("misplaced"); // what the sound should say
    }
    m_lastScan = describeScan(list, item, shown, repeat);
    m_lastScan.insert("time", scan.time);
    m_lastScan.insert("source", scan.source);
    if (m_mode == Mode::ShelfOrder) {
        m_lastScan.insert("kind", shelfKind(shown));
        m_lastScan.insert("earlier", earlier);
    }
    emit lastScanChanged();
    emit scanned(list, repeat);
    return list;
}

bool Inventory::isProblem(int item, const Scan *scan) const {
    return !inventory::problems(m_items.at(item), m_scope, m_rules).isEmpty() || !securityProblem(item, scan).isEmpty();
}

QString Inventory::securityProblem(int item, const Scan *scan) const {
    if (!scan)
        return {};
    return inventory::securityProblem(m_items.at(item), scan->afi, tags::formatFromName(scan->format), m_rules);
}

int Inventory::itemOf(const Scan &scan) const {
    return scan.itemId.isEmpty() ? -1 : m_byBarcode.value(inventory::normalizeBarcode(scan.itemId), -1);
}

QString Inventory::listOf(int scan) const {
    const Scan &entry = m_scans.at(scan);
    if (entry.itemId.isEmpty())
        return QStringLiteral("problems");
    const int item = itemOf(entry);
    if (item < 0)
        return QStringLiteral("unknown");
    return isProblem(item, &entry) ? QStringLiteral("problems") : QStringLiteral("found");
}

void Inventory::rebuild() {
    QList<Row> missing, problems, unknown, found;
    for (const int item : std::as_const(m_shelfOrder))
        if (!m_scanOf.contains(item) && inventory::expectedOnShelf(m_items.at(item), m_scope))
            missing.append({item, -1});
    // Scans newest first; m_scans holds each item's or tag's first scan only.
    QList<Row> sequence;
    for (int scan = int(m_scans.size()) - 1; scan >= 0; --scan) {
        const int item = itemOf(m_scans.at(scan));
        const QString list = listOf(scan);
        (list == u"problems" ? problems : list == u"unknown" ? unknown : found).append({item, scan});
        sequence.append({item, scan});
    }
    m_missing.reset(missing);
    m_problems.reset(problems);
    m_unknown.reset(unknown);
    m_found.reset(found);
    if (m_mode == Mode::ShelfOrder) {
        m_sequence.reset(sequence);
        analyseShelf();
    }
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
    if (m_mode == Mode::ShelfOrder) {
        QHash<QString, int> kinds;
        for (int scan = 0; scan < m_scans.size(); ++scan)
            ++kinds[shelfKind(scan)];
        m_counts.insert("inOrder", kinds.value(QStringLiteral("order")));
        m_counts.insert("misplaced", kinds.value(QStringLiteral("misplaced")));
        m_counts.insert("noCallNumber", kinds.value(QStringLiteral("nocall")));
        m_counts.insert("unreadable", kinds.value(QStringLiteral("unreadable")));
    }
    emit countsChanged();
}

// ---- What the lists show ---------------------------------------------------

QString Inventory::statusText(const QString &list, const Item *item, const Scan *scan) const {
    if (list == u"missing")
        return item->lastSeen.isEmpty() ? tr("Never") : item->lastSeen.left(10); // under "Last seen"
    if (list == u"problems") {
        if (item) {
            QStringList problems = inventory::problems(*item, m_scope, m_rules);
            const QString security =
                scan ? inventory::securityProblem(*item, scan->afi, tags::formatFromName(scan->format), m_rules) : QString();
            if (!security.isEmpty())
                problems << security;
            return problems.join(QStringLiteral("; "));
        }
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
        if (m_mode == Mode::ShelfOrder && scan)
            return shelfStatus(row.scan);
        return statusText(list, item, scan);
    case InventoryModel::KindRole:
        return m_mode == Mode::ShelfOrder && scan ? shelfKind(row.scan) : list;
    case InventoryModel::PositionRole:
        return row.scan + 1;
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

// ---- Shelf Order -------------------------------------------------------------

void Inventory::analyseShelf() {
    if (m_mode != Mode::ShelfOrder)
        return;
    QList<shelforder::Entry> entries;
    entries.reserve(m_scans.size());
    for (const Scan &scan : std::as_const(m_scans)) {
        const int item = itemOf(scan);
        entries.append({item >= 0 ? shelforder::key(m_items.at(item)) : QString(), scan.round});
    }
    const QList<shelforder::Verdict> verdicts = shelforder::analyse(entries, m_rightToLeft);
    auto same = [](const shelforder::Verdict &a, const shelforder::Verdict &b) {
        return a.misplaced == b.misplaced && a.after == b.after && a.before == b.before;
    };
    const bool changed = verdicts.size() != m_verdicts.size()
                      || !std::equal(verdicts.cbegin(), verdicts.cend(), m_verdicts.cbegin(), same);
    m_verdicts = verdicts;
    QList<Row> misplaced;
    for (int scan = int(m_scans.size()) - 1; scan >= 0; --scan)
        if (m_verdicts.at(scan).misplaced)
            misplaced.append({itemOf(m_scans.at(scan)), scan});
    if (changed || misplaced.size() != m_misplaced.total()) {
        m_misplaced.reset(misplaced);
        m_sequence.refresh();
    }
}

// "order", "misplaced", "unknown" (not in the report), "nocall" (no call
// number to place it by) or "unreadable" (no item ID on the tag).
QString Inventory::shelfKind(int scan) const {
    const Scan &entry = m_scans.at(scan);
    if (entry.itemId.isEmpty())
        return QStringLiteral("unreadable");
    const int item = itemOf(entry);
    if (item < 0)
        return QStringLiteral("unknown");
    if (shelforder::key(m_items.at(item)).isEmpty())
        return QStringLiteral("nocall");
    return scan < m_verdicts.size() && m_verdicts.at(scan).misplaced ? QStringLiteral("misplaced")
                                                                       : QStringLiteral("order");
}

// How a scan is named when another belongs next to it.
QString Inventory::shelfName(int scan) const {
    const int item = itemOf(m_scans.at(scan));
    if (item < 0)
        return m_scans.at(scan).itemId;
    const QString call = callNumberText(m_items.at(item));
    return call.isEmpty() ? m_items.at(item).barcode : call;
}

QString Inventory::shelfStatus(int scan) const {
    const QString kind = shelfKind(scan);
    const Scan &entry = m_scans.at(scan);
    if (kind == u"unreadable")
        return entry.note.isEmpty() ? tr("The tag has no item ID (%1).").arg(entry.format) : entry.note;
    if (kind == u"unknown")
        return tr("Not in this report: it may belong on other shelves.");
    if (kind == u"nocall")
        return tr("Koha has no call number for it, so it has no place to check.");
    if (kind == u"order")
        return tr("In order");
    const shelforder::Verdict &verdict = m_verdicts.at(scan);
    const QString own = shelfName(scan);
    const QString after = verdict.after >= 0 ? shelfName(verdict.after) : QString();
    const QString before = verdict.before >= 0 ? shelfName(verdict.before) : QString();
    if (own == after || own == before)
        return tr("Out of place: belongs with the other %1").arg(own);
    if (!after.isEmpty() && !before.isEmpty())
        return tr("Out of place: belongs between %1 and %2").arg(after, before);
    if (!after.isEmpty())
        return tr("Out of place: belongs further along, after %1").arg(after);
    if (!before.isEmpty())
        return tr("Out of place: belongs further back, before %1").arg(before);
    return tr("Out of place");
}

void Inventory::newSweep() {
    if (m_state != u"ready")
        return;
    // The last sweep's log is kept as the previous one.
    const QDir dir(folder());
    QFile::remove(dir.filePath(QStringLiteral("scans-previous.csv")));
    QFile::rename(scansPath(), dir.filePath(QStringLiteral("scans-previous.csv")));
    writeScanLogHeader();
    m_scanOf.clear();
    m_unknownScans.clear();
    m_unreadable.clear();
    m_scans.clear();
    m_verdicts.clear();
    m_lastScan.clear();
    rebuild();
    setMessage(tr("Started a new sweep with the same report."));
    emit lastScanChanged();
    emit reportReady();
}

// ---- Last seen in Koha ---------------------------------------------------------

QVariantMap Inventory::lastSeenStatus() const {
    int updated = 0;
    for (const QString &skipped : m_seenDone)
        updated += skipped.isEmpty();
    return {{"enabled", m_updateLastSeen},
            {"updated", updated},
            {"skipped", int(m_seenDone.size()) - updated},
            {"waiting", int(m_seenQueue.size()) + (m_seenCurrent >= 0)},
            {"working", m_seenCurrent >= 0},
            {"problem", m_seenProblem}};
}

void Inventory::queueLastSeen(int item) {
    if (!m_updateLastSeen || m_seenDone.contains(item) || m_seenCurrent == item || m_seenQueue.contains(item))
        return;
    m_seenQueue.append(item);
    nextLastSeen();
}

// Every scanned item that hasn't been updated, oldest scan first.
void Inventory::queueScanned() {
    QList<int> scanned;
    for (int scan = 0; scan < m_scans.size(); ++scan)
        if (const int item = itemOf(m_scans.at(scan)); item >= 0 && m_scanOf.value(item, -1) == scan)
            scanned.append(item);
    for (const int item : std::as_const(scanned))
        if (!m_seenDone.contains(item) && m_seenCurrent != item && !m_seenQueue.contains(item))
            m_seenQueue.append(item);
    emit lastSeenChanged();
}

void Inventory::nextLastSeen() {
    while (m_updateLastSeen && m_seenCurrent < 0 && m_seenProblem.isEmpty() && !m_seenQueue.isEmpty()) {
        const int item = m_seenQueue.takeFirst();
        const Item &entry = m_items.at(item);
        // Koha's item update erases extra 952 subfields (extended_subfields),
        // so items that may have them are left alone.
        if (entry.extendedSubfields != 0) {
            recordLastSeen(item, entry.extendedSubfields > 0
                                     ? tr("Koha holds extra subfields for this item, which its API would erase.")
                                     : tr("Pull the report again to update this item."));
            continue;
        }
        m_seenCurrent = item;
        const QString when = withOffset(m_scans.at(m_scanOf.value(item)).time);
        if (m_demo)
            QTimer::singleShot(qEnvironmentVariableIsSet("STACKS_TEST") ? 0 : 400, this, [this, item] {
                if (m_seenCurrent == item)
                    recordLastSeen(std::exchange(m_seenCurrent, -1), {});
                nextLastSeen();
            });
        else
            m_updater.updateLastSeen(entry.biblioId, entry.itemId, when);
    }
    emit lastSeenChanged();
}

void Inventory::retryLastSeen() {
    m_seenProblem.clear();
    nextLastSeen();
}

void Inventory::recordLastSeen(int item, const QString &skipped, bool save) {
    m_seenDone.insert(item, skipped);
    if (!save)
        return;
    QDir().mkpath(folder());
    QFile file(QDir(folder()).filePath(QStringLiteral("last-seen.csv")));
    const bool fresh = !file.exists() || file.size() == 0;
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream out(&file);
    if (fresh)
        out << SeenColumns.join(u',') << "\n";
    out << inventory::csvLine({QString::number(m_items.at(item).itemId), now(),
                               skipped.isEmpty() ? QStringLiteral("updated") : QStringLiteral("skipped"), skipped})
        << "\n";
}

void Inventory::resetLastSeen() {
    m_updater.cancel();
    m_seenQueue.clear();
    m_seenDone.clear();
    m_seenCurrent = -1;
    m_seenProblem.clear();
    emit lastSeenChanged();
}

void Inventory::loadLastSeen() {
    QFile file(QDir(folder()).filePath(QStringLiteral("last-seen.csv")));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return;
    QHash<qint64, int> byId;
    for (int i = 0; i < m_items.size(); ++i)
        byId.insert(m_items.at(i).itemId, i);
    QTextStream in(&file);
    in.readLine(); // header
    while (!in.atEnd()) {
        const QStringList fields = parseCsvLine(in.readLine());
        if (const int item = byId.value(fields.value(0).toLongLong(), -1); item >= 0 && fields.size() >= SeenColumns.size())
            recordLastSeen(item,
                           fields.value(2) == u"updated" ? QString()
                           : fields.value(3).isEmpty()   ? tr("Skipped")
                                                         : fields.value(3),
                           false);
    }
}

// For the scanned report.
QString Inventory::lastSeenText(int item) const {
    if (item < 0)
        return {};
    if (const auto done = m_seenDone.constFind(item); done != m_seenDone.cend())
        return done->isEmpty() ? tr("Updated") : tr("Skipped: %1").arg(*done);
    if (m_seenCurrent == item || m_seenQueue.contains(item))
        return tr("Waiting");
    return {};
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
    if (list == u"scanned")
        return {"scanned_at", "result", "problem", "barcode", "title", "author", "call_number", "location", "collection",
                "item_type", "home_library", "current_library", "due_date", "last_seen", "source", "tag_uid",
                "tag_format", "tag_afi", "koha_last_seen_update", "koha_item_id", "koha_biblio_id"};
    if (list == u"sequence" || list == u"misplaced")
        return {"position", "result", "barcode", "title", "author", "call_number", "location", "belongs_after",
                "belongs_before", "scanned_at", "source", "tag_uid", "koha_item_id", "koha_biblio_id"};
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
    if (list == u"scanned") {
        const QString kind = listOf(row.scan);
        const QString result = kind == u"found"   ? tr("On the list")
                             : kind == u"unknown" ? tr("Not in the report")
                             : row.item >= 0      ? tr("Problem")
                                                  : tr("No item ID");
        const QString problem = kind == u"problems" ? statusText(kind, row.item >= 0 ? &item : nullptr, &scan) : QString();
        return {scan.time, result, problem, row.item >= 0 ? item.barcode : scan.itemId, item.title, item.author,
                item.callNumber, location, collection, type, home, current, item.dueDate.left(10), item.lastSeen.left(10),
                scan.source, scan.uid, scan.format, afiText(scan.afi), lastSeenText(row.item), id, biblio};
    }
    if (list == u"sequence" || list == u"misplaced") {
        const shelforder::Verdict verdict = row.scan < m_verdicts.size() ? m_verdicts.at(row.scan) : shelforder::Verdict{};
        return {QString::number(row.scan + 1), shelfStatus(row.scan), row.item >= 0 ? item.barcode : scan.itemId,
                item.title, item.author, item.callNumber, location,
                verdict.misplaced && verdict.after >= 0 ? shelfName(verdict.after) : QString(),
                verdict.misplaced && verdict.before >= 0 ? shelfName(verdict.before) : QString(), scan.time, scan.source,
                scan.uid, id, biblio};
    }
    return {item.barcode, item.title, item.author, item.callNumber, location, collection, type, scan.time, scan.source, id, biblio};
}

QString Inventory::suggestedFileName(const QString &list) const {
    const QString label = list == u"unknown"     ? QStringLiteral("not in report")
                        : list == u"misplaced" ? QStringLiteral("out of place")
                        : list == u"sequence"  ? QStringLiteral("shelf order")
                                               : list;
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
    QList<Row> rows;
    if (list == u"scanned" || list == u"sequence") {
        // Oldest first: the order things happened, or along the shelf.
        for (int scan = 0; scan < m_scans.size(); ++scan)
            rows.append({itemOf(m_scans.at(scan)), scan});
    } else if (InventoryModel *source = model(list)) {
        rows = source->rows();
        if (list == u"misplaced")
            std::reverse(rows.begin(), rows.end());
    } else {
        return false;
    }
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        setMessage(tr("Couldn't write %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    // A byte order mark so Excel reads the file as UTF-8.
    QByteArray data("\xEF\xBB\xBF");
    data += (inventory::csvLine(exportHeader(list)) + QStringLiteral("\r\n")).toUtf8();
    for (const Row &row : std::as_const(rows))
        data += (inventory::csvLine(exportRow(list, row)) + QStringLiteral("\r\n")).toUtf8();
    if (out.write(data) < 0 || !out.commit()) {
        setMessage(tr("Couldn't write %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    setMessage(tr("Saved %n row(s) to %1.", nullptr, int(rows.size())).arg(QDir::toNativeSeparators(path)));
    return true;
}

bool Inventory::exportAll(const QUrl &folderUrl) {
    const QString path = folderUrl.isLocalFile() ? folderUrl.toLocalFile() : folderUrl.toString();
    QStringList saved;
    const QStringList lists = m_mode == Mode::ShelfOrder
        ? QStringList{QStringLiteral("misplaced"), QStringLiteral("unknown"), QStringLiteral("sequence")}
        : QStringList{QStringLiteral("missing"), QStringLiteral("problems"), QStringLiteral("scanned")};
    for (const QString &list : lists) {
        if (!exportList(list, QUrl::fromLocalFile(QDir(path).filePath(suggestedFileName(list)))))
            return false;
        saved << suggestedFileName(list);
    }
    setMessage(tr("Saved %1 in %2.").arg(saved.join(QStringLiteral(", ")), QDir::toNativeSeparators(path)));
    return true;
}

// ---- Demo ------------------------------------------------------------------

QString Inventory::sampleBarcode(const QString &kind) const {
    if (m_mode == Mode::ShelfOrder && (kind == u"shelf" || kind == u"misplaced")) {
        // Along the shelf from the furthest in-order scan so far: the next
        // item, leaving every seventh behind as a gap; for "misplaced" one of
        // those gaps (out of place at once), else one well ahead.
        QList<int> line; // shelf order, the way the sweep goes
        for (const int item : m_shelfOrder)
            if (!m_items.at(item).barcode.isEmpty() && !shelforder::key(m_items.at(item)).isEmpty())
                line.append(item);
        if (m_rightToLeft)
            std::reverse(line.begin(), line.end());
        // How far along the sweep is: a jump well ahead doesn't count, so the
        // next item along shows the jump was out of place.
        QHash<int, int> positionOf;
        for (int position = 0; position < line.size(); ++position)
            positionOf.insert(line.at(position), position);
        int reached = -1;
        QStringList lastKeys; // of the last two scans along the run
        for (const Scan &scan : m_scans)
            if (const int position = positionOf.value(itemOf(scan), -1); position > reached && position <= reached + 8) {
                reached = position;
                lastKeys = QStringList{lastKeys.value(1), shelforder::key(m_items.at(line.at(position)))};
            }
        int next = reached + 1;
        while (next < line.size() && (next % 7 == 3 || m_scanOf.contains(line.at(next))))
            ++next;
        if (kind == u"shelf")
            return next < line.size() ? m_items.at(line.at(next)).barcode : QString();
        // Out of place without doubt: before both of the last two scans, or
        // after the next one along. Items with the same call number as
        // their neighbours could be in either order.
        auto ordered = [this](const QString &a, const QString &b) { return m_rightToLeft ? a > b : a < b; };
        const QString nextKey = next < line.size() ? shelforder::key(m_items.at(line.at(next))) : QString();
        QList<int> behind, ahead;
        for (int position = 0; position < line.size(); ++position) {
            if (m_scanOf.contains(line.at(position)))
                continue;
            const QString key = shelforder::key(m_items.at(line.at(position)));
            if (position < reached && lastKeys.size() == 2 && ordered(key, lastKeys.at(0)) && ordered(key, lastKeys.at(1)))
                behind << line.at(position);
            else if (position > reached + 8 && !nextKey.isEmpty() && ordered(nextKey, key))
                ahead << line.at(position);
        }
        const QList<int> &candidates = behind.isEmpty() ? ahead : behind;
        if (candidates.isEmpty())
            return {};
        return m_items.at(candidates.at(QRandomGenerator::global()->bounded(int(candidates.size())))).barcode;
    }
    QList<int> candidates;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_scanOf.contains(i) || m_items[i].barcode.isEmpty())
            continue;
        const bool problem = isProblem(i, nullptr);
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
QList<Item> Inventory::demoItems(const inventory::Scope &scope) {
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
        item.extendedSubfields = 0;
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
