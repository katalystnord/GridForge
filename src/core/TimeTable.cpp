#include "core/TimeTable.h"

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

} // namespace gf::core
