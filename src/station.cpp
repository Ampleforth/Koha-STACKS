#include "station.h"

#include "feigprotocol.h"
#include "feusbtransport.h"
#include "simulatedtransport.h"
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

// Blocks read for identification: 32 bytes cover ITG 16, Tech Logic and the
// ISO 28560-2 data Retagger writes.
constexpr int BlocksToRead = 8;
// Failed attempts on a tag before its failure is reported.
constexpr int Attempts = 3;
// Polls a tag can be missing before it counts as removed.
constexpr int AbsentPolls = 2;

quint8 hexByte(const QVariant &value, quint8 fallback) {
    bool ok = false;
    const uint parsed = value.toString().trimmed().remove(QStringLiteral("0x"), Qt::CaseInsensitive).toUInt(&ok, 16);
    return ok && parsed <= 0xff ? quint8(parsed) : fallback;
}

QString hexText(quint8 value) { return QString::number(value, 16).toUpper().rightJustified(2, u'0'); }

} // namespace

StationSettings StationSettings::fromMap(const QVariantMap &map) {
    StationSettings s;
    s.reader = map.value("reader", s.reader).toString();
    s.networkHost = map.value("networkHost").toString().trimmed();
    s.networkPort = quint16(qBound(1, map.value("networkPort", 10001).toInt(), 65535));
    s.address = hexByte(map.value("busAddress", "FF"), 0xFF);
    s.pollInterval = qBound(100, map.value("pollInterval", s.pollInterval).toInt(), 2000);
    s.reverseBlockBytes = map.value("reverseBlockBytes", s.reverseBlockBytes).toBool();
    s.writeTags = map.value("writeTags", s.writeTags).toBool();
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
            simulated->setLatency(qEnvironmentVariableIsSet("RETAGGER_TEST") ? 0 : 12);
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
    emit fieldChanged(0);
    setReaderState(state, text);
}

void Station::testConnection() {
    QStringList report;
    report << tr("Retagger %1 connection test, %2")
                  .arg(QStringLiteral(RETAGGER_VERSION), QDateTime::currentDateTime().toString(Qt::ISODate));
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

void Station::logExchange(const QByteArray &request, const QByteArray &response, const QString &error) {
    m_lastRequest = request;
    m_lastResponse = response;
    if (!m_log.isOpen())
        return;
    // Skip the steady stream of empty inventories.
    const auto sent = feig::parseRequest(request);
    if (sent && sent->command == feig::IsoCommand && sent->data == QByteArray::fromHex("0100")) {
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
    emit fieldChanged(int(found->size()));

    QSet<QByteArray> present;
    for (const auto &tag : *found)
        present.insert(tag.uid);
    for (auto it = m_handled.begin(); it != m_handled.end();) {
        if (!present.contains(it.key()) && ++it.value() >= AbsentPolls)
            it = m_handled.erase(it);
        else
            ++it;
    }
    // A tag lifted before it finished starts over with fresh attempts.
    for (auto it = m_attempts.begin(); it != m_attempts.end();) {
        if (!present.contains(it.key()))
            it = m_attempts.erase(it);
        else
            ++it;
    }

    for (const auto &tag : *found) {
        if (m_handled.contains(tag.uid)) {
            m_handled[tag.uid] = 0;
            continue;
        }
        QVariantMap result = process(tag);
        if (result.value("lost").toBool()) {
            closeReader(QStringLiteral("offline"), result.value("message").toString());
            break;
        }
        if (result.value("retry").toBool() && ++m_attempts[tag.uid] < Attempts)
            continue;
        result.remove("retry");
        m_attempts.remove(tag.uid);
        m_handled.insert(tag.uid, 0);
        emit tagFinished(result);
    }
    emit phaseChanged(QStringLiteral("idle"), {});
    schedule();
}

quint8 Station::targetAfi(std::optional<quint8> current) const {
    if (m_settings.afiMode == u"loan")
        return m_settings.afiLoan;
    if (m_settings.afiMode == u"keep" && current) {
        // Checked-out values of the legacy and ISO data models.
        static const QList<quint8> onLoan{0x9D, 0xC2, 0x91, 0xD7};
        if (onLoan.contains(*current) || *current == m_settings.afiLoan)
            return m_settings.afiLoan;
    }
    return m_settings.afiSecured;
}

QVariantMap Station::process(const FeigReader::InventoryTag &tag) {
    const QString uidText = tags::hex(tag.uid, {});
    QVariantMap result{{"time", QDateTime::currentDateTime().toString(Qt::ISODate)},
                       {"uid", uidText},
                       {"from", tags::formatKey(tags::Format::Unknown)},
                       {"fromName", tags::formatName(tags::Format::Unknown)},
                       {"itemId", QString()},
                       {"detail", QString()}};
    auto finish = [&](const QString &outcome, const QString &message) {
        result.insert("outcome", outcome);
        result.insert("message", message);
        return result;
    };
    auto readerFailure = [&](const FeigReader::Error &error, const QString &message) {
        if (error.lost) {
            result.insert("lost", true);
            return finish(QStringLiteral("failed"), error.text);
        }
        result.insert("retry", true);
        return finish(QStringLiteral("failed"), message.arg(error.text));
    };

    emit phaseChanged(QStringLiteral("reading"), uidText);
    FeigReader::Error error;
    auto blocks = m_reader->readBlocks(tag.uid, 0, BlocksToRead, &error);
    if (!blocks)
        return readerFailure(error, tr("Couldn't read the tag: %1."));
    FeigReader::Error infoError;
    const auto info = m_reader->systemInfo(tag.uid, &infoError);
    if (!info && infoError.lost)
        return readerFailure(infoError, QStringLiteral("%1"));
    const quint8 dsfid = info ? info->dsfid : tag.dsfid;
    const std::optional<quint8> afi = info ? std::optional<quint8>(info->afi) : std::nullopt;
    if (afi)
        result.insert("oldAfi", hexText(*afi));

    const tags::Reading reading = tags::identify(blocks->data, m_settings.decode);
    result.insert("from", tags::formatKey(reading.format));
    result.insert("fromName", tags::formatName(reading.format));
    result.insert("itemId", reading.itemId);
    result.insert("detail", reading.detail);

    QString itemId = reading.itemId;
    bool dataDone = false;
    const bool remembered = m_interrupted.contains(tag.uid);
    const QString rememberedId = m_interrupted.value(tag.uid);
    if (reading.format == tags::Format::Iso28560 && (!remembered || reading.itemId == rememberedId)) {
        // DSFID 06 is written last, so it marks a finished conversion.
        if (dsfid == tags::IsoDsfid) {
            m_interrupted.remove(tag.uid);
            const bool afiExpected = !afi || *afi == m_settings.afiSecured || *afi == m_settings.afiLoan;
            return finish(QStringLiteral("already"),
                          afiExpected ? tr("Already ISO 28560-2.")
                                      : tr("Already ISO 28560-2, but its AFI is %1 rather than %2 or %3.")
                                            .arg(hexText(*afi), hexText(m_settings.afiSecured), hexText(m_settings.afiLoan)));
        }
        // ISO data without DSFID 06: block 0 is written last, so the data is
        // complete and only the AFI and DSFID remain.
        dataDone = true;
        result.insert("detail", tr("%1; DSFID %2 and AFI %3 still to update")
                                    .arg(reading.detail, hexText(dsfid), afi ? hexText(*afi) : tr("unknown")));
    } else if (remembered && reading.itemId != rememberedId) {
        // A write this session started stopped part way; the tag now holds a
        // mix of old and new data.
        itemId = rememberedId;
        result.insert("from", QStringLiteral("interrupted"));
        result.insert("fromName", tr("Interrupted"));
        result.insert("itemId", itemId);
        result.insert("detail", tr("Resuming a conversion that stopped part way."));
    } else if (!reading.problem.isEmpty()) {
        return finish(QStringLiteral("skipped"), reading.problem);
    }

    const quint8 afiTarget = targetAfi(afi);
    result.insert("afi", hexText(afiTarget));
    if (!m_settings.writeTags)
        return finish(QStringLiteral("readonly"),
                      tr("Read only: item %1 would be written as ISO 28560-2 with AFI %2.").arg(itemId, hexText(afiTarget)));

    emit phaseChanged(QStringLiteral("writing"), uidText);
    const int blockSize = blocks->blockSize;
    QByteArray target;
    if (!dataDone) {
        QString encodeError;
        const QByteArray encoded = tags::encodeIso28560(itemId, m_settings.ownerInstitution, &encodeError);
        if (encoded.isEmpty())
            return finish(QStringLiteral("failed"), encodeError);
        // Keep a zero byte after the data, and clear at least the blocks the
        // legacy formats used.
        const int needed = int((encoded.size() + blockSize) / blockSize);
        const int count = qMax(needed, int(blocks->locked.size()));
        if (count > blocks->locked.size()) {
            const auto more = m_reader->readBlocks(tag.uid, int(blocks->locked.size()),
                                                   count - int(blocks->locked.size()), &error);
            if (!more)
                return readerFailure(error, tr("Couldn't read the rest of the tag: %1."));
            blocks->data += more->data;
            blocks->locked += more->locked;
        }
        target = encoded;
        target.resize(count * blockSize, '\0');
        QList<int> changed;
        for (int block = 0; block < count; ++block) {
            if (target.mid(block * blockSize, blockSize) == blocks->data.mid(block * blockSize, blockSize))
                continue;
            if (blocks->locked.value(block))
                return finish(QStringLiteral("failed"),
                              tr("Block %1 of this tag is locked, so it can't be rewritten. Replace the tag.").arg(block));
            changed.append(block);
        }
        // Highest block first and block 0 last: until block 0 is written the
        // tag can't pass as ISO, and once it is, all the data is there.
        m_interrupted.insert(tag.uid, itemId);
        std::reverse(changed.begin(), changed.end());
        for (const int block : std::as_const(changed)) {
            if (!m_reader->writeBlocks(tag.uid, block, blockSize, target.mid(block * blockSize, blockSize), &error)) {
                if (error.isoError == 0x12)
                    return finish(QStringLiteral("failed"),
                                  tr("Block %1 of this tag is locked, so it can't be rewritten. Replace the tag.").arg(block));
                return readerFailure(error, tr("Writing stopped part way (%1). Keep the item on the reader to finish."));
            }
        }
    }
    if ((!afi || *afi != afiTarget) && !m_reader->writeAfi(tag.uid, afiTarget, &error)) {
        if (error.isoError == 0x12)
            return finish(QStringLiteral("failed"), tr("The tag's AFI is locked, so security gates may not read it. Replace the tag."));
        return readerFailure(error, tr("Couldn't write the AFI (%1). Keep the item on the reader to finish."));
    }
    if (dsfid != tags::IsoDsfid && !m_reader->writeDsfid(tag.uid, tags::IsoDsfid, &error)) {
        if (error.isoError == 0x12)
            return finish(QStringLiteral("failed"), tr("The tag's DSFID is locked, so it can't be marked as ISO 28560-2. Replace the tag."));
        return readerFailure(error, tr("Couldn't write the DSFID (%1). Keep the item on the reader to finish."));
    }

    // Read it back: the data must be what was written and decode to the item.
    const int verifyBlocks = dataDone ? BlocksToRead : int(target.size() / blockSize);
    const auto check = m_reader->readBlocks(tag.uid, 0, verifyBlocks, &error);
    if (!check)
        return readerFailure(error, tr("Couldn't read the tag back to check it: %1."));
    const auto written = tags::decodeIso28560(check->data);
    if ((!dataDone && check->data != target) || !written || written->itemId != itemId) {
        result.insert("retry", true);
        return finish(QStringLiteral("failed"), tr("The tag didn't read back as item %1 after writing.").arg(itemId));
    }
    m_interrupted.remove(tag.uid);
    return finish(QStringLiteral("converted"),
                  dataDone ? tr("Finished an earlier conversion (AFI and DSFID).") : tr("Converted to ISO 28560-2."));
}
