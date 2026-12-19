#include "tagformats.h"

#include <QCoreApplication>
#include <QSet>

#include <algorithm>

namespace tags {

namespace {

QString tr(const char *text) { return QCoreApplication::translate("tags", text); }

// MSB-first bit packing, as ISO/IEC 15962 lays out compacted data.
class BitWriter {
public:
    void add(bool bit) {
        if (bit)
            m_current |= m_mask;
        m_mask >>= 1;
        ++m_pending;
        if (!m_mask) {
            m_bytes.append(char(m_current));
            m_current = 0;
            m_mask = 0x80;
            m_pending = 0;
        }
    }
    void add(quint32 value, int count) {
        for (int i = count - 1; i >= 0; --i)
            add(((value >> i) & 1) != 0);
    }
    void add(const char *bits) {
        for (; *bits; ++bits)
            add(*bits == '1');
    }
    int pending() const { return m_pending; }
    QByteArray finish() {
        if (m_pending)
            m_bytes.append(char(m_current));
        m_current = 0;
        m_mask = 0x80;
        m_pending = 0;
        return m_bytes;
    }

private:
    QByteArray m_bytes;
    quint8 m_current = 0;
    quint8 m_mask = 0x80;
    int m_pending = 0;
};

class BitReader {
public:
    explicit BitReader(const QByteArray &data) : m_data(data) {}
    int remaining() const { return int(m_data.size()) * 8 - m_position; }
    quint32 take(int count) {
        quint32 value = 0;
        for (int i = 0; i < count; ++i, ++m_position)
            value = (value << 1) | ((quint8(m_data[m_position / 8]) >> (7 - m_position % 8)) & 1);
        return value;
    }

private:
    QByteArray m_data;
    int m_position = 0;
};

bool allDigits(const QString &text) {
    if (text.isEmpty())
        return false;
    for (const QChar c : text)
        if (c < u'0' || c > u'9')
            return false;
    return true;
}

bool allZero(const QByteArray &bytes) {
    for (const char c : bytes)
        if (c)
            return false;
    return true;
}

// Each 4-byte block's bytes in the opposite order.
QByteArray reversedBlocks(const QByteArray &bytes) {
    QByteArray out = bytes.left(bytes.size() / 4 * 4);
    for (int i = 0; i + 4 <= out.size(); i += 4)
        std::reverse(out.begin() + i, out.begin() + i + 4);
    return out;
}

// A fixed-width text field: everything before the first zero byte.
QByteArray beforeZero(const QByteArray &field) {
    const auto end = field.indexOf('\0');
    return end >= 0 ? field.left(end) : field;
}

bool printableAscii(const QByteArray &text) {
    for (const char c : text)
        if (quint8(c) < 0x20 || quint8(c) > 0x7e)
            return false;
    return true;
}

bool printableText(const QString &text) {
    for (const QChar c : text)
        if (c.category() == QChar::Other_Control || c.isNonCharacter() || c == QChar::ReplacementCharacter)
            return false;
    return true;
}

// The Danish basic block's fixed fields look right: a version nibble of 1
// (either nibble, as vendors differ) with a known type of usage, at least one
// part, a part number within the parts, and a country of two capital letters
// (or none). ITG 16, Tech Logic and 3M tags all fail this.
bool plausibleDanishHeader(const QByteArray &block, bool needCountry) {
    const int high = quint8(block[0]) >> 4;
    const int low = quint8(block[0]) & 0x0f;
    if (!((high == 1 && low <= 9) || (low == 1 && high <= 9)))
        return false;
    const int parts = quint8(block[1]);
    const int part = quint8(block[2]);
    if (parts < 1 || part > parts)
        return false;
    const auto letter = [](char c) { return c >= 'A' && c <= 'Z'; };
    const bool country = letter(block[21]) && letter(block[22]);
    return country || (!needCountry && block[21] == 0 && block[22] == 0);
}

// Tech Logic final characters: 1-10 digits, 11-36 letters, then $ % + - . /
QChar finalCharacter(int code) {
    if (code >= 1 && code <= 10)
        return QChar(u'0' + code - 1);
    if (code >= 11 && code <= 36)
        return QChar(u'A' + code - 11);
    static const QString symbols = QStringLiteral("$%+-./");
    if (code >= 37 && code <= 42)
        return symbols.at(code - 37);
    return {};
}

int finalCharacterCode(QChar c) {
    if (c >= u'0' && c <= u'9')
        return c.unicode() - u'0' + 1;
    if (c >= u'A' && c <= u'Z')
        return c.unicode() - u'A' + 11;
    const int symbol = QStringLiteral("$%+-./").indexOf(c);
    return symbol < 0 ? 0 : symbol + 37;
}

QString leftPadded(const QString &number, const QString &suffix, int length) {
    QString id = number + suffix;
    if (length > id.size())
        id.prepend(QString(length - id.size(), u'0'));
    return id;
}

// ISIL compaction (ISO 28560-2): upper-case, lower-case and digit sets with
// latch ("switch") and single-character shift codes, padded with 1 bits.
QString isilSets(QChar c) {
    if (c == u'-')
        return QStringLiteral("uld");
    if (c == u':')
        return QStringLiteral("ud");
    if (c == u'/' || (c >= u'a' && c <= u'z'))
        return QStringLiteral("l");
    if (c >= u'A' && c <= u'Z')
        return QStringLiteral("u");
    if (c >= u'0' && c <= u'9')
        return QStringLiteral("d");
    return {};
}

const char *isilLatch(char from, char to) {
    if (from == 'd')
        return to == 'u' ? "1100" : "1110";
    return to == 'd' ? "11110" : "11100";
}

const char *isilShift(char from, char to) {
    if (from == 'd')
        return to == 'u' ? "1101" : "1111";
    return to == 'd' ? "11111" : "11101";
}

void isilPut(BitWriter &bits, QChar c, char set) {
    if (set == 'd') {
        bits.add(c == u'-' ? 10u : c == u':' ? 11u : quint32(c.unicode() - u'0'), 4);
        return;
    }
    if (c == u'-')
        bits.add(0u, 5);
    else if (c == u':' || c == u'/')
        bits.add(27u, 5);
    else
        bits.add(quint32(c.toUpper().unicode() - u'A' + 1), 5);
}

QByteArray dataSet(int oid, int scheme, const QByteArray &data) {
    QByteArray out;
    out.append(char(((scheme & 7) << 4) | (oid < 15 ? oid : 15)));
    if (oid >= 15)
        out.append(char(oid - 15));
    out.append(char(data.size()));
    out.append(data);
    return out;
}

} // namespace

QString hex(const QByteArray &bytes, const QString &separator) {
    QStringList parts;
    parts.reserve(bytes.size());
    for (const char b : bytes)
        parts.append(QStringLiteral("%1").arg(quint8(b), 2, 16, QChar(u'0')).toUpper());
    return parts.join(separator);
}

QString formatName(Format format) {
    switch (format) {
    case Format::Iso28560: return tr("ISO 28560-2");
    case Format::Danish: return tr("Danish");
    case Format::ThreeM: return tr("3M");
    case Format::PlainText: return tr("Plain text");
    case Format::Itg16: return tr("ITG 16");
    case Format::TechLogic: return tr("Tech Logic");
    case Format::Blank: return tr("Blank");
    case Format::Unknown: break;
    }
    return tr("Unknown");
}

namespace {
constexpr Format KnownFormats[] = {Format::Iso28560, Format::Danish, Format::ThreeM, Format::PlainText,
                                   Format::Itg16,    Format::TechLogic, Format::Blank};
}

Format formatFromName(const QString &name) {
    for (const Format format : KnownFormats)
        if (formatName(format) == name)
            return format;
    return Format::Unknown;
}

Format formatFromKey(const QString &key) {
    for (const Format format : KnownFormats)
        if (formatKey(format) == key)
            return format;
    return Format::Unknown;
}

QString formatKey(Format format) {
    switch (format) {
    case Format::Iso28560: return QStringLiteral("iso");
    case Format::Danish: return QStringLiteral("danish");
    case Format::ThreeM: return QStringLiteral("3m");
    case Format::PlainText: return QStringLiteral("text");
    case Format::Itg16: return QStringLiteral("itg16");
    case Format::TechLogic: return QStringLiteral("techlogic");
    case Format::Blank: return QStringLiteral("blank");
    case Format::Unknown: break;
    }
    return QStringLiteral("unknown");
}

// Library barcode check digit: from the left, every other digit starting with
// the first is doubled (minus 9 above 9); the last digit brings the sum to a
// multiple of 10.
QChar checkDigitFor(const QString &body) {
    if (!allDigits(body))
        return {};
    int total = 0;
    for (int i = 0; i < body.size(); ++i) {
        int digit = body.at(i).unicode() - u'0';
        if (i % 2 == 0) {
            digit *= 2;
            if (digit > 9)
                digit -= 9;
        }
        total += digit;
    }
    return QChar(u'0' + (10 - total % 10) % 10);
}

bool checkDigitValid(const QString &barcode) {
    return barcode.size() >= 2 && allDigits(barcode) && checkDigitFor(barcode.chopped(1)) == barcode.back();
}

QString barcodeProblem(const QString &barcode, const BarcodeRules &rules) {
    if (barcode.isEmpty())
        return tr("The tag has no item ID.");
    if (rules.length > 0 && barcode.size() != rules.length)
        return tr("Item ID %1 has %2 characters; barcodes have %3.").arg(barcode).arg(barcode.size()).arg(rules.length);
    if (!rules.prefix.isEmpty() && !barcode.startsWith(rules.prefix))
        return tr("Item ID %1 doesn't start with %2.").arg(barcode, rules.prefix);
    if (rules.checkDigit && !allDigits(barcode))
        return tr("Item ID %1 isn't numeric, so its check digit can't be verified.").arg(barcode);
    if (rules.checkDigit && !checkDigitValid(barcode))
        return tr("Item ID %1 fails the check digit.").arg(barcode);
    return {};
}

QString DanishTag::owner() const {
    if (library.isEmpty())
        return country;
    return country.isEmpty() ? library : country + u'-' + library;
}

// CRC-16 with polynomial x^16 + x^12 + x^5 + 1, starting at FFFF, as the
// Danish data model's Annex D computes it.
quint16 danishCrc(const QByteArray &bytes) {
    quint16 crc = 0xffff;
    for (const char byte : bytes) {
        crc ^= quint16(quint8(byte)) << 8;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 0x8000) ? quint16((crc << 1) ^ 0x1021) : quint16(crc << 1);
    }
    return crc;
}

std::optional<DanishTag> decodeDanish(const QByteArray &memory) {
    if (memory.size() < 32)
        return std::nullopt;
    for (const bool reversed : {false, true}) {
        const QByteArray bytes = reversed ? reversedBlocks(memory) : memory;
        // The CRC covers 34 bytes; a 32-byte tag counts the last two as zero.
        QList<QByteArray> blocks;
        if (bytes.size() >= 34)
            blocks.append(bytes.left(34));
        blocks.append(bytes.left(32) + QByteArray(2, '\0'));
        for (const QByteArray &block : blocks) {
            const quint16 stored = quint16(quint8(block[19]) | quint8(block[20]) << 8);
            if (danishCrc(block.left(19) + block.mid(21)) != stored || !plausibleDanishHeader(block, false))
                continue;
            DanishTag tag;
            tag.versionUsage = quint8(block[0]);
            tag.parts = quint8(block[1]);
            tag.partNumber = quint8(block[2]);
            tag.reversedBlocks = reversed;
            const QByteArray id = block.mid(3, 16);
            if (id[0] == 1) {
                tag.itemIdInExtension = true;
            } else {
                const QString text = QString::fromUtf8(beforeZero(id)).trimmed();
                if (!printableText(text))
                    return std::nullopt;
                tag.itemId = text;
            }
            tag.country = QString::fromLatin1(beforeZero(block.mid(21, 2)));
            QByteArray library = beforeZero(block.mid(23, 11));
            // 01: the code is in an extension block; 02 and 03: a national or
            // local code rather than an ISIL.
            if (!library.isEmpty() && quint8(library[0]) <= 3)
                library = library[0] == 1 ? QByteArray() : library.mid(1);
            tag.library = QString::fromUtf8(library).trimmed();
            if (!printableText(tag.library))
                tag.library.clear();
            return tag;
        }
    }
    return std::nullopt;
}

QByteArray encodeDanish(const QString &itemId, const QString &country, const QString &library, quint8 versionUsage,
                        int parts, int partNumber) {
    QByteArray block(34, '\0');
    block[0] = char(versionUsage);
    block[1] = char(parts);
    block[2] = char(partNumber);
    const QByteArray id = itemId.toUtf8().left(16);
    block.replace(3, id.size(), id);
    const QByteArray land = country.toLatin1().left(2);
    block.replace(21, land.size(), land);
    const QByteArray code = library.toUtf8().left(11);
    block.replace(23, code.size(), code);
    const quint16 crc = danishCrc(block.left(19) + block.mid(21));
    block[19] = char(crc & 0xff);
    block[20] = char(crc >> 8);
    return block;
}

bool mayNeedMoreBlocks(const QByteArray &memory) {
    if (memory.size() != 32 || decodeDanish(memory))
        return false;
    for (const bool reversed : {false, true})
        if (plausibleDanishHeader(reversed ? reversedBlocks(memory) : memory, true))
            return true;
    return false;
}

std::optional<ThreeMTag> decodeThreeM(const QByteArray &memory) {
    if (memory.size() < 24 || quint8(memory[0]) != 0x04 || memory[2] != 0)
        return std::nullopt;
    ThreeMTag tag;
    tag.itemInSet = quint8(memory[1]) >> 4;
    tag.setSize = quint8(memory[1]) & 0x0f;
    // 1 of 1 and so on; tools that leave the set out write 00.
    const bool noSet = tag.itemInSet == 0 && tag.setSize == 0;
    if (!noSet && (tag.itemInSet < 1 || tag.itemInSet > tag.setSize))
        return std::nullopt;
    if (noSet)
        tag.itemInSet = tag.setSize = 1;
    tag.itemType = quint8(memory[3]);
    // No checksum, so the text must be clean: printable, then only zeros.
    const QByteArray field = memory.mid(4, 16);
    const QByteArray text = beforeZero(field);
    if (!printableAscii(text) || !allZero(field.mid(text.size())))
        return std::nullopt;
    tag.itemId = QString::fromLatin1(text).trimmed();
    if (tag.itemId.isEmpty())
        return std::nullopt;
    const quint32 word = quint32(quint8(memory[20])) << 24 | quint32(quint8(memory[21])) << 16
                       | quint32(quint8(memory[22])) << 8 | quint8(memory[23]);
    tag.branch = int(word >> 20);
    tag.library = int(word & 0xfffff);
    return tag;
}

QByteArray encodeThreeM(const QString &itemId, int itemInSet, int setSize, int itemType) {
    QByteArray memory(32, '\0');
    memory[0] = 0x04;
    memory[1] = char((itemInSet & 0x0f) << 4 | (setSize & 0x0f));
    memory[3] = char(itemType);
    const QByteArray text = itemId.toLatin1().left(16);
    memory.replace(4, text.size(), text);
    return memory;
}

bool isThreeMBlank(const QByteArray &memory) {
    return memory.size() >= 24 && memory.left(24) == QByteArray(24, '\x55');
}

QString threeMItemType(int type) {
    switch (type) {
    case 0: return tr("other");
    case 1: return tr("book");
    case 2: return tr("magazine");
    case 3: return tr("bound journal");
    case 4: return tr("audio tape");
    case 5: return tr("video");
    case 6: return tr("CD or CD-ROM");
    case 7: return tr("diskette");
    case 8: return tr("book with diskette");
    case 9: return tr("book with CD");
    case 13: return tr("book with audio tape");
    default: return tr("type %1").arg(type);
    }
}

std::optional<QString> decodePlainText(const QByteArray &memory) {
    const auto end = memory.indexOf('\0');
    if (end < 4 || end > 32)
        return std::nullopt;
    const auto alnum = [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    const QByteArray text = memory.left(end);
    if (!alnum(text[0]))
        return std::nullopt;
    for (const char c : text)
        if (!alnum(c) && c != '-' && c != '.')
            return std::nullopt;
    return QString::fromLatin1(text);
}

std::optional<QString> decodeItg16(const QByteArray &memory, const QList<int> &headers) {
    if (memory.size() < 20 || !headers.contains(quint8(memory[0])))
        return std::nullopt;
    QByteArray text = memory.mid(4, 16);
    if (const auto end = text.indexOf('\0'); end >= 0)
        text.truncate(end);
    for (const char c : text)
        if (quint8(c) < 0x20 || quint8(c) > 0x7e)
            return std::nullopt;
    const QString id = QString::fromLatin1(text).trimmed();
    if (id.isEmpty())
        return std::nullopt;
    return id;
}

QByteArray encodeItg16(const QString &itemId, int header) {
    QByteArray memory(32, '\0');
    memory[0] = char(header);
    const QByteArray text = itemId.toLatin1().left(16);
    memory.replace(4, text.size(), text);
    return memory;
}

QList<TechLogicCandidate> techLogicCandidates(const QByteArray &memory, int padToLength) {
    QList<TechLogicCandidate> candidates;
    if (memory.size() < 20 || !allZero(memory.left(12)))
        return candidates;
    const QByteArray raw = memory.mid(12, 8);
    if (allZero(raw))
        return candidates;
    quint64 d[8];
    for (int i = 0; i < 8; ++i)
        d[i] = quint8(raw[i]);
    for (const bool seven : {false, true}) {
        quint64 value = 0;
        if (seven) {
            if (d[3])
                continue;
            value = d[4] | d[5] << 8 | d[6] << 16 | d[7] << 24 | d[0] << 32 | d[1] << 40 | d[2] << 48;
        } else {
            if (d[0] || (d[1] & 0xf0))
                continue;
            value = d[7] | d[6] << 8 | d[5] << 16 | d[4] << 24 | d[3] << 32 | d[2] << 40 | (d[1] & 0x0f) << 48;
        }
        if (!value)
            continue;
        candidates.append({leftPadded(QString::number(value), {}, padToLength), seven, false});
        if (const QChar last = finalCharacter(int(value & 0x3f)); !last.isNull() && (value >> 6))
            candidates.append({leftPadded(QString::number(value >> 6), last, padToLength), seven, true});
    }
    return candidates;
}

QByteArray encodeTechLogic(const QString &barcode, bool sevenBytes, bool finalCharacter) {
    QByteArray memory(32, '\0');
    quint64 value = 0;
    if (finalCharacter) {
        value = barcode.chopped(1).toULongLong() << 6 | quint64(finalCharacterCode(barcode.back()));
    } else {
        value = barcode.toULongLong();
    }
    auto byte = [&](int shift) { return char((value >> shift) & 0xff); };
    char *d = memory.data() + 12;
    if (sevenBytes) {
        d[4] = byte(0); d[5] = byte(8); d[6] = byte(16); d[7] = byte(24);
        d[0] = byte(32); d[1] = byte(40); d[2] = byte(48); d[3] = 0;
    } else {
        d[7] = byte(0); d[6] = byte(8); d[5] = byte(16); d[4] = byte(24);
        d[3] = byte(32); d[2] = byte(40); d[1] = char((value >> 48) & 0x0f); d[0] = 0;
    }
    return memory;
}

namespace compaction {

std::optional<QByteArray> encode(Scheme scheme, const QString &text) {
    if (text.isEmpty())
        return std::nullopt;
    BitWriter bits;
    switch (scheme) {
    case Integer: {
        if (!allDigits(text) || text.size() > 19 || (text.size() > 1 && text.front() == u'0'))
            return std::nullopt;
        quint64 value = text.toULongLong();
        QByteArray out;
        do {
            out.prepend(char(value & 0xff));
            value >>= 8;
        } while (value);
        return out;
    }
    case Numeric: {
        if (!allDigits(text))
            return std::nullopt;
        QByteArray out;
        for (int i = 0; i < text.size(); i += 2) {
            const int high = text.at(i).unicode() - u'0';
            const int low = i + 1 < text.size() ? text.at(i + 1).unicode() - u'0' : 0x0f;
            out.append(char(high << 4 | low));
        }
        return out;
    }
    case FiveBit:
        for (const QChar c : text) {
            if (c.unicode() < 0x41 || c.unicode() > 0x5f)
                return std::nullopt;
            bits.add(c.unicode() & 0x1fu, 5);
        }
        return bits.finish();
    case SixBit:
        if (text.back() == u' ')
            return std::nullopt;
        for (const QChar c : text) {
            if (c.unicode() < 0x20 || c.unicode() > 0x5f)
                return std::nullopt;
            bits.add(c.unicode() & 0x3fu, 6);
        }
        if (bits.pending())
            bits.add(true);
        return bits.finish();
    case SevenBit:
        for (const QChar c : text) {
            if (c.unicode() > 0x7e)
                return std::nullopt;
            bits.add(c.unicode(), 7);
        }
        while (bits.pending())
            bits.add(true);
        return bits.finish();
    case Octets:
        for (const QChar c : text)
            if (c.unicode() > 0x7e)
                return std::nullopt;
        return text.toLatin1();
    case Utf8:
        return text.toUtf8();
    case ApplicationDefined:
        break;
    }
    return std::nullopt;
}

std::optional<QString> decode(Scheme scheme, const QByteArray &data) {
    if (data.isEmpty())
        return std::nullopt;
    QString out;
    BitReader bits(data);
    switch (scheme) {
    case Integer: {
        if (data.size() > 8)
            return std::nullopt;
        quint64 value = 0;
        for (const char b : data)
            value = value << 8 | quint8(b);
        return QString::number(value);
    }
    case Numeric:
        for (const char b : data) {
            const int high = quint8(b) >> 4, low = quint8(b) & 0x0f;
            if (high == 0x0f)
                break;
            if (high > 9)
                return std::nullopt;
            out.append(QChar(u'0' + high));
            if (low == 0x0f)
                break;
            if (low > 9)
                return std::nullopt;
            out.append(QChar(u'0' + low));
        }
        break;
    case FiveBit:
        while (bits.remaining() >= 5) {
            const quint32 v = bits.take(5);
            if (!v)
                break;
            out.append(QChar(char16_t(v | 0x40)));
        }
        break;
    case SixBit:
        while (bits.remaining() >= 6) {
            const quint32 v = bits.take(6);
            out.append(QChar(char16_t(v & 0x20 ? v : v | 0x40)));
        }
        while (out.endsWith(u' '))
            out.chop(1);
        break;
    case SevenBit:
        while (bits.remaining() >= 7) {
            const quint32 v = bits.take(7);
            if (v == 0x7f)
                break;
            out.append(QChar(char16_t(v)));
        }
        break;
    case Octets:
    case ApplicationDefined:
        return QString::fromLatin1(data);
    case Utf8:
        return QString::fromUtf8(data);
    }
    if (out.isEmpty())
        return std::nullopt;
    return out;
}

// The scheme that stores the text in the fewest bytes, as ISO/IEC 15962's
// automatic compaction does; ties go to the earlier, more specific scheme.
Scheme choose(const QString &text) {
    Scheme best = Utf8;
    qsizetype bestSize = text.toUtf8().size() + 1;
    for (const Scheme scheme : {Integer, Numeric, FiveBit, SixBit, SevenBit, Octets}) {
        if (const auto bytes = encode(scheme, text); bytes && bytes->size() < bestSize) {
            best = scheme;
            bestSize = bytes->size();
        }
    }
    return best;
}

std::optional<QByteArray> encodeIsil(const QString &isil) {
    if (!validIsil(isil))
        return std::nullopt;
    BitWriter bits;
    char set = 'u';
    for (int i = 0; i < isil.size(); ++i) {
        const QChar c = isil.at(i);
        const QString sets = isilSets(c);
        if (sets.contains(QLatin1Char(set))) {
            isilPut(bits, c, set);
            continue;
        }
        const char target = sets.at(0).toLatin1();
        const bool last = i + 1 == isil.size();
        // One character in another set is shifted; a run of them latches.
        if (last || isilSets(isil.at(i + 1)).contains(QLatin1Char(set))) {
            bits.add(isilShift(set, target));
            isilPut(bits, c, target);
        } else {
            bits.add(isilLatch(set, target));
            set = target;
            isilPut(bits, c, set);
        }
    }
    while (bits.pending())
        bits.add(true);
    return bits.finish();
}

std::optional<QString> decodeIsil(const QByteArray &data) {
    BitReader bits(data);
    QString out;
    char set = 'u', shiftedFrom = 0;
    auto put = [&](QChar c) {
        out.append(c);
        if (shiftedFrom) {
            set = shiftedFrom;
            shiftedFrom = 0;
        }
    };
    while (true) {
        const int width = set == 'd' ? 4 : 5;
        if (bits.remaining() < width)
            break;
        const quint32 v = bits.take(width);
        if (set == 'd') {
            if (v <= 9)
                put(QChar(u'0' + v));
            else if (v == 10)
                put(u'-');
            else if (v == 11)
                put(u':');
            else if (v == 12 || v == 14)
                set = v == 12 ? 'u' : 'l';
            else {
                shiftedFrom = set;
                set = v == 13 ? 'u' : 'l';
            }
            continue;
        }
        const char other = set == 'u' ? 'l' : 'u';
        if (v == 0)
            put(u'-');
        else if (v <= 26)
            put(QChar((set == 'u' ? u'A' : u'a') + v - 1));
        else if (v == 27)
            put(set == 'u' ? u':' : u'/');
        else if (v == 28 || v == 30)
            set = v == 28 ? other : 'd';
        else {
            shiftedFrom = set;
            set = v == 29 ? other : 'd';
        }
    }
    if (out.isEmpty())
        return std::nullopt;
    return out;
}

} // namespace compaction

bool validIsil(const QString &isil) {
    if (isil.isEmpty() || isil.size() > 16)
        return false;
    for (const QChar c : isil)
        if (isilSets(c).isEmpty())
            return false;
    return true;
}

QByteArray encodeIso28560(const QString &itemId, const QString &ownerInstitution, QString *error) {
    const QString id = itemId.trimmed();
    const QString isil = ownerInstitution.trimmed();
    auto fail = [&](const QString &message) {
        if (error)
            *error = message;
        return QByteArray();
    };
    if (id.isEmpty())
        return fail(tr("There is no item ID to write."));
    const auto scheme = compaction::choose(id);
    const auto data = compaction::encode(scheme, id);
    if (!data || data->size() > 255)
        return fail(tr("Item ID %1 can't be encoded.").arg(id));
    QByteArray out = dataSet(1, scheme, *data);
    if (!isil.isEmpty()) {
        const auto owner = compaction::encodeIsil(isil);
        if (!owner)
            return fail(tr("%1 isn't a valid ISIL.").arg(isil));
        // Content parameter: one bit per data element from relative-OID 3 on,
        // most significant bit first. Only the owner institution follows.
        out += dataSet(2, compaction::ApplicationDefined, QByteArray(1, char(0x80)));
        out += dataSet(3, compaction::ApplicationDefined, *owner);
    }
    return out;
}

bool afiOnOff(Format format) { return format == Format::Itg16 || format == Format::TechLogic; }

bool afiOnLoan(quint8 afi, quint8 settingOnLoan, Format format) {
    // On other tags 00 means no AFI was set, and 01 is no library's value.
    if (afiOnOff(format) && (afi == AfiSecurityOn || afi == AfiSecurityOff))
        return afi == AfiSecurityOff;
    static const QList<quint8> known{0x9D, 0xC2, 0x91, 0xDA};
    return afi == settingOnLoan || known.contains(afi);
}

QString isoElementName(int oid) {
    switch (oid) {
    case 1: return tr("Primary item identifier");
    case 2: return tr("Content parameter");
    case 3: return tr("Owner institution (ISIL)");
    case 4: return tr("Set information");
    case 5: return tr("Type of usage");
    case 6: return tr("Shelf location");
    case 7: return tr("ONIX media format");
    case 8: return tr("MARC media format");
    case 9: return tr("Supplier identifier");
    case 10: return tr("Order number");
    case 11: return tr("ILL borrowing institution (ISIL)");
    case 12: return tr("ILL borrowing transaction number");
    case 13: return tr("GS1 product identifier");
    case 14: return tr("Alternative unique item identifier");
    case 15: return tr("Local data A");
    case 16: return tr("Local data B");
    case 17: return tr("Title");
    case 18: return tr("Product identifier local");
    case 19: return tr("Media format (other)");
    case 20: return tr("Supply chain stage");
    case 21: return tr("Supplier invoice number");
    case 22: return tr("Alternative item identifier");
    case 23: return tr("Alternative owner institution");
    case 24: return tr("Subsidiary of an owner institution");
    case 25: return tr("Alternative ILL borrowing institution");
    case 26: return tr("Local data C");
    default: return tr("Element %1 (not defined)").arg(oid);
    }
}

QString compactionName(int scheme) {
    switch (scheme) {
    case compaction::ApplicationDefined: return tr("application-defined");
    case compaction::Integer: return tr("integer");
    case compaction::Numeric: return tr("numeric");
    case compaction::FiveBit: return tr("5-bit code");
    case compaction::SixBit: return tr("6-bit code");
    case compaction::SevenBit: return tr("7-bit code");
    case compaction::Octets: return tr("octet string");
    default: return tr("UTF-8");
    }
}

std::optional<IsoTag> decodeIso28560(const QByteArray &memory, QString *error) {
    auto fail = [&](const QString &message) -> std::optional<IsoTag> {
        if (error)
            *error = message;
        return std::nullopt;
    };
    IsoTag tag;
    qsizetype pos = 0;
    const qsizetype size = memory.size();
    while (pos < size) {
        const quint8 precursor = quint8(memory[pos]);
        if (!precursor)
            break;
        const qsizetype start = pos++;
        const auto scheme = compaction::Scheme((precursor >> 4) & 7);
        int oid = precursor & 0x0f;
        bool ok = true;
        if (oid == 15) {
            ok = pos < size;
            if (ok)
                oid = 15 + quint8(memory[pos++]);
        }
        int padding = 0;
        if (ok && (precursor & 0x80)) {
            ok = pos < size;
            if (ok)
                padding = quint8(memory[pos++]);
        }
        int length = 0;
        if (ok) {
            ok = pos < size;
            if (ok)
                length = quint8(memory[pos++]);
        }
        ok = ok && length > 0 && pos + length <= size;
        if (!tag.elements) {
            if (oid != 1)
                return fail(tr("The first data element isn't a primary item identifier."));
            if (!ok)
                return fail(tr("The primary item identifier runs past the data read."));
        } else if (!ok) {
            // Data beyond what was read; the item ID is what matters here.
            tag.length = int(start);
            tag.unfinished = tr("The data element at byte %1 runs past the data read.").arg(start);
            return tag;
        }
        const QByteArray data = memory.mid(pos, length);
        pos += length + padding;
        IsoElement element{oid, int(scheme), int(start), int(qMin(pos, size) - start), data, {}};
        if (scheme == compaction::ApplicationDefined && (oid == 3 || oid == 11))
            element.text = compaction::decodeIsil(data).value_or(QString());
        else if (oid == 2 || oid == 5 || scheme == compaction::ApplicationDefined)
            element.text = hex(data);  // a bit map, a code, or the application's own encoding
        else if (const auto text = compaction::decode(scheme, data); text && printableText(*text))
            element.text = *text;
        if (element.text.isEmpty())
            element.text = hex(data);
        tag.elementList.append(element);
        if (oid == 1) {
            const auto text = compaction::decode(scheme, data);
            if (!text || text->isEmpty())
                return fail(tr("The primary item identifier can't be decoded."));
            for (const QChar c : *text)
                if (c.unicode() < 0x20 || c.unicode() > 0x7e)
                    return fail(tr("The primary item identifier isn't printable text."));
            tag.itemId = *text;
        } else if (oid == 3) {
            const auto text = scheme == compaction::ApplicationDefined ? compaction::decodeIsil(data)
                                                                       : compaction::decode(scheme, data);
            tag.ownerInstitution = text.value_or(QString());
        }
        ++tag.elements;
        tag.length = int(qMin(pos, size));
    }
    if (!tag.elements)
        return fail(tr("The tag holds no ISO 28560-2 data."));
    return tag;
}

Reading identify(const QByteArray &memory, const DecodeSettings &settings) {
    Reading reading;
    if (allZero(memory) || isThreeMBlank(memory)) {
        reading.format = Format::Blank;
        reading.detail = allZero(memory) ? tr("All bytes read are zero.") : tr("3M factory blank (55 in every byte).");
        reading.problem = tr("The tag is blank, so there's nothing to convert.");
        return reading;
    }
    // Before ISO 28560-2: a Danish block can start like ISO data, and its CRC
    // makes the match certain.
    if (const auto danish = decodeDanish(memory)) {
        reading.format = Format::Danish;
        reading.itemId = danish->itemId;
        reading.ownerInstitution = danish->owner();
        QStringList notes{tr("Danish data model / ISO 28560-3")};
        if (!danish->owner().isEmpty())
            notes << tr("owner %1").arg(danish->owner());
        if (danish->parts > 1)
            notes << tr("part %1 of %2").arg(danish->partNumber).arg(danish->parts);
        if (danish->reversedBlocks)
            notes << tr("blocks stored back to front");
        reading.detail = notes.join(QStringLiteral(", "));
        if (danish->patronCard()) {
            reading.itemId.clear();
            reading.problem = tr("This is a patron card, not an item.");
        } else if (!settings.danish) {
            reading.problem = tr("Danish data model conversion is turned off in Settings.");
        } else if (danish->itemIdInExtension) {
            reading.problem = tr("The item ID is in an extension block, which STACKS doesn't read.");
        } else if (danish->itemId.isEmpty()) {
            reading.problem = tr("The tag has no item ID yet.");
        } else {
            reading.problem = barcodeProblem(danish->itemId, settings.rules);
        }
        return reading;
    }
    if (const auto iso = decodeIso28560(memory)) {
        reading.format = Format::Iso28560;
        reading.itemId = iso->itemId;
        reading.ownerInstitution = iso->ownerInstitution;
        reading.detail = iso->ownerInstitution.isEmpty()
            ? tr("ISO 28560-2")
            : tr("ISO 28560-2, owner institution %1").arg(iso->ownerInstitution);
        return reading;
    }
    if (const auto threeM = decodeThreeM(memory)) {
        reading.format = Format::ThreeM;
        reading.itemId = threeM->itemId;
        QStringList notes{tr("3M alphanumeric, %1").arg(threeMItemType(threeM->itemType))};
        if (threeM->setSize > 1)
            notes << tr("item %1 of %2").arg(threeM->itemInSet).arg(threeM->setSize);
        if (threeM->library || threeM->branch)
            notes << tr("library %1, branch %2").arg(threeM->library).arg(threeM->branch);
        reading.detail = notes.join(QStringLiteral(", "));
        reading.problem = settings.threeM ? barcodeProblem(threeM->itemId, settings.rules)
                                          : tr("3M conversion is turned off in Settings.");
        return reading;
    }
    if (const auto id = decodeItg16(memory, settings.itgHeaders)) {
        reading.format = Format::Itg16;
        reading.itemId = *id;
        reading.detail = tr("ITG 16, header byte %1").arg(hex(memory.left(1)));
        if (!settings.itg16)
            reading.problem = tr("ITG 16 conversion is turned off in Settings.");
        else
            reading.problem = barcodeProblem(*id, settings.rules);
        return reading;
    }

    QList<TechLogicCandidate> candidates;
    for (const auto &candidate : techLogicCandidates(memory, settings.rules.length)) {
        const bool layoutMatches = settings.techLogicLayout == TechLogicLayout::Auto
            || (settings.techLogicLayout == TechLogicLayout::SevenBytes) == candidate.sevenBytes;
        const bool finalMatches = settings.finalCharacter == FinalCharacter::Auto
            || (settings.finalCharacter == FinalCharacter::On) == candidate.finalCharacter;
        if (layoutMatches && finalMatches)
            candidates.append(candidate);
    }
    if (!techLogicCandidates(memory).isEmpty()) {
        reading.format = Format::TechLogic;
        auto describe = [](const TechLogicCandidate &c) {
            return (c.sevenBytes ? tr("Tech Logic, 7-byte layout") : tr("Tech Logic, 6.5-byte layout"))
                + (c.finalCharacter ? tr(" with final character") : QString());
        };
        if (!settings.techLogic) {
            reading.problem = tr("Tech Logic conversion is turned off in Settings.");
            return reading;
        }
        if (candidates.isEmpty()) {
            reading.problem = tr("The Tech Logic bytes don't fit the layout chosen in Settings.");
            return reading;
        }
        QList<TechLogicCandidate> passing;
        QSet<QString> distinct;
        for (const auto &candidate : candidates) {
            if (barcodeProblem(candidate.itemId, settings.rules).isEmpty()) {
                passing.append(candidate);
                distinct.insert(candidate.itemId);
            }
        }
        if (distinct.size() == 1) {
            reading.itemId = passing.first().itemId;
            reading.detail = describe(passing.first());
        } else if (distinct.size() > 1) {
            QStringList ids(distinct.cbegin(), distinct.cend());
            ids.sort();
            reading.problem = tr("The Tech Logic data reads as more than one valid barcode (%1). "
                                 "Choose the layout in Settings → Tag formats.").arg(ids.join(tr(" or ")));
        } else if (candidates.size() == 1) {
            reading.itemId = candidates.first().itemId;
            reading.detail = describe(candidates.first());
            reading.problem = barcodeProblem(reading.itemId, settings.rules);
        } else {
            QStringList ids;
            for (const auto &candidate : candidates)
                if (!ids.contains(candidate.itemId))
                    ids.append(candidate.itemId);
            reading.problem = tr("None of the Tech Logic readings (%1) match the barcode rules.").arg(ids.join(tr(", ")));
        }
        return reading;
    }

    // Last: the weakest sign, so only an ID that passes the barcode rules
    // counts; anything else stays unknown.
    if (const auto text = decodePlainText(memory); text && barcodeProblem(*text, settings.rules).isEmpty()) {
        reading.format = Format::PlainText;
        reading.itemId = *text;
        reading.detail = tr("Plain text item ID from byte 0");
        if (!settings.plainText)
            reading.problem = tr("Plain text conversion is turned off in Settings.");
        return reading;
    }

    reading.format = Format::Unknown;
    reading.detail = tr("First bytes: %1").arg(hex(memory.left(20)));
    reading.problem = tr("STACKS doesn't recognize this tag's data format.");
    return reading;
}

} // namespace tags
