#pragma once

#include "kohaclient.h"
#include "tagformats.h"

#include <QObject>
#include <QUrl>
#include <QVariant>

// Tag Writer: the barcode waiting for a tag, what Koha says about it, a tag
// that already holds data and waits for Overwrite, and the tags written this
// session (also appended to tag-writer-log.csv). The reader does the writing
// (Station's "write" task) with the settings stationSettings() gives.
class TagWriter : public QObject {
    Q_OBJECT
    // The barcode the next tag gets; empty when none is waiting.
    Q_PROPERTY(QString barcode READ barcode NOTIFY barcodeChanged)
    // Why the last barcode entered was refused; empty when it was taken.
    Q_PROPERTY(QString problem READ problem NOTIFY barcodeChanged)
    // Koha's item for the waiting barcode, when the lookup is on: state ("off"
    // when Koha isn't set up, "looking", "found", "missing" or "failed"),
    // barcode, title, author, callNumber, library, status (withdrawn, lost and
    // so on), count, message. Empty when the lookup is off.
    Q_PROPERTY(QVariantMap lookup READ lookup NOTIFY lookupChanged)
    // The tag on the reader when it holds other data and nothing was written:
    // uid, fromName, oldItemId, message. Empty otherwise.
    Q_PROPERTY(QVariantMap occupied READ occupied NOTIFY occupiedChanged)
    // What the tag on the reader holds, read while no barcode was waiting.
    Q_PROPERTY(QVariantMap onReader READ onReader NOTIFY onReaderChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(QVariantMap lastResult READ lastResult NOTIFY resultsChanged)
    // written, already and failed
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY resultsChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString logFile READ logFile CONSTANT)

public:
    // `demo` looks barcodes up among the made-up items of --demo reports.
    explicit TagWriter(const QString &dataFolder, bool demo = false, QObject *parent = nullptr);

    // The app's settings, with the Koha secret readable: barcode rules, owner
    // institution, the Koha connection and whether to look barcodes up
    // ("writerLookup"; off by default, as many libraries tag items before
    // they're catalogued).
    void setSession(KohaSession *session);
    void configure(const QVariantMap &settings);
    // writeItemId, writeJob and overwriteUid for the reader's "write" task.
    QVariantMap stationSettings() const;
    // A result from the reader's "write" task.
    void handleTag(const QVariantMap &result);

    QString barcode() const { return m_barcode; }
    QString problem() const { return m_problem; }
    QVariantMap lookup() const { return m_lookup; }
    QVariantMap occupied() const { return m_occupied; }
    QVariantMap onReader() const { return m_onReader; }
    QVariantList results() const { return m_results; }
    QVariantMap lastResult() const { return m_results.isEmpty() ? QVariantMap() : m_results.first().toMap(); }
    QVariantMap counts() const { return m_counts; }
    QString status() const { return m_status; }
    QString logFile() const;
    KohaClient *koha() { return &m_koha; }

    // Takes a barcode typed or scanned for the next tag; false (with a
    // problem) when it can't be written.
    Q_INVOKABLE bool setBarcode(const QString &text);
    Q_INVOKABLE void cancelBarcode();
    // Lets the tag in `occupied` be overwritten with the waiting barcode.
    Q_INVOKABLE void overwrite();
    Q_INVOKABLE void clearResults();
    Q_INVOKABLE bool exportResults(const QUrl &url);
    // A barcode from the demo items not written yet this session, for the
    // simulated reader.
    Q_INVOKABLE QString sampleBarcode() const;

signals:
    void barcodeChanged();
    void lookupChanged();
    void occupiedChanged();
    void onReaderChanged();
    void resultsChanged();
    void statusChanged();
    // stationSettings() changed: the reader needs them.
    void stationChanged();
    // A result worth a sound: written, already, occupied or failed.
    void tagHandled(const QVariantMap &result);

private:
    void startLookup();
    void foundInKoha(const QString &barcode, const QList<inventory::Item> &items);
    void record(QVariantMap result);
    void appendLog(const QVariantMap &result);
    void report(const QString &message);

    QString m_dataFolder;
    bool m_demo = false;
    bool m_lookupOn = false;
    tags::BarcodeRules m_rules;
    QString m_ownerInstitution;
    KohaClient m_koha;
    QString m_barcode;
    QString m_problem;
    int m_job = 0;
    QString m_overwriteUid;
    QVariantMap m_lookup;
    QVariantMap m_occupied;
    QVariantMap m_onReader;
    QVariantList m_results;
    QVariantMap m_counts;
    QString m_status;
};
