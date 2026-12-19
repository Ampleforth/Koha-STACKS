#include "kiosklog.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QLocale>
#include <QMap>
#include <QTextStream>
#include <algorithm>

namespace {

const char *const Header = "time,session,action,item,title,detail\n";

QString tr(const char *text) { return QCoreApplication::translate("KioskLog", text); }

// Which count an action adds to; empty for none.
QString countFor(const QString &action, const QString &detail) {
    if (action == u"signedIn")
        return QStringLiteral("sessions");
    if (action == u"checkedOut")
        return QStringLiteral("checkouts");
    if (action == u"checkoutRefused")
        return QStringLiteral("refused");
    if (action == u"renewed")
        return QStringLiteral("renewals");
    if (action == u"renewalRefused")
        return QStringLiteral("renewalsRefused");
    if (action == u"signInFailed")
        return QStringLiteral("signInsFailed");
    if (action == u"securityFailed")
        return QStringLiteral("securityFailed");
    if (action == u"receipt" && detail == u"printed")
        return QStringLiteral("receiptsPrinted");
    if (action == u"receipt" && detail == u"emailed")
        return QStringLiteral("receiptsEmailed");
    if (action == u"sessionEnded" && detail == u"timed out")
        return QStringLiteral("timeouts");
    return {};
}

QDate weekStart(const QDate &date, Qt::DayOfWeek firstDay) {
    return date.addDays(-((date.dayOfWeek() - int(firstDay) + 7) % 7));
}

QString periodName(const QDateTime &start, const QString &grouping) {
    const QLocale locale;
    if (grouping == u"hour")
        return QStringLiteral("%1, %2–%3")
            .arg(locale.toString(start.date(), QStringLiteral("ddd, MMM d, yyyy")),
                 locale.toString(start.time(), QStringLiteral("HH:mm")),
                 locale.toString(start.time().addSecs(3600), QStringLiteral("HH:mm")));
    if (grouping == u"week")
        return tr("Week of %1").arg(locale.toString(start.date(), QStringLiteral("MMM d, yyyy")));
    if (grouping == u"month")
        return locale.toString(start.date(), QStringLiteral("MMMM yyyy"));
    return locale.toString(start.date(), QStringLiteral("ddd, MMM d, yyyy"));
}

QVariantMap emptyCounts() {
    QVariantMap counts;
    for (const QString &key : KioskLog::countKeys())
        counts.insert(key, 0);
    return counts;
}

} // namespace

QStringList KioskLog::countKeys() {
    return {"sessions",        "checkouts",      "refused",         "renewals",        "renewalsRefused",
            "signInsFailed",   "securityFailed", "receiptsPrinted", "receiptsEmailed", "timeouts"};
}

QString KioskLog::countName(const QString &key) {
    static const QHash<QString, const char *> names{
        {"sessions", QT_TRANSLATE_NOOP("KioskLog", "Patrons")},
        {"checkouts", QT_TRANSLATE_NOOP("KioskLog", "Checked out")},
        {"refused", QT_TRANSLATE_NOOP("KioskLog", "Checkouts refused")},
        {"renewals", QT_TRANSLATE_NOOP("KioskLog", "Renewed")},
        {"renewalsRefused", QT_TRANSLATE_NOOP("KioskLog", "Renewals refused")},
        {"signInsFailed", QT_TRANSLATE_NOOP("KioskLog", "Failed sign-ins")},
        {"securityFailed", QT_TRANSLATE_NOOP("KioskLog", "Security left on")},
        {"receiptsPrinted", QT_TRANSLATE_NOOP("KioskLog", "Receipts printed")},
        {"receiptsEmailed", QT_TRANSLATE_NOOP("KioskLog", "Receipts emailed")},
        {"timeouts", QT_TRANSLATE_NOOP("KioskLog", "Timed out")},
    };
    return tr(names.value(key, ""));
}

QString KioskLog::csvField(const QString &value) {
    QString clean = value;
    clean.replace(u'\r', u' ').replace(u'\n', u' ');
    // A spreadsheet would run a field starting with these as a formula.
    if (!clean.isEmpty() && QStringLiteral("=+-@").contains(clean.front()))
        clean.prepend(u'\'');
    if (clean.contains(u',') || clean.contains(u'"') || clean.contains(u'\''))
        return u'"' + clean.replace(u'"', QStringLiteral("\"\"")) + u'"';
    return clean;
}

QStringList KioskLog::parseCsvLine(const QString &line) {
    QStringList fields;
    QString field;
    bool quoted = false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (quoted) {
            if (c == u'"') {
                if (i + 1 < line.size() && line.at(i + 1) == u'"') {
                    field += u'"';
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                field += c;
            }
        } else if (c == u'"') {
            quoted = true;
        } else if (c == u',') {
            fields.append(field);
            field.clear();
        } else {
            field += c;
        }
    }
    fields.append(field);
    return fields;
}

bool KioskLog::append(const QString &session, const QString &action, const QString &item, const QString &title,
                      const QString &detail, const QDateTime &time) const {
    QFile file(m_path);
    const bool fresh = !file.exists() || file.size() == 0;
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return false;
    QByteArray line = fresh ? QByteArray(Header) : QByteArray();
    const QDateTime stamped = time.toOffsetFromUtc(time.offsetFromUtc());
    line += QStringList{stamped.toString(Qt::ISODate), csvField(session), csvField(action), csvField(item),
                        csvField(title), csvField(detail)}
                .join(u',')
                .toUtf8()
        + '\n';
    return file.write(line) == line.size();
}

QVariantMap KioskLog::report(const QDate &from, const QDate &to, const QString &grouping) const {
    const Qt::DayOfWeek firstDay = QLocale().firstDayOfWeek();
    const auto bucket = [&](const QDateTime &time) {
        const QDate date = time.date();
        if (grouping == u"hour")
            return QDateTime(date, QTime(time.time().hour(), 0));
        if (grouping == u"week")
            return QDateTime(weekStart(date, firstDay), QTime(0, 0));
        if (grouping == u"month")
            return QDateTime(QDate(date.year(), date.month(), 1), QTime(0, 0));
        return QDateTime(date, QTime(0, 0));
    };

    QMap<QDateTime, QVariantMap> rows;
    // Every day, week or month in the range, so quiet ones show as quiet.
    if (grouping != u"hour" && from.isValid() && to.isValid() && from <= to && from.daysTo(to) <= 3700) {
        for (QDate day = from; day <= to; day = day.addDays(1)) {
            const QDateTime start = bucket(QDateTime(day, QTime(0, 0)));
            if (!rows.contains(start))
                rows.insert(start, emptyCounts());
        }
    }
    QVariantMap totals = emptyCounts();
    QHash<QString, int> reasons;
    QFile file(m_path);
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&file);
        in.setEncoding(QStringConverter::Utf8);
        while (!in.atEnd()) {
            const QString line = in.readLine();
            if (line.isEmpty() || line.startsWith(QStringLiteral("time,")))
                continue;
            const QStringList fields = parseCsvLine(line);
            if (fields.size() < 6)
                continue;
            const QDateTime time = QDateTime::fromString(fields.at(0), Qt::ISODate).toLocalTime();
            if (!time.isValid() || time.date() < from || time.date() > to)
                continue;
            const QString key = countFor(fields.at(2), fields.at(5));
            if (key.isEmpty())
                continue;
            totals.insert(key, totals.value(key).toInt() + 1);
            const QDateTime start = bucket(time);
            QVariantMap row = rows.value(start, emptyCounts());
            row.insert(key, row.value(key).toInt() + 1);
            rows.insert(start, row);
            if (key == u"refused") {
                QString reason = fields.at(5).trimmed();
                if (reason.startsWith(u'\''))
                    reason.remove(0, 1);
                ++reasons[reason.isEmpty() ? tr("No reason given") : reason];
            }
        }
    }
    QVariantList list;
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        QVariantMap row = it.value();
        row.insert("period", periodName(it.key(), grouping));
        row.insert("start", it.key().toString(Qt::ISODate));
        list.append(row);
    }
    QList<QPair<QString, int>> sorted;
    for (auto it = reasons.begin(); it != reasons.end(); ++it)
        sorted.append({it.key(), it.value()});
    std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    QVariantList reasonList;
    for (const auto &[text, count] : std::as_const(sorted))
        reasonList.append(QVariantMap{{"text", text}, {"count", count}});
    bool empty = true;
    for (const QVariant &value : std::as_const(totals))
        empty = empty && value.toInt() == 0;
    return {{"from", from.toString(Qt::ISODate)}, {"to", to.toString(Qt::ISODate)}, {"grouping", grouping},
            {"totals", totals}, {"rows", list}, {"reasons", reasonList}, {"empty", empty}};
}

QString KioskLog::reportText(const QVariantMap &report, const QString &kiosk) {
    const QLocale locale;
    const QDate from = QDate::fromString(report.value("from").toString(), Qt::ISODate);
    const QDate to = QDate::fromString(report.value("to").toString(), Qt::ISODate);
    QStringList lines;
    lines << tr("Self Check report: %1").arg(kiosk);
    lines << (from == to ? locale.toString(from, QLocale::LongFormat)
                         : tr("%1 to %2").arg(locale.toString(from, QLocale::LongFormat),
                                              locale.toString(to, QLocale::LongFormat)));
    lines << QString();
    const QVariantMap totals = report.value("totals").toMap();
    for (const QString &key : countKeys())
        lines << QStringLiteral("%1: %2").arg(countName(key), locale.toString(totals.value(key).toInt()));
    const QVariantList rows = report.value("rows").toList();
    const QString grouping = report.value("grouping").toString();
    lines << QString()
          << (grouping == u"hour"    ? tr("By hour")
              : grouping == u"week"  ? tr("By week")
              : grouping == u"month" ? tr("By month")
                                     : tr("By day"));
    for (const QVariant &entry : rows) {
        const QVariantMap row = entry.toMap();
        QStringList parts;
        for (const QString &key : countKeys())
            if (const int n = row.value(key).toInt(); n > 0)
                parts << QStringLiteral("%1 %2").arg(countName(key).toLower(), locale.toString(n));
        lines << QStringLiteral("%1: %2").arg(row.value("period").toString(),
                                              parts.isEmpty() ? tr("nothing") : parts.join(QStringLiteral(", ")));
    }
    const QVariantList reasons = report.value("reasons").toList();
    if (!reasons.isEmpty()) {
        lines << QString() << tr("Why checkouts were refused");
        for (const QVariant &entry : reasons)
            lines << QStringLiteral("%1 × %2").arg(locale.toString(entry.toMap().value("count").toInt()),
                                                   entry.toMap().value("text").toString());
    }
    return lines.join(u'\n') + u'\n';
}

QString KioskLog::reportCsv(const QVariantMap &report, const QString &kiosk) {
    QStringList lines;
    QStringList header{csvField(tr("Kiosk")), csvField(tr("Period")), csvField(tr("Start"))};
    for (const QString &key : countKeys())
        header << csvField(countName(key));
    lines << header.join(u',');
    for (const QVariant &entry : report.value("rows").toList()) {
        const QVariantMap row = entry.toMap();
        QStringList fields{csvField(kiosk), csvField(row.value("period").toString()),
                           csvField(row.value("start").toString())};
        for (const QString &key : countKeys())
            fields << QString::number(row.value(key).toInt());
        lines << fields.join(u',');
    }
    const QVariantMap totals = report.value("totals").toMap();
    QStringList total{csvField(kiosk), csvField(tr("Total")),
                      csvField(report.value("from").toString() + QStringLiteral(" – ") + report.value("to").toString())};
    for (const QString &key : countKeys())
        total << QString::number(totals.value(key).toInt());
    lines << total.join(u',');
    return lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

QPair<QDate, QDate> KioskLog::presetRange(const QString &preset, const QDate &today, Qt::DayOfWeek firstDay) {
    const QDate week = weekStart(today, firstDay);
    const QDate month(today.year(), today.month(), 1);
    if (preset == u"yesterday")
        return {today.addDays(-1), today.addDays(-1)};
    if (preset == u"thisWeek")
        return {week, today};
    if (preset == u"lastWeek")
        return {week.addDays(-7), week.addDays(-1)};
    if (preset == u"thisMonth")
        return {month, today};
    if (preset == u"lastMonth")
        return {month.addMonths(-1), month.addDays(-1)};
    if (preset == u"thisYear")
        return {QDate(today.year(), 1, 1), today};
    if (preset == u"lastYear")
        return {QDate(today.year() - 1, 1, 1), QDate(today.year() - 1, 12, 31)};
    return {today, today};
}
