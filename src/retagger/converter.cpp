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

// "3", "3 and 4", "3, 4 and 27".
QString blockList(const QList<int> &blocks) {
    QStringList numbers;
    for (const int block : blocks)
        numbers << QString::number(block);
    if (numbers.size() < 2)
        return numbers.join(QString());
    const QString last = numbers.takeLast();
    return Converter::tr("%1 and %2").arg(numbers.join(QStringLiteral(", ")), last);
}

} // namespace

quint8 Converter::targetAfi(const StationSettings &settings, std::optional<quint8> current, tags::Format format) {
    if (settings.afiMode == u"loan")
        return settings.afiLoan;
    if (settings.afiMode == u"keep" && current) {
        // Checked-out values of the legacy and ISO data models. 3M uses DA for
        // checked out and D7 for secured (Biblio::RFID::RFID501); ITG 16 and
        // Tech Logic 00 for security off and 01 for on.
        if (tags::afiOnLoan(*current, settings.afiLoan, format))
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
    const QString rememberedId = m_interrupted.value(tag.uid).itemId;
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

    // Resuming, the old data is half overwritten and no longer says what the
    // AFI meant: keep what was decided when the write began.
    const quint8 afiTarget = remembered && settings.afiMode == u"keep" ? m_interrupted.value(tag.uid).afi
                                                                       : targetAfi(settings, afi, reading.format);
    result.insert("afi", hexText(afiTarget));
    if (!settings.writeTags)
        return finish(QStringLiteral("readonly"),
                      tr("Read only: item %1 would be written as ISO 28560-2 with AFI %2.").arg(itemId, hexText(afiTarget)));

    Start start{*blocks, afi, dsfid};
    return writeIso(reader, tag, start, itemId, dataDone, afiTarget, Purpose::Convert, result, settings, phase);
}

QVariantMap Converter::writeIso(FeigReader &reader, const FeigReader::InventoryTag &tag, Start &start,
                                const QString &itemId, bool dataDone, quint8 afiTarget, Purpose purpose,
                                QVariantMap result, const StationSettings &settings, const PhaseCallback &phase) {
    const QString uidText = tags::hex(tag.uid, {});
    const std::optional<quint8> afi = start.afi;
    const quint8 dsfid = start.dsfid;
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
    FeigReader::Error error;

    phase(QStringLiteral("writing"), uidText);
    // Error 0F is all an older NXP ICODE SLI says when a block, the AFI or the
    // DSFID is locked, and when a write comes with the ISO option flag set,
    // which FEIG readers do for every chip when WR-OPTION is set to 1.
    std::optional<bool> optionOne;
    auto readerForcesOptionOne = [&] {
        if (!optionOne) {
            FeigReader::Error ignored;
            const auto option = reader.writeOption(&ignored);
            optionOne = option && *option == feig::WriteOptionOne;
        }
        return *optionOne;
    };
    auto optionRefused = [&](const QString &what) {
        return finish(QStringLiteral("failed"),
                      tr("The tag refused to write %1 (tag error 0F): the reader is set to write with the ISO option "
                         "flag on, which older NXP ICODE SLI tags refuse. Set the reader's ISO 15693 write option to "
                         "automatic in ISOStart+ (CFG4 Transponder Parameters), then try again.").arg(what));
    };
    const int blockSize = start.blocks.blockSize;
    QByteArray target;
    // Locked blocks past the end of the new data: they keep their old bytes,
    // which readers never reach because the data ends with a zero byte.
    QList<int> keptLocked;
    if (!dataDone) {
        QString encodeError;
        const QByteArray encoded = tags::encodeIso28560(itemId, settings.ownerInstitution, &encodeError);
        if (encoded.isEmpty())
            return finish(QStringLiteral("failed"), encodeError);
        // Keep a zero byte after the data, and clear at least the blocks the
        // legacy formats used.
        const int needed = int((encoded.size() + blockSize) / blockSize);
        const int count = qMax(needed, int(start.blocks.locked.size()));
        if (count > start.blocks.locked.size()) {
            const auto more = reader.readBlocks(tag.uid, int(start.blocks.locked.size()),
                                                   count - int(start.blocks.locked.size()), &error);
            if (!more)
                return readerFailure(error, tr("Couldn't read the rest of the tag: %1."));
            start.blocks.data += more->data;
            start.blocks.locked += more->locked;
        }
        target = encoded;
        target.resize(count * blockSize, '\0');
        auto keep = [&](int block, const QByteArray &bytes) {
            keptLocked.append(block);
            target.replace(block * blockSize, blockSize, bytes);
        };
        auto lockedFailure = [&](int block) {
            return finish(QStringLiteral("failed"),
                          tr("Block %1 of this tag is locked, so it can't be rewritten. Replace the tag.").arg(block));
        };
        QList<int> changed;
        for (int block = 0; block < count; ++block) {
            if (target.mid(block * blockSize, blockSize) == start.blocks.data.mid(block * blockSize, blockSize))
                continue;
            if (start.blocks.locked.value(block)) {
                if (block < needed)
                    return lockedFailure(block);
                keep(block, start.blocks.data.mid(block * blockSize, blockSize));
                continue;
            }
            changed.append(block);
        }
        // Highest block first and block 0 last: until block 0 is written the
        // tag can't pass as ISO, and once it is, all the data is there.
        m_interrupted.insert(tag.uid, {itemId, afiTarget});
        std::reverse(changed.begin(), changed.end());
        for (const int block : std::as_const(changed)) {
            if (reader.writeBlocks(tag.uid, block, blockSize, target.mid(block * blockSize, blockSize), &error))
                continue;
            if (error.isoError != 0x12 && error.isoError != 0x0F)
                return readerFailure(error, tr("Writing stopped part way (%1). Keep the item on the reader to finish."));
            if (error.isoError == 0x0F && readerForcesOptionOne())
                return optionRefused(tr("block %1").arg(block));
            // Past the new data the old bytes can stay: readers stop at the zero byte.
            if (block >= needed) {
                keep(block, start.blocks.data.mid(block * blockSize, blockSize));
                continue;
            }
            // Ask the tag whether the block is locked; some only say so now.
            FeigReader::Error ignored;
            const auto now = reader.readBlocks(tag.uid, block, 1, &ignored);
            const bool lockReported = now && now->lockKnown && !now->locked.isEmpty();
            if (error.isoError == 0x12 || (lockReported && now->locked.first()))
                return lockedFailure(block);
            if (lockReported) {
                result.insert("retry", true);
                return finish(QStringLiteral("failed"),
                              tr("The tag refused to write block %1 (tag error 0F), though the block isn't locked. "
                                 "Try again with the item flat on the reader.").arg(block));
            }
            return finish(QStringLiteral("failed"),
                          tr("The tag refused to write block %1 (tag error 0F). Older NXP ICODE SLI tags answer that "
                             "way when a block is locked, and this tag doesn't report its locks. Replace the tag.")
                              .arg(block));
        }
        std::sort(keptLocked.begin(), keptLocked.end());
    }
    if ((!afi || *afi != afiTarget) && !reader.writeAfi(tag.uid, afiTarget, &error)) {
        if (error.isoError == 0x0F && readerForcesOptionOne())
            return optionRefused(tr("the AFI"));
        if (error.isoError == 0x12 || error.isoError == 0x0F)
            return finish(QStringLiteral("failed"), tr("The tag's AFI is locked, so security gates may not read it. Replace the tag."));
        return readerFailure(error, tr("Couldn't write the AFI (%1). Keep the item on the reader to finish."));
    }
    if (dsfid != tags::IsoDsfid && !reader.writeDsfid(tag.uid, tags::IsoDsfid, &error)) {
        if (error.isoError == 0x0F && readerForcesOptionOne())
            return optionRefused(tr("the DSFID"));
        if (error.isoError == 0x12 || error.isoError == 0x0F)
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
    const bool writing = purpose == Purpose::Write;
    const QString outcome = writing ? QStringLiteral("written") : QStringLiteral("converted");
    if (!keptLocked.isEmpty()) {
        const QString done = writing ? tr("Written as ISO 28560-2.") : tr("Converted to ISO 28560-2.");
        return finish(outcome, done + u' '
                                   + (keptLocked.size() == 1 ? tr("Block %1 is locked, so its old bytes stay, after the "
                                                                  "end of the new data, where readers stop.")
                                                             : tr("Blocks %1 are locked, so their old bytes stay, after "
                                                                  "the end of the new data, where readers stop."))
                                         .arg(blockList(keptLocked)));
    }
    if (dataDone)
        return finish(outcome, writing ? tr("Finished writing the tag (AFI and DSFID).")
                                       : tr("Finished an earlier conversion (AFI and DSFID)."));
    return finish(outcome, writing ? tr("Written as ISO 28560-2.") : tr("Converted to ISO 28560-2."));
}

QVariantMap Converter::write(FeigReader &reader, const FeigReader::InventoryTag &tag, const StationSettings &settings,
                             const QString &itemId, bool overwrite, const PhaseCallback &phase) {
    const QString uidText = tags::hex(tag.uid, {});
    QVariantMap result{{"time", QDateTime::currentDateTime().toString(Qt::ISODate)},
                       {"uid", uidText},
                       {"from", tags::formatKey(tags::Format::Unknown)},
                       {"fromName", tags::formatName(tags::Format::Unknown)},
                       {"itemId", itemId},
                       {"oldItemId", QString()},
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
    result.insert("oldItemId", reading.itemId);
    result.insert("detail", reading.detail);
    const QString held = reading.format == tags::Format::Blank ? tr("The tag is blank.")
                       : !reading.itemId.isEmpty()
                           ? tr("The tag holds item %1 (%2).").arg(reading.itemId, tags::formatName(reading.format))
                       : reading.format == tags::Format::Unknown ? tr("The tag holds data STACKS doesn't recognise.")
                                                                 : tr("The tag holds %1 data.").arg(tags::formatName(reading.format));
    if (itemId.isEmpty())
        return finish(QStringLiteral("read"), held);
    if (const QString problem = tags::barcodeProblem(itemId, settings.decode.rules); !problem.isEmpty())
        return finish(QStringLiteral("failed"), problem);

    bool dataDone = false;
    // A write this session stopped part way: the tag holds a mix of old and
    // new data, and is finished without asking again.
    const bool resuming = m_interrupted.value(tag.uid).itemId == itemId;
    if (reading.format == tags::Format::Iso28560 && reading.itemId == itemId) {
        // DSFID 06 is written last, so it marks a finished write.
        if (dsfid == tags::IsoDsfid) {
            m_interrupted.remove(tag.uid);
            const bool afiExpected = !afi || *afi == settings.afiSecured || *afi == settings.afiLoan;
            return finish(QStringLiteral("already"),
                          afiExpected ? tr("The tag already holds item %1.").arg(itemId)
                                      : tr("The tag already holds item %1, but its AFI is %2 rather than %3 or %4.")
                                            .arg(itemId, hexText(*afi), hexText(settings.afiSecured), hexText(settings.afiLoan)));
        }
        dataDone = true;
    } else if (resuming) {
        result.insert("detail", tr("Resuming a write that stopped part way."));
    } else if (reading.format != tags::Format::Blank && !overwrite) {
        return finish(QStringLiteral("occupied"), held);
    }

    // A new item is in the library: secured, unless items are written as on loan.
    const quint8 afiTarget = targetAfi(settings, std::nullopt, tags::Format::Blank);
    result.insert("afi", hexText(afiTarget));
    Start start{*blocks, afi, dsfid};
    return writeIso(reader, tag, start, itemId, dataDone, afiTarget, Purpose::Write, result, settings, phase);
}
