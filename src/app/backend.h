#pragma once

#include "kohabrowser.h"
#include "kohasession.h"
#include "inventory.h"
#include "selfcheck.h"
#include "spinelabels.h"
#include "staffcirc.h"
#include "tagwriter.h"

#include <QObject>
#include <QThread>
#include <QUrl>
#include <QVariant>

class Sounds;
class Station;

// What the window sees: settings, the page (the start screen or a tool), the
// reader's state, Retagger's results, the tags Inspector read, Tag Writer and
// Staff Circ.
// The reader runs on a worker thread (Station) and works for whichever tool is
// open.
class Backend : public QObject {
    Q_OBJECT
    // "home", "retagger", "inventory", "shelforder", "inspector", "writer",
    // "staffcirc", "labels" (Spine Labels), "selfcheck" (the Self Check
    // kiosk, which only opens once it's set up) or "kioskstats"
    Q_PROPERTY(QString page READ page NOTIFY pageChanged)
    // Whether the open page works with the reader (every tool but Spine Labels
    // and Kiosk Stats).
    Q_PROPERTY(bool usesReader READ usesReader NOTIFY pageChanged)
    // The librarian signed in to Koha, for every module.
    Q_PROPERTY(KohaSession *koha READ koha CONSTANT)
    Q_PROPERTY(KohaBrowser *kohaBrowser READ kohaBrowser CONSTANT)
    Q_PROPERTY(Inventory *inventory READ inventory CONSTANT)
    Q_PROPERTY(Inventory *shelf READ shelf CONSTANT)
    Q_PROPERTY(TagWriter *writer READ writer CONSTANT)
    Q_PROPERTY(StaffCirc *staffCirc READ staffCirc CONSTANT)
    Q_PROPERTY(SpineLabels *labels READ labels CONSTANT)
    Q_PROPERTY(SelfCheck *selfCheck READ selfCheck CONSTANT)
    // The saved theme: "system" (Match Windows) or one of themes' ids.
    Q_PROPERTY(QString themeId READ themeId NOTIFY settingsChanged)
    // Every theme, Match Windows first, for Settings → Appearance.
    Q_PROPERTY(QVariantList themes READ themes NOTIFY colorsChanged)
    // The colours the window uses now: the saved theme, with Match Windows
    // resolved to Windows Light or Windows Dark.
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY colorsChanged)
    // The palette of the theme in theme.xml, if there is one.
    Q_PROPERTY(QVariantMap customTheme READ customTheme NOTIFY colorsChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(bool simulator READ simulator NOTIFY settingsChanged)
    Q_PROPERTY(bool demo READ demo CONSTANT)
    Q_PROPERTY(bool writeTags READ writeTags NOTIFY settingsChanged)
    Q_PROPERTY(QString readerState READ readerState NOTIFY readerChanged)
    Q_PROPERTY(QString readerText READ readerText NOTIFY readerChanged)
    Q_PROPERTY(bool running READ running NOTIFY readerChanged)
    Q_PROPERTY(QString phase READ phase NOTIFY phaseChanged)
    Q_PROPERTY(int fieldCount READ fieldCount NOTIFY fieldChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(QVariantMap lastResult READ lastResult NOTIFY resultsChanged)
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY resultsChanged)
    // Inspector: every tag read this session, newest first.
    Q_PROPERTY(QVariantList inspections READ inspections NOTIFY inspectionsChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString testResult READ testResult NOTIFY testResultChanged)
    Q_PROPERTY(QString libraryLocation READ libraryLocation CONSTANT)
    Q_PROPERTY(QString dataFolder READ dataFolder CONSTANT)
    Q_PROPERTY(QString logFile READ logFile CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString licenseText READ licenseText CONSTANT)

public:
    // `dataFolder` holds settings.json and the logs; tests pass a temp dir.
    // `demo` uses the simulated reader for this session without saving it.
    explicit Backend(const QString &dataFolder = {}, bool demo = false, QObject *parent = nullptr);
    ~Backend() override;

    static QVariantMap defaultSettings();
    static void migrateOldData(const QString &dataFolder);
    static void copyFolder(const QString &from, const QString &to);

    QString themeId() const { return m_settings.value("theme").toString(); }
    QVariantList themes() const;
    QVariantMap colors() const;
    QVariantMap customTheme() const;
    QVariantMap settings() const { return m_settings; }
    bool simulator() const;
    bool demo() const { return m_demo; }
    bool writeTags() const { return m_settings.value("writeTags").toBool(); }
    QString readerState() const { return m_readerState; }
    QString readerText() const { return m_readerText; }
    bool running() const { return m_readerState != u"stopped"; }
    QString page() const { return m_page; }
    bool usesReader() const { return m_page != u"home" && m_page != u"labels" && m_page != u"kioskstats"; }
    KohaSession *koha() const { return m_koha; }
    KohaBrowser *kohaBrowser() const { return m_kohaBrowser; }
    // Whether to sign in to this Koha in the browser from now on.
    Q_INVOKABLE void rememberKohaBrowser(bool use);
    Inventory *inventory() const { return m_inventory; }
    Inventory *shelf() const { return m_shelf; }
    TagWriter *writer() const { return m_writer; }
    StaffCirc *staffCirc() const { return m_staffCirc; }
    SpineLabels *labels() const { return m_labels; }
    SelfCheck *selfCheck() const { return m_selfCheck; }
    QString phase() const { return m_phase; }
    int fieldCount() const { return m_fieldCount; }
    QVariantList results() const { return m_results; }
    QVariantMap lastResult() const { return m_results.isEmpty() ? QVariantMap() : m_results.first().toMap(); }
    QVariantMap counts() const;
    QVariantList inspections() const { return m_inspections; }
    QString status() const { return m_status; }
    QString testResult() const { return m_testResult; }
    QString libraryLocation() const;
    QString dataFolder() const { return m_dataFolder; }
    QString logFile() const;
    QString version() const;
    QString licenseText() const;

    Q_INVOKABLE bool saveSettings(const QVariantMap &changes);
    Q_INVOKABLE bool saveTheme(const QString &id);
    // A custom theme: shown on the whole window while it's being made, then
    // saved as theme.xml in the data folder and chosen.
    Q_INVOKABLE void previewTheme(const QVariantMap &palette);
    Q_INVOKABLE void endThemePreview();
    Q_INVOKABLE bool saveCustomTheme(const QVariantMap &palette);
    Q_INVOKABLE bool importTheme(const QUrl &url);
    Q_INVOKABLE bool exportTheme(const QUrl &url);
    Q_INVOKABLE bool deleteCustomTheme();
    Q_INVOKABLE void setWriteTags(bool write);
    // Tag Writer: look each barcode up in Koha and show the item.
    Q_INVOKABLE void setWriterLookup(bool on);
    // Staff Circ: rewrite older tags as ISO 28560-2 before Koha checks them
    // in or out.
    Q_INVOKABLE void setCircRetag(bool on);
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void testConnection();
    Q_INVOKABLE void openPage(const QString &page);
    Q_INVOKABLE void simulate(const QString &kind);
    // Simulated inventory scans: "shelf", "problem", "unknown", "unreadable",
    // "security" (on the shelf, but the tag says on loan) and for Shelf Order
    // "misplaced".
    Q_INVOKABLE void simulateScan(const QString &kind);
    // A simulated tag of this kind holding this barcode.
    Q_INVOKABLE void simulateItem(const QString &barcode, const QString &kind);
    Q_INVOKABLE void clearResults();
    Q_INVOKABLE bool exportResults(const QUrl &url);
    // Inspector: read the tags on the reader again, copy one tag's details to
    // the clipboard, save them all as text, or start a fresh list.
    Q_INVOKABLE void readAgain();
    Q_INVOKABLE QString inspectionText(int index) const;
    Q_INVOKABLE bool copyInspection(int index);
    Q_INVOKABLE bool saveInspections(const QUrl &url);
    Q_INVOKABLE void clearInspections();
    Q_INVOKABLE void playSound(const QString &kind);
    Q_INVOKABLE void openDataFolder();
    Q_INVOKABLE QString urlToPath(const QUrl &url) const { return url.toLocalFile(); }

signals:
    void settingsChanged();
    void colorsChanged();
    void pageChanged();
    void readerChanged();
    void phaseChanged();
    void fieldChanged();
    void resultsChanged();
    void inspectionsChanged();
    void statusChanged();
    void testResultChanged();
    void tagFinished(const QVariantMap &result);

private:
    QVariantMap effectiveSettings() const;
    void configureInventory();
    // Removes the Koha API key STACKS 1.2 and earlier kept, in the credential
    // store or (1.0.0) in settings.json: librarians sign in instead.
    void removeApiKey(const QVariantMap &saved);
    void startForPage();
    void inventoryScanned(const QString &list, bool repeat);
    void shelfScanned(const QString &list, bool repeat);
    // The open page's Inventory: the inventory or Shelf Order.
    Inventory *pageInventory() const;
    bool writeSettings(const QVariantMap &settings);
    void configureStation();
    void report(const QString &message);
    QString saveReport(const QString &report) const;
    void record(const QVariantMap &result);
    void recordInspection(const QVariantMap &result);
    void writerHandled(const QVariantMap &result);
    void staffCircTag(const QVariantMap &result);
    void saveSetting(const QString &key, const QVariant &value);
    void appendLog(const QVariantMap &result);

    QString m_dataFolder;
    bool m_demo = false;
    QVariantMap m_settings;
    QVariantMap m_customTheme;  // made from theme.xml
    QVariantMap m_themePreview; // while a custom theme is being made
    QThread m_thread;
    Station *m_station = nullptr;
    Sounds *m_sounds = nullptr;
    KohaSession *m_koha = nullptr;
    KohaBrowser *m_kohaBrowser = nullptr;
    Inventory *m_inventory = nullptr;
    Inventory *m_shelf = nullptr;
    TagWriter *m_writer = nullptr;
    StaffCirc *m_staffCirc = nullptr;
    SpineLabels *m_labels = nullptr;
    SelfCheck *m_selfCheck = nullptr;
    bool m_simulatedItemsPlaced = false;
    QString m_page = QStringLiteral("home");
    QString m_readerState = QStringLiteral("stopped");
    QString m_readerText;
    QString m_phase = QStringLiteral("idle");
    int m_fieldCount = 0;
    QVariantList m_results;
    QVariantList m_inspections;
    QVariantMap m_counts;
    QString m_status;
    QString m_testResult;
};
