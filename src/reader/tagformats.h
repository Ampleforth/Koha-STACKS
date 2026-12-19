#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <optional>

// The library tag layouts STACKS reads (the Danish data model and ISO
// 28560-3, 3M alphanumeric, ITG 16, Tech Logic Item and plain text) and ISO
// 28560-2, the layout it writes. Memory is always in tag order: byte 0 is the
// first byte of block 0 as ISO 15693 numbers it.
namespace tags {

enum class Format { Unknown, Blank, Iso28560, Itg16, TechLogic, Danish, ThreeM, PlainText };
QString formatName(Format format);
QString formatKey(Format format);
// The format a formatName() or formatKey() stands for; Unknown for other text.
Format formatFromName(const QString &name);
Format formatFromKey(const QString &key);

// What a library barcode looks like, used to accept a decoded item ID and to
// pick between Tech Logic layouts that decode the same bytes differently.
struct BarcodeRules {
    int length = 14;        // 0 accepts any length
    QString prefix;         // empty accepts any prefix
    bool checkDigit = true; // last digit is the library mod-10 check digit
};

bool checkDigitValid(const QString &barcode);
QChar checkDigitFor(const QString &body);
QString barcodeProblem(const QString &barcode, const BarcodeRules &rules);

enum class TechLogicLayout { Auto, SixAndHalfBytes, SevenBytes };
enum class FinalCharacter { Auto, On, Off };

struct DecodeSettings {
    bool danish = true;
    bool threeM = true;
    bool plainText = true;
    bool itg16 = true;
    QList<int> itgHeaders{0x00, 0x10, 0x16};
    bool techLogic = true;
    TechLogicLayout techLogicLayout = TechLogicLayout::Auto;
    FinalCharacter finalCharacter = FinalCharacter::Auto;
    BarcodeRules rules;
};

struct Reading {
    Format format = Format::Unknown;
    QString itemId;
    QString ownerInstitution; // ISO 28560-2 and Danish tags
    QString detail;           // how the tag was decoded
    QString problem;          // why it can't be converted; empty when it can
};

Reading identify(const QByteArray &memory, const DecodeSettings &settings);

// Danish data model ("RFID Data model for libraries", Danish Standards, 2005),
// the source of ISO 28560-3's basic block: byte 0 holds the version and the
// type of usage (vendors disagree on which nibble is which), then the number
// of parts and this part's number, the primary item ID in bytes 3-18, a CRC in
// bytes 19-20, the owner library's country in 21-22 and its code in 23-33
// (23-31 on 32-byte tags). The CRC makes a match certain, so both nibble
// orders and blocks stored back to front (as some vendors write them) are
// accepted.
struct DanishTag {
    QString itemId;          // empty when the tag has none yet
    quint8 versionUsage = 0; // byte 0 as stored
    int parts = 1;
    int partNumber = 1;
    QString country;
    QString library;         // owner library code, without the country
    bool itemIdInExtension = false;
    bool reversedBlocks = false;
    bool patronCard() const { return versionUsage == 0x18 || versionUsage == 0x81; }
    bool discarded() const { return versionUsage == 0x17 || versionUsage == 0x71; }
    QString owner() const; // "DK-710100", or the library code alone
};
quint16 danishCrc(const QByteArray &bytes);
std::optional<DanishTag> decodeDanish(const QByteArray &memory);
// 34 bytes; the last two are zero when the library code fits a 32-byte tag.
QByteArray encodeDanish(const QString &itemId, const QString &country, const QString &library, quint8 versionUsage = 0x11,
                        int parts = 1, int partNumber = 1);
// Eight blocks read and they look like a Danish basic block whose CRC needs
// bytes 32-33: read one more block before deciding.
bool mayNeedMoreBlocks(const QByteArray &memory);

// 3M alphanumeric, as Biblio::RFID::RFID501 documents it: byte 0 is 04, byte 1
// this item's number in its set (high nibble) and the set's size (low), byte
// 2 is 00, byte 3 the item type, bytes 4-19 the item ID as text, then a 12-bit
// branch and a 20-bit library number. 3M's factory blank is 55 in bytes 0-23.
struct ThreeMTag {
    QString itemId;
    int itemInSet = 1;
    int setSize = 1;
    int itemType = 0;
    int branch = 0;
    int library = 0;
};
std::optional<ThreeMTag> decodeThreeM(const QByteArray &memory);
QByteArray encodeThreeM(const QString &itemId, int itemInSet = 1, int setSize = 1, int itemType = 1);
bool isThreeMBlank(const QByteArray &memory);
QString threeMItemType(int type);

// Plain text: the item ID as ASCII letters and digits from byte 0, ended by a
// zero byte. Only accepted when it matches the barcode rules.
std::optional<QString> decodePlainText(const QByteArray &memory);

// ITG 16: header byte 0, item ID as ASCII in bytes 4-19.
std::optional<QString> decodeItg16(const QByteArray &memory, const QList<int> &headers);
QByteArray encodeItg16(const QString &itemId, int header);

// Tech Logic Item: bytes 0-11 empty, the barcode as a binary number in bytes
// 12-19, in a "7 byte" (word-swapped) or "6.5 byte" layout, optionally with
// the last character in the low 6 bits.
struct TechLogicCandidate {
    QString itemId;
    bool sevenBytes = false;
    bool finalCharacter = false;
};
QList<TechLogicCandidate> techLogicCandidates(const QByteArray &memory, int padToLength = 0);
QByteArray encodeTechLogic(const QString &barcode, bool sevenBytes, bool finalCharacter);

// ISO 28560-2 with the ISO/IEC 15962 no-directory access method: the primary
// item identifier first, then the content parameter and owner institution
// (ISIL) when an ISIL is given. Nothing is locked, so no block alignment.
struct IsoElement {
    int oid = 0;
    int scheme = 0;      // compaction scheme
    int offset = 0;      // of the precursor byte
    int size = 0;        // precursor to the end of the data and padding
    QByteArray data;     // compacted data
    QString text;        // decoded, or the bytes in hex when they don't decode
};
struct IsoTag {
    QString itemId;
    QString ownerInstitution;
    int elements = 0;
    int length = 0; // bytes used, without the terminating zero
    QList<IsoElement> elementList;
    QString unfinished; // why decoding stopped before the terminating zero
};
// "Primary item identifier" and so on, by relative OID (ISO 28560-1).
QString isoElementName(int oid);
QString compactionName(int scheme);
std::optional<IsoTag> decodeIso28560(const QByteArray &memory, QString *error = nullptr);
QByteArray encodeIso28560(const QString &itemId, const QString &ownerInstitution, QString *error = nullptr);
bool validIsil(const QString &isil);

constexpr quint8 IsoDsfid = 0x06;

// ITG 16 and Tech Logic tags keep their security in the AFI as 01 (on) and
// 00 (off), the formats with that pair.
constexpr quint8 AfiSecurityOn = 0x01;
constexpr quint8 AfiSecurityOff = 0x00;
bool afiOnOff(Format format);

// AFI values that mean "on loan" (security off): the library's own setting,
// ISO 28560's C2, 3M's DA and the legacy 9D and 91, and on ITG 16 and Tech
// Logic tags 00. Anything else counts as secured.
bool afiOnLoan(quint8 afi, quint8 settingOnLoan, Format format);

// ISO/IEC 15962 compaction schemes, exposed for the tests.
namespace compaction {
enum Scheme { ApplicationDefined = 0, Integer = 1, Numeric = 2, FiveBit = 3, SixBit = 4, SevenBit = 5, Octets = 6, Utf8 = 7 };
std::optional<QByteArray> encode(Scheme scheme, const QString &text);
std::optional<QString> decode(Scheme scheme, const QByteArray &data);
Scheme choose(const QString &text);
std::optional<QByteArray> encodeIsil(const QString &isil);
std::optional<QString> decodeIsil(const QByteArray &data);
} // namespace compaction

QString hex(const QByteArray &bytes, const QString &separator = QStringLiteral(" "));

} // namespace tags
