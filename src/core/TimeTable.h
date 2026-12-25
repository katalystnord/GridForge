#pragma once

// What a solve over time gives at every step, as a table (study spec 4.10,
// results/over-time.csv; of 4.12 over frequencies): a first column of times, in seconds, then a
// quantity to a column, its unit last in its head ("flow in mm^3/s").
// Written as RFC 4180 has it: a head with a comma or a quote in it, from a
// group's name, in quotes.

#include <QString>
#include <QStringList>

#include <array>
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

// Pairs of numbers from text, a row to each, as copied from a spreadsheet or a
// CSV file: parted by a tab, a semicolon, a comma or spaces; with a tab or a
// semicolon a comma is a decimal one. A first line that is no numbers is a
// heading. Empty, and *error saying which line, if a line is no pair.
std::vector<std::array<double, 2>> readPairs(const QString &text, QString *error);

// Whether it goes by frequency and not by time: a part shaken by loads that come
// and go (study spec 4.12).
bool byFrequency(const TimeTable &table);
// The row where a column is largest; -1 for none.
int largestRow(const TimeTable &table, int column);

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

// A quantity that ends up repeating itself, as a flow that sheds its swirls
// does: how often, and its least, most and mean over the periods that agree.
struct Repeats {
    double frequency = 0;  // 1/s
    double least = 0, most = 0;
    double mean = 0;  // over time, not between the least and the most
    int periods = 0;  // counted back from the end, 3 at the least
    double from = 0, to = 0;  // the time those take, s
};
// None for a column whose last three periods do not agree, in length to a
// hundredth, in height to three hundredths of its swing (a cylinder's pressure
// drop, the noisiest of what repeats, keeps to 1.6); nor for one that swings by less than a
// thousandth of itself. A quantity with up to three crests to a period (the
// drag of a cylinder off its channel's middle has two) counts the whole of it.
std::optional<Repeats> repeating(const TimeTable &table, int column);

// A quantity that varies and does not itself repeat, beside one that does, as
// the drag of a turbulent wake beside its lift: its least, most and mean over
// that one's whole periods. Of a wall's forces, beside the one that swings
// most on the same wall; else beside what has repeated longest. None where the
// quantity repeats, or nothing does, or it varies by less than a thousandth.
struct Averaged {
    double least = 0, most = 0, mean = 0;
    int periods = 0;
    int of = 0;  // the column whose periods they are
};
std::optional<Averaged> averagedBeside(const TimeTable &table, int column);

} // namespace gf::core
