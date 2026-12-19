#include "backend.h"
#include "customtheme.h"

#include "appearance.h"
#include "credentials.h"
#include "feusbtransport.h"
#include "inventory.h"
#include "secrets.h"
#include "sounds.h"
#include "station.h"
#include "taginspection.h"
#include "tagformats.h"

#include <QCoreApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QStyleHints>
#include <algorithm>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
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

// STACKS was called GIFT, before that Tag Magic, Wanddex and Retagger:
// the first time it opens, bring the newest one's data (settings, logs and
// inventories) across from the folder next to its own. The old folder is
// left as it was.
void Backend::migrateOldData(const QString &dataFolder) {
    const QDir folder(dataFolder);
    if (QFileInfo::exists(folder.filePath("settings.json")))
        return;
    for (const char *name : {"GIFT", "TagMagic", "Wanddex", "Retagger"}) {
        // Cleaned, because "STACKS/.." doesn't resolve before STACKS exists.
        const QDir old(QDir::cleanPath(folder.absoluteFilePath(QStringLiteral("../") + QLatin1String(name))));
        if (!QFileInfo::exists(old.filePath("settings.json")))
            continue;
        copyFolder(old.absolutePath(), folder.absolutePath());
        // Dracula was the default before STACKS looked like a Windows
        // program: start on the new look, which Settings → Appearance can
        // change back.
        QFile file(folder.filePath("settings.json"));
        if (file.open(QIODevice::ReadOnly)) {
            QJsonObject settings = QJsonDocument::fromJson(file.readAll()).object();
            file.close();
            if (settings.value("theme").toString() == u"dracula") {
                settings.remove("theme");
                QSaveFile save(file.fileName());
                if (save.open(QIODevice::WriteOnly) && save.write(QJsonDocument(settings).toJson()) >= 0)
                    save.commit();
            }
        }
        return;
    }
}

void Backend::copyFolder(const QString &from, const QString &to) {
    QDir().mkpath(to);
    const QDir source(from);
    for (const QString &file : source.entryList(QDir::Files | QDir::Hidden))
        QFile::copy(source.filePath(file), QDir(to).filePath(file));
    for (const QString &sub : source.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden))
        copyFolder(source.filePath(sub), QDir(to).filePath(sub));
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
        {"theme", "system"},
        {"kohaUrl", ""},
        {"kohaClientId", ""},
        // The secret itself is in the credential store; settings.json only says
        // whether one is saved. kohaClientSecret is where STACKS 1.0.0 and
        // earlier kept it, read once to move it.
        {"kohaSecretSaved", false},
        {"kohaClientSecret", ""},
        {"inventoryTick", true},
        {"kohaUpdateLastSeen", false},
        {"shelfRightToLeft", false},
        // Off: many libraries tag items before they're catalogued.
        {"writerLookup", false},
        // Staff Circ: off, so tags are only rewritten when the library chooses.
        {"circRetag", false},
        // Sites (origins) allowed to use the reader through Staff Circ, besides
        // the Koha staff address.
        {"staffCircSites", QStringList()},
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
    // A theme made in STACKS, or copied from another computer.
    if (const QString path = QDir(m_dataFolder).filePath("theme.xml"); QFile::exists(path)) {
        const QVariantMap palette = customtheme::read(path);
        if (!palette.isEmpty())
            m_customTheme = makeTheme(QStringLiteral("custom"), palette.value("name").toString(), palette);
    }
    // Match Windows follows Windows' light or dark mode as it changes.
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Backend::colorsChanged);
    {
        // Closed before loadKohaSecret may rewrite it: Windows can't replace an open file.
        QFile file(QDir(m_dataFolder).filePath("settings.json"));
        if (file.open(QIODevice::ReadOnly)) {
            const QVariantMap saved = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
            for (auto it = saved.begin(); it != saved.end(); ++it)
                if (m_settings.contains(it.key()))
                    m_settings.insert(it.key(), it.value());
        }
    }
    loadKohaSecret();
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
        else if (m_page == u"staffcirc")
            staffCircTag(result);
    });
    connect(m_station, &Station::padChanged, this, [this](const QVariantList &items) {
        if (m_page == u"staffcirc")
            m_staffCirc->setPad(items);
        else if (m_page == u"selfcheck")
            m_selfCheck->setPad(items);
    });
    connect(m_station, &Station::securitySet, this, [this](const QVariantMap &result) {
        if (m_page == u"selfcheck")
            m_selfCheck->securitySet(result);
        else
            m_staffCirc->securitySet(result);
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
    m_staffCirc = new StaffCirc(m_demo, this);
    connect(m_staffCirc, &StaffCirc::securityRequested, this, [this](int id, const QString &itemId, bool secure) {
        QMetaObject::invokeMethod(m_station, "setSecurity", Qt::QueuedConnection, Q_ARG(int, id), Q_ARG(QString, itemId),
                                  Q_ARG(bool, secure));
    });
    connect(m_staffCirc, &StaffCirc::sitesChanged, this, [this](const QStringList &sites) {
        saveSetting(QStringLiteral("staffCircSites"), sites);
    });
    connect(m_staffCirc, &StaffCirc::alert, this, [this](bool error) {
        // An item whose security didn't change sets off the gates, or doesn't;
        // so does one Koha didn't check out.
        if (m_settings.value("sounds").toBool())
            playSound(error ? QStringLiteral("error") : QStringLiteral("notice"));
    });
    // Self Check: its own settings, SIP2 account and mail server.
    m_selfCheck = new SelfCheck(m_dataFolder, this);
    connect(m_selfCheck, &SelfCheck::securityRequested, this, [this](int id, const QString &itemId, bool secure) {
        QMetaObject::invokeMethod(m_station, "setSecurity", Qt::QueuedConnection, Q_ARG(int, id), Q_ARG(QString, itemId),
                                  Q_ARG(bool, secure));
    });
    connect(m_selfCheck, &SelfCheck::sound, this, [this](const QString &kind) {
        if (m_settings.value("sounds").toBool())
            playSound(kind);
    });
    // Spine Labels looks items up with the same Koha settings, and tints its
    // previews with the theme's colours.
    m_labels = new SpineLabels(QDir(m_dataFolder).filePath("spine-labels.json"), this);
    m_labels->setPreviewTheme(colors());
    connect(this, &Backend::colorsChanged, m_labels, [this] { m_labels->setPreviewTheme(colors()); });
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

namespace {

QVariantMap themeNamed(const QString &id) {
    for (const QVariant &entry : appThemes())
        if (entry.toMap().value("id") == id)
            return entry.toMap();
    return {};
}

// Windows says whether apps should be light or dark; desktops that don't say
// get the light one.
QVariantMap systemTheme() {
    const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    QVariantMap theme = themeNamed(dark ? QStringLiteral("windows-dark") : QStringLiteral("windows-light"));
    theme.insert("id", QStringLiteral("system"));
    theme.insert("name", QObject::tr("Match Windows"));
    theme.insert("system", true);
    return theme;
}

} // namespace

QVariantList Backend::themes() const {
    QVariantList list{systemTheme()};
    if (!m_customTheme.isEmpty())
        list.append(m_customTheme);
    list.append(appThemes());
    return list;
}

QVariantMap Backend::colors() const {
    if (!m_themePreview.isEmpty())
        return m_themePreview;
    const QString id = themeId();
    if (id == u"custom" && !m_customTheme.isEmpty())
        return m_customTheme;
    const QVariantMap chosen = id == u"system" ? QVariantMap() : themeNamed(id);
    return chosen.isEmpty() ? systemTheme() : chosen;
}

bool Backend::simulator() const { return effectiveSettings().value("reader").toString() == u"simulator"; }

QVariantMap Backend::settings() const {
    QVariantMap settings = m_settings;
    settings.insert("kohaSecretSaved", m_settings.value("kohaSecretSaved").toBool()
                                           || !m_settings.value("kohaClientSecret").toString().isEmpty());
    settings.remove("kohaClientSecret");
    return settings;
}

QVariantMap Backend::effectiveSettings() const {
    QVariantMap settings = m_settings;
    settings.insert("task", pageInventory()            ? "inventory"
                            : m_page == u"inspector" ? "inspect"
                            : m_page == u"writer"    ? "write"
                            : m_page == u"staffcirc" ? "circulate"
                            : m_page == u"selfcheck" ? "circulate"
                            : m_page == u"retagger"  ? "retag"
                                                     : "inspect");
    if (m_page == u"writer")
        settings.insert(m_writer->stationSettings());
    // Self Check never rewrites tags: patrons' items go as they came.
    if (m_page == u"selfcheck")
        settings.insert("circRetag", false);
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
#ifdef STACKS_VERSION
    return QStringLiteral(STACKS_VERSION);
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

// Next to STACKS.exe when that folder is writable (the portable folder on a
// USB drive), so the report travels with the app; otherwise the data folder.
QString Backend::saveReport(const QString &report) const {
    const QStringList folders = m_dataFolder.startsWith(QDir::tempPath()) || qEnvironmentVariableIsSet("STACKS_TEST")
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
    QVariantMap saved = settings;
    if (saved.value("kohaClientSecret").toString().isEmpty())
        saved.remove("kohaClientSecret");
    QSaveFile file(QDir(m_dataFolder).filePath("settings.json"));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(QJsonObject::fromVariantMap(saved)).toJson()) < 0 || !file.commit()) {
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
    // The secret never goes to a Koha over plain http.
    settings.insert("kohaClientSecret", KohaClient::normalizeBaseUrl(m_settings.value("kohaUrl").toString()).isEmpty()
                                            ? QString() : m_kohaSecret);
    m_inventory->configure(settings);
    m_shelf->configure(settings);
    m_writer->configure(settings);
    m_staffCirc->configure(settings);
    m_labels->configure(settings);
}

void Backend::openPage(const QString &page) {
    if (page != u"home" && page != u"retagger" && page != u"inventory" && page != u"shelforder" && page != u"inspector"
        && page != u"writer" && page != u"staffcirc" && page != u"labels" && page != u"selfcheck"
        && page != u"kioskstats")
        return;
    if (page == m_page)
        return;
    // The kiosk opens only once SIP2 and the staff PIN are set up (it says
    // why in its status otherwise).
    if (page == u"selfcheck" && !m_selfCheck->start())
        return;
    if (m_page == u"selfcheck")
        m_selfCheck->stop();
    m_page = page;
    emit pageChanged();
    // Koha finds the reader only while Staff Circ is open.
    if (page == u"staffcirc")
        m_staffCirc->open();
    else
        m_staffCirc->close();
    // The reader is only in use while a tool is open, so other programs can
    // have it the rest of the time.
    stop();
    configureStation();
    if (page != u"home")
        startForPage();
    // For trying Staff Circ against a real Koha without a reader:
    // STACKS_SIMULATED_ITEMS="barcode[:kind],..." (kind as for simulate,
    // such as itg16; ISO by default) puts those tags on the simulated reader.
    if (page == u"staffcirc" && simulator() && !m_simulatedItemsPlaced) {
        m_simulatedItemsPlaced = true;
        for (const QString &entry : qEnvironmentVariable("STACKS_SIMULATED_ITEMS").split(u',', Qt::SkipEmptyParts)) {
            const QStringList parts = entry.trimmed().split(u':');
            simulateItem(parts.value(0), parts.value(1, QStringLiteral("iso")));
        }
    }
}

void Backend::startForPage() {
    // The kiosk always reads: nobody is there to connect the reader.
    if (m_page == u"selfcheck") {
        start();
        return;
    }
    if (!m_settings.value("autoStart").toBool())
        return;
    if (m_page == u"retagger" || m_page == u"inspector" || m_page == u"writer" || m_page == u"staffcirc"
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

QString Backend::kohaAccount(const QVariantMap &settings) {
    const QString url = KohaClient::normalizeBaseUrl(settings.value("kohaUrl").toString());
    const QString clientId = settings.value("kohaClientId").toString().trimmed();
    if (url.isEmpty() || clientId.isEmpty())
        return {};
    const QByteArray name = QJsonDocument(QJsonArray{QStringLiteral("koha"), url, clientId}).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(name, QCryptographicHash::Sha256).toHex());
}

void Backend::loadKohaSecret() {
    const QString legacy = m_settings.value("kohaClientSecret").toString();
    const QString account = kohaAccount(m_settings);
    if (legacy.isEmpty()) {
        if (!m_settings.value("kohaSecretSaved").toBool() || account.isEmpty())
            return;
        if (const auto secret = systemCredentials().read(QStringLiteral("Koha"), account))
            m_kohaSecret = *secret;
        else
            report(tr("Couldn't read the Koha client secret from %1. Unlock it and restart STACKS, or enter the "
                      "secret again in Koha settings.").arg(credentialStoreName()));
        return;
    }
    const QString secret = secrets::unprotect(legacy);
    m_kohaSecret = secret;
    if (!secret.isEmpty() && !account.isEmpty() && systemCredentials().write(QStringLiteral("Koha"), account, secret)) {
        m_settings.insert("kohaSecretSaved", true);
    } else if (!secret.isEmpty() && legacy.startsWith(QStringLiteral("dpapi:"))) {
        return; // Still encrypted for this Windows user: try again next time.
    } else {
        // Plain text, or encrypted for another Windows user or computer: it
        // doesn't stay in the file either way.
        m_settings.insert("kohaSecretSaved", false);
        report(secret.isEmpty()
                   ? tr("The saved Koha client secret belongs to another Windows user or computer. Enter it again in "
                        "Koha settings.")
                   : tr("The Koha client secret was saved as plain text and %1 couldn't take it, so it's been removed "
                        "from settings.json. It works until STACKS closes; enter it again in Koha settings to keep it.")
                         .arg(credentialStoreName()));
    }
    m_settings.insert("kohaClientSecret", QString());
    writeSettings(m_settings);
}

bool Backend::saveSettings(const QVariantMap &changes) {
    QVariantMap next = m_settings;
    for (auto it = changes.begin(); it != changes.end(); ++it)
        if (next.contains(it.key()))
            next.insert(it.key(), it.value());
    // Never taken from the caller: the secret itself, and whether one is saved.
    const QString secret = changes.value("kohaClientSecret").toString().trimmed();
    next.insert("kohaClientSecret", m_settings.value("kohaClientSecret"));
    next.insert("kohaSecretSaved", m_settings.value("kohaSecretSaved"));
    if (changes.contains("kohaUrl")) {
        const QString kohaUrl = next.value("kohaUrl").toString().trimmed();
        if (KohaClient::plainHttp(kohaUrl)) {
            report(tr("Use Koha's https:// address: over http://, the client secret would cross the network "
                      "unencrypted."));
            return false;
        }
        if (!kohaUrl.isEmpty() && KohaClient::normalizeBaseUrl(kohaUrl).isEmpty()) {
            report(tr("%1 isn't a web address. Enter the address of Koha's staff interface.").arg(kohaUrl));
            return false;
        }
        next.insert("kohaUrl", KohaClient::normalizeBaseUrl(kohaUrl));
    }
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
    // The Koha client secret: an empty field keeps the saved one, which is only
    // sent to the Koha address and client ID it was saved with.
    const QString oldAccount = kohaAccount(m_settings);
    const QString newAccount = kohaAccount(next);
    QString kohaSecret = m_kohaSecret;
    QString staleAccount;
    if (changes.value("forgetKohaSecret").toBool()) {
        for (const QString &account : {oldAccount, newAccount}) {
            if (!account.isEmpty() && !systemCredentials().remove(QStringLiteral("Koha"), account)) {
                report(tr("Couldn't remove the client secret from %1.").arg(credentialStoreName()));
                return false;
            }
        }
        kohaSecret.clear();
        next.insert("kohaSecretSaved", false);
        next.insert("kohaClientSecret", QString());
    } else if (!secret.isEmpty()) {
        if (newAccount.isEmpty()) {
            report(tr("Enter Koha's address and the client ID with the secret."));
            return false;
        }
        if (!systemCredentials().write(QStringLiteral("Koha"), newAccount, secret)) {
            report(tr("Couldn't save the client secret in %1, so nothing was saved. STACKS never keeps it "
                      "anywhere else.").arg(credentialStoreName()));
            return false;
        }
        if (oldAccount != newAccount)
            staleAccount = oldAccount;
        kohaSecret = secret;
        next.insert("kohaSecretSaved", true);
        next.insert("kohaClientSecret", QString());
    } else if (newAccount != oldAccount && (!m_kohaSecret.isEmpty() || next.value("kohaSecretSaved").toBool())) {
        report(tr("The client secret is only sent to the Koha address and client ID it was saved with. Enter it "
                  "again for these, or forget it."));
        return false;
    }
    if (!writeSettings(next))
        return false;
    if (!staleAccount.isEmpty())
        systemCredentials().remove(QStringLiteral("Koha"), staleAccount);
    m_kohaSecret = kohaSecret;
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
    if (id != u"system" && !(id == u"custom" && !m_customTheme.isEmpty()) && themeNamed(id).isEmpty())
        return false;
    QVariantMap next = m_settings;
    next.insert("theme", id);
    if (!writeSettings(next))
        return false;
    m_settings = next;
    emit settingsChanged();
    emit colorsChanged();
    return true;
}

QVariantMap Backend::customTheme() const {
    if (m_customTheme.isEmpty())
        return {};
    QVariantMap palette = m_customTheme.value("palette").toMap();
    palette.insert("name", m_customTheme.value("name"));
    return palette;
}

void Backend::previewTheme(const QVariantMap &palette) {
    m_themePreview = makeTheme(QStringLiteral("preview"), palette.value("name").toString(), palette);
    emit colorsChanged();
}

void Backend::endThemePreview() {
    if (m_themePreview.isEmpty())
        return;
    m_themePreview.clear();
    emit colorsChanged();
}

bool Backend::saveCustomTheme(const QVariantMap &palette) {
    QVariantMap named = palette;
    if (named.value("name").toString().trimmed().isEmpty())
        named.insert("name", tr("Custom"));
    named.insert("name", named.value("name").toString().trimmed().left(60));
    QString error;
    if (!QDir().mkpath(m_dataFolder) || !customtheme::write(QDir(m_dataFolder).filePath("theme.xml"), named, &error)) {
        report(error.isEmpty() ? tr("Couldn't save the theme.") : error);
        return false;
    }
    m_customTheme = makeTheme(QStringLiteral("custom"), named.value("name").toString(), named);
    m_themePreview.clear();
    if (themeId() == u"custom")
        emit colorsChanged();
    else
        saveTheme(QStringLiteral("custom"));
    report(tr("The %1 theme is saved as theme.xml in the data folder.").arg(named.value("name").toString()));
    return true;
}

bool Backend::importTheme(const QUrl &url) {
    QString error;
    const QVariantMap palette = customtheme::read(url.toLocalFile(), &error);
    if (palette.isEmpty()) {
        report(error);
        return false;
    }
    return saveCustomTheme(palette);
}

bool Backend::exportTheme(const QUrl &url) {
    QString error;
    if (m_customTheme.isEmpty() || !customtheme::write(url.toLocalFile(), customTheme(), &error)) {
        report(error.isEmpty() ? tr("There's no custom theme to export.") : error);
        return false;
    }
    report(tr("Saved the theme to %1.").arg(QDir::toNativeSeparators(url.toLocalFile())));
    return true;
}

bool Backend::deleteCustomTheme() {
    if (m_customTheme.isEmpty())
        return false;
    QFile::remove(QDir(m_dataFolder).filePath("theme.xml"));
    m_customTheme.clear();
    if (themeId() == u"custom")
        saveTheme(QStringLiteral("system"));
    else
        emit colorsChanged();
    report(tr("The custom theme is deleted."));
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
    saveSetting(QStringLiteral("writerLookup"), on);
    configureInventory();
}

void Backend::setCircRetag(bool on) {
    if (on == m_settings.value("circRetag").toBool())
        return;
    saveSetting(QStringLiteral("circRetag"), on);
    configureStation();
}

void Backend::saveSetting(const QString &key, const QVariant &value) {
    QVariantMap next = m_settings;
    next.insert(key, value);
    writeSettings(next);
    m_settings = next;
    emit settingsChanged();
    if (key == u"staffCircSites")
        configureInventory();
}

void Backend::staffCircTag(const QVariantMap &result) {
    m_staffCirc->handleTag(result);
    // Rewrites go in retag-log.csv, with Retagger's.
    const QString outcome = result.value("outcome").toString();
    if (outcome == u"converted" || outcome == u"unconverted") {
        QVariantMap logged = result;
        if (outcome == u"unconverted")
            logged.insert("outcome", QStringLiteral("failed"));
        appendLog(logged);
    }
    if (outcome == u"unconverted" && m_settings.value("sounds").toBool())
        playSound(QStringLiteral("notice"));
}

void Backend::simulateItem(const QString &barcode, const QString &kind) {
    if (simulator() && !barcode.trimmed().isEmpty())
        QMetaObject::invokeMethod(m_station, "simulateItem", Qt::QueuedConnection, Q_ARG(QString, barcode.trimmed()),
                                  Q_ARG(QString, QString()), Q_ARG(QString, kind));
}

void Backend::start() {
    // The start screen and Spine Labels leave the reader free.
    if (!usesReader())
        return;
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
    out << tr("STACKS %1 Inspector, %n tag(s)", nullptr, int(m_inspections.size())).arg(version()) << "\n";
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
