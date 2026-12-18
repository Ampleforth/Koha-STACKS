#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTcpServer>
#include <QUrl>

class QTcpSocket;

// A small web service on 127.0.0.1 that answers like MK Solutions'
// StaffStation (http://127.0.0.1:4039/mkStaffStationAPI), one of the RFID
// programs ByWater's Koha RFID plugin looks for from the staff interface:
// getItems lists the items on the reader and setSecurity turns an item's
// security on or off.
//
// Browsers let any web page send requests to it, so it answers only pages
// from the allowed sites (their CORS origin, such as https://staff.example.org)
// and programs on this computer that send no origin. A request carrying
// another Host than 127.0.0.1 or localhost is refused, against DNS rebinding.
class StaffService : public QObject {
    Q_OBJECT

public:
    static constexpr quint16 DefaultPort = 4039;
    struct Item {
        QString barcode;
        bool secure = true;
    };

    explicit StaffService(QObject *parent = nullptr);
    ~StaffService() override;

    bool listen(quint16 port = DefaultPort, QString *error = nullptr);
    void close();
    bool isListening() const { return m_server.isListening(); }
    quint16 port() const { return m_server.serverPort(); }

    // Origins such as "https://staff.example.org" (see originOf).
    void setAllowedOrigins(const QStringList &origins) { m_allowed = origins; }
    QStringList allowedOrigins() const { return m_allowed; }
    // What getItems lists.
    void setItems(const QList<Item> &items) { m_items = items; }
    // Answers the setSecurity request `id` (from securityRequested).
    void finishSecurity(int id, bool ok, const QString &message);

    // The origin a browser sends for pages at `url`: scheme://host[:port],
    // lower case, without the default port. Empty for anything but http(s).
    static QString originOf(const QUrl &url);

signals:
    // A page from an allowed site, or a program on this computer (origin
    // empty), asked for the items on the reader or changed security.
    void contacted(const QString &origin);
    // A page from a site that isn't allowed asked; it was turned away.
    void refused(const QString &origin);
    // Koha asks to turn the security of `barcode` on or off; answer with
    // finishSecurity(id, ...). A request not answered in time gets an error.
    void securityRequested(int id, const QString &barcode, bool secure, const QString &origin);

private:
    struct Request {
        QByteArray method;
        QByteArray path;
        QHash<QByteArray, QByteArray> headers; // names in lower case
        QByteArray body;
    };
    struct Pending {
        QPointer<QTcpSocket> socket;
        QString origin;
        QString barcode;
        bool secure = true;
    };
    void accept();
    void readFrom(QTcpSocket *socket);
    void handle(QTcpSocket *socket, const Request &request);
    void respond(QTcpSocket *socket, int status, const QByteArray &body, const QString &origin,
                 const QList<QPair<QByteArray, QByteArray>> &extraHeaders = {});
    QByteArray itemsXml() const;

    QTcpServer m_server;
    QStringList m_allowed;
    QList<Item> m_items;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QHash<int, Pending> m_pending;
    int m_nextId = 1;
};
