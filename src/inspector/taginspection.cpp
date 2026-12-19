#include "taginspection.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QTextStream>

#include <algorithm>

namespace inspection {

namespace {

QString tr(const char *text, const char *disambiguation = nullptr, int n = -1) {
    return QCoreApplication::translate("inspection", text, disambiguation, n);
}

QVariantMap row(const QString &label, const QString &value, const QString &note = {}) {
    return {{"label", label}, {"value", value}, {"note", note}};
}

QString byteRange(int first, int last) {
    return first == last ? tr("byte %1").arg(first) : tr("bytes %1–%2").arg(first).arg(last);
}

QString hexByte(quint8 byte) { return QStringLiteral("%1").arg(byte, 2, 16, QChar(u'0')).toUpper(); }

bool allZero(const QByteArray &bytes) {
    return std::all_of(bytes.begin(), bytes.end(), [](char c) { return c == 0; });
}

QByteArray reversedBlocks(const QByteArray &bytes) {
    QByteArray out = bytes.left(bytes.size() / 4 * 4);
    for (int i = 0; i + 4 <= out.size(); i += 4)
        std::reverse(out.begin() + i, out.begin() + i + 4);
    return out;
}

QByteArray beforeZero(const QByteArray &field) {
    const auto end = field.indexOf('\0');
    return end >= 0 ? field.left(end) : field;
}

// Numbers like 0-3, 7, 9-12.
QString ranges(const QList<int> &numbers) {
    QStringList parts;
    for (int i = 0; i < numbers.size();) {
        int j = i;
        while (j + 1 < numbers.size() && numbers[j + 1] == numbers[j] + 1)
            ++j;
        parts << (i == j ? QString::number(numbers[i]) : QStringLiteral("%1–%2").arg(numbers[i]).arg(numbers[j]));
        i = j + 1;
    }
    return parts.join(QStringLiteral(", "));
}

QString afiNote(quint8 afi, tags::Format format, const StationSettings &settings) {
    QStringList notes;
    if (tags::afiOnOff(format) && (afi == tags::AfiSecurityOn || afi == tags::AfiSecurityOff)) {
        notes << (afi == tags::AfiSecurityOn ? tr("%1: security on") : tr("%1: security off")).arg(tags::formatName(format));
    } else {
        switch (afi) {
        case 0x00: notes << tr("no AFI set"); break;
        case 0x07: notes << tr("ISO 28560: in the library, secured"); break;
        case 0xC2: notes << tr("ISO 28560: on loan"); break;
        case 0xD7: notes << tr("3M: secured"); break;
        case 0xDA: notes << tr("3M: checked out"); break;
        default: break;
        }
    }
    if (afi == settings.afiSecured && afi != 0x07)
        notes << tr("your setting for items in the library");
    if (afi == settings.afiLoan && afi != 0xC2)
        notes << tr("your setting for items on loan");
    if (notes.isEmpty())
        notes << tr("not a value STACKS knows");
    return notes.join(QStringLiteral("; "));
}

QString dsfidNote(quint8 dsfid) {
    switch (dsfid) {
    case 0x00: return tr("none");
    case tags::IsoDsfid: return tr("ISO 28560-2 data");
    default: return tr("not a value STACKS knows");
    }
}

QString danishUsage(int usage) {
    switch (usage) {
    case 0: return tr("acquisition (not in circulation yet)");
    case 1: return tr("item for circulation");
    case 2: return tr("item not for circulation");
    case 7: return tr("discarded item");
    case 8: return tr("patron card");
    default: return tr("not defined");
    }
}

QVariantList isoFields(const QByteArray &memory, quint8 dsfid) {
    QVariantList fields;
    const auto iso = tags::decodeIso28560(memory);
    if (!iso)
        return fields;
    if (dsfid != tags::IsoDsfid)
        fields << row(tr("DSFID"), hexByte(dsfid), tr("not 06, so other readers may not look for ISO 28560-2 data"));
    for (const auto &element : iso->elementList) {
        QString note = tr("%1, %2 compaction").arg(byteRange(element.offset, element.offset + element.size - 1),
                                                   tags::compactionName(element.scheme));
        if (element.oid == 2) {
            // One bit per element from relative OID 3 on, most significant first.
            QList<int> listed;
            for (int i = 0; i < element.data.size() * 8; ++i)
                if (quint8(element.data[i / 8]) & (0x80 >> (i % 8)))
                    listed << 3 + i;
            QStringList names;
            for (const int oid : listed)
                names << QStringLiteral("%1 (%2)").arg(tags::isoElementName(oid)).arg(oid);
            if (!names.isEmpty())
                note = tr("says these follow: %1; %2").arg(names.join(QStringLiteral(", ")), note);
        }
        fields << row(QStringLiteral("%1 (%2)").arg(tags::isoElementName(element.oid)).arg(element.oid), element.text, note);
    }
    if (!iso->unfinished.isEmpty())
        fields << row(tr("Rest of the data"), tr("not decoded"), iso->unfinished);
    else
        fields << row(tr("End of data"), tr("byte %1").arg(iso->length), tr("a zero byte ends the data elements"));
    return fields;
}

QVariantList danishFields(const QByteArray &memory) {
    QVariantList fields;
    const auto tag = tags::decodeDanish(memory);
    if (!tag)
        return fields;
    const QByteArray bytes = tag->reversedBlocks ? reversedBlocks(memory) : memory;
    const auto crcMatches = [](const QByteArray &block) {
        return tags::danishCrc(block.left(19) + block.mid(21))
            == quint16(quint8(block[19]) | quint8(block[20]) << 8);
    };
    const bool full = bytes.size() >= 34 && crcMatches(bytes.left(34));
    const QByteArray block = full ? bytes.left(34) : bytes.left(32) + QByteArray(2, '\0');
    const int low = quint8(block[0]) & 0x0f;
    const int high = quint8(block[0]) >> 4;
    // The data model puts the version (1) in the low nibble; some vendors swap them.
    const bool modelOrder = low == 1;
    const int usage = modelOrder ? high : low;
    fields << row(tr("Version"), QStringLiteral("1"), tr("byte 0, %1 nibble").arg(modelOrder ? tr("low") : tr("high")));
    fields << row(tr("Type of usage"), QStringLiteral("%1: %2").arg(usage).arg(danishUsage(usage)),
                  tr("byte 0, %1 nibble").arg(modelOrder ? tr("high") : tr("low")));
    fields << row(tr("Parts in item"), QString::number(tag->parts), byteRange(1, 1));
    fields << row(tr("Part number"), QString::number(tag->partNumber), byteRange(2, 2));
    fields << row(tr("Primary item ID"),
                  tag->itemIdInExtension ? tr("(in an extension block)")
                                         : tag->itemId.isEmpty() ? tr("(none)") : tag->itemId,
                  byteRange(3, 18));
    fields << row(tr("CRC"), tags::hex(block.mid(19, 2)) + tr(", correct"),
                  tr("bytes 19–20, over bytes 0–18 and 21–33, low byte first"));
    fields << row(tr("Country of owner library"), tag->country.isEmpty() ? tr("(none)") : tag->country, byteRange(21, 22));
    const QByteArray library = beforeZero(block.mid(23, 11));
    QString kind = tr("ISIL");
    if (!library.isEmpty() && library[0] == 1)
        kind = tr("in an extension block");
    else if (!library.isEmpty() && library[0] == 2)
        kind = tr("national code, not an ISIL");
    else if (!library.isEmpty() && library[0] == 3)
        kind = tr("non-standard code");
    fields << row(tr("Owner library"), tag->library.isEmpty() ? tr("(none)") : tag->library,
                  tr("%1, %2").arg(byteRange(23, full ? 33 : 31), kind));
    QString layout = full ? tr("34-byte starting block") : tr("32-byte tag (owner library up to 9 bytes)");
    if (tag->reversedBlocks)
        layout += tr(", each block's bytes stored back to front");
    fields << row(tr("Layout"), layout);
    if (full && !allZero(bytes.mid(34)))
        fields << row(tr("After the starting block"), tr("data from byte 34"), tr("optional data blocks, not decoded"));
    return fields;
}

QVariantList threeMFields(const QByteArray &memory) {
    QVariantList fields;
    const auto tag = tags::decodeThreeM(memory);
    if (!tag)
        return fields;
    fields << row(tr("Format byte"), hexByte(quint8(memory[0])), tr("byte 0; 04 is 3M alphanumeric"));
    fields << row(tr("Item in set"), tr("%1 of %2").arg(tag->itemInSet).arg(tag->setSize),
                  tr("byte 1 (%1): item high nibble, set size low").arg(hexByte(quint8(memory[1]))));
    fields << row(tr("Item type"), QStringLiteral("%1: %2").arg(tag->itemType).arg(tags::threeMItemType(tag->itemType)),
                  byteRange(3, 3));
    fields << row(tr("Item ID"), tag->itemId, byteRange(4, 19));
    fields << row(tr("Branch"), QString::number(tag->branch), tr("bytes 20–23, top 12 bits"));
    fields << row(tr("Library"), QString::number(tag->library), tr("bytes 20–23, low 20 bits"));
    if (memory.size() >= 28) {
        const qint32 custom = qint32(quint32(quint8(memory[24])) << 24 | quint32(quint8(memory[25])) << 16
                                     | quint32(quint8(memory[26])) << 8 | quint8(memory[27]));
        fields << row(tr("Custom value"), QString::number(custom), byteRange(24, 27));
    }
    return fields;
}

QVariantList itgFields(const QByteArray &memory, const tags::DecodeSettings &settings) {
    QVariantList fields;
    const auto id = tags::decodeItg16(memory, settings.itgHeaders);
    if (!id)
        return fields;
    fields << row(tr("Header"), hexByte(quint8(memory[0])), byteRange(0, 0));
    fields << row(tr("Bytes 1–3"), tags::hex(memory.mid(1, 3)), tr("not used by STACKS"));
    fields << row(tr("Item ID"), *id, byteRange(4, 19));
    return fields;
}

QVariantList techLogicFields(const QByteArray &memory, const tags::Reading &reading, const tags::DecodeSettings &settings) {
    QVariantList fields;
    const auto candidates = tags::techLogicCandidates(memory, settings.rules.length);
    if (candidates.isEmpty())
        return fields;
    fields << row(tr("Number"), tags::hex(memory.mid(12, 8)), tr("bytes 12–19; bytes 0–11 are empty"));
    for (const auto &candidate : candidates) {
        QString note = candidate.sevenBytes ? tr("7-byte layout (word-swapped)") : tr("6.5-byte layout");
        if (candidate.finalCharacter)
            note += tr(", last character in the low 6 bits");
        if (candidate.itemId == reading.itemId)
            note += tr("; the reading STACKS uses");
        else if (const QString problem = tags::barcodeProblem(candidate.itemId, settings.rules); !problem.isEmpty())
            note += QStringLiteral("; ") + problem;
        fields << row(tr("Possible item ID"), candidate.itemId, note);
    }
    return fields;
}

// Runs of four or more printable characters, for layouts STACKS doesn't know.
QVariantList textRuns(const QByteArray &memory) {
    QVariantList fields;
    int start = -1;
    for (int i = 0; i <= memory.size() && fields.size() < 12; ++i) {
        const bool printable = i < memory.size() && quint8(memory[i]) >= 0x20 && quint8(memory[i]) <= 0x7e;
        if (printable && start < 0)
            start = i;
        if (!printable && start >= 0) {
            const QString text = QString::fromLatin1(memory.mid(start, i - start));
            if (text.trimmed().size() >= 4)
                fields << row(tr("Text"), text, byteRange(start, i - 1));
            start = -1;
        }
    }
    return fields;
}

QVariantList blockRows(const Dump &dump) {
    QVariantList blocks;
    const int size = qMax(1, dump.blockSize);
    for (int i = 0; i * size < dump.memory.size(); ++i) {
        const QByteArray bytes = dump.memory.mid(i * size, size);
        const bool unreadable = i < dump.unreadable.size() && dump.unreadable[i];
        QString text;
        for (const char c : bytes)
            text += quint8(c) >= 0x20 && quint8(c) <= 0x7e ? QChar(QLatin1Char(c)) : QChar(u'·');
        blocks << QVariantMap{{"index", i},
                              {"offset", i * size},
                              {"hex", unreadable ? QStringLiteral("?? ").repeated(size).trimmed() : tags::hex(bytes)},
                              {"text", unreadable ? QString() : text},
                              {"locked", i < dump.locked.size() && dump.locked[i]},
                              {"unreadable", unreadable}};
    }
    return blocks;
}

} // namespace

QString manufacturer(quint8 code) {
    // ISO/IEC 7816-6 register of IC manufacturers, as Proxmark3 lists it.
    static const char *const names[] = {
        nullptr, "Motorola", "STMicroelectronics", "Hitachi", "NXP Semiconductors", "Infineon Technologies",
        "Cylink", "Texas Instruments", "Fujitsu", "Matsushita Electronics", "NEC", "Oki Electric", "Toshiba",
        "Mitsubishi Electric", "Samsung Electronics", "Hynix", "LG Semiconductors", "Emosyn-EM Microelectronics",
        "INSIDE Technology (WISeKey)", "ORGA Kartensysteme", "Sharp", "Atmel", "EM Microelectronic-Marin",
        "KSW Microtec (SMARTRAC)", "ZMD", "Xicor", "Sony", "Malaysia Microelectronic Solutions", "Emosyn",
        "Shanghai Fudan Microelectronics", "Magellan Technology", "Melexis", "Renesas Technology", "TAGSYS",
        "TransCore", "Shanghai Belling", "Masktech", "Innovision Research and Technology", "Hitachi ULSI Systems",
        "Yubico (Cypak)", "Ricoh", "ASK", "Unicore Microsystems", "Dallas Semiconductor / Maxim", "Impinj",
        "RightPlug Alliance", "Broadcom", "MStar Semiconductor", "BeeDar Technology", "RFIDsec",
        "Schweizer Electronic", "AMIC Technology", "Mikron", "Fraunhofer IPMS", "IDS Microchip", "Kovio",
        "HMT Microelectronic", "Silicon Craft Technology", "Advanced Film Device", "Nitecrest", "Verayo",
        "HID Global", "Productivity Engineering", "austriamicrosystems", "Thales DIS (Gemalto)",
        "Renesas Electronics", "3Alogics", "Top TroniQ Asia", "Gentag", "Invengo Information Technology",
        "Guangzhou Sysur Microelectronics", "CEITEC", "Shanghai Quanray Electronics", "MediaTek", "Angstrem",
        "Celisic Semiconductor", "LEGIC Identsystems", "Balluff", "Oberthur Technologies", "Silterra Malaysia",
        "Presto Engineering", "Giesecke+Devrient"};
    if (code < std::size(names) && names[code])
        return QString::fromLatin1(names[code]);
    return tr("code %1, not in the list STACKS knows").arg(hexByte(code));
}

QString chip(const QByteArray &uid) {
    if (uid.size() != 8 || quint8(uid[0]) != 0xE0)
        return {};
    const quint8 maker = quint8(uid[1]);
    const quint8 ic = quint8(uid[2]);
    const quint8 next = quint8(uid[3]);
    // As Proxmark3 tells them apart, from the IC ID and the bits after it.
    if (maker == 0x04) {
        if (ic == 0x01) {
            if ((next & 0x78) == 0x20)
                return QStringLiteral("ICODE 3");
            switch (next & 0x18) {
            case 0x00: return QStringLiteral("ICODE SLI");
            case 0x10: return QStringLiteral("ICODE SLIX");
            case 0x08: return QStringLiteral("ICODE SLIX2");
            default: return QStringLiteral("ICODE DNA or NTAG 5");
            }
        }
        if (ic == 0x02)
            return next & 0x10 ? QStringLiteral("ICODE SLIX-S") : QStringLiteral("ICODE SLI-S");
        if (ic == 0x03)
            return next & 0x10 ? QStringLiteral("ICODE SLIX-L") : QStringLiteral("ICODE SLI-L");
    } else if (maker == 0x07) {
        switch (ic & 0xfe) {
        case 0x80: return QStringLiteral("Tag-it HF-I Plus");
        case 0xC0: return QStringLiteral("Tag-it HF-I Standard");
        case 0xC4: return QStringLiteral("Tag-it HF-I Pro");
        default: break;
        }
        if ((ic & 0xf0) == 0x00)
            return QStringLiteral("Tag-it HF-I Plus (inlay)");
        if ((ic & 0xf0) == 0x10)
            return QStringLiteral("Tag-it HF-I Plus (chip)");
    }
    return {};
}

QVariantMap describe(const Dump &dump, const StationSettings &settings) {
    // Decode up to the first block that couldn't be read.
    QByteArray memory = dump.memory;
    for (int i = 0; i < dump.unreadable.size(); ++i) {
        if (dump.unreadable[i]) {
            memory.truncate(i * dump.blockSize);
            break;
        }
    }
    const tags::Reading reading = tags::identify(memory, settings.decode);
    const quint8 dsfid = dump.info ? dump.info->dsfid : dump.dsfid;

    QVariantList tagRows;
    tagRows << row(tr("UID"), tags::hex(dump.uid));
    if (dump.uid.size() == 8 && quint8(dump.uid[0]) == 0xE0) {
        tagRows << row(tr("Manufacturer"), manufacturer(quint8(dump.uid[1])),
                       tr("second UID byte (%1)").arg(hexByte(quint8(dump.uid[1]))));
        if (const QString name = chip(dump.uid); !name.isEmpty())
            tagRows << row(tr("Chip"), name, tr("from the UID"));
    } else {
        tagRows << row(tr("Manufacturer"), tr("unknown"), tr("the UID doesn't start with E0"));
    }
    tagRows << row(tr("DSFID"), hexByte(dsfid), dsfidNote(dsfid));
    if (dump.info)
        tagRows << row(tr("AFI"), hexByte(dump.info->afi), afiNote(dump.info->afi, reading.format, settings));
    else
        tagRows << row(tr("AFI"), tr("unknown"), dump.infoProblem);
    const int blocks = int(dump.locked.size());
    tagRows << row(tr("Memory"),
                   (blocks == 1 ? tr("1 block of %1 bytes").arg(dump.blockSize)
                                : tr("%1 blocks of %2 bytes, %3 in all").arg(blocks).arg(dump.blockSize).arg(dump.memory.size())),
                   dump.blockCountKnown ? tr("all of it, as the tag reports its size")
                                        : tr("read until the tag had no more blocks"));
    QList<int> locked, unreadable;
    for (int i = 0; i < blocks; ++i) {
        if (dump.locked[i])
            locked << i;
        if (i < dump.unreadable.size() && dump.unreadable[i])
            unreadable << i;
    }
    if (!dump.lockKnown && locked.isEmpty())
        tagRows << row(tr("Locked blocks"), tr("unknown"), tr("the tag wouldn't report which blocks are locked"));
    else
        tagRows << row(tr("Locked blocks"), locked.isEmpty() ? tr("none") : ranges(locked),
                       locked.isEmpty() ? QString() : tr("these can never be written again"));
    if (!unreadable.isEmpty())
        tagRows << row(tr("Unreadable blocks"), ranges(unreadable), tr("the tag refused to read them (read protection?)"));
    if (dump.info && dump.info->icReference)
        tagRows << row(tr("IC reference"), hexByte(*dump.info->icReference), tr("the chip maker's version number"));
    if (dump.writeOption) {
        // The reader's setting, shown here because some chips refuse one of the values.
        const quint8 option = *dump.writeOption;
        if (option == feig::WriteOptionOne)
            tagRows << row(tr("Reader write option"), tr("option flag 1"),
                           tr("the reader's ISO 15693 write option; older NXP ICODE SLI tags refuse writes with it"));
        else if (option == feig::WriteOptionZero)
            tagRows << row(tr("Reader write option"), tr("option flag 0"),
                           tr("the reader's ISO 15693 write option; TI Tag-it tags need 1"));
        else
            tagRows << row(tr("Reader write option"), tr("automatic"),
                           tr("the reader's ISO 15693 write option: it picks the option flag each chip needs"));
    }

    QVariantList fields;
    switch (reading.format) {
    case tags::Format::Iso28560: fields = isoFields(memory, dsfid); break;
    case tags::Format::Danish: fields = danishFields(memory); break;
    case tags::Format::ThreeM: fields = threeMFields(memory); break;
    case tags::Format::Itg16: fields = itgFields(memory, settings.decode); break;
    case tags::Format::TechLogic: fields = techLogicFields(memory, reading, settings.decode); break;
    case tags::Format::PlainText:
        fields << row(tr("Item ID"), reading.itemId, tr("%1, then a zero byte").arg(byteRange(0, int(reading.itemId.size()) - 1)));
        break;
    case tags::Format::Blank:
        fields << row(tr("Contents"), tags::isThreeMBlank(memory) ? tr("3M factory blank") : tr("all zero"), reading.detail);
        break;
    case tags::Format::Unknown:
        fields = textRuns(memory);
        if (fields.isEmpty())
            fields << row(tr("Text"), tr("none"), tr("no run of 4 or more readable characters"));
        break;
    }
    const QVariantMap section{{"title", tags::formatName(reading.format)},
                              {"key", tags::formatKey(reading.format)},
                              {"detail", reading.detail},
                              {"fields", fields}};

    return {{"uid", tags::hex(dump.uid, {})},
            {"itemId", reading.itemId},
            {"from", tags::formatKey(reading.format)},
            {"fromName", tags::formatName(reading.format)},
            {"message", reading.problem},
            {"tag", tagRows},
            {"sections", QVariantList{section}},
            {"blocks", blockRows(dump)},
            {"blockSize", dump.blockSize}};
}

QString text(const QVariantMap &description) {
    QString out;
    QTextStream s(&out);
    const auto rows = [&](const QVariantList &list) {
        int width = 0;
        for (const auto &r : list)
            width = qMax(width, int(r.toMap().value("label").toString().size()));
        for (const auto &r : list) {
            const QVariantMap m = r.toMap();
            s << "  " << m.value("label").toString().leftJustified(width + 2) << m.value("value").toString();
            if (const QString note = m.value("note").toString(); !note.isEmpty())
                s << "  (" << note << ")";
            s << "\n";
        }
    };
    const QString time = QDateTime::fromString(description.value("time").toString(), Qt::ISODate)
                             .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    s << tr("Tag %1").arg(description.value("uid").toString());
    if (!time.isEmpty())
        s << tr(", read %1").arg(time);
    s << "\n";
    if (const QString message = description.value("message").toString(); !message.isEmpty())
        s << message << "\n";
    s << "\n" << tr("Tag") << "\n";
    rows(description.value("tag").toList());
    for (const auto &section : description.value("sections").toList()) {
        const QVariantMap m = section.toMap();
        s << "\n" << m.value("title").toString();
        if (const QString detail = m.value("detail").toString(); !detail.isEmpty())
            s << " (" << detail << ")";
        s << "\n";
        rows(m.value("fields").toList());
    }
    s << "\n" << tr("Memory, in tag order") << "\n";
    for (const auto &block : description.value("blocks").toList()) {
        const QVariantMap m = block.toMap();
        s << "  " << QString::number(m.value("index").toInt()).rightJustified(3) << "  "
          << QString::number(m.value("offset").toInt()).rightJustified(4) << "  " << m.value("hex").toString() << "  "
          << m.value("text").toString();
        if (m.value("locked").toBool())
            s << "  " << tr("locked");
        if (m.value("unreadable").toBool())
            s << "  " << tr("unreadable");
        s << "\n";
    }
    return out;
}

} // namespace inspection
