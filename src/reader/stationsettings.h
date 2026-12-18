#pragma once

#include "tagformats.h"

#include <QString>
#include <QVariantMap>

// The reader settings the worker thread needs, read from the saved settings.
struct StationSettings {
    QString reader = QStringLiteral("feusb"); // "feusb", "tcp" or "simulator"
    QString networkHost;
    quint16 networkPort = 10001;
    quint8 address = 0xFF;
    int pollInterval = 250;
    bool reverseBlockBytes = true;
    // "retag" converts tags, "write" writes barcodes to new tags (Tag Writer),
    // "inventory" reads item IDs, "inspect" reads everything; only "retag" and
    // "write" write
    QString task = QStringLiteral("retag");
    bool writeTags = true;
    // Tag Writer: the barcode for the next tag and the number of this request,
    // so each barcode is written to one tag only; and the UID (hex) of a tag
    // that already holds data and may be overwritten.
    QString writeItemId;
    int writeJob = 0;
    QString overwriteUid;
    // Inventory: also read each tag's AFI (one more command per tag), for the
    // security check.
    bool readAfi = false;
    tags::DecodeSettings decode;
    QString ownerInstitution;
    QString afiMode = QStringLiteral("secured"); // "secured", "loan" or "keep"
    quint8 afiSecured = 0x07;
    quint8 afiLoan = 0xC2;
    QString communicationLog; // file path, empty when off

    static StationSettings fromMap(const QVariantMap &map);
};
