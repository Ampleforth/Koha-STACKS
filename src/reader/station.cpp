#include "station.h"

#include "feigprotocol.h"
#include "feusbtransport.h"
#include "simulatedtransport.h"
#include "taginspection.h"
#include "tcptransport.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QTextStream>
#include <algorithm>
#include <utility>

namespace {

// Blocks read for an inventory: 32 bytes cover ITG 16, Tech Logic and
// ISO 28560-2 item IDs.
constexpr int BlocksToRead = 8;
// ISO 15693 numbers blocks with one byte.
constexpr int MaxInspectBlocks = 256;
// Failed attempts on a tag before its failure is reported.
constexpr int Attempts = 3;
// Polls a tag can be missing before it counts as removed.
constexpr int AbsentPolls = 2;
// A failure that trying again can get past: no tag answered (it was at the
// edge of the field), RF noise, or a write the tag didn't finish. A locked
// AFI or a refused option fails the same way every time.
bool transient(const FeigReader::Error &error) {
    return !error.lost
        && (error.status == feig::NoTransponder || error.status == feig::RfCommunicationError
            || error.status == feig::WriteError);
}
// Staff Circ and Self Check: how long a tag the reader stops seeing stays on
// the list Koha reads. Readers miss a tag now and then (RF noise, a tag at the
// edge of the field), and the item mustn't blink off the list.
constexpr int PadGraceMs = 1000;

quint8 hexByte(const QVariant &value, quint8 fallback) {
    bool ok = false;
    const uint parsed = value.toString().trimmed().remove(QStringLiteral("0x"), Qt::CaseInsensitive).toUInt(&ok, 16);
    return ok && parsed <= 0xff ? quint8(parsed) : fallback;
}

QString hexText(quint8 value) { return QString::number(value, 16).toUpper().rightJustified(2, u'0'); }

// 3M's own pair: D7 in the library, DA on loan (Biblio::RFID::RFID501).
// Tags that still carry it keep it, for gates set up for them.
constexpr quint8 ThreeMSecured = 0xD7;
constexpr quint8 ThreeMLoan = 0xDA;

bool threeMAfi(std::optional<quint8> afi) { return afi && (*afi == ThreeMSecured || *afi == ThreeMLoan); }

// Staff Circ: the formats it rewrites as ISO 28560-2 when asked to.
bool olderFormat(tags::Format format) {
    return format == tags::Format::Itg16 || format == tags::Format::TechLogic || format == tags::Format::Danish
        || format == tags::Format::ThreeM || format == tags::Format::PlainText;
}

} // namespace

StationSettings StationSettings::fromMap(const QVariantMap &map) {
    StationSettings s;
    s.reader = map.value("reader", s.reader).toString();
    s.networkHost = map.value("networkHost").toString().trimmed();
    s.networkPort = quint16(qBound(1, map.value("networkPort", 10001).toInt(), 65535));
    s.address = hexByte(map.value("busAddress", "FF"), 0xFF);
    s.pollInterval = qBound(100, map.value("pollInterval", s.pollInterval).toInt(), 2000);
    s.reverseBlockBytes = map.value("reverseBlockBytes", s.reverseBlockBytes).toBool();
    // Only "retag" and "write" write, so anything unrecognised only reads.
    const QString task = map.value("task", s.task).toString();
    s.task = task == u"retag" || task == u"write" || task == u"circulate" || task == u"inventory"
        ? task : QStringLiteral("inspect");
    s.writeTags = map.value("writeTags", s.writeTags).toBool();
    s.writeItemId = map.value("writeItemId").toString().trimmed();
    s.writeJob = map.value("writeJob").toInt();
    s.overwriteUid = map.value("overwriteUid").toString().trimmed().toUpper();
    s.readAfi = map.value("readAfi", s.readAfi).toBool();
    s.circRetag = map.value("circRetag", s.circRetag).toBool();
    s.decode.danish = map.value("danish", true).toBool();
    s.decode.threeM = map.value("threeM", true).toBool();
    s.decode.plainText = map.value("plainText", true).toBool();
    s.decode.itg16 = map.value("itg16", true).toBool();
    QList<int> headers;
    for (const QString &part : map.value("itgHeaders", "00, 10, 16").toString().split(u',', Qt::SkipEmptyParts)) {
        bool ok = false;
        const int value = part.trimmed().toInt(&ok, 16);
        if (ok && value >= 0 && value <= 0xff)
            headers.append(value);
    }
    if (!headers.isEmpty())
        s.decode.itgHeaders = headers;
    s.decode.techLogic = map.value("techLogic", true).toBool();
    const QString layout = map.value("techLogicLayout", "auto").toString();
    s.decode.techLogicLayout = layout == u"6.5" ? tags::TechLogicLayout::SixAndHalfBytes
                             : layout == u"7" ? tags::TechLogicLayout::SevenBytes
                                              : tags::TechLogicLayout::Auto;
    const QString finalChar = map.value("finalCharacter", "auto").toString();
    s.decode.finalCharacter = finalChar == u"on" ? tags::FinalCharacter::On
                            : finalChar == u"off" ? tags::FinalCharacter::Off
                                                  : tags::FinalCharacter::Auto;
    s.decode.rules.length = qBound(0, map.value("barcodeLength", 14).toInt(), 32);
    s.decode.rules.prefix = map.value("barcodePrefix").toString().trimmed();
    s.decode.rules.checkDigit = map.value("checkDigit", true).toBool();
    s.ownerInstitution = map.value("ownerInstitution").toString().trimmed();
    s.afiMode = map.value("afiMode", s.afiMode).toString();
    s.afiSecured = hexByte(map.value("afiSecured", "07"), 0x07);
    s.afiLoan = hexByte(map.value("afiLoan", "C2"), 0xC2);
    s.communicationLog = map.value("communicationLogPath").toString();
    return s;
}

namespace {

// Settings that change what Retagger does to a tag: tags it already finished
// are handled again under new ones.
bool sameConversion(const StationSettings &a, const StationSettings &b) {
    const tags::DecodeSettings &x = a.decode;
    const tags::DecodeSettings &y = b.decode;
    return a.writeTags == b.writeTags && a.reverseBlockBytes == b.reverseBlockBytes
        && a.ownerInstitution == b.ownerInstitution && a.afiMode == b.afiMode && a.afiSecured == b.afiSecured
        && a.afiLoan == b.afiLoan && x.danish == y.danish && x.threeM == y.threeM && x.plainText == y.plainText
        && x.itg16 == y.itg16 && x.itgHeaders == y.itgHeaders && x.techLogic == y.techLogic
        && x.techLogicLayout == y.techLogicLayout && x.finalCharacter == y.finalCharacter
        && x.rules.length == y.rules.length && x.rules.prefix == y.rules.prefix
        && x.rules.checkDigit == y.rules.checkDigit;
}

} // namespace

Station::Station(QObject *parent) : QObject(parent) {
    m_poll.setSingleShot(true);
    connect(&m_poll, &QTimer::timeout, this, &Station::pollOnce);
}

Station::~Station() {
    if (m_transport)
        m_transport->close();
}

SimulatedTransport *Station::simulator() const {
    return m_settings.reader == u"simulator" ? static_cast<SimulatedTransport *>(m_transport.get()) : nullptr;
}

void Station::configure(const QVariantMap &map) {
    const StationSettings previous = m_settings;
    m_settings = StationSettings::fromMap(map);
    const bool networkMoved = m_settings.reader == u"tcp"
        && (previous.networkHost != m_settings.networkHost || previous.networkPort != m_settings.networkPort);
    if (!m_transport || previous.reader != m_settings.reader || networkMoved) {
        if (m_transport)
            m_transport->close();
        m_reader.reset();
        if (m_settings.reader == u"simulator") {
            auto simulated = std::make_unique<SimulatedTransport>();
            simulated->setLatency(qEnvironmentVariableIsSet("STACKS_TEST") ? 0 : 12);
            m_transport = std::move(simulated);
        } else if (m_settings.reader == u"tcp") {
            m_transport = std::make_unique<TcpTransport>(m_settings.networkHost, m_settings.networkPort);
        } else {
            m_transport = std::make_unique<FeusbTransport>();
        }
        m_setup.reset();
        m_reader = std::make_unique<FeigReader>(*m_transport);
        m_reader->setLogger([this](const QByteArray &request, const QByteArray &response, const QString &error) {
            logExchange(request, response, error);
        });
        m_handled.clear();
        m_attempts.clear();
        m_nextOpenAttempt = 0;
        if (m_running)
            setReaderState(QStringLiteral("searching"), tr("Looking for the reader…"));
    }
    if (previous.task != m_settings.task) {
        // Tags on the reader are handled again under the new task.
        m_handled.clear();
        m_attempts.clear();
        m_scanned.clear();
        m_written.clear();
        m_pad.clear();
        emitPad();
    } else if (m_settings.task == u"circulate" && m_settings.circRetag && !previous.circRetag) {
        // Rewriting just turned on: older tags on the reader are read again.
        for (auto it = m_handled.begin(); it != m_handled.end();) {
            const QVariantMap tag = m_pad.value(it.key());
            if (tag.value("outcome").toString() == u"read" && tag.value("older").toBool()) {
                m_pad.remove(it.key());
                it = m_handled.erase(it);
            } else {
                ++it;
            }
        }
        m_attempts.clear();
    } else if (m_settings.task == u"write"
               && (previous.writeJob != m_settings.writeJob || previous.writeItemId != m_settings.writeItemId
                   || previous.overwriteUid != m_settings.overwriteUid)) {
        // A new barcode, or a tag that may now be overwritten: the tag on the
        // reader is read again, unless it holds the write just finished.
        for (auto it = m_handled.begin(); it != m_handled.end();)
            it = m_written.contains(it.key()) ? std::next(it) : m_handled.erase(it);
        m_attempts.clear();
    }
    if (!sameConversion(previous, m_settings))
        m_finished.clear();
    if (auto *simulated = simulator())
        simulated->setReverseBlockBytes(true);
    if (previous.address != m_settings.address || previous.reader != m_settings.reader)
        m_setup.reset();
    m_reader->setAddress(m_settings.address);
    m_reader->setReverseBlockBytes(m_settings.reverseBlockBytes);

    if (m_log.fileName() != m_settings.communicationLog) {
        m_log.close();
        m_log.setFileName(m_settings.communicationLog);
        if (!m_settings.communicationLog.isEmpty()) {
            QDir().mkpath(QFileInfo(m_settings.communicationLog).absolutePath());
            if (!m_log.open(QIODevice::Append | QIODevice::Text))
                m_log.setFileName({});
        }
    }
}

void Station::start() {
    if (m_running)
        return;
    m_running = true;
    m_nextOpenAttempt = 0;
    setReaderState(QStringLiteral("searching"), tr("Looking for the reader…"));
    schedule();
}

void Station::stop() {
    m_running = false;
    m_poll.stop();
    if (m_transport)
        m_transport->close();
    m_handled.clear();
    m_attempts.clear();
    m_pad.clear();
    emitPad();
    emit fieldChanged(0);
    setReaderState(QStringLiteral("stopped"), tr("Reading is paused."));
}

void Station::shutdown() {
    m_running = false;
    m_poll.stop();
    if (m_transport)
        m_transport->close();
    m_log.close();
}

void Station::schedule() {
    if (m_running)
        m_poll.start(m_state == u"offline" ? 1000 : m_settings.pollInterval);
}

void Station::setReaderState(const QString &state, const QString &text) {
    if (state == m_state && text == m_stateText)
        return;
    m_state = state;
    m_stateText = text;
    emit readerChanged(state, text);
}

QList<Station::Setup> Station::setups() const {
    QList<quint8> addresses{m_settings.address};
    for (const quint8 address : {quint8(0x00), quint8(0xFF)})
        if (!addresses.contains(address))
            addresses.append(address);
    QList<Setup> list;
    if (m_setup)
        list.append(*m_setup);
    for (int method = 0; method < m_transport->methodCount(); ++method)
        for (const bool advanced : {false, true})
            for (const quint8 address : addresses)
                if (const Setup setup{method, address, advanced}; !list.contains(setup))
                    list.append(setup);
    return list;
}

QString Station::describe(const Setup &setup) const {
    const QString method = m_transport->methodName(setup.method);
    return tr("%1bus address %2, %3 frames")
        .arg(method.isEmpty() ? QString() : method + QStringLiteral(", "), hexText(setup.address),
             setup.advanced ? tr("advanced") : tr("standard"));
}

std::optional<QString> Station::tryVersion(const Setup &setup, FeigReader::Error *error) {
    m_transport->setMethod(setup.method);
    m_reader->setAddress(setup.address);
    m_reader->setAdvancedProtocol(setup.advanced);
    m_lastRequest.clear();
    m_lastResponse.clear();
    return m_reader->softwareVersion(error);
}

bool Station::ensureOpen(bool force) {
    if (!m_transport)
        return false;
    if (m_transport->isOpen())
        return true;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!force && now < m_nextOpenAttempt)
        return false;
    QString error;
    if (!m_transport->open(&error)) {
        m_nextOpenAttempt = now + 2000;
        setReaderState(QStringLiteral("offline"), error);
        return false;
    }
    // Find how this reader wants to be addressed: what worked before, the
    // saved bus address, then the alternatives.
    const QString name = m_transport->name();
    FeigReader::Error readerError;
    for (const Setup &setup : setups()) {
        const auto version = tryVersion(setup, &readerError);
        if (version) {
            m_setup = setup;
            const Setup usual{0, m_settings.address, false};
            m_readyText = tr("%1 · %2").arg(name, *version);
            if (!(setup == usual))
                m_readyText += tr(" · %1").arg(describe(setup));
            setReaderState(QStringLiteral("ready"), m_readyText);
            return true;
        }
        if (readerError.lost)
            break;
    }
    closeReader(QStringLiteral("offline"),
                tr("Found %1, but it didn't answer (%2). Close other programs that use the reader, such as "
                   "QuickConnect or ISOStart, then use Settings → Reader → Test connection.")
                    .arg(name, readerError.text));
    m_nextOpenAttempt = QDateTime::currentMSecsSinceEpoch() + 10000;
    return false;
}

void Station::closeReader(const QString &state, const QString &text) {
    if (m_transport)
        m_transport->close();
    m_nextOpenAttempt = QDateTime::currentMSecsSinceEpoch() + 2000;
    m_handled.clear();
    m_pad.clear();
    emitPad();
    m_writeOptionRead = false;
    m_writeOption.reset();
    emit fieldChanged(0);
    setReaderState(state, text);
}

void Station::testConnection() {
    QStringList report;
    report << tr("STACKS %1 connection test, %2")
                  .arg(QStringLiteral(STACKS_VERSION), QDateTime::currentDateTime().toString(Qt::ISODate));
    report << tr("Reader: %1").arg(m_settings.reader == u"simulator" ? tr("simulated")
                                   : m_settings.reader == u"tcp"     ? tr("FEIG network reader (TCP)")
                                                                     : tr("FEIG USB (feusb.dll)"));
    auto done = [&](bool ok, const QString &summary) {
        report << QString() << summary;
        emit connectionTested(ok, summary, report.join(u'\n') + u'\n');
        if (!m_running && m_transport)
            m_transport->close();
    };
    if (!m_transport)
        return done(false, tr("No reader is configured."));
    if (!m_transport->isOpen()) {
        QString error;
        if (!m_transport->open(&error))
            return done(false, tr("The reader couldn't be opened: %1").arg(error));
    }
    report << m_transport->details();
    report << QString() << tr("Software version request (0x65) with each setup:");
    std::optional<Setup> working;
    QString firstVersion;
    for (const Setup &setup : setups()) {
        FeigReader::Error error;
        const auto version = tryVersion(setup, &error);
        report << QStringLiteral("- %1: %2").arg(describe(setup), version ? tr("answered, %1").arg(*version)
                                                                        : tr("no answer (%1)").arg(error.text));
        report << tr("    sent      %1").arg(tags::hex(m_lastRequest));
        report << tr("    received  %1").arg(m_lastResponse.isEmpty() ? tr("nothing") : tags::hex(m_lastResponse));
        if (version && !working) {
            working = setup;
            firstVersion = *version;
        }
        if (error.lost) {
            report << tr("The reader stopped responding to the driver; stopping here.");
            closeReader(QStringLiteral("offline"), error.text);
            break;
        }
    }
    if (!working)
        return done(false, tr("The reader was found but didn't answer any request. Make sure no other program "
                              "(QuickConnect, BiblioChip, ISOStart) is running, unplug the reader for a few seconds, "
                              "and test again."));
    m_setup = working;
    tryVersion(*working, nullptr);
    FeigReader::Error error;
    const auto found = m_reader->inventory(&error);
    report << QString() << tr("Inventory (0xB0 0x01) with %1:").arg(describe(*working));
    report << tr("    sent      %1").arg(tags::hex(m_lastRequest));
    report << tr("    received  %1").arg(m_lastResponse.isEmpty() ? tr("nothing") : tags::hex(m_lastResponse));
    const QString tagsText = found ? tr("%n tag(s) on the reader.", nullptr, int(found->size()))
                                   : tr("the inventory failed (%1).").arg(error.text);
    report << QStringLiteral("    %1").arg(tagsText);
    if (m_running) {
        m_readyText = tr("%1 · %2 · %3").arg(m_transport->name(), firstVersion, describe(*working));
        setReaderState(QStringLiteral("ready"), m_readyText);
    }
    done(found.has_value(), tr("Connected to %1 (%2) using %3; %4")
                                .arg(m_transport->name(), firstVersion, describe(*working), tagsText));
}

void Station::simulate(const QString &kind) {
    auto *simulated = simulator();
    if (!simulated)
        return;
    if (kind == u"clear")
        simulated->clearTags();
    else
        simulated->addTag(SimulatedTransport::makeTag(kind, ++m_simulatedSerial));
}

void Station::simulateItem(const QString &itemId, const QString &afi, const QString &kind) {
    if (auto *simulated = simulator()) {
        SimulatedTransport::Tag tag = SimulatedTransport::makeTag(kind, ++m_simulatedSerial, itemId);
        bool ok = false;
        if (const uint value = afi.toUInt(&ok, 16); ok && value <= 0xff)
            tag.afi = quint8(value);
        simulated->addTag(tag);
    }
}

void Station::forgetScans() {
    m_scanned.clear();
    m_handled.clear();
    m_attempts.clear();
}

void Station::forgetFinished() {
    // Tags still on the reader stay quiet until they're lifted.
    m_finished.clear();
}

void Station::readAgain() {
    m_handled.clear();
    m_attempts.clear();
    m_pad.clear();
}

void Station::logExchange(const QByteArray &request, const QByteArray &response, const QString &error) {
    m_lastRequest = request;
    m_lastResponse = response;
    if (!m_log.isOpen())
        return;
    // Skip the steady stream of empty inventories, but not the first after
    // one with tags: it shows when a tag was lifted, or missed.
    const auto sent = feig::parseRequest(request);
    if (sent && sent->command == feig::IsoCommand && sent->data == QByteArray::fromHex("0100") && m_fieldCount == 0) {
        if (const auto frame = feig::parseResponse(response); frame && frame->status == feig::NoTransponder)
            return;
    }
    QTextStream out(&m_log);
    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    out << time << "  -> " << tags::hex(request) << "\n";
    out << time << "  <- " << (response.isEmpty() ? QStringLiteral("(%1)").arg(error) : tags::hex(response)) << "\n";
    out.flush();
}

void Station::pollOnce() {
    if (!ensureOpen()) {
        schedule();
        return;
    }
    FeigReader::Error error;
    const auto found = m_reader->inventory(&error);
    if (!found) {
        if (error.lost)
            closeReader(QStringLiteral("offline"), error.text);
        else if (error.status == 0x80 || error.status == 0x82)
            // Wands in Buffered Read or Notification mode reject host commands.
            setReaderState(QStringLiteral("trouble"),
                           tr("The reader refused the inventory command (%1). It may be in Scan, Buffered Read or "
                              "Notification mode: switch it to ISO Host Mode with FEIG's ISOStart.").arg(error.text));
        else
            setReaderState(QStringLiteral("trouble"), tr("The reader can't look for tags: %1.").arg(error.text));
        schedule();
        return;
    }
    setReaderState(QStringLiteral("ready"), m_readyText.isEmpty() ? m_transport->name() : m_readyText);

    QSet<QByteArray> present;
    for (const auto &tag : *found)
        present.insert(tag.uid);
    // Some readers report a tag once, then leave it out of the inventory while
    // it stays in the field (seen with an MR101). A tag on the pad that the
    // inventory left out is asked for by its UID: it's there if it answers.
    if (m_settings.task == u"circulate") {
        QList<QByteArray> missing;
        for (auto it = m_pad.cbegin(); it != m_pad.cend(); ++it)
            if (!present.contains(it.key()) && m_handled.contains(it.key()))
                missing.append(it.key());
        for (const QByteArray &uid : std::as_const(missing)) {
            FeigReader::Error checkError;
            const auto answered = m_reader->answers(uid, &checkError);
            if (!answered && checkError.lost) {
                closeReader(QStringLiteral("offline"), checkError.text);
                schedule();
                return;
            }
            if (answered.value_or(false))
                present.insert(uid);
        }
    }
    m_fieldCount = int(present.size());
    emit fieldChanged(m_fieldCount);

    const int absentPolls = m_settings.task == u"circulate"
        ? std::max(AbsentPolls, (PadGraceMs + m_settings.pollInterval - 1) / m_settings.pollInterval)
        : AbsentPolls;
    for (auto it = m_handled.begin(); it != m_handled.end();) {
        if (present.contains(it.key())) {
            it.value() = 0;
            ++it;
        } else if (++it.value() >= absentPolls) {
            m_written.remove(it.key());
            m_pad.remove(it.key());
            it = m_handled.erase(it);
        } else {
            ++it;
        }
    }
    // A tag lifted before it finished starts over with fresh attempts.
    for (auto it = m_attempts.begin(); it != m_attempts.end();) {
        if (!present.contains(it.key()))
            it = m_attempts.erase(it);
        else
            ++it;
    }

    const bool retagging = m_settings.task == u"retag";
    const bool writing = m_settings.task == u"write";
    // Tag Writer writes one barcode to one tag: with two tags on the reader it
    // could be the wrong one, so it waits (the window shows the tag count).
    if (writing && found->size() > 1) {
        emit phaseChanged(QStringLiteral("idle"), {});
        schedule();
        return;
    }
    // Each barcode goes on one tag: once written, the next tag is only read.
    const QString writeItemId = m_settings.writeJob == m_doneJob ? QString() : m_settings.writeItemId;
    // Tags first seen in the same round were in the field together, so their
    // order along the shelf is unknown. A time, so rounds stay apart across
    // restarts.
    const qint64 round = QDateTime::currentMSecsSinceEpoch();
    for (const auto &tag : *found) {
        // Retagger already finished this tag: the wand passing over it again
        // changes nothing, so it isn't read or reported again.
        if (m_handled.contains(tag.uid) || (retagging && m_finished.contains(tag.uid))) {
            m_handled[tag.uid] = 0;
            continue;
        }
        const auto phase = [this](const QString &phase, const QString &uid) { emit phaseChanged(phase, uid); };
        QVariantMap result = retagging ? m_converter.convert(*m_reader, tag, m_settings, phase)
                           : writing   ? m_converter.write(*m_reader, tag, m_settings, writeItemId,
                                                           tags::hex(tag.uid, {}) == m_settings.overwriteUid, phase)
                           : m_settings.task == u"circulate" ? circulate(tag)
                           : m_settings.task == u"inventory" ? scan(tag)
                                                             : inspect(tag);
        if (result.value("lost").toBool()) {
            closeReader(QStringLiteral("offline"), result.value("message").toString());
            break;
        }
        if (result.value("retry").toBool() && ++m_attempts[tag.uid] < Attempts)
            continue;
        result.remove("retry");
        if (result.contains("fallback"))
            result = result.value("fallback").toMap();
        if (!result.contains("round"))
            result.insert("round", round);
        m_attempts.remove(tag.uid);
        m_handled.insert(tag.uid, 0);
        if (retagging && result.value("outcome").toString() != u"failed")
            m_finished.insert(tag.uid);
        if (m_settings.task == u"circulate") {
            result.insert("serial", ++m_padSerial);
            m_pad.insert(tag.uid, result);
        }
        if (writing) {
            result.insert("job", m_settings.writeJob);
            const QString outcome = result.value("outcome").toString();
            if (!writeItemId.isEmpty() && (outcome == u"written" || outcome == u"already")) {
                m_doneJob = m_settings.writeJob;
                m_written.insert(tag.uid);
            }
        }
        emit tagFinished(result);
    }
    emit phaseChanged(QStringLiteral("idle"), {});
    if (m_settings.task == u"circulate")
        emitPad();
    schedule();
}

void Station::emitPad() {
    // Tags seen in about the last second (PadGraceMs): an item lifted off
    // leaves the list soon after, and one the reader missed once stays on it.
    QList<QVariantMap> tags;
    for (auto it = m_pad.cbegin(); it != m_pad.cend(); ++it)
        if (m_handled.contains(it.key()))
            tags.append(it.value());
    std::sort(tags.begin(), tags.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value("serial").toLongLong() < b.value("serial").toLongLong();
    });
    QVariantList items;
    for (const QVariantMap &tag : std::as_const(tags)) {
        QVariantMap item;
        for (const char *key : {"uid", "itemId", "format", "formatName", "fromName", "afi", "secured", "outcome", "message"})
            item.insert(QLatin1String(key), tag.value(key));
        items.append(item);
    }
    if (items == m_padSent)
        return;
    m_padSent = items;
    emit padChanged(items);
}

// Staff Circ: reads the tag's item ID and AFI, and with circRetag rewrites an
// older tag as ISO 28560-2 first, keeping its security as it was. Outcomes:
// "read", "converted", "unconverted" (the rewrite failed; the old item ID is
// still served) and "unreadable" (no item ID).
QVariantMap Station::circulate(const FeigReader::InventoryTag &tag) {
    const QString uidText = tags::hex(tag.uid, {});
    QVariantMap result{{"time", QDateTime::currentDateTime().toString(Qt::ISODate)},
                       {"uid", uidText},
                       {"from", tags::formatKey(tags::Format::Unknown)},
                       {"fromName", tags::formatName(tags::Format::Unknown)},
                       {"itemId", QString()},
                       {"detail", QString()}};
    emit phaseChanged(QStringLiteral("reading"), uidText);
    FeigReader::Error error;
    auto blocks = m_reader->readBlocks(tag.uid, 0, BlocksToRead, &error);
    if (!blocks) {
        result.insert(error.lost ? "lost" : "retry", true);
        result.insert("outcome", QStringLiteral("failed"));
        result.insert("message", error.lost ? error.text : tr("Couldn't read the tag: %1.").arg(error.text));
        return result;
    }
    Converter::readMoreIfNeeded(*m_reader, tag.uid, *blocks);
    std::optional<quint8> afi;
    if (const auto info = m_reader->systemInfo(tag.uid, &error))
        afi = info->afi;
    else if (error.lost)
        return QVariantMap{{"lost", true}, {"outcome", QStringLiteral("failed")}, {"message", error.text}};
    const tags::Reading reading = tags::identify(blocks->data, m_settings.decode);
    const bool older = olderFormat(reading.format);
    result.insert("from", tags::formatKey(reading.format));
    result.insert("fromName", tags::formatName(reading.format));
    result.insert("format", tags::formatKey(reading.format));
    result.insert("formatName", tags::formatName(reading.format));
    result.insert("itemId", reading.itemId);
    result.insert("detail", reading.detail);
    result.insert("older", older);
    result.insert("outcome", reading.itemId.isEmpty() ? QStringLiteral("unreadable") : QStringLiteral("read"));
    result.insert("message", reading.itemId.isEmpty() ? reading.problem : QString());
    const auto setAfi = [&](std::optional<quint8> value, tags::Format format) {
        if (value)
            result.insert("afi", hexText(*value));
        // An AFI the tag didn't report counts as secured, as most are.
        result.insert("secured", !value || !tags::afiOnLoan(*value, m_settings.afiLoan, format));
    };
    setAfi(afi, reading.format);

    if (m_settings.circRetag && ((older && !reading.itemId.isEmpty()) || m_converter.interrupted(tag.uid))) {
        // Security stays as it was: Koha changes it when it checks the item in or out.
        StationSettings settings = m_settings;
        settings.writeTags = true;
        settings.afiMode = QStringLiteral("keep");
        const auto phase = [this](const QString &phase, const QString &uid) { emit phaseChanged(phase, uid); };
        const QVariantMap converted = m_converter.convert(*m_reader, tag, settings, phase);
        if (converted.value("lost").toBool() || converted.value("retry").toBool()) {
            // After the last attempt the item is still served with its old ID.
            QVariantMap retry = converted;
            QVariantMap fallback = result;
            if (!reading.itemId.isEmpty()) {
                fallback.insert("outcome", QStringLiteral("unconverted"));
                fallback.insert("message", tr("Not rewritten as ISO 28560-2: %1").arg(converted.value("message").toString()));
            }
            retry.insert("fallback", fallback);
            return retry;
        }
        const QString outcome = converted.value("outcome").toString();
        if (outcome == u"converted" || outcome == u"already") {
            result.insert("itemId", converted.value("itemId"));
            result.insert("from", converted.value("from"));
            result.insert("fromName", converted.value("fromName"));
            result.insert("format", tags::formatKey(tags::Format::Iso28560));
            result.insert("formatName", tags::formatName(tags::Format::Iso28560));
            result.insert("outcome", outcome == u"converted" ? QStringLiteral("converted") : QStringLiteral("read"));
            result.insert("message", converted.value("message"));
            bool ok = false;
            if (const uint value = converted.value("afi").toString().toUInt(&ok, 16); ok && value <= 0xff)
                setAfi(quint8(value), tags::Format::Iso28560);
        } else if (!reading.itemId.isEmpty()) {
            result.insert("outcome", QStringLiteral("unconverted"));
            result.insert("message", tr("Not rewritten as ISO 28560-2: %1").arg(converted.value("message").toString()));
        }
    }
    return result;
}

void Station::setSecurity(int id, const QString &itemId, bool secure) {
    QVariantMap result{{"id", id},
                       {"time", QDateTime::currentDateTime().toString(Qt::ISODate)},
                       {"itemId", itemId},
                       {"secure", secure}};
    auto finish = [&](const QString &outcome, const QString &message) {
        result.insert("outcome", outcome);
        result.insert("message", message);
        emit securitySet(result);
        emitPad();
    };
    if (m_settings.task != u"circulate" || !m_running)
        return finish(QStringLiteral("failed"), tr("STACKS isn't reading: resume reading in Staff Circ."));
    if (!m_transport || !m_transport->isOpen() || m_state != u"ready")
        return finish(QStringLiteral("failed"), tr("The reader isn't ready: %1").arg(m_stateText));
    QList<QByteArray> uids;
    for (auto it = m_pad.cbegin(); it != m_pad.cend(); ++it)
        if (!itemId.isEmpty() && it.value().value("itemId").toString() == itemId)
            uids.append(it.key());
    if (uids.isEmpty())
        return finish(QStringLiteral("failed"), tr("Item %1 isn't on the reader.").arg(itemId));
    std::sort(uids.begin(), uids.end());

    QStringList uidTexts;
    QStringList afis;
    int changed = 0;
    for (const QByteArray &uid : std::as_const(uids)) {
        QVariantMap &tag = m_pad[uid];
        uidTexts.append(tag.value("uid").toString());
        bool known = false;
        const uint value = tag.value("afi").toString().toUInt(&known, 16);
        const std::optional<quint8> current = known && value <= 0xff ? std::optional<quint8>(quint8(value)) : std::nullopt;
        // Tags still in ITG 16's or Tech Logic's format get their own pair,
        // whatever they hold now, for gates set up for them.
        const bool onOff = tags::afiOnOff(tags::formatFromKey(tag.value("format").toString()));
        const quint8 target = onOff                ? (secure ? tags::AfiSecurityOn : tags::AfiSecurityOff)
                              : threeMAfi(current) ? (secure ? ThreeMSecured : ThreeMLoan)
                                                   : (secure ? m_settings.afiSecured : m_settings.afiLoan);
        afis.append(hexText(target));
        if (current == target)
            continue;
        emit phaseChanged(QStringLiteral("writing"), tag.value("uid").toString());
        FeigReader::Error error;
        bool written = false;
        for (int attempt = 0; attempt < Attempts && !written; ++attempt)
            if (!(written = m_reader->writeAfi(uid, target, &error)) && !transient(error))
                break;
        if (!written) {
            emit phaseChanged(QStringLiteral("idle"), {});
            if (error.lost) {
                closeReader(QStringLiteral("offline"), error.text);
                return finish(QStringLiteral("failed"), error.text);
            }
            if (error.status == feig::NoTransponder)
                return finish(QStringLiteral("failed"), tr("Item %1 left the reader before its security changed.").arg(itemId));
            if (error.isoError == 0x12 || error.isoError == 0x0F) {
                FeigReader::Error ignored;
                const auto option = m_reader->writeOption(&ignored);
                if (error.isoError == 0x0F && option && *option == feig::WriteOptionOne)
                    return finish(QStringLiteral("failed"),
                                  tr("The tag refused the new AFI (tag error 0F): the reader is set to write with the "
                                     "ISO option flag on, which older NXP ICODE SLI tags refuse. Set the reader's ISO "
                                     "15693 write option to automatic in ISOStart+ (CFG4 Transponder Parameters)."));
                return finish(QStringLiteral("failed"),
                              tr("The AFI of tag %1 is locked, so its security can't change. Replace the tag.")
                                  .arg(tag.value("uid").toString()));
            }
            return finish(QStringLiteral("failed"), tr("Couldn't change the security of item %1: %2.").arg(itemId, error.text));
        }
        // Read it back: gates only see what the tag holds.
        auto info = m_reader->systemInfo(uid, &error);
        for (int attempt = 1; attempt < Attempts && !info && transient(error); ++attempt)
            info = m_reader->systemInfo(uid, &error);
        emit phaseChanged(QStringLiteral("idle"), {});
        if (!info || info->afi != target)
            return finish(QStringLiteral("failed"),
                          info ? tr("Tag %1 still has AFI %2 after writing %3.")
                                     .arg(tag.value("uid").toString(), hexText(info->afi), hexText(target))
                               : tr("Couldn't read tag %1 back to check its security: %2.")
                                     .arg(tag.value("uid").toString(), error.text));
        tag.insert("afi", hexText(target));
        tag.insert("secured", secure);
        ++changed;
    }
    afis.removeDuplicates();
    result.insert("uids", uidTexts.join(QStringLiteral(", ")));
    result.insert("afi", afis.join(QStringLiteral(", ")));
    const QString afi = afis.join(QStringLiteral(", "));
    const QString outcome = secure ? QStringLiteral("secured") : QStringLiteral("unsecured");
    if (changed == 0)
        return finish(outcome, (secure ? tr("It was already on (AFI %1).") : tr("It was already off (AFI %1).")).arg(afi));
    finish(outcome, uids.size() > 1 ? tr("AFI %1 on %n tags.", nullptr, int(uids.size())).arg(afi) : tr("AFI %1.").arg(afi));
}

// Reads the system information and every block, and never writes.
QVariantMap Station::inspect(const FeigReader::InventoryTag &tag) {
    const QString uidText = tags::hex(tag.uid, {});
    QVariantMap failed{{"time", QDateTime::currentDateTime().toString(Qt::ISODate)},
                       {"uid", uidText},
                       {"outcome", QStringLiteral("failed")}};
    const auto readerLost = [&](const FeigReader::Error &error) {
        failed.insert("lost", true);
        failed.insert("message", error.text);
        return failed;
    };
    emit phaseChanged(QStringLiteral("reading"), uidText);

    inspection::Dump dump;
    dump.uid = tag.uid;
    dump.dsfid = tag.dsfid;
    FeigReader::Error error;
    if (auto info = m_reader->systemInfo(tag.uid, &error))
        dump.info = info;
    else if (error.lost)
        return readerLost(error);
    else
        dump.infoProblem = tr("The tag didn't answer Get System Information: %1.").arg(error.text);

    // Eight blocks at a time; one at a time where a group fails, so a block
    // the tag won't read (password protection) doesn't hide the rest.
    std::optional<int> count;
    int block = 0;
    while (block < (count ? *count : MaxInspectBlocks)) {
        const int wanted = qMin(BlocksToRead, (count ? *count : MaxInspectBlocks) - block);
        if (auto part = m_reader->readBlocks(tag.uid, block, wanted, &error); part && !part->locked.isEmpty()) {
            dump.blockSize = part->blockSize;
            dump.memory += part->data;
            dump.locked += part->locked;
            dump.lockKnown = dump.lockKnown && part->lockKnown;
            dump.unreadable += QList<bool>(part->locked.size(), false);
            block += int(part->locked.size());
        } else if (error.lost) {
            return readerLost(error);
        } else {
            bool ended = false;
            for (int i = 0; i < wanted; ++i, ++block) {
                if (auto one = m_reader->readBlocks(tag.uid, block, 1, &error); one && !one->locked.isEmpty()) {
                    dump.blockSize = one->blockSize;
                    dump.memory += one->data;
                    dump.locked += one->locked;
                    dump.lockKnown = dump.lockKnown && one->lockKnown;
                    dump.unreadable << false;
                } else if (error.lost) {
                    return readerLost(error);
                } else if (!count) {
                    // No size from the tag: the first refusal is the end of its memory.
                    ended = true;
                    break;
                } else {
                    dump.memory += QByteArray(dump.blockSize, '\0');
                    dump.locked << false;
                    dump.unreadable << true;
                }
            }
            if (ended)
                break;
        }
        if (!count && dump.info && !dump.memory.isEmpty()) {
            count = dump.info->blockCount(dump.blockSize);
            dump.blockCountKnown = count.has_value();
            if (count)
                *count = qMin(*count, MaxInspectBlocks);
        }
    }
    if (dump.memory.isEmpty() || std::all_of(dump.unreadable.begin(), dump.unreadable.end(), [](bool b) { return b; })) {
        failed.insert("retry", true);
        failed.insert("message", tr("Couldn't read the tag: %1.").arg(error.text));
        return failed;
    }
    if (!m_writeOptionRead) {
        FeigReader::Error ignored;
        m_writeOption = m_reader->writeOption(&ignored);
        m_writeOptionRead = true;
    }
    dump.writeOption = m_writeOption;
    QVariantMap result = inspection::describe(dump, m_settings);
    result.insert("time", failed.value("time"));
    result.insert("outcome", QStringLiteral("read"));
    return result;
}

QVariantMap Station::scan(const FeigReader::InventoryTag &tag) {
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    // A tag already read this session (the wand passing over it again).
    if (const auto known = m_scanned.constFind(tag.uid); known != m_scanned.cend()) {
        QVariantMap result = *known;
        result.insert("time", now);
        result.insert("repeat", true);
        return result;
    }
    const QString uidText = tags::hex(tag.uid, {});
    QVariantMap result{{"time", now},
                       {"uid", uidText},
                       {"from", tags::formatKey(tags::Format::Unknown)},
                       {"fromName", tags::formatName(tags::Format::Unknown)},
                       {"itemId", QString()},
                       {"detail", QString()}};
    emit phaseChanged(QStringLiteral("reading"), uidText);
    FeigReader::Error error;
    auto blocks = m_reader->readBlocks(tag.uid, 0, BlocksToRead, &error);
    if (!blocks) {
        result.insert(error.lost ? "lost" : "retry", true);
        result.insert("outcome", QStringLiteral("failed"));
        result.insert("message", error.lost ? error.text : tr("Couldn't read the tag: %1.").arg(error.text));
        return result;
    }
    Converter::readMoreIfNeeded(*m_reader, tag.uid, *blocks);
    if (m_settings.readAfi) {
        // Without it the security check just skips this tag.
        FeigReader::Error infoError;
        if (const auto info = m_reader->systemInfo(tag.uid, &infoError))
            result.insert("afi", tags::hex(QByteArray(1, char(info->afi)), {}));
        else if (infoError.lost)
            return QVariantMap{{"lost", true}, {"outcome", QStringLiteral("failed")}, {"message", infoError.text}};
    }
    const tags::Reading reading = tags::identify(blocks->data, m_settings.decode);
    result.insert("from", tags::formatKey(reading.format));
    result.insert("fromName", tags::formatName(reading.format));
    result.insert("itemId", reading.itemId);
    result.insert("detail", reading.detail);
    // An item ID that breaks the barcode rules is still looked up: the
    // report decides whether it is a real item.
    result.insert("outcome", reading.itemId.isEmpty() ? QStringLiteral("unreadable") : QStringLiteral("scanned"));
    result.insert("message", reading.itemId.isEmpty() ? reading.problem : QString());
    m_scanned.insert(tag.uid, result);
    return result;
}
