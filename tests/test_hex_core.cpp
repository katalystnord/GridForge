// A core of cubes for a finite-volume solver (Recipe::hexCore in
// src/mesh/Mesher.h): the cubes of a grid inside the solid, a cube
// clear of its surface, the shell around them filled with tetrahedra
// meeting each cube's square in two triangles.
//
// By hand, the 10 x 20 x 30 mm box at 2.5 mm: the grid's nodes a cube
// (2.5 mm) clear of the surface are those not on it, so the cubes are
// those not touching it: (4 - 2) x (8 - 2) x (12 - 2) = 120, each 15.625 mm3; with
// the shell they fill 6000 mm3, and each face of the box is its patch.

#include "calculix/InpWriter.h"
#include "core/PolyMesh.h"
#include "mesh/Boundary.h"
#include "mesh/Dual.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"

#include <vtkCellType.h>
#include <vtkUnstructuredGrid.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <vector>

using gf::core::ResultsSeries;
using namespace gf::mesh;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif

namespace {

int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                                  \
    void name();                                    \
    static Register reg_##name(#name, name);        \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

ResultsSeries withCore(const char *step, double size, double core, QString *error)
{
    Recipe r{size, 1};
    r.hexCore = core;
    return meshStep(QString(GF_FIXTURES) + "/step/" + step, r, error);
}

} // namespace

CASE(the_boxs_core_is_the_cubes_not_touching_its_surface)
{
    QString error;
    const ResultsSeries m = withCore("box.step", 2.5, 2.5, &error);
    CHECK(error.isEmpty() && !m.points.empty());
    if (m.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    vtkUnstructuredGrid *g = m.points.front().grid;
    int cubes = 0, tets = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        if (g->GetCellType(c) == VTK_HEXAHEDRON) {
            ++cubes;
            double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
            vtkIdType n;
            const vtkIdType *p;
            g->GetCellPoints(c, n, p);
            for (vtkIdType k = 0; k < n; ++k)
                for (int d = 0; d < 3; ++d) {
                    lo[d] = std::min(lo[d], g->GetPoint(p[k])[d]);
                    hi[d] = std::max(hi[d], g->GetPoint(p[k])[d]);
                }
            // A cube of 2.5, at least a cube in from every face.
            for (int d = 0; d < 3; ++d)
                CHECK(std::abs(hi[d] - lo[d] - 2.5) < 1e-12 && lo[d] >= 2.5 - 1e-12);
            CHECK(hi[0] <= 10 - 2.5 + 1e-12 && hi[1] <= 20 - 2.5 + 1e-12 && hi[2] <= 30 - 2.5 + 1e-12);
        } else {
            CHECK(g->GetCellType(c) == VTK_TETRA);
            ++tets;
        }
    }
    CHECK(cubes == 120 && tets > 0);
    // Nothing turned over, cubes or tetrahedra.
    const Quality q = measure(g);
    CHECK(q.solverReady() && q.notMeasured == 0);
    std::printf("  (box: %d cubes, %d tetrahedra)\n", cubes, tets);
}

CASE(the_shell_meets_each_cubes_square_in_two_triangles_and_all_fill_the_box)
{
    QString error;
    const ResultsSeries m = withCore("box.step", 2.5, 2.5, &error);
    if (m.points.empty())
        return;
    // Every square of the core's outside given as two triangles, each a
    // tetrahedron's face: nothing is left of the core as an outside face.
    QString unsettled;
    const OutsideFaces outside = outsideFaces(m, &unsettled);
    CHECK(unsettled.isEmpty());
    for (const OutsideFace &f : outside.faces)
        CHECK(f.corners.size() == 3);
    // As a finite-volume mesh: closed cells, filling the box exactly, each
    // face of it its patch.
    const gf::core::PolyMesh poly = cellsAsPolyMesh(m, &error);
    CHECK(error.isEmpty());
    const PolyQuality q = measure(poly);
    CHECK(q.sound() && std::abs(q.volume - 6000) < 1e-9 * 6000 && poly.patches.size() == 6);
    const double areas[6] = {600, 600, 300, 300, 200, 200};
    for (size_t p = 0; p < poly.patches.size() && p < 6; ++p)
        CHECK(std::abs(q.patchArea[p] - areas[p]) < 1e-9 * areas[p]);
    std::printf("  (box: non-orthogonality %.1f at most, %.1f on average)\n", q.maxNonOrthogonality,
                q.averageNonOrthogonality);
}

CASE(a_core_inside_a_curved_part_stays_clear_of_it)
{
    // The dogbone (150 x 20 x 4 mm, R30 transitions) at 1 mm: cubes only
    // where they are a cube clear of every face, the rest a shell;
    // sound as a finite-volume mesh, and the same volume as the tetrahedra
    // alone fill (the shell's surface is Netgen's, as theirs is).
    QString error;
    const ResultsSeries m = withCore("dogbone.step", 1, 1, &error);
    CHECK(error.isEmpty() && !m.points.empty());
    if (m.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    vtkUnstructuredGrid *g = m.points.front().grid;
    int cubes = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        cubes += g->GetCellType(c) == VTK_HEXAHEDRON ? 1 : 0;
    CHECK(cubes > 0);
    const PolyQuality q = measure(cellsAsPolyMesh(m, &error));
    CHECK(error.isEmpty() && q.sound());
    const ResultsSeries tets = meshStep(QString(GF_FIXTURES) + "/step/dogbone.step", Recipe{1, 1}, &error);
    const PolyQuality alone = measure(cellsAsPolyMesh(tets, &error));
    CHECK(std::abs(q.volume - alone.volume) < 1e-3 * alone.volume);
    // A cube clear of the surface keeps the shell's cells nearly as square
    // to their neighbours as the tetrahedra alone (60 against 48 at worst,
    // measured): under 70, where a finite-volume solver starts to warn.
    CHECK(q.maxNonOrthogonality < 70);
    std::printf("  (dogbone: %d cubes of %lld cells; volume %.4f, the tetrahedra alone %.4f; non-orthogonality %.1f "
                "at most)\n",
                cubes, (long long)g->GetNumberOfCells(), q.volume, alone.volume, q.maxNonOrthogonality);
    std::printf("  (the tetrahedra alone: non-orthogonality %.1f at most, %.1f on average; with the core %.1f on average)\n",
                alone.maxNonOrthogonality, alone.averageNonOrthogonality, q.averageNonOrthogonality);
}

CASE(a_core_is_not_written_into_a_calculix_deck)
{
    // Its cubes and tetrahedra meet face to face only as polyhedra do:
    // CalculiX would take them as unconnected, so the deck is refused.
    QString error;
    const ResultsSeries m = withCore("box.step", 2.5, 2.5, &error);
    CHECK(gf::calculix::meshInp(m, &error).isEmpty());
    CHECK(error.startsWith("a cube's face is met by two triangles"));
}

CASE(a_core_is_refused_where_it_cannot_be_made)
{
    QString error;
    Recipe r{5, 2};
    r.hexCore = 5;
    CHECK(meshStep(QString(GF_FIXTURES) + "/step/box.step", r, &error).points.empty()
          && error == "the recipe's core of cubes is 5 at order 2; a core is of cubes above 0, at order 1");
    CHECK(withCore("twoboxes.step", 2.5, 2.5, &error).points.empty()
          && error == "a core of cubes is made in one solid; twoboxes.step has 2");
    // Cubes larger than the part: none fits.
    CHECK(withCore("plate.step", 1, 5, &error).points.empty()
          && error == "no cube of 5 fits a cube clear of the surface (plate.step)");
}

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
