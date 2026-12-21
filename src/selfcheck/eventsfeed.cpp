#include "eventsfeed.h"

#include <QFile>
#include <QHash>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThreadPool>
#include <QXmlStreamReader>
#include <algorithm>

namespace {

struct RawItem {
    QString title, link, description, content, pubDate, image;
    QStringList categories;
};

// HTML character references, as feeds use them. (QTextDocument would do
// this too, but feeds are read off the window's thread, where fonts aren't
// safe to touch.)
QString decodeEntities(const QString &text) {
    if (!text.contains(u'&'))
        return text;
    static const QHash<QString, QString> named{
        {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"nbsp", QString(QChar(0xa0))},
        {"rsquo", "\u2019"}, {"lsquo", "\u2018"}, {"rdquo", "\u201d"}, {"ldquo", "\u201c"}, {"mdash", "\u2014"},
        {"ndash", "\u2013"}, {"hellip", "\u2026"}, {"copy", "\u00a9"}, {"reg", "\u00ae"}, {"trade", "\u2122"},
        {"bull", "\u2022"}, {"middot", "\u00b7"}, {"eacute", "\u00e9"}, {"ntilde", "\u00f1"}};
    static const QRegularExpression reference(QStringLiteral("&(#[0-9]{1,7}|#[xX][0-9a-fA-F]{1,6}|[a-zA-Z]{2,8});"));
    QString out;
    qsizetype from = 0;
    for (auto it = reference.globalMatch(text); it.hasNext();) {
        const auto match = it.next();
        out += text.mid(from, match.capturedStart() - from);
        from = match.capturedEnd();
        const QString name = match.captured(1);
        QString decoded;
        if (name.startsWith(u'#')) {
            bool ok = false;
            const uint code = name.at(1) == u'x' || name.at(1) == u'X' ? name.mid(2).toUInt(&ok, 16) : name.mid(1).toUInt(&ok);
            if (ok && code > 0 && code <= 0x10ffff && (code < 0xd800 || code > 0xdfff))
                decoded = QString::fromUcs4(reinterpret_cast<const char32_t *>(&code), 1);
        } else {
            decoded = named.value(name);
        }
        out += decoded.isEmpty() ? match.captured(0) : decoded;
    }
    return out + text.mid(from);
}

// The words of some HTML: tags out, line and paragraph breaks as spaces.
QString textOf(const QString &html) {
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    QString text = html;
    text.replace(tag, QStringLiteral(" "));
    text = decodeEntities(text);
    text.replace(QChar(0xa0), u' ');
    return text.simplified();
}

// LibraryCalendar's "12/22/26 @ 10:30am".
const QRegularExpression &calendarDate() {
    static const QRegularExpression pattern(
        QStringLiteral("(\\d{1,2})/(\\d{1,2})/(\\d{2,4})\\s*@\\s*(\\d{1,2}):(\\d{2})\\s*([ap]m)"),
        QRegularExpression::CaseInsensitiveOption);
    return pattern;
}

// LibraryCalendar's all-day events: a line with only the day, "12/25/26"
// ("12/24/26 -" then "12/26/26" for several days).
const QRegularExpression &calendarDay() {
    static const QRegularExpression pattern(QStringLiteral("^(\\d{1,2})/(\\d{1,2})/(\\d{2,4})\\s*-?$"));
    return pattern;
}

QDate dayFrom(const QRegularExpressionMatch &match) {
    int year = match.captured(3).toInt();
    if (year < 100)
        year += 2000;
    return QDate(year, match.captured(1).toInt(), match.captured(2).toInt());
}

QDateTime dateFrom(const QRegularExpressionMatch &match) {
    int hour = match.captured(4).toInt() % 12;
    if (match.captured(6).compare(QStringLiteral("pm"), Qt::CaseInsensitive) == 0)
        hour += 12;
    return QDateTime(dayFrom(match), QTime(hour, match.captured(5).toInt()));
}

// An RSS pubDate. Qt reads RFC 2822 dates only with a numeric zone and the
// right weekday, but feeds often write "GMT" or "EST", and get the weekday wrong.
QDateTime rssDate(const QString &text) {
    static const QHash<QString, QString> zones{
        {"GMT", "+0000"}, {"UT", "+0000"}, {"UTC", "+0000"}, {"Z", "+0000"}, {"EST", "-0500"}, {"EDT", "-0400"},
        {"CST", "-0600"}, {"CDT", "-0500"}, {"MST", "-0700"}, {"MDT", "-0600"}, {"PST", "-0800"}, {"PDT", "-0700"}};
    static const QRegularExpression weekday(QStringLiteral("^[A-Za-z]+,\\s*"));
    static const QRegularExpression zone(QStringLiteral("\\s([A-Za-z]{1,3})$"));
    QString date = text.trimmed();
    date.remove(weekday);
    if (const auto match = zone.match(date); match.hasMatch())
        date.replace(match.capturedStart(1), match.capturedLength(1),
                     zones.value(match.captured(1).toUpper(), QStringLiteral("+0000")));
    return QDateTime::fromString(date, Qt::RFC2822Date).toLocalTime();
}

// A line of an event's description written as text rather than HTML: a
// sentence, not a branch name.
bool proseLine(const QString &line) {
    return line.size() > 80 || line.endsWith(u'.') || line.endsWith(u'!') || line.endsWith(u'?');
}

QString firstImage(const QString &html) {
    static const QRegularExpression img(QStringLiteral("<img\\b[^>]*\\bsrc\\s*=\\s*[\"']([^\"']+)[\"']"),
                                        QRegularExpression::CaseInsensitiveOption);
    const auto match = img.match(html);
    return match.hasMatch() ? decodeEntities(match.captured(1)).trimmed() : QString();
}

bool webAddress(const QString &url) {
    return url.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)
        || url.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive);
}

// Categories that say who an event is for, as LibraryCalendar lists them
// beside event types.
bool ageGroup(const QString &category) {
    static const QRegularExpression ages(
        QStringLiteral("years|all ages|adult|famil|teen|tween|child|kid|preschool|bab(y|ies)|toddler|senior|college"),
        QRegularExpression::CaseInsensitiveOption);
    return ages.match(category).hasMatch();
}

QString summaryOf(const QString &text) {
    QString plain = text.simplified();
    if (plain.size() <= 200)
        return plain;
    plain.truncate(200);
    if (const qsizetype space = plain.lastIndexOf(u' '); space > 150)
        plain.truncate(space);
    while (!plain.isEmpty() && (plain.back().isPunct() || plain.back().isSpace()))
        plain.chop(1);
    return plain + QStringLiteral("…");
}

QString timeOf(const QDateTime &time) { return time.time().toString(QStringLiteral("h:mm ap")); }

QVariantMap eventFrom(const RawItem &item, const QDateTime &now) {
    QDateTime start, end;
    QString location, room, body;
    QStringList places;

    // LibraryCalendar: picture, the start and end, the room and branch
    // lines, then the HTML.
    static const QRegularExpression img(QStringLiteral("<img\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    QList<QDateTime> times;
    QList<QDate> days;
    QStringList meta, html;
    for (const QString &raw : QString(item.description).remove(img).split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (!html.isEmpty() || line.startsWith(u'<')) {
            html.append(line);
        } else if (const auto time = calendarDate().match(line); time.hasMatch()) {
            if (times.size() < 2)
                times.append(dateFrom(time));
        } else if (const auto day = calendarDay().match(line); day.hasMatch()) {
            if (days.size() < 2)
                days.append(dayFrom(day));
        } else {
            meta.append(textOf(line));
        }
    }
    if (!times.isEmpty() || !days.isEmpty()) {
        if (!times.isEmpty()) {
            start = times.first();
            if (times.size() > 1)
                end = times.at(1);
        } else {
            // All day: to the end of the last day.
            start = QDateTime(days.first(), QTime(0, 0));
            end = QDateTime(days.last(), QTime(23, 59));
        }
        // "Branch - Room" then "Branch"; or one line per branch (an event at
        // several, such as a closure); then any text written without HTML.
        qsizetype next = 0;
        if (meta.size() >= 2 && meta.at(0).startsWith(meta.at(1) + QStringLiteral(" - "))) {
            room = meta.at(0).mid(meta.at(1).size() + 3);
            places.append(meta.at(1));
            next = 2;
        } else {
            for (; next < meta.size() && !proseLine(meta.at(next)); ++next)
                if (!places.contains(meta.at(next)))
                    places.append(meta.at(next));
        }
        // One of several branches is named once a filter picks it.
        if (places.size() == 1)
            location = places.first();
        QStringList paragraphs;
        for (const QString &text : meta.mid(next))
            paragraphs.append(QStringLiteral("<p>%1</p>").arg(text.toHtmlEscaped()));
        body = (paragraphs + html).join(u'\n');
    } else {
        body = item.content.isEmpty() ? item.description : item.content;
        start = rssDate(item.pubDate);
    }
    if (!item.content.isEmpty() && body.trimmed().isEmpty())
        body = item.content;

    QString image = item.image;
    if (image.isEmpty())
        image = firstImage(item.description);
    if (image.isEmpty())
        image = firstImage(item.content);
    if (!webAddress(image))
        image.clear();

    const QString clean = EventsFeed::cleanHtml(body);
    QStringList ages;
    for (const QString &category : item.categories)
        if (ageGroup(category) && !ages.contains(category))
            ages.append(category);

    const QDate today = now.date();
    const bool allDay = start.isValid() && start.time() == QTime(0, 0)
        && (!end.isValid() || end.time() == QTime(0, 0) || end.time() == QTime(23, 59));
    const bool multiDay = end.isValid() && end.date() > start.date() && !(allDay && end.date() == start.date().addDays(1)
                                                                         && end.time() == QTime(0, 0));
    QString timeText;
    QString day;
    if (start.isValid()) {
        const bool ongoing = start.date() < today;
        day = (ongoing ? today : start.date()).toString(Qt::ISODate);
        if (ongoing && end.isValid())
            timeText = EventsFeed::tr("Ongoing until %1").arg(end.date().toString(QStringLiteral("MMM d")));
        else if (allDay && multiDay)
            timeText = EventsFeed::tr("%1 – %2").arg(start.date().toString(QStringLiteral("MMM d")),
                                                     end.date().toString(QStringLiteral("MMM d")));
        else if (allDay)
            timeText = EventsFeed::tr("All day");
        else if (multiDay)
            timeText = EventsFeed::tr("%1 – %2").arg(timeOf(start), end.date().toString(QStringLiteral("MMM d")));
        else if (end.isValid() && end != start)
            timeText = EventsFeed::tr("%1 – %2").arg(timeOf(start), timeOf(end));
        else
            timeText = timeOf(start);
    }
    return {{"title", item.title.simplified()},
            {"link", item.link.trimmed()},
            {"start", start.isValid() ? start.toString(Qt::ISODate) : QString()},
            {"end", end.isValid() ? end.toString(Qt::ISODate) : QString()},
            {"day", day},
            {"timeText", timeText},
            {"location", location},
            {"places", places},
            {"room", room},
            {"image", image},
            {"summary", summaryOf(EventsFeed::plainText(clean))},
            {"body", clean},
            {"ages", ages},
            {"categories", item.categories}};
}

} // namespace

EventsFeed::EventsFeed(const QString &cachePath, QObject *parent) : QObject(parent), m_cachePath(cachePath) {
    m_refresh.setSingleShot(false);
    connect(&m_refresh, &QTimer::timeout, this, &EventsFeed::refresh);
    m_network.setTransferTimeout(60000);
}

void EventsFeed::configure(const QString &url, const Filter &filter, int refreshMinutes) {
    const bool changed = url != m_url || filter.locations != m_filter.locations
        || filter.daysAhead != m_filter.daysAhead || filter.maxEvents != m_filter.maxEvents;
    m_url = url.trimmed();
    m_filter = filter;
    m_refresh.setInterval(std::max(10, refreshMinutes) * 60000);
    if (m_url.isEmpty()) {
        m_refresh.stop();
        if (m_reply)
            m_reply->abort();
        if (!m_events.isEmpty()) {
            m_events.clear();
            emit eventsChanged();
        }
        setStatus({});
        return;
    }
    if (!m_refresh.isActive())
        m_refresh.start();
    if (changed) {
        // The last feed at once, then the network's.
        QFile cache(m_cachePath);
        if (cache.open(QIODevice::ReadOnly))
            load(cache.readAll(), false);
        refresh();
    }
}

void EventsFeed::setEvents(const QVariantList &events) {
    m_events = events;
    emit eventsChanged();
}

void EventsFeed::refresh() {
    if (m_url.isEmpty() || m_reply)
        return;
    const QUrl url(m_url);
    if (!url.isValid() || (url.scheme() != u"https" && url.scheme() != u"http")) {
        setStatus(tr("The events feed address isn't a web address."));
        return;
    }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("STACKS"));
    m_reply = m_network.get(request);
    emit statusChanged();
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply.data()] {
        reply->deleteLater();
        m_reply = nullptr;
        if (reply->error() != QNetworkReply::NoError) {
            setStatus(tr("Couldn't load the events feed: %1").arg(reply->errorString()));
            // The last good feed again, so ongoing events move on.
            QFile cache(m_cachePath);
            if (cache.open(QIODevice::ReadOnly))
                load(cache.readAll(), false);
            return;
        }
        load(reply->readAll(), true);
    });
}

void EventsFeed::load(const QByteArray &xml, bool fromNetwork) {
    const int generation = ++m_generation;
    const Filter filter = m_filter;
    const QString cachePath = m_cachePath;
    QPointer<EventsFeed> self(this);
    // A whole library network's feed can be megabytes: read it off the
    // window's thread.
    QThreadPool::globalInstance()->start([self, xml, filter, fromNetwork, cachePath, generation] {
        QXmlStreamReader probe(xml);
        while (!probe.atEnd() && !probe.isStartElement())
            probe.readNext();
        const bool looksLikeFeed = probe.isStartElement() && (probe.name() == u"rss" || probe.name() == u"RDF");
        const QVariantList events = looksLikeFeed ? parse(xml, QDateTime::currentDateTime(), filter) : QVariantList();
        if (looksLikeFeed && fromNetwork) {
            QSaveFile cache(cachePath);
            if (cache.open(QIODevice::WriteOnly)) {
                cache.write(xml);
                cache.commit();
            }
        }
        QMetaObject::invokeMethod(self.data(), [self, events, looksLikeFeed, fromNetwork, generation] {
            if (!self || generation != self->m_generation)
                return;
            if (!looksLikeFeed) {
                if (fromNetwork)
                    self->setStatus(tr("The events feed address doesn't give an RSS feed."));
                return;
            }
            self->m_events = events;
            emit self->eventsChanged();
            if (fromNetwork)
                self->setStatus(events.isEmpty() ? tr("The feed has no upcoming events for these locations.")
                                                 : (events.size() == 1 ? tr("1 upcoming event.") : tr("%1 upcoming events.").arg(events.size())));
        }, Qt::QueuedConnection);
    });
}

void EventsFeed::setStatus(const QString &status) {
    m_status = status;
    emit statusChanged();
}

QVariantList EventsFeed::parse(const QByteArray &xml, const QDateTime &now, const Filter &filter) {
    QList<RawItem> items;
    QXmlStreamReader reader(xml);
    RawItem item;
    bool inItem = false;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            const auto name = reader.name();
            const auto prefix = reader.prefix();
            if (name == u"item") {
                inItem = true;
                item = {};
            } else if (!inItem) {
                continue;
            } else if (name == u"title" && prefix.isEmpty()) {
                item.title = reader.readElementText(QXmlStreamReader::IncludeChildElements);
            } else if (name == u"link" && prefix.isEmpty()) {
                item.link = reader.readElementText(QXmlStreamReader::IncludeChildElements);
            } else if (name == u"description") {
                item.description = reader.readElementText(QXmlStreamReader::IncludeChildElements);
            } else if (name == u"encoded") {
                item.content = reader.readElementText(QXmlStreamReader::IncludeChildElements);
            } else if (name == u"pubDate") {
                item.pubDate = reader.readElementText(QXmlStreamReader::IncludeChildElements);
            } else if (name == u"category") {
                const QString category = reader.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
                if (!category.isEmpty())
                    item.categories.append(category);
            } else if ((name == u"enclosure" || name == u"content" || name == u"thumbnail") && item.image.isEmpty()) {
                const auto attributes = reader.attributes();
                const QString type = attributes.value(u"type").toString();
                const QString medium = attributes.value(u"medium").toString();
                if (type.startsWith(u"image/") || medium == u"image" || name == u"thumbnail"
                    || (type.isEmpty() && medium.isEmpty() && name == u"content"))
                    item.image = attributes.value(u"url").toString();
            }
        } else if (reader.isEndElement() && reader.name() == u"item" && inItem) {
            inItem = false;
            items.append(item);
        }
    }

    const QDateTime last(now.date().addDays(std::max(0, filter.daysAhead)), QTime(23, 59, 59));
    QVariantList events;
    for (const RawItem &raw : std::as_const(items)) {
        QVariantMap event = eventFrom(raw, now);
        const QDateTime start = QDateTime::fromString(event.value("start").toString(), Qt::ISODate);
        QDateTime end = QDateTime::fromString(event.value("end").toString(), Qt::ISODate);
        if (start.isValid()) {
            if (!end.isValid())
                end = start;
            if (end < now || start > last)
                continue;
        }
        if (!filter.locations.isEmpty()) {
            // The first of the event's branches the filter names, with its room.
            const QString room = event.value("room").toString();
            QStringList places = event.value("places").toStringList();
            if (places.isEmpty())
                places.append(QString());
            const auto wanted = [&](const QString &place) {
                const QString where = place + u' ' + room;
                return std::any_of(filter.locations.begin(), filter.locations.end(), [&](const QString &name) {
                    return where.contains(name.trimmed(), Qt::CaseInsensitive);
                });
            };
            const auto found = std::find_if(places.cbegin(), places.cend(), wanted);
            if (found == places.cend())
                continue;
            if (event.value("location").toString().isEmpty())
                event.insert("location", *found);
        }
        events.append(event);
    }
    std::stable_sort(events.begin(), events.end(), [](const QVariant &a, const QVariant &b) {
        const QString x = a.toMap().value("start").toString(), y = b.toMap().value("start").toString();
        if (x.isEmpty() != y.isEmpty())
            return y.isEmpty();
        return x < y;
    });
    if (filter.maxEvents > 0 && events.size() > filter.maxEvents)
        events.resize(filter.maxEvents);
    return events;
}

QString EventsFeed::cleanHtml(const QString &html) {
    QString out = html;
    static const QRegularExpression blocks(
        QStringLiteral("<(script|style|iframe|object|embed|form|select|textarea|button|svg|video|audio|noscript)\\b.*?</\\1\\s*>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    out.remove(blocks);
    static const QRegularExpression comments(QStringLiteral("<!--.*?-->"), QRegularExpression::DotMatchesEverythingOption);
    out.remove(comments);
    static const QRegularExpression allowed(QStringLiteral("^(p|br|h[1-6]|ul|ol|li|strong|b|em|i|u|blockquote|div|span|table|tr|td|th|tbody|thead|hr)$"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tag(QStringLiteral("<\\s*(/?)\\s*([a-zA-Z0-9]+)\\b[^>]*?(/?)\\s*>"));
    QString result;
    qsizetype from = 0;
    for (auto it = tag.globalMatch(out); it.hasNext();) {
        const auto match = it.next();
        result += out.mid(from, match.capturedStart() - from);
        from = match.capturedEnd();
        const QString name = match.captured(2).toLower();
        if (allowed.match(name).hasMatch())
            result += u'<' + match.captured(1) + name + match.captured(3) + u'>';
    }
    result += out.mid(from);
    // A stray "<" that didn't make a tag can't start one now.
    static const QRegularExpression stray(QStringLiteral("<(?![/a-zA-Z])"));
    result.replace(stray, QStringLiteral("&lt;"));
    return result.trimmed();
}

QString EventsFeed::plainText(const QString &html) { return textOf(html); }
