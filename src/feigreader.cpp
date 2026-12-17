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
    const QByteArray request = feig::buildRequest(m_address, command, data);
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
                                                        Error *error) {
    QByteArray data;
    data.append(char(code));
    data.append(char(feig::Addressed));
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
    // RF noise: report an empty field rather than an error, and try again.
    if (reply->status == feig::RfCommunicationError || reply->status == feig::RfWarning)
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
    const auto reply = isoCommand(feig::ReadMultipleBlocks, uid, QByteArray(1, char(first)) + char(count), error);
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
    return SystemInfo{quint8(d[0]), quint8(d[9])};
}
