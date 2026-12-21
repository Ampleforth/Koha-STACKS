#pragma once

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

// The library's upcoming events, from an RSS feed, for the kiosk's events
// list and screensaver. Understands LibraryCalendar's feed (its description
// holds the picture, the start and end as "MM/DD/YY @ h:mmam", or only
// "MM/DD/YY" for all-day events, the room and branches, and the full
// description as HTML) and ordinary RSS (pubDate, enclosure, media:content or
// the first picture in the description).
//
// Each event: title, link, start and end (ISO), day (yyyy-MM-dd, the heading
// it's listed under: today for one already going), timeText ("10:00 am –
// 11:00 am", "All day", "Ongoing until Dec 31"), places (every branch it's
// at), location (its branch; for an event at several, the one the filter
// picked, else empty), room, image (URL),
// summary (plain text, about 200 characters), body (HTML, without scripts,
// pictures or links) and ages (age group categories).
class EventsFeed : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList events READ events NOTIFY eventsChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY statusChanged)

public:
    struct Filter {
        QStringList locations; // any of these in the location; empty: all
        int daysAhead = 14;
        int maxEvents = 60;
    };

    // `cachePath` keeps the last feed, so the kiosk has events at once and
    // when the network is down.
    explicit EventsFeed(const QString &cachePath, QObject *parent = nullptr);

    // An empty URL turns the feed off.
    void configure(const QString &url, const Filter &filter, int refreshMinutes);
    Q_INVOKABLE void refresh();
    // Tests and the demo: events as if the feed held them.
    void setEvents(const QVariantList &events);

    QVariantList events() const { return m_events; }
    QString status() const { return m_status; }
    bool loading() const { return m_reply; }

    static QVariantList parse(const QByteArray &xml, const QDateTime &now, const Filter &filter);
    // HTML that's safe and tidy to show: no scripts, styles, pictures, forms
    // or links (a kiosk mustn't open anything), and no attributes.
    static QString cleanHtml(const QString &html);
    // The words of some HTML, as plain text.
    static QString plainText(const QString &html);

signals:
    void eventsChanged();
    void statusChanged();

private:
    void load(const QByteArray &xml, bool fromNetwork);
    void setStatus(const QString &status);

    QString m_cachePath;
    QString m_url;
    Filter m_filter;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QTimer m_refresh;
    QVariantList m_events;
    QString m_status;
    int m_generation = 0;
};
