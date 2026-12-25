#include "core/TimeTable.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace gf::core {

namespace {

QStringList cellsOf(const QString &line)
{
    QStringList cells{QString()};
    bool quoted = false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (quoted && c == '"' && i + 1 < line.size() && line[i + 1] == '"')
            cells.back() += line[++i];
        else if (c == '"')
            quoted = !quoted;
        else if (c == ',' && !quoted)
            cells << QString();
        else
            cells.back() += c;
    }
    return cells;
}

// The least and most of a column from the row `from` on; low over high if none.
std::pair<double, double> reach(const std::vector<double> &column, size_t from)
{
    double low = INFINITY, high = -INFINITY;
    for (size_t k = from; k < column.size(); ++k)
        if (std::isfinite(column[k]))
            low = std::min(low, column[k]), high = std::max(high, column[k]);
    return {low, high};
}

size_t afterStart(const TimeTable &t)
{
    const std::vector<double> &time = t.columns.front();
    return size_t(std::upper_bound(time.begin(), time.end(), time.back() / 50) - time.begin());
}

} // namespace

QString timeTableText(const TimeTable &table)
{
    QStringList heads;
    for (QString h : table.heads)
        heads << (h.contains(',') || h.contains('"') ? '"' + h.replace("\"", "\"\"") + '"' : h);
    QString text = heads.join(',') + '\n';
    for (size_t k = 0; k < table.rows(); ++k) {
        QStringList cells;
        for (const std::vector<double> &c : table.columns)
            cells << (std::isnan(c[k]) ? QString() : QString::number(c[k], 'g', 10));
        text += cells.join(',') + '\n';
    }
    return text;
}

TimeTable readTimeTable(const QString &text, QString *error)
{
    TimeTable t;
    const QStringList lines = text.split('\n');
    t.heads = cellsOf(lines.value(0).trimmed());
    if (t.heads.size() < 2) {
        *error = "no table: its first line names fewer than two columns";
        return {};
    }
    t.columns.resize(size_t(t.heads.size()));
    for (qsizetype n = 1; n < lines.size(); ++n) {
        const QString line = lines[n].trimmed();
        if (line.isEmpty())
            continue;
        const QStringList cells = line.split(',');
        if (cells.size() != t.heads.size()) {
            *error = QString("line %1 has %2 values, not %3").arg(n + 1).arg(cells.size()).arg(t.heads.size());
            return {};
        }
        for (qsizetype c = 0; c < cells.size(); ++c) {
            bool ok = true;
            const double v = cells[c].isEmpty() ? std::nan("") : cells[c].toDouble(&ok);
            if (!ok || (c == 0 && !std::isfinite(v))) {
                *error = QString("line %1: \"%2\" is not a number").arg(n + 1).arg(cells[c]);
                return {};
            }
            t.columns[size_t(c)].push_back(v);
        }
    }
    error->clear();
    return t;
}

std::vector<std::array<double, 2>> readPairs(const QString &text, QString *error)
{
    std::vector<std::array<double, 2>> out;
    const QStringList lines = text.split('\n');
    bool first = true;
    for (qsizetype n = 0; n < lines.size(); ++n) {
        QString line = lines[n].trimmed();
        if (line.isEmpty())
            continue;
        static const QRegularExpression strong("[\t;]"), any("[\\s,;]+");
        if (line.contains(strong))
            line.replace(',', '.');
        const QStringList cells = line.split(any, Qt::SkipEmptyParts);
        bool a = false, b = false;
        const std::array<double, 2> pair{cells.value(0).toDouble(&a), cells.value(1).toDouble(&b)};
        if (cells.size() == 2 && a && b && std::isfinite(pair[0]) && std::isfinite(pair[1]))
            out.push_back(pair);
        else if (!first || a) {
            *error = QString("line %1 is not a pair of numbers: %2").arg(n + 1).arg(lines[n].trimmed().left(60));
            return {};
        }
        first = false;
    }
    *error = out.empty() ? "no pairs of numbers in it" : "";
    return out;
}

bool byFrequency(const TimeTable &table) { return !table.heads.isEmpty() && table.heads.front() == "frequency Hz"; }

int largestRow(const TimeTable &table, int column)
{
    int at = -1;
    if (column < 0 || size_t(column) >= table.columns.size())
        return at;
    const std::vector<double> &v = table.columns[size_t(column)];
    for (size_t k = 0; k < v.size(); ++k)
        if (std::isfinite(v[k]) && (at < 0 || v[k] > v[size_t(at)]))
            at = int(k);
    return at;
}

int firstChanging(const TimeTable &table)
{
    if (table.columns.size() < 2 || table.rows() == 0)
        return -1;
    const size_t from = afterStart(table);
    for (size_t c = 1; c < table.columns.size(); ++c)
        if (const auto [low, high] = reach(table.columns[c], from);
            high - low > 0.01 * std::max(std::abs(low), std::abs(high)))
            return int(c);
    return 1;
}

Span spanOf(const TimeTable &table, int column)
{
    if (column < 1 || size_t(column) >= table.columns.size() || table.rows() == 0)
        return {};
    const auto [low, high] = reach(table.columns[size_t(column)], 0);
    if (low > high)
        return {};
    const auto [later, latest] = reach(table.columns[size_t(column)], afterStart(table));
    if (latest > later && latest - later < (high - low) / 3)
        return {later, latest, true};
    return {low, high, false};
}

std::optional<Repeats> repeating(const TimeTable &table, int column)
{
    if (column < 1 || size_t(column) >= table.columns.size() || table.rows() < 8)
        return {};
    const std::vector<double> &t = table.columns.front(), &v = table.columns[size_t(column)];
    if (!std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); }))
        return {};
    // The last half of the time: what came before is the start.
    const size_t from = size_t(std::lower_bound(t.begin(), t.end(), (t.front() + t.back()) / 2) - t.begin());
    const auto [low, high] = reach(v, from);
    const double swing = high - low, middle = (high + low) / 2;
    if (!(swing > 1e-3 * std::max(std::abs(low), std::abs(high))))
        return {};

    // Where it comes up through the middle, having been well below it.
    struct Crossing {
        double time;
        size_t next;  // the first row past it
    };
    std::vector<Crossing> up;
    bool below = false;
    for (size_t k = from + 1; k < v.size(); ++k) {
        below = below || v[k - 1] < middle - 0.1 * swing;
        if (below && v[k - 1] < middle && v[k] >= middle) {
            up.push_back({t[k - 1] + (middle - v[k - 1]) / (v[k] - v[k - 1]) * (t[k] - t[k - 1]), k});
            below = false;
        }
    }

    struct Period {
        double length, least, most;
    };
    for (size_t crests = 1; crests <= 3; ++crests) {
        // From the last back, while they are as the last.
        std::vector<Period> same;
        size_t end = up.size();
        for (; end > crests; end -= crests) {
            const Crossing &a = up[end - 1 - crests], &b = up[end - 1];
            Period p{b.time - a.time, INFINITY, -INFINITY};
            for (size_t k = a.next; k < b.next; ++k)
                p.least = std::min(p.least, v[k]), p.most = std::max(p.most, v[k]);
            if (!same.empty()
                && (std::abs(p.length - same.front().length) > 0.01 * same.front().length
                    || std::abs(p.least - same.front().least) > 0.03 * swing || std::abs(p.most - same.front().most) > 0.03 * swing))
                break;
            same.push_back(p);
        }
        if (same.size() < 3)
            continue;
        Repeats r;
        r.periods = int(same.size());
        const Crossing &a = up[end - 1], &b = up.back();
        r.frequency = r.periods / (b.time - a.time);
        r.least = INFINITY, r.most = -INFINITY;
        for (const Period &p : same)
            r.least = std::min(r.least, p.least), r.most = std::max(r.most, p.most);
        // By trapezoids, the parts of a step at either end among them.
        double area = 0, before = a.time, value = middle;
        for (size_t k = a.next; k < b.next; ++k) {
            area += (v[k] + value) / 2 * (t[k] - before);
            before = t[k], value = v[k];
        }
        area += (middle + value) / 2 * (b.time - before);
        r.mean = area / (b.time - a.time);
        r.from = a.time, r.to = b.time;
        return r;
    }
    return {};
}

std::optional<Averaged> averagedBeside(const TimeTable &table, int column)
{
    if (column < 1 || size_t(column) >= table.columns.size() || repeating(table, column))
        return {};
    const std::vector<double> &t = table.columns.front(), &v = table.columns[size_t(column)];
    if (!std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); }))
        return {};
    // "force on Cylinder x N": the same wall's others begin alike.
    auto wall = [&](int c) { return table.heads[c].startsWith("force on ") ? table.heads[c].section(' ', 0, -3) : QString(); };
    std::optional<Repeats> best;
    Averaged out;
    bool sameWall = false;
    for (int c = 1; c < int(table.columns.size()); ++c) {
        const std::optional<Repeats> r = c == column ? std::nullopt : repeating(table, c);
        if (!r)
            continue;
        const bool same = !wall(c).isEmpty() && wall(c) == wall(column);
        const bool better = !best || (same != sameWall ? same
                                      : same           ? r->most - r->least > best->most - best->least
                                                       : r->to - r->from > best->to - best->from);
        if (better)
            best = r, sameWall = same, out.of = c, out.periods = r->periods;
    }
    if (!best)
        return {};
    auto at = [&](double time) {
        const size_t k = std::clamp<size_t>(size_t(std::upper_bound(t.begin(), t.end(), time) - t.begin()), 1, t.size() - 1);
        return v[k - 1] + (v[k] - v[k - 1]) * (time - t[k - 1]) / (t[k] - t[k - 1]);
    };
    double area = 0, before = best->from, value = at(before);
    out.least = out.most = value;
    auto on = [&](double time, double x) {
        area += (x + value) / 2 * (time - before);
        before = time, value = x;
        out.least = std::min(out.least, x), out.most = std::max(out.most, x);
    };
    for (size_t k = 0; k < t.size(); ++k)
        if (t[k] > best->from && t[k] < best->to)
            on(t[k], v[k]);
    on(best->to, at(best->to));
    out.mean = area / (best->to - best->from);
    if (!(out.most - out.least > 1e-3 * std::max(std::abs(out.least), std::abs(out.most))))
        return {};
    return out;
}

} // namespace gf::core
