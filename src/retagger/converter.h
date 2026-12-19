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
// A conversion that stops part way is remembered (UID -> item ID and AFI) so it
// can be finished when the tag comes back in the same session.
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

    // Tag Writer: writes `itemId` to the tag as ISO 28560-2. A blank tag is
    // written at once; a tag holding other data only with `overwrite`, and is
    // otherwise left as it is ("occupied"). With no item ID the tag is only
    // read and described ("read"). Other outcomes: "written", "already" (it
    // holds this item already) and "failed". "oldItemId" is what the tag held.
    QVariantMap write(FeigReader &reader, const FeigReader::InventoryTag &tag, const StationSettings &settings,
                      const QString &itemId, bool overwrite, const PhaseCallback &phase);

    // Danish tags keep the end of the owner library past the first eight
    // blocks: read one more when the first 32 bytes look like one.
    static void readMoreIfNeeded(FeigReader &reader, const QByteArray &uid, FeigReader::Blocks &blocks);
    // A conversion of this tag stopped part way this session.
    bool interrupted(const QByteArray &uid) const { return m_interrupted.contains(uid); }

private:
    // What a write starts from: the tag's first blocks, its AFI (when it
    // answered) and its DSFID.
    struct Start {
        FeigReader::Blocks blocks;
        std::optional<quint8> afi;
        quint8 dsfid = 0;
    };
    enum class Purpose { Convert, Write };

    // The AFI to write: by the setting, or with "keep" the security the tag's
    // current AFI means in its old format.
    static quint8 targetAfi(const StationSettings &settings, std::optional<quint8> current, tags::Format format);
    // Writes `itemId` as ISO 28560-2 (only the AFI and DSFID when `dataDone`),
    // block 0 last, then the AFI and DSFID 06, and reads it back. `result`
    // already describes the tag; the outcome is "converted" or "written" by
    // `purpose`, or "failed".
    QVariantMap writeIso(FeigReader &reader, const FeigReader::InventoryTag &tag, Start &start, const QString &itemId,
                         bool dataDone, quint8 afiTarget, Purpose purpose, QVariantMap result,
                         const StationSettings &settings, const PhaseCallback &phase);

    // A write that stopped part way: the item ID it was writing, and the AFI,
    // decided while the old data could still be read.
    struct Interrupted {
        QString itemId;
        quint8 afi = 0;
    };
    QHash<QByteArray, Interrupted> m_interrupted;
};
