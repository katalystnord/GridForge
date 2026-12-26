// The mesh quality report against tetrahedra whose measures are known by
// hand, then against meshes from gf_mesh.
//
//   regular tetrahedron   mean ratio 1; dihedral angle acos(1/3) = 70.5288
//   corner tetrahedron    (0,0,0) (1,0,0) (0,1,0) (0,0,1): volume 1/6, the
//                         squared edges 1+1+1+2+2+2 = 9, so the mean ratio
//                         is 12 (1/2)^(2/3) / 9 = 0.8399474; its smallest
//                         dihedral angle is at the slanted face,
//                         acos(1/sqrt 3) = 54.7356
//   a quadratic edge      its middle node at a fraction m along the edge
//                         keeps the Jacobian positive for 1/4 < m < 3/4

#include "gmsh/MshReader.h"
#include "gmsh/MshToVtk.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"

#include <QJsonArray>

#include <vtkCellData.h>
#include <vtkCellType.h>
#include <vtkIntArray.h>
#include <vtkPointData.h>
#include <vtkDoubleArray.h>
#include <vtkNew.h>
#include <vtkPoints.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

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

const double pi = 3.14159265358979323846;
const double regularDihedral = std::acos(1.0 / 3.0) * 180 / pi;
const double cornerRatio = 12 * std::pow(0.5, 2.0 / 3.0) / 9;
const double cornerDihedral = std::acos(1 / std::sqrt(3.0)) * 180 / pi;

using P = std::array<double, 3>;

// A grid of the cells given, each a list of points (4 or 10), numbered
// 101, 102, ... as "element id".
vtkSmartPointer<vtkUnstructuredGrid> grid(const std::vector<std::vector<P>> &cells,
                                          int extraType = 0)
{
    auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();  // the hand answers to 1e-9, not a float's 1e-7
    vtkNew<vtkIntArray> ids;
    ids->SetName("element id");
    for (const auto &c : cells) {
        std::vector<vtkIdType> pts;
        for (const P &p : c)
            pts.push_back(points->InsertNextPoint(p.data()));
        const int type = c.size() == 10 ? VTK_QUADRATIC_TETRA : c.size() == 8 ? VTK_HEXAHEDRON : VTK_TETRA;
        g->InsertNextCell(extraType ? extraType : type, static_cast<vtkIdType>(pts.size()), pts.data());
        ids->InsertNextValue(101 + static_cast<int>(g->GetNumberOfCells()) - 1);
    }
    g->SetPoints(points);
    g->GetCellData()->AddArray(ids);
    return g;
}

const std::vector<P> regular = {{1, 1, 1}, {-1, 1, -1}, {1, -1, -1}, {-1, -1, 1}};
const std::vector<P> corner = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

// The corner tetrahedron, quadratic, the middle node of edge 01 at m.
std::vector<P> quadraticCorner(double m)
{
    return {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1},
            {m, 0, 0}, {.5, .5, 0}, {0, .5, 0}, {0, 0, .5}, {.5, 0, .5}, {0, .5, .5}};
}

bool near(double a, double b, double tol = 1e-9) { return std::abs(a - b) < tol; }

} // namespace

CASE(the_regular_tetrahedron_measures_one)
{
    const Quality q = measure(grid({regular}));
    CHECK(q.tetrahedra == 1);
    CHECK(near(q.minMeanRatio, 1, 1e-12));
    CHECK(near(q.minDihedral, regularDihedral));
    CHECK(q.inverted == 0 && q.folded == 0);
    CHECK(q.solverReady());
}

CASE(the_corner_tetrahedron_measures_as_by_hand)
{
    const Quality q = measure(grid({corner}));
    CHECK(near(q.minMeanRatio, cornerRatio, 1e-12));
    CHECK(near(q.averageMeanRatio, cornerRatio, 1e-12));
    CHECK(near(q.minDihedral, cornerDihedral));
    CHECK(q.meanRatio.size() == 1 && near(q.meanRatio[0], cornerRatio, 1e-12));
}

CASE(a_tetrahedron_turned_the_wrong_way_is_inverted)
{
    const Quality q = measure(grid({{corner[0], corner[2], corner[1], corner[3]}, regular}));
    CHECK(q.inverted == 1);
    CHECK(!q.solverReady());
}

CASE(a_flat_tetrahedron_is_inverted_and_measures_zero)
{
    const Quality q = measure(grid({{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}}}));
    CHECK(q.inverted == 1);
    CHECK(near(q.minMeanRatio, 0, 1e-12));
    CHECK(q.meanRatioBelow01 == 1 && q.meanRatioBelow03 == 1);
}

CASE(a_middle_node_pushed_too_far_folds_the_element)
{
    CHECK(measure(grid({quadraticCorner(0.5)})).folded == 0);
    CHECK(measure(grid({quadraticCorner(0.6)})).folded == 0);
    CHECK(measure(grid({quadraticCorner(0.7)})).folded == 0);
    const Quality q = measure(grid({quadraticCorner(0.8)}));
    CHECK(q.folded == 1);
    CHECK(q.inverted == 0);  // its corners are fine
    CHECK(!q.solverReady());
    CHECK(measure(grid({quadraticCorner(0.2)})).folded == 1);
    // The corners alone set the shape measures.
    CHECK(near(q.minMeanRatio, cornerRatio, 1e-12));
}

CASE(an_element_folded_only_at_its_centre_is_folded)
{
    // Every middle node pulled past the centre of the corner tetrahedron,
    // 1.2 times the way from its edge's middle: the Jacobian is positive
    // at all ten nodes (0.28 at least) and negative at the centre
    // (-0.008), found by solving for it beforehand.
    std::vector<P> cell = quadraticCorner(0.5);
    for (int k = 4; k < 10; ++k)
        for (int d = 0; d < 3; ++d)
            cell[k][d] += 1.2 * (0.25 - cell[k][d]);
    CHECK(measure(grid({cell})).folded == 1);
}

CASE(cells_other_than_tetrahedra_are_counted_not_measured)
{
    // A hexahedron is measured (version 1.2); a pyramid is neither checked
    // nor measured.
    const Quality q = measure(grid({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
                                     {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}},
                                    corner}));
    CHECK(q.tetrahedra == 1 && q.notMeasured == 0 && q.hexahedra == 1);
    CHECK(q.meanRatio.size() == 2 && q.meanRatio[0] == -1);
    const Quality pyramid = measure(grid({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {.5, .5, 1}}}, VTK_PYRAMID));
    CHECK(pyramid.notMeasured == 1 && pyramid.hexahedra == 0);
}

// The unit cube as VTK orders a hexahedron (bottom 0 1 2 3 counter-
// clockwise seen from above, the top over it), and the unit wedge as VTK
// orders one (its base 0 1 2 facing away from the top 3 4 5).
const std::vector<P> cube = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}};
const std::vector<P> wedge = {{0, 0, 0}, {0, 1, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 1}, {1, 0, 1}};

CASE(hexahedra_and_wedges_turned_inside_out_are_inverted)
{
    CHECK(measure(grid({cube})).inverted == 0);
    CHECK(measure(grid({{cube[4], cube[5], cube[6], cube[7], cube[0], cube[1], cube[2], cube[3]}})).inverted == 1);
    CHECK(measure(grid({wedge}, VTK_WEDGE)).inverted == 0);
    CHECK(measure(grid({{wedge[0], wedge[2], wedge[1], wedge[3], wedge[5], wedge[4]}}, VTK_WEDGE)).inverted == 1);
    // A corner pushed through the face opposite: inside out there only.
    std::vector<P> dented = cube;
    dented[6] = {0.2, 0.2, 0.2};
    CHECK(measure(grid({dented})).inverted == 1);
}

// A wedge's shape (added 2026-12-11, for wall layers): how far its sides
// lean from its base's normal (0 for a right prism; the angle between a
// side edge and the normal, the largest of the three), and how flat it is
// (its base's mean edge over its sides' mean length: a wall layer is
// meant to be flat, so this is said, not judged).
CASE(a_wedges_lean_and_flatness_are_measured_as_by_hand)
{
    const double base = (2 + std::sqrt(2.0)) / 3;  // the unit wedge's base: edges 1, 1 and root 2
    Quality q = measure(grid({wedge}, VTK_WEDGE));
    CHECK(q.wedges == 1 && q.hexahedra == 0 && near(q.maxLean, 0) && near(q.maxFlatness, base));
    // Its top moved 1 along x: every side at 45 degrees.
    q = measure(grid({{wedge[0], wedge[1], wedge[2], {1, 0, 1}, {1, 1, 1}, {2, 0, 1}}}, VTK_WEDGE));
    CHECK(near(q.maxLean, 45) && near(q.maxFlatness, base / std::sqrt(2.0)));
    // A tenth as high: ten times as flat.
    q = measure(grid({{wedge[0], wedge[1], wedge[2], {0, 0, .1}, {0, 1, .1}, {1, 0, .1}}}, VTK_WEDGE));
    CHECK(near(q.maxLean, 0) && near(q.maxFlatness, 10 * base));
    CHECK(!q.layered);
}

// Wall layers as mesh/Layers makes them (cell data "layer", 1 on the wall;
// point data "layer thickness ratio" on the wall nodes, made over asked):
// the growth made from each layer to the one above it, and the largest
// step in thickness between the nodes of one wall triangle.
CASE(the_growth_made_and_the_step_at_a_thinned_edge_are_measured)
{
    auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    for (double z : {0.0, 0.1, 0.22})
        for (const P &p : {P{0, 0, 0}, P{0, 1, 0}, P{1, 0, 0}})
            points->InsertNextPoint(p[0], p[1], z);
    g->SetPoints(points);
    const vtkIdType first[6] = {0, 1, 2, 3, 4, 5}, second[6] = {3, 4, 5, 6, 7, 8};
    g->InsertNextCell(VTK_WEDGE, 6, first);
    g->InsertNextCell(VTK_WEDGE, 6, second);
    vtkNew<vtkIntArray> layer;
    layer->SetName("layer");
    layer->InsertNextValue(1);
    layer->InsertNextValue(2);
    g->GetCellData()->AddArray(layer);
    vtkNew<vtkDoubleArray> ratio;
    ratio->SetName("layer thickness ratio");
    for (double r : {1.0, 1.0, 0.5, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0})
        ratio->InsertNextValue(r);
    g->GetPointData()->AddArray(ratio);
    const Quality q = measure(g);
    CHECK(q.wedges == 2 && q.layered && near(q.minGrowth, 1.2) && near(q.maxGrowth, 1.2) && near(q.maxStep, 2));
    const QStringList said = summary(q);
    CHECK(said.contains("2 wedges; leaning 0.0 degrees from their base's normal at most; at most 11.4 times as wide "
                        "as high"));
    CHECK(said.contains("wall layers: each 1.200 to 1.200 times as thick as the one below; the thickness steps "
                        "2.00 times between neighbouring wall nodes at most"));
    const QJsonObject json = toJson(q, g);
    CHECK(json["wedges"].toObject()["count"].toInt() == 2 && near(json["wedges"].toObject()["lean"].toDouble(), 0));
    CHECK(near(json["wall layers"].toObject()["growth"].toObject()["max"].toDouble(), 1.2));
    CHECK(near(json["wall layers"].toObject()["step"].toDouble(), 2));
}

// A hexahedron's shape (version 1.2, 2026-12-11), by its eight corners:
// the scaled Jacobian, the least over the corners of the determinant of
// the corner's three edges each made of unit length (1: square corners;
// sin(t) where two edges meet at t; 0 or less: turned at that corner),
// and the edge ratio, its longest edge over its shortest. Hand answers:
// the unit cube, 1 and 1; the cube sheared 45 degrees in x as it rises
// in y, sin 45 = 0.70711 and its slanted edges sqrt 2 long; a 1 x 1 x 4
// box, 1 and 4.
CASE(a_hexahedrons_shape_is_measured_by_its_corners)
{
    auto box = [](double a, double b, double c, double shear) {
        std::vector<P> h;
        for (const P &k : {P{0, 0, 0}, P{1, 0, 0}, P{1, 1, 0}, P{0, 1, 0}, P{0, 0, 1}, P{1, 0, 1}, P{1, 1, 1}, P{0, 1, 1}})
            h.push_back({k[0] * a + k[1] * b * shear, k[1] * b, k[2] * c});
        return h;
    };
    const Quality cubeQ = measure(grid({box(1, 1, 1, 0)}, VTK_HEXAHEDRON));
    CHECK(cubeQ.hexahedra == 1 && near(cubeQ.minScaledJacobian, 1, 1e-12) && near(cubeQ.maxEdgeRatio, 1, 1e-12));
    const Quality sheared = measure(grid({box(1, 1, 1, 1)}, VTK_HEXAHEDRON));
    CHECK(near(sheared.minScaledJacobian, std::sqrt(0.5), 1e-12) && near(sheared.maxEdgeRatio, std::sqrt(2), 1e-12));
    const Quality tall = measure(grid({box(1, 1, 4, 0)}, VTK_HEXAHEDRON));
    CHECK(near(tall.minScaledJacobian, 1, 1e-12) && near(tall.maxEdgeRatio, 4, 1e-12));
    // The worst of several.
    const Quality both = measure(grid({box(1, 1, 4, 0), box(1, 1, 1, 1)}, VTK_HEXAHEDRON));
    CHECK(both.hexahedra == 2 && near(both.minScaledJacobian, std::sqrt(0.5), 1e-12) && near(both.maxEdgeRatio, 4, 1e-12));
    // A corner pushed through its opposite face: inverted, and a scaled
    // Jacobian below 0 there.
    std::vector<P> through = box(1, 1, 1, 0);
    through[6] = {0.2, 0.2, -0.5};
    const Quality bad = measure(grid({through}, VTK_HEXAHEDRON));
    CHECK(bad.minScaledJacobian < 0);
    const QJsonObject j = toJson(both, grid({box(1, 1, 4, 0), box(1, 1, 1, 1)}, VTK_HEXAHEDRON));
    CHECK(j["hexahedra"].toObject()["count"].toInteger() == 2
          && near(j["hexahedra"].toObject()["scaled jacobian"].toDouble(), std::sqrt(0.5), 1e-12)
          && near(j["hexahedra"].toObject()["edge ratio"].toDouble(), 4, 1e-12));
    CHECK(summary(both).value(1) == "2 hexahedra; scaled Jacobian 0.707 at worst (1: square corners); their longest "
                                    "edge at most 4.0 times their shortest");
}

CASE(a_hexahedron_folded_by_a_middle_node_is_folded)
{
    // The unit cube with 20 nodes (VTK: corners, then the middles of the
    // bottom's sides, the top's, then the upright edges').
    std::vector<P> h = cube;
    const int edge[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto &e : edge)
        h.push_back({(cube[e[0]][0] + cube[e[1]][0]) / 2, (cube[e[0]][1] + cube[e[1]][1]) / 2,
                     (cube[e[0]][2] + cube[e[1]][2]) / 2});
    const Quality straight = measure(grid({h}, VTK_QUADRATIC_HEXAHEDRON));
    CHECK(straight.inverted == 0 && straight.folded == 0 && straight.hexahedra == 1);
    // Measured by its corners: a cube's.
    CHECK(near(straight.minScaledJacobian, 1) && near(straight.maxEdgeRatio, 1));
    // The middle of side 0-1 moved along it past the quarter point, to 0.9:
    // along that side x(r) = 0.9 + 0.5 r - 0.4 r^2, so dx/dr at corner 1
    // (r = 1) is 0.5 - 0.8 = -0.3, and the element turns over there,
    // though not at its centre (dx/dr = 0.5). (Pushed sideways instead, to
    // (0.5, 0.9, 0), it only leans the side: the Jacobian at corner 0
    // stays 0.125.)
    h[8] = {0.9, 0, 0};
    const Quality folded = measure(grid({h}, VTK_QUADRATIC_HEXAHEDRON));
    CHECK(folded.inverted == 0 && folded.folded == 1);
}

CASE(a_meshs_elements_are_said_by_their_kind)
{
    CHECK(elementsInWords(grid({regular, corner})) == "2 tetrahedra");
    CHECK(elementsInWords(grid({corner})) == "1 tetrahedron");
    CHECK(elementsInWords(grid({cube})) == "1 hexahedron");
    CHECK(elementsInWords(grid({wedge, wedge}, VTK_WEDGE)) == "2 wedges");
    auto mixed = grid({cube, corner});
    CHECK(elementsInWords(mixed) == "1 tetrahedron and 1 hexahedron");
    CHECK(elementsInWords(grid({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {.5, .5, 1}}}, VTK_PYRAMID))
          == "1 other cell");
}

CASE(gmshs_hexahedra_and_wedges_are_ready_for_a_solver)
{
    for (const char *mesh : {"box-hex8", "box-hex20", "box-prism6", "box-prism15"}) {
        QString error;
        const auto s = gf::gmsh::toSeries(gf::gmsh::readMsh(QString(GF_FIXTURES) + "/gmsh/" + mesh + "/box.msh"),
                                          "box.msh", &error);
        CHECK(error.isEmpty() && !s.points.empty());
        if (s.points.empty())
            continue;
        const Quality q = measure(s.points.front().grid);
        const bool prisms = QString(mesh).startsWith("box-prism");
        CHECK(q.solverReady() && q.notMeasured == 0
              && (prisms ? q.wedges : q.hexahedra) == s.points.front().grid->GetNumberOfCells());
        if (!q.solverReady())
            std::printf("  (%s: %lld inverted, %lld folded)\n", mesh, q.inverted, q.folded);
    }
    const QStringList said = summary(measure(grid({cube})));
    CHECK(said.value(0) == "ready for a solver: no inverted or folded elements");
    CHECK(said.value(1) == "1 hexahedron; scaled Jacobian 1.000 at worst (1: square corners); its longest edge at most "
                           "1.0 times its shortest");
}

CASE(the_worst_cells_come_first)
{
    // flat: mean ratio about 0.04; low (height 0.05): 0.192.
    const std::vector<P> flat = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {.3, .3, .01}};
    const std::vector<P> low = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {.3, .3, .05}};
    const Quality q = measure(grid({regular, flat, corner, low}));
    CHECK(q.worst.size() == 4);
    CHECK(q.worst.size() == 4 && q.worst[0] == 1 && q.worst[1] == 3 && q.worst[2] == 2
          && q.worst[3] == 0);
    CHECK(q.meanRatioBelow03 == 2 && q.meanRatioBelow01 == 1);
}

CASE(the_report_for_agents_names_cells_by_their_element_id)
{
    auto g = grid({regular, {corner[0], corner[2], corner[1], corner[3]}});
    const QJsonObject j = toJson(measure(g), g);
    CHECK(j["format"].toString() == "gridforge-mesh-quality");
    CHECK(j["version"].toString() == "1.2");
    CHECK(j["solver ready"].toBool() == false);
    CHECK(j["tetrahedra"].toInteger() == 2);
    CHECK(j["inverted"].toInteger() == 1);
    CHECK(j["folded"].toInteger() == 0);
    CHECK(j["not measured"].toInteger() == 0);
    CHECK(near(j["mean ratio"].toObject()["min"].toDouble(), cornerRatio, 1e-12));
    CHECK(near(j["mean ratio"].toObject()["average"].toDouble(), (1 + cornerRatio) / 2, 1e-12));
    CHECK(j["mean ratio"].toObject()["below 0.1"].toInteger() == 0);
    CHECK(near(j["smallest dihedral angle"].toDouble(), cornerDihedral));
    const QJsonArray worst = j["worst"].toArray();
    CHECK(worst.size() == 2 && worst[0].toObject()["element id"].toInteger() == 102);
    CHECK(worst.size() == 2 && near(worst[0].toObject()["mean ratio"].toDouble(), cornerRatio, 1e-12));
}

CASE(the_report_for_people_gives_the_verdict_first)
{
    const QStringList ok = summary(measure(grid({regular, corner})));
    CHECK(ok.value(0) == "ready for a solver: no inverted or folded elements");
    CHECK(ok.value(1) == "2 tetrahedra; mean ratio 0.840 at worst, 0.920 on average; "
                         "smallest dihedral angle 54.7 degrees");
    CHECK(ok.value(2) == "below 0.3: none; below 0.1: none");
    const QStringList bad = summary(measure(grid({{corner[0], corner[2], corner[1], corner[3]},
                                                  quadraticCorner(0.8)})));
    CHECK(bad.value(0) == "NOT ready for a solver: 1 inverted element, 1 folded element");
    // A solver takes a very flat one, and answers poorly there (review 2026-12-26).
    const std::vector<P> flat = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 0.01}};
    const gf::mesh::Quality one = measure(grid({regular, flat}));
    CHECK(one.solverReady() && flatWords(one) == "1 element very flat, where the answer is poor");
    CHECK(summary(one).value(0) == "ready for a solver: no inverted or folded elements, but " + flatWords(one));
    CHECK(flatWords(measure(grid({regular, corner}))).isEmpty());
}

CASE(netgens_meshes_are_ready_for_a_solver)
{
    for (const char *file : {"box.step", "dogbone.step", "twoboxes.step"})
        for (int order : {1, 2}) {
            QString error;
            const auto s = meshStep(QString(GF_FIXTURES) + "/step/" + file, Recipe{2, order}, &error);
            CHECK(error.isEmpty() && !s.points.empty());
            if (s.points.empty())
                continue;
            vtkUnstructuredGrid *g = s.points.front().grid;
            const Quality q = measure(g);
            CHECK(q.solverReady());
            CHECK(q.tetrahedra == g->GetNumberOfCells() && q.notMeasured == 0);
            CHECK(q.minMeanRatio > 0.1);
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
