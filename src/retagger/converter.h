#pragma once

#include "feigreader.h"
#include "stationsettings.h"

#include <QCoreApplication>
#include <QHash>
#include <QVariantMap>
#include <functional>
#include <optional>

// Rewrites one legacy tag as ISO 28560-2: reads and identifies it, writes the
// changed blocks (block 0 last), then the AFI and DSFID 06, and reads it back.
// A conversion that stops part way is remembered (UID -> item ID) so it can be
// finished when the tag comes back in the same session.
class Converter {
    Q_DECLARE_TR_FUNCTIONS(Converter)

public:
    // Called with "reading" or "writing" and the tag's UID as the work moves on.
    using PhaseCallback = std::function<void(const QString &phase, const QString &uid)>;

    // The result map has time, uid, from, fromName, itemId, detail, outcome
    // ("converted", "already", "readonly", "skipped" or "failed") and message;
    // "retry" when another attempt may succeed and "lost" when the reader
    // stopped answering.
    QVariantMap convert(FeigReader &reader, const FeigReader::InventoryTag &tag, const StationSettings &settings,
                        const PhaseCallback &phase);

    // Danish tags keep the end of the owner library past the first eight
    // blocks: read one more when the first 32 bytes look like one.
    static void readMoreIfNeeded(FeigReader &reader, const QByteArray &uid, FeigReader::Blocks &blocks);

private:
    static quint8 targetAfi(const StationSettings &settings, std::optional<quint8> current);

    QHash<QByteArray, QString> m_interrupted;
};
