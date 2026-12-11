// A core of cubes for a finite-volume solver (Recipe::hexCore in
// src/mesh/Mesher.h): the cubes of a grid inside the solid, a cube
// clear of its surface, the shell around them filled with tetrahedra
// meeting each cube's square in two triangles.
//
// By hand, the 10 x 20 x 30 mm box at 2.5 mm: the grid's nodes a cube
// (2.5 mm) clear of the surface are those not on it, so the cubes are
// those not touching it: (4 - 2) x (8 - 2) x (12 - 2) = 120, each 15.625 mm3; with
// the shell they fill 6000 mm3, and each face of the box is its patch.

#include "CellChecks.h"
#include "calculix/InpWriter.h"
#include "core/PolyMesh.h"
#include "mesh/Boundary.h"
#include "mesh/Dual.h"
#include "mesh/Layers.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"
#include "mesh/Surface.h"

#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCellType.h>
#include <vtkDataArray.h>
#include <vtkPolyData.h>
#include <vtkNew.h>
#include <vtkUnstructuredGrid.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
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

// The window's surface is the part's outside only: the core's squares
// met by the shell's triangles are inside, not drawn nor picked as
// surface (review 2026-11-28).
CASE(the_drawn_surface_is_the_parts_outside_and_not_the_cores_squares)
{
    QString error;
    const ResultsSeries m = withCore("box.step", 2.5, 2.5, &error);
    if (m.points.empty())
        return;
    const vtkSmartPointer<vtkPolyData> s = outerSurface(m);
    vtkDataArray *face = s->GetCellData()->GetArray("face");
    double area = 0;
    int off = 0;
    vtkIdType n;
    const vtkIdType *p;
    vtkCellArray *polys = s->GetPolys();
    polys->InitTraversal();
    for (vtkIdType t = 0; polys->GetNextCell(n, p); ++t) {
        std::array<double, 3> a, b, c;
        s->GetPoint(p[0], a.data());
        s->GetPoint(p[1], b.data());
        s->GetPoint(p[2], c.data());
        const std::array<double, 3> u{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        area += 0.5 * std::sqrt(std::pow(u[1] * v[2] - u[2] * v[1], 2) + std::pow(u[2] * v[0] - u[0] * v[2], 2)
                                + std::pow(u[0] * v[1] - u[1] * v[0], 2));
        if (!face || face->GetComponent(t, 0) == 0)
            ++off;
    }
    CHECK(std::abs(area - 2200) < 1e-9 * 2200);  // 2 (600 + 300 + 200), the box's outside
    CHECK(off == 0);                              // every triangle on a face of the box
    std::printf("  (drawn: area %.6g, %d triangles on no face)\n", area, off);
}

// The shell around a core is optimised as any mesh is. On the benchmark's
// duct, Netgen's advancing front left a small cavity at some sizes and
// recovered from it; the recovery marked every element away from the
// cavity fixed and nothing released them, so the volume optimisation
// skipped 99 % of the shell: 394 and 405 faces over 70 degrees from
// square at 2.00 and 2.02, worst 87 (2026-12-09). Released in our Netgen
// fork: 2 and 0, worst 72.9 and 68.0. Whether a size needs the recovery
// differs between machines; where it does not, the shell is as good.
CASE(the_shell_around_a_core_is_optimised_after_netgen_recovers)
{
    for (double size : {2.00, 2.02}) {
        Recipe r{size, 1};
        r.hexCore = 2;
        QString error;
        const ResultsSeries m = meshStep(QString(GF_BENCH_MODELS) + "/duct.step", r, &error);
        CHECK(error.isEmpty() && !m.points.empty());
        if (m.points.empty())
            return;
        const PolyQuality q = measure(cellsAsPolyMesh(m, &error));
        std::printf("  (duct at %.2f, cubes of 2: non-orthogonality %.1f at most, %.1f on average)\n", size,
                    q.maxNonOrthogonality, q.averageNonOrthogonality);
        CHECK(error.isEmpty() && q.sound());
        CHECK(q.maxNonOrthogonality < 80);
    }
}

// Nor does the advancing front leave slivers in the shell. At 1.96 and
// 2.06, with no recovery, its rules for the hardest faces set down points
// a twentieth of the size from the front (0.09 at 1.96), and the
// optimisation could not undo the slivers: 74 and 19 faces over 70
// degrees, worst 82.5 and 83.8 (2026-12-09). Our fork keeps a new point
// 0.3 of the size from the front: none over 70, worst 67.6 and 64.8.
CASE(the_shell_around_a_core_has_no_row_of_points_crowded_against_the_front)
{
    for (double size : {1.96, 2.06}) {
        Recipe r{size, 1};
        r.hexCore = 2;
        QString error;
        const ResultsSeries m = meshStep(QString(GF_BENCH_MODELS) + "/duct.step", r, &error);
        CHECK(error.isEmpty() && !m.points.empty());
        if (m.points.empty())
            return;
        const PolyQuality q = measure(cellsAsPolyMesh(m, &error));
        std::printf("  (duct at %.2f, cubes of 2: non-orthogonality %.1f at most, %.1f on average)\n", size,
                    q.maxNonOrthogonality, q.averageNonOrthogonality);
        CHECK(error.isEmpty() && q.sound());
        CHECK(q.maxNonOrthogonality < 80);
    }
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

CASE(wall_layers_go_on_a_mesh_with_a_core_and_leave_its_cubes_be)
{
    // Prisms at the walls, tetrahedra between, cubes in the middle: the box
    // at 2.5 mm with its core, layers 0.25, 0.3 and 0.36 mm (0.91 in all)
    // on its four long sides. By hand: the 120 cubes exactly where they
    // were (the layers' room is the shell's); the prisms 10 (20 x 30 -
    // (20 - 1.82) (30 - 1.82)) mm3; the whole still 6000.
    QString error;
    const ResultsSeries core = withCore("box.step", 2.5, 2.5, &error);
    LayerRecipe r;
    r.walls = {3, 4, 5, 6};
    r.layers = 3;
    r.firstThickness = 0.25;
    r.growth = 1.2;
    LayerReport report;
    const ResultsSeries m = addLayers(core, r, &report, &error);
    CHECK(error.isEmpty() && !m.points.empty());
    if (m.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    // The cubes: the same corners, the same places.
    auto cubesOf = [](const ResultsSeries &s) {
        std::set<std::array<double, 3>> corners;
        vtkUnstructuredGrid *g = s.points.front().grid;
        for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
            if (g->GetCellType(c) == VTK_HEXAHEDRON) {
                vtkIdType n;
                const vtkIdType *p;
                g->GetCellPoints(c, n, p);
                for (vtkIdType k = 0; k < n; ++k) {
                    const double *x = g->GetPoint(p[k]);
                    corners.insert({x[0], x[1], x[2]});
                }
            }
        return corners;
    };
    CHECK(cubesOf(m) == cubesOf(core) && !cubesOf(core).empty());
    const PolyQuality q = measure(cellsAsPolyMesh(m, &error));
    CHECK(error.isEmpty() && q.sound() && std::abs(q.volume - 6000) < 1e-9 * 6000);
    double prisms = 0;
    vtkUnstructuredGrid *g = m.points.front().grid;
    int wedges = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        if (g->GetCellType(c) == VTK_WEDGE) {
            ++wedges;
            // Its Jacobian's integral: a prism whose top nodes move by
            // different amounts (one on the box's edge) twists.
            prisms += gf::test::isoparametricVolume(g, c);
        }
    const double byHand = 10 * (20 * 30 - (20 - 1.82) * (30 - 1.82));
    CHECK(wedges > 0 && std::abs(prisms - byHand) < 1e-9 * byHand);
    CHECK(report.coverage() == 1 && measure(g).solverReady());
    // The solid's element set: every cell, the cubes, the tetrahedra at
    // their places among them, and the prisms.
    bool whole = false;
    for (const gf::core::NamedSet &set : m.sets)
        if (!set.nodes && set.name == "Solid1") {
            std::set<vtkIdType> members(set.members.begin(), set.members.end());
            whole = int(members.size()) == g->GetNumberOfCells() && *members.rbegin() == g->GetNumberOfCells() - 1;
            int cubes = 0;
            for (vtkIdType c : set.members)
                cubes += g->GetCellType(c) == VTK_HEXAHEDRON ? 1 : 0;
            whole = whole && cubes == 120;
        }
    CHECK(whole);
}

CASE(a_core_in_a_ball_is_made_whichever_way_netgen_turned_its_first_triangle)
{
    // The ball of radius 10 (fixtures/step): the way Netgen turns its
    // triangles was once read from one triangle, probed from just past it.
    // For the ball and the benchmark's pipe the probe said "into the
    // solid" where the whole surface's signed volume (4123.96 mm3, above 0)
    // says out, as for every part tried (2026-11-28); so turned, Netgen
    // ground on the ball's shell past ten minutes, and refused the pipe's.
    // Read from the whole surface, the core is made, and the whole is
    // sound, holding what the tetrahedra alone hold.
    QString error;
    const ResultsSeries m = withCore("ball.step", 2, 2, &error);
    CHECK(error.isEmpty() && !m.points.empty());
    if (m.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    vtkUnstructuredGrid *g = m.points.front().grid;
    int cubes = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        if (g->GetCellType(c) == VTK_HEXAHEDRON) {
            ++cubes;
            // Every corner a cube (2) clear of the surface: inside radius 8,
            // give or take how far the surface's triangles lie inside the
            // sphere.
            vtkIdType n;
            const vtkIdType *p;
            g->GetCellPoints(c, n, p);
            for (vtkIdType k = 0; k < n; ++k) {
                const double *x = g->GetPoint(p[k]);
                CHECK(std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]) <= 8 + 0.1);
            }
        }
    CHECK(cubes > 0);
    const PolyQuality q = measure(cellsAsPolyMesh(m, &error));
    const PolyQuality alone =
        measure(cellsAsPolyMesh(meshStep(QString(GF_FIXTURES) + "/step/ball.step", Recipe{2, 1}, &error), &error));
    CHECK(q.sound() && std::abs(q.volume - alone.volume) < 1e-9 * alone.volume);
    std::printf("  (ball: %d cubes; volume %.4f, the tetrahedra alone %.4f)\n", cubes, q.volume, alone.volume);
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

// A core in each solid of a part of several (added 2026-12-11; before,
// refused): two 10 mm cubes joined at x = 10 (twoboxes.step), meshed at
// 2 with cubes of 2. A node is clear 2 from every face, the one between
// the solids too, so each solid's nodes are at 2, 4, 6, 8 (12 to 18 in x
// for the second): 3 x 3 x 3 cubes in each, in that solid's set, each
// solid's shell filled against its own core, the two meeting at the face
// between them as the tetrahedra do.
CASE(each_solid_of_a_part_has_its_own_core)
{
    QString error;
    const ResultsSeries m = withCore("twoboxes.step", 2, 2, &error);
    CHECK(error.isEmpty() && !m.points.empty());
    if (m.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    vtkUnstructuredGrid *g = m.points.front().grid;
    std::map<QString, std::set<vtkIdType>> solidCells;
    for (const gf::core::NamedSet &set : m.sets)
        if (!set.nodes && set.name.startsWith("Solid"))
            solidCells[set.name] = std::set<vtkIdType>(set.members.begin(), set.members.end());
    CHECK(solidCells.size() == 2);
    int cubes[2] = {0, 0};
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        if (g->GetCellType(c) != VTK_HEXAHEDRON)
            continue;
        double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
        vtkIdType n;
        const vtkIdType *p;
        g->GetCellPoints(c, n, p);
        for (vtkIdType k = 0; k < n; ++k)
            for (int d = 0; d < 3; ++d) {
                lo[d] = std::min(lo[d], g->GetPoint(p[k])[d]);
                hi[d] = std::max(hi[d], g->GetPoint(p[k])[d]);
            }
        const int solid = lo[0] < 10 ? 0 : 1;
        ++cubes[solid];
        CHECK(solidCells[solid == 0 ? "Solid1" : "Solid2"].count(c) == 1);
        CHECK(lo[0] >= (solid == 0 ? 2 : 12) - 1e-12 && hi[0] <= (solid == 0 ? 8 : 18) + 1e-12);
        for (int d = 1; d < 3; ++d)
            CHECK(lo[d] >= 2 - 1e-12 && hi[d] <= 8 + 1e-12);
    }
    CHECK(cubes[0] == 27 && cubes[1] == 27);
    CHECK(measure(g).solverReady());
    // A sound finite-volume mesh, filling both cubes exactly.
    const gf::core::PolyMesh poly = cellsAsPolyMesh(m, &error);
    CHECK(error.isEmpty());
    const PolyQuality q = measure(poly);
    CHECK(q.sound() && std::abs(q.volume - 2000) < 1e-9 * 2000);
    std::printf("  (two boxes: %d and %d cubes, %lld cells)\n", cubes[0], cubes[1], (long long)g->GetNumberOfCells());
}

CASE(a_core_is_refused_where_it_cannot_be_made)
{
    QString error;
    Recipe r{5, 2};
    r.hexCore = 5;
    CHECK(meshStep(QString(GF_FIXTURES) + "/step/box.step", r, &error).points.empty()
          && error == "the recipe's core of cubes is 5 at order 2; a core is of cubes above 0, at order 1");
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
