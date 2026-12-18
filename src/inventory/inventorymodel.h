#pragma once

#include <QAbstractListModel>
#include <functional>

// One of the inventory's lists (missing, problems, not in the report, found)
// for a ListView. Rows point into the inventory's items and scans; the
// inventory supplies what each row shows. Rows are added and removed one at a
// time while scanning, so the view keeps its place.
class InventoryModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int total READ total NOTIFY countChanged)

public:
    enum Role {
        BarcodeRole = Qt::UserRole + 1,
        TitleRole,
        AuthorRole,
        CallNumberRole,
        LocationRole,
        StatusRole,
        TimeRole,
        UidRole,
        DetailRole,
        SearchRole, // lower-case text the filter looks in
        KindRole,   // the row's list, or for Shelf Order its verdict
        PositionRole, // 1 for the first scan, 2 for the next...
    };
    struct Row {
        int item = -1; // index into the report's items, or -1
        int scan = -1; // index into the scans, or -1
    };
    using Provider = std::function<QVariant(const QString &list, const Row &row, int role)>;

    InventoryModel(const QString &list, Provider provider, QObject *parent = nullptr);

    QString list() const { return m_list; }
    int count() const { return int(m_visible.size()); }
    int total() const { return int(m_all.size()); }
    // Every row, whatever the filter shows.
    const QList<Row> &rows() const { return m_all; }

    void reset(const QList<Row> &rows);
    void prepend(const Row &row);
    void removeItem(int item);
    void setFilter(const QString &text);
    // What the rows show changed, not which rows there are.
    void refresh();

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();

private:
    bool matches(const Row &row) const;

    QString m_list;
    Provider m_provider;
    QString m_filter;
    QList<Row> m_all;
    QList<Row> m_visible;
};
