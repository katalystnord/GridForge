#include "febio/Results.h"

#include "calculix/InpWriter.h"
#include "core/Stress.h"

#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <functional>

namespace gf::febio {

gf::core::ResultsSeries febioResults(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const Model &model,
                                     const std::vector<PlotState> &states, QString *error)
{
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const size_t nodes = size_t(grid->GetNumberOfPoints());
    gf::core::ResultsSeries out;
    out.sets = mesh.sets;
    for (const PlotState &state : states) {
        if (state.time == 0)
            continue;  // as it was before anything happened
        auto fail = [&](const QString &what) {
            *error = QString("FEBio's plot file has no %1 that fits the mesh at time %2").arg(what).arg(state.time);
            return gf::core::ResultsSeries{};
        };
        auto at = [&](const char *name, int region) -> const std::vector<float> * {
            const auto v = state.values.find(name);
            if (v == state.values.end())
                return nullptr;
            const auto r = v->second.find(region);
            return r == v->second.end() ? nullptr : &r->second;
        };
        const std::vector<float> *moved = at("displacement", 0), *held = at("reaction forces", 0);
        if (!moved || moved->size() != 3 * nodes)
            return fail("displacement");
        if (!held || held->size() != 3 * nodes)
            return fail("reaction");
        std::vector<std::array<double, 6>> stress(nodes);
        std::vector<int> met(nodes, 0);
        for (size_t d = 0; d < model.domains.size(); ++d) {
            const std::vector<float> *of = at("nodal stress", int(d) + 1);
            size_t k = 0;
            for (vtkIdType c : model.domains[d]) {
                vtkIdType n;
                const vtkIdType *pts;
                grid->GetCellPoints(c, n, pts);
                const std::vector<int> &order = *gf::calculix::ccxOrder(grid->GetCellType(c));
                if (!of || of->size() < k + 6 * size_t(n))
                    return fail("stress");
                for (vtkIdType i = 0; i < n; ++i, k += 6) {
                    const size_t p = size_t(pts[order[size_t(i)]]);
                    ++met[p];
                    for (size_t s = 0; s < 6; ++s)  // xx yy zz xy yz zx, as every stress here
                        stress[p][s] += double((*of)[k + s]);
                }
            }
            if (of && of->size() != k)
                return fail("stress");
        }
        vtkNew<vtkUnstructuredGrid> filled;
        filled->CopyStructure(grid);
        filled->GetPointData()->PassData(grid->GetPointData());
        filled->GetCellData()->PassData(grid->GetCellData());
        filled->GetFieldData()->PassData(grid->GetFieldData());
        auto array = [&](const char *name, int width, const std::function<double(size_t, int)> &value) {
            vtkNew<vtkDoubleArray> v;
            v->SetName(name);
            v->SetNumberOfComponents(width);
            v->SetNumberOfTuples(vtkIdType(nodes));
            for (size_t p = 0; p < nodes; ++p)
                for (int d = 0; d < width; ++d)
                    v->SetComponent(vtkIdType(p), d, value(p, d));
            filled->GetPointData()->AddArray(v);
            return v.Get();
        };
        array("DISP", 3, [&](size_t p, int d) { return double((*moved)[3 * p + size_t(d)]); });
        array("FORC", 3, [&](size_t p, int d) { return -double((*held)[3 * p + size_t(d)]); });  // FEBio has what the point pulls with
        gf::core::addDerivedStresses(filled, array("STRESS", 6, [&](size_t p, int s) { return met[p] ? stress[p][size_t(s)] / met[p] : 0.0; }));
        gf::core::TimePoint point{state.time, filled.Get(), {}};
        if (model.swollen > 0 && std::abs(state.time - model.swollen) < 1e-5)
            point.name = "swollen, no load yet";
        out.points.push_back(point);
    }
    (void)setup;
    return out;
}

} // namespace gf::febio
