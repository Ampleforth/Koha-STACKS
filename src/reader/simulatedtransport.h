#pragma once

#include "feigprotocol.h"
#include "transport.h"

#include <QList>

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
    // Like readers that only answer their own bus address (00), not FF.
    void setAnswersBroadcast(bool answers) { m_answersBroadcast = answers; }
    void addTag(const Tag &tag) { m_tags.append(tag); }
    void clearTags() { m_tags.clear(); }
    QList<Tag> tags() const { return m_tags; }

    // A fictional tag of the given kind: "itg16", "techlogic", "techlogic7",
    // "iso", "blank", "locked" (ITG 16 with a locked block) or "unknown".
    static Tag makeTag(const QString &kind, int serial);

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
    bool m_answersBroadcast = true;
};
