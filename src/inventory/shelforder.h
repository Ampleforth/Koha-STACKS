#pragma once

#include <QList>
#include <QString>

namespace inventory {
struct Item;
}

// Shelf order: which scans are out of call number order. Scans come in the
// order the wand passed the tags. Tags first seen in the same reader round
// (several in the field at once) arrive in no particular order, so they are
// sorted among themselves first. The longest run of scans already in order
// stays put; every other scan is out of place, and belongs between the
// in-order scans around its call number.
namespace shelforder {

struct Entry {
    QString key;     // from key(); empty leaves the scan out (not in the report, no call number)
    qint64 round = -1; // the reader round that first saw the tag; -1 for a typed barcode
};

struct Verdict {
    bool misplaced = false;
    int after = -1;  // the in-order entry it belongs after; -1 at the start
    int before = -1; // the in-order entry it belongs before; -1 at the end
};

// An item's place on the shelf: Koha's call number sort key, else the call
// number; empty when it has neither.
QString key(const inventory::Item &item);

// One verdict per entry. `descending` for a sweep from the end of the shelves
// back to the start.
QList<Verdict> analyse(const QList<Entry> &entries, bool descending = false);

} // namespace shelforder
