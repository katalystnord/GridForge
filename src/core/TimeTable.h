#pragma once

// What a solve over time gives at every step, as a table (study spec 4.10,
// results/over-time.csv): a first column of times, in seconds, then a
// quantity to a column, its unit last in its head ("flow in mm^3/s").
// Written as RFC 4180 has it: a head with a comma or a quote in it, from a
// group's name, in quotes.

#include <QString>
#include <QStringList>

#include <optional>
#include <utility>
#include <vector>

namespace gf::core {

struct TimeTable {
    QStringList heads;                         // the times' first
    std::vector<std::vector<double>> columns;  // one per head, all as long; NaN: not given
    size_t rows() const { return columns.empty() ? 0 : columns.front().size(); }
};

QString timeTableText(const TimeTable &table);
// An empty table, and *error saying which line, for one that is none.
TimeTable readTimeTable(const QString &text, QString *error);

// The column to look at first: the first quantity that changes by more than
// a hundredth of itself once the start is over, else the first; -1 for none.
int firstChanging(const TimeTable &table);

// What an axis spans to hold a column. A flow set off at once begins with a
// spike that would flatten all the rest: when leaving out the first fiftieth
// of the time makes the span under a third, it is left out, and `cut` is true.
struct Span {
    double low = 0, high = 0;
    bool cut = false;
};
Span spanOf(const TimeTable &table, int column);

} // namespace gf::core
