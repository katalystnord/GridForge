// Element sizes from a solve's stress error (mesh/ResultsSizes): ccx's
// estimate (*EL FILE ERR, the ERROR block's "STR(%)") at each node, and a
// size wanted there so that the next mesh brings it under a target. Held
// to tetrahedra made by hand, whose answers are worked out by hand.

#include "core/ResultsSeries.h"
#include "mesh/Mesher.h"
#include "mesh/ResultsSizes.h"

#include <QTemporaryDir>

#include <vtkCellType.h>
#include <vtkDoubleArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <utility>
#include <vector>

using namespace gf::mesh;

namespace {

int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *name, std::function<void()> f) { cases().emplace_back(name, std::move(f)); }
};
#define CASE(name)                                  \
    void name();                                    \
    Register name##_registered(#name, name);        \
    void name()

bool near(double a, double b) { return std::abs(a - b) <= 1e-12 * std::max(1.0, std::abs(b)); }

// The tetrahedron with corners at the origin and 2 along each axis: its
// three edges from the origin are 2 long, the other three 2 sqrt 2.
vtkSmartPointer<vtkUnstructuredGrid> tetrahedron(bool quadratic)
{
    auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
    vtkNew<vtkPoints> p;
    const double c[4][3] = {{0, 0, 0}, {2, 0, 0}, {0, 2, 0}, {0, 0, 2}};
    for (const auto &x : c)
        p->InsertNextPoint(x);
    if (quadratic) {
        // VTK's order of the middles: 01, 12, 20, 03, 13, 23.
        const int e[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};
        for (const auto &k : e)
            p->InsertNextPoint((c[k[0]][0] + c[k[1]][0]) / 2, (c[k[0]][1] + c[k[1]][1]) / 2,
                               (c[k[0]][2] + c[k[1]][2]) / 2);
    }
    g->SetPoints(p);
    vtkIdType ids[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    g->InsertNextCell(quadratic ? VTK_QUADRATIC_TETRA : VTK_TETRA, quadratic ? 10 : 4, ids);
    return g;
}

} // namespace

// A node's size now is the mean of its edges: the origin's three are 2
// long; corner 1's are 2, 2 sqrt 2 and 2 sqrt 2. The size wanted is that
// times target / error: ccx's estimate falls as h (below), so an error
// four times the target asks a quarter of the size. No
// larger than now (a mesh is not made coarser by it), and no smaller than
// a quarter of now in one pass (a sharp re-entrant corner's error never
// falls, and would ask for nothing).
CASE(a_nodes_size_shrinks_with_its_error_over_the_target)
{
    const auto g = tetrahedron(false);
    const double corner1 = (2 + 4 * std::sqrt(2.0)) / 3;
    const std::vector<double> sizes = wantedSizes(g, {20, 10, 5, 1}, 5);
    CHECK(sizes.size() == 4);
    if (sizes.size() != 4)
        return;
    CHECK(near(sizes[0], 2 * 0.25));        // 20 % against 5: a quarter
    CHECK(near(sizes[1], corner1 * 0.5));   // 10 %: a half
    CHECK(near(sizes[2], corner1));         // at the target: as it is
    CHECK(near(sizes[3], corner1));         // under it: as it is, not larger
    // Far over the target: a quarter, no less, in one pass.
    CHECK(near(wantedSizes(g, {500, 0, 0, 0}, 5)[0], 0.5));
    // No error at all anywhere: every size as it is.
    CHECK(near(wantedSizes(g, {0, 0, 0, 0}, 5)[0], 2));
}

// ccx's estimate is the spread of the worst principal stress over one
// element's integration points, relative to it (ccx 2.23,
// errorestimator.f; C3D10: 30 times that): for a smooth field it falls as
// h whatever the elements' order, so quadratic elements ask as linear
// ones do (measured 2026-12-10 on boxhole: halving h halved the median).
// A middle node's size now is its edge's length (the middle of 0-1: 2).
CASE(quadratic_elements_ask_as_linear_ones_for_the_same_error)
{
    const auto g = tetrahedron(true);
    std::vector<double> error(10, 0);
    error[0] = 20;
    error[4] = 10;  // the middle of 0-1
    const std::vector<double> sizes = wantedSizes(g, error, 5);
    CHECK(sizes.size() == 10);
    if (sizes.size() != 10)
        return;
    CHECK(near(sizes[0], 2 * 0.25));
    CHECK(near(sizes[4], 2 * 0.5));
    CHECK(near(sizes[8], 2 * std::sqrt(2.0)));  // the middle of 1-3, as it is
}

// ccx's error and GridForge's von Mises stress on a grid, as the adapter
// writes them.
void withResults(vtkUnstructuredGrid *g, const std::vector<double> &error, const std::vector<double> &vonMises)
{
    vtkNew<vtkDoubleArray> err;
    err->SetName("ERROR");
    err->SetComponentName(0, "STR(%)");
    vtkNew<vtkDoubleArray> vm;
    vm->SetName("von Mises stress (derived)");
    for (size_t i = 0; i < error.size(); ++i) {
        err->InsertNextValue(error[i]);
        vm->InsertNextValue(vonMises[i]);
    }
    g->GetPointData()->AddArray(err);
    g->GetPointData()->AddArray(vm);
}

// From a results file as GridForge writes it (core::writeVtkHdf, the
// mesh in the study's lengths, given to the mesher in millimetres:
// toGeometry 1000 for metres). ccx's estimate is relative to the stress
// where it is, so where that stress passes through nought it stays near
// 30 % however fine the mesh (measured 2026-12-10 on boxhole: pass after
// pass, the hole's crown asked a quarter again). The error used is that
// times the node's von Mises stress over the part's largest at that time:
// the error relative to the part's highest stress. The largest over the
// file's time points. Between nodes, the sizes are interpolated as the
// element does; outside the mesh (a curved face met a little differently),
// the nearest node's.
CASE(sizes_are_read_from_a_results_file_and_found_anywhere_in_the_part)
{
    QTemporaryDir dir;
    gf::core::ResultsSeries series;
    // At time 1, 20 % at node 0 where the stress is the part's highest;
    // at time 2, 20 % at node 1, where it is half the highest: 10 %.
    const std::vector<std::vector<double>> errors = {{20, 0, 0, 0}, {0, 20, 0, 0}};
    const std::vector<std::vector<double>> stresses = {{100, 100, 100, 100}, {200, 100, 200, 200}};
    for (size_t t = 0; t < 2; ++t) {
        auto g = tetrahedron(true);
        // In metres: the tetrahedron 2 mm along each axis.
        vtkNew<vtkPoints> metres;
        for (vtkIdType i = 0; i < g->GetNumberOfPoints(); ++i) {
            const double *x = g->GetPoint(i);
            metres->InsertNextPoint(x[0] / 1000, x[1] / 1000, x[2] / 1000);
        }
        g->SetPoints(metres);
        std::vector<double> e = errors[t], vm = stresses[t];
        e.resize(10, 0);
        vm.resize(10, stresses[t][2]);
        withResults(g, e, vm);
        series.points.push_back({double(t + 1), g, {}});
    }
    const QString path = dir.filePath("results.vtkhdf");
    QString error;
    CHECK(gf::core::writeVtkHdf(series, path, &error));
    const ErrorSizes s = errorSizes(path, 5, 1000, &error);
    CHECK(error.isEmpty());
    // Node 1's corner edges are 2, 2 sqrt 2, 2 sqrt 2; its middle edges
    // (as a quadratic tetrahedron's corner, only the corner edges count).
    const double corner1 = (2 + 4 * std::sqrt(2.0)) / 3;
    CHECK(s.nodes == 10 && s.over == 2);
    CHECK(near(s.largestError, 20));
    CHECK(near(s.smallestSize, 0.5));
    // At the nodes, in millimetres.
    // (Found in a quadratic element by VTK's Newton iteration, good to
    // about 1e-4 of the size: ample for a mesh.)
    auto close = [](double a, double b) { return std::abs(a - b) <= 1e-3 * b; };
    CHECK(close(sizeAt(s, {0, 0, 0}), 0.5));
    CHECK(close(sizeAt(s, {2, 0, 0}), corner1 * 0.5));
    CHECK(close(sizeAt(s, {0, 2, 0}), corner1));
    // Outside, the nearest node's, within that node's size now (its mean
    // edge: 2 at node 0), where a curved face is met a little differently
    // by the next mesh; beyond it, no size asked (infinite), so that the
    // empty space around a part is not refined (2026-12-11: a plate's
    // hole had its size carried through the whole of Netgen's size tree,
    // asked 7 million times and no mesh in ten minutes).
    CHECK(near(sizeAt(s, {-1, -1, -1}), 0.5));  // 1.73 from node 0
    CHECK(std::isinf(sizeAt(s, {-2, -2, -2})));  // 3.46 from it
    CHECK(std::isinf(sizeAt(s, {0, 0, -40})));
    // Inside, between the sizes at the nodes.
    const double inside = sizeAt(s, {0.3, 0.3, 0.3});
    CHECK(inside > 0.5 && inside < 2 * std::sqrt(2.0));
    // Fine at the middle nodes and coarse at the corners: a quadratic
    // element's own weights gave -0.67 at the middle of a side, a size no
    // mesher can make (review 2026-12-23).
    vtkDataArray *wanted = s.grid->GetPointData()->GetArray("size wanted");
    std::vector<double> kept;
    for (vtkIdType p = 0; p < 10; ++p) {
        kept.push_back(wanted->GetTuple1(p));
        wanted->SetTuple1(p, p < 4 ? 4 : 0.5);
    }
    const double middle = sizeAt(s, {2.0 / 3, 2.0 / 3, 0.001});
    CHECK(middle >= 0.5 && middle <= 4);
    for (vtkIdType p = 0; p < 10; ++p)
        wanted->SetTuple1(p, kept[size_t(p)]);

    // A file without the estimate is refused, saying how to get one; and
    // without the stress it is weighted by.
    gf::core::ResultsSeries plain;
    plain.points.push_back({1, tetrahedron(true), {}});
    const QString none = dir.filePath("plain.vtkhdf");
    CHECK(gf::core::writeVtkHdf(plain, none, &error));
    CHECK(errorSizes(none, 5, 1, &error).nodes == 0);
    CHECK(error == "plain.vtkhdf holds no stress error estimate (ERROR): ask the solve for the output \"stress "
                   "error\"");
    gf::core::ResultsSeries unstressed;
    unstressed.points.push_back({1, tetrahedron(true), {}});
    vtkNew<vtkDoubleArray> err;
    err->SetName("ERROR");
    for (int i = 0; i < 10; ++i)
        err->InsertNextValue(1);
    unstressed.points.front().grid->GetPointData()->AddArray(err);
    const QString noStress = dir.filePath("nostress.vtkhdf");
    CHECK(gf::core::writeVtkHdf(unstressed, noStress, &error));
    CHECK(errorSizes(noStress, 5, 1, &error).nodes == 0);
    CHECK(error == "nostress.vtkhdf holds no von Mises stress to weigh its error by: ask the solve for the output "
                   "\"stress\" too");
    // Linear tetrahedra: ccx estimates nothing for them (C3D4 has one
    // integration point; errorestimator.f), and says 0 at every node. Not
    // taken for a mesh fine enough.
    gf::core::ResultsSeries linear;
    linear.points.push_back({1, tetrahedron(false), {}});
    withResults(linear.points.front().grid, {0, 0, 0, 0}, {1, 1, 1, 1});
    const QString c3d4 = dir.filePath("linear.vtkhdf");
    CHECK(gf::core::writeVtkHdf(linear, c3d4, &error));
    CHECK(errorSizes(c3d4, 5, 1, &error).nodes == 0);
    CHECK(error == "linear.vtkhdf: ccx estimates no stress error for linear tetrahedra (one integration point "
                   "each) and says 0 everywhere; solve with quadratic elements (order 2) to size from it");
    // Nor is a target that is no percentage above 0.
    CHECK(errorSizes(path, 0, 1, &error).nodes == 0);
    CHECK(error == "a target error of 0 %; it is above 0");
}

// A mesh made to a solve's error (Recipe::sizeFrom): the box at 5, its
// nodes given an error of 20 % in the corner x, y, z < 4 and none
// elsewhere, remeshed against 5 %: elements there a quarter of the size
// (linear: 20 against 5), the far end as it was. The sizes are the
// recipe's, so finer divides them too; and the provenance says where they
// came from, the error and the target.
CASE(a_mesh_is_made_finer_where_a_solve_said_its_error_was_large)
{
    QString error;
    const QString box = QString(GF_FIXTURES) + "/step/box.step";
    gf::core::ResultsSeries first = meshStep(box, Recipe{5, 1}, &error);
    CHECK(error.isEmpty() && !first.points.empty());
    if (first.points.empty())
        return;
    vtkUnstructuredGrid *g = first.points.front().grid;
    std::vector<double> e, vm(size_t(g->GetNumberOfPoints()), 1);
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const double *x = g->GetPoint(p);
        e.push_back(x[0] < 4 && x[1] < 4 && x[2] < 4 ? 20 : 0);
    }
    withResults(g, e, vm);
    QTemporaryDir dir;
    const QString results = dir.filePath("results.vtkhdf");
    CHECK(gf::core::writeVtkHdf(first, results, &error));
    Recipe again{5, 1};
    again.sizeFrom = results;
    again.targetError = 5;
    const gf::core::ResultsSeries second = meshStep(box, again, &error);
    CHECK(error.isEmpty() && !second.points.empty());
    if (second.points.empty())
        return;
    // Each tetrahedron's mean edge, by where its centre is.
    auto meanEdge = [](vtkUnstructuredGrid *m, bool corner) {
        double sum = 0;
        int n = 0;
        for (vtkIdType c = 0; c < m->GetNumberOfCells(); ++c) {
            vtkIdType np;
            const vtkIdType *ids;
            m->GetCellPoints(c, np, ids);
            double x[4][3], mid[3] = {0, 0, 0}, edges = 0;
            for (int a = 0; a < 4; ++a) {
                m->GetPoint(ids[a], x[a]);  // copied: GetPoint(id) alone shares one buffer
                for (int d = 0; d < 3; ++d)
                    mid[d] += x[a][d] / 4;
            }
            for (int a = 0; a < 4; ++a)
                for (int b = a + 1; b < 4; ++b)
                    edges += std::sqrt((x[a][0] - x[b][0]) * (x[a][0] - x[b][0]) + (x[a][1] - x[b][1]) * (x[a][1] - x[b][1])
                                       + (x[a][2] - x[b][2]) * (x[a][2] - x[b][2])) / 6;
            const bool inCorner = mid[0] < 3 && mid[1] < 3 && mid[2] < 3, atFarEnd = mid[2] > 25;
            if (corner ? inCorner : atFarEnd) {
                sum += edges;
                ++n;
            }
        }
        return n ? sum / n : 0.0;
    };
    vtkUnstructuredGrid *h = second.points.front().grid;
    const double cornerBefore = meanEdge(g, true), cornerAfter = meanEdge(h, true);
    const double farBefore = meanEdge(g, false), farAfter = meanEdge(h, false);
    std::printf("  (mean edge in the corner %.3f, then %.3f; at the far end %.3f, then %.3f)\n", cornerBefore,
                cornerAfter, farBefore, farAfter);
    CHECK(cornerAfter < 0.4 * cornerBefore);
    CHECK(std::abs(farAfter - farBefore) < 0.15 * farBefore);
    bool said = false;
    for (const QString &line : second.provenance)
        said = said || (line.startsWith("sizes from results: results.vtkhdf (sha256 ")
                        && line.contains("stress error relative to the part's highest stress (ccx's estimate times "
                                         "von Mises stress over its largest, derived by GridForge) at most 20 %, "
                                         "over the target of 5 % at"));
    CHECK(said);
    // Finer divides them, as every size of the recipe.
    again.finer = 2;
    const gf::core::ResultsSeries halved = meshStep(box, again, &error);
    CHECK(error.isEmpty() && !halved.points.empty());
    if (!halved.points.empty())
        CHECK(meanEdge(halved.points.front().grid, true) < 0.7 * cornerAfter);
    // Without a target, the step is refused, as is a file with no error.
    again.targetError = 0;
    CHECK(meshStep(box, again, &error).points.empty());
    CHECK(error == "sizes from results.vtkhdf: a target error of 0 %; it is above 0");
}

int main()
{
    for (const auto &[name, run] : cases()) {
        const int before = failures;
        run();
        if (failures != before)
            std::printf("FAIL %s\n", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
