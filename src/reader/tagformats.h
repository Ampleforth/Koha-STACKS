#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <optional>

// The legacy library tag layouts Tag Magic reads (ITG 16 and Tech Logic Item)
// and ISO 28560-2, the layout it writes. Memory is always in tag order: byte 0
// is the first byte of block 0 as ISO 15693 numbers it.
namespace tags {

enum class Format { Unknown, Blank, Iso28560, Itg16, TechLogic };
QString formatName(Format format);
QString formatKey(Format format);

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
    QString ownerInstitution; // ISO 28560-2 tags only
    QString detail;           // how the tag was decoded
    QString problem;          // why it can't be converted; empty when it can
};

Reading identify(const QByteArray &memory, const DecodeSettings &settings);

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
struct IsoTag {
    QString itemId;
    QString ownerInstitution;
    int elements = 0;
    int length = 0; // bytes used, without the terminating zero
};
std::optional<IsoTag> decodeIso28560(const QByteArray &memory, QString *error = nullptr);
QByteArray encodeIso28560(const QString &itemId, const QString &ownerInstitution, QString *error = nullptr);
bool validIsil(const QString &isil);

constexpr quint8 IsoDsfid = 0x06;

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
