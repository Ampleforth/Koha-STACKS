#include "backend.h"

#include "appearance.h"
#include "feusbtransport.h"
#include "inventory.h"
#include "secrets.h"
#include "sounds.h"
#include "station.h"
#include "taginspection.h"
#include "tagformats.h"

#include <QCoreApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <algorithm>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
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

QString csvHeader() { return QStringLiteral("time,uid,item_id,old_format,outcome,afi,message,detail"); }

QString csvLine(const QVariantMap &r) {
    QStringList fields;
    for (const char *key : {"time", "uid", "itemId", "fromName", "outcome", "afi", "message", "detail"})
        fields.append(csvField(r.value(key).toString()));
    return fields.join(u',');
}

bool isHexByte(const QString &text) {
    static const QRegularExpression pattern(QStringLiteral("^(0x)?[0-9A-Fa-f]{1,2}$"));
    return pattern.match(text.trimmed()).hasMatch();
}

} // namespace

// Tag Magic was called Wanddex, and before that Retagger: the first time it
// opens, bring the newest one's settings, log and inventory in progress
// across from the folder next to its own. The old folder is left as it was.
void Backend::migrateOldData(const QString &dataFolder) {
    const QDir folder(dataFolder);
    if (QFileInfo::exists(folder.filePath("settings.json")))
        return;
    for (const char *name : {"Wanddex", "Retagger"}) {
        // Cleaned, because "TagMagic/.." doesn't resolve before TagMagic exists.
        const QDir old(QDir::cleanPath(folder.absoluteFilePath(QStringLiteral("../") + QLatin1String(name))));
        if (!QFileInfo::exists(old.filePath("settings.json")))
            continue;
        QDir().mkpath(dataFolder);
        for (const char *file : {"settings.json", "retag-log.csv"})
            QFile::copy(old.filePath(QLatin1String(file)), folder.filePath(QLatin1String(file)));
        const QDir inventory(old.filePath("inventory"));
        if (inventory.exists()) {
            QDir().mkpath(folder.filePath("inventory"));
            for (const QString &file : inventory.entryList(QDir::Files))
                QFile::copy(inventory.filePath(file), folder.filePath("inventory/" + file));
        }
        return;
    }
}

QVariantMap Backend::defaultSettings() {
#if defined(Q_OS_WIN)
    const QString reader = QStringLiteral("feusb");
#else
    // Without FEIG's Linux library there is no reader to talk to; preview
    // with the simulated one.
    const QString reader = FeusbTransport::libraryLocation().isEmpty() ? QStringLiteral("simulator") : QStringLiteral("feusb");
#endif
    QVariantMap settings{
        {"reader", reader},
        {"busAddress", "FF"},
        {"networkHost", ""},
        {"networkPort", 10001},
        {"pollInterval", 250},
        {"reverseBlockBytes", true},
        {"autoStart", true},
        {"writeTags", true},
        {"danish", true},
        {"threeM", true},
        {"plainText", true},
        {"itg16", true},
        {"itgHeaders", "00, 10, 16"},
        {"techLogic", true},
        {"techLogicLayout", "auto"},
        {"finalCharacter", "auto"},
        {"barcodeLength", 14},
        {"barcodePrefix", ""},
        {"checkDigit", true},
        {"ownerInstitution", ""},
        {"afiMode", "secured"},
        {"afiSecured", "07"},
        {"afiLoan", "C2"},
        {"sounds", true},
        {"noticeSound", true},
        {"successSound", ""},
        {"errorSound", ""},
        {"logCommunication", false},
        {"theme", "dracula"},
        {"kohaUrl", ""},
        {"kohaClientId", ""},
        {"kohaClientSecret", ""},
        {"inventoryTick", true},
        {"kohaUpdateLastSeen", false},
        {"shelfRightToLeft", false},
        // Off: many libraries tag items before they're catalogued.
        {"writerLookup", false},
    };
    settings.insert(inventory::Rules::defaults());
    return settings;
}

Backend::Backend(const QString &dataFolder, bool demo, QObject *parent)
    : QObject(parent),
      m_dataFolder(dataFolder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                                        : dataFolder),
      m_demo(demo), m_settings(defaultSettings()), m_sounds(new Sounds(this)) {
    if (dataFolder.isEmpty())
        migrateOldData(m_dataFolder);
    QFile file(QDir(m_dataFolder).filePath("settings.json"));
    if (file.open(QIODevice::ReadOnly)) {
        const QVariantMap saved = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
        for (auto it = saved.begin(); it != saved.end(); ++it)
            if (m_settings.contains(it.key()))
                m_settings.insert(it.key(), it.value());
    }
    for (const char *key : {"converted", "already", "readonly", "skipped", "failed"})
        m_counts.insert(key, 0);

    m_station = new Station;
    m_station->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_station, &QObject::deleteLater);
    connect(m_station, &Station::readerChanged, this, [this](const QString &state, const QString &text) {
        m_readerState = state;
        m_readerText = text;
        emit readerChanged();
    });
    connect(m_station, &Station::phaseChanged, this, [this](const QString &phase) {
        if (phase != m_phase) {
            m_phase = phase;
            emit phaseChanged();
        }
    });
    connect(m_station, &Station::fieldChanged, this, [this](int tags) {
        if (tags != m_fieldCount) {
            m_fieldCount = tags;
            emit fieldChanged();
        }
    });
    connect(m_station, &Station::tagFinished, this, [this](const QVariantMap &result) {
        if (Inventory *inventory = pageInventory())
            inventory->handleTag(result);
        else if (m_page == u"retagger")
            record(result);
        else if (m_page == u"inspector")
            recordInspection(result);
        else if (m_page == u"writer")
            m_writer->handleTag(result);
    });
    connect(m_station, &Station::connectionTested, this,
            [this](bool, const QString &summary, const QString &report) {
        m_testResult = summary;
        if (const QString path = saveReport(report); !path.isEmpty())
            m_testResult += u'\n' + tr("The full report is in %1.").arg(QDir::toNativeSeparators(path));
        emit testResultChanged();
    });
    m_thread.setObjectName("reader");
    m_thread.start();
    configureStation();

    m_inventory = new Inventory(m_dataFolder, m_demo, this);
    m_shelf = new Inventory(m_dataFolder, m_demo, this, Inventory::Mode::ShelfOrder);
    m_writer = new TagWriter(m_dataFolder, m_demo, this);
    connect(m_writer, &TagWriter::stationChanged, this, [this] {
        if (m_page == u"writer")
            configureStation();
    });
    connect(m_writer, &TagWriter::tagHandled, this, &Backend::writerHandled);
    configureInventory();
    connect(m_inventory, &Inventory::scanned, this, &Backend::inventoryScanned);
    connect(m_shelf, &Inventory::scanned, this, &Backend::shelfScanned);
    for (Inventory *inventory : {m_inventory, m_shelf}) {
        // A new report or sweep: every tag counts again, and reading can start.
        connect(inventory, &Inventory::reportReady, this, [this, inventory] {
            if (pageInventory() != inventory)
                return;
            QMetaObject::invokeMethod(m_station, &Station::forgetScans, Qt::QueuedConnection);
            startForPage();
        });
        connect(inventory, &Inventory::stateChanged, this, [this, inventory] {
            if (pageInventory() == inventory && inventory->state() == u"empty")
                stop();
        });
    }
}

Inventory *Backend::pageInventory() const {
    return m_page == u"inventory" ? m_inventory : m_page == u"shelforder" ? m_shelf : nullptr;
}

Backend::~Backend() {
    QMetaObject::invokeMethod(m_station, &Station::shutdown, Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

QVariantList Backend::themes() const { return appThemes(); }

bool Backend::simulator() const { return effectiveSettings().value("reader").toString() == u"simulator"; }

QVariantMap Backend::settings() const {
    QVariantMap settings = m_settings;
    settings.insert("kohaSecretSaved", !m_settings.value("kohaClientSecret").toString().isEmpty());
    settings.remove("kohaClientSecret");
    return settings;
}

QVariantMap Backend::effectiveSettings() const {
    QVariantMap settings = m_settings;
    settings.insert("task", pageInventory()            ? "inventory"
                            : m_page == u"inspector" ? "inspect"
                            : m_page == u"writer"    ? "write"
                                                     : "retag");
    if (m_page == u"writer")
        settings.insert(m_writer->stationSettings());
    // The security check needs each tag's AFI; Shelf Order sweeps faster without.
    settings.insert("readAfi", m_page == u"inventory" && m_settings.value("problemSecurity").toBool());
    settings.remove("kohaClientSecret");
    if (m_demo)
        settings.insert("reader", "simulator");
    if (settings.value("logCommunication").toBool())
        settings.insert("communicationLogPath", QDir(m_dataFolder).filePath("reader-communication.log"));
    return settings;
}

QVariantMap Backend::counts() const { return m_counts; }

QString Backend::libraryLocation() const { return FeusbTransport::libraryLocation(); }

QString Backend::logFile() const { return QDir::toNativeSeparators(QDir(m_dataFolder).filePath("retag-log.csv")); }

QString Backend::version() const {
#ifdef TAGMAGIC_VERSION
    return QStringLiteral(TAGMAGIC_VERSION);
#else
    return QStringLiteral("dev");
#endif
}

QString Backend::licenseText() const {
    QFile license(":/LICENSE");
    if (!license.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(license.readAll());
}

// Next to TagMagic.exe when that folder is writable (the portable folder on a
// USB drive), so the report travels with the app; otherwise the data folder.
QString Backend::saveReport(const QString &report) const {
    const QStringList folders = m_dataFolder.startsWith(QDir::tempPath()) || qEnvironmentVariableIsSet("TAGMAGIC_TEST")
        ? QStringList{m_dataFolder}
        : QStringList{QCoreApplication::applicationDirPath(), m_dataFolder};
    for (const QString &folder : folders) {
        QDir().mkpath(folder);
        QSaveFile file(QDir(folder).filePath("connection-test.txt"));
        if (file.open(QIODevice::WriteOnly | QIODevice::Text) && file.write(report.toUtf8()) >= 0 && file.commit())
            return file.fileName();
    }
    return {};
}

void Backend::report(const QString &message) {
    m_status = message;
    emit statusChanged();
}

bool Backend::writeSettings(const QVariantMap &settings) {
    if (!QDir().mkpath(m_dataFolder)) {
        report(tr("Couldn't create %1.").arg(QDir::toNativeSeparators(m_dataFolder)));
        return false;
    }
    QSaveFile file(QDir(m_dataFolder).filePath("settings.json"));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(QJsonObject::fromVariantMap(settings)).toJson()) < 0 || !file.commit()) {
        report(tr("Couldn't save the settings."));
        return false;
    }
    return true;
}

void Backend::configureStation() {
    QMetaObject::invokeMethod(m_station, "configure", Qt::QueuedConnection, Q_ARG(QVariantMap, effectiveSettings()));
}

void Backend::configureInventory() {
    QVariantMap settings = m_settings;
    settings.insert("kohaClientSecret", secrets::unprotect(m_settings.value("kohaClientSecret").toString()));
    m_inventory->configure(settings);
    m_shelf->configure(settings);
    m_writer->configure(settings);
}

void Backend::openPage(const QString &page) {
    if (page != u"home" && page != u"retagger" && page != u"inventory" && page != u"shelforder" && page != u"inspector"
        && page != u"writer")
        return;
    if (page == m_page)
        return;
    m_page = page;
    emit pageChanged();
    // The reader is only in use while a tool is open, so other programs can
    // have it the rest of the time.
    stop();
    configureStation();
    if (page != u"home")
        startForPage();
}

void Backend::startForPage() {
    if (!m_settings.value("autoStart").toBool())
        return;
    if (m_page == u"retagger" || m_page == u"inspector" || m_page == u"writer"
        || (pageInventory() && pageInventory()->state() == u"ready"))
        start();
}

void Backend::inventoryScanned(const QString &list, bool repeat) {
    if (repeat || !m_settings.value("sounds").toBool())
        return;
    if (list == u"found") {
        if (m_settings.value("inventoryTick").toBool())
            playSound(QStringLiteral("tick"));
    } else if (list == u"unknown") {
        playSound(QStringLiteral("notice"));
    } else {
        playSound(QStringLiteral("error"));
    }
}

void Backend::shelfScanned(const QString &list, bool repeat) {
    if (repeat || !m_settings.value("sounds").toBool())
        return;
    if (list == u"order") {
        if (m_settings.value("inventoryTick").toBool())
            playSound(QStringLiteral("tick"));
    } else if (list == u"unknown" || list == u"nocall") {
        playSound(QStringLiteral("notice"));
    } else {
        playSound(QStringLiteral("error"));
    }
}

bool Backend::saveSettings(const QVariantMap &changes) {
    QVariantMap next = m_settings;
    for (auto it = changes.begin(); it != changes.end(); ++it)
        if (next.contains(it.key()))
            next.insert(it.key(), it.value());
    // An empty secret field keeps the saved secret; "forgetKohaSecret" clears it.
    const QString secret = changes.value("kohaClientSecret").toString().trimmed();
    next.insert("kohaClientSecret", changes.value("forgetKohaSecret").toBool() ? QString()
                                    : secret.isEmpty()                         ? m_settings.value("kohaClientSecret").toString()
                                                                               : secrets::protect(secret));
    const QString kohaUrl = next.value("kohaUrl").toString().trimmed();
    if (!kohaUrl.isEmpty() && KohaClient::normalizeBaseUrl(kohaUrl).isEmpty()) {
        report(tr("%1 isn't a web address. Enter the address of Koha's staff interface.").arg(kohaUrl));
        return false;
    }
    next.insert("kohaUrl", KohaClient::normalizeBaseUrl(kohaUrl));
    next.insert("kohaClientId", next.value("kohaClientId").toString().trimmed());

    for (const char *key : {"busAddress", "afiSecured", "afiLoan"}) {
        if (!isHexByte(next.value(key).toString())) {
            report(tr("%1 isn't a hexadecimal byte (00 to FF).").arg(next.value(key).toString()));
            return false;
        }
        next.insert(key, next.value(key).toString().trimmed().remove(QStringLiteral("0x"), Qt::CaseInsensitive)
                             .toUpper().rightJustified(2, u'0'));
    }
    if (next.value("afiSecured") == next.value("afiLoan")) {
        report(tr("The AFI for items in the library and on loan must differ."));
        return false;
    }
    const QStringList headers = next.value("itgHeaders").toString().split(u',', Qt::SkipEmptyParts);
    if (headers.isEmpty() || !std::all_of(headers.begin(), headers.end(), [](const QString &h) { return isHexByte(h); })) {
        report(tr("ITG 16 header bytes must be hexadecimal bytes separated by commas, such as 00, 10, 16."));
        return false;
    }
    const QString isil = next.value("ownerInstitution").toString().trimmed();
    if (!isil.isEmpty() && !tags::validIsil(isil)) {
        report(tr("%1 isn't a valid ISIL. Use letters, digits, - : and /, up to 16 characters.").arg(isil));
        return false;
    }
    next.insert("ownerInstitution", isil);
    next.insert("networkHost", next.value("networkHost").toString().trimmed());
    const int port = next.value("networkPort").toInt();
    if (port < 1 || port > 65535) {
        report(tr("The port must be between 1 and 65535."));
        return false;
    }
    if (next.value("reader").toString() == u"tcp" && next.value("networkHost").toString().isEmpty()) {
        report(tr("Enter the network reader's IP address."));
        return false;
    }
    const int length = next.value("barcodeLength").toInt();
    if (length < 0 || length > 32) {
        report(tr("Barcode length must be between 0 (any) and 32."));
        return false;
    }
    if (!writeSettings(next))
        return false;
    const bool readerChanged = next.value("reader") != m_settings.value("reader");
    m_settings = next;
    emit settingsChanged();
    configureStation();
    configureInventory();
    if (readerChanged) {
        m_testResult.clear();
        emit testResultChanged();
    }
    report(tr("Settings saved."));
    return true;
}

bool Backend::saveTheme(const QString &id) {
    const auto list = appThemes();
    if (!std::any_of(list.begin(), list.end(), [&](const QVariant &theme) { return theme.toMap().value("id") == id; }))
        return false;
    QVariantMap next = m_settings;
    next.insert("theme", id);
    if (!writeSettings(next))
        return false;
    m_settings = next;
    emit settingsChanged();
    return true;
}

void Backend::setWriteTags(bool write) {
    if (write == writeTags())
        return;
    QVariantMap next = m_settings;
    next.insert("writeTags", write);
    writeSettings(next);
    m_settings = next;
    emit settingsChanged();
    configureStation();
}

void Backend::setWriterLookup(bool on) {
    if (on == m_settings.value("writerLookup").toBool())
        return;
    QVariantMap next = m_settings;
    next.insert("writerLookup", on);
    writeSettings(next);
    m_settings = next;
    emit settingsChanged();
    configureInventory();
}

void Backend::start() {
    QMetaObject::invokeMethod(m_station, &Station::start, Qt::QueuedConnection);
}

void Backend::stop() {
    QMetaObject::invokeMethod(m_station, &Station::stop, Qt::QueuedConnection);
}

void Backend::testConnection() {
    m_testResult = tr("Testing…");
    emit testResultChanged();
    QMetaObject::invokeMethod(m_station, &Station::testConnection, Qt::QueuedConnection);
}

void Backend::simulate(const QString &kind) {
    QMetaObject::invokeMethod(m_station, "simulate", Qt::QueuedConnection, Q_ARG(QString, kind));
}

void Backend::simulateScan(const QString &kind) {
    if (kind == u"unreadable") {
        simulate(QStringLiteral("blank"));
        return;
    }
    Inventory *inventory = m_page == u"shelforder" ? m_shelf : m_inventory;
    const QString barcode = inventory->sampleBarcode(kind == u"security" ? QStringLiteral("shelf") : kind);
    if (barcode.isEmpty()) {
        report(kind == u"problem"     ? tr("Every problem item in this report has been scanned.")
               : kind == u"misplaced" ? tr("No item in this report is far enough from the last one scanned.")
                                      : tr("Every item expected on the shelf has been scanned."));
        return;
    }
    // "security": the tag says on loan though Koha says it's on the shelf.
    const QString afi = kind == u"security" ? m_settings.value("afiLoan").toString() : QString();
    QMetaObject::invokeMethod(m_station, "simulateItem", Qt::QueuedConnection, Q_ARG(QString, barcode), Q_ARG(QString, afi));
}

void Backend::playSound(const QString &kind) {
    const QString file = kind == u"success" ? m_settings.value("successSound").toString()
                       : kind == u"error"   ? m_settings.value("errorSound").toString()
                                            : QString();
    m_sounds->play(kind, file);
}

void Backend::record(const QVariantMap &result) {
    m_results.prepend(result);
    while (m_results.size() > MaxResults)
        m_results.removeLast();
    const QString outcome = result.value("outcome").toString();
    m_counts.insert(outcome, m_counts.value(outcome).toInt() + 1);
    appendLog(result);
    emit resultsChanged();
    emit tagFinished(result);
    if (!m_settings.value("sounds").toBool())
        return;
    if (outcome == u"converted")
        playSound(QStringLiteral("success"));
    else if (outcome == u"already" || outcome == u"readonly") {
        if (m_settings.value("noticeSound").toBool())
            playSound(QStringLiteral("notice"));
    } else {
        playSound(QStringLiteral("error"));
    }
}

void Backend::writerHandled(const QVariantMap &result) {
    if (!m_settings.value("sounds").toBool())
        return;
    const QString outcome = result.value("outcome").toString();
    if (outcome == u"written")
        playSound(QStringLiteral("success"));
    else if (outcome == u"failed")
        playSound(QStringLiteral("error"));
    else if (m_settings.value("noticeSound").toBool() || outcome == u"occupied")
        // A tag that holds other data waits for a decision, so it always sounds.
        playSound(QStringLiteral("notice"));
}

void Backend::recordInspection(const QVariantMap &result) {
    m_inspections.prepend(result);
    while (m_inspections.size() > MaxResults)
        m_inspections.removeLast();
    emit inspectionsChanged();
    if (m_settings.value("sounds").toBool())
        playSound(result.value("outcome").toString() == u"read" ? QStringLiteral("tick") : QStringLiteral("error"));
}

void Backend::readAgain() {
    QMetaObject::invokeMethod(m_station, &Station::readAgain, Qt::QueuedConnection);
}

QString Backend::inspectionText(int index) const {
    if (index < 0 || index >= m_inspections.size())
        return {};
    const QVariantMap inspection = m_inspections.at(index).toMap();
    if (inspection.value("outcome").toString() != u"read")
        return tr("Tag %1: %2").arg(inspection.value("uid").toString(), inspection.value("message").toString()) + u'\n';
    return inspection::text(inspection);
}

bool Backend::copyInspection(int index) {
    const QString text = inspectionText(index);
    if (text.isEmpty())
        return false;
    QGuiApplication::clipboard()->setText(text);
    report(tr("Copied tag %1 to the clipboard.").arg(m_inspections.at(index).toMap().value("uid").toString()));
    return true;
}

bool Backend::saveInspections(const QUrl &url) {
    const QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        report(tr("Couldn't write %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    QTextStream out(&file);
    out << tr("Tag Magic %1 Inspector, %n tag(s)", nullptr, int(m_inspections.size())).arg(version()) << "\n";
    // Oldest first, the order they were read.
    for (qsizetype i = m_inspections.size() - 1; i >= 0; --i)
        out << "\n" << QString(60, u'-') << "\n" << inspectionText(int(i));
    out.flush();
    if (!file.commit()) {
        report(tr("Couldn't write %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    report(tr("Saved %n tag(s) to %1.", nullptr, int(m_inspections.size())).arg(QDir::toNativeSeparators(path)));
    return true;
}

void Backend::clearInspections() {
    m_inspections.clear();
    emit inspectionsChanged();
    report({});
}

void Backend::appendLog(const QVariantMap &result) {
    QDir().mkpath(m_dataFolder);
    QFile file(QDir(m_dataFolder).filePath("retag-log.csv"));
    const bool fresh = !file.exists() || file.size() == 0;
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream out(&file);
    if (fresh)
        out << csvHeader() << "\n";
    out << csvLine(result) << "\n";
}

void Backend::clearResults() {
    // A fresh list: tags read again show up again.
    QMetaObject::invokeMethod(m_station, &Station::forgetFinished, Qt::QueuedConnection);
    m_results.clear();
    for (auto it = m_counts.begin(); it != m_counts.end(); ++it)
        it.value() = 0;
    emit resultsChanged();
}

bool Backend::exportResults(const QUrl &url) {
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

void Backend::openDataFolder() {
    QDir().mkpath(m_dataFolder);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_dataFolder));
}
