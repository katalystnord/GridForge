#include "calculix/Limits.h"

#include "calculix/InpWriter.h"
#include "calculix/MaterialAxes.h"

#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkIdList.h>
#include <vtkNew.h>
#include <vtkPointData.h>

#include <cmath>
#include <set>

namespace gf::calculix {

const char *const kLimitShareName = "share of the limit (derived)";

namespace {

const char *const kWays[6] = {"X", "Y", "Z", "XY", "YZ", "XZ"};  // as the stress has them

struct Nearest {
    double share = -1, stress = 0, limit = 0, time = 0;
    int way = 0;
    double at[3] = {0, 0, 0};
};

QString wayWords(int way, double stress)
{
    return way > 2 ? QString("shear in %1").arg(kWays[way]) : QString("%1 along %2").arg(stress < 0 ? "compression" : "tension", kWays[way]);
}

} // namespace

QStringList addLimitShares(gf::core::ResultsSeries &results, const gf::core::Setup &setup, QStringList *over)
{
    if (results.points.empty() || !gf::core::hasLimits(setup))
        return {};
    vtkUnstructuredGrid *mesh = results.points.front().grid;
    // The one material at each node; -1 none yet, -2 where two meet.
    std::vector<const gf::core::Material *> materials;
    std::vector<int> of(size_t(mesh->GetNumberOfPoints()), -1);
    std::map<QString, std::set<vtkIdType>> nodesOf;
    vtkNew<vtkIdList> ids;
    for (const auto &[group, name] : setup.assign) {
        const gf::core::Material *m = setup.material(name);
        const int k = int(materials.size());
        int same = k;
        for (int j = 0; j < k; ++j)
            if (materials[size_t(j)] == m)
                same = j;
        materials.push_back(m);
        for (const gf::core::NamedSet &s : results.sets)
            if (!s.nodes && (s.name == group || s.name == inpName(group)))
                for (vtkIdType c : s.members) {
                    mesh->GetCellPoints(c, ids);
                    for (vtkIdType p : *ids) {
                        int &one = of[size_t(p)];
                        one = one == -1 || one == same ? same : -2;
                        nodesOf[group].insert(p);
                    }
                }
    }
    std::map<QString, Nearest> nearest;
    int states = 0;
    for (gf::core::TimePoint &t : results.points) {
        vtkPointData *pd = t.grid->GetPointData();
        vtkDataArray *stress = pd->GetArray(kMaterialStressName);
        if (!stress || !t.name.isEmpty())  // a mode's stress has no size of its own
            continue;
        ++states;
        vtkNew<vtkDoubleArray> out;
        out->SetName(kLimitShareName);
        out->SetNumberOfTuples(stress->GetNumberOfTuples());
        out->Fill(NAN);
        for (const auto &[group, nodes] : nodesOf) {
            const gf::core::Material *m = setup.material(setup.assign.at(group));
            if (!m || m->limits.empty())
                continue;
            Nearest &n = nearest[group];
            for (vtkIdType p : nodes) {
                double s[6], most = NAN;
                stress->GetTuple(p, s);
                if (of[size_t(p)] < 0 || !std::isfinite(s[0]))
                    continue;
                for (int way = 0; way < 6; ++way) {
                    const auto limit = m->limits.find(gf::core::limitKey(kWays[way], s[way] < 0));
                    if (limit == m->limits.end())
                        continue;
                    const double share = std::abs(s[way]) / limit->second;
                    if (!(share <= most))
                        most = share;
                    if (share > n.share) {
                        n = {share, s[way], limit->second, t.time, way, {}};
                        mesh->GetPoint(p, n.at);
                    }
                }
                out->SetTuple1(p, most);
            }
        }
        pd->AddArray(out);
    }
    if (!states)
        return {gf::core::limitsNotLookedAt(setup)};
    results.provenance << QString("derived by GridForge: %1, each stress in the material's axes over the study's limit for it (maximum stress criterion)").arg(kLimitShareName);
    QStringList said;
    for (const auto &[group, n] : nearest) {
        const gf::core::Material *m = setup.material(setup.assign.at(group));
        if (n.share < 0) {
            said << QString("%1: no stress of its own to hold against %2's limits").arg(group, m->name);
            continue;
        }
        auto four = [](double x) { return QString::number(x, 'g', 4); };
        // All at once: a name may hold a "%7".
        QString line = QString(n.share > 1 ? "%1 is over a limit of %3, at %2 times it: %4, %5 of %6, at (%7, %8, %9)" : "%1 comes to %2 of a limit of %3: %4, %5 of %6, at (%7, %8, %9)")
                           .arg(group, QString::number(n.share, 'g', 3), m->name, wayWords(n.way, n.stress), four(std::abs(n.stress)), four(n.limit), four(n.at[0]), four(n.at[1]), four(n.at[2]));
        if (states > 1)
            line += QString(", at time %1").arg(n.time, 0, 'g', 6);
        QStringList none;
        for (int way = 0; way < 6; ++way)
            for (bool pressed : {false, true})
                if (!(way > 2 && pressed) && !m->limits.count(gf::core::limitKey(kWays[way], pressed)))
                    none << wayWords(way, pressed ? -1 : 1);
        if (!none.isEmpty())
            line += QString(". Not looked at, for no limit is given: ") + none.join(", ");
        said << line;
        if (over && n.share > 1)
            *over << line;
    }
    return said;
}

} // namespace gf::calculix
