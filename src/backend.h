#pragma once

#include <QObject>
#include <QThread>
#include <QUrl>
#include <QVariant>

class Sounds;
class Station;

// What the window sees: settings, the reader's state and the session's
// results. The reader runs on a worker thread (Station).
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString themeId READ themeId NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList themes READ themes CONSTANT)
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

    QString themeId() const { return m_settings.value("theme").toString(); }
    QVariantList themes() const;
    QVariantMap settings() const { return m_settings; }
    bool simulator() const;
    bool demo() const { return m_demo; }
    bool writeTags() const { return m_settings.value("writeTags").toBool(); }
    QString readerState() const { return m_readerState; }
    QString readerText() const { return m_readerText; }
    bool running() const { return m_readerState != u"stopped"; }
    QString phase() const { return m_phase; }
    int fieldCount() const { return m_fieldCount; }
    QVariantList results() const { return m_results; }
    QVariantMap lastResult() const { return m_results.isEmpty() ? QVariantMap() : m_results.first().toMap(); }
    QVariantMap counts() const;
    QString status() const { return m_status; }
    QString testResult() const { return m_testResult; }
    QString libraryLocation() const;
    QString dataFolder() const { return m_dataFolder; }
    QString logFile() const;
    QString version() const;
    QString licenseText() const;

    Q_INVOKABLE bool saveSettings(const QVariantMap &changes);
    Q_INVOKABLE bool saveTheme(const QString &id);
    Q_INVOKABLE void setWriteTags(bool write);
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void testConnection();
    Q_INVOKABLE void simulate(const QString &kind);
    Q_INVOKABLE void clearResults();
    Q_INVOKABLE bool exportResults(const QUrl &url);
    Q_INVOKABLE void playSound(const QString &kind);
    Q_INVOKABLE void openDataFolder();
    Q_INVOKABLE QString urlToPath(const QUrl &url) const { return url.toLocalFile(); }

signals:
    void settingsChanged();
    void readerChanged();
    void phaseChanged();
    void fieldChanged();
    void resultsChanged();
    void statusChanged();
    void testResultChanged();
    void tagFinished(const QVariantMap &result);

private:
    QVariantMap effectiveSettings() const;
    bool writeSettings(const QVariantMap &settings);
    void configureStation();
    void report(const QString &message);
    QString saveReport(const QString &report) const;
    void record(const QVariantMap &result);
    void appendLog(const QVariantMap &result);

    QString m_dataFolder;
    bool m_demo = false;
    QVariantMap m_settings;
    QThread m_thread;
    Station *m_station = nullptr;
    Sounds *m_sounds = nullptr;
    QString m_readerState = QStringLiteral("stopped");
    QString m_readerText;
    QString m_phase = QStringLiteral("idle");
    int m_fieldCount = 0;
    QVariantList m_results;
    QVariantMap m_counts;
    QString m_status;
    QString m_testResult;
};
