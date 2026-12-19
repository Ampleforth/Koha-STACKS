#include "inventorydata.h"

#include "tagformats.h"

#include <QJsonArray>
#include <QRegularExpression>

namespace inventory {

namespace {

QString tr(const char *text) { return QCoreApplication::translate("Inventory", text); }

// MARC titles and names carry their ISBD punctuation ("Title /", "Name, A.").
QString tidy(const QString &text) {
    QString result = text.simplified();
    static const QRegularExpression trailing(QStringLiteral("[\\s/:;,=]+$"));
    result.remove(trailing);
    // A closing full stop, but not one ending an initial ("Smith, J.").
    if (result.size() > 2 && result.endsWith(u'.') && result.at(result.size() - 2).isLower())
        result.chop(1);
    return result;
}

QString jsonText(const QJsonObject &json, const char *key) {
    const QJsonValue value = json.value(QLatin1String(key));
    if (value.isString())
        return value.toString();
    if (value.isDouble())
        return QString::number(value.toDouble(), 'g', 15);
    return {};
}

QString cnKey(const QString &callNumber) { return callNumber.simplified().toUpper(); }

} // namespace

QString normalizeBarcode(const QString &barcode) { return barcode.trimmed().toUpper(); }

Item Item::fromKoha(const QJsonObject &json, const Labels &labels) {
    const QJsonObject strings = json.value("_strings").toObject();
    auto named = [&](const char *field, const QString &value) {
        return value.isEmpty() ? QString() : labels.value(QLatin1String(field)).value(value);
    };
    auto label = [&](const char *key) {
        const QString text = strings.value(QLatin1String(key)).toObject().value("str").toString();
        return text.isEmpty() ? named(key, jsonText(json, key)) : text;
    };
    const QJsonObject biblio = json.value("biblio").toObject();

    Item item;
    item.itemId = json.value("item_id").toInteger();
    item.biblioId = json.value("biblio_id").toInteger();
    item.barcode = jsonText(json, "external_id").trimmed();
    QString title = tidy(jsonText(biblio, "title"));
    if (const QString subtitle = tidy(jsonText(biblio, "subtitle")); !subtitle.isEmpty())
        title += QStringLiteral(": ") + subtitle;
    for (const char *part : {"part_number", "part_name"})
        if (const QString text = tidy(jsonText(biblio, part)); !text.isEmpty())
            title += QStringLiteral(". ") + text;
    item.title = title;
    item.author = tidy(jsonText(biblio, "author"));
    item.callNumber = jsonText(json, "callnumber").trimmed();
    item.callNumberSort = jsonText(json, "call_number_sort");
    item.copyNumber = jsonText(json, "copy_number");
    item.volume = jsonText(json, "serial_issue_number");
    item.homeLibrary = jsonText(json, "home_library_id");
    item.homeLibraryName = label("home_library_id");
    item.holdingLibrary = jsonText(json, "holding_library_id");
    item.holdingLibraryName = label("holding_library_id");
    item.location = jsonText(json, "location");
    item.locationName = label("location");
    item.permanentLocation = jsonText(json, "permanent_location");
    item.permanentLocationName = item.permanentLocation == item.location ? item.locationName
                                                                         : named("location", item.permanentLocation);
    item.collection = jsonText(json, "collection_code");
    item.collectionName = label("collection_code");
    item.itemType = jsonText(json, "item_type_id");
    if (item.itemType.isEmpty())
        item.itemType = jsonText(json, "effective_item_type_id");
    item.itemTypeName = label("item_type_id");
    item.dueDate = jsonText(json, "checked_out_date");
    item.lastSeen = jsonText(json, "last_seen_date");
    item.withdrawn = json.value("withdrawn").toInt();
    item.withdrawnName = label("withdrawn");
    item.lost = json.value("lost_status").toInt();
    item.lostName = label("lost_status");
    item.damaged = json.value("damaged_status").toInt();
    item.damagedName = label("damaged_status");
    item.notForLoan = json.value("not_for_loan_status").toInt();
    item.notForLoanName = label("not_for_loan_status");
    item.restricted = json.value("restricted_status").toInt();
    item.restrictedName = label("restricted_status");
    if (json.contains("extended_subfields"))
        item.extendedSubfields = json.value("extended_subfields").toString().trimmed().isEmpty() ? 0 : 1;
    return item;
}

// Saved with short keys and without empty values: a report can hold tens of
// thousands of items.
QJsonObject Item::toJson() const {
    QJsonObject json;
    auto text = [&](const char *key, const QString &value) {
        if (!value.isEmpty())
            json.insert(QLatin1String(key), value);
    };
    auto number = [&](const char *key, qint64 value) {
        if (value != 0)
            json.insert(QLatin1String(key), value);
    };
    number("id", itemId);
    number("bib", biblioId);
    text("bc", barcode);
    text("ti", title);
    text("au", author);
    text("cn", callNumber);
    text("cns", callNumberSort);
    text("cp", copyNumber);
    text("vol", volume);
    text("home", homeLibrary);
    text("homeN", homeLibraryName);
    text("hold", holdingLibrary);
    text("holdN", holdingLibraryName);
    text("loc", location);
    text("locN", locationName);
    text("ploc", permanentLocation);
    text("plocN", permanentLocationName);
    text("cc", collection);
    text("ccN", collectionName);
    text("it", itemType);
    text("itN", itemTypeName);
    text("due", dueDate);
    text("seen", lastSeen);
    number("wd", withdrawn);
    text("wdN", withdrawnName);
    number("lost", lost);
    text("lostN", lostName);
    number("dmg", damaged);
    text("dmgN", damagedName);
    number("nfl", notForLoan);
    text("nflN", notForLoanName);
    number("rst", restricted);
    text("rstN", restrictedName);
    if (extendedSubfields >= 0)
        json.insert("xsf", extendedSubfields);
    return json;
}

Item Item::fromJson(const QJsonObject &json) {
    Item item;
    auto text = [&](const char *key) { return json.value(QLatin1String(key)).toString(); };
    auto number = [&](const char *key) { return json.value(QLatin1String(key)).toInt(); };
    item.itemId = json.value("id").toInteger();
    item.biblioId = json.value("bib").toInteger();
    item.barcode = text("bc");
    item.title = text("ti");
    item.author = text("au");
    item.callNumber = text("cn");
    item.callNumberSort = text("cns");
    item.copyNumber = text("cp");
    item.volume = text("vol");
    item.homeLibrary = text("home");
    item.homeLibraryName = text("homeN");
    item.holdingLibrary = text("hold");
    item.holdingLibraryName = text("holdN");
    item.location = text("loc");
    item.locationName = text("locN");
    item.permanentLocation = text("ploc");
    item.permanentLocationName = text("plocN");
    item.collection = text("cc");
    item.collectionName = text("ccN");
    item.itemType = text("it");
    item.itemTypeName = text("itN");
    item.dueDate = text("due");
    item.lastSeen = text("seen");
    item.withdrawn = number("wd");
    item.withdrawnName = text("wdN");
    item.lost = number("lost");
    item.lostName = text("lostN");
    item.damaged = number("dmg");
    item.damagedName = text("dmgN");
    item.notForLoan = number("nfl");
    item.notForLoanName = text("nflN");
    item.restricted = number("rst");
    item.extendedSubfields = json.value("xsf").toInt(-1);
    item.restrictedName = text("rstN");
    return item;
}

Scope Scope::fromMap(const QVariantMap &map) {
    Scope scope;
    scope.library = map.value("library").toString().trimmed();
    scope.libraryName = map.value("libraryName").toString();
    scope.byHoldingLibrary = map.value("byHoldingLibrary").toBool();
    scope.locations = map.value("locations").toStringList();
    scope.locations.removeAll(QString());
    scope.locationNames = map.value("locationNames").toStringList();
    scope.collection = map.value("collection").toString().trimmed();
    scope.collectionName = map.value("collectionName").toString();
    scope.itemType = map.value("itemType").toString().trimmed();
    scope.itemTypeName = map.value("itemTypeName").toString();
    scope.callNumberFrom = map.value("callNumberFrom").toString().simplified();
    scope.callNumberTo = map.value("callNumberTo").toString().simplified();
    scope.pulledAt = map.value("pulledAt").toString();
    return scope;
}

QVariantMap Scope::toMap() const {
    return {{"library", library},
            {"libraryName", libraryName},
            {"byHoldingLibrary", byHoldingLibrary},
            {"locations", locations},
            {"locationNames", locationNames},
            {"collection", collection},
            {"collectionName", collectionName},
            {"itemType", itemType},
            {"itemTypeName", itemTypeName},
            {"callNumberFrom", callNumberFrom},
            {"callNumberTo", callNumberTo},
            {"pulledAt", pulledAt},
            {"description", describe()}};
}

QJsonObject Scope::kohaFilter() const {
    QJsonArray parts;
    parts.append(QJsonObject{{byHoldingLibrary ? "holding_library_id" : "home_library_id", library}});
    if (!locations.isEmpty()) {
        // Items whose location is temporarily something else (a shelving
        // cart) still belong to these shelves.
        const QJsonArray list = QJsonArray::fromStringList(locations);
        parts.append(QJsonObject{{"-or", QJsonArray{QJsonObject{{"location", list}},
                                                    QJsonObject{{"permanent_location", list}}}}});
    }
    if (!collection.isEmpty())
        parts.append(QJsonObject{{"collection_code", collection}});
    if (!itemType.isEmpty())
        parts.append(QJsonObject{{"item_type_id", itemType}});
    return parts.size() == 1 ? parts.first().toObject() : QJsonObject{{"-and", parts}};
}

bool Scope::inCallNumberRange(const QString &callNumber) const {
    const QString key = cnKey(callNumber);
    if (!callNumberFrom.isEmpty() && key < cnKey(callNumberFrom))
        return false;
    if (!callNumberTo.isEmpty()) {
        const QString to = cnKey(callNumberTo);
        if (key > to && !key.startsWith(to))
            return false;
    }
    return true;
}

QString Scope::describe() const {
    QStringList parts;
    const QString name = libraryName.isEmpty() ? library : libraryName;
    parts << (byHoldingLibrary ? tr("Items now at %1").arg(name) : tr("Items owned by %1").arg(name));
    if (!locations.isEmpty())
        parts << tr("location %1").arg((locationNames.size() == locations.size() ? locationNames : locations).join(QStringLiteral(", ")));
    if (!collection.isEmpty())
        parts << tr("collection %1").arg(collectionName.isEmpty() ? collection : collectionName);
    if (!itemType.isEmpty())
        parts << tr("item type %1").arg(itemTypeName.isEmpty() ? itemType : itemTypeName);
    if (hasCallNumberRange())
        parts << tr("call numbers %1 to %2")
                     .arg(callNumberFrom.isEmpty() ? tr("the start") : callNumberFrom,
                          callNumberTo.isEmpty() ? tr("the end") : callNumberTo);
    return parts.join(QStringLiteral(" · "));
}

Rules Rules::fromMap(const QVariantMap &settings) {
    Rules rules;
    auto flag = [&](const char *key, bool fallback) { return settings.value(QLatin1String(key), fallback).toBool(); };
    rules.withdrawn = flag("problemWithdrawn", rules.withdrawn);
    rules.lost = flag("problemLost", rules.lost);
    rules.checkedOut = flag("problemCheckedOut", rules.checkedOut);
    rules.damaged = flag("problemDamaged", rules.damaged);
    rules.notForLoan = flag("problemNotForLoan", rules.notForLoan);
    rules.restricted = flag("problemRestricted", rules.restricted);
    rules.otherLibrary = flag("problemOtherLibrary", rules.otherLibrary);
    rules.outOfRange = flag("problemOutOfRange", rules.outOfRange);
    rules.temporaryLocation = flag("problemTemporaryLocation", rules.temporaryLocation);
    rules.security = flag("problemSecurity", rules.security);
    bool ok = false;
    const uint loan = settings.value("afiLoan").toString().trimmed().remove(QStringLiteral("0x"), Qt::CaseInsensitive).toUInt(&ok, 16);
    if (ok && loan <= 0xff)
        rules.afiLoan = quint8(loan);
    return rules;
}

QVariantMap Rules::defaults() {
    const Rules rules;
    return {{"problemWithdrawn", rules.withdrawn},     {"problemLost", rules.lost},
            {"problemCheckedOut", rules.checkedOut},   {"problemDamaged", rules.damaged},
            {"problemNotForLoan", rules.notForLoan},   {"problemRestricted", rules.restricted},
            {"problemOtherLibrary", rules.otherLibrary}, {"problemOutOfRange", rules.outOfRange},
            {"problemTemporaryLocation", rules.temporaryLocation}, {"problemSecurity", rules.security}};
}

QString securityProblem(const Item &item, int afi, tags::Format format, const Rules &rules) {
    if (!rules.security || afi < 0 || afi > 0xff || !item.dueDate.isEmpty())
        return {};
    if (!tags::afiOnLoan(quint8(afi), rules.afiLoan, format))
        return {};
    const QString hex = QStringLiteral("%1").arg(afi, 2, 16, QChar(u'0')).toUpper();
    return tr("Security is off: the tag says on loan (AFI %1) but Koha says it isn't checked out, so the gates won't alarm")
        .arg(hex);
}

QStringList problems(const Item &item, const Scope &scope, const Rules &rules) {
    auto named = [](const QString &name, int value) { return name.isEmpty() ? QString::number(value) : name; };
    QStringList list;
    if (rules.withdrawn && item.withdrawn != 0)
        list << (item.withdrawnName.isEmpty() || item.withdrawnName.compare(tr("Withdrawn"), Qt::CaseInsensitive) == 0
                     ? tr("Withdrawn")
                     : tr("Withdrawn (%1)").arg(item.withdrawnName));
    if (rules.lost && item.lost != 0)
        list << tr("Marked lost (%1)").arg(named(item.lostName, item.lost));
    if (rules.checkedOut && !item.dueDate.isEmpty())
        list << tr("Checked out, due %1").arg(item.dueDate.left(10));
    if (rules.damaged && item.damaged != 0)
        list << tr("Marked damaged (%1)").arg(named(item.damagedName, item.damaged));
    if (rules.notForLoan && item.notForLoan != 0)
        list << tr("Not for loan (%1)").arg(named(item.notForLoanName, item.notForLoan));
    if (rules.restricted && item.restricted != 0)
        list << tr("Restricted (%1)").arg(named(item.restrictedName, item.restricted));
    if (rules.otherLibrary && !item.holdingLibrary.isEmpty() && item.holdingLibrary != scope.library)
        list << tr("Koha shows it at %1").arg(item.holdingLibraryName.isEmpty() ? item.holdingLibrary : item.holdingLibraryName);
    if (rules.outOfRange && scope.hasCallNumberRange() && !scope.inCallNumberRange(item.callNumber))
        list << tr("Call number %1 is outside %2 to %3")
                    .arg(item.callNumber.isEmpty() ? tr("(none)") : item.callNumber,
                         scope.callNumberFrom.isEmpty() ? tr("the start") : scope.callNumberFrom,
                         scope.callNumberTo.isEmpty() ? tr("the end") : scope.callNumberTo);
    if (rules.temporaryLocation && !item.permanentLocation.isEmpty() && item.location != item.permanentLocation)
        list << tr("Shelving location is %1 rather than %2")
                    .arg(item.locationName.isEmpty() ? item.location : item.locationName,
                         item.permanentLocationName.isEmpty() ? item.permanentLocation : item.permanentLocationName);
    return list;
}

bool expectedOnShelf(const Item &item, const Scope &scope) {
    return item.withdrawn == 0 && item.lost == 0 && item.dueDate.isEmpty() && item.notForLoan >= 0
        && (item.holdingLibrary.isEmpty() || item.holdingLibrary == scope.library)
        && (!scope.hasCallNumberRange() || scope.inCallNumberRange(item.callNumber));
}

bool shelfOrder(const Item &a, const Item &b) {
    if (const int c = a.callNumberSort.compare(b.callNumberSort, Qt::CaseInsensitive); c != 0)
        return c < 0;
    if (const int c = a.callNumber.compare(b.callNumber, Qt::CaseInsensitive); c != 0)
        return c < 0;
    return a.barcode < b.barcode;
}

QString csvField(const QString &value) {
    QString text = value;
    if (text.contains(u',') || text.contains(u'"') || text.contains(u'\n') || text.contains(u'\r')) {
        text.replace(u'"', QStringLiteral("\"\""));
        text = u'"' + text + u'"';
    }
    return text;
}

QString csvLine(const QStringList &fields) {
    QStringList quoted;
    quoted.reserve(fields.size());
    for (const QString &field : fields)
        quoted.append(csvField(field));
    return quoted.join(u',');
}

} // namespace inventory
