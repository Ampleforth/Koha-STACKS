#include "kohaapi.h"

#include "kohasession.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <QTimer>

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
    QNetworkRequest result(QUrl(m_session->baseUrl() + "/api/v1/" + route));
    result.setHeader(QNetworkRequest::UserAgentHeader, KohaSession::userAgent());
    result.setTransferTimeout(10000);
    result.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    return result;
}

bool KohaApi::sessionEnded(QNetworkReply *reply, int serial) {
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 401)
        return false;
    if (m_session)
        m_session->expire(serial);
    finish({}, tr("Your Koha session ended. Sign in again to carry on."));
    return true;
}

void KohaApi::send(const QNetworkRequest &request, const std::function<void(QNetworkReply *)> &done) {
    const int serial = m_session->serial();
    QTimer::singleShot(m_session->reserve(), this, [this, request, done, serial] {
        // Signed out, or someone else signed in, while it waited.
        if (!m_session || m_session->serial() != serial)
            return finish({}, tr("Sign in to Koha first."));
        auto *reply = m_session->network()->get(request);
        connect(reply, &QNetworkReply::finished, this, [reply, done] { done(reply); });
    });
}

void KohaApi::lookup(const QString &barcode) {
    m_busy = true;
    m_barcode = barcode;
    const int serial = m_session->serial();
    auto req = request("items");
    auto url = req.url();
    url.setQuery("external_id=" + QString::fromLatin1(QUrl::toPercentEncoding(m_barcode)) + "&_match=exact&_per_page=2");
    req.setUrl(url);
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("x-koha-embed", "biblio");
    send(req, [this, serial](QNetworkReply *reply) {
        const auto response = QJsonDocument::fromJson(reply->readAll());
        reply->deleteLater();
        if (sessionEnded(reply, serial))
            return;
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
    if (!m_session)
        return finish(item, {});
    const int serial = m_session->serial();
    auto req = request("biblios/" + QString::number(biblioId));
    req.setRawHeader("Accept", "application/marcxml+xml");
    send(req, [this, serial, item = std::move(item)](QNetworkReply *reply) mutable {
        if (sessionEnded(reply, serial)) {
            reply->deleteLater();
            return;
        }
        const bool loaded = reply->error() == QNetworkReply::NoError && addMarc(item, reply->readAll());
        reply->deleteLater();
        finish(item, loaded ? QString() : tr("Item found. Koha did not return MARC label fields."));
    });
}

void KohaApi::finish(const QVariantMap &item, const QString &message) {
    m_busy = false;
    emit finished(item, message);
}
