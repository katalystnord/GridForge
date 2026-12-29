#include "calculix/GrainStress.h"

#include "calculix/InpWriter.h"

#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkIdList.h>
#include <vtkNew.h>
#include <vtkPointData.h>

#include <cmath>

namespace gf::calculix {

const char *const kAlongGrainName = "stress along the grain (derived)";
const char *const kAcrossGrainName = "largest pull across the grain (derived)";
const char *const kShearGrainName = "shear along the grain (derived)";

QString addGrainStresses(gf::core::ResultsSeries &results, const gf::core::Setup &setup)
{
    using Vec = std::array<double, 3>;
    if (results.points.empty() || setup.directions.empty())
        return {};
    vtkUnstructuredGrid *mesh = results.points.front().grid;
    // Each element's lay: 0 none, else one of these. The same way, or straight against it, is one.
    std::vector<Vec> ways;
    std::vector<int> lay(size_t(mesh->GetNumberOfCells()), 0);
    for (const auto &[group, material] : setup.assign) {
        const gf::core::Material *m = setup.material(material);
        const auto lies = setup.directions.find(group);
        if (!m || !gf::core::byDirection(*m) || lies == setup.directions.end())
            continue;
        const auto &a = lies->second.along;
        const double size = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        const Vec x{a[0] / size, a[1] / size, a[2] / size};
        size_t k = 0;
        while (k < ways.size() && std::abs(ways[k][0] * x[0] + ways[k][1] * x[1] + ways[k][2] * x[2]) < 1 - 1e-12)
            ++k;
        if (k == ways.size())
            ways.push_back(x);
        for (const gf::core::NamedSet &s : results.sets)
            if (!s.nodes && (s.name == group || s.name == inpName(group)))
                for (vtkIdType c : s.members)
                    lay[size_t(c)] = int(k) + 1;
    }
    if (ways.empty())
        return {};
    std::vector<int> at(size_t(mesh->GetNumberOfPoints()), -1);  // -1: of no element yet; -2: of two that differ
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; c < mesh->GetNumberOfCells(); ++c) {
        mesh->GetCellPoints(c, ids);
        for (vtkIdType k = 0; k < ids->GetNumberOfIds(); ++k) {
            int &here = at[size_t(ids->GetId(k))];
            here = here == -1 || here == lay[size_t(c)] ? lay[size_t(c)] : -2;
        }
    }
    bool added = false, shared = false;
    for (gf::core::TimePoint &t : results.points) {
        vtkPointData *pd = t.grid->GetPointData();
        vtkDataArray *stress = pd->GetArray("STRESS");
        if (!stress || stress->GetNumberOfComponents() != 6 || pd->GetArray("STRESSI"))
            continue;
        vtkNew<vtkDoubleArray> along, across, shear;
        along->SetName(kAlongGrainName);
        across->SetName(kAcrossGrainName);
        shear->SetName(kShearGrainName);
        for (vtkDoubleArray *a : {along.Get(), across.Get(), shear.Get()}) {
            a->SetNumberOfTuples(stress->GetNumberOfTuples());
            a->Fill(NAN);
        }
        for (vtkIdType p = 0; p < stress->GetNumberOfTuples(); ++p) {
            shared = shared || at[size_t(p)] == -2;
            if (at[size_t(p)] < 1)
                continue;
            const Vec &x = ways[size_t(at[size_t(p)] - 1)];
            double s[6];
            stress->GetTuple(p, s);
            // The traction on the plane square to the grain: its part along the grain, and the rest.
            const Vec pull{s[0] * x[0] + s[3] * x[1] + s[5] * x[2], s[3] * x[0] + s[1] * x[1] + s[4] * x[2], s[5] * x[0] + s[4] * x[1] + s[2] * x[2]};
            const double normal = pull[0] * x[0] + pull[1] * x[1] + pull[2] * x[2];
            const Vec left{pull[0] - normal * x[0], pull[1] - normal * x[1], pull[2] - normal * x[2]};
            const double sheared = left[0] * left[0] + left[1] * left[1] + left[2] * left[2];
            // Of the stress square to the grain, two ways: their sum and the sum of their squares
            // do not change as the axes turn about it, and give the larger.
            const double sum = s[0] + s[1] + s[2] - normal;
            const double squares = s[0] * s[0] + s[1] * s[1] + s[2] * s[2] + 2 * (s[3] * s[3] + s[4] * s[4] + s[5] * s[5]) - normal * normal - 2 * sheared;
            along->SetValue(p, normal);
            shear->SetValue(p, std::sqrt(sheared));
            across->SetValue(p, 0.5 * sum + std::sqrt(std::max(0.0, 0.5 * squares - 0.25 * sum * sum)));
        }
        pd->AddArray(along);
        pd->AddArray(across);
        pd->AddArray(shear);
        added = true;
    }
    if (!added)
        return {};
    results.provenance << QString("derived by GridForge: %1, %2, %3, from STRESS and the set-up's directions").arg(kAlongGrainName, kAcrossGrainName, kShearGrainName);
    return shared ? QString("where parts that lie different ways, or are of different materials, are joined, CalculiX gives one averaged stress for both: the stresses "
                            "along and across the grain are left out at those nodes. Look just beside them")
                  : QString();
}

} // namespace gf::calculix
