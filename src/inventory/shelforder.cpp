#include "shelforder.h"

#include "inventorydata.h"

#include <algorithm>

namespace shelforder {

QString key(const inventory::Item &item) {
    const QString sort = item.callNumberSort.trimmed();
    return (sort.isEmpty() ? item.callNumber.simplified() : sort).toLower();
}

QList<Verdict> analyse(const QList<Entry> &entries, bool descending) {
    QList<Verdict> verdicts(entries.size());
    auto less = [&](int a, int b) {
        const int c = entries.at(a).key.compare(entries.at(b).key);
        return descending ? c > 0 : c < 0;
    };

    // The scans that take part, in the order the wand passed them, each
    // reader round's tags sorted among themselves.
    QList<int> order;
    for (int i = 0; i < entries.size(); ++i)
        if (!entries.at(i).key.isEmpty())
            order.append(i);
    for (qsizetype start = 0; start < order.size();) {
        qsizetype end = start + 1;
        if (const qint64 round = entries.at(order.at(start)).round; round >= 0)
            while (end < order.size() && entries.at(order.at(end)).round == round)
                ++end;
        std::stable_sort(order.begin() + start, order.begin() + end, less);
        start = end;
    }

    // The longest run in order (equal keys count as in order). Of the
    // longest runs, the one ending lowest wins, so a scan far ahead of its
    // neighbours is the one flagged rather than everything after it.
    QList<int> tails;                      // positions in `order`
    QList<int> previous(order.size(), -1); // the position before each in its run
    for (int p = 0; p < order.size(); ++p) {
        const auto slot = std::upper_bound(tails.begin(), tails.end(), p,
                                           [&](int value, int tail) { return less(order.at(value), order.at(tail)); });
        previous[p] = slot == tails.begin() ? -1 : *(slot - 1);
        if (slot == tails.end())
            tails.append(p);
        else
            *slot = p;
    }
    QList<bool> kept(order.size(), false);
    for (int p = tails.isEmpty() ? -1 : tails.last(); p >= 0; p = previous.at(p))
        kept[p] = true;

    QList<int> line; // the in-order entries, in shelf order
    for (int p = 0; p < order.size(); ++p)
        if (kept.at(p))
            line.append(order.at(p));
    for (int p = 0; p < order.size(); ++p) {
        if (kept.at(p))
            continue;
        const int entry = order.at(p);
        const auto place = std::upper_bound(line.begin(), line.end(), entry, less);
        Verdict &verdict = verdicts[entry];
        verdict.misplaced = true;
        verdict.after = place == line.begin() ? -1 : *(place - 1);
        verdict.before = place == line.end() ? -1 : *place;
    }
    return verdicts;
}

} // namespace shelforder
