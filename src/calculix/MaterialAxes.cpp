#include "calculix/MaterialAxes.h"

#include "calculix/InpWriter.h"

#include "core/Mapped.h"
#include "core/Orientation.h"

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkIdList.h>
#include <vtkNew.h>
#include <vtkPointData.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace gf::calculix {

const char *const kMaterialStressName = "STRESS in the material's axes (derived)";

void addMappedValues(gf::core::ResultsSeries &results, const gf::core::ResultsSeries &mesh)
{
    if (results.points.empty() || mesh.points.empty())
        return;
    vtkCellData *from = mesh.points.front().grid->GetCellData();
    vtkDataArray *own = from->GetArray("element id"), *there = results.points.front().grid->GetCellData()->GetArray("element id");
    const vtkIdType cells = results.points.front().grid->GetNumberOfCells();
    std::map<long long, vtkIdType> at;
    for (const char *name : {gf::core::kMappedX, gf::core::kMappedY, gf::core::kMappedDensity}) {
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

QString addMaterialStress(gf::core::ResultsSeries &results, const gf::core::Setup &setup)
{
    using Vec = std::array<double, 3>;
    const bool asked = std::any_of(setup.steps.begin(), setup.steps.end(), [](const gf::core::AnalysisStep &s) { return s.output.contains(gf::core::kStressInMaterialAxes); });
    if ((!asked && !gf::core::hasLimits(setup)) || results.points.empty())
        return {};
    vtkUnstructuredGrid *mesh = results.points.front().grid;
    vtkDataArray *mappedX = mesh->GetCellData()->GetArray(gf::core::kMappedX), *mappedY = mesh->GetCellData()->GetArray(gf::core::kMappedY);
    // How each element's material is turned: as its part's, or its own from a file.
    std::vector<const gf::core::Orientation *> part(size_t(mesh->GetNumberOfCells()), nullptr);
    std::vector<bool> own(part.size(), false);
    std::map<QString, gf::core::Orientation> turned;
    for (const auto &[group, material] : setup.assign) {
        const gf::core::Orientation &o = turned[group] = setup.orientationOf(group);
        const auto from = setup.mapped.find(group);
        const bool byFile = mappedX && mappedY && from != setup.mapped.end() && !(from->second.x.isEmpty() && from->second.y.isEmpty());
        for (const gf::core::NamedSet &s : results.sets)
            if (!s.nodes && (s.name == group || s.name == inpName(group)))
                for (vtkIdType c : s.members)
                    part[size_t(c)] = &o, own[size_t(c)] = byFile;
    }
    // At a node, the middle one of its elements' X and of their Y, lines both, with no front and back;
    // and how far off it the farthest is.
    const size_t nodes = size_t(mesh->GetNumberOfPoints());
    struct AtNode {
        Vec x{}, y{};
        double nearest = 1;
        bool none = false, byFile = true;
    };
    std::vector<AtNode> at(nodes);
    vtkNew<vtkIdList> ids;
    auto dot = [](const Vec &a, const Vec &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    auto off = [&](const Vec &middle, const Vec &v) { return std::abs(dot(middle, v)) / std::sqrt(dot(middle, middle)); };
    for (int pass : {0, 1})
        for (vtkIdType c = 0; c < mesh->GetNumberOfCells(); ++c) {
            mesh->GetCellPoints(c, ids);
            for (vtkIdType k = 0; k < ids->GetNumberOfIds(); ++k) {
                AtNode &n = at[size_t(ids->GetId(k))];
                Vec x{}, y{}, p{};
                if (own[size_t(c)]) {
                    mappedX->GetTuple(c, x.data()), mappedY->GetTuple(c, y.data());
                } else if (const auto *o = part[size_t(c)]) {
                    mesh->GetPoint(ids->GetId(k), p.data());
                    if (const auto axes = gf::core::orientationAxes(*o, p))
                        x = (*axes)[0], y = (*axes)[1];
                }
                if (!(dot(x, x) > 0.5) || !(dot(y, y) > 0.5)) {
                    n.none = true;  // of no material, or on the line its Y points out from
                    continue;
                }
                if (pass == 1) {
                    n.nearest = std::min({n.nearest, off(n.x, x), off(n.y, y)});
                    continue;
                }
                n.byFile = n.byFile && own[size_t(c)];
                for (auto [sum, v] : {std::pair{&n.x, &x}, std::pair{&n.y, &y}}) {
                    const double sign = dot(*sum, *v) < 0 ? -1 : 1;
                    for (size_t d : {size_t(0), size_t(1), size_t(2)})
                        (*sum)[d] += sign * (*v)[d];
                }
            }
        }
    // Beside a published beam solved with stresses of each element's own (2026-12-29): up to 10 degrees the
    // largest of them is within 0.5 % and the small ones within a fifth; past 25 those mean nothing.
    const double mostTurn = std::cos(10 * 3.14159265358979 / 180);
    std::vector<std::optional<std::array<Vec, 3>>> axes(nodes);
    vtkIdType turning = 0;
    bool shared = false;
    for (size_t k = 0; k < nodes; ++k) {
        AtNode &n = at[k];
        if (n.none || !(dot(n.x, n.x) > 0))
            continue;
        if (!(n.nearest > (n.byFile ? mostTurn : 1 - 1e-9))) {
            (n.byFile ? turning += 1 : shared = true);
            continue;
        }
        if (n.byFile)  // a line has no front: the one way of the two whose largest part is above 0
            for (Vec *v : {&n.x, &n.y})
                if (*std::max_element(v->begin(), v->end(), [](double a, double b) { return std::abs(a) < std::abs(b) - 1e-9; }) < 0)
                    for (double &d : *v)
                        d = -d;
        axes[k] = gf::core::orientationAxes({n.x, n.y, {}}, {});
    }
    bool added = false;
    for (gf::core::TimePoint &t : results.points) {
        vtkPointData *pd = t.grid->GetPointData();
        vtkDataArray *stress = pd->GetArray("STRESS");
        if (!stress || stress->GetNumberOfComponents() != 6 || pd->GetArray("STRESSI"))
            continue;
        vtkNew<vtkDoubleArray> out;
        out->SetName(kMaterialStressName);
        out->SetNumberOfComponents(6);
        const char *const names[6] = {"XX", "YY", "ZZ", "XY", "YZ", "XZ"};
        for (int k = 0; k < 6; ++k)
            out->SetComponentName(k, names[k]);
        out->SetNumberOfTuples(stress->GetNumberOfTuples());
        out->Fill(NAN);
        for (vtkIdType p = 0; p < stress->GetNumberOfTuples(); ++p) {
            if (!axes[size_t(p)])
                continue;
            const auto &a = *axes[size_t(p)];
            double s[6];
            stress->GetTuple(p, s);
            auto along = [&](size_t i, size_t j) {
                const Vec pull{s[0] * a[j][0] + s[3] * a[j][1] + s[5] * a[j][2], s[3] * a[j][0] + s[1] * a[j][1] + s[4] * a[j][2], s[5] * a[j][0] + s[4] * a[j][1] + s[2] * a[j][2]};
                return dot(a[i], pull);
            };
            const double turnedTo[6] = {along(0, 0), along(1, 1), along(2, 2), along(0, 1), along(1, 2), along(0, 2)};
            out->SetTuple(p, turnedTo);
        }
        pd->AddArray(out);
        added = true;
    }
    if (!added)
        return {};
    results.provenance << QString("derived by GridForge: %1, from STRESS and how the material is turned").arg(kMaterialStressName);
    QStringList notes;
    if (shared)
        notes << QString("where parts whose materials are turned differently are joined, CalculiX gives one averaged stress for both: the stress in the material's axes is left out at those nodes. Look just beside them");
    if (turning)
        notes << QString("at %1 of %2 nodes the axes of the elements that meet there lie more than 10 degrees apart from their middle, and CalculiX averages their stresses: the stress in the material's "
                         "axes is left out there. A finer mesh follows them more closely").arg(turning).arg(nodes);
    return notes.join(". ");
}

} // namespace gf::calculix
