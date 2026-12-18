#include "converter.h"

#include "tagformats.h"

#include <QDateTime>
#include <algorithm>
#include <utility>

namespace {

// Blocks read for identification: 32 bytes cover ITG 16, Tech Logic and the
// ISO 28560-2 data written here.
constexpr int BlocksToRead = 8;

QString hexText(quint8 value) { return QString::number(value, 16).toUpper().rightJustified(2, u'0'); }

} // namespace

quint8 Converter::targetAfi(const StationSettings &settings, std::optional<quint8> current) {
    if (settings.afiMode == u"loan")
        return settings.afiLoan;
    if (settings.afiMode == u"keep" && current) {
        // Checked-out values of the legacy and ISO data models. 3M uses DA for
        // checked out and D7 for secured (Biblio::RFID::RFID501).
        static const QList<quint8> onLoan{0x9D, 0xC2, 0x91, 0xDA};
        if (onLoan.contains(*current) || *current == settings.afiLoan)
            return settings.afiLoan;
    }
    return settings.afiSecured;
}

void Converter::readMoreIfNeeded(FeigReader &reader, const QByteArray &uid, FeigReader::Blocks &blocks) {
    if (!tags::mayNeedMoreBlocks(blocks.data))
        return;
    // A tag with only eight blocks refuses, and the 32 bytes are all there is.
    FeigReader::Error ignored;
    if (const auto more = reader.readBlocks(uid, int(blocks.locked.size()), 1, &ignored)) {
        blocks.data += more->data;
        blocks.locked += more->locked;
    }
}

QVariantMap Converter::convert(FeigReader &reader, const FeigReader::InventoryTag &tag, const StationSettings &settings,
                               const PhaseCallback &phase) {
    const QString uidText = tags::hex(tag.uid, {});
    QVariantMap result{{"time", QDateTime::currentDateTime().toString(Qt::ISODate)},
                       {"uid", uidText},
                       {"from", tags::formatKey(tags::Format::Unknown)},
                       {"fromName", tags::formatName(tags::Format::Unknown)},
                       {"itemId", QString()},
                       {"detail", QString()}};
    auto finish = [&](const QString &outcome, const QString &message) {
        result.insert("outcome", outcome);
        result.insert("message", message);
        return result;
    };
    auto readerFailure = [&](const FeigReader::Error &error, const QString &message) {
        if (error.lost) {
            result.insert("lost", true);
            return finish(QStringLiteral("failed"), error.text);
        }
        result.insert("retry", true);
        return finish(QStringLiteral("failed"), message.arg(error.text));
    };

    phase(QStringLiteral("reading"), uidText);
    FeigReader::Error error;
    auto blocks = reader.readBlocks(tag.uid, 0, BlocksToRead, &error);
    if (!blocks)
        return readerFailure(error, tr("Couldn't read the tag: %1."));
    readMoreIfNeeded(reader, tag.uid, *blocks);
    FeigReader::Error infoError;
    const auto info = reader.systemInfo(tag.uid, &infoError);
    if (!info && infoError.lost)
        return readerFailure(infoError, QStringLiteral("%1"));
    const quint8 dsfid = info ? info->dsfid : tag.dsfid;
    const std::optional<quint8> afi = info ? std::optional<quint8>(info->afi) : std::nullopt;
    if (afi)
        result.insert("oldAfi", hexText(*afi));

    const tags::Reading reading = tags::identify(blocks->data, settings.decode);
    result.insert("from", tags::formatKey(reading.format));
    result.insert("fromName", tags::formatName(reading.format));
    result.insert("itemId", reading.itemId);
    result.insert("detail", reading.detail);

    QString itemId = reading.itemId;
    bool dataDone = false;
    const bool remembered = m_interrupted.contains(tag.uid);
    const QString rememberedId = m_interrupted.value(tag.uid);
    if (reading.format == tags::Format::Iso28560 && (!remembered || reading.itemId == rememberedId)) {
        // DSFID 06 is written last, so it marks a finished conversion.
        if (dsfid == tags::IsoDsfid) {
            m_interrupted.remove(tag.uid);
            const bool afiExpected = !afi || *afi == settings.afiSecured || *afi == settings.afiLoan;
            return finish(QStringLiteral("already"),
                          afiExpected ? tr("Already ISO 28560-2.")
                                      : tr("Already ISO 28560-2, but its AFI is %1 rather than %2 or %3.")
                                            .arg(hexText(*afi), hexText(settings.afiSecured), hexText(settings.afiLoan)));
        }
        // ISO data without DSFID 06: block 0 is written last, so the data is
        // complete and only the AFI and DSFID remain.
        dataDone = true;
        result.insert("detail", tr("%1; DSFID %2 and AFI %3 still to update")
                                    .arg(reading.detail, hexText(dsfid), afi ? hexText(*afi) : tr("unknown")));
    } else if (remembered && reading.itemId != rememberedId) {
        // A write this session started stopped part way; the tag now holds a
        // mix of old and new data.
        itemId = rememberedId;
        result.insert("from", QStringLiteral("interrupted"));
        result.insert("fromName", tr("Interrupted"));
        result.insert("itemId", itemId);
        result.insert("detail", tr("Resuming a conversion that stopped part way."));
    } else if (!reading.problem.isEmpty()) {
        return finish(QStringLiteral("skipped"), reading.problem);
    }

    const quint8 afiTarget = targetAfi(settings, afi);
    result.insert("afi", hexText(afiTarget));
    if (!settings.writeTags)
        return finish(QStringLiteral("readonly"),
                      tr("Read only: item %1 would be written as ISO 28560-2 with AFI %2.").arg(itemId, hexText(afiTarget)));

    phase(QStringLiteral("writing"), uidText);
    const int blockSize = blocks->blockSize;
    QByteArray target;
    if (!dataDone) {
        QString encodeError;
        const QByteArray encoded = tags::encodeIso28560(itemId, settings.ownerInstitution, &encodeError);
        if (encoded.isEmpty())
            return finish(QStringLiteral("failed"), encodeError);
        // Keep a zero byte after the data, and clear at least the blocks the
        // legacy formats used.
        const int needed = int((encoded.size() + blockSize) / blockSize);
        const int count = qMax(needed, int(blocks->locked.size()));
        if (count > blocks->locked.size()) {
            const auto more = reader.readBlocks(tag.uid, int(blocks->locked.size()),
                                                   count - int(blocks->locked.size()), &error);
            if (!more)
                return readerFailure(error, tr("Couldn't read the rest of the tag: %1."));
            blocks->data += more->data;
            blocks->locked += more->locked;
        }
        target = encoded;
        target.resize(count * blockSize, '\0');
        QList<int> changed;
        for (int block = 0; block < count; ++block) {
            if (target.mid(block * blockSize, blockSize) == blocks->data.mid(block * blockSize, blockSize))
                continue;
            if (blocks->locked.value(block))
                return finish(QStringLiteral("failed"),
                              tr("Block %1 of this tag is locked, so it can't be rewritten. Replace the tag.").arg(block));
            changed.append(block);
        }
        // Highest block first and block 0 last: until block 0 is written the
        // tag can't pass as ISO, and once it is, all the data is there.
        m_interrupted.insert(tag.uid, itemId);
        std::reverse(changed.begin(), changed.end());
        for (const int block : std::as_const(changed)) {
            if (!reader.writeBlocks(tag.uid, block, blockSize, target.mid(block * blockSize, blockSize), &error)) {
                if (error.isoError == 0x12)
                    return finish(QStringLiteral("failed"),
                                  tr("Block %1 of this tag is locked, so it can't be rewritten. Replace the tag.").arg(block));
                return readerFailure(error, tr("Writing stopped part way (%1). Keep the item on the reader to finish."));
            }
        }
    }
    if ((!afi || *afi != afiTarget) && !reader.writeAfi(tag.uid, afiTarget, &error)) {
        if (error.isoError == 0x12)
            return finish(QStringLiteral("failed"), tr("The tag's AFI is locked, so security gates may not read it. Replace the tag."));
        return readerFailure(error, tr("Couldn't write the AFI (%1). Keep the item on the reader to finish."));
    }
    if (dsfid != tags::IsoDsfid && !reader.writeDsfid(tag.uid, tags::IsoDsfid, &error)) {
        if (error.isoError == 0x12)
            return finish(QStringLiteral("failed"), tr("The tag's DSFID is locked, so it can't be marked as ISO 28560-2. Replace the tag."));
        return readerFailure(error, tr("Couldn't write the DSFID (%1). Keep the item on the reader to finish."));
    }

    // Read it back: the data must be what was written and decode to the item.
    const int verifyBlocks = dataDone ? BlocksToRead : int(target.size() / blockSize);
    const auto check = reader.readBlocks(tag.uid, 0, verifyBlocks, &error);
    if (!check)
        return readerFailure(error, tr("Couldn't read the tag back to check it: %1."));
    const auto written = tags::decodeIso28560(check->data);
    if ((!dataDone && check->data != target) || !written || written->itemId != itemId) {
        result.insert("retry", true);
        return finish(QStringLiteral("failed"), tr("The tag didn't read back as item %1 after writing.").arg(itemId));
    }
    m_interrupted.remove(tag.uid);
    return finish(QStringLiteral("converted"),
                  dataDone ? tr("Finished an earlier conversion (AFI and DSFID).") : tr("Converted to ISO 28560-2."));
}
