#include "mesh/ResultsSizes.h"

#include "core/Hdf5.h"

#include <QFileInfo>

#include <vtkCell.h>
#include <vtkCellType.h>
#include <vtkDataArray.h>
#include <vtkDataAssembly.h>
#include <vtkDoubleArray.h>
#include <vtkGenericCell.h>
#include <vtkHDFReader.h>
#include <vtkInformation.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkMath.h>
#include <vtkStaticCellLocator.h>
#include <vtkStaticPointLocator.h>
#include <vtkStreamingDemandDrivenPipeline.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace gf::mesh {

namespace {

// A cell's corner edges, and the middle node of each where it has one (VTK's
// orders); -1 where none.
struct Edge {
    int a, b, middle;
};

std::vector<Edge> edgesOf(int type)
{
    switch (type) {
    case VTK_TETRA:
        return {{0, 1, -1}, {1, 2, -1}, {2, 0, -1}, {0, 3, -1}, {1, 3, -1}, {2, 3, -1}};
    case VTK_QUADRATIC_TETRA:
        return {{0, 1, 4}, {1, 2, 5}, {2, 0, 6}, {0, 3, 7}, {1, 3, 8}, {2, 3, 9}};
    case VTK_HEXAHEDRON:
    case VTK_QUADRATIC_HEXAHEDRON: {
        std::vector<Edge> e = {{0, 1, 8},  {1, 2, 9},  {2, 3, 10}, {3, 0, 11}, {4, 5, 12}, {5, 6, 13},
                               {6, 7, 14}, {7, 4, 15}, {0, 4, 16}, {1, 5, 17}, {2, 6, 18}, {3, 7, 19}};
        if (type == VTK_HEXAHEDRON)
            for (Edge &x : e)
                x.middle = -1;
        return e;
    }
    case VTK_WEDGE:
    case VTK_QUADRATIC_WEDGE: {
        std::vector<Edge> e = {{0, 1, 6}, {1, 2, 7}, {2, 0, 8}, {3, 4, 9}, {4, 5, 10}, {5, 3, 11},
                               {0, 3, 12}, {1, 4, 13}, {2, 5, 14}};
        if (type == VTK_WEDGE)
            for (Edge &x : e)
                x.middle = -1;
        return e;
    }
    default:
        return {};
    }
}

} // namespace

namespace {

// Each node's size now: the mean length of its element edges (a middle
// node's, its own edge's).
std::vector<double> sizesNow(vtkUnstructuredGrid *mesh)
{
    const vtkIdType n = mesh->GetNumberOfPoints();
    std::vector<double> sum(size_t(n), 0), count(size_t(n), 0);
    for (vtkIdType c = 0; c < mesh->GetNumberOfCells(); ++c) {
        const int type = mesh->GetCellType(c);
        vtkIdType np;
        const vtkIdType *ids;
        mesh->GetCellPoints(c, np, ids);
        for (const Edge &e : edgesOf(type)) {
            if (e.a >= np || e.b >= np)
                continue;
            double x[3], y[3];
            mesh->GetPoint(ids[e.a], x);
            mesh->GetPoint(ids[e.b], y);
            const double length = std::sqrt((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1])
                                            + (x[2] - y[2]) * (x[2] - y[2]));
            for (vtkIdType p : {ids[e.a], ids[e.b]}) {
                sum[size_t(p)] += length;
                count[size_t(p)] += 1;
            }
            if (e.middle >= 0 && e.middle < np) {
                sum[size_t(ids[e.middle])] += length;
                count[size_t(ids[e.middle])] += 1;
            }
        }
    }
    std::vector<double> out(size_t(n), 0);
    for (vtkIdType p = 0; p < n; ++p)
        out[size_t(p)] = count[size_t(p)] > 0 ? sum[size_t(p)] / count[size_t(p)] : 0;
    return out;
}

} // namespace

std::vector<double> wantedSizes(vtkUnstructuredGrid *mesh, const std::vector<double> &error, double target)
{
    const std::vector<double> now = sizesNow(mesh);
    std::vector<double> out(now.size(), 0);
    for (size_t p = 0; p < now.size(); ++p) {
        const double e = p < error.size() ? error[p] : 0;
        const double ratio = e > target ? target / e : 1;
        out[p] = now[p] * std::max(0.25, ratio);
    }
    return out;
}

ErrorSizes errorSizes(const QString &path, double target, double toGeometry, QString *error)
{
    ErrorSizes s;
    const QString name = QFileInfo(path).fileName();
    if (!(target > 0)) {
        *error = QString("a target error of %1 %; it is above 0").arg(target);
        return s;
    }
    if (!QFileInfo(path).isFile()) {
        *error = "cannot read " + path;
        return s;
    }
    const auto hdf5 = gf::core::lockHdf5();  // held until the reader is gone (core/Hdf5.h)
    const gf::core::LeftOpenClosed closing(path);  // what the reader leaves open, once it is gone
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(path.toUtf8().constData());
    reader->UpdateInformation();
    std::vector<double> times;
    vtkInformation *info = reader->GetOutputInformation(0);
    if (info->Has(vtkStreamingDemandDrivenPipeline::TIME_STEPS()))
        for (int k = 0; k < info->Length(vtkStreamingDemandDrivenPipeline::TIME_STEPS()); ++k)
            times.push_back(info->Get(vtkStreamingDemandDrivenPipeline::TIME_STEPS())[k]);
    // Each time point's Model block (/<root>/Model, as core::writeVtkHdf
    // puts it); a file of one point may report no times (VTK 9.5).
    auto model = [&]() -> vtkUnstructuredGrid * {
        auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
        vtkDataAssembly *a = c ? c->GetDataAssembly() : nullptr;
        const int node = a ? a->GetFirstNodeByPath((std::string("/") + a->GetRootNodeName() + "/Model").c_str()) : -1;
        const std::vector<unsigned int> sets = node < 0 ? std::vector<unsigned int>{} : a->GetDataSetIndices(node, false);
        return sets.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(sets[0], 0)) : nullptr;
    };
    std::vector<double> largest;
    double raw = 0;
    if (times.empty())
        times.push_back(0);
    for (size_t k = 0; k < times.size(); ++k) {
        if (info->Has(vtkStreamingDemandDrivenPipeline::TIME_STEPS()))
            reader->UpdateTimeStep(times[k]);
        else
            reader->Update();
        vtkUnstructuredGrid *g = model();
        if (!g) {
            *error = name + ": no Model block (not a GridForge results file)";
            return s;
        }
        vtkDataArray *e = g->GetPointData()->GetArray("ERROR");
        if (!e || e->GetNumberOfComponents() != 1) {
            *error = name + " holds no stress error estimate (ERROR): ask the solve for the output \"stress error\"";
            return s;
        }
        // ccx's estimate is relative to the stress where it is: where that
        // passes through nought it stays near 30 % however fine the mesh.
        // Weighed by the node's von Mises stress over the part's largest,
        // it is the error relative to the part's highest stress.
        vtkDataArray *vm = g->GetPointData()->GetArray("von Mises stress (derived)");
        if (!vm || vm->GetNumberOfTuples() != e->GetNumberOfTuples()) {
            *error = name + " holds no von Mises stress to weigh its error by: ask the solve for the output "
                            "\"stress\" too";
            return s;
        }
        double peak = 0;
        for (vtkIdType p = 0; p < vm->GetNumberOfTuples(); ++p)
            peak = std::max(peak, vm->GetTuple1(p));
        if (!s.grid) {
            s.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
            s.grid->DeepCopy(g);
            largest.assign(size_t(g->GetNumberOfPoints()), 0);
        }
        for (vtkIdType p = 0; p < e->GetNumberOfTuples() && size_t(p) < largest.size(); ++p) {
            raw = std::max(raw, e->GetTuple1(p));
            if (peak > 0)
                largest[size_t(p)] = std::max(largest[size_t(p)], e->GetTuple1(p) * vm->GetTuple1(p) / peak);
        }
    }
    // Linear tetrahedra: ccx's C3D4 has one integration point, so no
    // spread to estimate from (errorestimator.f): 0 everywhere, which is
    // not a mesh fine enough.
    if (raw == 0)
        for (vtkIdType c = 0; c < s.grid->GetNumberOfCells(); ++c)
            if (s.grid->GetCellType(c) == VTK_TETRA) {
                *error = name + ": ccx estimates no stress error for linear tetrahedra (one integration point each) "
                                "and says 0 everywhere; solve with quadratic elements (order 2) to size from it";
                s.grid = nullptr;
                return s;
            }
    // To the geometry's millimetres.
    vtkPoints *pts = s.grid->GetPoints();
    for (vtkIdType p = 0; p < pts->GetNumberOfPoints(); ++p) {
        double x[3];
        pts->GetPoint(p, x);
        pts->SetPoint(p, x[0] * toGeometry, x[1] * toGeometry, x[2] * toGeometry);
    }
    const std::vector<double> sizes = wantedSizes(s.grid, largest, target);
    vtkNew<vtkDoubleArray> wanted;
    wanted->SetName("size wanted");
    for (double h : sizes)
        wanted->InsertNextValue(h);
    s.grid->GetPointData()->AddArray(wanted);
    vtkNew<vtkDoubleArray> nowArray;  // how far outside a node's size still holds (sizeAt)
    nowArray->SetName("size now");
    for (double h : sizesNow(s.grid))
        nowArray->InsertNextValue(h);
    s.grid->GetPointData()->AddArray(nowArray);
    s.nodes = int(s.grid->GetNumberOfPoints());
    s.smallestSize = sizes.empty() ? 0 : *std::min_element(sizes.begin(), sizes.end());
    for (double e : largest) {
        s.largestError = std::max(s.largestError, e);
        s.over += e > target ? 1 : 0;
    }
    s.cells = vtkSmartPointer<vtkStaticCellLocator>::New();
    s.cells->SetDataSet(s.grid);
    s.cells->BuildLocator();
    s.points = vtkSmartPointer<vtkStaticPointLocator>::New();
    s.points->SetDataSet(s.grid);
    s.points->BuildLocator();
    return s;
}

double sizeAt(const ErrorSizes &sizes, const std::array<double, 3> &p)
{
    vtkDataArray *wanted = sizes.grid->GetPointData()->GetArray("size wanted");
    double x[3] = {p[0], p[1], p[2]}, pcoords[3], weights[27];
    thread_local vtkNew<vtkGenericCell> cell;  // one a thread, not one a call
    const vtkIdType c = sizes.cells->FindCell(x, 1e-12, cell, pcoords, weights);
    if (c >= 0) {
        double h = 0, least = INFINITY, most = 0;
        for (vtkIdType k = 0; k < cell->GetNumberOfPoints(); ++k) {
            const double at = wanted->GetTuple1(cell->GetPointId(k));
            h += weights[k] * at;
            least = std::min(least, at);
            most = std::max(most, at);
        }
        // A quadratic element's weights go below 0: held to what its nodes
        // ask, or a size far under every one of them, even below 0, came
        // out between them (review 2026-12-23).
        return std::clamp(h, least, most);
    }
    // Outside: the nearest node's, as far from it as its size now; beyond,
    // nothing asked.
    const vtkIdType nearest = sizes.points->FindClosestPoint(x);
    if (nearest < 0)
        return INFINITY;
    double at[3];
    sizes.grid->GetPoint(nearest, at);
    const double reach = sizes.grid->GetPointData()->GetArray("size now")->GetTuple1(nearest);
    if (vtkMath::Distance2BetweenPoints(x, at) > reach * reach)
        return INFINITY;
    return wanted->GetTuple1(nearest);
}

} // namespace gf::mesh
