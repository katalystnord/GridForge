#include "calculix/GrainStress.h"

#include "calculix/InpWriter.h"

#include "core/Scan.h"

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkIdList.h>
#include <vtkNew.h>
#include <vtkPointData.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace gf::calculix {

const char *const kAlongGrainName = "stress along the grain (derived)";
const char *const kAcrossGrainName = "largest pull across the grain (derived)";
const char *const kShearGrainName = "shear along the grain (derived)";

void addScanValues(gf::core::ResultsSeries &results, const gf::core::ResultsSeries &mesh)
{
    if (results.points.empty() || mesh.points.empty())
        return;
    vtkCellData *from = mesh.points.front().grid->GetCellData();
    vtkDataArray *own = from->GetArray("element id"), *there = results.points.front().grid->GetCellData()->GetArray("element id");
    const vtkIdType cells = results.points.front().grid->GetNumberOfCells();
    std::map<long long, vtkIdType> at;
    for (const char *name : {gf::core::kScanAlong, gf::core::kScanAcross, gf::core::kScanDensity}) {
        vtkDataArray *values = from->GetArray(name);
        if (!values)
            continue;
        if (at.empty())
            for (vtkIdType c = 0; c < values->GetNumberOfTuples(); ++c)
                at[own ? static_cast<long long>(own->GetTuple1(c)) : c + 1] = c;
        vtkNew<vtkDoubleArray> out;
        out->SetName(name);
        out->SetNumberOfComponents(values->GetNumberOfComponents());
        out->SetNumberOfTuples(cells);
        out->Fill(NAN);
        for (vtkIdType c = 0; c < cells; ++c)
            if (const auto it = at.find(there ? static_cast<long long>(there->GetTuple1(c)) : c + 1); it != at.end())
                out->SetTuple(c, it->second, values);
        for (gf::core::TimePoint &t : results.points)
            t.grid->GetCellData()->AddArray(out);
    }
}

QString addGrainStresses(gf::core::ResultsSeries &results, const gf::core::Setup &setup)
{
    using Vec = std::array<double, 3>;
    if (results.points.empty() || (setup.directions.empty() && setup.scans.empty()))
        return {};
    vtkUnstructuredGrid *mesh = results.points.front().grid;
    // Which way the grain runs in each element, 0 where it has none; and those of a scan,
    // where it turns from one to the next.
    std::vector<Vec> way(size_t(mesh->GetNumberOfCells()), Vec{});
    std::vector<bool> turns(way.size(), false);
    vtkDataArray *scanned = mesh->GetCellData()->GetArray(gf::core::kScanAlong);
    bool any = false;
    for (const auto &[group, material] : setup.assign) {
        const gf::core::Material *m = setup.material(material);
        if (!m || !gf::core::byDirection(*m))
            continue;
        const bool fromScan = setup.grainFromScan(group) && scanned;
        const auto lies = setup.directions.find(group);
        if (!fromScan && lies == setup.directions.end())
            continue;
        Vec x{};
        if (!fromScan) {
            const auto &a = lies->second.along;
            const double size = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
            x = {a[0] / size, a[1] / size, a[2] / size};
        }
        for (const gf::core::NamedSet &s : results.sets)
            if (!s.nodes && (s.name == group || s.name == inpName(group)))
                for (vtkIdType c : s.members) {
                    if (fromScan)
                        scanned->GetTuple(c, x.data());
                    way[size_t(c)] = x;
                    turns[size_t(c)] = fromScan;
                    any = true;
                }
    }
    if (!any)
        return {};
    // At a node, the middle one of its elements' ways, which have no front and back; how far off
    // it the farthest is; and whether all of them turn.
    const size_t nodes = size_t(mesh->GetNumberOfPoints());
    std::vector<Vec> middle(nodes, Vec{});
    std::vector<int> at(nodes, -1);  // -1: of no element yet; 0: no grain; 1: grain; -2: neither the one nor the other
    std::vector<bool> turning(nodes, true);
    std::vector<double> nearest(nodes, 1);
    vtkNew<vtkIdList> ids;
    auto dot = [](const Vec &a, const Vec &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    for (int pass : {0, 1})
        for (vtkIdType c = 0; c < mesh->GetNumberOfCells(); ++c) {
            const Vec &x = way[size_t(c)];
            const int kind = dot(x, x) > 0;
            mesh->GetCellPoints(c, ids);
            for (vtkIdType k = 0; k < ids->GetNumberOfIds(); ++k) {
                const size_t n = size_t(ids->GetId(k));
                if (pass == 1) {
                    if (at[n] == 1)
                        nearest[n] = std::min(nearest[n], std::abs(dot(middle[n], x)) / std::sqrt(dot(middle[n], middle[n])));
                    continue;
                }
                at[n] = at[n] == -1 || at[n] == kind ? kind : -2;
                turning[n] = turning[n] && turns[size_t(c)];
                const double sign = dot(middle[n], x) < 0 ? -1 : 1;
                for (size_t d : {size_t(0), size_t(1), size_t(2)})
                    middle[n][d] += sign * x[d];
            }
        }
    // Beside a published beam solved with stresses of each element's own (2026-12-29): up to 10
    // degrees the stress along the grain is within 0.5 % and the pull across it within a fifth;
    // past 25 the pull across means nothing.
    const double mostTurn = std::cos(10 * 3.14159265358979 / 180);
    vtkIdType turned = 0;
    for (size_t n = 0; n < nodes; ++n) {
        if (at[n] != 1)
            continue;
        if (!(nearest[n] > (turning[n] ? mostTurn : 1 - 1e-12))) {
            at[n] = turning[n] ? -3 : -2;
            turned += turning[n];
            continue;
        }
        const double size = std::sqrt(dot(middle[n], middle[n]));
        for (double &d : middle[n])
            d /= size;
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
            const Vec &x = middle[size_t(p)];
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
    results.provenance << QString("derived by GridForge: %1, %2, %3, from STRESS and the way the grain runs").arg(kAlongGrainName, kAcrossGrainName, kShearGrainName);
    QStringList notes;
    if (shared)
        notes << QString("where parts that lie different ways, or are of different materials, are joined, CalculiX gives one averaged stress for both: the stresses "
                         "along and across the grain are left out at those nodes. Look just beside them");
    if (turned)
        notes << QString("at %1 of %2 nodes the grain of an element lies more than 10 degrees off the middle one of those that meet there, and CalculiX averages their stresses: those along and across "
                         "the grain are left out there. A finer mesh follows the grain more closely").arg(turned).arg(nodes);
    return notes.join(". ");
}

} // namespace gf::calculix
