#include "inventorymodel.h"

#include <QStringList>
#include <algorithm>

InventoryModel::InventoryModel(const QString &list, Provider provider, QObject *parent)
    : QAbstractListModel(parent), m_list(list), m_provider(std::move(provider)) {}

bool InventoryModel::matches(const Row &row) const {
    if (m_filter.isEmpty())
        return true;
    const QString text = m_provider(m_list, row, SearchRole).toString();
    const QStringList words = m_filter.split(u' ', Qt::SkipEmptyParts);
    for (const QString &word : words)
        if (!text.contains(word))
            return false;
    return true;
}

void InventoryModel::reset(const QList<Row> &rows) {
    beginResetModel();
    m_all = rows;
    m_visible.clear();
    for (const Row &row : std::as_const(m_all))
        if (matches(row))
            m_visible.append(row);
    endResetModel();
    emit countChanged();
}

void InventoryModel::prepend(const Row &row) {
    m_all.prepend(row);
    if (matches(row)) {
        beginInsertRows({}, 0, 0);
        m_visible.prepend(row);
        endInsertRows();
    }
    emit countChanged();
}

void InventoryModel::removeItem(int item) {
    auto sameItem = [item](const Row &row) { return row.item == item; };
    const auto all = std::find_if(m_all.begin(), m_all.end(), sameItem);
    if (all == m_all.end())
        return;
    m_all.erase(all);
    if (const auto visible = std::find_if(m_visible.begin(), m_visible.end(), sameItem); visible != m_visible.end()) {
        const int position = int(visible - m_visible.begin());
        beginRemoveRows({}, position, position);
        m_visible.removeAt(position);
        endRemoveRows();
    }
    emit countChanged();
}

void InventoryModel::setFilter(const QString &text) {
    const QString filter = text.simplified().toLower();
    if (filter == m_filter)
        return;
    m_filter = filter;
    reset(QList<Row>(m_all));
}

void InventoryModel::refresh() {
    // The filter looks at what the rows show, so it may match other rows now.
    if (!m_filter.isEmpty()) {
        reset(QList<Row>(m_all));
        return;
    }
    if (!m_visible.isEmpty())
        emit dataChanged(index(0), index(int(m_visible.size()) - 1));
}

int InventoryModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_visible.size()); }

QVariant InventoryModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visible.size())
        return {};
    return m_provider(m_list, m_visible.at(index.row()), role);
}

QHash<int, QByteArray> InventoryModel::roleNames() const {
    return {{BarcodeRole, "barcode"},       {TitleRole, "title"},   {AuthorRole, "author"},
            {CallNumberRole, "callNumber"}, {LocationRole, "location"}, {StatusRole, "status"},
            {TimeRole, "time"},             {UidRole, "uid"},       {DetailRole, "detail"},
            {KindRole, "kind"},             {PositionRole, "position"}};
}
