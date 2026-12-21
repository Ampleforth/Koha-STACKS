#pragma once

#include "feigprotocol.h"
#include "transport.h"

#include <QList>
#include <QSet>

// A FEIG HF reader with tags on it, answering the same protocol frames as the
// real one. It lets the UI be previewed without hardware and the reader code be
// tested end to end. Tag memory is kept in tag order and served per block in
// FEIG's reversed byte order, as a real reader delivers it.
class SimulatedTransport final : public Transport {
public:
    struct Tag {
        QByteArray uid;
        quint8 dsfid = 0;
        quint8 afi = 0;
        int blockSize = 4;
        QByteArray memory;   // blockSize × block count, tag order
        QList<bool> locked;  // per block
        bool afiLocked = false;
        bool dsfidLocked = false;
        QList<bool> readProtected; // per block, like a password-protected page; empty for none
        // NXP ICODE SLI: a locked block, AFI or DSFID answers 0F rather than
        // 12, and writes with the ISO option flag set are refused with 0F.
        bool icodeSli = false;
        bool hidesLocks = false; // refuses the read option that reports locks
    };

    bool open(QString *error) override;
    void close() override { m_open = false; }
    bool isOpen() const override { return m_open; }
    QByteArray transceive(const QByteArray &request, QString *error, bool *lost) override;
    QString name() const override;

    void setLatency(int milliseconds) { m_latency = milliseconds; }
    void setReverseBlockBytes(bool reverse) { m_reverse = reverse; }
    void setUnplugged(bool unplugged) { m_unplugged = unplugged; }
    // The block write after `count` successful ones fails once with an RF
    // error, as when an item is lifted part way.
    void failWritesAfter(int count) { m_writesBeforeFailure = count; }
    // The next `count` AFI writes fail with an RF error, as with a tag at the
    // edge of the reader's field.
    void failAfiWrites(int count) { m_afiWriteFailures = count; }
    // Like a reader set to report each tag once: the inventory leaves out a
    // tag it has reported until the tag leaves the field.
    void setReportsOnce(bool once) { m_reportsOnce = once; }
    // Like readers that only answer their own bus address (00), not FF.
    void setAnswersBroadcast(bool answers) { m_answersBroadcast = answers; }
    // The reader's WR-OPTION (feig::WriteOption) in CFG4.
    void setWriteOption(quint8 option) { m_writeOption = option; }
    void addTag(const Tag &tag) { m_tags.append(tag); }
    void clearTags() { m_tags.clear(); }
    QList<Tag> tags() const { return m_tags; }

    // A fictional tag of the given kind: "itg16", "techlogic", "techlogic7",
    // "iso", "blank", "locked" (ITG 16 with a locked block), "unknown", or
    // "sli" and "sli-locked": Tech Logic on an NXP ICODE SLI with "W_OK" in
    // its last block, the second with the Tech Logic blocks (3 and 4) locked.
    // A fictional tag of this kind; it holds `barcode` when one is given.
    static Tag makeTag(const QString &kind, int serial, const QString &barcode = {});

private:
    QByteArray handle(const feig::Frame &request);
    QByteArray isoCommand(quint8 address, const QByteArray &data);
    Tag *find(const QByteArray &uid);

    QList<Tag> m_tags;
    bool m_open = false;
    bool m_unplugged = false;
    bool m_reverse = true;
    int m_latency = 0;
    int m_writesBeforeFailure = -1;
    int m_afiWriteFailures = 0;
    bool m_answersBroadcast = true;
    bool m_reportsOnce = false;
    QSet<QByteArray> m_reported;
    quint8 m_writeOption = feig::WriteOptionAutomatic;
};
