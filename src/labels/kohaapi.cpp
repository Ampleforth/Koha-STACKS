#include "kohaapi.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QXmlStreamReader>

namespace {

QString stripPunctuation(QString text) {
    static const QRegularExpression edge(R"(^[\s\p{P}]+|[\s\p{P}]+$)");
    return text.remove(edge);
}

QString year(const QString &text) {
    static const QRegularExpression digits(R"(\b[12][0-9]{3}\b)");
    return digits.match(text).captured();
}

void addName(QVariantMap &item, const QString &stem, const QString &name) {
    if (name.isEmpty())
        return;
    const auto comma = name.indexOf(',');
    const auto surname = stripPunctuation(comma < 0 ? name : name.left(comma));
    const auto given = comma < 0 ? QString() : stripPunctuation(name.mid(comma + 1));
    item.insert(stem, stripPunctuation(name));
    item.insert(stem + ".last", surname);
    item.insert(stem + ".cutter", surname.left(3).toUpper());
    if (!given.isEmpty()) {
        item.insert(stem + ".first", given.section(' ', 0, 0));
        item.insert(stem + ".initial", given.left(1));
    }
}

bool addMarc(QVariantMap &item, const QByteArray &body) {
    QXmlStreamReader xml(body);
    QVariantMap values;
    QVariantMap ar;
    QString tag;
    QString marcYear;
    QString copyrightYear;
    QString publicationType;
    bool foundRecord = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == u"record") {
            foundRecord = true;
        } else if (xml.isStartElement() && xml.name() == u"datafield") {
            tag = xml.attributes().value("tag").toString();
            publicationType = xml.attributes().value("ind2").toString();
            ar.clear();
        } else if (xml.isStartElement() && xml.name() == u"subfield" && !tag.isEmpty()) {
            const auto code = xml.attributes().value("code").toString();
            const auto text = xml.readElementText().trimmed();
            const auto key = "MARC." + tag + "." + code;
            if (!text.isEmpty() && !values.contains(key))
                values.insert(key, text);
            if (tag == "526" && !ar.contains(code))
                ar.insert(code, text);
            if (code == "c" && tag == "264") {
                if (marcYear.isEmpty() && publicationType == "1")
                    marcYear = year(text);
                if (copyrightYear.isEmpty() && publicationType == "4")
                    copyrightYear = year(text);
            }
        } else if (xml.isEndElement() && xml.name() == u"datafield") {
            if (tag == "526" && !values.contains("AR.level")) {
                const auto program = ar.value("a").toString();
                const bool accelerated = program.contains("Accelerated Reader", Qt::CaseInsensitive)
                    || program.compare("AR", Qt::CaseInsensitive) == 0;
                if (accelerated && !ar.value("c").toString().isEmpty()) {
                    values.insert("AR.level", ar.value("c"));
                    values.insert("AR.points", ar.value("d"));
                }
            }
            tag.clear();
        }
    }
    if (!foundRecord || xml.hasError())
        return false;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        item.insert(it.key(), it.value());
    const auto get = [&](const QString &key) { return values.value("MARC." + key).toString(); };
    const auto title = stripPunctuation(get("245.a"));
    if (!title.isEmpty())
        item.insert("AJ", title);
    addName(item, "AUTHOR", get("100.a"));
    if (!item.contains("AUTHOR")) {
        const auto corporate = stripPunctuation(get("110.a"));
        if (!corporate.isEmpty())
            item.insert("AUTHOR", corporate);
    }
    addName(item, "SUBJECT", get("600.a"));
    const auto series = get("490.a").isEmpty() ? get("830.a") : get("490.a");
    const auto volume = get("490.v").isEmpty() ? get("830.v") : get("490.v");
    item.insert("SERIES", stripPunctuation(series.isEmpty() ? get("440.a") : series));
    item.insert("SERIES.volume", stripPunctuation(volume.isEmpty() ? get("440.v") : volume));
    if (marcYear.isEmpty())
        marcYear = year(get("260.c"));
    if (!marcYear.isEmpty() || !copyrightYear.isEmpty())
        item.insert("YEAR", marcYear.isEmpty() ? copyrightYear : marcYear);
    return true;
}

}

KohaApi::KohaApi(QObject *parent) : QObject(parent) {}

QNetworkRequest KohaApi::request(const QString &route) const {
    QUrl url = m_base;
    auto path = url.path();
    if (!path.endsWith('/'))
        path += '/';
    url.setPath(path + "api/v1/" + route);
    QNetworkRequest result(url);
    result.setTransferTimeout(10000);
    result.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    if (!m_token.isEmpty())
        result.setRawHeader("Authorization", "Bearer " + m_token);
    return result;
}

void KohaApi::lookup(const QVariantMap &settings, const QString &secret, const QString &barcode) {
    m_busy = true;
    const auto base = QUrl(settings.value("url").toString());
    const auto clientId = settings.value("clientId").toString();
    if (base != m_base || clientId != m_clientId || m_expiry <= QDateTime::currentDateTimeUtc())
        m_token.clear();
    m_base = base;
    m_clientId = clientId;
    m_barcode = barcode;
    if (!m_token.isEmpty()) {
        fetchItem();
        return;
    }

    auto req = request("oauth/token");
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    QByteArray form = "grant_type=client_credentials&client_id=" + QUrl::toPercentEncoding(clientId)
        + "&client_secret=" + QUrl::toPercentEncoding(secret.trimmed());
    auto *reply = m_network.post(req, form);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const auto response = QJsonDocument::fromJson(reply->readAll()).object();
        reply->deleteLater();
        m_token = response.value("access_token").toString().toUtf8();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 200 || reply->error() != QNetworkReply::NoError || m_token.isEmpty()) {
            m_token.clear();
            const auto error = response.value("error").toString();
            QString message;
            if (status == 400 && error.compare("Unimplemented grant type", Qt::CaseInsensitive) == 0) {
                message = tr("Koha has not enabled OAuth2 client credentials. Check RESTOAuth2ClientCredentials and the server’s OAuth2 module.");
            } else if (status == 401 || status == 403) {
                message = tr("The token request was denied (HTTP %1). Check that the client ID and secret match an active Koha API key and that the staff API is reachable.").arg(status);
            } else if (status == 404) {
                message = tr("The Koha token endpoint was not found (HTTP 404). Check the staff base URL and whether it exposes /api/v1/oauth/token.");
            } else if (status >= 300 && status < 400) {
                message = tr("The Koha token request was redirected (HTTP %1). Enter the final staff HTTPS URL in Settings.").arg(status);
            } else if (reply->error() == QNetworkReply::SslHandshakeFailedError) {
                message = tr("Could not establish a secure connection to Koha. Check the HTTPS address and certificate trust.");
            } else if (reply->error() == QNetworkReply::TimeoutError) {
                message = tr("The Koha token request timed out.");
            } else if (status == 200) {
                message = tr("The staff URL replied without a Koha access token. Check that it points to the Koha API server.");
            } else if (status > 0) {
                message = tr("The Koha token request failed (HTTP %1). Check the staff URL and OAuth2 configuration.").arg(status);
            } else {
                message = tr("Could not reach the Koha token endpoint. Check the staff HTTPS address and network connection.");
            }
            finish({}, message);
            return;
        }
        m_expiry = QDateTime::currentDateTimeUtc().addSecs(qMax(0, response.value("expires_in").toInt(0) - 15));
        fetchItem();
    });
}

void KohaApi::fetchItem() {
    auto req = request("items");
    auto url = req.url();
    url.setQuery("external_id=" + QString::fromLatin1(QUrl::toPercentEncoding(m_barcode)) + "&_match=exact&_per_page=2");
    req.setUrl(url);
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("x-koha-embed", "biblio");
    auto *reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto response = QJsonDocument::fromJson(reply->readAll());
        reply->deleteLater();
        if (status == 401)
            m_token.clear();
        if (reply->error() != QNetworkReply::NoError || !response.isArray()) {
            finish({}, tr("Koha API item lookup failed. Check the connection and catalogue permissions."));
            return;
        }
        const auto items = response.array();
        if (items.isEmpty()) {
            finish({}, tr("Koha could not find this barcode."));
            return;
        }
        const auto item = items.first().toObject();
        if (items.size() != 1 || item.value("external_id").toString() != m_barcode) {
            finish({}, tr("Koha API did not return one exact barcode match."));
            return;
        }
        QVariantMap fields;
        for (auto field = item.begin(); field != item.end(); ++field) {
            if (field->isString() || field->isDouble() || field->isBool())
                fields.insert("ITEM." + field.key(), field->toVariant());
        }
        const QMap<QString, QString> aliases = {{"AB", "external_id"}, {"CS", "callnumber"},
            {"AQ", "home_library_id"}, {"AP", "holding_library_id"}, {"BG", "home_library_id"},
            {"CR", "collection_code"}, {"LOCATION", "location"}, {"TYPE", "effective_item_type_id"},
            {"COPY", "copy_number"}, {"ISSUE", "serial_issue_number"}};
        for (auto field = aliases.begin(); field != aliases.end(); ++field)
            fields.insert(field.key(), item.value(field.value()).toVariant());
        if (fields.value("TYPE").toString().isEmpty())
            fields.insert("TYPE", item.value("item_type_id").toVariant());
        const auto biblio = item.value("biblio").toObject();
        fields.insert("AJ", biblio.value("title").toString());
        fields.insert("YEAR", biblio.value("publication_year").toVariant());
        fetchMarc(fields);
    });
}

void KohaApi::fetchMarc(QVariantMap item) {
    const auto biblioId = item.value("ITEM.biblio_id").toInt();
    if (biblioId <= 0) {
        finish(item, tr("Koha did not return a bibliographic record ID."));
        return;
    }
    auto req = request("biblios/" + QString::number(biblioId));
    req.setRawHeader("Accept", "application/marcxml+xml");
    auto *reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, item = std::move(item)]() mutable {
        const bool loaded = reply->error() == QNetworkReply::NoError && addMarc(item, reply->readAll());
        reply->deleteLater();
        finish(item, loaded ? QString() : tr("Item found. Koha did not return MARC label fields."));
    });
}

void KohaApi::finish(const QVariantMap &item, const QString &message) {
    m_busy = false;
    emit finished(item, message);
}
