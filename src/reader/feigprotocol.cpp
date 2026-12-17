#include "feigprotocol.h"

#include <QCoreApplication>

namespace feig {

namespace {

QString tr(const char *text) { return QCoreApplication::translate("feig", text); }

QString hexByte(quint8 value) { return QString::number(value, 16).toUpper().rightJustified(2, u'0'); }

QByteArray withCrc(QByteArray frame) {
    const quint16 crc = crc16(frame);
    frame.append(char(crc & 0xff));
    frame.append(char(crc >> 8));
    return frame;
}

QByteArray build(quint8 address, quint8 command, const QByteArray &body, bool advanced = false) {
    QByteArray frame;
    const qsizetype standardLength = body.size() + 5;
    if (standardLength <= 255 && !advanced) {
        frame.append(char(standardLength));
    } else {
        const qsizetype length = body.size() + 7;
        frame.append(char(0x02));
        frame.append(char((length >> 8) & 0xff));
        frame.append(char(length & 0xff));
    }
    frame.append(char(address));
    frame.append(char(command));
    frame.append(body);
    return withCrc(frame);
}

std::optional<Frame> parse(const QByteArray &bytes, bool response, QString *error) {
    auto fail = [&](const QString &message) -> std::optional<Frame> {
        if (error)
            *error = message;
        return std::nullopt;
    };
    const int length = frameLength(bytes);
    const bool advanced = !bytes.isEmpty() && bytes[0] == 0x02;
    const int header = advanced ? 3 : 1;
    const int minimum = header + 2 + (response ? 1 : 0) + 2;
    if (length < minimum || length > bytes.size())
        return fail(tr("The reader's reply is incomplete (%1 bytes).").arg(bytes.size()));
    const QByteArray frame = bytes.left(length);
    const quint16 expected = crc16(frame.left(length - 2));
    const quint16 received = quint8(frame[length - 2]) | quint16(quint8(frame[length - 1])) << 8;
    if (expected != received)
        return fail(tr("The reader's reply failed its checksum."));
    Frame parsed;
    parsed.address = quint8(frame[header]);
    parsed.command = quint8(frame[header + 1]);
    int dataStart = header + 2;
    if (response)
        parsed.status = quint8(frame[dataStart++]);
    parsed.data = frame.mid(dataStart, length - 2 - dataStart);
    return parsed;
}

} // namespace

quint16 crc16(const QByteArray &data) {
    quint16 crc = 0xffff;
    for (const char byte : data) {
        crc ^= quint8(byte);
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 1) ? quint16((crc >> 1) ^ 0x8408) : quint16(crc >> 1);
    }
    return crc;
}

QByteArray buildRequest(quint8 address, quint8 command, const QByteArray &data, bool advanced) {
    return build(address, command, data, advanced);
}

QByteArray buildResponse(quint8 address, quint8 command, quint8 status, const QByteArray &data) {
    return build(address, command, QByteArray(1, char(status)) + data);
}

int frameLength(const QByteArray &bytes) {
    if (bytes.isEmpty())
        return 0;
    if (bytes[0] == 0x02) {
        if (bytes.size() < 3)
            return 0;
        return quint8(bytes[1]) << 8 | quint8(bytes[2]);
    }
    return quint8(bytes[0]);
}

std::optional<Frame> parseResponse(const QByteArray &bytes, QString *error) { return parse(bytes, true, error); }
std::optional<Frame> parseRequest(const QByteArray &bytes, QString *error) { return parse(bytes, false, error); }

QString statusText(quint8 status) {
    switch (status) {
    case Ok: return tr("OK");
    case NoTransponder: return tr("no tag in the field");
    case DataFalse: return tr("data false");
    case WriteError: return tr("write error");
    case AddressError: return tr("block address error");
    case WrongTransponderType: return tr("wrong tag type");
    case 0x0B: return tr("tag doesn't support this command");
    case 0x0C: return tr("authentication error");
    case 0x0E: return tr("tag memory is protected");
    case 0x10: return tr("EEPROM failure");
    case 0x11: return tr("parameter out of range");
    case 0x13: return tr("login required");
    case 0x80: return tr("unknown command");
    case 0x81: return tr("length error");
    case 0x82: return tr("command not available");
    case RfCommunicationError: return tr("RF communication error");
    case RfWarning: return tr("RF warning");
    case MoreData: return tr("more data");
    case IsoError: return tr("ISO 15693 error");
    }
    return tr("status 0x%1").arg(hexByte(status));
}

QString isoErrorText(quint8 code) {
    switch (code) {
    case 0x01: return tr("command not supported");
    case 0x02: return tr("command not recognized");
    case 0x03: return tr("option not supported");
    case 0x0F: return tr("unknown error");
    case 0x10: return tr("block not available");
    case 0x11: return tr("block already locked");
    case 0x12: return tr("block is locked");
    case 0x13: return tr("block not programmed");
    case 0x14: return tr("block not locked");
    }
    return tr("tag error 0x%1").arg(hexByte(code));
}

} // namespace feig
