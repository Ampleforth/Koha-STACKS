#pragma once

#include "feigprotocol.h"
#include "transport.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <functional>
#include <optional>

// ISO 15693 tag operations through a FEIG reader's ISO host commands (0xB0).
// Tags are addressed by UID in the byte order the inventory returns it.
class FeigReader {
public:
    struct Error {
        QString text;
        bool lost = false;    // the reader is gone, reconnect
        quint8 status = 0;    // FEIG status byte
        quint8 isoError = 0;  // ISO 15693 error code when status is 0x95
    };
    struct InventoryTag {
        QByteArray uid;
        quint8 dsfid = 0;
        quint8 type = 0;
    };
    struct Blocks {
        int blockSize = 4;
        QByteArray data;     // tag order
        QList<bool> locked;
        bool lockKnown = true; // false when the tag wouldn't report its lock status
    };
    struct SystemInfo {
        quint8 dsfid = 0;
        quint8 afi = 0;
        // The two memory size bytes as the reader sent them: block size - 1
        // (low 5 bits) and block count - 1, in an order blockCount() works out.
        QByteArray memorySize;
        std::optional<quint8> icReference;
        // Blocks on the tag, given the block size a read returned; nullopt
        // when the reply doesn't say.
        std::optional<int> blockCount(int blockSize) const;
    };

    explicit FeigReader(Transport &transport) : m_transport(transport) {}

    void setAddress(quint8 address) { m_address = address; }
    quint8 address() const { return m_address; }
    void setAdvancedProtocol(bool advanced) { m_advanced = advanced; }
    bool advancedProtocol() const { return m_advanced; }
    // FEIG readers deliver and take each block's bytes in reverse order.
    void setReverseBlockBytes(bool reverse) { m_reverse = reverse; }
    // Called with every request and its reply (empty, with an error, when none came).
    using Logger = std::function<void(const QByteArray &request, const QByteArray &response, const QString &error)>;
    void setLogger(Logger logger) { m_logger = std::move(logger); }

    std::optional<QString> softwareVersion(Error *error);
    std::optional<QList<InventoryTag>> inventory(Error *error);
    std::optional<Blocks> readBlocks(const QByteArray &uid, int first, int count, Error *error);
    bool writeBlocks(const QByteArray &uid, int first, int blockSize, const QByteArray &data, Error *error);
    bool writeAfi(const QByteArray &uid, quint8 afi, Error *error);
    bool writeDsfid(const QByteArray &uid, quint8 dsfid, Error *error);
    std::optional<SystemInfo> systemInfo(const QByteArray &uid, Error *error);
    // Whether the tag is in the field, asked by its UID: true when it answers
    // (an ISO error is an answer), false when the reader finds no tag, and
    // nothing when the reader couldn't tell.
    std::optional<bool> answers(const QByteArray &uid, Error *error);
    // The reader's WR-OPTION setting (feig::WriteOption), from CFG4 in its
    // RAM; reading it changes nothing.
    std::optional<quint8> writeOption(Error *error);

private:
    struct Reply {
        quint8 status = 0;
        QByteArray data;
    };
    std::optional<Reply> exchange(quint8 command, const QByteArray &data, Error *error);
    std::optional<Reply> isoCommand(quint8 code, const QByteArray &uid, const QByteArray &args, Error *error,
                                    quint8 mode = feig::Addressed);
    bool expectOk(const std::optional<Reply> &reply, Error *error);
    QByteArray orderBlock(const QByteArray &bytes) const;

    Transport &m_transport;
    quint8 m_address = 0xFF;
    bool m_reverse = true;
    bool m_advanced = false;
    Logger m_logger;
};
