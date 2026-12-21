#include "feigreader.h"

#include "feigprotocol.h"
#include "tagformats.h"

#include <QCoreApplication>
#include <algorithm>

namespace {

QString tr(const char *text) { return QCoreApplication::translate("FeigReader", text); }

} // namespace

QByteArray FeigReader::orderBlock(const QByteArray &bytes) const {
    if (!m_reverse)
        return bytes;
    QByteArray copy = bytes;
    std::reverse(copy.begin(), copy.end());
    return copy;
}

std::optional<FeigReader::Reply> FeigReader::exchange(quint8 command, const QByteArray &data, Error *error) {
    const QByteArray request = feig::buildRequest(m_address, command, data, m_advanced);
    QString text;
    bool lost = false;
    const QByteArray response = m_transport.transceive(request, &text, &lost);
    if (m_logger)
        m_logger(request, response, text);
    if (response.isEmpty()) {
        if (error)
            *error = {text.isEmpty() ? tr("The reader didn't answer.") : text, lost};
        return std::nullopt;
    }
    const auto frame = feig::parseResponse(response, &text);
    if (!frame) {
        if (error)
            *error = {text, false};
        return std::nullopt;
    }
    if (frame->command != command) {
        if (error)
            *error = {tr("The reader answered a different command (0x%1).").arg(frame->command, 2, 16, QChar(u'0')), false};
        return std::nullopt;
    }
    return Reply{frame->status, frame->data};
}

std::optional<FeigReader::Reply> FeigReader::isoCommand(quint8 code, const QByteArray &uid, const QByteArray &args,
                                                        Error *error, quint8 mode) {
    QByteArray data;
    data.append(char(code));
    data.append(char(mode));
    data.append(uid);
    data.append(args);
    return exchange(feig::IsoCommand, data, error);
}

bool FeigReader::expectOk(const std::optional<Reply> &reply, Error *error) {
    if (!reply)
        return false;
    if (reply->status == feig::Ok)
        return true;
    if (error) {
        error->status = reply->status;
        error->lost = false;
        if (reply->status == feig::IsoError && !reply->data.isEmpty()) {
            error->isoError = quint8(reply->data[0]);
            error->text = feig::isoErrorText(error->isoError);
        } else {
            error->text = feig::statusText(reply->status);
        }
    }
    return false;
}

std::optional<QString> FeigReader::softwareVersion(Error *error) {
    const auto reply = exchange(feig::SoftwareVersion, {}, error);
    if (!expectOk(reply, error))
        return std::nullopt;
    const QByteArray &d = reply->data;
    if (d.size() < 5)
        return tr("reader responded");
    return tr("firmware %1.%2.%3, reader type %4")
        .arg(quint8(d[0]))
        .arg(quint8(d[1]))
        .arg(quint8(d[2]))
        .arg(QStringLiteral("0x%1").arg(tags::hex(d.mid(4, 1))));
}

std::optional<QList<FeigReader::InventoryTag>> FeigReader::inventory(Error *error) {
    const QByteArray request = QByteArray::fromHex("0100"); // inventory, no AFI filter
    const auto reply = exchange(feig::IsoCommand, request, error);
    if (!reply)
        return std::nullopt;
    QList<InventoryTag> found;
    if (reply->status == feig::NoTransponder)
        return found;
    // RF noise while tags move: report an empty field and try again.
    if (reply->status == feig::RfCommunicationError)
        return found;
    if (reply->status != feig::Ok && reply->status != feig::MoreData) {
        expectOk(reply, error);
        return std::nullopt;
    }
    const QByteArray &d = reply->data;
    if (d.isEmpty())
        return found;
    const int count = quint8(d[0]);
    if (!count)
        return found;
    // TR-TYPE, DSFID, UID per tag; allow longer records from newer firmware.
    const int record = int(d.size() - 1) / count;
    if (record < 10) {
        if (error)
            *error = {tr("The reader's inventory reply is too short."), false};
        return std::nullopt;
    }
    for (int i = 0; i < count; ++i) {
        const QByteArray r = d.mid(1 + i * record, record);
        found.append({r.mid(2, 8), quint8(r[1]), quint8(r[0])});
    }
    return found;
}

std::optional<FeigReader::Blocks> FeigReader::readBlocks(const QByteArray &uid, int first, int count, Error *error) {
    const QByteArray args = QByteArray(1, char(first)) + char(count);
    // Ask for the lock status too. A tag that refuses that option is read
    // again without it, and its locks stay unknown.
    bool lockKnown = true;
    auto reply = isoCommand(feig::ReadMultipleBlocks, uid, args, error, feig::Addressed | feig::WithSecurityStatus);
    if (reply && reply->status == feig::IsoError) {
        lockKnown = false;
        reply = isoCommand(feig::ReadMultipleBlocks, uid, args, error);
    }
    if (!expectOk(reply, error))
        return std::nullopt;
    const QByteArray &d = reply->data;
    if (d.size() < 2) {
        if (error)
            *error = {tr("The reader's block reply is too short."), false};
        return std::nullopt;
    }
    const int blocks = quint8(d[0]);
    const int size = quint8(d[1]);
    Blocks result;
    result.blockSize = size;
    result.lockKnown = lockKnown;
    // Each block comes with a security status byte (bit 0: locked); some
    // firmware leaves it out.
    const bool withStatus = d.size() == 2 + blocks * (size + 1);
    if (!size || (!withStatus && d.size() != 2 + blocks * size)) {
        if (error)
            *error = {tr("The reader's block reply has an unexpected length."), false};
        return std::nullopt;
    }
    int pos = 2;
    for (int i = 0; i < blocks; ++i) {
        bool locked = false;
        if (withStatus)
            locked = quint8(d[pos++]) & 0x01;
        result.data.append(orderBlock(d.mid(pos, size)));
        result.locked.append(locked);
        pos += size;
    }
    return result;
}

bool FeigReader::writeBlocks(const QByteArray &uid, int first, int blockSize, const QByteArray &data, Error *error) {
    if (blockSize <= 0 || data.isEmpty() || data.size() % blockSize) {
        if (error)
            *error = {tr("Block data doesn't match the block size."), false};
        return false;
    }
    const int count = int(data.size() / blockSize);
    QByteArray args;
    args.append(char(first));
    args.append(char(count));
    args.append(char(blockSize));
    for (int i = 0; i < count; ++i)
        args.append(orderBlock(data.mid(i * blockSize, blockSize)));
    return expectOk(isoCommand(feig::WriteMultipleBlocks, uid, args, error), error);
}

bool FeigReader::writeAfi(const QByteArray &uid, quint8 afi, Error *error) {
    return expectOk(isoCommand(feig::WriteAfi, uid, QByteArray(1, char(afi)), error), error);
}

bool FeigReader::writeDsfid(const QByteArray &uid, quint8 dsfid, Error *error) {
    return expectOk(isoCommand(feig::WriteDsfid, uid, QByteArray(1, char(dsfid)), error), error);
}

std::optional<FeigReader::SystemInfo> FeigReader::systemInfo(const QByteArray &uid, Error *error) {
    const auto reply = isoCommand(feig::GetSystemInformation, uid, {}, error);
    if (!expectOk(reply, error))
        return std::nullopt;
    // DSFID, UID (8), AFI, memory size (2), IC reference.
    const QByteArray &d = reply->data;
    if (d.size() < 10) {
        if (error)
            *error = {tr("The reader's system information reply is too short."), false};
        return std::nullopt;
    }
    SystemInfo info{quint8(d[0]), quint8(d[9]), {}, std::nullopt};
    if (d.size() >= 12)
        info.memorySize = d.mid(10, 2);
    if (d.size() >= 13)
        info.icReference = quint8(d[12]);
    return info;
}

std::optional<bool> FeigReader::answers(const QByteArray &uid, Error *error) {
    const auto reply = isoCommand(feig::GetSystemInformation, uid, {}, error);
    if (!reply)
        return std::nullopt;
    if (reply->status == feig::Ok || reply->status == feig::IsoError)
        return true;
    if (reply->status == feig::NoTransponder)
        return false;
    expectOk(reply, error);
    return std::nullopt;
}

std::optional<quint8> FeigReader::writeOption(Error *error) {
    const auto reply = exchange(feig::ReadConfiguration, QByteArray(1, char(feig::TransponderConfig)), error);
    if (!expectOk(reply, error))
        return std::nullopt;
    if (reply->data.size() < 14) {
        if (error)
            *error = {tr("The reader's configuration reply is too short."), false};
        return std::nullopt;
    }
    return quint8((quint8(reply->data[6]) >> 2) & 0x03);
}

std::optional<int> FeigReader::SystemInfo::blockCount(int blockSize) const {
    if (memorySize.size() != 2 || blockSize < 1 || blockSize > 32)
        return std::nullopt;
    // ISO 15693 sends the block count first; FEIG's manuals show the block
    // size first. The size byte has its top three bits clear and matches the
    // size of the blocks actually read.
    const auto isSize = [&](quint8 byte) { return !(byte & 0xe0) && (byte & 0x1f) + 1 == blockSize; };
    const quint8 a = quint8(memorySize[0]);
    const quint8 b = quint8(memorySize[1]);
    if (isSize(a))
        return b + 1;
    if (isSize(b))
        return a + 1;
    return std::nullopt;
}
