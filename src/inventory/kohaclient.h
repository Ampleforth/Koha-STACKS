#pragma once

#include "inventorydata.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrlQuery>
#include <functional>
#include <memory>

class QNetworkReply;

// Koha's REST API: an OAuth2 client-credentials key, the lists the inventory
// form offers, one paged pull of items, and the one write STACKS makes, an
// item's Last seen date (only when the inventory setting asks for it).
// Requests go one at a time with a pause between them, and are retried when
// Koha or a firewall in front of it asks the client to slow down (HTTP 429).
// Every operation ends with exactly one of its result signals or failed(),
// unless it is cancelled.
class KohaClient : public QObject {
    Q_OBJECT

public:
    struct Config {
        QString baseUrl; // the staff interface, e.g. https://staff.example.org
        QString clientId;
        QString clientSecret;
    };

    explicit KohaClient(QObject *parent = nullptr);

    // The scheme, host and port of whatever was pasted: a staff page's
    // address works too. Empty when it isn't a web address.
    static QString normalizeBaseUrl(const QString &text);
    // An http:// address of a Koha on another computer: refused, since the
    // client secret would cross the network unencrypted. Only this computer
    // (localhost, as the tests use) may be reached over http.
    static bool plainHttp(const QString &text);

    void setConfig(const Config &config);
    Config config() const { return m_config; }
    bool configured() const;
    bool busy() const { return m_busy; }
    // Tests shorten the waits between requests and before retries.
    void setPacing(int gapMs, int retryDelayMs) {
        m_gapMs = gapMs;
        m_retryDelayMs = retryDelayMs;
    }
    void setPageSize(int size) { m_pageSize = size; }

    void test();
    // Libraries, shelving locations (as `library` sees them), collections and
    // item types for the inventory form; with `locationsOnly` just the
    // locations, after another library is chosen.
    void fetchOptions(const QString &library, bool locationsOnly = false);
    void pullItems(const inventory::Scope &scope);
    // The items with this barcode (none when Koha doesn't know it), for Tag
    // Writer. Ends with itemsFound or failed().
    void lookupBarcode(const QString &barcode);
    // Sets the item's last_seen_date (ISO 8601 with a UTC offset) and nothing
    // else. Ends with lastSeenUpdated, lastSeenSkipped when Koha can't take
    // it for this item alone, or failed() when no update would work.
    void updateLastSeen(qint64 biblioId, qint64 itemId, const QString &when);
    void cancel();

signals:
    void tested(bool ok, const QString &message);
    void optionsReady(const QVariantMap &options);
    void progress(int done, int total);
    void itemsReady(const QList<inventory::Item> &items);
    void itemsFound(const QString &barcode, const QList<inventory::Item> &items);
    void lastSeenUpdated(qint64 itemId);
    void lastSeenSkipped(qint64 itemId, const QString &reason);
    void failed(const QString &message);

private:
    struct Request {
        QString path; // under /api/v1/
        QUrlQuery query;
        QHash<QByteArray, QByteArray> headers;
    };
    struct Reply {
        QJsonDocument json;
        qint64 total = -1; // X-Total-Count
    };
    using Callback = std::function<void(const Reply &)>;
    using Finished = std::function<void(int status, const QByteArray &body, QNetworkReply *reply)>;
    enum class Operation { None, Test, Options, Pull, Update, Lookup };

    void begin(Operation operation);
    void finish();
    void fail(const QString &message);
    // One request at a time, at least the gap apart, with retries.
    void perform(const std::function<QNetworkReply *()> &start, const Finished &done, int attempt = 1);
    // `refused`, when set, handles HTTP 401, 403 and 404 instead of failing
    // the operation.
    void get(const Request &request, const Callback &done, const std::function<void()> &refused = {},
             bool tokenRefreshed = false);
    void requestToken(const std::function<void()> &next);
    bool needsToken() const;
    void putLastSeen(qint64 biblioId, qint64 itemId, const QString &when, bool tokenRefreshed);
    QNetworkRequest networkRequest(const QUrl &url) const;
    QString describeError(QNetworkReply *reply, int status, const QByteArray &body) const;
    // Asks again without the headers if Koha refuses them.
    void fetchList(const QString &path, const QHash<QByteArray, QByteArray> &headers,
                   const std::function<void(const QJsonArray &)> &done);
    // Like fetchList, but an empty list when Koha refuses or lacks it.
    void fetchOptional(const QString &path, const QHash<QByteArray, QByteArray> &headers,
                       const std::function<void(const QJsonArray &)> &done);
    void fetchLabels(const QString &library, int source, const std::shared_ptr<inventory::Labels> &labels,
                     const std::function<void()> &done);
    void pullPage(const QJsonObject &filter, qint64 after, int done, qint64 total,
                  const std::shared_ptr<inventory::Labels> &labels,
                  const std::shared_ptr<QList<inventory::Item>> &items);

    QNetworkAccessManager m_network;
    Config m_config;
    QString m_token;
    QElapsedTimer m_tokenAge;
    int m_tokenLifetime = 0;
    QElapsedTimer m_lastRequest;
    QNetworkReply *m_reply = nullptr;
    Operation m_operation = Operation::None;
    int m_generation = 0;
    bool m_busy = false;
    int m_gapMs = 1000;
    int m_retryDelayMs = 3000;
    int m_pageSize = 500;
};
