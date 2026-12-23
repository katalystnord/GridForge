#include "calculix/HeatFlow.h"

#include "calculix/InpWriter.h"
#include "core/Temperature.h"

#include <vtkDataArray.h>
#include <vtkPointData.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace gf::calculix {

std::vector<HeldHeat> heatThroughHeld(const gf::core::ResultsSeries &series, const gf::core::AnalysisStep &step)
{
    std::vector<HeldHeat> out;
    if (!gf::core::isHeat(step) || series.points.empty())
        return out;
    vtkDataArray *rfl = series.points.back().grid->GetPointData()->GetArray("RFL");
    if (!rfl)
        return out;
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
                h.flow += rfl->GetTuple1(p);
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
