#include "calculix/HeatFlow.h"

#include "calculix/DeckWriter.h"
#include "calculix/InpWriter.h"
#include "core/Stress.h"
#include "core/Temperature.h"

#include <vtkDataArray.h>
#include <vtkPointData.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>

namespace gf::calculix {

namespace {

// One time point's RFL and what the step's loads put in at each of its nodes,
// cavities apart. Nothing to say without RFL, or without the temperatures a
// film's or radiation's heat goes by.
struct AtNodes {
    gf::core::AnalysisStep step;
    vtkDataArray *rfl = nullptr;
    std::vector<double> given;
    std::vector<double> kelvins;  // the mesh's nodes; empty when not told
};

std::optional<AtNodes> heatAt(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                              const gf::core::ResultsSeries &mesh, int point)
{
    if (setup.steps.empty() || !gf::core::isHeat(setup.steps.front()) || series.points.empty() || mesh.points.empty())
        return std::nullopt;
    const gf::core::TimePoint &at = point < 0 ? series.points.back() : series.points.at(size_t(point));
    AtNodes out;
    out.step = gf::core::loadsAt(setup.steps.front(), at.time);
    out.rfl = at.grid->GetPointData()->GetArray("RFL");
    // The results' nodes are the mesh's by their numbers in the deck.
    vtkPointData *found = at.grid->GetPointData();
    vtkDataArray *ids = found->GetArray("node id"), *temperature = found->GetArray("NDTEMP");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    vtkDataArray *meshIds = grid->GetPointData()->GetArray("node id");
    std::map<long long, vtkIdType> byId;
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p)
        byId[meshIds ? static_cast<long long>(meshIds->GetTuple1(p)) : p + 1] = p;
    std::vector<vtkIdType> onMesh(size_t(at.grid->GetNumberOfPoints()), -1);
    std::vector<double> kelvins(size_t(grid->GetNumberOfPoints()), 0);
    for (vtkIdType p = 0; p < at.grid->GetNumberOfPoints(); ++p)
        if (const auto one = byId.find(ids ? static_cast<long long>(ids->GetTuple1(p)) : p + 1); one != byId.end()) {
            onMesh[size_t(p)] = one->second;
            if (temperature)
                kelvins[size_t(one->second)] = temperature->GetTuple1(p);
        }
    // A film's heat, and radiation's, is by the temperature: without it, nothing true to say.
    if (!temperature && std::any_of(out.step.loads.begin(), out.step.loads.end(), [](const gf::core::Load &l) {
            return l.kind == gf::core::Load::Kind::Film || l.kind == gf::core::Load::Kind::Radiation;
        }))
        return std::nullopt;
    const std::vector<double> given = heatAtNodes(setup, out.step, mesh, kelvins);
    out.given.assign(onMesh.size(), 0);
    for (size_t p = 0; p < onMesh.size(); ++p)
        if (onMesh[p] >= 0)
            out.given[p] = given[size_t(onMesh[p])];
    if (temperature)
        out.kelvins = std::move(kelvins);
    return out;
}

const gf::core::NamedSet *nodesOf(const gf::core::ResultsSeries &series, const QString &group)
{
    const QString name = inpName(group);
    const auto set = std::find_if(series.sets.begin(), series.sets.end(), [&](const gf::core::NamedSet &s) {
        return s.nodes && s.name.compare(name, Qt::CaseInsensitive) == 0;  // ccx ignores case
    });
    return set == series.sets.end() ? nullptr : &*set;
}

} // namespace

std::vector<HeldHeat> heatThroughHeld(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                      const gf::core::ResultsSeries &mesh, int point)
{
    std::vector<HeldHeat> out;
    const std::optional<AtNodes> at = heatAt(series, setup, mesh, point);
    if (!at || !at->rfl)
        return out;
    std::set<vtkIdType> counted, inCavity;
    for (const gf::core::Load &l : at->step.loads)
        if (const gf::core::NamedSet *set = l.cavity.isEmpty() ? nullptr : nodesOf(series, l.group))
            inCavity.insert(set->members.begin(), set->members.end());
    for (const gf::core::Load &l : at->step.loads) {
        const gf::core::NamedSet *set = l.kind == gf::core::Load::Kind::Temperature ? nodesOf(series, l.group) : nullptr;
        if (!set)
            continue;
        HeldHeat h{l.group, l.temperature, 0, 0, false};
        for (vtkIdType p : set->members) {
            h.inCavity = h.inCavity || inCavity.count(p) > 0;
            if (counted.insert(p).second)
                h.flow += at->rfl->GetTuple1(p) - at->given[size_t(p)];
            else
                ++h.shared;
        }
        out.push_back(h);
    }
    return out;
}

std::vector<CavityHeat> heatFromCavities(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                         const gf::core::ResultsSeries &mesh, int point)
{
    std::vector<CavityHeat> out;
    if (setup.steps.empty() || std::all_of(setup.steps.front().loads.begin(), setup.steps.front().loads.end(),
                                           [](const gf::core::Load &l) { return l.cavity.isEmpty(); }))
        return out;
    const std::optional<AtNodes> at = heatAt(series, setup, mesh, point);
    if (!at || !at->rfl)
        return out;
    std::set<vtkIdType> held, counted;
    for (const gf::core::Load &l : at->step.loads)
        if (const gf::core::NamedSet *set = l.kind == gf::core::Load::Kind::Temperature ? nodesOf(series, l.group) : nullptr)
            held.insert(set->members.begin(), set->members.end());
    for (const gf::core::Load &l : at->step.loads) {
        const gf::core::NamedSet *set = l.cavity.isEmpty() ? nullptr : nodesOf(series, l.group);
        if (!set || std::any_of(set->members.begin(), set->members.end(), [&](vtkIdType p) { return held.count(p) > 0; }))
            continue;
        CavityHeat h{l.group, l.cavity, 0};
        for (vtkIdType p : set->members)
            if (counted.insert(p).second)
                h.flow += at->rfl->GetTuple1(p) - at->given[size_t(p)];
        out.push_back(h);
    }
    return out;
}

std::vector<ContactHeat> heatAcrossContacts(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                            const gf::core::ResultsSeries &mesh, int point)
{
    if (setup.contacts.empty())
        return {};
    const std::optional<AtNodes> at = heatAt(series, setup, mesh, point);
    return at && !at->kelvins.empty() ? heatAcrossContacts(setup, mesh, at->kelvins) : std::vector<ContactHeat>{};
}

QString contactHeatWords(const ContactHeat &heat, gf::core::Units units)
{
    const bool metres = units == gf::core::Units::MetreNewtonSecond;
    if (!(heat.opposite > 0))
        return QString("%1 to %2: no heat passes, as no part of them is across from the other").arg(heat.dependent, heat.independent);
    const bool back = heat.flow < 0;
    return QString("%1 to %2: %3 %4 across their contact, %5 K between them; %6 % of %7 is across from %8, at most %9 apart")
        .arg(back ? heat.independent : heat.dependent, back ? heat.dependent : heat.independent)
        .arg(std::abs(heat.flow), 0, 'g', 6)
        .arg(metres ? "W" : "mW")
        .arg(std::abs(heat.difference), 0, 'g', 4)
        .arg(100 * heat.opposite, 0, 'g', 3)
        .arg(heat.dependent, heat.independent, QString::number(heat.widest, 'g', 2) + (metres ? " m" : " mm"));
}

QString cavityHeatWords(const CavityHeat &heat, gf::core::Units units)
{
    return QString("%1, in cavity %2: %3 %4 radiated %5")
        .arg(heat.group, heat.cavity)
        .arg(std::abs(heat.flow), 0, 'g', 6)
        .arg(units == gf::core::Units::MetreNewtonSecond ? "W" : "mW", heat.flow < 0 ? "away" : "in");
}

gf::core::TimeTable heatOverTime(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                 const gf::core::ResultsSeries &mesh)
{
    gf::core::TimeTable out;
    if (setup.steps.empty() || !setup.steps.front().overTime || !gf::core::isHeat(setup.steps.front())
        || series.points.empty() || mesh.points.empty())
        return out;
    const bool metres = setup.units == gf::core::Units::MetreNewtonSecond;
    // Each node's share of the volume: what a source of 1 puts in at it.
    gf::core::AnalysisStep whole;
    gf::core::Load one;
    one.kind = gf::core::Load::Kind::HeatSource;
    one.heat = 1;
    whole.loads = {one};
    const std::vector<double> share = heatAtNodes(setup, whole, mesh, {});
    vtkDataArray *meshIds = mesh.points.front().grid->GetPointData()->GetArray("node id");
    std::map<long long, double> shareOf;
    for (size_t p = 0; p < share.size(); ++p)
        shareOf[meshIds ? static_cast<long long>(meshIds->GetTuple1(vtkIdType(p))) : static_cast<long long>(p) + 1] = share[p];
    auto put = [&](const QString &head, double value) {
        qsizetype c = out.heads.indexOf(head);
        if (c < 0) {
            c = out.heads.size();
            out.heads << head;
            out.columns.emplace_back();
        }
        out.columns[size_t(c)].push_back(value);
    };
    for (size_t k = 0; k < series.points.size(); ++k) {
        vtkPointData *pd = series.points[k].grid->GetPointData();
        put("time s", series.points[k].time);
        if (vtkDataArray *t = pd->GetArray("NDTEMP")) {
            vtkDataArray *ids = pd->GetArray("node id");
            double sum = 0, volume = 0;
            for (vtkIdType p = 0; p < t->GetNumberOfTuples(); ++p) {
                const auto of = shareOf.find(ids ? static_cast<long long>(ids->GetTuple1(p)) : p + 1);
                if (of == shareOf.end())
                    continue;
                sum += of->second * t->GetTuple1(p);
                volume += of->second;
            }
            put("hottest K", t->GetRange(0)[1]);
            put("coldest K", t->GetRange(0)[0]);
            if (volume > 0)
                put("average K", sum / volume);
        }
        for (const HeldHeat &h : heatThroughHeld(series, setup, mesh, int(k)))
            put(QString("heat in at %1 %2").arg(h.group, metres ? "W" : "mW"), h.flow);
        for (const ContactHeat &h : heatAcrossContacts(series, setup, mesh, int(k)))
            put(QString("heat from %1 to %2 %3").arg(h.dependent, h.independent, metres ? "W" : "mW"), h.flow);
        if (vtkDataArray *u = pd->GetArray("DISP"))
            put(QString("largest displacement ") + (metres ? "m" : "mm"), u->GetRange(-1)[1]);
        if (vtkDataArray *m = pd->GetArray(gf::core::kVonMisesName))
            put(QString("largest von Mises stress ") + (metres ? "Pa" : "MPa"), m->GetRange(0)[1]);
    }
    return out;
}

QString heatBeyondItsBounds(const gf::core::TimeTable &table, const gf::core::Setup &setup)
{
    using Kind = gf::core::Load::Kind;
    const qsizetype hot = table.heads.indexOf("hottest K"), cold = table.heads.indexOf("coldest K");
    if (hot < 0 || cold < 0 || setup.steps.empty())
        return {};
    const gf::core::AnalysisStep &step = setup.steps.front();
    double least = step.startTemperature, most = least;
    bool made = false, taken = false;
    for (const gf::core::Load &l : step.loads) {
        if (l.kind == Kind::Temperature || l.kind == Kind::Film || (l.kind == Kind::Radiation && !l.closed)) {
            const auto span = gf::core::spanOf(l.temperatures, l.temperature);
            least = std::min(least, span[0]);
            most = std::max(most, span[1]);
        } else if (l.kind == Kind::HeatFlux || l.kind == Kind::HeatSource) {
            const auto span = gf::core::spanOf(l.heats, l.heat);
            made = made || span[1] > 0;
            taken = taken || span[0] < 0;
        }
    }
    const double allowed = 0.01 * (most - least);
    for (size_t k = 0; k < table.rows() && allowed > 0; ++k) {
        const double below = taken ? 0 : least - table.columns[size_t(cold)][k];
        const double above = made ? 0 : table.columns[size_t(hot)][k] - most;
        if (std::max(below, above) > allowed)
            return QString("at %1 s it is %2 K %3 than anything that could make it so: the mesh is too coarse there for "
                           "so quick a change; a finer one, or a longer time step, takes that away")
                .arg(table.columns[0][k], 0, 'g', 6)
                .arg(std::max(below, above), 0, 'g', 3)
                .arg(below > above ? "colder" : "hotter");
    }
    return {};
}

QString radiationGaveUp(const QString &words, const gf::core::Setup &setup)
{
    if (!words.contains("too many cutbacks") || setup.steps.empty())
        return {};
    const gf::core::AnalysisStep &step = setup.steps.front();
    if (!gf::core::isHeat(step) || std::none_of(step.loads.begin(), step.loads.end(), [](const gf::core::Load &l) {
            return l.kind == gf::core::Load::Kind::Radiation;
        }))
        return {};
    return QString("; with radiation, ccx may not find a steady state far above where it starts: make the step one over "
                   "time, long enough to settle%1")
        .arg(step.kind == "heat" ? "" : ", or a heat step for the temperatures alone");
}

QString heldHeatWords(const HeldHeat &held, gf::core::Units units)
{
    const bool metres = units == gf::core::Units::MetreNewtonSecond;
    QString words = QString::fromUtf8("%1, held at %2 \u00b0C: %3 %4 %5")
                        .arg(held.group)
                        .arg(gf::core::toCelsius(held.temperature), 0, 'g', 6)
                        .arg(std::abs(held.flow), 0, 'g', 6)
                        .arg(metres ? "W" : "mW")
                        .arg(held.flow < 0 ? "out of the part" : "into the part");
    if (held.shared > 0)
        words += QString(" (%1 of its nodes counted with a face before it)").arg(held.shared);
    if (held.inCavity)
        words += ", with what it radiates in its cavity";
    return words;
}

} // namespace gf::calculix
