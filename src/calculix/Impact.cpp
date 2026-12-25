#include "calculix/Impact.h"

#include "calculix/DeckWriter.h"
#include "calculix/InpWriter.h"
#include "core/Stress.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

#include <vtkDataArray.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>

namespace gf::calculix {

namespace {

bool isImpact(const gf::core::Setup &setup) { return !setup.steps.empty() && setup.steps.front().kind == gf::core::kImpact; }

double length(const std::array<double, 3> &v) { return std::hypot(v[0], v[1], v[2]); }

// "998 mm/s along -x", or with its parts where it goes along no axis.
QString motion(const QJsonArray &v, const QString &per)
{
    const std::array<double, 3> at{v[0].toDouble(), v[1].toDouble(), v[2].toDouble()};
    const double all = length(at);
    for (int d = 0; d < 3; ++d)
        if (std::abs(at[size_t(d)]) > 0.999 * all)
            return QString("%1 %2 along %3%4").arg(all, 0, 'g', 4).arg(per, at[size_t(d)] < 0 ? QString("-") : QString()).arg(QChar('x' + d));
    return QString("%1 %2 (x %3, y %4, z %5)").arg(all, 0, 'g', 4).arg(per).arg(at[0], 0, 'g', 4).arg(at[1], 0, 'g', 4).arg(at[2], 0, 'g', 4);
}

} // namespace

std::vector<ImpactRow> impactRows(const QString &dat, const gf::core::Setup &setup)
{
    static const QRegularExpression pressed("statistics for slave set (\\S+), master set (\\S+) and time\\s+(\\S+)"),
        moves("total kinetic energy for set \\S+ and time\\s+(\\S+)");
    std::vector<ImpactRow> out;
    auto at = [&](double time) -> ImpactRow & {
        for (ImpactRow &r : out)
            if (std::abs(r.time - time) <= 1e-6 * time)
                return r;
        out.push_back({time, std::vector<double>(setup.contacts.size(), 0), 0});
        return out.back();
    };
    const QStringList lines = dat.split('\n');
    auto numbers = [&](qsizetype from) {  // the next line that begins with one
        for (qsizetype k = from; k < std::min(from + 4, lines.size()); ++k) {
            const QStringList words = lines[k].simplified().split(' ');
            bool ok = false;
            words.front().toDouble(&ok);
            if (!ok)
                continue;
            std::vector<double> v;
            for (const QString &w : words)
                v.push_back(w.toDouble());
            return v;
        }
        return std::vector<double>();
    };
    for (qsizetype k = 0; k < lines.size(); ++k) {
        if (const auto m = pressed.match(lines[k]); m.hasMatch()) {
            const std::vector<double> v = numbers(k + 1);
            for (size_t c = 0; v.size() >= 3 && c < setup.contacts.size(); ++c)
                if (inpName(setup.contacts[c].dependent).compare(m.captured(1), Qt::CaseInsensitive) == 0
                    && inpName(setup.contacts[c].independent).compare(m.captured(2), Qt::CaseInsensitive) == 0)
                    at(m.captured(3).toDouble()).forces[c] = std::hypot(v[0], v[1], v[2]);
        } else if (const auto e = moves.match(lines[k]); e.hasMatch()) {
            if (const std::vector<double> v = numbers(k + 1); !v.empty())
                at(e.captured(1).toDouble()).moving = v[0];
        }
    }
    std::sort(out.begin(), out.end(), [](const ImpactRow &a, const ImpactRow &b) { return a.time < b.time; });
    return out;
}

gf::core::TimeTable impactTable(const gf::core::ResultsSeries &results, const gf::core::Setup &setup,
                                const gf::core::ResultsSeries &mesh, const std::vector<ImpactRow> &rows)
{
    gf::core::TimeTable table;
    if (!isImpact(setup) || results.points.empty())
        return table;
    const bool mm = setup.units == gf::core::Units::MillimetreNewtonSecond;
    vtkPointData *first = results.points.front().grid->GetPointData();
    const bool moves = first->GetArray("DISP"), strained = first->GetArray(gf::core::kVonMisesName), dents = first->GetArray("PE");
    table.heads << "time s";
    for (const gf::core::Contact &c : setup.contacts)
        if (!c.tied)  // joined node by node: ccx tells no force
            table.heads << QString("force between %1 and %2 N").arg(c.dependent, c.independent);
    for (const auto &[group, material] : setup.assign)
        table.heads << QString("speed of %1 %2").arg(group, mm ? "mm/s" : "m/s");
    if (moves)
        table.heads << (mm ? "largest displacement mm" : "largest displacement m");
    if (dents)
        table.heads << "largest plastic strain %";
    if (strained)
        table.heads << (mm ? "largest von Mises stress MPa" : "largest von Mises stress Pa") << (mm ? "energy in strain mJ" : "energy in strain J");
    table.heads << (mm ? "energy in motion mJ" : "energy in motion J");
    table.columns.resize(size_t(table.heads.size()));
    for (const gf::core::TimePoint &t : results.points) {
        // ccx writes the time with six digits in one file and seven in the other.
        const ImpactRow *row = nullptr;
        for (const ImpactRow &r : rows)
            if (std::abs(r.time - t.time) <= 1e-5 * std::abs(t.time))
                row = &r;
        size_t c = 0;
        table.columns[c++].push_back(t.time);
        for (size_t k = 0; k < setup.contacts.size(); ++k)
            if (!setup.contacts[k].tied)
                table.columns[c++].push_back(row ? row->forces[k] : NAN);
        for (const auto &[group, material] : setup.assign)
            table.columns[c++].push_back(length(meanVelocity(mesh, t.grid, group)));
        vtkPointData *pd = t.grid->GetPointData();
        if (moves) {
            vtkDataArray *d = pd->GetArray("DISP");
            table.columns[c++].push_back(d ? d->GetRange(-1)[1] : NAN);
        }
        if (dents) {
            vtkDataArray *p = pd->GetArray("PE");
            table.columns[c++].push_back(p ? 100 * std::max(0.0, p->GetRange(0)[1]) : NAN);  // ccx extrapolates it below 0
        }
        if (strained) {
            vtkDataArray *s = pd->GetArray(gf::core::kVonMisesName);
            table.columns[c++].push_back(s ? s->GetRange(0)[1] : NAN);
            table.columns[c++].push_back(strainEnergy(setup, mesh, t.grid));
        }
        table.columns[c].push_back(row ? row->moving : NAN);
    }
    return table;
}

QJsonObject impactReport(const gf::core::TimeTable &table, const gf::core::ResultsSeries &results, const gf::core::Setup &setup,
                         const gf::core::ResultsSeries &mesh)
{
    if (table.rows() == 0)
        return {};
    const gf::core::AnalysisStep &step = setup.steps.front();
    const std::vector<double> &times = table.columns[0];
    QJsonArray pairs, parts, peaks;
    size_t column = 1;
    for (const gf::core::Contact &c : setup.contacts) {
        if (c.tied)
            continue;
        const std::vector<double> &f = table.columns[column++];
        // Pressed at the times kept; what the spring of a contact keeps when two
        // faces only just meet is no touch.
        const double most = *std::max_element(f.begin(), f.end());
        QJsonObject pair{{"between", QJsonArray{c.dependent, c.independent}}, {"most", most}};
        int touching = 0;
        double impulse = 0, before = 0, beforeAt = 0;
        for (size_t k = 0; k < f.size(); ++k) {
            impulse += (f[k] + before) / 2 * (times[k] - beforeAt);
            before = f[k], beforeAt = times[k];
            if (f[k] > 0.01 * most && most > 0) {
                if (touching++ == 0)
                    pair["from"] = times[k];
                pair["to"] = times[k];
            }
            if (f[k] == most && most > 0)
                pair["most at"] = times[k];
        }
        pair["times touching"] = touching;
        pair["impulse"] = impulse;
        pairs.append(pair);
    }
    for (const auto &[group, material] : setup.assign) {
        ++column;
        const std::array<double, 3> v = meanVelocity(mesh, results.points.back().grid, group);
        parts.append(QJsonObject{{"group", group}, {"velocity at the end", QJsonArray{v[0], v[1], v[2]}}});
    }
    for (qsizetype c = 1; c < table.heads.size(); ++c)
        if (const int at = table.heads[c].startsWith("largest ") ? gf::core::largestRow(table, int(c)) : -1; at >= 0)
            peaks.append(QJsonObject{{"quantity", table.heads[c].section(' ', 0, -2)}, {"unit", table.heads[c].section(' ', -1)},
                                     {"most", table.columns[size_t(c)][size_t(at)]}, {"at", times[size_t(at)]}});
    QJsonObject out{{"duration", step.overTime->duration}, {"keep every", step.overTime->keepEvery},
                    {"contacts", pairs}, {"parts", parts}, {"peaks", peaks}};
    // Energy: nothing adds any but loads, so what is there is at most what it began with.
    const qsizetype strain = table.heads.indexOf(QRegularExpression("^energy in strain .*"));
    if (const double begun = energyOfMotion(setup, mesh); begun > 0 && strain > 0 && step.loads.empty()) {
        double most = 0, last = 0;
        for (size_t k = 0; k < times.size(); ++k)
            if (const double all = table.columns[size_t(strain)][k] + table.columns.back()[k]; std::isfinite(all))
                most = std::max(most, all), last = all;
        QJsonObject energy{{"at the start", begun}, {"most", most}, {"at the end", last}};
        if (const int dent = gf::core::largestRow(table, int(table.heads.indexOf("largest plastic strain %")));
            dent >= 0 && table.columns[size_t(table.heads.indexOf("largest plastic strain %"))][size_t(dent)] > 0)
            energy["dents"] = true;
        if (std::any_of(setup.supports.begin(), setup.supports.end(), [](const auto &s) { return s.elastic.has_value(); }))
            energy["springs"] = true;
        out["energy"] = energy;
    }
    return out;
}

QStringList impactWords(const QJsonObject &report, gf::core::Units units)
{
    QStringList out;
    const bool mm = units == gf::core::Units::MillimetreNewtonSecond;
    for (const QJsonValue &v : report["contacts"].toArray()) {
        const QJsonObject c = v.toObject();
        if (c["times touching"].toInt() > 0)
            out << QString("%1 against %2: at most %3 N, at %4 s; touching from about %5 s to %6 s (of the times kept)")
                       .arg(c["between"].toArray()[0].toString(), c["between"].toArray()[1].toString())
                       .arg(c["most"].toDouble(), 0, 'g', 4).arg(c["most at"].toDouble(), 0, 'g', 4)
                       .arg(c["from"].toDouble(), 0, 'g', 4).arg(c["to"].toDouble(), 0, 'g', 4);
    }
    for (const QJsonValue &v : report["parts"].toArray())
        out << QString("%1 goes on at %2 at the end").arg(v.toObject()["group"].toString(), motion(v.toObject()["velocity at the end"].toArray(), mm ? "mm/s" : "m/s"));
    for (const QJsonValue &v : report["peaks"].toArray())
        out << QString("%1: %2 %3, at %4 s (of the times kept)").arg(v.toObject()["quantity"].toString()).arg(v.toObject()["most"].toDouble(), 0, 'g', 6)
                   .arg(v.toObject()["unit"].toString()).arg(v.toObject()["at"].toDouble(), 0, 'g', 6);
    if (const QJsonObject e = report["energy"].toObject(); !e.isEmpty())
        out << QString("energy: %1 %2 at the start, %3 at the end, in motion and strain%4")
                   .arg(e["at the start"].toDouble(), 0, 'g', 4).arg(mm ? "mJ" : "J").arg(e["at the end"].toDouble(), 0, 'g', 4)
                   .arg((e["springs"].toBool() ? QString("; what the elastic supports hold is not in it") : QString())
                        + (e["dents"].toBool() ? QString("; the rest went into denting it, and any friction") : QString()));
    return out;
}

QStringList impactNotes(const QJsonObject &report, const gf::core::TimeTable &table, const gf::core::Setup &setup)
{
    QStringList notes;
    if (report.isEmpty())
        return notes;
    const double end = table.columns[0].back();
    for (const QJsonValue &v : report["contacts"].toArray()) {
        const QJsonObject c = v.toObject();
        const QString pair = c["between"].toArray()[0].toString() + " and " + c["between"].toArray()[1].toString();
        if (c["times touching"].toInt() == 0)
            notes << QString("%1 press on each other at none of the times kept: they never met, or for less than %2 s").arg(pair).arg(setup.steps.front().overTime->keepEvery);
        else if (c["to"].toDouble() >= end * (1 - 1e-6))
            notes << QString("%1 still press on each other at the end, %2 s; follow it longer to see them part").arg(pair).arg(end);
        else if (c["times touching"].toInt() < 10)
            notes << QString("%1 touch at only %2 of the times kept, so the most they press may fall between two; keep more").arg(pair).arg(c["times touching"].toInt());
    }
    if (const qsizetype dent = table.heads.indexOf("largest plastic strain %"); dent > 0)
        if (const std::vector<double> &p = table.columns[size_t(dent)];
            std::any_of(setup.assign.begin(), setup.assign.end(), [&](const auto &a) {
                const gf::core::Material *m = setup.material(a.second);
                return m && !m->plastic.isEmpty();
            }) && *std::max_element(p.begin(), p.end()) > 0)
            notes << "where a part has dented, it went by a curve measured slowly; many metals yield later when struck fast, so its dents may "
                     "be told too large and the forces too small. Johnson-Cook's law, in the material's Properties, has that in it";
    if (const QJsonObject e = report["energy"].toObject(); !e.isEmpty())
        if (const double over = e["most"].toDouble() / e["at the start"].toDouble() - 1; over > 0.05)
            notes << QString("the parts have %1 % more energy than they began with, which nothing gave them: do not trust this run; "
                             "a finer mesh or a softer contact may do").arg(100 * over, 0, 'f', 0);
    return notes;
}

QString looseNodes(const QByteArray &log)
{
    // "no tied MPC generated for node 12", or "DOF 1 of node 12 is not active", over some lines
    static const QRegularExpression loose("WARNING in gentiedmpc:(?:\\s+no tied MPC\\s+generated for node|\\s+DOF\\s+\\d+\\s+of node)\\s+(\\d+)");
    QSet<QString> nodes;
    for (auto it = loose.globalMatch(QString::fromLatin1(log)); it.hasNext();)
        nodes.insert(it.next().captured(1));
    if (nodes.isEmpty())
        return {};
    return QString("%1 %2 of the tied faces %3 not joined to the other side: too far from it, past its edge or held already. Look whether the "
                   "parts are joined where they should be")
        .arg(nodes.size()).arg(nodes.size() == 1 ? "node" : "nodes", nodes.size() == 1 ? "is" : "are");
}

double impactFraction(const QByteArray &log, const gf::core::OverTime &over)
{
    static const QRegularExpression begun("^\\s*STEP\\s+(\\d+)\\s*$", QRegularExpression::MultilineOption);
    int step = 0;
    for (auto it = begun.globalMatch(QString::fromLatin1(log)); it.hasNext();)
        step = it.next().captured(1).toInt();
    const double steps = std::round(over.duration / over.keepEvery);
    return steps > 0 ? std::clamp((step - 1) / steps, 0.0, 1.0) : 0;
}

} // namespace gf::calculix
