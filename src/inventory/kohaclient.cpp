#include "kohaclient.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <algorithm>

namespace {

constexpr int MaxAttempts = 6;
constexpr int MaxRetryDelayMs = 60000;
constexpr int TransferTimeoutMs = 120000;

bool retryable(QNetworkReply::NetworkError error, int status) {
    if (status == 429 || status == 502 || status == 503 || status == 504)
        return true;
    if (status != 0)
        return false;
    switch (error) {
    case QNetworkReply::TimeoutError:
    case QNetworkReply::OperationCanceledError: // the transfer timeout
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::ProxyTimeoutError:
        return true;
    default:
        return false;
    }
}

// The "error" or first "errors" message of a Koha JSON error body.
QString kohaMessage(const QByteArray &body) {
    const QJsonObject json = QJsonDocument::fromJson(body).object();
    if (const QJsonValue error = json.value("error"); error.isString())
        return error.toString();
    const QJsonArray errors = json.value("errors").toArray();
    return errors.isEmpty() ? QString() : errors.first().toObject().value("message").toString();
}

QVariantList sortedByName(QVariantList list) {
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().compare(b.toMap().value("name").toString(), Qt::CaseInsensitive) < 0;
    });
    return list;
}

} // namespace

KohaClient::KohaClient(QObject *parent) : QObject(parent) {}

QString KohaClient::normalizeBaseUrl(const QString &text) {
    QString input = text.trimmed();
    if (input.isEmpty())
        return {};
    if (!input.contains(QStringLiteral("://")))
        input.prepend(QStringLiteral("https://"));
    const QUrl url(input);
    if (!url.isValid() || url.host().isEmpty() || (url.scheme() != u"https" && url.scheme() != u"http")
        || plainHttp(input))
        return {};
    QUrl base;
    base.setScheme(url.scheme());
    base.setHost(url.host());
    base.setPort(url.port());
    return base.toString();
}

bool KohaClient::plainHttp(const QString &text) {
    const QUrl url(text.trimmed());
    if (url.scheme().compare(u"http", Qt::CaseInsensitive) != 0 || url.host().isEmpty())
        return false;
    const QString host = url.host();
    return host.compare(u"localhost", Qt::CaseInsensitive) != 0 && !QHostAddress(host).isLoopback();
}

void KohaClient::setConfig(const Config &config) {
    const Config normalized{normalizeBaseUrl(config.baseUrl), config.clientId.trimmed(), config.clientSecret.trimmed()};
    if (normalized.baseUrl != m_config.baseUrl || normalized.clientId != m_config.clientId
        || normalized.clientSecret != m_config.clientSecret)
        m_token.clear();
    m_config = normalized;
}

bool KohaClient::configured() const {
    return !m_config.baseUrl.isEmpty() && !m_config.clientId.isEmpty() && !m_config.clientSecret.isEmpty();
}

void KohaClient::begin(Operation operation) {
    cancel();
    m_operation = operation;
    m_busy = true;
}

void KohaClient::finish() {
    m_busy = false;
    m_operation = Operation::None;
}

void KohaClient::fail(const QString &message) {
    const Operation operation = m_operation;
    ++m_generation; // drop anything still on its way
    finish();
    if (operation == Operation::Test)
        emit tested(false, message);
    else
        emit failed(message);
}

void KohaClient::cancel() {
    ++m_generation;
    if (QNetworkReply *reply = std::exchange(m_reply, nullptr))
        reply->abort();
    finish();
}

QNetworkRequest KohaClient::networkRequest(const QUrl &url) const {
    QNetworkRequest request(url);
    // An honest, specific user agent: Cloudflare in front of some Koha sites
    // rejects generic library agents.
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("STACKS/%1 (Koha inventory)").arg(STACKS_VERSION));
    request.setRawHeader("Accept", "application/json");
    request.setTransferTimeout(TransferTimeoutMs);
    return request;
}

void KohaClient::perform(const std::function<QNetworkReply *()> &start, const Finished &done, int attempt) {
    const int generation = m_generation;
    const qint64 wait = m_lastRequest.isValid() ? qMax<qint64>(0, m_gapMs - m_lastRequest.elapsed()) : 0;
    QTimer::singleShot(int(wait), this, [=] {
        if (generation != m_generation)
            return;
        m_lastRequest.restart();
        QNetworkReply *reply = start();
        m_reply = reply;
        connect(reply, &QNetworkReply::finished, this, [=] {
            reply->deleteLater();
            if (m_reply == reply)
                m_reply = nullptr;
            if (generation != m_generation)
                return;
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (retryable(reply->error(), status) && attempt < MaxAttempts) {
                bool ok = false;
                const int after = reply->rawHeader("Retry-After").toInt(&ok);
                const int delay = qMin(MaxRetryDelayMs, ok && after > 0 ? after * 1000 : m_retryDelayMs << (attempt - 1));
                QTimer::singleShot(delay, this, [=] {
                    if (generation == m_generation)
                        perform(start, done, attempt + 1);
                });
                return;
            }
            done(status, reply->readAll(), reply);
        });
    });
}

void KohaClient::requestToken(const std::function<void()> &next) {
    const QUrl url(m_config.baseUrl + QStringLiteral("/api/v1/oauth/token"));
    // Percent-encoded by hand: QUrlQuery leaves '+' alone, which a form body
    // would read as a space.
    const QByteArray body = "grant_type=client_credentials&client_id=" + QUrl::toPercentEncoding(m_config.clientId)
                          + "&client_secret=" + QUrl::toPercentEncoding(m_config.clientSecret);
    perform(
        [=] {
            QNetworkRequest request = networkRequest(url);
            request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
            return m_network.post(request, body);
        },
        [=](int status, const QByteArray &reply, QNetworkReply *network) {
            const QJsonObject json = QJsonDocument::fromJson(reply).object();
            if (status == 200 && json.value("access_token").isString()) {
                m_token = json.value("access_token").toString();
                m_tokenLifetime = json.value("expires_in").toInt(3600);
                m_tokenAge.start();
                next();
                return;
            }
            if (status == 400 || status == 401 || status == 403) {
                const QString reason = kohaMessage(reply);
                fail(tr("Koha didn't accept the API key (%1). Check the client ID and secret in Settings → Koha, and "
                        "that Koha allows API keys (the RESTOAuth2ClientCredentials system preference).")
                         .arg(reason.isEmpty() ? tr("HTTP %1").arg(status) : reason));
                return;
            }
            fail(describeError(network, status, reply));
        });
}

bool KohaClient::needsToken() const {
    const bool expired = m_tokenAge.isValid() && m_tokenAge.elapsed() > qint64(m_tokenLifetime - 60) * 1000;
    return m_token.isEmpty() || expired;
}

void KohaClient::get(const Request &request, const Callback &done, const std::function<void()> &refused,
                     bool tokenRefreshed) {
    if (needsToken()) {
        requestToken([=] { get(request, done, refused, tokenRefreshed); });
        return;
    }
    QUrl url(m_config.baseUrl + QStringLiteral("/api/v1/") + request.path);
    url.setQuery(request.query);
    perform(
        [=] {
            QNetworkRequest network = networkRequest(url);
            network.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
            for (auto it = request.headers.cbegin(); it != request.headers.cend(); ++it)
                network.setRawHeader(it.key(), it.value());
            return m_network.get(network);
        },
        [=](int status, const QByteArray &body, QNetworkReply *reply) {
            if (status == 401 && !tokenRefreshed) {
                m_token.clear();
                get(request, done, refused, true);
                return;
            }
            if (refused && (status == 401 || status == 403 || status == 404)) {
                refused();
                return;
            }
            if (reply->error() != QNetworkReply::NoError || status != 200) {
                fail(describeError(reply, status, body));
                return;
            }
            QJsonParseError error;
            Reply result;
            result.json = QJsonDocument::fromJson(body, &error);
            if (error.error != QJsonParseError::NoError) {
                fail(describeError(reply, 0 - status, body));
                return;
            }
            bool ok = false;
            const qint64 total = reply->rawHeader("X-Total-Count").toLongLong(&ok);
            result.total = ok ? total : -1;
            done(result);
        });
}

QString KohaClient::describeError(QNetworkReply *reply, int status, const QByteArray &body) const {
    const QString host = QUrl(m_config.baseUrl).host();
    const bool html = reply->header(QNetworkRequest::ContentTypeHeader).toString().contains(u"html")
                   || body.trimmed().startsWith('<');
    // Negative: a 200 whose body wasn't JSON.
    if (status < 0 || (html && status != 0))
        return tr("Koha answered with a web page instead of data (HTTP %1). A firewall in front of Koha, such as "
                  "Cloudflare, may be blocking this computer: try again from the library's network, or check the "
                  "Koha address in Settings → Koha.").arg(qAbs(status));
    if (status == 0)
        return tr("Couldn't reach Koha at %1: %2").arg(host, reply->errorString());
    const QString detail = kohaMessage(body);
    switch (status) {
    case 401:
        return tr("Koha didn't accept the API key (%1). Check the client ID and secret in Settings → Koha.")
            .arg(detail.isEmpty() ? tr("HTTP 401") : detail);
    case 403:
        return tr("The API key isn't allowed to read this (%1). Its Koha staff user needs the catalogue permission.")
            .arg(detail.isEmpty() ? tr("HTTP 403") : detail);
    case 404:
        return tr("Koha's REST API wasn't found at %1. Enter the address of Koha's staff interface.").arg(host);
    case 429:
        return tr("Koha keeps asking this computer to slow down (HTTP 429). Wait a few minutes and try again.");
    default:
        return detail.isEmpty() ? tr("Koha answered HTTP %1.").arg(status) : tr("Koha answered HTTP %1: %2").arg(status).arg(detail);
    }
}

void KohaClient::updateLastSeen(qint64 biblioId, qint64 itemId, const QString &when) {
    begin(Operation::Update);
    if (!configured())
        return fail(tr("Enter Koha's address, the client ID and the client secret first."));
    putLastSeen(biblioId, itemId, when, false);
}

void KohaClient::putLastSeen(qint64 biblioId, qint64 itemId, const QString &when, bool tokenRefreshed) {
    if (needsToken()) {
        requestToken([=] { putLastSeen(biblioId, itemId, when, tokenRefreshed); });
        return;
    }
    const QUrl url(m_config.baseUrl + QStringLiteral("/api/v1/biblios/%1/items/%2").arg(biblioId).arg(itemId));
    // Koha sets only the fields sent. Repeating it after a timeout is safe.
    const QByteArray body = QJsonDocument(QJsonObject{{"last_seen_date", when}}).toJson(QJsonDocument::Compact);
    perform(
        [=] {
            QNetworkRequest network = networkRequest(url);
            network.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
            network.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            return m_network.put(network, body);
        },
        [=](int status, const QByteArray &reply, QNetworkReply *network) {
            if (status == 401 && !tokenRefreshed) {
                m_token.clear();
                putLastSeen(biblioId, itemId, when, true);
                return;
            }
            if (status == 200) {
                finish();
                emit lastSeenUpdated(itemId);
                return;
            }
            const QJsonObject json = QJsonDocument::fromJson(reply).object();
            const QString detail = kohaMessage(reply);
            // Koha's own "not found" names the record; the API router's
            // (no such route, before Koha 23.05) comes as an "errors" list.
            const bool itemGone = (status == 404 && json.value("error").isString())
                               || (status == 400 && detail.contains(u"not found", Qt::CaseInsensitive));
            if (itemGone || status == 409) {
                finish();
                emit lastSeenSkipped(itemId, itemGone ? tr("Koha no longer has this item.")
                                                      : tr("Koha refused the update: %1").arg(detail));
                return;
            }
            if (status == 403)
                return fail(tr("The API key isn't allowed to change items (%1). Its Koha staff user needs the edit_items "
                               "permission (Cataloging: edit items) to update Last seen.")
                                .arg(detail.isEmpty() ? tr("HTTP 403") : detail));
            if (status == 404 || status == 405)
                return fail(tr("This Koha can't update items through its API (HTTP %1). That came in Koha 23.05.").arg(status));
            fail(describeError(network, status, reply));
        });
}

void KohaClient::test() {
    begin(Operation::Test);
    if (!configured())
        return fail(tr("Enter Koha's address, the client ID and the client secret first."));
    Request request{QStringLiteral("libraries"), QUrlQuery{{QStringLiteral("_per_page"), QStringLiteral("1")}}, {}};
    get(request, [this](const Reply &reply) {
        const QString host = QUrl(m_config.baseUrl).host();
        finish();
        emit tested(true, reply.total >= 0 ? tr("Connected to Koha at %1, which has %n libraries.", nullptr, int(reply.total)).arg(host)
                                           : tr("Connected to Koha at %1.").arg(host));
    });
}

void KohaClient::fetchList(const QString &path, const QHash<QByteArray, QByteArray> &headers,
                           const std::function<void(const QJsonArray &)> &done) {
    Request request{path, QUrlQuery{{QStringLiteral("_per_page"), QStringLiteral("-1")}}, headers};
    std::function<void()> refused;
    if (!headers.isEmpty())
        refused = [=] { fetchList(path, {}, done); };
    get(request, [done](const Reply &reply) { done(reply.json.array()); }, refused);
}

void KohaClient::fetchOptions(const QString &library, bool locationsOnly) {
    begin(Operation::Options);
    if (!configured())
        return fail(tr("Set up the Koha connection in Settings → Koha first."));
    auto options = std::make_shared<QVariantMap>();
    options->insert("library", library);
    // Shelving locations can be limited to libraries; ask as that library sees them.
    QHash<QByteArray, QByteArray> libraryHeader;
    if (!library.isEmpty())
        libraryHeader.insert("x-koha-library", library.toUtf8());
    auto values = [](const QJsonArray &list) {
        QVariantList result;
        for (const QJsonValue &value : list) {
            const QJsonObject av = value.toObject();
            const QString code = av.value("value").toString();
            if (code.isEmpty())
                continue;
            const QString description = av.value("description").toString().trimmed();
            result.append(QVariantMap{{"id", code}, {"name", description.isEmpty() ? code : description}});
        }
        return sortedByName(result);
    };
    if (locationsOnly) {
        fetchList(QStringLiteral("authorised_value_categories/LOC/authorised_values"), libraryHeader,
                  [=](const QJsonArray &locations) {
            options->insert("locations", values(locations));
            finish();
            emit optionsReady(*options);
        });
        return;
    }
    fetchList(QStringLiteral("libraries"), {}, [=](const QJsonArray &list) {
        QVariantList libraries;
        for (const QJsonValue &value : list) {
            const QJsonObject json = value.toObject();
            libraries.append(QVariantMap{{"id", json.value("library_id").toString()}, {"name", json.value("name").toString()}});
        }
        options->insert("libraries", sortedByName(libraries));
        fetchList(QStringLiteral("authorised_value_categories/LOC/authorised_values"), libraryHeader,
                  [=](const QJsonArray &locations) {
            options->insert("locations", values(locations));
            fetchList(QStringLiteral("authorised_value_categories/CCODE/authorised_values"), {},
                      [=](const QJsonArray &collections) {
                options->insert("collections", values(collections));
                fetchList(QStringLiteral("item_types"), {}, [=](const QJsonArray &types) {
                    QVariantList itemTypes;
                    for (const QJsonValue &value : types) {
                        const QJsonObject json = value.toObject();
                        const QString id = json.value("item_type_id").toString();
                        const QString name = json.value("description").toString().trimmed();
                        itemTypes.append(QVariantMap{{"id", id}, {"name", name.isEmpty() ? id : name}});
                    }
                    options->insert("itemTypes", sortedByName(itemTypes));
                    finish();
                    emit optionsReady(*options);
                });
            });
        });
    });
}

void KohaClient::pullItems(const inventory::Scope &scope) {
    begin(Operation::Pull);
    if (!configured())
        return fail(tr("Set up the Koha connection in Settings → Koha first."));
    if (scope.library.isEmpty())
        return fail(tr("Choose a library."));
    // Koha can name each item's codes and statuses itself (the +strings
    // embed), but that doubles the time every page takes. A few short lists
    // fetched first do the same.
    auto labels = std::make_shared<inventory::Labels>();
    const QJsonObject filter = scope.kohaFilter();
    fetchLabels(scope.library, 0, labels, [=] {
        pullPage(filter, 0, 0, -1, labels, std::make_shared<QList<inventory::Item>>());
    });
}

void KohaClient::lookupBarcode(const QString &barcode) {
    begin(Operation::Lookup);
    if (!configured())
        return fail(tr("Set up the Koha connection in Settings → Koha first."));
    // Encoded by hand, like the pull's filter: QUrlQuery leaves '+' alone.
    const QJsonObject filter{{"external_id", barcode}};
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("_per_page"), QStringLiteral("5"));
    query.addQueryItem(QStringLiteral("q"),
                       QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(filter).toJson(QJsonDocument::Compact)))));
    const Request request{QStringLiteral("items"), query, {{"x-koha-embed", "biblio"}}};
    get(request, [this, barcode](const Reply &reply) {
        QList<inventory::Item> items;
        for (const QJsonValue &value : reply.json.array())
            items.append(inventory::Item::fromKoha(value.toObject()));
        finish();
        emit itemsFound(barcode, items);
    });
}

void KohaClient::fetchOptional(const QString &path, const QHash<QByteArray, QByteArray> &headers,
                               const std::function<void(const QJsonArray &)> &done) {
    Request request{path, QUrlQuery{{QStringLiteral("_per_page"), QStringLiteral("-1")}}, headers};
    get(request, [done](const Reply &reply) { done(reply.json.array()); }, [=] {
        if (headers.isEmpty())
            done({});
        else
            fetchOptional(path, {}, done);
    });
}

void KohaClient::fetchLabels(const QString &library, int source, const std::shared_ptr<inventory::Labels> &labels,
                             const std::function<void()> &done) {
    struct Source {
        const char *path;
        QStringList fields; // the item fields these name
        const char *id;
        const char *name;
        bool authorised; // an authorised value category, which Koha can limit to some libraries
    };
    auto values = [](const char *category) {
        return QStringLiteral("authorised_value_categories/%1/authorised_values").arg(QLatin1String(category));
    };
    static const QList<Source> sources{
        {"libraries", {"home_library_id", "holding_library_id"}, "library_id", "name", false},
        {"LOC", {"location"}, "value", "description", true},
        {"CCODE", {"collection_code"}, "value", "description", true},
        {"item_types", {"item_type_id"}, "item_type_id", "description", false},
        {"WITHDRAWN", {"withdrawn"}, "value", "description", true},
        {"LOST", {"lost_status"}, "value", "description", true},
        {"DAMAGED", {"damaged_status"}, "value", "description", true},
        {"NOT_LOAN", {"not_for_loan_status"}, "value", "description", true},
        {"RESTRICTED", {"restricted_status"}, "value", "description", true},
    };
    if (source >= sources.size())
        return done();
    const Source &entry = sources.at(source);
    QHash<QByteArray, QByteArray> headers;
    if (entry.authorised && !library.isEmpty())
        headers.insert("x-koha-library", library.toUtf8());
    fetchOptional(entry.authorised ? values(entry.path) : QString::fromLatin1(entry.path), headers,
                  [=](const QJsonArray &list) {
        const Source &current = sources.at(source);
        QHash<QString, QString> names;
        for (const QJsonValue &value : list) {
            const QJsonObject json = value.toObject();
            const QString id = json.value(QLatin1String(current.id)).toVariant().toString();
            const QString name = json.value(QLatin1String(current.name)).toString().trimmed();
            if (!id.isEmpty() && !name.isEmpty())
                names.insert(id, name);
        }
        for (const QString &field : current.fields)
            labels->insert(field, names);
        fetchLabels(library, source + 1, labels, done);
    });
}

// Pages follow item numbers (item_id greater than the last one seen) rather
// than page offsets, which make the database scan further on every page.
void KohaClient::pullPage(const QJsonObject &filter, qint64 after, int done, qint64 total,
                          const std::shared_ptr<inventory::Labels> &labels,
                          const std::shared_ptr<QList<inventory::Item>> &items) {
    const QJsonObject filterQuery = after == 0
        ? filter
        : QJsonObject{{"-and", QJsonArray{QJsonObject{{"item_id", QJsonObject{{">", after}}}}, filter}}};
    // QUrlQuery leaves '+' alone and a query string reads it as a space, so
    // the sort order and the filter go in already percent-encoded.
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("_per_page"), QString::number(m_pageSize));
    query.addQueryItem(QStringLiteral("_order_by"), QStringLiteral("%2Bme.item_id"));
    query.addQueryItem(QStringLiteral("q"),
                       QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(filterQuery).toJson(QJsonDocument::Compact)))));
    const Request request{QStringLiteral("items"), query, {{"x-koha-embed", "biblio"}}};
    get(request, [=](const Reply &reply) {
        const QJsonArray page = reply.json.array();
        const qint64 expected = total >= 0 ? total : reply.total;
        qint64 last = after;
        for (const QJsonValue &value : page) {
            items->append(inventory::Item::fromKoha(value.toObject(), *labels));
            last = qMax(last, items->last().itemId);
        }
        const int count = done + int(page.size());
        emit progress(count, int(qMax<qint64>(expected, count)));
        if (page.size() < m_pageSize || last == after) {
            finish();
            emit itemsReady(*items);
            return;
        }
        pullPage(filter, last, count, expected, labels, items);
    });
}
