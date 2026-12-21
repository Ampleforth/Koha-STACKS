#pragma once

#include "converter.h"
#include "feigreader.h"
#include "stationsettings.h"
#include "tagformats.h"

#include <QFile>
#include <QHash>
#include <QSet>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <memory>

class SimulatedTransport;



// Watches the reader and handles each tag placed on it: converts it (task
// "retag"), writes a barcode to it (task "write"), keeps it on the list of
// items on the reader and sets its security when asked (task "circulate"),
// reads its item ID (task "inventory") or reads all of it without writing
// (task "inspect"). Runs on its own thread; every slot and signal crosses
// threads as a queued call.
class Station : public QObject {
    Q_OBJECT

public:
    explicit Station(QObject *parent = nullptr);
    ~Station() override;

    // One inventory and the processing of any new tags. Tests call it directly.
    void pollOnce();
    SimulatedTransport *simulator() const;
    StationSettings settings() const { return m_settings; }

public slots:
    void configure(const QVariantMap &settings);
    void start();
    void stop();
    void testConnection();
    void simulate(const QString &kind);
    // Puts a fictional tag for this item ID on the simulated reader: ISO
    // 28560-2 or another `kind` (as for simulate), with this AFI (hex; empty:
    // the kind's usual one).
    void simulateItem(const QString &itemId, const QString &afi = {}, const QString &kind = QStringLiteral("iso"));
    // Forget the item IDs read this session, so every tag is read again.
    void forgetScans();
    // Retagger: let tags finished this session show up again.
    void forgetFinished();
    // Read the tags on the reader again, as if they had just been placed.
    void readAgain();
    // Staff Circ: turns the security of every tag holding this item on or
    // off, and answers with securitySet carrying `id`.
    void setSecurity(int id, const QString &itemId, bool secure);
    void shutdown();

signals:
    // state: "stopped", "searching", "ready" or "offline"
    void readerChanged(const QString &state, const QString &text);
    // phase: "idle", "reading" or "writing"
    void phaseChanged(const QString &phase, const QString &uid);
    void tagFinished(const QVariantMap &result);
    void fieldChanged(int tags);
    // Staff Circ: the items on the reader, in the order they were placed:
    // uid, itemId, format, formatName, afi (hex), secured, outcome, message.
    void padChanged(const QVariantList &items);
    // Staff Circ: the answer to setSecurity: id, time, itemId, secure,
    // outcome ("secured", "unsecured" or "failed"), message, uids, afi.
    void securitySet(const QVariantMap &result);
    // `report` lists every attempt in detail, for connection-test.txt.
    void connectionTested(bool ok, const QString &summary, const QString &report);

private:
    // One way of talking to the reader: how frames are exchanged, the bus
    // address and the frame style.
    struct Setup {
        int method = 0;
        quint8 address = 0xFF;
        bool advanced = false;
        bool operator==(const Setup &other) const {
            return method == other.method && address == other.address && advanced == other.advanced;
        }
    };
    QList<Setup> setups() const;
    QString describe(const Setup &setup) const;
    std::optional<QString> tryVersion(const Setup &setup, FeigReader::Error *error);
    bool ensureOpen(bool force = false);
    void closeReader(const QString &state, const QString &text);
    void schedule();
    QVariantMap scan(const FeigReader::InventoryTag &tag);
    QVariantMap inspect(const FeigReader::InventoryTag &tag);
    QVariantMap circulate(const FeigReader::InventoryTag &tag);
    void emitPad();
    void setReaderState(const QString &state, const QString &text);
    void logExchange(const QByteArray &request, const QByteArray &response, const QString &error);

    StationSettings m_settings;
    std::unique_ptr<Transport> m_transport;
    std::unique_ptr<FeigReader> m_reader;
    // The reader's WR-OPTION, read once per connection for Inspector.
    bool m_writeOptionRead = false;
    std::optional<quint8> m_writeOption;
    QTimer m_poll{this};
    QFile m_log;
    bool m_running = false;
    QString m_state;
    QString m_stateText;
    QString m_readyText;
    std::optional<Setup> m_setup;  // what the reader answered, once known
    QByteArray m_lastRequest;
    QByteArray m_lastResponse;
    QHash<QByteArray, int> m_handled;         // UID -> polls since last seen
    int m_fieldCount = 0;                     // tags in the latest inventory
    QHash<QByteArray, int> m_attempts;        // UID -> failed attempts so far
    QSet<QByteArray> m_finished;              // Retagger: UIDs done this session (any outcome but failed)
    // Tag Writer: the last request whose barcode is on a tag, and the tags
    // holding a finished write, which stay quiet until they're lifted.
    int m_doneJob = -1;
    QSet<QByteArray> m_written;
    Converter m_converter;
    QHash<QByteArray, QVariantMap> m_scanned; // UID -> what an inventory read found
    // Staff Circ: UID -> the tag on the reader (see padChanged), and the list
    // last sent.
    QHash<QByteArray, QVariantMap> m_pad;
    qint64 m_padSerial = 0;
    QVariantList m_padSent;
    int m_simulatedSerial = 0;
    qint64 m_nextOpenAttempt = 0;
};
