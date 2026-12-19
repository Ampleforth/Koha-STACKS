#pragma once

#include <QDate>
#include <QDateTime>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// Self Check's log: one line for each thing the kiosk did, in a CSV file of
// its own (selfcheck-log.csv in the data folder), for Kiosk Stats and the
// report emails. Each kiosk keeps its own.
//
// Items are logged by barcode and title. Patrons never are, by card, name or
// anything else: a session code, new for each sign-in, ties one visit's lines
// together.
//
// Columns: time (ISO, with the UTC offset), session, action, item, title,
// detail. Actions: kioskStarted, kioskStopped, signedIn, signInFailed (detail:
// why), checkedOut (detail: due), checkoutRefused (detail: Koha's message),
// renewed (detail: due), renewalRefused (detail: why), securityFailed,
// receipt (detail: printed, print failed, emailed, email failed), and
// sessionEnded (detail: done or timed out).
class KioskLog {
public:
    explicit KioskLog(const QString &path) : m_path(path) {}
    QString path() const { return m_path; }

    bool append(const QString &session, const QString &action, const QString &item = {}, const QString &title = {},
                const QString &detail = {}, const QDateTime &time = QDateTime::currentDateTime()) const;

    // The totals for the days from `from` to `to`, both included, grouped by
    // "hour", "day", "week" or "month": from, to, grouping, totals (each
    // count by key), rows (period, start, and each count; every period in
    // the range, but hours only when something happened), reasons (text,
    // count: why checkouts were refused, most first) and empty.
    QVariantMap report(const QDate &from, const QDate &to, const QString &grouping) const;

    // The counts' keys, in the order reports show them, and their names.
    static QStringList countKeys();
    static QString countName(const QString &key);
    // A report as an email's text, and as CSV (a spreadsheet's rows).
    static QString reportText(const QVariantMap &report, const QString &kiosk);
    static QString reportCsv(const QVariantMap &report, const QString &kiosk);
    // "today", "yesterday", "thisWeek", "lastWeek", "thisMonth", "lastMonth",
    // "thisYear" or "lastYear"; weeks start on `firstDay`.
    static QPair<QDate, QDate> presetRange(const QString &preset, const QDate &today, Qt::DayOfWeek firstDay);
    static QString csvField(const QString &value);
    static QStringList parseCsvLine(const QString &line);

private:
    QString m_path;
};
