#include "tagwriter.h"

#include "inventory.h"
#include "stationsettings.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QTextStream>

namespace {

constexpr int MaxResults = 500;

QString csvField(const QString &value) {
    QString text = value;
    if (text.contains(u',') || text.contains(u'"') || text.contains(u'\n')) {
        text.replace(u'"', QStringLiteral("\"\""));
        text = u'"' + text + u'"';
    }
    return text;
}

QString csvHeader() { return QStringLiteral("time,uid,item_id,title,old_format,old_item_id,outcome,afi,message"); }

QString csvLine(const QVariantMap &r) {
    QStringList fields;
    for (const char *key : {"time", "uid", "itemId", "title", "fromName", "oldItemId", "outcome", "afi", "message"})
        fields.append(csvField(r.value(key).toString()));
    return fields.join(u',');
}

} // namespace

TagWriter::TagWriter(const QString &dataFolder, bool demo, QObject *parent)
    : QObject(parent), m_dataFolder(dataFolder), m_demo(demo) {
    for (const char *key : {"written", "already", "failed"})
        m_counts.insert(key, 0);
    connect(&m_koha, &KohaClient::itemsFound, this, &TagWriter::foundInKoha);
    connect(&m_koha, &KohaClient::failed, this, [this](const QString &message) {
        if (m_lookup.value("state").toString() != u"looking")
            return;
        m_lookup.insert("state", "failed");
        m_lookup.insert("message", message);
        emit lookupChanged();
    });
}

void TagWriter::configure(const QVariantMap &settings) {
    const StationSettings station = StationSettings::fromMap(settings);
    m_rules = station.decode.rules;
    m_ownerInstitution = station.ownerInstitution;
    const KohaClient::Config config{settings.value("kohaUrl").toString(), settings.value("kohaClientId").toString(),
                                    settings.value("kohaClientSecret").toString()};
    const KohaClient::Config previous = m_koha.config();
    const bool kohaMoved = previous.baseUrl != config.baseUrl || previous.clientId != config.clientId
                        || previous.clientSecret != config.clientSecret;
    m_koha.setConfig(config);
    const bool lookupOn = settings.value("writerLookup").toBool();
    if (lookupOn == m_lookupOn && !kohaMoved)
        return;
    m_lookupOn = lookupOn;
    // Turned on (or Koha changed) with a barcode waiting: look it up now.
    if (!m_barcode.isEmpty())
        startLookup();
}

QVariantMap TagWriter::stationSettings() const {
    return {{"writeItemId", m_barcode}, {"writeJob", m_job}, {"overwriteUid", m_overwriteUid}};
}

QString TagWriter::logFile() const { return QDir::toNativeSeparators(QDir(m_dataFolder).filePath("tag-writer-log.csv")); }

bool TagWriter::setBarcode(const QString &text) {
    const QString barcode = text.trimmed();
    if (barcode.isEmpty())
        return false;
    QString problem = tags::barcodeProblem(barcode, m_rules);
    QString encodeError;
    if (problem.isEmpty() && tags::encodeIso28560(barcode, m_ownerInstitution, &encodeError).isEmpty())
        problem = encodeError;
    if (!problem.isEmpty()) {
        // A barcode already waiting stays.
        m_problem = problem;
        emit barcodeChanged();
        return false;
    }
    m_problem.clear();
    m_barcode = barcode;
    ++m_job;
    m_overwriteUid.clear();
    m_occupied.clear();
    m_onReader.clear();
    emit barcodeChanged();
    emit occupiedChanged();
    emit onReaderChanged();
    startLookup();
    emit stationChanged();
    return true;
}

void TagWriter::cancelBarcode() {
    m_barcode.clear();
    m_problem.clear();
    m_overwriteUid.clear();
    m_lookup.clear();
    m_occupied.clear();
    m_koha.cancel();
    emit barcodeChanged();
    emit lookupChanged();
    emit occupiedChanged();
    // The tag on the reader is read again, to show what it holds.
    emit stationChanged();
}

void TagWriter::overwrite() {
    if (m_barcode.isEmpty() || m_occupied.isEmpty())
        return;
    m_overwriteUid = m_occupied.value("uid").toString();
    m_occupied.clear();
    emit occupiedChanged();
    emit stationChanged();
}

void TagWriter::startLookup() {
    m_koha.cancel();
    if (!m_lookupOn) {
        m_lookup.clear();
        emit lookupChanged();
        return;
    }
    m_lookup = {{"barcode", m_barcode}};
    if (m_demo) {
        QList<inventory::Item> items;
        for (const inventory::Item &item : Inventory::demoCatalog())
            if (item.barcode == m_barcode)
                items.append(item);
        foundInKoha(m_barcode, items);
        return;
    }
    if (!m_koha.configured()) {
        m_lookup.insert("state", "off");
        emit lookupChanged();
        return;
    }
    m_lookup.insert("state", "looking");
    emit lookupChanged();
    m_koha.lookupBarcode(m_barcode);
}

void TagWriter::foundInKoha(const QString &barcode, const QList<inventory::Item> &items) {
    if (barcode != m_barcode)
        return;
    m_lookup = {{"barcode", barcode}, {"count", int(items.size())}};
    if (items.isEmpty()) {
        m_lookup.insert("state", "missing");
        emit lookupChanged();
        return;
    }
    const inventory::Item &item = items.first();
    QStringList status;
    if (item.withdrawn)
        status << tr("withdrawn");
    if (item.lost)
        status << tr("lost");
    if (!item.dueDate.isEmpty())
        status << tr("checked out");
    if (item.damaged)
        status << tr("damaged");
    m_lookup.insert("state", "found");
    m_lookup.insert("title", item.title);
    m_lookup.insert("author", item.author);
    m_lookup.insert("callNumber", item.callNumber);
    m_lookup.insert("library", item.homeLibraryName.isEmpty() ? item.homeLibrary : item.homeLibraryName);
    m_lookup.insert("status", status.join(QStringLiteral(", ")));
    emit lookupChanged();
}

void TagWriter::handleTag(const QVariantMap &result) {
    const QString outcome = result.value("outcome").toString();
    // A result for the barcode still waiting, rather than one replaced since.
    const bool current = !m_barcode.isEmpty() && result.value("job").toInt() == m_job;
    if (outcome == u"read") {
        m_onReader = result;
        emit onReaderChanged();
        return;
    }
    if (outcome == u"occupied") {
        if (!current)
            return;
        m_occupied = result;
        emit occupiedChanged();
        emit tagHandled(result);
        return;
    }
    QVariantMap entry = result;
    entry.remove("job");
    entry.remove("round");
    if (m_lookup.value("state").toString() == u"found" && m_lookup.value("barcode") == entry.value("itemId"))
        entry.insert("title", m_lookup.value("title"));
    record(entry);
    if (!m_occupied.isEmpty()) {
        m_occupied.clear();
        emit occupiedChanged();
    }
    if (current && outcome != u"failed") {
        // The barcode is on its tag: the box is free for the next one.
        m_barcode.clear();
        m_overwriteUid.clear();
        m_lookup.clear();
        emit barcodeChanged();
        emit lookupChanged();
        emit stationChanged();
    }
    emit tagHandled(entry);
}

void TagWriter::record(QVariantMap result) {
    m_results.prepend(result);
    while (m_results.size() > MaxResults)
        m_results.removeLast();
    const QString outcome = result.value("outcome").toString();
    m_counts.insert(outcome, m_counts.value(outcome).toInt() + 1);
    appendLog(result);
    emit resultsChanged();
}

void TagWriter::appendLog(const QVariantMap &result) {
    QDir().mkpath(m_dataFolder);
    QFile file(QDir(m_dataFolder).filePath("tag-writer-log.csv"));
    const bool fresh = !file.exists() || file.size() == 0;
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream out(&file);
    if (fresh)
        out << csvHeader() << "\n";
    out << csvLine(result) << "\n";
}

void TagWriter::clearResults() {
    m_results.clear();
    for (auto it = m_counts.begin(); it != m_counts.end(); ++it)
        it.value() = 0;
    emit resultsChanged();
    report({});
}

bool TagWriter::exportResults(const QUrl &url) {
    const QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        report(tr("Couldn't write %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    QTextStream out(&file);
    out << csvHeader() << "\n";
    for (auto it = m_results.crbegin(); it != m_results.crend(); ++it)
        out << csvLine(it->toMap()) << "\n";
    out.flush();
    if (!file.commit()) {
        report(tr("Couldn't write %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    report(tr("Saved %n result(s) to %1.", nullptr, int(m_results.size())).arg(QDir::toNativeSeparators(path)));
    return true;
}

QString TagWriter::sampleBarcode() const {
    QSet<QString> used{m_barcode};
    for (const QVariant &result : m_results)
        used.insert(result.toMap().value("itemId").toString());
    for (const inventory::Item &item : Inventory::demoCatalog())
        if (!used.contains(item.barcode))
            return item.barcode;
    return {};
}

void TagWriter::report(const QString &message) {
    m_status = message;
    emit statusChanged();
}
