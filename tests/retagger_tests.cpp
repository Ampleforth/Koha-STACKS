#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include "backend.h"
#include "feigprotocol.h"
#include "feigreader.h"
#include "simulatedtransport.h"
#include "sounds.h"
#include "station.h"
#include "tcptransport.h"
#include "tagformats.h"

using namespace tags;

namespace {

// A fictional barcode with a valid check digit.
const QString Barcode = QStringLiteral("31234000123453");

QVariantMap simulatorSettings(QVariantMap extra = {}) {
    QVariantMap settings = Backend::defaultSettings();
    settings.insert("reader", "simulator");
    for (auto it = extra.begin(); it != extra.end(); ++it)
        settings.insert(it.key(), it.value());
    return settings;
}

SimulatedTransport::Tag tagWith(const QByteArray &memory, quint8 afi = 0x9E) {
    SimulatedTransport::Tag tag = SimulatedTransport::makeTag("blank", 1);
    QByteArray padded = memory;
    padded.resize(tag.memory.size(), '\0');
    tag.memory = padded;
    tag.afi = afi;
    return tag;
}

// Runs polls until a tag result arrives.
QVariantMap pollForResult(Station &station) {
    QSignalSpy finished(&station, &Station::tagFinished);
    for (int i = 0; i < 6 && finished.isEmpty(); ++i)
        station.pollOnce();
    return finished.isEmpty() ? QVariantMap() : finished.last().first().toMap();
}

} // namespace

// A FEIG reader on the network, answering on a local port from its own
// thread. Replies go out in two pieces, as they can over Wi-Fi.
class FakeNetworkReader : public QObject {
    Q_OBJECT
public:
    SimulatedTransport reader;

    FakeNetworkReader() {
        reader.open(nullptr);
        moveToThread(&m_thread);
        m_thread.start();
        QMetaObject::invokeMethod(this, &FakeNetworkReader::listen, Qt::BlockingQueuedConnection);
    }
    ~FakeNetworkReader() override {
        QMetaObject::invokeMethod(this, [this] { delete m_server; m_server = nullptr; }, Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
    quint16 port() const { return m_port; }

private:
    void listen() {
        m_server = new QTcpServer;
        m_server->listen(QHostAddress::LocalHost, 0);
        m_port = m_server->serverPort();
        connect(m_server, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *socket = m_server->nextPendingConnection();
            socket->setParent(m_server);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                m_buffer += socket->readAll();
                for (int length = feig::frameLength(m_buffer); length > 0 && m_buffer.size() >= length;
                     length = feig::frameLength(m_buffer)) {
                    const QByteArray reply = reader.transceive(m_buffer.left(length), nullptr, nullptr);
                    m_buffer.remove(0, length);
                    if (reply.isEmpty())
                        continue;
                    socket->write(reply.left(3));
                    socket->flush();
                    QThread::msleep(15);
                    socket->write(reply.mid(3));
                    socket->flush();
                }
            });
        });
    }

    QThread m_thread;
    QTcpServer *m_server = nullptr;
    QByteArray m_buffer;
    quint16 m_port = 0;
};

class RetaggerTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Fusion"); }

    void crc() {
        QCOMPARE(feig::crc16("123456789"), quint16(0x6F91));
        QCOMPARE(feig::buildRequest(0xFF, 0x65, {}).toHex(), QByteArray("05ff65e5cb"));
        QCOMPARE(feig::buildRequest(0xFF, 0xB0, QByteArray::fromHex("0100")).toHex(), QByteArray("07ffb001001c56"));
    }

    void frames() {
        const QByteArray reply = feig::buildResponse(0x00, 0xB0, 0x00, QByteArray::fromHex("01AB"));
        const auto frame = feig::parseResponse(reply);
        QVERIFY(frame);
        QCOMPARE(frame->command, quint8(0xB0));
        QCOMPARE(frame->status, quint8(0));
        QCOMPARE(frame->data, QByteArray::fromHex("01AB"));

        QByteArray corrupt = reply;
        corrupt[4] = char(0x02);
        QString error;
        QVERIFY(!feig::parseResponse(corrupt, &error));
        QVERIFY(error.contains("checksum"));

        // Long frames switch to the advanced protocol.
        const QByteArray big = feig::buildResponse(0x00, 0xB0, 0x00, QByteArray(300, 'x'));
        QCOMPARE(quint8(big[0]), quint8(0x02));
        QCOMPARE(feig::frameLength(big), int(big.size()));
        QCOMPARE(feig::parseResponse(big)->data.size(), 300);
    }

    void checkDigit() {
        QVERIFY(checkDigitValid(Barcode));
        QVERIFY(!checkDigitValid("31234000123454"));
        QCOMPARE(checkDigitFor("3123400012345"), QChar('3'));
        BarcodeRules rules;
        QVERIFY(barcodeProblem(Barcode, rules).isEmpty());
        QVERIFY(barcodeProblem("3123400012345", rules).contains("13 characters"));
        rules.prefix = "4";
        QVERIFY(barcodeProblem(Barcode, rules).contains("start with"));
    }

    void itg16() {
        const QByteArray memory = encodeItg16(Barcode, 0x00);
        QCOMPARE(memory.mid(4, 14), Barcode.toLatin1());
        QCOMPARE(decodeItg16(memory, {0x00, 0x10, 0x16}), std::optional<QString>(Barcode));
        QCOMPARE(decodeItg16(memory, {0x10, 0x16}), std::nullopt);
        QCOMPARE(decodeItg16(encodeItg16(Barcode, 0x16), {0x00, 0x10, 0x16}), std::optional<QString>(Barcode));
        QByteArray binary = memory;
        binary[6] = char(0x05);
        QCOMPARE(decodeItg16(binary, {0x00}), std::nullopt);
    }

    void techLogic() {
        for (const bool seven : {false, true}) {
            for (const bool finalChar : {false, true}) {
                const QByteArray memory = encodeTechLogic(Barcode, seven, finalChar);
                QVERIFY(memory.left(12).count('\0') == 12);
                bool found = false;
                for (const auto &candidate : techLogicCandidates(memory))
                    found = found || (candidate.itemId == Barcode && candidate.sevenBytes == seven
                                      && candidate.finalCharacter == finalChar);
                QVERIFY2(found, qPrintable(QString("seven=%1 final=%2").arg(seven).arg(finalChar)));
            }
        }
        // Explicit 6.5-byte layout with final character, as BiblioChip DM143
        // reads it with BitShift=1: value = number << 6 | code('3' = 4).
        const QByteArray memory = encodeTechLogic(Barcode, false, true);
        const quint64 value = 3123400012345ULL << 6 | 4;
        QCOMPARE(quint8(memory[19]), quint8(value & 0xff));
        QCOMPARE(quint8(memory[13]), quint8((value >> 48) & 0x0f));

        DecodeSettings settings;
        const Reading reading = identify(memory, settings);
        QCOMPARE(reading.format, Format::TechLogic);
        QCOMPARE(reading.itemId, Barcode);
        QVERIFY2(reading.problem.isEmpty(), qPrintable(reading.problem));
        QVERIFY(reading.detail.contains("6.5"));
        QVERIFY(reading.detail.contains("final"));

        // Leading zeros are lost in the number and restored to the length.
        const QString zero = QStringLiteral("0123400012345") + checkDigitFor("0123400012345");
        const Reading padded = identify(encodeTechLogic(zero, false, false), settings);
        QCOMPARE(padded.itemId, zero);
    }

    void techLogicChosenLayout() {
        DecodeSettings settings;
        settings.techLogicLayout = TechLogicLayout::SevenBytes;
        settings.finalCharacter = FinalCharacter::Off;
        const Reading reading = identify(encodeTechLogic(Barcode, true, false), settings);
        QCOMPARE(reading.itemId, Barcode);
        settings.rules.checkDigit = false;
        settings.rules.length = 0;
        settings.techLogicLayout = TechLogicLayout::SixAndHalfBytes;
        settings.finalCharacter = FinalCharacter::Auto;
        // Without rules, a 6.5-byte tag reads both plain and with a final
        // character, which is ambiguous.
        const Reading ambiguous = identify(encodeTechLogic(Barcode, false, true), settings);
        QVERIFY(ambiguous.problem.contains("more than one"));
        QVERIFY(ambiguous.itemId.isEmpty());
    }

    void compactionRoundTrips() {
        using namespace compaction;
        const QList<QPair<Scheme, QString>> cases{
            {Integer, "31234000123453"}, {Numeric, "0012345"}, {Numeric, "001234"},
            {FiveBit, "ABCXYZ"}, {SixBit, "AB-12 3"}, {SixBit, "ABCD"}, {SevenBit, "Item-id/7a"},
            {Octets, "abc"}, {Utf8, QString::fromUtf8("Bücher")}};
        for (const auto &[scheme, text] : cases) {
            const auto bytes = encode(scheme, text);
            QVERIFY2(bytes, qPrintable(text));
            QCOMPARE(decode(scheme, *bytes), std::optional<QString>(text));
        }
        QCOMPARE(*encode(Numeric, "12345"), QByteArray::fromHex("12345F"));
        QCOMPARE(*encode(Integer, "31234000123453"), QByteArray::fromHex("1C683B7B763D"));
        QCOMPARE(choose("31234000123453"), Integer);
        QCOMPARE(choose("0012345"), Numeric);
        QCOMPARE(choose("ABCDEF"), FiveBit);
        QCOMPARE(choose("AB12-34"), SixBit);
        QCOMPARE(choose("abc123def"), SevenBit);
    }

    void isoEncoding() {
        QCOMPARE(encodeIso28560(Barcode, {}), QByteArray::fromHex("11061C683B7B763D"));
        const QByteArray withOwner = encodeIso28560(Barcode, "DK-123");
        // PII, then content parameter (OID 3 present), then the ISIL.
        QCOMPARE(withOwner, QByteArray::fromHex("11061C683B7B763D" "020180" "030422C1E123"));
        const auto decoded = decodeIso28560(withOwner + QByteArray(8, '\0'));
        QVERIFY(decoded);
        QCOMPARE(decoded->itemId, Barcode);
        QCOMPARE(decoded->ownerInstitution, QString("DK-123"));
        QCOMPARE(decoded->elements, 3);
        QCOMPARE(decoded->length, int(withOwner.size()));

        // Legacy layouts never pass as ISO.
        QVERIFY(!decodeIso28560(encodeItg16(Barcode, 0x10)));
        QVERIFY(!decodeIso28560(encodeItg16(Barcode, 0x16)));
        QVERIFY(!decodeIso28560(encodeTechLogic(Barcode, false, true)));
    }

    void isil() {
        for (const QString isil : {"DK-123", "US-abc/12", "XX-1a:B-9", "GB-UkOxU", "DE-Heu1", "CH-000134-1"}) {
            const auto bytes = compaction::encodeIsil(isil);
            QVERIFY2(bytes, qPrintable(isil));
            QCOMPARE(compaction::decodeIsil(*bytes), std::optional<QString>(isil));
        }
        QVERIFY(!validIsil("bad isil"));
        QVERIFY(!validIsil("ABCDEFGHIJKLMNOPQ"));
    }

    void identifyFormats() {
        DecodeSettings settings;
        QCOMPARE(identify(QByteArray(32, '\0'), settings).format, Format::Blank);
        QCOMPARE(identify(encodeItg16(Barcode, 0x10), settings).format, Format::Itg16);
        const Reading iso = identify(encodeIso28560(Barcode, {}) + QByteArray(24, '\0'), settings);
        QCOMPARE(iso.format, Format::Iso28560);
        QCOMPARE(iso.itemId, Barcode);
        QCOMPARE(identify(QByteArray::fromHex("A55A0F1E2D3C4B5A69788796A5B4C3D2E1F00112"), settings).format, Format::Unknown);

        const Reading badCheck = identify(encodeItg16("31234000123454", 0x10), settings);
        QCOMPARE(badCheck.format, Format::Itg16);
        QVERIFY(badCheck.problem.contains("check digit"));

        settings.itg16 = false;
        QVERIFY(identify(encodeItg16(Barcode, 0x10), settings).problem.contains("turned off"));
    }

    void readerBlockOrder() {
        SimulatedTransport transport;
        QVERIFY(transport.open(nullptr));
        transport.addTag(tagWith(encodeItg16(Barcode, 0x10)));
        FeigReader reader(transport);
        FeigReader::Error error;
        const auto found = reader.inventory(&error);
        QVERIFY(found);
        QCOMPARE(found->size(), 1);
        QCOMPARE(found->first().uid, transport.tags().first().uid);
        const auto blocks = reader.readBlocks(found->first().uid, 0, 8, &error);
        QVERIFY(blocks);
        QCOMPARE(blocks->data, transport.tags().first().memory.left(32));

        // A reader that doesn't reverse block bytes would garble the text.
        transport.setReverseBlockBytes(false);
        const auto raw = reader.readBlocks(found->first().uid, 0, 8, &error);
        QVERIFY(raw->data != blocks->data);
        QCOMPARE(raw->data.mid(4, 4), QByteArray("3213"));

        transport.clearTags();
        QCOMPARE(reader.inventory(&error)->size(), 0);
    }

    void stationConvertsLegacyTags() {
        for (const QString kind : {"itg16", "techlogic", "techlogic7"}) {
            Station station;
            station.configure(simulatorSettings());
            auto *sim = station.simulator();
            QVERIFY(sim);
            sim->addTag(SimulatedTransport::makeTag(kind, 3));
            const QString expected = *decodeItg16(SimulatedTransport::makeTag("itg16", 3).memory, {0x00, 0x10});
            const QVariantMap result = pollForResult(station);
            QCOMPARE(result.value("outcome").toString(), QString("converted"));
            QCOMPARE(result.value("itemId").toString(), expected);
            const auto tag = sim->tags().first();
            QCOMPARE(tag.dsfid, IsoDsfid);
            QCOMPARE(tag.afi, quint8(0x07));
            const auto iso = decodeIso28560(tag.memory);
            QVERIFY(iso);
            QCOMPARE(iso->itemId, expected);
            // The legacy bytes are gone.
            QCOMPARE(tag.memory.mid(iso->length, 32 - iso->length), QByteArray(32 - iso->length, '\0'));

            // The tag stays on the reader: nothing more happens to it.
            QSignalSpy again(&station, &Station::tagFinished);
            station.pollOnce();
            QCOMPARE(again.size(), 0);
            // Lifted and placed again, it reads as ISO.
            sim->clearTags();
            station.pollOnce();
            station.pollOnce();
            sim->addTag(tag);
            QCOMPARE(pollForResult(station).value("outcome").toString(), QString("already"));
        }
    }

    void stationWritesOwnerAndAfi() {
        Station station;
        station.configure(simulatorSettings({{"ownerInstitution", "DK-123"}, {"afiMode", "keep"}}));
        auto *sim = station.simulator();
        sim->addTag(tagWith(encodeItg16(Barcode, 0x00), 0x9D));
        QCOMPARE(pollForResult(station).value("outcome").toString(), QString("converted"));
        const auto tag = sim->tags().first();
        QCOMPARE(tag.afi, quint8(0xC2));
        QCOMPARE(decodeIso28560(tag.memory)->ownerInstitution, QString("DK-123"));
    }

    void stationProblems() {
        Station station;
        station.configure(simulatorSettings());
        auto *sim = station.simulator();

        sim->addTag(SimulatedTransport::makeTag("locked", 4));
        QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("failed"));
        QVERIFY(result.value("message").toString().contains("locked"));
        QCOMPARE(decodeItg16(sim->tags().first().memory, {0x00, 0x10}).has_value(), true);
        sim->clearTags();
        station.pollOnce();
        station.pollOnce();

        sim->addTag(SimulatedTransport::makeTag("blank", 5));
        QCOMPARE(pollForResult(station).value("outcome").toString(), QString("skipped"));
        sim->clearTags();
        station.pollOnce();
        station.pollOnce();

        sim->addTag(SimulatedTransport::makeTag("unknown", 6));
        result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("skipped"));
        QCOMPARE(result.value("from").toString(), QString("unknown"));
    }

    void stationReadOnly() {
        Station station;
        station.configure(simulatorSettings({{"writeTags", false}}));
        auto *sim = station.simulator();
        const auto original = SimulatedTransport::makeTag("itg16", 7);
        sim->addTag(original);
        const QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("readonly"));
        QCOMPARE(sim->tags().first().memory, original.memory);
        QCOMPARE(sim->tags().first().afi, original.afi);
    }

    void stationFinishesInterruptedConversion() {
        Station station;
        station.configure(simulatorSettings());
        auto *sim = station.simulator();
        // ISO data with the legacy DSFID and AFI: an earlier write stopped
        // before the DSFID and AFI.
        auto tag = tagWith(encodeIso28560(Barcode, {}), 0x9E);
        tag.dsfid = 0x00;
        sim->addTag(tag);
        const QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("converted"));
        QCOMPARE(sim->tags().first().dsfid, IsoDsfid);
        QCOMPARE(sim->tags().first().afi, quint8(0x07));

        // An item lifted part way through: the tag holds old and new data
        // and is finished from the item ID remembered this session.
        Station second;
        second.configure(simulatorSettings());
        auto *sim2 = second.simulator();
        const auto legacy = SimulatedTransport::makeTag("itg16", 8);
        const QString expected = *decodeItg16(legacy.memory, {0x00, 0x10});
        sim2->addTag(legacy);
        sim2->failWritesAfter(2);
        QSignalSpy finished(&second, &Station::tagFinished);
        second.pollOnce();
        QCOMPARE(finished.size(), 0);
        const Reading partial = identify(sim2->tags().first().memory, DecodeSettings());
        QVERIFY(partial.itemId != expected);
        QVERIFY(!partial.problem.isEmpty());
        QVERIFY(!decodeIso28560(sim2->tags().first().memory));
        second.pollOnce();
        QCOMPARE(finished.size(), 1);
        const QVariantMap resumed = finished.first().first().toMap();
        QCOMPARE(resumed.value("outcome").toString(), QString("converted"));
        QCOMPARE(resumed.value("from").toString(), QString("interrupted"));
        QCOMPARE(decodeIso28560(sim2->tags().first().memory)->itemId, expected);
        QCOMPARE(sim2->tags().first().dsfid, IsoDsfid);
    }

    void stationReportsLostReader() {
        Station station;
        station.configure(simulatorSettings());
        QSignalSpy states(&station, &Station::readerChanged);
        station.pollOnce();
        QCOMPARE(states.last().first().toString(), QString("ready"));
        station.simulator()->setUnplugged(true);
        station.pollOnce();
        QCOMPARE(states.last().first().toString(), QString("offline"));
    }

    void stationFindsTheBusAddress() {
        // A reader that only answers its own address: the station falls back
        // from FF to 00 and works normally.
        Station station;
        station.configure(simulatorSettings());
        station.simulator()->setAnswersBroadcast(false);
        QSignalSpy states(&station, &Station::readerChanged);
        station.simulator()->addTag(SimulatedTransport::makeTag("itg16", 9));
        const QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("converted"));
        QCOMPARE(states.first().first().toString(), QString("ready"));
        QVERIFY(states.first().at(1).toString().contains("bus address 00"));

        QSignalSpy tested(&station, &Station::connectionTested);
        station.testConnection();
        QCOMPARE(tested.size(), 1);
        QVERIFY(tested.first().at(0).toBool());
        const QString report = tested.first().at(2).toString();
        QVERIFY(report.contains("bus address FF, standard frames: no answer"));
        QVERIFY(report.contains("bus address 00, standard frames: answered"));
        QVERIFY(report.contains("1 tag(s) on the reader"));
    }

    void stationReportsSilentReader() {
        Station station;
        station.configure(simulatorSettings({{"busAddress", "05"}}));
        station.simulator()->setAnswersBroadcast(false);
        // Only 00 answers; 05 is tried first and fails.
        QSignalSpy tested(&station, &Station::connectionTested);
        station.testConnection();
        QVERIFY(tested.first().at(0).toBool());
        QVERIFY(tested.first().at(2).toString().contains("bus address 05, standard frames: no answer"));
    }

    void networkReader() {
        FakeNetworkReader wand;
        wand.reader.addTag(SimulatedTransport::makeTag("techlogic", 12));
        const QString expected = *decodeItg16(SimulatedTransport::makeTag("itg16", 12).memory, {0x00, 0x10});
        Station station;
        station.configure(simulatorSettings({{"reader", "tcp"}, {"networkHost", "127.0.0.1"}, {"networkPort", wand.port()}}));
        QSignalSpy states(&station, &Station::readerChanged);
        const QVariantMap result = pollForResult(station);
        QCOMPARE(result.value("outcome").toString(), QString("converted"));
        QCOMPARE(result.value("itemId").toString(), expected);
        QVERIFY(states.first().at(1).toString().contains("FEIG network reader at 127.0.0.1"));
        station.shutdown();
        QCOMPARE(decodeIso28560(wand.reader.tags().first().memory)->itemId, expected);
        QCOMPARE(wand.reader.tags().first().dsfid, IsoDsfid);
    }

    void networkReaderUnreachable() {
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost, 0));
        const quint16 port = closed.serverPort();
        closed.close();
        Station station;
        station.configure(simulatorSettings({{"reader", "tcp"}, {"networkHost", "127.0.0.1"}, {"networkPort", port}}));
        QSignalSpy states(&station, &Station::readerChanged);
        station.pollOnce();
        QCOMPARE(states.last().first().toString(), QString("offline"));
        QVERIFY(states.last().at(1).toString().contains("Couldn't connect"));
    }

    void networkReaderNeedsHost() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QVERIFY(!backend.saveSettings({{"reader", "tcp"}}));
        QVERIFY(backend.status().contains("IP address"));
        QVERIFY(backend.saveSettings({{"reader", "tcp"}, {"networkHost", " 192.0.2.10 "}, {"networkPort", 10001}}));
        QCOMPARE(backend.settings().value("networkHost").toString(), QString("192.0.2.10"));
    }

    void sounds() {
        const QByteArray wav = Sounds::wave("success");
        QVERIFY(wav.startsWith("RIFF"));
        QCOMPARE(wav.mid(8, 4), QByteArray("WAVE"));
        QVERIFY(wav.size() > 10000);
    }

    void backendSettings() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QVERIFY(backend.simulator());
        QVERIFY(!backend.saveSettings({{"busAddress", "XYZ"}}));
        QVERIFY(!backend.saveSettings({{"ownerInstitution", "not valid"}}));
        QVERIFY(!backend.saveSettings({{"afiSecured", "C2"}}));
        QVERIFY(backend.saveSettings({{"busAddress", "0x1"}, {"ownerInstitution", " DK-123 "}}));
        QCOMPARE(backend.settings().value("busAddress").toString(), QString("01"));
        QCOMPARE(backend.settings().value("ownerInstitution").toString(), QString("DK-123"));
        Backend reloaded(dir.path(), true);
        QCOMPARE(reloaded.settings().value("busAddress").toString(), QString("01"));
    }

    void backendSavesConnectionReport() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QSignalSpy changed(&backend, &Backend::testResultChanged);
        backend.testConnection();
        QTRY_VERIFY_WITH_TIMEOUT(backend.testResult().contains("connection-test.txt"), 5000);
        QFile report(QDir(dir.path()).filePath("connection-test.txt"));
        QVERIFY(report.open(QIODevice::ReadOnly));
        QVERIFY(report.readAll().contains("Software version request"));
    }

    void backendConvertsAndLogs() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QSignalSpy finished(&backend, &Backend::tagFinished);
        backend.simulate("itg16");
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty(), 5000);
        QCOMPARE(backend.lastResult().value("outcome").toString(), QString("converted"));
        QCOMPARE(backend.counts().value("converted").toInt(), 1);
        QFile log(QDir(dir.path()).filePath("retag-log.csv"));
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QStringList lines = QString::fromUtf8(log.readAll()).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines[1].contains("converted"));

        const QString exported = QDir(dir.path()).filePath("export.csv");
        QVERIFY(backend.exportResults(QUrl::fromLocalFile(exported)));
        QVERIFY(QFile::exists(exported));
    }

    void windowLoads() {
        QTemporaryDir dir;
        Backend backend(dir.path(), true);
        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlApplicationEngine::warnings, this, [&](const QList<QQmlError> &list) {
            for (const auto &error : list)
                warnings.append(error.toString());
        });
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QSignalSpy finished(&backend, &Backend::tagFinished);
        backend.simulate("techlogic");
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty(), 5000);
        QCoreApplication::processEvents();
        auto *itemId = window->findChild<QQuickItem *>("cardItemId");
        QVERIFY(itemId);
        QVERIFY(!itemId->property("text").toString().isEmpty());
        auto *settings = window->findChild<QObject *>("settingsEditor");
        QVERIFY(settings);
        QMetaObject::invokeMethod(settings, "edit", Q_ARG(QVariant, 0));
        QTRY_VERIFY(settings->property("opened").toBool());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }
};

QTEST_MAIN(RetaggerTests)
#include "retagger_tests.moc"
