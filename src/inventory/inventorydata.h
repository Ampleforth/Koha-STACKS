#pragma once

#include "tagformats.h"

#include <QCoreApplication>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// The data an inventory runs on: the items pulled from Koha once, what the
// pull covered, and the checks that sort scanned and unscanned items into
// lists. Nothing here talks to Koha.
namespace inventory {

// One Koha item as pulled for an inventory (GET /api/v1/items with the
// biblio and +strings embeds): what the lists and CSV files show and the
// statuses the problem checks use.
// Names for the codes and numbers in Koha's item records: by item field
// ("location", "lost_status", ...), then by value.
using Labels = QHash<QString, QHash<QString, QString>>;

struct Item {
    qint64 itemId = 0;
    qint64 biblioId = 0;
    QString barcode;
    QString title;
    QString author;
    QString callNumber;
    QString callNumberSort;
    QString copyNumber;
    QString volume; // enumeration/chronology
    QString homeLibrary, homeLibraryName;
    QString holdingLibrary, holdingLibraryName;
    QString location, locationName;
    QString permanentLocation, permanentLocationName;
    QString collection, collectionName;
    QString itemType, itemTypeName;
    QString dueDate; // set while checked out
    QString lastSeen;
    int withdrawn = 0;
    QString withdrawnName;
    int lost = 0;
    QString lostName;
    int damaged = 0;
    QString damagedName;
    int notForLoan = 0;
    QString notForLoanName;
    int restricted = 0;
    QString restrictedName;
    // Whether Koha holds extra 952 subfields for the item (its
    // extended_subfields): 1 yes, 0 no, -1 unknown (an older saved report).
    // Koha's item update erases them, so Last seen isn't updated for these.
    int extendedSubfields = -1;

    // Names for codes and statuses come from the item's _strings when Koha
    // embedded them, otherwise from `labels`.
    static Item fromKoha(const QJsonObject &json, const QHash<QString, QHash<QString, QString>> &labels = {});
    static Item fromJson(const QJsonObject &json);
    QJsonObject toJson() const;
};

// Barcodes compare without surrounding spaces and case.
QString normalizeBarcode(const QString &barcode);

// What one pull from Koha covered. Library, locations, collection and item
// type are sent to Koha as the filter; the call number range is applied here,
// so items outside it are known when they turn up on the shelf.
struct Scope {
    QString library, libraryName;
    bool byHoldingLibrary = false; // match items by current library instead of home library
    QStringList locations, locationNames;
    QString collection, collectionName;
    QString itemType, itemTypeName;
    QString callNumberFrom, callNumberTo;
    QString pulledAt; // ISO date and time

    static Scope fromMap(const QVariantMap &map);
    QVariantMap toMap() const;
    static Scope fromJson(const QJsonObject &json) { return fromMap(json.toVariantMap()); }
    QJsonObject toJson() const { return QJsonObject::fromVariantMap(toMap()); }

    // The q filter for /api/v1/items, without paging.
    QJsonObject kohaFilter() const;
    bool hasCallNumberRange() const { return !callNumberFrom.isEmpty() || !callNumberTo.isEmpty(); }
    // Letter by letter, ignoring case and repeated spaces; a call number that
    // starts with the "to" value is inside the range (FIC C covers FIC CLARK).
    bool inCallNumberRange(const QString &callNumber) const;
    QString describe() const;
};

// Which Koha statuses make a scanned item a problem. Settings keys are
// "problem" + the capitalised name (problemWithdrawn, ...).
struct Rules {
    bool withdrawn = true;
    bool lost = true;
    bool checkedOut = true;
    bool damaged = true;
    bool notForLoan = false;
    bool restricted = false;
    bool otherLibrary = true;
    bool outOfRange = true;
    bool temporaryLocation = false;
    // The tag's AFI says "on loan" but Koha says the item isn't checked out,
    // so the security gates wouldn't alarm.
    bool security = true;
    quint8 afiLoan = 0xC2; // Settings → ISO output, AFI on loan

    static Rules fromMap(const QVariantMap &settings);
    static QVariantMap defaults();
};

// Why an item found on the shelf needs attention; empty when it doesn't.
QStringList problems(const Item &item, const Scope &scope, const Rules &rules);
// The tag's security disagreeing with Koha; empty when it agrees, when the
// rule is off, or when the AFI wasn't read (afi < 0). The tag's format says
// what its AFI means (on ITG 16 and Tech Logic tags 00 is security off).
QString securityProblem(const Item &item, int afi, tags::Format format, const Rules &rules);
// Whether Koha says the item should be on these shelves: in the call number
// range, at this library, not checked out, lost, withdrawn or on order.
bool expectedOnShelf(const Item &item, const Scope &scope);
// Shelf order: Koha's call number sort key, then the call number and barcode.
bool shelfOrder(const Item &a, const Item &b);

// CSV with a header row, quoting fields that need it.
QString csvField(const QString &value);
QString csvLine(const QStringList &fields);

} // namespace inventory
