#include "simulatedtransport.h"

#include "tagformats.h"

#include <QCoreApplication>
#include <QThread>
#include <algorithm>
#include <utility>

namespace {

QString tr(const char *text) { return QCoreApplication::translate("SimulatedTransport", text); }

QByteArray reversed(QByteArray bytes) {
    std::reverse(bytes.begin(), bytes.end());
    return bytes;
}

} // namespace

bool SimulatedTransport::open(QString *error) {
    if (m_unplugged) {
        if (error)
            *error = tr("The simulated reader is unplugged.");
        return false;
    }
    m_open = true;
    return true;
}

QString SimulatedTransport::name() const { return tr("Simulated FEIG reader"); }

SimulatedTransport::Tag SimulatedTransport::makeTag(const QString &kind, int serial, const QString &given) {
    Tag tag;
    const quint32 number = quint32(0x00310000 + serial);
    tag.uid = QByteArray::fromHex("E0040100") + QByteArray(1, char(number >> 24)) + char(number >> 16)
              + char(number >> 8) + char(number);
    // Fictional 14-digit barcodes with a valid check digit.
    const QString body = QStringLiteral("3999900%1").arg(100000 + serial * 7919 % 900000, 6, 10, QChar(u'0'));
    const QString barcode = given.isEmpty() ? body + tags::checkDigitFor(body) : given;
    QByteArray memory;
    tag.afi = 0x9E;
    if (kind == u"itg16" || kind == u"locked") {
        memory = tags::encodeItg16(barcode, serial % 2 ? 0x10 : 0x00);
        tag.afi = tags::AfiSecurityOn;
    } else if (kind == u"techlogic") {
        memory = tags::encodeTechLogic(barcode, false, true);
        tag.afi = tags::AfiSecurityOn;
    } else if (kind == u"sli" || kind == u"sli-locked") {
        memory = tags::encodeTechLogic(barcode, false, false);
        tag.afi = tags::AfiSecurityOn;
        tag.icodeSli = true;
    } else if (kind == u"techlogic7") {
        memory = tags::encodeTechLogic(barcode, true, false);
        tag.afi = tags::AfiSecurityOn;
    } else if (kind == u"iso") {
        memory = tags::encodeIso28560(barcode, {});
        tag.dsfid = tags::IsoDsfid;
        tag.afi = 0x07;
    } else if (kind == u"danish") {
        memory = tags::encodeDanish(barcode, QStringLiteral("US"), QStringLiteral("STKSDEMO"));
        tag.afi = 0x07;
    } else if (kind == u"danish-long") {
        // An owner library code too long for 32 bytes: the CRC needs block 8.
        memory = tags::encodeDanish(barcode, QStringLiteral("US"), QStringLiteral("STKSDEMO123"));
        tag.afi = 0x07;
    } else if (kind == u"3m") {
        memory = tags::encodeThreeM(barcode);
        tag.afi = 0xD7;
    } else if (kind == u"text") {
        memory = barcode.toLatin1();
    } else if (kind == u"unknown") {
        memory = QByteArray::fromHex("A55A0F1E2D3C4B5A69788796A5B4C3D2E1F00112");
    }
    memory.resize(28 * tag.blockSize, '\0');
    tag.memory = memory;
    tag.locked = QList<bool>(28, false);
    if (kind == u"locked")
        tag.locked[2] = true;
    if (tag.icodeSli) {
        tag.memory.replace(27 * tag.blockSize, 4, QByteArrayLiteral("W_OK"));
        if (kind == u"sli-locked")
            tag.locked[3] = tag.locked[4] = tag.locked[27] = true;
    }
    return tag;
}

SimulatedTransport::Tag *SimulatedTransport::find(const QByteArray &uid) {
    for (auto &tag : m_tags)
        if (tag.uid == uid)
            return &tag;
    return nullptr;
}

QByteArray SimulatedTransport::transceive(const QByteArray &request, QString *error, bool *lost) {
    if (lost)
        *lost = false;
    if (!m_open || m_unplugged) {
        if (error)
            *error = tr("The simulated reader is unplugged.");
        if (lost)
            *lost = true;
        m_open = false;
        return {};
    }
    if (m_latency > 0)
        QThread::msleep(m_latency);
    const auto frame = feig::parseRequest(request, error);
    if (!frame)
        return {};
    if (frame->address != 0x00 && !(frame->address == 0xFF && m_answersBroadcast)) {
        if (error)
            *error = tr("FEUSB: (-1130) timeout");
        return {};
    }
    return handle(*frame);
}

QByteArray SimulatedTransport::handle(const feig::Frame &request) {
    switch (request.command) {
    case feig::SoftwareVersion:
        // Firmware 3.16.0, HF reader, ISO 15693.
        return feig::buildResponse(request.address, request.command, feig::Ok, QByteArray::fromHex("0310004C4C0008"));
    case feig::RfReset:
        return feig::buildResponse(request.address, request.command, feig::Ok, {});
    case feig::ReadConfiguration: {
        if (request.data.size() != 1 || (quint8(request.data[0]) & 0x3f) != feig::TransponderConfig)
            return feig::buildResponse(request.address, request.command, 0x11, {});
        // CFG4 with FEIG's defaults, but for the write option.
        QByteArray config = QByteArray::fromHex("010000000B0000030000000000" "04");
        config[6] = char(m_writeOption << 2);
        return feig::buildResponse(request.address, request.command, feig::Ok, config);
    }
    case feig::IsoCommand:
        return isoCommand(request.address, request.data);
    }
    return feig::buildResponse(request.address, request.command, 0x80, {});
}

QByteArray SimulatedTransport::isoCommand(quint8 address, const QByteArray &data) {
    auto reply = [&](quint8 status, const QByteArray &payload = {}) {
        return feig::buildResponse(address, feig::IsoCommand, status, payload);
    };
    auto isoError = [&](quint8 code) { return reply(feig::IsoError, QByteArray(1, char(code))); };
    if (data.size() < 2)
        return reply(0x81);
    const quint8 command = quint8(data[0]);
    const quint8 mode = quint8(data[1]);
    if (command == feig::Inventory) {
        QSet<QByteArray> here;
        for (const auto &tag : std::as_const(m_tags))
            here.insert(tag.uid);
        m_reported &= here; // a tag that left is new when it comes back
        QByteArray records;
        int count = 0;
        for (const auto &tag : std::as_const(m_tags)) {
            if (m_reportsOnce && m_reported.contains(tag.uid))
                continue;
            records += QByteArray(1, char(0x03)) + char(tag.dsfid) + tag.uid;
            ++count;
        }
        if (m_reportsOnce)
            m_reported = here;
        if (!count)
            return reply(feig::NoTransponder);
        return reply(feig::Ok, QByteArray(1, char(count)) + records);
    }
    if ((mode & 0x07) != feig::Addressed || data.size() < 10)
        return reply(0x81);
    Tag *tag = find(data.mid(2, 8));
    if (!tag)
        return reply(feig::NoTransponder);
    const QByteArray args = data.mid(10);
    const int blocks = int(tag->memory.size() / tag->blockSize);
    const quint8 lockedError = tag->icodeSli ? 0x0F : 0x12;
    switch (command) {
    case feig::ReadMultipleBlocks: {
        if (args.size() < 2)
            return reply(0x81);
        const int first = quint8(args[0]), count = quint8(args[1]);
        if (first + count > blocks)
            return isoError(0x10);
        for (int block = first; block < first + count; ++block)
            if (block < tag->readProtected.size() && tag->readProtected[block])
                return isoError(0x0F);
        QByteArray payload;
        payload.append(char(count));
        payload.append(char(tag->blockSize));
        const bool withStatus = mode & feig::WithSecurityStatus;
        if (withStatus && tag->hidesLocks)
            return isoError(0x03);
        for (int block = first; block < first + count; ++block) {
            payload.append(char(withStatus && tag->locked[block] ? 0x01 : 0x00));
            const QByteArray bytes = tag->memory.mid(block * tag->blockSize, tag->blockSize);
            payload.append(m_reverse ? reversed(bytes) : bytes);
        }
        return reply(feig::Ok, payload);
    }
    case feig::WriteMultipleBlocks: {
        if (args.size() < 3)
            return reply(0x81);
        const int first = quint8(args[0]), count = quint8(args[1]), size = quint8(args[2]);
        if (size != tag->blockSize || args.size() != 3 + count * size)
            return reply(0x81);
        if (first + count > blocks)
            return isoError(0x10);
        if (tag->icodeSli && m_writeOption == feig::WriteOptionOne)
            return isoError(0x0F);
        for (int block = first; block < first + count; ++block)
            if (tag->locked[block])
                return isoError(lockedError);
        if (m_writesBeforeFailure == 0) {
            m_writesBeforeFailure = -1;
            return reply(feig::RfCommunicationError);
        }
        if (m_writesBeforeFailure > 0)
            --m_writesBeforeFailure;
        for (int i = 0; i < count; ++i) {
            const QByteArray bytes = args.mid(3 + i * size, size);
            tag->memory.replace((first + i) * size, size, m_reverse ? reversed(bytes) : bytes);
        }
        return reply(feig::Ok);
    }
    case feig::WriteAfi:
        if (args.size() != 1)
            return reply(0x81);
        if (tag->afiLocked || (tag->icodeSli && m_writeOption == feig::WriteOptionOne))
            return isoError(lockedError);
        if (m_afiWriteFailures > 0) {
            --m_afiWriteFailures;
            return reply(feig::RfCommunicationError);
        }
        tag->afi = quint8(args[0]);
        return reply(feig::Ok);
    case feig::WriteDsfid:
        if (args.size() != 1)
            return reply(0x81);
        if (tag->dsfidLocked || (tag->icodeSli && m_writeOption == feig::WriteOptionOne))
            return isoError(lockedError);
        tag->dsfid = quint8(args[0]);
        return reply(feig::Ok);
    case feig::GetSystemInformation: {
        QByteArray payload;
        payload.append(char(tag->dsfid));
        payload.append(tag->uid);
        payload.append(char(tag->afi));
        payload.append(char(tag->blockSize - 1));
        payload.append(char(blocks - 1));
        payload.append(char(0x01));
        return reply(feig::Ok, payload);
    }
    }
    return reply(0x80);
}
