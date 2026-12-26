// gf_mesh: STEP geometry meshed with tetrahedra through Netgen, handed on
// as a grid with the geometry's solids and faces as sets. The fixtures'
// answers are known without any mesher (fixtures/step/README.md): the box
// is 10 x 20 x 30 mm, the two boxes 1000 mm3 each, the dogbone's volume is
// OpenCASCADE's.

#include "CellChecks.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"
#include "mesh/Surface.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QJsonObject>
#include <QRegularExpression>

#include <vtkMath.h>
#include <vtkGenericCell.h>
#include <vtkFieldData.h>
#include <vtkStringArray.h>

#include <algorithm>
#include <array>
#include <iterator>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <thread>
#include <vector>
#include <iostream>

#include <fcntl.h>
// The file descriptors a test points stdout and stderr at, named apart
// from POSIX's so no macro renames QFile::open on Windows.
#ifdef _WIN32
#include <io.h>  // _dup, _dup2, _open, _close, as POSIX's
#include <sys/stat.h>
static int fdDup(int fd) { return _dup(fd); }
static int fdDup2(int from, int to) { return _dup2(from, to); }
static int fdOpenWritable(const char* path) { return _open(path, O_WRONLY | O_CREAT | O_TRUNC, _S_IREAD | _S_IWRITE); }
static int fdClose(int fd) { return _close(fd); }
#else
#include <unistd.h>
static int fdDup(int fd) { return ::dup(fd); }
static int fdDup2(int from, int to) { return ::dup2(from, to); }
static int fdOpenWritable(const char* path) { return ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644); }
static int fdClose(int fd) { return ::close(fd); }
#endif

using namespace gf::mesh;
using namespace gf::test;
using gf::core::NamedSet;
using gf::core::ResultsSeries;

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

const double dogboneVolume = 8699.688877463912;

ResultsSeries mesh(const char *file, double size, int order, QString *error = nullptr)
{
    QString e;
    ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/" + file, Recipe{size, order}, &e);
    if (!e.isEmpty() && !error)
        std::printf("  (%s: %s)\n", file, qPrintable(e));
    if (error)
        *error = e;
    return s;
}

vtkUnstructuredGrid *grid(const ResultsSeries &s)
{
    return s.points.empty() ? nullptr : s.points.front().grid.Get();
}

const NamedSet *setOf(const ResultsSeries &s, const QString &name, bool nodes)
{
    for (const NamedSet &n : s.sets)
        if (n.name == name && n.nodes == nodes)
            return &n;
    return nullptr;
}

bool allCellsAre(vtkUnstructuredGrid *g, int type)
{
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        if (g->GetCellType(c) != type)
            return false;
    return g->GetNumberOfCells() > 0;
}

double relative(double a, double b) { return std::abs(a - b) / std::abs(b); }

// The volume of some cells of a grid only.
double volumeOf(vtkUnstructuredGrid *g, const std::vector<vtkIdType> &cells)
{
    auto part = vtkSmartPointer<vtkUnstructuredGrid>::New();
    part->SetPoints(g->GetPoints());
    part->Allocate(static_cast<vtkIdType>(cells.size()));
    for (vtkIdType c : cells)
        part->InsertNextCell(g->GetCellType(c), g->GetCell(c)->GetPointIds());
    return enclosedVolume(part);
}

} // namespace

CASE(a_box_is_filled_with_tetrahedra_to_its_volume)
{
    const ResultsSeries s = mesh("box.step", 3, 1);
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    CHECK(s.points.size() == 1);
    CHECK(allCellsAre(g, VTK_TETRA));
    CHECK(misplacedCells(g) == 0);
    CHECK(relative(enclosedVolume(g), 6000) < 1e-12);
    double b[6];
    g->GetBounds(b);
    CHECK(std::abs(b[0]) < 1e-12 && std::abs(b[1] - 10) < 1e-12);
    CHECK(std::abs(b[2]) < 1e-12 && std::abs(b[3] - 20) < 1e-12);
    CHECK(std::abs(b[4]) < 1e-12 && std::abs(b[5] - 30) < 1e-12);
}

CASE(halving_the_size_gives_about_eight_times_the_tetrahedra)
{
    // The recipe's size is a target for Netgen, not a hard bound (at 3 its
    // longest edge in the box is 6.1): what it must do is set the
    // fineness. Half the edge length is about eight times the cells.
    const ResultsSeries coarse = mesh("box.step", 3, 1), fine = mesh("box.step", 1.5, 1);
    vtkUnstructuredGrid *c = grid(coarse), *f = grid(fine);
    CHECK(c && f);
    if (!c || !f)
        return;
    const double ratio = double(f->GetNumberOfCells()) / double(c->GetNumberOfCells());
    CHECK(ratio > 5 && ratio < 12);
    CHECK(relative(enclosedVolume(f), 6000) < 1e-12);
}

CASE(quadratic_tetrahedra_have_their_middle_nodes_in_vtks_order)
{
    const ResultsSeries s = mesh("box.step", 3, 2);
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    CHECK(allCellsAre(g, VTK_QUADRATIC_TETRA));
    // The box is flat-faced: every middle node sits halfway along its edge.
    CHECK(misplacedCells(g) == 0);
    CHECK(relative(enclosedVolume(g), 6000) < 1e-12);
}

CASE(a_curved_part_is_filled_close_to_its_volume)
{
    const ResultsSeries s = mesh("dogbone.step", 2, 1);
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    CHECK(misplacedCells(g) == 0);
    // Straight edges cut across the R30 transitions, which are concave:
    // a little volume is gained (3.2e-4 at this size), never a thousandth.
    const double v = enclosedVolume(g);
    CHECK(v > dogboneVolume);
    CHECK(relative(v, dogboneVolume) < 1e-3);
}

CASE(every_node_handed_on_belongs_to_an_element)
{
    // Netgen keeps points no element uses: in the dogbone, the centres of
    // the four R30 arcs, at y = -35 and 35, outside the part. They must not
    // reach the grid (they would stretch its bounds, and every node set).
    for (int order : {1, 2}) {
        const ResultsSeries s = mesh("dogbone.step", 2, order);
        vtkUnstructuredGrid *g = grid(s);
        CHECK(g);
        if (!g)
            continue;
        std::vector<bool> used(g->GetNumberOfPoints(), false);
        for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
            vtkIdType n;
            const vtkIdType *pts;
            g->GetCellPoints(c, n, pts);
            for (vtkIdType k = 0; k < n; ++k)
                used[pts[k]] = true;
        }
        CHECK(std::count(used.begin(), used.end(), false) == 0);
        double b[6];
        g->GetBounds(b);
        CHECK(b[2] >= -10 - 1e-9 && b[3] <= 10 + 1e-9);
    }
}

CASE(quadratic_middle_nodes_are_moved_onto_curved_faces)
{
    const ResultsSeries s = mesh("dogbone.step", 2, 2);
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    CHECK(allCellsAre(g, VTK_QUADRATIC_TETRA));
    if (!allCellsAre(g, VTK_QUADRATIC_TETRA))
        return;
    // On the flat faces middle nodes stay halfway; on the transitions they
    // leave the straight edge for the arc, by up to the arc's sagitta.
    // VTK's edges: 01, 12, 20, 03, 13, 23 as nodes 4 to 9.
    const int ends[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};
    int moved = 0;
    double furthest = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        vtkCell *cell = g->GetCell(c);
        for (int k = 0; k < 6; ++k) {
            const auto a = point(g, cell->GetPointId(ends[k][0])),
                       b = point(g, cell->GetPointId(ends[k][1])),
                       m = point(g, cell->GetPointId(4 + k));
            const double off = std::hypot(m[0] - (a[0] + b[0]) / 2, m[1] - (a[1] + b[1]) / 2,
                                          m[2] - (a[2] + b[2]) / 2);
            moved += off > 1e-9 ? 1 : 0;
            furthest = std::max(furthest, off);
        }
    }
    CHECK(moved > 0);
    // An edge of about 2 mm on R30 bows by about 2^2 / (8 * 30) = 0.017 mm.
    CHECK(furthest < 0.1);
}

CASE(each_solid_is_an_element_set_and_a_node_set)
{
    const ResultsSeries s = mesh("twoboxes.step", 2, 1);
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    const NamedSet *one = setOf(s, "Solid1", false), *two = setOf(s, "Solid2", false);
    CHECK(one && two);
    CHECK(setOf(s, "Solid1", true) && setOf(s, "Solid2", true));
    CHECK(!setOf(s, "Solid3", false));
    if (!one || !two)
        return;
    CHECK(one->members.size() + two->members.size() == static_cast<size_t>(g->GetNumberOfCells()));
    CHECK(relative(volumeOf(g, one->members), 1000) < 1e-12);
    CHECK(relative(volumeOf(g, two->members), 1000) < 1e-12);
    // In the file's order: the first solid is the one at x 0 to 10.
    double b[6];
    g->GetCell(one->members.front())->GetBounds(b);
    CHECK(b[1] <= 10 + 1e-12);
}

CASE(every_root_of_a_step_file_is_meshed)
{
    // Two cubes apart, each its own root in the file (tworoots.step):
    // Netgen's reader keeps only the first root, and the second cube was
    // lost without a word (found 2026-11-18). Both are meshed, in the
    // file's order.
    QString error;
    const ResultsSeries s = mesh("tworoots.step", 5, 1, &error);
    CHECK(error.isEmpty());
    vtkUnstructuredGrid *g = grid(s);
    const NamedSet *one = setOf(s, "Solid1", false), *two = setOf(s, "Solid2", false);
    CHECK(g && one && two);
    if (!g || !one || !two)
        return;
    CHECK(relative(volumeOf(g, one->members), 1000) < 1e-12);
    CHECK(relative(volumeOf(g, two->members), 1000) < 1e-12);
    double b[6];
    g->GetCell(two->members.front())->GetBounds(b);
    CHECK(b[0] >= 20 - 1e-12);
}

// How many tetrahedra have every corner on the outer surface: in a thin
// wall, those span the whole thickness alone.
std::pair<vtkIdType, vtkIdType> allOnSurface(vtkUnstructuredGrid *g)
{
    std::map<std::array<vtkIdType, 3>, int> faces;
    const int corner[4][3] = {{0, 1, 2}, {0, 1, 3}, {0, 2, 3}, {1, 2, 3}};
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        g->GetCellPoints(c, ids);
        for (const auto &f : corner) {
            std::array<vtkIdType, 3> k{ids->GetId(f[0]), ids->GetId(f[1]), ids->GetId(f[2])};
            std::sort(k.begin(), k.end());
            ++faces[k];
        }
    }
    std::set<vtkIdType> outer;
    for (const auto &[k, n] : faces)
        if (n == 1)
            outer.insert(k.begin(), k.end());
    vtkIdType all = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        g->GetCellPoints(c, ids);
        all += outer.count(ids->GetId(0)) && outer.count(ids->GetId(1)) && outer.count(ids->GetId(2))
               && outer.count(ids->GetId(3));
    }
    return {all, g->GetNumberOfCells()};
}

CASE(a_thin_wall_gets_elements_through_its_thickness)
{
    // A plate 1.5 mm thick (plate.step). At a largest element of 5 mm,
    // Netgen alone puts one tetrahedron through the thickness almost
    // everywhere (on the benchmark's open box, 4854 of 4862 with every
    // corner on the surface, measured 2026-11-18): a wall that bends badly.
    QString error;
    const QString plate = QString(GF_FIXTURES) + "/step/plate.step";
    const ResultsSeries alone = meshStep(plate, Recipe{5, 1, 0}, &error);
    CHECK(error.isEmpty() && grid(alone));
    if (!grid(alone))
        return;
    const auto [was, wasOf] = allOnSurface(grid(alone));
    CHECK(was > 0.9 * wasOf);
    CHECK(!alone.provenance.join('\n').contains("thin walls:"));
    // With two elements through a wall (the recipe's default): the top and
    // bottom measured 1.5 mm apart, the sides 20 and 10 (along x, along
    // y), and the top and bottom made finer.
    const ResultsSeries s = meshStep(plate, Recipe{5, 1}, &error);
    CHECK(error.isEmpty() && grid(s));
    if (!grid(s))
        return;
    vtkDataArray *t = grid(s)->GetFieldData()->GetArray("face thickness");
    CHECK(t && t->GetNumberOfTuples() == 6);
    std::multiset<long> measured;
    for (vtkIdType f = 0; t && f < t->GetNumberOfTuples(); ++f) {
        const double d = t->GetComponent(f, 0);
        measured.insert(std::lround(d * 10));
        CHECK(std::abs(d * 10 - std::lround(d * 10)) < 1e-5);
    }
    CHECK((measured == std::multiset<long>{15, 15, 100, 100, 200, 200}));
    CHECK(s.provenance.contains("thin walls: 2 faces 1.5 thick, sized 0.5 for 2 elements through"));
    const auto [now, nowOf] = allOnSurface(grid(s));
    std::printf("  (plate: %lld of %lld through alone, %lld of %lld now)\n", static_cast<long long>(was),
                static_cast<long long>(wasOf), static_cast<long long>(now), static_cast<long long>(nowOf));
    CHECK(now < 0.25 * nowOf);
    // A box thick for its size (10 mm at 5): nothing made finer.
    const ResultsSeries box = mesh("box.step", 5, 2);
    CHECK(!box.provenance.join('\n').contains("thin walls:"));
}

CASE(a_mesh_steps_parameters_are_its_recipe)
{
    // As study.json keeps them (study spec 2.1): what is not given, the
    // default.
    Recipe r = recipeFrom(QJsonObject{{"maxSize", 3}, {"order", 2}});
    CHECK(r.maxSize == 3 && r.order == 2 && r.throughWall == 2);
    r = recipeFrom(QJsonObject{{"maxSize", 3}, {"throughWall", 0}});
    CHECK(r.maxSize == 3 && r.order == 1 && r.throughWall == 0);
}

// A recipe goes to a mesh toolkit (job.json) and back whole: every field,
// so a toolkit refuses what it cannot make by name. The core's fields
// had been left out, and Gmsh meshed without a core, silently (review
// 2026-11-28).
CASE(a_recipe_goes_to_a_toolkit_and_back_whole)
{
    Recipe r;
    r.maxSize = 3;
    r.order = 2;
    r.throughWall = 4;
    r.finer = 1.5;
    r.faceSizes = {{2, 0.5}, {7, 1}};
    r.solidSizes = {{1, 0.75}, {3, 2}};
    r.regions = {{"ball", {1, 2, 3, 4}, 0.5}, {"box", {0, 0, 0, 1, 2, 3}, 0.25}};
    r.apart = true;
    r.elements = "hexahedra";
    r.hexCore = 2.5;
    r.hexCoreRoom = 1.25;
    r.sizeFrom = "/runs/1/results.vtkhdf";
    r.targetError = 5;
    r.sizeFromScale = 1000;
    r.around = {-1, -2, -3, 4, 5, 6};
    r.insideWet = 12;
    r.insideOpenings = {10, 3};
    const QJsonObject j = recipeJson(r);
    const Recipe back = recipeFrom(j);
    CHECK(back.maxSize == 3 && back.order == 2 && back.throughWall == 4 && back.finer == 1.5);
    CHECK(back.faceSizes == r.faceSizes && back.apart && back.elements == "hexahedra");
    CHECK(back.solidSizes == r.solidSizes);
    CHECK(back.sizeFrom == r.sizeFrom && back.targetError == 5 && back.sizeFromScale == 1000);
    CHECK(back.hexCore == 2.5 && back.hexCoreRoom == 1.25);
    CHECK(back.regions == r.regions);
    CHECK(back.around == r.around);
    CHECK(back.insideWet == 12 && back.insideOpenings == r.insideOpenings);
    CHECK(j.value("hexCore").toDouble() == 2.5 && j.value("hexCoreRoom").toDouble() == 1.25);
    // The defaults stay out, as study.json keeps them.
    const QJsonObject plain = recipeJson(Recipe{5, 1});
    CHECK(plain.keys() == (QStringList{"maxSize", "order", "throughWall"}));
}

// The fluid around a part (Recipe::around): the space inside a box with
// the part taken out, meshed as one solid. Its volume is the box's less
// the part's; the part's faces keep the numbers they have in the part
// alone, and the box's sides follow, x0, x1, y0, y1, z0, z1.
ResultsSeries meshAround(const char *file, double size, std::vector<double> around, QString *error = nullptr)
{
    Recipe r{size, 1};
    r.around = std::move(around);
    QString e;
    ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/" + file, r, &e);
    if (!e.isEmpty() && !error)
        std::printf("  (%s: %s)\n", file, qPrintable(e));
    if (error)
        *error = e;
    return s;
}

// The bounds of a node set's points.
std::array<double, 6> boundsOf(const ResultsSeries &s, const QString &name)
{
    std::array<double, 6> b{1e300, -1e300, 1e300, -1e300, 1e300, -1e300};
    const NamedSet *set = setOf(s, name, true);
    if (!set)
        return {};
    vtkUnstructuredGrid *g = grid(s);
    for (vtkIdType id : set->members) {
        double p[3];
        g->GetPoint(id, p);
        for (int a = 0; a < 3; ++a) {
            b[size_t(2 * a)] = std::min(b[size_t(2 * a)], p[a]);
            b[size_t(2 * a + 1)] = std::max(b[size_t(2 * a + 1)], p[a]);
        }
    }
    return b;
}

CASE(the_space_around_a_part_is_meshed_as_its_fluid)
{
    // box.step is 10 x 20 x 30 at the origin; the box around it 30 x 40 x 50.
    const ResultsSeries s = meshAround("box.step", 5, {-10, -10, -10, 20, 30, 40});
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    CHECK(allCellsAre(g, VTK_TETRA));
    CHECK(misplacedCells(g) == 0);
    CHECK(relative(enclosedVolume(g), 30.0 * 40 * 50 - 6000) < 1e-12);
    double b[6];
    g->GetBounds(b);
    CHECK(b[0] == -10 && b[1] == 20 && b[2] == -10 && b[3] == 30 && b[4] == -10 && b[5] == 40);
    // No node inside the part.
    for (vtkIdType i = 0; i < g->GetNumberOfPoints(); ++i) {
        double p[3];
        g->GetPoint(i, p);
        if (p[0] > 1e-9 && p[0] < 10 - 1e-9 && p[1] > 1e-9 && p[1] < 20 - 1e-9 && p[2] > 1e-9 && p[2] < 30 - 1e-9) {
            CHECK(!"a node inside the part");
            break;
        }
    }
    // The part's faces keep their numbers: each Face<k> where it is in
    // the part meshed alone.
    const ResultsSeries part = mesh("box.step", 5, 1);
    for (int k = 1; k <= 6; ++k) {
        const QString name = QString("Face%1").arg(k);
        CHECK(setOf(s, name, true) && !setOf(s, name, true)->members.empty());
        const auto here = boundsOf(s, name), there = boundsOf(part, name);
        for (size_t a = 0; a < 6; ++a)
            CHECK(std::abs(here[a] - there[a]) < 1e-12);
    }
    // Then the box's sides, in the order x0, x1, y0, y1, z0, z1.
    const double side[6] = {-10, 20, -10, 30, -10, 40};
    for (int k = 0; k < 6; ++k) {
        const auto at = boundsOf(s, QString("Face%1").arg(7 + k));
        const size_t axis = size_t(k / 2);
        CHECK(at[2 * axis] == side[k] && at[2 * axis + 1] == side[k]);
    }
    CHECK(!setOf(s, "Face13", true));
    // One solid: the fluid.
    CHECK(setOf(s, "Solid1", false) && setOf(s, "Solid1", false)->members.size() == size_t(g->GetNumberOfCells()));
    CHECK(!setOf(s, "Solid2", false));
}

// The fluid inside a part (Recipe::insideWet): flange.step is a pipe with
// a stepped bore (radius 5 to z = 25, then 3, to 40) on a flange with four
// bolt holes. Face 12 is the wide bore, 11 the step, 9 the narrow bore, 10
// the flange's underside with its bolt holes, 3 the far end's ring.
ResultsSeries meshInside(const char *file, double size, int wet, std::vector<int> openings, QString *error)
{
    Recipe r{size, 1};
    r.throughWall = 0;
    r.insideWet = wet;
    r.insideOpenings = std::move(openings);
    return meshStep(QString(GF_FIXTURES) + "/step/" + file, r, error);
}

CASE(the_water_in_a_flanged_pipe_is_meshed_and_its_bolt_holes_are_not)
{
    QString error;
    const ResultsSeries s = meshInside("flange.step", 1, 12, {10, 3}, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    vtkUnstructuredGrid *g = s.points.empty() ? nullptr : grid(s);
    CHECK(g);
    if (!g)
        return;
    CHECK(misplacedCells(g) == 0);
    // By hand pi (25 x 25 + 9 x 15) = 2387.61; the flat triangles of the
    // mesh lie inside the bore, so a little less.
    const double v = enclosedVolume(g), exact = 3.14159265358979 * 760;
    CHECK(v < exact && relative(v, exact) < 0.02);
    // The wetted faces in the part's order (9, 11, 12), then the caps in
    // the order asked: at z = 0, radius 5, and at z = 40, radius 3.
    const double bounds[5][3] = {{25, 40, 3}, {25, 25, 5}, {0, 25, 5}, {0, 0, 5}, {40, 40, 3}};
    for (int k = 1; k <= 5; ++k) {
        const auto b = boundsOf(s, QString("Face%1").arg(k));
        CHECK(std::abs(b[4] - bounds[k - 1][0]) < 1e-6 && std::abs(b[5] - bounds[k - 1][1]) < 1e-6);
        CHECK(std::abs(b[1] - bounds[k - 1][2]) < 0.05);
    }
    CHECK(!setOf(s, "Face6", true));
    // The same water whichever wetted face is named.
    const ResultsSeries other = meshInside("flange.step", 1, 11, {10, 3}, &error);
    CHECK(error.isEmpty() && !other.points.empty() && relative(enclosedVolume(grid(other)), v) < 1e-12);
}

CASE(water_that_would_get_out_is_refused_saying_where)
{
    QString error;
    auto refused = [&](const char *file, int wet, std::vector<int> openings) {
        CHECK(meshInside(file, 2, wet, std::move(openings), &error).points.empty());
        return error;
    };
    // The far end not given: out over its ring and down the outside.
    CHECK(refused("flange.step", 12, {10}).contains("the fluid inside flange.step: it would get out of the part; is an opening not given, at one of faces 2, 3 and 11?"));
    // None given: all of the part's faces, inside out.
    CHECK(refused("flange.step", 12, {}).contains("it would get out of the part"));
    // Started on the outside.
    CHECK(refused("flange.step", 1, {10, 3}).contains("it would get out of the part"));
    CHECK(refused("flange.step", 12, {10, 3, 4}).contains("the opening at face 4 is not flat"));
    CHECK(refused("flange.step", 12, {10, 12}).contains("face 12 is given both as wetted and as an opening"));
    CHECK(refused("flange.step", 12, {10, 30}).contains("there is no face 30; the part has faces 1 to 12"));
    CHECK(refused("box.step", 1, {2}).contains("face 2 has no hole in it"));
    // From a bolt hole, the pipe's end is no opening of it: said, not
    // passed over.
    CHECK(refused("flange.step", 5, {2, 10, 3}).contains("face 3 has no opening onto the space at face 5"));
    // Both at once.
    Recipe r{2, 1};
    r.insideWet = 12;
    r.insideOpenings = {10, 3};
    r.around = {-30, -30, -30, 30, 30, 60};
    CHECK(meshStep(QString(GF_FIXTURES) + "/step/flange.step", r, &error).points.empty()
          && error.contains("both inside flange.step and around it"));
}

// Review 2026-12-23: a rod as long as its pipe, its ends in the openings'
// planes, was filled with water; only one corner of what lies loose was
// looked at, and that lay on the water's own end.
CASE(a_rod_through_the_water_is_never_taken_for_water)
{
    QString error;
    for (const char *file : {"pipe-with-rod.step", "pipe-with-long-rod.step"}) {
        CHECK(meshInside(file, 4, 4, {2, 3}, &error).points.empty());
        CHECK(error.contains("something lies loose in it, with face "));
    }
}

// A cavity closed inside a part has no way to the fluid around it: it was
// filled, and OpenFOAM crashed on the space of its own (review 2026-12-23).
CASE(a_sealed_cavity_takes_no_fluid)
{
    const ResultsSeries s = meshAround("hollow-box.step", 10, {-30, -30, -30, 30, 30, 30});
    CHECK(!s.points.empty());
    if (s.points.empty())
        return;
    CHECK(relative(enclosedVolume(grid(s)), 60.0 * 60 * 60 - 20.0 * 20 * 20) < 1e-12);
    // The cavity's faces keep their numbers, with nothing on them.
    int dry = 0;
    for (int k = 1; k <= 12; ++k) {
        const NamedSet *f = setOf(s, QString("Face%1").arg(k), true);
        dry += !f || f->members.empty() ? 1 : 0;
    }
    CHECK(dry == 6);
    bool said = false;
    for (const QString &line : s.provenance)
        said = said || line.startsWith("fluid: around hollow-box.step, in the box from (-30, -30, -30) to (30, 30, 30)");
    CHECK(said);
}

// Two faces that meet at an edge are as near each other as one likes there,
// and are no thin wall for it: a cone's end was meshed with 220762 elements,
// where 420 do, and the fluid under a roller never came to an end (review
// 2026-12-23).
CASE(faces_that_meet_in_a_wedge_are_no_thin_wall)
{
    QString error;
    const ResultsSeries cone = meshStep(QString(GF_FIXTURES) + "/step/frustum.step", {5, 1}, &error);
    CHECK(error.isEmpty() && !cone.points.empty());
    if (!cone.points.empty())
        CHECK(grid(cone)->GetNumberOfCells() < 3000);
    const ResultsSeries roller = meshAround("roller-sunk.step", 10, {-20, -10, 0, 20, 30, 30});
    CHECK(!roller.points.empty());
    if (!roller.points.empty())
        CHECK(grid(roller)->GetNumberOfCells() < 60000);
}

// A wall is made fine where it is thin, not all over the face it is part of:
// the outside of FreeCAD's engine block is one face, a millimetre thin beside
// the bolt holes and thick elsewhere, and had no mesh in ten minutes (seen
// 2026-12-26). Here a tube bored off its middle, 1 mm thick on one side and 9
// on the other: 529506 elements when both its round faces were cut for the
// thin side all the way round.
CASE(a_wall_thin_on_one_side_is_made_fine_on_that_side_only)
{
    QString error;
    const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/eccentric-tube.step", {6, 1}, &error);
    CHECK(error.isEmpty() && grid(s));
    if (!grid(s))
        return;
    vtkUnstructuredGrid *g = grid(s);
    std::printf("  (eccentric tube: %lld elements)\n", static_cast<long long>(g->GetNumberOfCells()));
    CHECK(g->GetNumberOfCells() < 120000);
    // Still elements through the thin side: nodes inside it, between the
    // bore (15 about x = 4) and the outside (20 about x = 0), where the wall
    // is under 1.2 thick.
    long inside = 0;
    for (vtkIdType i = 0; i < g->GetNumberOfPoints(); ++i) {
        const double *p = g->GetPoint(i);
        const double out = std::hypot(p[0], p[1]), bore = std::hypot(p[0] - 4, p[1]);
        inside += p[0] > 19 && out < 19.9 && bore > 15.1 && p[2] > 1 && p[2] < 29 ? 1 : 0;
    }
    std::printf("  (%ld nodes inside the thin side)\n", inside);
    CHECK(inside > 50);
}

// A face beside the solids, in none of them (a sketch's), is left out and
// said, beside one solid as beside two, joined or apart: it was refused as
// a surface that does not close, or dropped with no word (review 2026-12-26).
CASE(a_loose_face_beside_the_solids_is_left_out_and_said)
{
    for (const char *name : {"loose-face-one", "loose-face-two"})
        for (const bool apart : {false, true}) {
            QString error;
            Recipe recipe{5, 1};
            recipe.apart = apart;
            const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/" + name + ".step", recipe, &error);
            CHECK(error.isEmpty() && grid(s) && grid(s)->GetNumberOfCells() > 50);
            CHECK(s.provenance.contains(QString("left out: 1 face of %1.step in no solid").arg(name)));
            if (!error.isEmpty())
                std::printf("  (%s)\n", qPrintable(error));
        }
}

CASE(a_cone_that_comes_to_a_point_says_why_it_is_not_meshed)
{
    QString error;
    CHECK(meshStep(QString(GF_FIXTURES) + "/step/cone.step", {4, 1}, &error).points.empty());
    CHECK(error.contains("comes to a point, which Netgen does not mesh; Gmsh's mesher does"));
}

CASE(a_ball_leaves_its_shape_in_the_fluid_around_it)
{
    const ResultsSeries s = meshAround("ball.step", 4, {-20, -20, -20, 20, 20, 20});
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    CHECK(misplacedCells(g) == 0);
    // The ball's faces are flat triangles inside its sphere: the fluid a
    // little over 64000 - 4188.790.
    const double v = enclosedVolume(g), exact = 64000 - 4188.790204786391;
    CHECK(v > exact && relative(v, exact) < 0.005);
    for (vtkIdType i = 0; i < g->GetNumberOfPoints(); ++i) {
        double p[3];
        g->GetPoint(i, p);
        if (std::hypot(p[0], p[1], p[2]) < 10 - 1e-6) {
            CHECK(!"a node inside the ball");
            break;
        }
    }
    // The ball's one face is Face1; its nodes on the sphere.
    const NamedSet *wall = setOf(s, "Face1", true);
    CHECK(wall && !wall->members.empty());
    if (wall)
        for (vtkIdType id : wall->members) {
            double p[3];
            g->GetPoint(id, p);
            CHECK(std::abs(std::hypot(p[0], p[1], p[2]) - 10) < 1e-6);
        }
}

CASE(two_parts_apart_are_both_taken_out_of_the_fluid)
{
    // tworoots.step: two 10 mm cubes, x 0 to 10 and 20 to 30.
    const ResultsSeries s = meshAround("tworoots.step", 5, {-10, -10, -10, 40, 20, 20});
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    CHECK(relative(enclosedVolume(g), 50.0 * 30 * 30 - 2000) < 1e-12);
    for (int k = 1; k <= 18; ++k)
        CHECK(setOf(s, QString("Face%1").arg(k), true));
    CHECK(!setOf(s, "Face19", true));
}

// A part on the box's side (a car on the road, half a model on its
// symmetry plane), or through it: cut out of the box, its faces' numbers
// and records kept, a face with no fluid on it left with no nodes.
CASE(a_block_standing_on_the_ground_leaves_its_footprint_in_it)
{
    // The block's underside z = 0 on the box's: 30 x 40 x 40 less 6000.
    QString error;
    const ResultsSeries s = meshAround("box.step", 5, {-10, -10, 0, 20, 30, 40}, &error), part = mesh("box.step", 5, 1);
    CHECK(error.isEmpty() && !s.points.empty());
    if (s.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    vtkUnstructuredGrid *g = grid(s);
    CHECK(misplacedCells(g) == 0);
    CHECK(relative(enclosedVolume(g), 30.0 * 40 * 40 - 6000) < 1e-12);
    int gone = 0;
    for (int k = 1; k <= 6; ++k) {
        const QString name = QString("Face%1").arg(k);
        const auto there = boundsOf(part, name);
        CHECK(setOf(s, name, true));
        if (there[4] == 0 && there[5] == 0) {
            CHECK(setOf(s, name, true) && setOf(s, name, true)->members.empty());
            ++gone;
        } else {
            const auto here = boundsOf(s, name);
            for (size_t a = 0; a < 6; ++a)
                CHECK(std::abs(here[a] - there[a]) < 1e-12);
        }
        // Its record is the part's, so a group made on the part still fits.
        const auto was = faceSignature(part, k), now = faceSignature(s, k);
        CHECK(was && now && sameFace(*was, *now));
    }
    CHECK(gone == 1);
    const double side[6] = {-10, 20, -10, 30, 0, 40};
    for (int k = 0; k < 6; ++k) {
        const auto at = boundsOf(s, QString("Face%1").arg(7 + k));
        CHECK(at[size_t(k / 2 * 2)] == side[k] && at[size_t(k / 2 * 2 + 1)] == side[k]);
    }
    CHECK(!setOf(s, "Face13", true));
    // Every outside side on a face, none on the one that is gone.
    double ground = 0;
    for (const auto &[key, f] : gf::core::sideFaces(g)) {
        CHECK(f >= 1 && f <= 12 && !setOf(s, QString("Face%1").arg(f), true)->members.empty());
        ground += f == 11 ? 1 : 0;
    }
    CHECK(ground > 0);
}

CASE(half_a_ball_on_a_symmetry_plane_takes_half_its_volume)
{
    // ball.step: radius 10 at the origin, one face; the plane y = 0.
    QString error;
    const ResultsSeries s = meshAround("ball.step", 2, {-20, 0, -20, 20, 20, 20}, &error);
    CHECK(error.isEmpty() && !s.points.empty());
    if (s.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    const double half = 2.0 / 3 * 3.14159265358979 * 1000;
    const double taken = 40.0 * 20 * 40 - enclosedVolume(grid(s));
    CHECK(taken < half && relative(taken, half) < 0.02);  // flat facets inside the ball
    const auto b = boundsOf(s, "Face1");
    CHECK(std::abs(b[2]) < 1e-9 && b[3] > 9.7 && b[3] < 10 + 1e-9 && b[0] < -9.7 && b[0] > -10 - 1e-9);
    CHECK(boundsOf(s, "Face4")[3] == 0);  // y0, the box's third side
    const auto was = faceSignature(mesh("ball.step", 4, 1), 1), now = faceSignature(s, 1);
    CHECK(was && now && sameFace(*was, *now));
}

CASE(a_part_through_the_box_is_cut_there_and_its_sizes_still_hold)
{
    // The box at x = 5 cuts the block: 5 x 20 x 30 of it is in the fluid.
    // Face sizes go by the part's numbers: 1 mm on the face at z = 30.
    int top = 0;
    const ResultsSeries part = mesh("box.step", 5, 1);
    for (int k = 1; k <= 6; ++k)
        if (boundsOf(part, QString("Face%1").arg(k))[4] == 30)
            top = k;
    Recipe r{5, 1};
    r.around = {-10, -10, -10, 5, 30, 40};
    QString error;
    const QString file = QString(GF_FIXTURES) + "/step/box.step", name = QString("Face%1").arg(top);
    const ResultsSeries plain = meshStep(file, r, &error);
    CHECK(error.isEmpty() && !plain.points.empty());
    r.faceSizes[top] = 1;
    const ResultsSeries fine = meshStep(file, r, &error);
    CHECK(error.isEmpty() && !fine.points.empty());
    if (plain.points.empty() || fine.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    CHECK(relative(enclosedVolume(grid(plain)), 15.0 * 40 * 50 - 3000) < 1e-12);
    const auto b = boundsOf(plain, name);
    CHECK(b[0] == 0 && b[1] == 5 && b[4] == 30 && b[5] == 30);
    // 5 x 20 at 1 mm: over a hundred nodes, a handful at 5 mm.
    CHECK(setOf(plain, name, true)->members.size() < 60 && setOf(fine, name, true)->members.size() > 100);
}

CASE(a_box_the_fluid_cannot_fill_is_refused)
{
    QString error;
    auto refused = [&](const char *file, std::vector<double> around) {
        error.clear();
        CHECK(meshAround(file, 5, std::move(around), &error).points.empty());
        return error;
    };
    // A ball resting on the ground, on one point.
    CHECK(refused("ball.step", {-20, -20, -10, 20, 20, 20}).contains("only just touches the box's side at z = -10"));
    // Right outside, inside the part, and a block from wall to wall.
    CHECK(refused("box.step", {20, -10, -10, 40, 30, 40}).contains("does not reach into the box"));
    CHECK(refused("box.step", {2, 2, 2, 8, 8, 8}).contains("fills the box"));
    CHECK(refused("box.step", {-10, 0, 0, 20, 20, 30}).contains("splits the fluid in 2"));
    // Inside out, and not six numbers.
    CHECK(refused("box.step", {20, -10, -10, -10, 30, 40}).contains("x0 < x1"));
    CHECK(refused("box.step", {-10, -10, -10, 20, 30}).contains("six"));
}

CASE(touching_parts_are_not_yet_taken_out_of_a_fluid)
{
    // Their shared face would be inside the part, with no fluid on either
    // side; until that is handled, said rather than guessed.
    QString error;
    meshAround("twoboxes.step", 5, {-10, -10, -10, 30, 20, 20}, &error);
    CHECK(error.contains("touch"));
}

// GF_MESH_TRACE follows Netgen's stages for a mesh of tetrahedra; with a
// core of cubes it had meshed without the core, and said there was one
// (review 2026-11-28). An environment variable must not change the mesh:
// refused.
CASE(tracing_a_core_of_cubes_is_refused)
{
    qputenv("GF_MESH_TRACE", "1");
    Recipe r{5, 1};
    r.hexCore = 2.5;
    QString error;
    const ResultsSeries m = meshStep(QString(GF_FIXTURES) + "/step/box.step", r, &error);
    qunsetenv("GF_MESH_TRACE");
    CHECK(m.points.empty());
    CHECK(error == "GF_MESH_TRACE follows Netgen's stages for tetrahedra alone; unset it to make a core of cubes");
}

// The same box with its solid the other way round: -6000 mm3, and refused
// (review 2026-12-26). The same faces, by the same numbers.
CASE(a_solid_inside_out_is_turned_and_said)
{
    QString error;
    const ResultsSeries turned = meshStep(QString(GF_FIXTURES) + "/step/turnedbox.brep", Recipe{5, 1}, &error);
    CHECK(error.isEmpty() && grid(turned));
    const ResultsSeries box = meshStep(QString(GF_FIXTURES) + "/freecad/box.brep", Recipe{5, 1}, &error);
    for (int f = 1; f <= 6; ++f) {
        const auto a = faceSignature(turned, f), b = faceSignature(box, f);
        CHECK(a && b && gf::core::sameFace(*b, *a));
    }
    const auto solid = solidSignature(turned, 1);
    CHECK(solid && std::abs(solid->volume - 6000) < 1e-9);
    CHECK(turned.provenance.contains("turned: 1 solid of turnedbox.brep inside out, the faces now looking out"));
    CHECK(box.provenance.filter("turned: ").isEmpty());
}

CASE(a_brep_from_freecad_is_meshed_as_its_step)
{
    // The box written by FreeCAD's exportBrep (fixtures/freecad/box.brep):
    // the same six faces as box.step, the same numbers, and its solid's
    // volume and centre, known: 6000 mm3 at (5, 10, 15).
    QString error;
    const ResultsSeries brep =
        meshStep(QString(GF_FIXTURES) + "/freecad/box.brep", Recipe{5, 1}, &error);
    CHECK(error.isEmpty() && grid(brep));
    const ResultsSeries step = mesh("box.step", 5, 1);
    for (int f = 1; f <= 6; ++f) {
        const auto a = faceSignature(brep, f), b = faceSignature(step, f);
        CHECK(a && b && gf::core::sameFace(*b, *a));
    }
    CHECK(brep.provenance.contains("source: box.brep"));
    const auto solid = solidSignature(brep, 1);
    CHECK(solid && std::abs(solid->volume - 6000) < 1e-9);
    CHECK(solid && std::abs(solid->centre[0] - 5) < 1e-9 && std::abs(solid->centre[1] - 10) < 1e-9
          && std::abs(solid->centre[2] - 15) < 1e-9);
    CHECK(!solidSignature(brep, 2));
    // Two cubes side by side: each its own, in the file's order.
    const ResultsSeries two = mesh("twoboxes.step", 5, 1);
    const auto one = solidSignature(two, 1), other = solidSignature(two, 2);
    CHECK(one && other && std::abs(one->volume - 1000) < 1e-9 && std::abs(other->volume - 1000) < 1e-9);
    CHECK(one && other && std::abs(one->centre[0] - 5) < 1e-9 && std::abs(other->centre[0] - 15) < 1e-9);
}

CASE(a_mesh_size_is_suggested_from_the_parts_size)
{
    // A twenty-fifth of the bounding box's diagonal, rounded down to 1, 2
    // or 5 times a power of ten: the box's diagonal is sqrt(10^2 + 20^2 +
    // 30^2) = 37.4, a 25th 1.5, so 1; the dogbone's sqrt(150^2 + 20^2 +
    // 4^2) = 151.4, a 25th 6.06, so 5.
    QString error;
    CHECK(suggestedSize(QString(GF_FIXTURES) + "/freecad/box.brep", &error) == 1 && error.isEmpty());
    CHECK(suggestedSize(QString(GF_FIXTURES) + "/step/dogbone.step", &error) == 5 && error.isEmpty());
    CHECK(suggestedSize(QString(GF_FIXTURES) + "/step/none.step", &error) == 0 && !error.isEmpty());
}

CASE(touching_solids_share_their_nodes_where_they_touch)
{
    // The two boxes touch at x = 10: one face, meshed once, its nodes
    // in both solids. No two nodes anywhere at the same place.
    for (int order : {1, 2}) {
        const ResultsSeries s = mesh("twoboxes.step", 2, order);
        vtkUnstructuredGrid *g = grid(s);
        CHECK(g);
        if (!g)
            continue;
        std::set<std::array<double, 3>> places;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p)
            places.insert(point(g, p));
        CHECK(static_cast<vtkIdType>(places.size()) == g->GetNumberOfPoints());
        CHECK(relative(enclosedVolume(g), 2000) < 1e-12);
        CHECK(misplacedCells(g) == 0);
        const NamedSet *one = setOf(s, "Solid1", true), *two = setOf(s, "Solid2", true);
        CHECK(one && two);
        if (!one || !two)
            continue;
        std::vector<vtkIdType> both;
        std::set_intersection(one->members.begin(), one->members.end(), two->members.begin(),
                              two->members.end(), std::back_inserter(both));
        CHECK(both.size() > 10);
        bool onContact = true;
        for (vtkIdType p : both)
            onContact = onContact && std::abs(point(g, p)[0] - 10) < 1e-12;
        CHECK(onContact);
    }
}

CASE(touching_solids_kept_apart_have_a_face_and_nodes_each_where_they_touch)
{
    // For contact: the two boxes meshed as they are, not joined. Twelve
    // faces, two of them at x = 10 (one each), and no node in both
    // solids; the same places twice on the contact face.
    for (int order : {1, 2}) {
        Recipe recipe{2, order};
        recipe.apart = true;
        QString error;
        const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/twoboxes.step", recipe, &error);
        CHECK(error.isEmpty());
        vtkUnstructuredGrid *g = grid(s);
        CHECK(g);
        if (!g)
            continue;
        CHECK(setOf(s, "Face12", true) && !setOf(s, "Face13", true));
        CHECK(relative(enclosedVolume(g), 2000) < 1e-12);
        CHECK(misplacedCells(g) == 0);
        const NamedSet *one = setOf(s, "Solid1", true), *two = setOf(s, "Solid2", true);
        CHECK(one && two);
        if (!one || !two)
            continue;
        std::vector<vtkIdType> both;
        std::set_intersection(one->members.begin(), one->members.end(), two->members.begin(),
                              two->members.end(), std::back_inserter(both));
        CHECK(both.empty());
        CHECK(one->members.size() + two->members.size() == static_cast<size_t>(g->GetNumberOfPoints()));
        std::vector<int> contact;
        for (int f = 1; f <= 12; ++f) {
            const NamedSet *face = setOf(s, QString("Face%1").arg(f), true);
            bool on = face && !face->members.empty();
            for (vtkIdType p : face ? face->members : std::vector<vtkIdType>{})
                on = on && std::abs(point(g, p)[0] - 10) < 1e-12;
            if (on)
                contact.push_back(f);
        }
        CHECK(contact.size() == 2);
        if (contact.size() != 2)
            continue;
        const NamedSet *a = setOf(s, QString("Face%1").arg(contact[0]), true);
        const NamedSet *b = setOf(s, QString("Face%1").arg(contact[1]), true);
        std::set<vtkIdType> inOne(one->members.begin(), one->members.end());
        CHECK(std::all_of(a->members.begin(), a->members.end(), [&](vtkIdType p) { return inOne.count(p); }));
        CHECK(std::none_of(b->members.begin(), b->members.end(), [&](vtkIdType p) { return inOne.count(p); }));
    }
    // Overlapping solids are still refused, apart or not.
    Recipe recipe{2, 1};
    recipe.apart = true;
    QString error;
    meshStep(QString(GF_FIXTURES) + "/step/overlapping.step", recipe, &error);
    CHECK(error.startsWith("solids 1 and 2 of overlapping.step overlap"));
    // From the study's mesh step.
    CHECK(recipeFrom(QJsonObject{{"maxSize", 2}, {"apart", true}}).apart);
    CHECK(!recipeFrom(QJsonObject{{"maxSize", 2}}).apart);
}

CASE(the_face_two_solids_share_is_one_face_set)
{
    const ResultsSeries s = mesh("twoboxes.step", 2, 1);
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    // Twelve faces in the file, eleven once joined.
    CHECK(setOf(s, "Face11", true) && !setOf(s, "Face12", true));
    int contact = 0;
    for (int f = 1; f <= 11; ++f) {
        const NamedSet *face = setOf(s, QString("Face%1").arg(f), true);
        if (!face || face->members.empty())
            continue;
        bool on = true;
        for (vtkIdType p : face->members)
            on = on && std::abs(point(g, p)[0] - 10) < 1e-12;
        contact += on ? 1 : 0;
    }
    CHECK(contact == 1);
    CHECK(s.provenance.contains("joined: 2 solids, sharing 1 face"));
    CHECK(s.provenance.contains("sets: 2 solids, as element sets and node sets; 11 faces, as node sets"));
}

CASE(overlapping_solids_are_refused_and_named)
{
    QString error;
    const ResultsSeries s = mesh("overlapping.step", 2, 1, &error);
    CHECK(s.points.empty());
    CHECK(error == "solids 1 and 2 of overlapping.step overlap; touching solids are joined, "
                   "overlapping ones are a fault in the geometry");
}

// A solid's surface must close: Netgen given an open one freed memory
// twice and ended the program (2026-11-18), the window with it. The open
// edges are found first, and the faces they border named.
CASE(a_solid_whose_surface_does_not_close_is_refused_naming_the_open_faces)
{
    QString error;
    const ResultsSeries s = mesh("openbox.brep", 3, 1, &error);
    CHECK(s.points.empty());
    CHECK(error == "the surface of openbox.brep does not close: 4 edges border one face only, "
                   "on faces 1, 2, 3 and 4; a solid needs a closed surface (a face missing, or "
                   "two faces that do not meet, in the geometry)");
}

// A seam (a face meeting itself) and a pole (a degenerate edge) border one
// face, and are no opening: a ball's surface closes.
CASE(a_ball_s_seam_and_poles_are_no_opening)
{
    QString error;
    const ResultsSeries s = mesh("ball.step", 3, 1, &error);
    CHECK(error.isEmpty());
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    CHECK(misplacedCells(g) == 0);
    // Measured by the corners: flat faces inside a convex ball, so a
    // little short of it, never more.
    const double v = enclosedVolume(g), ball = 4.0 / 3.0 * M_PI * 1000;
    std::printf("  (ball: %.6g of %.6g)\n", v, ball);
    CHECK(v < ball && relative(v, ball) < 0.05);
}

// A convergence check meshes the same recipe finer by one ratio: every
// size the recipe makes divided by it, the largest element and the
// thin walls' sizes alike (core/Convergence).
CASE(a_recipe_made_finer_divides_every_size_it_makes)
{
    QString e1, e2;
    Recipe halved{6, 1};
    halved.finer = 2;
    const ResultsSeries a = meshStep(QString(GF_FIXTURES) + "/step/box.step", halved, &e1);
    const ResultsSeries b = meshStep(QString(GF_FIXTURES) + "/step/box.step", Recipe{3, 1}, &e2);
    CHECK(e1.isEmpty() && e2.isEmpty());
    CHECK(grid(a) && grid(b));
    if (!grid(a) || !grid(b))
        return;
    CHECK(grid(a)->GetNumberOfPoints() == grid(b)->GetNumberOfPoints());
    CHECK(grid(a)->GetNumberOfCells() == grid(b)->GetNumberOfCells());
    CHECK(a.provenance.contains("recipe: largest element 6, order 1, 2 elements through a wall, every size "
                                "over 2 (finer, for a convergence check)"));
    // The plate's 1.5 mm walls: 0.5 for 2 elements through, over 1.5.
    Recipe plate{5, 1};
    plate.finer = 1.5;
    QString e3;
    const ResultsSeries p = meshStep(QString(GF_FIXTURES) + "/step/plate.step", plate, &e3);
    CHECK(e3.isEmpty());
    CHECK(p.provenance.contains("thin walls: 2 faces 1.5 thick, sized 0.333333 for 2 elements through"));
    // From study.json's parameters too.
    CHECK(recipeFrom(QJsonObject{{"maxSize", 3}, {"finer", 1.5}}).finer == 1.5);
    CHECK(recipeFrom(QJsonObject{{"maxSize", 3}}).finer == 1);
}

// Round parts too: Netgen's own size on a curved face, half its radius,
// stayed as it was, so a convergence check's first two meshes of a pipe were
// as good as one (3462 and 3916 elements), and of a ball were one (106 both).
CASE(a_round_part_made_finer_is_finer)
{
    for (const char *file : {"pipe.step", "ball.step"}) {
        double before = 0;
        for (double finer : {1.0, 1.5, 2.25}) {
            Recipe r{8, 1};
            r.finer = finer;
            QString error;
            const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/" + file, r, &error);
            CHECK(grid(s));
            if (!grid(s))
                break;
            const double elements = double(grid(s)->GetNumberOfCells());
            std::printf("  (%s, finer %g: %g elements)\n", file, finer, elements);
            // The element sizes' ratio, 1.5 if evenly refined.
            CHECK(before == 0 || std::cbrt(elements / before) > 1.2);
            before = elements;
        }
    }
}

// A finer size on chosen faces (a group's, study.json's "refine"): the
// face and the solid under it meshed at that size, the rest as before.
// The box's x = 0 and x = 10 faces are alike, 20 x 30; one asked for 1.
CASE(a_face_can_be_meshed_finer_than_the_rest)
{
    Recipe recipe{5, 1};
    recipe.faceSizes = {{1, 1.0}};
    QString error;
    const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/box.step", recipe, &error);
    CHECK(error.isEmpty());
    const NamedSet *fine = setOf(s, "Face1", true), *plain = setOf(s, "Face2", true);
    CHECK(fine && plain);
    if (!fine || !plain)
        return;
    std::printf("  (face 1: %zu nodes, face 2: %zu)\n", fine->members.size(), plain->members.size());
    // At 1, a 20 x 30 face holds some 600 + nodes; at 5, some 30.
    CHECK(fine->members.size() > 400);
    CHECK(plain->members.size() < 80);
    CHECK(s.provenance.contains("finer faces: face 1 at 1"));
    CHECK(misplacedCells(grid(s)) == 0);
    // From the parameters, as the window and gf-study resolve them.
    const Recipe read = recipeFrom(QJsonObject{{"maxSize", 5}, {"faceSizes", QJsonArray{QJsonArray{1, 1.0}, QJsonArray{3, 0.5}}}});
    CHECK(read.faceSizes.size() == 2 && read.faceSizes.at(1) == 1.0 && read.faceSizes.at(3) == 0.5);
}

// A finer size for chosen solids (a group of solids in study.json's
// "refine"): the whole solid at that size, inside as well as on its
// faces. Netgen's size per solid reached the faces only, for a part of
// one solid and the last of several (its MaxHDomain counted domains from
// 0, and one domain skipped it): the box at 10, asked 2, came out with
// 3636 tetrahedra against 4729 at 2 throughout (2026-12-10). Our Netgen
// fork applies it inside: 4660.
CASE(a_solid_can_be_meshed_finer_than_the_rest)
{
    QString error;
    auto cellsOf = [](const ResultsSeries &s, const char *name) {
        const NamedSet *set = setOf(s, name, false);
        return set ? set->members.size() : size_t(0);
    };
    // The two boxes at 5, the second asked for 1: the second as at 1
    // throughout, the first far coarser.
    Recipe recipe{5, 1};
    recipe.solidSizes = {{2, 1.0}};
    const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/twoboxes.step", recipe, &error);
    const ResultsSeries all = meshStep(QString(GF_FIXTURES) + "/step/twoboxes.step", Recipe{1, 1}, &error);
    CHECK(error.isEmpty());
    const size_t first = cellsOf(s, "Solid1"), second = cellsOf(s, "Solid2"), atOne = cellsOf(all, "Solid2");
    std::printf("  (two boxes at 5, the second asked 1: %zu and %zu tetrahedra; the second at 1 throughout: %zu)\n",
                first, second, atOne);
    CHECK(second >= 0.92 * double(atOne) && first < second / 2);
    CHECK(s.provenance.contains("finer solids: solid 2 at 1"));
    CHECK(misplacedCells(grid(s)) == 0);
    // A part of one solid: the box at 10, asked 2.
    Recipe one{10, 1};
    one.solidSizes = {{1, 2.0}};
    const ResultsSeries box = meshStep(QString(GF_FIXTURES) + "/step/box.step", one, &error);
    const ResultsSeries atTwo = meshStep(QString(GF_FIXTURES) + "/step/box.step", Recipe{2, 1}, &error);
    CHECK(error.isEmpty());
    const size_t asked = cellsOf(box, "Solid1"), plain = cellsOf(atTwo, "Solid1");
    std::printf("  (the box at 10, asked 2: %zu tetrahedra; at 2 throughout: %zu)\n", asked, plain);
    CHECK(asked >= 0.95 * double(plain));
    // Faults: a solid the part does not have, a size not above 0.
    Recipe bad{5, 1};
    bad.solidSizes = {{3, 1.0}};
    CHECK(meshStep(QString(GF_FIXTURES) + "/step/twoboxes.step", bad, &error).points.empty());
    CHECK(error == "the recipe asks a size for solid 3, and twoboxes.step has solids 1 to 2");
    bad.solidSizes = {{1, 0.0}};
    CHECK(meshStep(QString(GF_FIXTURES) + "/step/twoboxes.step", bad, &error).points.empty());
    CHECK(error == "the recipe asks a size of 0 for solid 1; a size is above 0");
    // From the parameters, as the window and gf-study resolve them.
    const Recipe read = recipeFrom(QJsonObject{{"maxSize", 5}, {"solidSizes", QJsonArray() << QJsonArray{2, 1.0}}});
    CHECK(read.solidSizes.size() == 1 && read.solidSizes.at(2) == 1.0);
}

// A size in a region of space, whatever faces are there (a weld, a
// notch's tip, a hole's surroundings): the elements in it at that size,
// grading out to the rest. The box is 10 x 20 x 30; a ball of radius 3 at
// its middle touches no face, so only Netgen's volume meshing can honour
// it, and a slab at its z = 0 end holds the end face and four sides' ends.
CASE(a_region_of_space_is_meshed_at_its_own_size)
{
    Recipe recipe{5, 1};
    recipe.regions = {{"ball", {5, 10, 15, 3}, 0.75}, {"box", {0, 0, 0, 10, 20, 4}, 1}};
    QString error;
    const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/box.step", recipe, &error);
    CHECK(error.isEmpty());
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    // Each tetrahedron's mean edge, gathered by where its centre is.
    auto meanEdge = [&](const std::function<bool(const std::array<double, 3> &)> &where, int *count) {
        double sum = 0;
        int n = 0;
        for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
            vtkIdType np;
            const vtkIdType *pts;
            g->GetCellPoints(c, np, pts);
            std::array<std::array<double, 3>, 4> p;
            std::array<double, 3> mid{0, 0, 0};
            for (int k = 0; k < 4; ++k) {
                p[k] = point(g, pts[k]);
                for (int d = 0; d < 3; ++d)
                    mid[d] += p[k][d] / 4;
            }
            if (!where(mid))
                continue;
            for (int a = 0; a < 4; ++a)
                for (int b = a + 1; b < 4; ++b)
                    sum += std::sqrt((p[a][0] - p[b][0]) * (p[a][0] - p[b][0]) + (p[a][1] - p[b][1]) * (p[a][1] - p[b][1])
                                     + (p[a][2] - p[b][2]) * (p[a][2] - p[b][2]))
                           / 6;
            ++n;
        }
        *count = n;
        return n ? sum / n : 0.0;
    };
    int inBall = 0, inSlab = 0, far = 0;
    const double ball = meanEdge([](const auto &m) {
        return (m[0] - 5) * (m[0] - 5) + (m[1] - 10) * (m[1] - 10) + (m[2] - 15) * (m[2] - 15) < 2.5 * 2.5;
    }, &inBall);
    const double slab = meanEdge([](const auto &m) { return m[2] < 3.5; }, &inSlab);
    const double rest = meanEdge([](const auto &m) { return m[2] > 25; }, &far);
    std::printf("  (mean edge: ball %.3f over %d, slab %.3f over %d, far end %.3f over %d)\n", ball, inBall, slab, inSlab,
                rest, far);
    // Netgen's edges come out longer than the size asked: the whole box
    // at 0.75 gave a mean edge of 0.99 (2026-12-09). Without the regions,
    // no tetrahedron's centre was in the ball, and the slab's mean 6.4.
    CHECK(inBall > 100 && ball < 0.75 * 1.35);
    CHECK(inSlab > 500 && slab < 1.0 * 1.35);
    CHECK(far > 0 && rest > 3);
    CHECK(misplacedCells(g) == 0);
    CHECK(s.provenance.contains("finer regions: a ball at (5, 10, 15) of radius 3 at 0.75, a box from (0, 0, 0) to "
                                "(10, 20, 4) at 1"));
}

// Netgen puts a quadratic element's middle nodes on the geometry, and on
// a slender ring that folded one (2026-12-09: at sizes 3, 5 and 8, with
// thin walls handled); ccx would refuse it. The mesher mends it: middle
// nodes inside the part go straight first, which costs the geometry
// nothing; then those on its surface are drawn towards straight, no
// further than needed, and the provenance says how far off the surface
// that left them.
CASE(a_quadratic_mesh_of_a_slender_ring_has_no_folded_element)
{
    // At 3, its tube sized as a thin wall; at 5 with no thin walls, coarser.
    for (int throughWall : {2, 0}) {
        const double size = throughWall ? 3 : 5;
        Recipe recipe{size, 2};
        recipe.throughWall = throughWall;
        QString error;
        const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/torus.step", recipe, &error);
        CHECK(error.isEmpty());
        vtkUnstructuredGrid *g = grid(s);
        CHECK(g);
        if (!g)
            return;
        const Quality q = measure(g);
        std::printf("  (size %g: %lld tetrahedra, %lld folded)\n", size, q.tetrahedra, q.folded);
        CHECK(q.tetrahedra > 0 && q.folded == 0 && q.inverted == 0);
        // Whether Netgen folds one here differs between machines (none on
        // CI, 2026-12-09); the repair itself is held to hand-made elements
        // in test_second_order_repair. Said once, when it is.
        const QStringList said = s.provenance.filter("second order:");
        CHECK(said.size() <= 1);
        for (const QString &line : said)
            std::printf("  (%s)\n", qPrintable(line));
        // How far off the surface: a fraction of the ring's 1.2 radius.
        static const QRegularExpression off("moved at most ([0-9.e+-]+) from the geometry");
        const auto m = said.isEmpty() ? QRegularExpressionMatch() : off.match(said.front());
        CHECK(!m.hasMatch() || m.captured(1).toDouble() < 0.12);
    }
    // A mesh that folds nothing is left as Netgen made it, and says nothing.
    QString error;
    const ResultsSeries box = meshStep(QString(GF_FIXTURES) + "/step/box.step", Recipe{5, 2}, &error);
    CHECK(error.isEmpty() && box.provenance.filter("second order:").isEmpty());
}

// When Netgen cannot fill a part it says only that it failed. A thin
// spherical shell meshed coarsely, with nothing added through its wall:
// the two spheres' triangles pass through each other, and the volume
// cannot be filled. The faces are named, and what keeps them apart.
CASE(a_mesh_that_fails_names_the_faces_that_cross)
{
    Recipe recipe{5, 1};
    recipe.throughWall = 0;
    QString error;
    // Netgen's own lines (its intersecting elements, by number) stay off
    // the terminal: the reason is said once, in GridForge's words.
    QTemporaryDir dir;
    const QString said = dir.filePath("said.txt");
    std::fflush(stdout);
    std::fflush(stderr);
    const int out = fdDup(1), err = fdDup(2), to = fdOpenWritable(qPrintable(said));
    fdDup2(to, 1);
    fdDup2(to, 2);
    const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/shell.step", recipe, &error);
    std::cout.flush();
    std::fflush(stdout);
    std::fflush(stderr);
    fdDup2(out, 1);
    fdDup2(err, 2);
    fdClose(to);
    fdClose(out);
    fdClose(err);
    QFile f(said);
    CHECK(f.open(QIODevice::ReadOnly));
    const QByteArray printed = f.readAll();
    if (!printed.isEmpty())
        std::printf("  (printed: %s)\n", printed.left(200).constData());
    CHECK(printed.isEmpty());
    std::printf("  (%s)\n", qPrintable(error));
    CHECK(s.points.empty());
    CHECK(error == "Netgen could not mesh shell.step: the triangles of faces 1 and 2 pass through each other, "
                   "where the part is thinner than they are wide; a smaller size there (refine, regions) or "
                   "elements through thin walls (throughWall) keeps them apart");
}

// A recipe made in code, not read from a study, is held to the same: a
// region the mesher cannot place is refused, not skipped.
CASE(a_region_the_mesher_cannot_place_is_refused)
{
    Recipe recipe{5, 1};
    recipe.regions = {{"ball", {5, 10, 15, 3}, 0.75}, {"ball", {5, 10, 15}, 1}};
    QString error;
    meshStep(QString(GF_FIXTURES) + "/step/box.step", recipe, &error);
    CHECK(error == "the recipe's region 2: a ball is 4 numbers, its centre x, y, z and its radius above 0");
    recipe.regions = {{"box", {0, 0, 0, 10, 20, 4}, 0}};
    meshStep(QString(GF_FIXTURES) + "/step/box.step", recipe, &error);
    CHECK(error == "the recipe's region 1: its size is 0; a size is above 0");
}

// The size a region asks at a point: its own inside, growing by the
// grading with the distance outside, so that a sampler far off is led
// to it; the smallest over the regions; none (infinity) without any.
CASE(a_regions_size_grows_with_the_distance_from_it)
{
    const std::vector<SizeRegion> regions = {{"ball", {0, 0, 0, 1}, 0.5}, {"box", {10, 0, 0, 12, 2, 2}, 2}};
    CHECK(sizeAt(regions, 1, 0.3, {0, 0, 0.5}) == 0.5);
    CHECK(std::abs(sizeAt(regions, 1, 0.3, {0, 0, 3}) - (0.5 + 0.3 * 2)) < 1e-12);
    CHECK(sizeAt(regions, 1, 0.3, {11, 1, 1}) == 2);
    // 1 from the box's x = 12 face: 2 + 0.3; from the ball, 12: 0.5 + 3.6.
    CHECK(std::abs(sizeAt(regions, 1, 0.3, {13, 1, 1}) - 2.3) < 1e-12);
    // finer divides the sizes, not the distances.
    CHECK(std::abs(sizeAt(regions, 2, 0.3, {0, 0, 3}) - (0.25 + 0.3 * 2)) < 1e-12);
    CHECK(std::isinf(sizeAt({}, 1, 0.3, {0, 0, 0})));
}

CASE(each_face_of_the_geometry_is_a_node_set_on_that_face)
{
    const ResultsSeries s = mesh("box.step", 3, 1);
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    // OpenCASCADE's order of the box's faces, as Gmsh 4.14 lists them from
    // the same file: x = 0, x = 10, y = 0, y = 20, z = 0, z = 30.
    const std::pair<int, double> planes[6] = {{0, 0}, {0, 10}, {1, 0}, {1, 20}, {2, 0}, {2, 30}};
    std::set<vtkIdType> all;
    for (int f = 0; f < 6; ++f) {
        const NamedSet *face = setOf(s, QString("Face%1").arg(f + 1), true);
        CHECK(face && face->members.size() > 3);
        if (!face)
            continue;
        bool on = true;
        for (vtkIdType p : face->members)
            on = on && std::abs(point(g, p)[planes[f].first] - planes[f].second) < 1e-12;
        CHECK(on);
        all.insert(face->members.begin(), face->members.end());
    }
    CHECK(!setOf(s, "Face7", true));
    // Together they hold every node on the outside.
    int outside = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = point(g, p);
        outside += (x[0] == 0 || x[0] == 10 || x[1] == 0 || x[1] == 20 || x[2] == 0 || x[2] == 30) ? 1 : 0;
    }
    CHECK(static_cast<int>(all.size()) == outside);
}

CASE(the_same_geometry_and_recipe_give_the_same_mesh)
{
    const ResultsSeries a = mesh("dogbone.step", 2, 2), b = mesh("dogbone.step", 2, 2);
    vtkUnstructuredGrid *ga = grid(a), *gb = grid(b);
    CHECK(ga && gb);
    if (!ga || !gb)
        return;
    CHECK(allCellsAre(ga, VTK_QUADRATIC_TETRA) && allCellsAre(gb, VTK_QUADRATIC_TETRA));
    if (!allCellsAre(ga, VTK_QUADRATIC_TETRA) || !allCellsAre(gb, VTK_QUADRATIC_TETRA))
        return;
    CHECK(ga->GetNumberOfPoints() == gb->GetNumberOfPoints());
    CHECK(ga->GetNumberOfCells() == gb->GetNumberOfCells());
    bool same = ga->GetNumberOfPoints() == gb->GetNumberOfPoints()
                && ga->GetNumberOfCells() == gb->GetNumberOfCells();
    for (vtkIdType p = 0; same && p < ga->GetNumberOfPoints(); ++p)
        same = point(ga, p) == point(gb, p);  // bit for bit
    for (vtkIdType c = 0; same && c < ga->GetNumberOfCells(); ++c)
        for (int k = 0; k < 10 && same; ++k)
            same = ga->GetCell(c)->GetPointId(k) == gb->GetCell(c)->GetPointId(k);
    CHECK(same);
}

CASE(meshing_on_two_threads_at_once_is_safe)
{
    // Netgen keeps global state: two meshings at once (a window meshing
    // while another opens) must neither crash nor differ from one alone.
    const ResultsSeries alone = mesh("dogbone.step", 2, 2);
    ResultsSeries a, b;
    std::thread one([&] { a = mesh("dogbone.step", 2, 2); });
    std::thread two([&] { b = mesh("dogbone.step", 2, 2); });
    one.join();
    two.join();
    vtkUnstructuredGrid *g = grid(alone), *ga = grid(a), *gb = grid(b);
    CHECK(g && ga && gb);
    if (!g || !ga || !gb)
        return;
    CHECK(ga->GetNumberOfCells() == g->GetNumberOfCells() && gb->GetNumberOfCells() == g->GetNumberOfCells());
    CHECK(ga->GetNumberOfPoints() == g->GetNumberOfPoints() && gb->GetNumberOfPoints() == g->GetNumberOfPoints());
}

CASE(the_provenance_names_the_engine_the_recipe_and_the_source)
{
    const ResultsSeries s = mesh("box.step", 3, 2);
    const QString all = s.provenance.join('\n');
    CHECK(engine().startsWith("Netgen "));
    CHECK(engine().contains("github.com/katalystnord/netgen at "));
    CHECK(s.provenance.contains("mesher: " + engine()));
    CHECK(s.provenance.contains("source: box.step"));
    CHECK(s.provenance.contains("recipe: largest element 3, order 2, 2 elements through a wall"));
    // Every Netgen setting the mesh depends on, as it was used: set by
    // GridForge, not left to Netgen's defaults, which may move between
    // versions (docs/survey/netgen-review.md, item 4).
    CHECK(s.provenance.contains("settings: grading 0.3, curvature safety 2, segments per edge 1, smallest element 0, "
                                "close edges off, surface optimisation smcmSmcmSmcm x3, volume optimisation "
                                "cmdDmustm x3, 4 threads"));
    // The geometry kernel, whose own triangulation sizes curved faces.
    CHECK(all.contains(QRegularExpression("geometry kernel: OpenCASCADE \\d+\\.\\d+\\.\\d+")));
    CHECK(all.contains(QRegularExpression("model: \\d+ quadratic tetrahedra, \\d+ nodes")));
    CHECK(s.provenance.contains("node order: Netgen's, put into VTK's by GridForge"));
    CHECK(s.provenance.contains("sets: 1 solid, as an element set and a node set; 6 faces, as node sets"));
    // On the grid too, for ParaView.
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g && g->GetFieldData()->GetAbstractArray("provenance"));
}

CASE(a_missing_file_is_said_and_nothing_is_made)
{
    QString error;
    const ResultsSeries s = mesh("no-such.step", 3, 1, &error);
    CHECK(s.points.empty());
    CHECK(error.contains("no-such.step"));
}

CASE(a_recipe_without_a_size_is_refused)
{
    QString error;
    const ResultsSeries s = mesh("box.step", 0, 1, &error);
    CHECK(s.points.empty());
    CHECK(error == "the recipe has no largest element size");
}

CASE(a_recipe_asking_for_hexahedra_is_refused_by_name)
{
    // gf_mesh makes tetrahedra; hexahedra are the Gmsh toolkit's. Asked
    // for, they are refused, not quietly made tetrahedra.
    Recipe recipe{5, 1};
    recipe.elements = "hexahedra";
    QString error;
    CHECK(meshStep(QString(GF_FIXTURES) + "/step/box.step", recipe, &error).points.empty());
    CHECK(error == "the recipe asks for hexahedra; GridForge's mesher makes tetrahedra (Gmsh, a mesh toolkit, "
                   "makes hexahedra)");
    CHECK(recipeFrom(QJsonObject{{"maxSize", 5}, {"elements", "hexahedra"}}).elements == "hexahedra");
    CHECK(recipeFrom(QJsonObject{{"maxSize", 5}}).elements == "tetrahedra");
}

CASE(an_order_other_than_1_or_2_is_refused)
{
    QString error;
    const ResultsSeries s = mesh("box.step", 3, 3, &error);
    CHECK(s.points.empty());
    CHECK(error == "the recipe's order is 3; only 1 and 2 are made");
}

// The geometry as another mesher is handed it (a mesh toolkit's job,
// toolkits spec section 4): the shape as gf_mesh would mesh it and every
// face, edge and solid numbered as gf_mesh numbers them, so a mesh made
// elsewhere can be named as gf_mesh's is. Held to what meshStep says of
// the same geometry.
QJsonObject mesherGeometry(const char *step, bool apart, QString *error, QString *brep = nullptr)
{
    static QTemporaryDir dir;
    const QString folder = dir.filePath(QString("%1-%2").arg(step).arg(apart));
    QDir().mkpath(folder);
    Recipe recipe{5, 1};
    recipe.apart = apart;
    if (!writeMesherGeometry(QString(GF_FIXTURES) + "/step/" + step, recipe, folder, error))
        return {};
    if (brep)
        *brep = folder + "/part.brep";
    QFile f(folder + "/geometry.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

CASE(another_mesher_is_handed_every_face_edge_and_solid_numbered_as_gf_mesh_numbers_them)
{
    for (const char *step : {"box.step", "boxhole.step", "twoboxes.step"}) {
        QString error, brep;
        const QJsonObject g = mesherGeometry(step, false, &error, &brep);
        CHECK(error.isEmpty());
        if (!error.isEmpty())
            std::printf("  (%s: %s)\n", step, qPrintable(error));
        CHECK(g["format"].toString() == "gridforge-geometry" && g["version"].toString() == "1.0");
        CHECK(g["source"].toString() == step);
        CHECK(QFileInfo(brep).size() > 0);
        const ResultsSeries mesh = meshStep(QString(GF_FIXTURES) + "/step/" + step, {5, 1}, &error);
        vtkFieldData *fd = mesh.points.empty() ? nullptr : mesh.points.front().grid->GetFieldData();
        CHECK(fd);
        if (!fd)
            continue;
        const QJsonArray faces = g["faces"].toArray(), edges = g["edges"].toArray(), solids = g["solids"].toArray();
        CHECK(faces.size() == fd->GetArray("face area")->GetNumberOfTuples());
        for (int f = 0; f < faces.size(); ++f) {
            const auto sig = faceSignature(mesh, f + 1);
            const QJsonObject j = faces[f].toObject();
            const QJsonArray c = j["centre"].toArray();
            CHECK(sig && j["kind"].toString() == sig->kind && j["area"].toDouble() == sig->area
                  && c.size() == 3 && c[0].toDouble() == sig->centre[0] && c[1].toDouble() == sig->centre[1]
                  && c[2].toDouble() == sig->centre[2]);
            CHECK(j["thickness"].toDouble() == fd->GetArray("face thickness")->GetTuple1(f));
        }
        vtkDataArray *ends = fd->GetArray("edge ends"), *straight = fd->GetArray("edge straight");
        CHECK(edges.size() == ends->GetNumberOfTuples());
        for (int e = 0; e < edges.size(); ++e) {
            const QJsonArray je = edges[e].toObject()["ends"].toArray();
            bool same = je.size() == 6;
            for (int k = 0; same && k < 6; ++k)
                same = je[k].toDouble() == ends->GetComponent(e, k);
            CHECK(same && edges[e].toObject()["straight"].toBool() == (straight->GetTuple1(e) != 0));
        }
        CHECK(solids.size() == fd->GetArray("solid volume")->GetNumberOfTuples());
        for (int k = 0; k < solids.size(); ++k) {
            const auto sig = solidSignature(mesh, k + 1);
            CHECK(sig && solids[k].toObject()["volume"].toDouble() == sig->volume);
        }
    }
}

CASE(another_mesher_is_told_which_solids_own_each_face_and_which_faces_each_edge)
{
    // So that faces alike in every measure (two solids kept apart, where
    // they touch) can be told apart by their owners. The two boxes, kept
    // apart: boxes of 10 mm, side by side along x, so the faces at x = 10
    // are two, one of each solid, alike in area and centre.
    QString error;
    const QJsonObject g = mesherGeometry("twoboxes.step", true, &error);
    const QJsonArray faces = g["faces"].toArray(), edges = g["edges"].toArray();
    int atTen = 0;
    std::set<int> owners;
    for (const QJsonValue &f : faces) {
        const QJsonArray solids = f.toObject()["solids"].toArray();
        CHECK(solids.size() == 1);
        if (f.toObject()["centre"].toArray()[0].toDouble() == 10) {
            ++atTen;
            owners.insert(solids[0].toInt());
        }
    }
    CHECK(atTen == 2 && owners == std::set<int>({1, 2}));
    // Joined, the face at x = 10 is one, owned by both.
    const QJsonObject joined = mesherGeometry("twoboxes.step", false, &error);
    int shared = 0;
    for (const QJsonValue &f : joined["faces"].toArray())
        shared += f.toObject()["solids"].toArray().size() == 2 ? 1 : 0;
    CHECK(shared == 1);
    // Every edge of a box: 10 mm long, centred on its middle, between two
    // faces.
    for (const QJsonValue &e : edges) {
        const QJsonObject o = e.toObject();
        const QJsonArray ends = o["ends"].toArray(), c = o["centre"].toArray();
        CHECK(std::abs(o["length"].toDouble() - 10) < 1e-9);
        bool middle = c.size() == 3;
        for (int k = 0; middle && k < 3; ++k)
            middle = std::abs(c[k].toDouble() - (ends[k].toDouble() + ends[k + 3].toDouble()) / 2) < 1e-9;
        CHECK(middle);
        CHECK(o["faces"].toArray().size() == 2);
    }
    CHECK(error.isEmpty());
}

CASE(another_mesher_is_handed_touching_solids_joined_or_apart_as_asked)
{
    // The two boxes share one face when joined (11 faces), each keeps its
    // own when kept apart (12), as gf_mesh meshes them.
    QString error;
    CHECK(mesherGeometry("twoboxes.step", false, &error)["faces"].toArray().size() == 11);
    CHECK(mesherGeometry("twoboxes.step", true, &error)["faces"].toArray().size() == 12);
    CHECK(mesherGeometry("twoboxes.step", true, &error)["apart"].toBool());
    CHECK(error.isEmpty());
    // Overlapping solids are refused as gf_mesh refuses them.
    CHECK(mesherGeometry("overlapping.step", false, &error).isEmpty());
    CHECK(error.contains("overlap"));
}

// A shaft's shoulder of 0.1 mm: Netgen's straight pieces crossed the ring.
CASE(a_shafts_small_shoulder_is_meshed)
{
    const double exact = 23784.53;  // pi (10.5^2 33 + 10.6^2 35)
    for (double size : {8.0, 6.0, 4.0, 2.0}) {
        const ResultsSeries s = mesh("shoulder.step", size, 2);
        vtkUnstructuredGrid *g = grid(s);
        CHECK(g);
        if (!g)
            continue;
        // By its corners, so under the round part's own: 2.9 % at 8 mm.
        CHECK(enclosedVolume(g) < exact && relative(enclosedVolume(g), exact) < 0.03);
        CHECK(g->GetNumberOfCells() < 60000);  // not elements as small as the step
        CHECK(!s.provenance.filter("narrow faces: 1 face, 0.1 across").isEmpty());
    }
    // A shape with none says nothing, and is meshed as it was.
    CHECK(mesh("dogbone.step", 2, 1).provenance.filter("narrow faces").isEmpty());
}

// A coarse round end: putting one folded element's sides straight folds the
// one beside it, so it was left folded, and CalculiX refuses such a mesh.
// 7 of 600 made parts had one (2026-12-24). Each element's Jacobian is
// reckoned here at the points CalculiX takes it at (C3D10's four).
CASE(a_folded_element_is_mended_with_those_around_it)
{
    Recipe r{10, 2};
    r.throughWall = 0;
    QString error;
    const ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/dome.step", r, &error);
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g && error.isEmpty());
    if (!g)
        return;
    std::printf("  (%s)\n", qPrintable(s.provenance.filter("second order").join('\n')));
    CHECK(s.provenance.filter("still folded").isEmpty());
    int folded = 0;
    const double a = 0.1381966011250105, b = 0.5854101966249685;
    vtkNew<vtkGenericCell> cell;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        g->GetCell(c, cell);
        for (const auto &at : {std::array{a, a, a}, std::array{b, a, a}, std::array{a, b, a}, std::array{a, a, b}}) {
            double d[30], J[3][3] = {};
            cell->InterpolateDerivs(at.data(), d);
            for (int k = 0; k < 10; ++k)
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        J[i][j] += d[10 * i + k] * cell->GetPoints()->GetPoint(k)[j];
            folded += vtkMath::Determinant3x3(J) <= 0;
        }
    }
    CHECK(folded == 0);
}

// Two solids with a hair of air between them are not joined, and that is
// said; ones that touch, or stand well apart, are not remarked on.
CASE(solids_that_nearly_touch_are_named)
{
    const QStringList said = mesh("nearly.step", 5, 1).provenance.filter("not joined");
    std::printf("  (%s)\n", qPrintable(said.join('\n')));
    CHECK(said.size() == 1 && said[0].startsWith("not joined: solids 1 and 2 are 0.0001 apart"));
    CHECK(mesh("twoboxes.step", 5, 1).provenance.filter("not joined").isEmpty());
    CHECK(mesh("tworoots.step", 5, 1).provenance.filter("not joined").isEmpty());
}

// A step of 0.0001 mm: Netgen could not cover its sides, went on to the
// volume and ended the program. Said, with what it most likely is.
CASE(a_sliver_of_a_face_is_said_and_never_ends_the_program)
{
    for (double size : {8.0, 6.0, 4.0}) {
        QString error;
        CHECK(!grid(mesh("sliver.step", size, 1, &error)));
        std::printf("  (%s)\n", qPrintable(error));
        CHECK(error.contains("could not be covered with triangles; only 0.0001 across at the narrowest"));
    }
}

// Damaged files (fixtures/damaged): said, where each ended the program.
CASE(a_damaged_file_is_said_and_never_ends_the_program)
{
    const std::vector<std::pair<const char *, const char *>> files = {
        {"missing-direction.step", "is damaged: #"},   {"curve-of-another-kind.step", "is damaged: #"},
        {"wrong-reference.step", "is damaged: #"},     {"index-past-the-end.brep", "OpenCASCADE"},
        {"edge-without-curve.brep", "has no curve"},
    };
    for (const auto &[name, words] : files) {
        const QString path = QString(GF_FIXTURES "/damaged/") + name;
        gf::mesh::Recipe recipe;
        recipe.maxSize = 20;
        QString error;
        gf::mesh::meshStep(path, recipe, &error);
        std::printf("  (%s)\n", qPrintable(error));
        CHECK(error.contains(name) && error.contains(words));
        CHECK(gf::mesh::suggestedSize(path, &error) == 0 && error.contains(name));
        QTemporaryDir out;
        CHECK(!gf::mesh::writeMesherGeometry(path, recipe, out.path(), &error) && error.contains(name));
    }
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
