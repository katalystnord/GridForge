// Wall layers (src/mesh/Layers.h): prisms on chosen walls of GridForge's
// tetrahedra, each wall's coverage said.
//
// By hand, on the 10 x 20 x 30 mm box with layers on its four long sides
// (y = 0, y = 20, z = 0, z = 30: Face3 to Face6), three layers from 0.5 mm
// growing by 1.2, so 0.5 + 0.6 + 0.72 = 1.82 mm in all:
//   the prisms fill the box less the box inside them,
//     10 (20 x 30 - (20 - 2 x 1.82) (30 - 2 x 1.82)) = 1687.504 mm3;
//   every node of the first layer is 0.5 mm from each wall it is on
//   (a corner node from both);
//   the ends (x = 0 and x = 10, without layers) stay flat: the layers end
//   in them;
//   the mesh still fills 6000 mm3, nothing turned over.
// On the plate (20 x 10 x 1.5 mm), layers 0.8 mm thick on its top and
// bottom cannot both fit: each side takes at most four tenths of the
// 1.5 mm, 0.6, and the report says so.

#include "CellChecks.h"
#include "mesh/Dual.h"
#include "mesh/Layers.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"
#include "mesh/Surface.h"

#include <QJsonArray>
#include <QJsonObject>

#include <vtkCellData.h>
#include <vtkGenericCell.h>
#include <vtkPoints.h>
#include <vtkDataArray.h>
#include <vtkPointData.h>
#include <vtkIdList.h>
#include <vtkPolyData.h>
#include <vtkUnstructuredGrid.h>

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

ResultsSeries tetrahedra(const char *step, double size)
{
    QString error;
    ResultsSeries m = meshStep(QString(GF_FIXTURES) + "/step/" + step, {size, 1}, &error);
    if (!error.isEmpty())
        std::printf("  (%s: %s)\n", step, qPrintable(error));
    return m;
}

LayerRecipe boxRecipe()
{
    LayerRecipe r;
    r.walls = {3, 4, 5, 6};
    r.layers = 3;
    r.firstThickness = 0.5;
    r.growth = 1.2;
    return r;
}

const gf::core::NamedSet *nodeSet(const ResultsSeries &m, const QString &name)
{
    for (const gf::core::NamedSet &s : m.sets)
        if (s.nodes && s.name == name)
            return &s;
    return nullptr;
}

} // namespace

CASE(the_layers_on_the_boxs_long_sides_fill_what_the_hand_says)
{
    const ResultsSeries tets = tetrahedra("box.step", 5);
    LayerReport report;
    QString error;
    const ResultsSeries m = addLayers(tets, boxRecipe(), &report, &error);
    CHECK(error.isEmpty() && !m.points.empty());
    if (m.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    vtkUnstructuredGrid *g = m.points.front().grid;
    CHECK(std::abs(boxRecipe().total() - 1.82) < 1e-12);
    vtkDataArray *layer = g->GetCellData()->GetArray("layer");
    CHECK(layer);
    if (!layer)
        return;
    double prisms = 0, all = 0;
    int wedges = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        const double v = gf::test::isoparametricVolume(g, c);
        all += v;
        if (g->GetCellType(c) == VTK_WEDGE) {
            ++wedges;
            prisms += v;
            CHECK(layer->GetTuple1(c) >= 1 && layer->GetTuple1(c) <= 3);
        } else {
            CHECK(g->GetCellType(c) == VTK_TETRA && layer->GetTuple1(c) == 0);
        }
    }
    const double byHand = 10 * (20 * 30 - (20 - 2 * 1.82) * (30 - 2 * 1.82));
    CHECK(std::abs(prisms - byHand) < 1e-9 * byHand);
    CHECK(std::abs(all - 6000) < 1e-9 * 6000);
    CHECK(wedges == report.prisms && wedges > 0 && wedges % 3 == 0);
    // Nothing turned over, the wedges as VTK orders them.
    const Quality q = measure(g);
    CHECK(q.solverReady() && q.notMeasured == 0);
    CHECK(gf::test::misplacedCells(g) == 0);
    // Their own quality (mesh/Quality, 2026-12-11): every layer 1.2 times
    // the one below, as asked, and no step in thickness, nothing thinned.
    CHECK(q.wedges == wedges && q.layered && std::abs(q.minGrowth - 1.2) < 1e-9 && std::abs(q.maxGrowth - 1.2) < 1e-9
          && q.maxStep == 1);
    std::printf("  (box layers: leaning %.2f degrees at most, %.1f times as wide as high at most)\n", q.maxLean,
                q.maxFlatness);
    // Every wall at its full thickness.
    CHECK(report.coverage() == 1 && report.faces.size() == 4 && report.reasons.isEmpty());
    for (const LayerFace &f : report.faces)
        CHECK(f.least == f.asked && f.most == f.asked && std::abs(f.asked - 1.82) < 1e-12);
    std::printf("  (box: %d prisms, %lld tetrahedra)\n", wedges, (long long)(g->GetNumberOfCells() - wedges));
}

// Layers keep the mesh's word on which face each outside side is on
// (core/SideFaces): the walls' sides are where they were, and every side
// it says is said rightly.
CASE(layers_leave_every_outside_side_saying_its_face)
{
    LayerReport report;
    QString error;
    const ResultsSeries m = addLayers(tetrahedra("box.step", 5), boxRecipe(), &report, &error);
    if (m.points.empty())
        return;
    int sides = 0;
    const int unsaid = gf::test::sidesUnsaid(m, &sides);
    std::printf("  (layers: %d of %d outside sides unsaid)\n", unsaid, sides);
    CHECK(unsaid == 0 && sides > 0);
}

CASE(the_first_layer_is_its_thickness_from_every_wall_it_is_on)
{
    LayerReport report;
    QString error;
    const ResultsSeries m = addLayers(tetrahedra("box.step", 5), boxRecipe(), &report, &error);
    if (m.points.empty())
        return;
    vtkUnstructuredGrid *g = m.points.front().grid;
    vtkDataArray *layer = g->GetCellData()->GetArray("layer");
    // Each first-layer prism: its bottom on the wall, its top 0.5 mm in
    // from each wall plane its bottom node is on.
    double worst = 0;
    int seen = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        if (g->GetCellType(c) != VTK_WEDGE || layer->GetTuple1(c) != 1)
            continue;
        vtkIdType n;
        const vtkIdType *p;
        g->GetCellPoints(c, n, p);
        for (int k = 0; k < 3; ++k) {
            double b[3], t[3];
            g->GetPoint(p[k], b);
            g->GetPoint(p[k + 3], t);
            // The walls: y = 0, y = 20, z = 0, z = 30.
            const struct {
                int axis;
                double at, inward;
            } walls[4] = {{1, 0, 1}, {1, 20, -1}, {2, 0, 1}, {2, 30, -1}};
            bool onOne = false;
            for (const auto &w : walls)
                if (std::abs(b[w.axis] - w.at) < 1e-12) {
                    onOne = true;
                    worst = std::max(worst, std::abs((t[w.axis] - w.at) * w.inward - 0.5));
                }
            CHECK(onOne);
            // Not moved along x: the layers' sides end flat in x = 0, 10.
            worst = std::max(worst, std::abs(t[0] - b[0]) * (b[0] == 0 || b[0] == 10 ? 1 : 0));
            ++seen;
        }
    }
    CHECK(seen > 0 && worst < 1e-12);
    if (worst >= 1e-12)
        std::printf("  (off by %.3g)\n", worst);
}

CASE(the_layers_end_flat_in_the_faces_without_them)
{
    LayerReport report;
    QString error;
    const ResultsSeries tets = tetrahedra("box.step", 5);
    const ResultsSeries m = addLayers(tets, boxRecipe(), &report, &error);
    if (m.points.empty())
        return;
    vtkUnstructuredGrid *g = m.points.front().grid;
    // Face1 (x = 0) and Face2 (x = 10): their sets hold the layers' new
    // nodes there too, every one on its plane.
    for (const auto &[name, x] : {std::pair{"Face1", 0.0}, std::pair{"Face2", 10.0}}) {
        const gf::core::NamedSet *before = nodeSet(tets, name), *after = nodeSet(m, name);
        CHECK(before && after && after->members.size() > before->members.size());
        bool flat = after != nullptr;
        for (vtkIdType p : after ? after->members : std::vector<vtkIdType>{})
            flat = flat && std::abs(g->GetPoint(p)[0] - x) < 1e-12;
        CHECK(flat);
    }
    // The outside still the box's: 2200 mm2, each face its own area.
    vtkSmartPointer<vtkPolyData> surface = outerSurface(m);
    vtkDataArray *face = surface->GetCellData()->GetArray("face");
    std::map<int, double> area;
    for (vtkIdType t = 0; t < surface->GetNumberOfCells(); ++t) {
        vtkIdType n;
        const vtkIdType *p;
        surface->GetCellPoints(t, n, p);
        double a[3], b[3], c[3];
        surface->GetPoint(p[0], a);
        surface->GetPoint(p[1], b);
        surface->GetPoint(p[2], c);
        const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        area[int(face->GetTuple1(t))] += 0.5 * std::sqrt(std::pow(u[1] * v[2] - u[2] * v[1], 2)
                                                         + std::pow(u[2] * v[0] - u[0] * v[2], 2)
                                                         + std::pow(u[0] * v[1] - u[1] * v[0], 2));
    }
    const std::map<int, double> byHand = {{1, 600}, {2, 600}, {3, 300}, {4, 300}, {5, 200}, {6, 200}};
    for (const auto &[f, a] : byHand)
        CHECK(std::abs(area[f] - a) < 1e-9 * a);
}

CASE(layers_end_in_a_slanted_face_on_its_plane)
{
    // The slanted block (fixtures/step/README.md): layers on y = 0, y = 20,
    // z = 0 and z = 30 (faces 1, 3, 5, 6), ending in the slant x = 10 + y / 2
    // (face 2), which meets the walls y = 0 and y = 20 at other than a
    // right angle. By hand, with T = 1.82 mm: every node on the slant stays
    // on it; the block still holds 9000 mm3; the prisms hold it less the
    // block inside them, 9000 - (30 - 2T) (300 - 30T).
    LayerRecipe r = boxRecipe();
    r.walls = {1, 3, 5, 6};
    LayerReport report;
    QString error;
    const ResultsSeries m = addLayers(tetrahedra("slanted.step", 5), r, &report, &error);
    CHECK(error.isEmpty() && !m.points.empty());
    if (m.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    vtkUnstructuredGrid *g = m.points.front().grid;
    const gf::core::NamedSet *slant = nodeSet(m, "Face2");
    double off = 0;
    for (vtkIdType p : slant ? slant->members : std::vector<vtkIdType>{}) {
        const double *x = g->GetPoint(p);
        off = std::max(off, std::abs(x[0] - 10 - x[1] / 2));
    }
    CHECK(slant && off < 1e-12 * 20);
    if (off >= 1e-12 * 20)
        std::printf("  (a node %.3g off the slant)\n", off);
    double prisms = 0, all = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        const double v = gf::test::isoparametricVolume(g, c);
        all += v;
        prisms += g->GetCellType(c) == VTK_WEDGE ? v : 0;
    }
    const double T = 1.82, byHand = 9000 - (30 - 2 * T) * (300 - 30 * T);
    std::printf("  (slanted: all %.9f, prisms %.9f, by hand %.9f; coverage %.4f)\n", all, prisms, byHand, report.coverage());
    CHECK(std::abs(all - 9000) < 1e-9 * 9000);
    CHECK(std::abs(prisms - byHand) < 1e-9 * byHand);
    CHECK(measure(g).solverReady() && report.coverage() == 1);
}

CASE(the_layered_mesh_is_a_sound_finite_volume_mesh)
{
    // The tetrahedra and prisms as a polyhedral mesh (mesh/Dual.h,
    // cellsAsPolyMesh): every cell closed and of positive volume, filling
    // the box exactly, each face its patch. On the slanted block the
    // prisms' twisted sides still close, and the block holds 9000 mm3.
    QString error;
    LayerReport report;
    const ResultsSeries box = addLayers(tetrahedra("box.step", 5), boxRecipe(), &report, &error);
    const gf::core::PolyMesh poly = cellsAsPolyMesh(box, &error);
    CHECK(error.isEmpty() && poly.cells == box.points.front().grid->GetNumberOfCells());
    PolyQuality q = measure(poly);
    CHECK(q.sound() && std::abs(q.volume - 6000) < 1e-9 * 6000 && poly.patches.size() == 6);
    const double areas[6] = {600, 600, 300, 300, 200, 200};
    for (size_t p = 0; p < poly.patches.size() && p < 6; ++p)
        CHECK(std::abs(q.patchArea[p] - areas[p]) < 1e-9 * areas[p]);
    LayerRecipe r = boxRecipe();
    r.walls = {1, 3, 5, 6};
    const ResultsSeries slanted = addLayers(tetrahedra("slanted.step", 5), r, &report, &error);
    q = measure(cellsAsPolyMesh(slanted, &error));
    CHECK(error.isEmpty() && q.sound() && std::abs(q.volume - 9000) < 1e-9 * 9000);
    std::printf("  (layered box: non-orthogonality %.1f at most; slanted: %.1f)\n", measure(poly).maxNonOrthogonality,
                q.maxNonOrthogonality);
}

CASE(the_tetrahedras_dual_meets_the_layers_face_to_face)
{
    // Polyhedra inside, at the walls a column of polygonal prisms under
    // each wall node (mesh/Dual.h, dualWithLayers): a cell for each node
    // the tetrahedra have, and one for each wall node and layer; every cell
    // closed, by area and by edge; the box filled exactly, each face its
    // patch; the slanted block (its layers twisting) 9000 mm3.
    QString error;
    LayerReport report;
    const ResultsSeries box = addLayers(tetrahedra("box.step", 5), boxRecipe(), &report, &error);
    const gf::core::PolyMesh poly = dualWithLayers(box, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    vtkUnstructuredGrid *g = box.points.front().grid;
    std::set<vtkIdType> tetNodes, wallNodes;
    vtkDataArray *layer = g->GetCellData()->GetArray("layer");
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        vtkIdType n;
        const vtkIdType *p;
        g->GetCellPoints(c, n, p);
        if (g->GetCellType(c) == VTK_TETRA)
            tetNodes.insert(p, p + n);
        else if (layer->GetTuple1(c) == 1)
            wallNodes.insert(p, p + 3);  // a first layer's base: the wall
    }
    const int prisms = int(wallNodes.size()) * boxRecipe().layers;
    CHECK(poly.cells == int(tetNodes.size()) + prisms);
    PolyQuality q = measure(poly);
    CHECK(q.sound() && std::abs(q.volume - 6000) < 1e-9 * 6000 && poly.patches.size() == 6);
    const double areas[6] = {600, 600, 300, 300, 200, 200};
    for (size_t p = 0; p < poly.patches.size() && p < 6; ++p)
        CHECK(poly.patches[p].name == QString("Face%1").arg(p + 1) && std::abs(q.patchArea[p] - areas[p]) < 1e-9 * areas[p]);
    std::printf("  (box: %d polyhedra and %d prisms in columns; non-orthogonality %.1f at most)\n", int(tetNodes.size()), prisms,
                q.maxNonOrthogonality);
    LayerRecipe r = boxRecipe();
    r.walls = {1, 3, 5, 6};
    const ResultsSeries slanted = addLayers(tetrahedra("slanted.step", 5), r, &report, &error);
    q = measure(dualWithLayers(slanted, &error));
    CHECK(error.isEmpty() && q.sound() && std::abs(q.volume - 9000) < 1e-9 * 9000);
}

// Cell k of the dual is node k's, with layers as without: the results of a
// solve on it go back to the mesh's nodes by number (openfoam/DualResults).
// A layer's cell spans from its node's level to the next one in.
CASE(each_cell_of_the_layered_dual_is_numbered_as_its_node)
{
    QString error;
    LayerReport report;
    const ResultsSeries box = addLayers(tetrahedra("box.step", 5), boxRecipe(), &report, &error);
    const gf::core::PolyMesh poly = dualWithLayers(box, &error);
    vtkUnstructuredGrid *g = box.points.front().grid;
    CHECK(error.isEmpty() && poly.cells == int(g->GetNumberOfPoints()));
    std::vector<std::array<double, 6>> bounds(size_t(poly.cells), {1e9, -1e9, 1e9, -1e9, 1e9, -1e9});
    for (size_t f = 0; f < poly.faces.size(); ++f)
        for (int c : {poly.owner[f], f < poly.neighbour.size() ? poly.neighbour[f] : poly.owner[f]})
            for (int p : poly.faces[f])
                for (size_t k = 0; k < 3; ++k) {
                    auto &b = bounds[size_t(c)];
                    b[2 * k] = std::min(b[2 * k], poly.points[size_t(p)][k]);
                    b[2 * k + 1] = std::max(b[2 * k + 1], poly.points[size_t(p)][k]);
                }
    int outside = 0;
    for (vtkIdType v = 0; v < g->GetNumberOfPoints() && v < poly.cells; ++v) {
        double x[3];
        g->GetPoint(v, x);
        bool in = true;
        for (size_t k = 0; k < 3; ++k)
            in = in && x[k] > bounds[size_t(v)][2 * k] - 1e-9 && x[k] < bounds[size_t(v)][2 * k + 1] + 1e-9;
        outside += !in;
    }
    CHECK(outside == 0);
    std::printf("  (%d of %d nodes outside the cell of their number)\n", outside, poly.cells);
}

CASE(a_thin_plates_layers_take_half_the_room_each_and_say_so)
{
    LayerRecipe r;
    r.walls = {5, 6};  // the plate's bottom (z = 0) and top (z = 1.5)
    r.layers = 2;
    r.firstThickness = 0.4;
    r.growth = 1;  // 0.8 mm in all, asked on both sides of 1.5 mm
    LayerReport report;
    QString error;
    const ResultsSeries m = addLayers(tetrahedra("plate.step", 2), r, &report, &error);
    CHECK(error.isEmpty() && !m.points.empty());
    if (m.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    const Quality q = measure(m.points.front().grid);
    CHECK(q.solverReady());
    // Thinned, every layer alike: the growth as asked (1), and the step
    // between the wall nodes said, at least 1.
    CHECK(q.layered && std::abs(q.minGrowth - 1) < 1e-9 && std::abs(q.maxGrowth - 1) < 1e-9 && q.maxStep >= 1);
    std::printf("  (plate: thickness steps %.2f times at most between neighbouring wall nodes)\n", q.maxStep);
    CHECK(report.faces.size() == 2 && report.coverage() < 1);
    // Four tenths of the 1.5 mm each at most, a fifth left between.
    for (const LayerFace &f : report.faces)
        CHECK(f.most <= 0.6 + 1e-12 && f.least > 0 && f.asked == 0.8);
    CHECK(!report.reasons.isEmpty() && report.reasons.first().contains("the wall opposite is 1.5 mm away"));
    for (const QString &r : report.reasons)
        std::printf("  (%s)\n", qPrintable(r));
    std::printf("  (plate: %s)\n", qPrintable(report.reasons.value(0)));
}

// Two cubes joined at x = 10 (twoboxes.step), layers on the far end
// x = 0 and on both cubes' y = 0 walls, which meet the face between them
// at its rim. The face between two solids is a face without layers: its
// nodes stay in it, so each solid keeps its 1000 mm3 (review 2026-11-28:
// it had moved 0.22 mm, 1009.4 and 990.6 mm3).
CASE(the_face_between_two_solids_stays_where_it_is)
{
    const ResultsSeries tets = tetrahedra("twoboxes.step", 2.5);
    if (tets.points.empty())
        return;
    vtkUnstructuredGrid *g0 = tets.points.front().grid;
    LayerRecipe r;
    r.layers = 3;
    r.firstThickness = 0.3;
    r.growth = 1.2;
    QString between;
    for (const gf::core::NamedSet &s : tets.sets) {
        if (!s.nodes || !s.name.startsWith("Face"))
            continue;
        bool x0 = true, y0 = true, x10 = true;
        for (vtkIdType v : s.members) {
            const double *x = g0->GetPoint(v);
            x0 = x0 && std::abs(x[0]) < 1e-9;
            y0 = y0 && std::abs(x[1]) < 1e-9;
            x10 = x10 && std::abs(x[0] - 10) < 1e-9;
        }
        if (x0 || y0)
            r.walls.push_back(s.name.mid(4).toInt());
        if (x10)
            between = s.name;
    }
    CHECK(r.walls.size() == 3 && !between.isEmpty());
    LayerReport report;
    QString error;
    const ResultsSeries layered = addLayers(tets, r, &report, &error);
    CHECK(error.isEmpty() && !layered.points.empty());
    if (layered.points.empty())
        return;
    vtkUnstructuredGrid *g = layered.points.front().grid;
    double off = 0;
    if (const gf::core::NamedSet *s = nodeSet(layered, between))
        for (vtkIdType v : s->members)
            off = std::max(off, std::abs(g->GetPoint(v)[0] - 10));
    CHECK(off < 1e-9);
    if (off >= 1e-9)
        std::printf("  (the face between moved %.3g mm)\n", off);
    for (const gf::core::NamedSet &s : layered.sets) {
        if (s.nodes || !s.name.startsWith("Solid"))
            continue;
        double volume = 0;
        for (vtkIdType c : s.members)
            volume += gf::test::isoparametricVolume(g, c);
        CHECK(std::abs(volume - 1000) < 1e-9 * 1000);
        if (std::abs(volume - 1000) >= 1e-9 * 1000)
            std::printf("  (%s: %.6f mm3)\n", qPrintable(s.name), volume);
    }
    // And the layers are there: most of the walls got their thickness.
    CHECK(report.coverage() > 0.9);
}

// Review 2026-11-28: giving up, the layers said "even at a hundredth of
// their thickness" after forty cuts of 0.8 each (0.8^40, about 0.00013).
// A tetrahedron turned inside out is never mended by thinner layers: its
// wall nodes are cut every round, and the words say how far.
CASE(layers_that_cannot_fit_say_how_thin_they_were_tried)
{
    ResultsSeries tets = tetrahedra("box.step", 5);
    vtkUnstructuredGrid *g = tets.points.front().grid;
    // One with two nodes on the outside at most, one on a wall: turning it
    // over turns no wall triangle.
    std::set<vtkIdType> onWalls, onOutside;
    for (int f = 1; f <= 6; ++f)
        for (vtkIdType v : nodeSet(tets, QString("Face%1").arg(f))->members) {
            onOutside.insert(v);
            if (f >= 3)
                onWalls.insert(v);
        }
    vtkNew<vtkIdList> ids;
    vtkIdType turned = -1;
    for (vtkIdType c = 0; c < g->GetNumberOfCells() && turned < 0; ++c) {
        g->GetCellPoints(c, ids);
        int outsideOnes = 0, wallOnes = 0;
        for (vtkIdType k = 0; k < 4; ++k) {
            outsideOnes += onOutside.count(ids->GetId(k)) > 0;
            wallOnes += onWalls.count(ids->GetId(k)) > 0;
        }
        if (outsideOnes <= 2 && wallOnes >= 1)
            turned = c;
    }
    CHECK(turned >= 0);
    if (turned < 0)
        return;
    g->GetCellPoints(turned, ids);
    const vtkIdType a = ids->GetId(0), b = ids->GetId(1);
    ids->SetId(0, b);
    ids->SetId(1, a);
    g->ReplaceCell(turned, 4, ids->GetPointer(0));
    LayerReport report;
    QString error;
    CHECK(addLayers(tets, boxRecipe(), &report, &error).points.empty());
    CHECK(error.startsWith("the layers do not fit behind the walls near ("));
    CHECK(error.endsWith(QString("), even thinned to %1 of their thickness").arg(std::pow(0.8, 40), 0, 'g', 2)));
    if (!error.endsWith("0.00013 of their thickness"))
        std::printf("  (%s)\n", qPrintable(error));
}

// The fluid round the box fixture (10 x 20 x 30): a part whose edges turn
// the fluid 270 degrees.
ResultsSeries roundTheBox()
{
    Recipe recipe;
    recipe.maxSize = 5;
    recipe.around = {-15, -15, -15, 55, 45, 35};
    QString error;
    ResultsSeries m = meshStep(QString(GF_FIXTURES) + "/step/box.step", recipe, &error);
    if (!error.isEmpty())
        std::printf("  (round the box: %s)\n", qPrintable(error));
    return m;
}

// Layers on every face of a part with sharp edges: round an edge a wall
// node has a cell on each side, at a corner one on each of its three
// faces, so that none wraps the part; every cell sound, the fluid filled
// (70 x 60 x 50 less 6000 mm3), each face its own area. The further cells
// say whose they are: at each corner two more a layer, at each other node
// of an edge one.
CASE(the_layers_go_round_a_parts_sharp_edges)
{
    QString error;
    LayerReport report;
    LayerRecipe r;
    r.walls = {1, 2, 3, 4, 5, 6};
    r.layers = 3;
    r.firstThickness = 0.3;
    const ResultsSeries m = addLayers(roundTheBox(), r, &report, &error);
    CHECK(error.isEmpty());
    const gf::core::PolyMesh poly = dualWithLayers(m, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty() || m.points.empty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    const PolyQuality q = measure(poly);
    std::printf("  (round the box: %d cells, %zu of them further ones; %s)\n", poly.cells, poly.extraCellNodes.size(),
                qPrintable(q.sound() ? soundness(q) : unsound(q).join("; ")));
    CHECK(q.sound() && std::abs(q.volume - 204000) < 1e-9 * 204000);
    const double areas[6] = {600, 600, 300, 300, 200, 200};
    for (size_t p = 0; p < 6 && p < poly.patches.size(); ++p)
        CHECK(poly.patches[p].name == QString("Face%1").arg(p + 1) && std::abs(q.patchArea[p] - areas[p]) < 1e-9 * areas[p]);
    std::map<vtkIdType, int> on;  // a node of the part -> how many of its faces it is on
    for (int f = 1; f <= 6; ++f)
        for (vtkIdType v : nodeSet(m, QString("Face%1").arg(f))->members)
            ++on[v];
    // At an edge's node a cell in each layer for each wall triangle there.
    size_t further = 0;
    std::map<vtkIdType, int> trianglesAt;
    {
        vtkUnstructuredGrid *grid = m.points.front().grid;
        for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
            vtkIdType n;
            const vtkIdType *p;
            grid->GetCellPoints(c, n, p);
            if (grid->GetCellType(c) == VTK_WEDGE && on.count(p[0]) && on.count(p[1]) && on.count(p[2]))
                for (int k = 0; k < 3; ++k)
                    ++trianglesAt[p[k]];
        }
    }
    for (const auto &[v, faces] : on)
        further += faces > 1 ? size_t(trianglesAt[v] - 1) * 3 : 0;
    // The layers' further cells are at nodes no tetrahedron has; the
    // others are the polyhedra's, parted too at the layers' inner ends.
    vtkUnstructuredGrid *g = m.points.front().grid;
    std::set<int> tetNodes;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        vtkIdType n;
        const vtkIdType *p;
        g->GetCellPoints(c, n, p);
        if (g->GetCellType(c) == VTK_TETRA)
            tetNodes.insert(p, p + n);
    }
    size_t inLayers = 0;
    for (int v : poly.extraCellNodes)
        inLayers += !tetNodes.count(v);
    CHECK(poly.nodes() == int(g->GetNumberOfPoints()) && inLayers == further && further > 0);
}

// The same fluid without layers: the polyhedron of a node on the part's
// edge wrapped it as well (15 face pyramids turned inside out, so any flow
// round a part with sharp edges was refused, 2026-12-23).
CASE(the_dual_goes_round_a_parts_sharp_edges)
{
    QString error;
    const ResultsSeries m = roundTheBox();
    const gf::core::PolyMesh poly = dualMesh(m, &error);
    const PolyQuality q = measure(poly);
    CHECK(error.isEmpty() && q.sound() && std::abs(q.volume - 204000) < 1e-9 * 204000);
    CHECK(poly.nodes() == int(m.points.front().grid->GetNumberOfPoints()) && !poly.extraCellNodes.empty());
    if (!q.sound())
        std::printf("  (%s)\n", qPrintable(unsound(q).join("; ")));
    // The box alone has none: its edges turn the inside 90 degrees.
    CHECK(dualMesh(tetrahedra("box.step", 5), &error).extraCellNodes.empty());
}

// Layers that would end at a part's own edge: the face beyond it turns
// away from the fluid, and the layers' end slid along it drew it out into
// a fin (Face3 365.5 mm2 of 300, 2026-12-23), sound to checkMesh.
CASE(layers_ending_at_a_parts_sharp_edge_are_refused_by_name)
{
    QString error;
    LayerReport report;
    LayerRecipe r;
    r.walls = {1};
    r.layers = 3;
    r.firstThickness = 0.3;
    CHECK(addLayers(roundTheBox(), r, &report, &error).points.empty()
          && error.startsWith("layers on Face1 cannot end at its edge with Face")
          && error.contains(", which turns away from it there: give Face"));
    std::printf("  (%s)\n", qPrintable(error));
}

// A duct meshed one element across: every corner of a triangle of the
// layers' inner end lies on two walls, and the dual guessed which (32 cells
// not closed, review 2026-12-23). Its mesher knows.
CASE(a_narrow_ducts_dual_is_sound_with_layers)
{
    QString error;
    Recipe recipe{5, 1};
    recipe.throughWall = 0;
    const ResultsSeries tets = meshStep(QString(GF_FIXTURES) + "/step/duct.step", recipe, &error);
    CHECK(error.isEmpty() && !tets.points.empty());
    LayerReport report;
    LayerRecipe r;
    r.walls = {3, 4, 5, 6};
    r.layers = 3;
    r.firstThickness = 0.3;
    const ResultsSeries m = addLayers(tets, r, &report, &error);
    CHECK(error.isEmpty() && !m.points.empty());
    if (m.points.empty())
        return;
    const PolyQuality q = measure(dualWithLayers(m, &error));
    CHECK(error.isEmpty() && q.sound() && std::abs(q.volume - 8000) < 1e-9 * 8000);
    if (!q.sound() || !error.isEmpty() || std::abs(q.volume - 8000) >= 1e-9 * 8000)
        std::printf("  (%s; volume %.12g; %s)\n", qPrintable(unsound(q).join("; ")), q.volume, qPrintable(error));
}

// Layers on every wall of a bend: at the end of an elbow's inner edge one
// cell wrapped it, on a tee's and a mitred bend's curved edges the cells
// were thin shells, their centres outside them (up to 26 face pyramids
// turned inside out; review 2026-12-23).
CASE(bends_with_sharp_inner_edges_are_sound_with_layers)
{
    const struct {
        const char *file;
        double size;
        std::vector<int> walls;
    } bends[] = {{"duct-elbow", 3, {1, 2, 3, 4, 7, 8}}, {"duct-tee", 3, {1, 2}},
                 {"duct-mitre", 3, {1, 2, 3}},          {"duct-mitre", 2, {1, 2, 3}}};
    for (const auto &bend : bends) {
        QString error;
        const ResultsSeries tets = meshStep(QString(GF_FIXTURES) + "/step/" + bend.file + ".step", {bend.size, 1}, &error);
        CHECK(error.isEmpty() && !tets.points.empty());
        LayerReport report;
        LayerRecipe r;
        r.walls = bend.walls;
        r.layers = 3;
        r.firstThickness = 0.1;
        const ResultsSeries m = addLayers(tets, r, &report, &error);
        CHECK(error.isEmpty() && !m.points.empty());
        if (m.points.empty())
            continue;
        const gf::core::PolyMesh poly = dualWithLayers(m, &error);
        const PolyQuality q = measure(poly);
        // As much as its tetrahedra and prisms together.
        const double volume = measure(cellsAsPolyMesh(m, &error)).volume;
        // (On a round wall a cell's side is flat across two triangles, so the
        // dual holds a little less: 2.5 % at this size.)
        const double off = bend.file == std::string("duct-elbow") ? 1e-9 : 0.03;
        CHECK(error.isEmpty() && q.sound() && std::abs(q.volume - volume) < off * volume);
        std::printf("  (%s at %g: %s; volume %.8g, its cells' %.8g)\n", bend.file, bend.size,
                    qPrintable(q.sound() ? soundness(q) : unsound(q).join("; ")), q.volume, volume);
    }
}

CASE(what_cannot_be_layered_is_refused_by_name)
{
    QString error;
    LayerReport report;
    LayerRecipe r = boxRecipe();
    QString e2;
    const ResultsSeries quadratic = meshStep(QString(GF_FIXTURES) + "/step/box.step", {5, 2}, &e2);
    CHECK(addLayers(quadratic, r, &report, &error).points.empty()
          && error == "wall layers are put on linear tetrahedra; this mesh has quadratic ones (order 2)");
    const ResultsSeries tets = tetrahedra("box.step", 5);
    r.walls = {};
    CHECK(addLayers(tets, r, &report, &error).points.empty() && error == "no wall is named for layers");
    r.walls = {9};
    CHECK(addLayers(tets, r, &report, &error).points.empty() && error == "the mesh has no face 9 for layers");
    r = boxRecipe();
    r.firstThickness = 0;
    CHECK(addLayers(tets, r, &report, &error).points.empty()
          && error == "the first layer's thickness is 0; it is above 0");
    r = boxRecipe();
    r.layers = 0;
    CHECK(addLayers(tets, r, &report, &error).points.empty() && error == "the layers are 0; one or more");
}

// A mesh step's layers, as core::meshParameters resolves them, reach the
// mesher in its recipe; none asked, no walls.
CASE(a_mesh_steps_layers_reach_the_mesher_in_its_recipe)
{
    const Recipe r = recipeFrom(QJsonObject{
        {"maxSize", 5},
        {"layers", QJsonObject{{"walls", QJsonArray{1, 2}}, {"count", 4}, {"firstThickness", 0.1}, {"growth", 1.5}}}});
    CHECK((r.layers.walls == std::vector<int>{1, 2}) && r.layers.layers == 4 && r.layers.firstThickness == 0.1
          && r.layers.growth == 1.5);
    CHECK(recipeFrom(QJsonObject{{"maxSize", 5}}).layers.walls.empty());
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
