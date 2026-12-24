#include "calculix/HeatFlow.h"

#include "calculix/DeckWriter.h"
#include "calculix/InpWriter.h"
#include "core/Temperature.h"

#include <vtkDataArray.h>
#include <vtkPointData.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace gf::calculix {

std::vector<HeldHeat> heatThroughHeld(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                      const gf::core::ResultsSeries &mesh)
{
    std::vector<HeldHeat> out;
    if (setup.steps.empty() || !gf::core::isHeat(setup.steps.front()) || series.points.empty() || mesh.points.empty())
        return out;
    const gf::core::AnalysisStep &step = setup.steps.front();
    vtkDataArray *rfl = series.points.back().grid->GetPointData()->GetArray("RFL");
    if (!rfl)
        return out;
    // The results' nodes are the mesh's by their numbers in the deck.
    vtkPointData *found = series.points.back().grid->GetPointData();
    vtkDataArray *ids = found->GetArray("node id"), *temperature = found->GetArray("NDTEMP");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    vtkDataArray *meshIds = grid->GetPointData()->GetArray("node id");
    std::map<long long, vtkIdType> byId;
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p)
        byId[meshIds ? static_cast<long long>(meshIds->GetTuple1(p)) : p + 1] = p;
    std::vector<vtkIdType> onMesh(size_t(rfl->GetNumberOfTuples()), -1);
    std::vector<double> kelvins(size_t(grid->GetNumberOfPoints()), 0);
    for (vtkIdType p = 0; p < rfl->GetNumberOfTuples(); ++p)
        if (const auto at = byId.find(ids ? static_cast<long long>(ids->GetTuple1(p)) : p + 1); at != byId.end()) {
            onMesh[size_t(p)] = at->second;
            if (temperature)
                kelvins[size_t(at->second)] = temperature->GetTuple1(p);
        }
    // A film's heat is by the temperature: without it, nothing true to say.
    if (!temperature && std::any_of(step.loads.begin(), step.loads.end(), [](const gf::core::Load &l) {
            return l.kind == gf::core::Load::Kind::Film;
        }))
        return out;
    const std::vector<double> given = heatAtNodes(setup, step, mesh, kelvins);
    std::set<vtkIdType> counted;
    for (const gf::core::Load &l : step.loads) {
        if (l.kind != gf::core::Load::Kind::Temperature)
            continue;
        const QString name = inpName(l.group);
        const auto set = std::find_if(series.sets.begin(), series.sets.end(), [&](const gf::core::NamedSet &s) {
            return s.nodes && s.name.compare(name, Qt::CaseInsensitive) == 0;  // ccx ignores case
        });
        if (set == series.sets.end())
            continue;
        HeldHeat h{l.group, l.temperature, 0, 0};
        for (vtkIdType p : set->members) {
            if (counted.insert(p).second)
                h.flow += rfl->GetTuple1(p) - (onMesh[size_t(p)] >= 0 ? given[size_t(onMesh[size_t(p)])] : 0);
            else
                ++h.shared;
        }
        out.push_back(h);
    }
    return out;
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
    return words;
}

} // namespace gf::calculix
