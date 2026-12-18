#pragma once

#include "feigreader.h"
#include "stationsettings.h"

#include <QVariantMap>

// Inspector: everything read from one tag, described field by field for the
// window and as plain text. Inspecting a tag only reads it.
namespace inspection {

// What the reader returned for one tag.
struct Dump {
    QByteArray uid;
    quint8 dsfid = 0; // from the inventory, when there's no system information
    std::optional<FeigReader::SystemInfo> info;
    QString infoProblem;          // why the system information couldn't be read
    int blockSize = 4;
    QByteArray memory;            // every block read, tag order; unreadable blocks are zeros
    QList<bool> locked;
    bool lockKnown = true;        // false when the tag wouldn't report its lock status
    QList<bool> unreadable;
    bool blockCountKnown = false; // the system information gave the block count
    std::optional<quint8> writeOption; // the reader's WR-OPTION (feig::WriteOption), when it said
};

// ISO/IEC 7816-6 IC manufacturer, from the second UID byte.
QString manufacturer(quint8 code);
// The chip, for the NXP ICODE and TI Tag-it families; empty when unknown.
QString chip(const QByteArray &uid);

// uid, itemId, from, fromName and message (why the tag can't be converted),
// then the rows to show, each a map of label, value and note:
// "tag" (chip, DSFID, AFI, memory), "sections" (title, key and fields: the
// layout's fields) and "blocks" (index, offset, hex, text, locked, unreadable).
QVariantMap describe(const Dump &dump, const StationSettings &settings);

// The same as text, for the clipboard and saved files.
QString text(const QVariantMap &description);

} // namespace inspection
