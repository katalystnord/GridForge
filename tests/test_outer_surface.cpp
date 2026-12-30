// gf_mesh's outer surface: the triangles a picked face is found by. The
// answers are known without a mesher (fixtures/step/README.md): the box is
// 10 x 20 x 30 mm at the origin, so its faces are 200, 200, 300, 300, 600
// and 600 mm2, each flat on a plane x, y or z = 0 or its length; the two
// boxes are 10 mm cubes touching at x = 10, which is inside, not outer.

#include "gmsh/GmshJob.h"
#include "gmsh/MshReader.h"
#include "core/SideFaces.h"
#include "mesh/Boundary.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"
#include "mesh/Surface.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <vtkTransform.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkIdList.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkTriangle.h>
#include <vtkCellType.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <vector>

using namespace gf::mesh;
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
#define CASE(name)                              \
    void name();                                \
    static Register reg_##name(#name, name);    \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

ResultsSeries mesh(const char *file, int order)
{
    QString e;
    ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/" + file, Recipe{5, order}, &e);
    if (!e.isEmpty())
        std::printf("  (%s: %s)\n", file, qPrintable(e));
    return s;
}

double area(vtkPolyData *p, vtkIdType c)
{
    double a[3], b[3], d[3];
    vtkIdList *ids = p->GetCell(c)->GetPointIds();
    p->GetPoint(ids->GetId(0), a);
    p->GetPoint(ids->GetId(1), b);
    p->GetPoint(ids->GetId(2), d);
    return vtkTriangle::TriangleArea(a, b, d);
}

// Area per geometry face; -1 at a face's entry if its triangles are not
// all on one plane x, y or z = 0 or the box's length.
std::map<int, double> boxFaces(vtkPolyData *p)
{
    std::map<int, double> out;
    std::map<int, std::pair<int, double>> plane;  // face -> axis, value
    vtkDataArray *face = p->GetCellData()->GetArray("face");
    if (!face)
        return out;
    for (vtkIdType c = 0; c < p->GetNumberOfCells(); ++c) {
        const int f = int(face->GetComponent(c, 0));
        vtkIdList *ids = p->GetCell(c)->GetPointIds();
        double x0[3], x1[3], x2[3];
        p->GetPoint(ids->GetId(0), x0);
        p->GetPoint(ids->GetId(1), x1);
        p->GetPoint(ids->GetId(2), x2);
        int axis = -1;
        for (int k = 0; k < 3; ++k)
            if (std::abs(x0[k] - x1[k]) < 1e-9 && std::abs(x1[k] - x2[k]) < 1e-9)
                axis = k;
        if (!plane.count(f))
            plane[f] = {axis, axis < 0 ? 0 : x0[axis]};
        if (axis < 0 || plane[f].first != axis || std::abs(plane[f].second - x0[axis]) > 1e-9) {
            out[f] = -1;
            continue;
        }
        if (out[f] >= 0)
            out[f] += area(p, c);
    }
    return out;
}

} // namespace

CASE(each_box_face_is_its_own_flat_face_with_its_area)
{
    for (int order : {1, 2}) {
        const ResultsSeries m = mesh("box.step", order);
        vtkSmartPointer<vtkPolyData> s = outerSurface(m);
        CHECK(s->GetNumberOfPoints() == m.points.front().grid->GetNumberOfPoints());
        const std::map<int, double> faces = boxFaces(s);
        CHECK(faces.size() == 6);
        std::vector<double> areas;
        for (const auto &[f, a] : faces) {
            CHECK(f >= 1 && f <= 6);
            areas.push_back(a);
        }
        std::sort(areas.begin(), areas.end());
        const std::vector<double> known{200, 200, 300, 300, 600, 600};
        CHECK(areas.size() == known.size());
        for (size_t i = 0; i < std::min(areas.size(), known.size()); ++i)
            CHECK(std::abs(areas[i] - known[i]) < 1e-9 * known[i]);
    }
}

// Each drawn triangle is on the face the mesh says its side is on
// (core/SideFaces), not the lowest face whose nodes hold its corners: a
// cap's triangle with every corner on the rim of a curved face was drawn,
// picked and lit as the curved face. One tetrahedron, made by hand: all
// four corners on both faces' edges, two sides on each.
CASE(each_triangle_is_on_the_face_the_mesh_says)
{
    auto points = vtkSmartPointer<vtkPoints>::New();
    points->InsertNextPoint(0, 0, 0);
    points->InsertNextPoint(1, 0, 0);
    points->InsertNextPoint(0, 1, 0);
    points->InsertNextPoint(0, 0, 1);
    auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    grid->SetPoints(points);
    const vtkIdType corners[4] = {0, 1, 2, 3};
    grid->InsertNextCell(VTK_TETRA, 4, corners);
    gf::core::setSideFaces(grid, {{gf::core::sideKey({0, 1, 3}), 1},
                                  {gf::core::sideKey({1, 2, 3}), 1},
                                  {gf::core::sideKey({0, 2, 1}), 2},
                                  {gf::core::sideKey({0, 3, 2}), 2}});
    ResultsSeries m;
    m.points.push_back({0.0, grid, {}});
    m.sets = {{"Face1", true, {0, 1, 2, 3}}, {"Face2", true, {0, 1, 2, 3}}};
    const vtkSmartPointer<vtkPolyData> s = outerSurface(m);
    vtkDataArray *face = s->GetCellData()->GetArray("face");
    std::map<std::set<vtkIdType>, int> drawn;
    vtkNew<vtkIdList> ids;
    for (vtkIdType t = 0; face && t < s->GetNumberOfCells(); ++t) {
        s->GetCellPoints(t, ids);
        drawn[{ids->GetId(0), ids->GetId(1), ids->GetId(2)}] = int(face->GetTuple1(t));
    }
    CHECK((drawn == std::map<std::set<vtkIdType>, int>{
                        {{0, 1, 3}, 1}, {{1, 2, 3}, 1}, {{0, 1, 2}, 2}, {{0, 2, 3}, 2}}));
    // The outside the layers and the dual start from (mesh/Boundary) takes
    // the same word: by nodes alone, no neighbour settles these sides.
    QString error;
    const OutsideFaces outside = outsideFaces(m, &error);
    CHECK(error.isEmpty());
    std::map<std::set<vtkIdType>, int> found;
    for (const OutsideFace &f : outside.faces)
        found[{f.corners.begin(), f.corners.end()}] = f.face;
    CHECK(found == drawn);
}

CASE(the_face_two_solids_share_is_not_on_the_outer_surface)
{
    const ResultsSeries m = mesh("twoboxes.step", 1);
    vtkSmartPointer<vtkPolyData> s = outerSurface(m);
    double total = 0;
    for (vtkIdType c = 0; c < s->GetNumberOfCells(); ++c)
        total += area(s, c);
    // Two cubes' 12 faces of 100 mm2, less the two halves of x = 10.
    CHECK(std::abs(total - 1000) < 1e-9 * 1000);
    vtkDataArray *face = s->GetCellData()->GetArray("face");
    CHECK(face);
    for (vtkIdType c = 0; face && c < s->GetNumberOfCells(); ++c)
        CHECK(face->GetComponent(c, 0) >= 1);
}

// The volume a closed, outward-facing surface holds (the divergence
// theorem: the sum of x . n dA / 3 over its triangles).
double enclosed(vtkPolyData *p)
{
    double v = 0;
    for (vtkIdType c = 0; c < p->GetNumberOfCells(); ++c) {
        vtkIdList *ids = p->GetCell(c)->GetPointIds();
        double a[3], b[3], d[3];
        p->GetPoint(ids->GetId(0), a);
        p->GetPoint(ids->GetId(1), b);
        p->GetPoint(ids->GetId(2), d);
        // a . (b x d) / 6 is the signed volume of the tetrahedron to the origin.
        v += (a[0] * (b[1] * d[2] - b[2] * d[1]) - a[1] * (b[0] * d[2] - b[2] * d[0]) + a[2] * (b[0] * d[1] - b[1] * d[0]))
             / 6;
    }
    return v;
}

const double dogboneVolume = 8699.688877463912;  // fixtures/step/README.md

CASE(curved_faces_of_a_quadratic_mesh_are_drawn_through_their_middle_nodes)
{
    // Corner triangles cut the dogbone's concave R30 arcs short; drawn
    // through the middle nodes (which lie on the geometry), the surface
    // holds the solid's own volume more closely. Half the spacing quarters
    // a chord's sag, so the error should fall to about a quarter (seen:
    // 6.69 to 1.67 mm3 at size 3); asked here: below half.
    QString e;
    const ResultsSeries linear = meshStep(QString(GF_FIXTURES) + "/step/dogbone.step", Recipe{3, 1}, &e);
    const ResultsSeries quadratic = meshStep(QString(GF_FIXTURES) + "/step/dogbone.step", Recipe{3, 2}, &e);
    const double vLinear = enclosed(outerSurface(linear)), vQuadratic = enclosed(outerSurface(quadratic));
    std::printf("  (dogbone held: linear %.6f, quadratic %.6f, known %.6f)\n", vLinear, vQuadratic, dogboneVolume);
    CHECK(std::abs(vQuadratic - dogboneVolume) < 0.5 * std::abs(vLinear - dogboneVolume));
}

CASE(the_element_edges_on_the_surface_are_drawn_once_each)
{
    // A closed surface of T triangles has 3T/2 edges. Drawn through its
    // middle node, a quadratic edge is two segments; its four triangles
    // per face stay one element face's worth of edges.
    for (int order : {1, 2}) {
        const ResultsSeries m = mesh("box.step", order);
        vtkSmartPointer<vtkPolyData> s = outerSurface(m), lines = outerEdges(m);
        const vtkIdType faces = order == 1 ? s->GetNumberOfCells() : s->GetNumberOfCells() / 4;
        CHECK(lines->GetNumberOfLines() == 3 * faces / 2 * order);
        CHECK(lines->GetNumberOfPolys() == 0);
    }
}

CASE(a_flat_faces_outward_normal_and_centre_are_measured)
{
    // The box (10 x 20 x 30 at the origin): every face's outward normal is
    // an axis, out of the box, and its centre the middle of that side.
    const ResultsSeries m = mesh("box.step", 2);
    vtkSmartPointer<vtkPolyData> s = outerSurface(m);
    const double size[3] = {10, 20, 30};
    std::map<std::pair<int, int>, int> seen;  // (axis, sign) -> face
    for (int f = 1; f <= 6; ++f) {
        QString problem;
        const auto n = outwardNormal(s, {f}, &problem);
        CHECK(n && problem.isEmpty());
        if (!n)
            continue;
        int axis = -1;
        for (int k = 0; k < 3; ++k)
            if (std::abs(std::abs((*n)[k]) - 1) < 1e-12)
                axis = k;
        CHECK(axis >= 0);
        if (axis < 0)
            continue;
        const int sign = (*n)[axis] > 0 ? 1 : -1;
        seen[{axis, sign}] = f;
        const auto c = centreOf(s, {f});
        for (int k = 0; k < 3; ++k) {
            const double known = k == axis ? (sign > 0 ? size[k] : 0) : size[k] / 2;
            CHECK(std::abs(c[k] - known) < 1e-9);
        }
    }
    CHECK(seen.size() == 6);
    // Two faces: one normal only if they face the same way.
    QString problem;
    const int plusX = seen[{0, 1}], minusX = seen[{0, -1}], plusY = seen[{1, 1}];
    CHECK(!outwardNormal(s, {plusX, minusX}, &problem));
    CHECK(problem == QString("faces %1 and %2 do not face the same way").arg(std::min(plusX, minusX)).arg(std::max(plusX, minusX)));
    CHECK(!outwardNormal(s, {plusX, plusY}, &problem));
    CHECK(!outwardNormal(s, {99}, &problem) && problem == "face 99 is not on the surface");
}

CASE(a_round_face_gives_its_axis_however_it_lies)
{
    // The quarter ring's bore (radius 10) and outside (20) about z, a quarter of each; then the
    // same ring turned and moved, its axis known from how.
    const ResultsSeries ring = mesh("quarter-ring.step", 2);
    vtkSmartPointer<vtkPolyData> s = outerSurface(ring);
    QString problem;
    for (const auto &[face, radius] : {std::pair{6, 10.0}, std::pair{1, 20.0}}) {
        const auto a = roundAxis(s, {face}, &problem);
        CHECK(a && problem.isEmpty());
        if (!a)
            continue;
        CHECK((a->along == std::array<double, 3>{0, 0, 1}) && (a->at == std::array<double, 3>{0, 0, 0}));
        CHECK(std::abs(a->radius - radius) < 1e-5 * radius);
        if (std::abs(a->radius - radius) >= 1e-5 * radius)
            std::printf("  (face %d: radius %.10g, at %.3g %.3g)\n", face, a->radius, a->at[0], a->at[1]);
    }
    vtkNew<vtkTransform> way;
    way->Translate(100, -40, 7);
    way->RotateWXYZ(33, 0.6, 0.8, 0);
    vtkNew<vtkTransformPolyDataFilter> moved;
    moved->SetInputData(s);
    moved->SetTransform(way);
    moved->Update();
    const auto a = roundAxis(moved->GetOutput(), {6}, &problem);
    CHECK(a.has_value());
    if (a) {
        const double *z = way->TransformDoubleVector(0, 0, 1);
        const std::array<double, 3> along{z[0], z[1], z[2]};
        const double by = 100 * along[0] - 40 * along[1] + 7 * along[2];
        const double sign = a->along[0] * along[0] + a->along[1] * along[1] + a->along[2] * along[2] > 0 ? 1 : -1;
        const double from[3] = {100, -40, 7};
        for (size_t k = 0; k < 3; ++k) {
            CHECK(std::abs(sign * a->along[k] - along[k]) < 1e-6);
            CHECK(std::abs(a->at[k] - (from[k] - by * along[k])) < 1e-4);
        }
    }
    CHECK(!roundAxis(s, {4}, &problem) && problem == "face 4 is flat, not round");
    CHECK(!roundAxis(s, {99}, &problem));
    // From wherever it starts: from some the search runs off to an enormous cylinder, which
    // is near everything by its own size (the Windows ports run, 2026-12-30).
    for (const char *part : {"torus.step", "ball.step"}) {
        const auto whole = outerSurface(mesh(part, 2));
        int taken = 0;
        for (int k = 0; k < 60; ++k) {
            vtkNew<vtkTransform> so;
            // A hair longer along another line each time: where the search starts turns with it.
            so->RotateWXYZ(6.1 * k, 1, 0.37 * k, 5 - 0.21 * k);
            so->Scale(1.002, 1, 1);
            so->RotateWXYZ(-6.1 * k, 1, 0.37 * k, 5 - 0.21 * k);
            vtkNew<vtkTransformPolyDataFilter> lying;
            lying->SetInputData(whole);
            lying->SetTransform(so);
            lying->Update();
            const auto axis = roundAxis(lying->GetOutput(), {1}, &problem);
            if (axis && !taken++)
                std::printf("  (%s, turn %d: taken for a cylinder of radius %.4g)\n", part, k, axis->radius);
            CHECK(axis || problem.startsWith("face 1 is not"));
        }
        CHECK(taken == 0);
    }
}

CASE(a_curved_face_has_no_one_normal)
{
    // The dogbone's R30 arcs are cylinders: refused by name; its flat
    // faces measured.
    const ResultsSeries m = mesh("dogbone.step", 2);
    vtkSmartPointer<vtkPolyData> s = outerSurface(m);
    int curved = 0, flat = 0;
    for (int f = 1; f <= 14; ++f) {
        QString problem;
        if (outwardNormal(s, {f}, &problem))
            ++flat;
        else if (problem == QString("face %1 is curved, so it has no one normal").arg(f))
            ++curved;
    }
    std::printf("  (dogbone: %d flat, %d curved)\n", flat, curved);
    CHECK(curved == 4 && flat == 10);  // dogbone.step: 14 ADVANCED_FACEs, 4 on CYLINDRICAL_SURFACEs, 10 on PLANEs
}

CASE(the_geometrys_edges_are_handed_on_with_their_ends)
{
    // The box's 12 edges (box.step: 12 EDGE_CURVEs): four each of 10, 20
    // and 30 mm, each straight along an axis; their segments drawn on the
    // grid's own points add up to the edge.
    for (int order : {1, 2}) {
        const ResultsSeries m = mesh("box.step", order);
        CHECK(edgeCount(m) == 12);
        vtkSmartPointer<vtkPolyData> lines = geometryEdges(m);
        CHECK(lines->GetNumberOfPoints() == m.points.front().grid->GetNumberOfPoints());
        vtkDataArray *edge = lines->GetCellData()->GetArray("edge");
        CHECK(edge);
        if (!edge)
            continue;
        std::map<int, double> drawn;
        vtkNew<vtkIdList> ids;
        for (vtkIdType c = 0; c < lines->GetNumberOfCells(); ++c) {
            lines->GetCellPoints(c, ids);
            double a[3], b[3];
            lines->GetPoint(ids->GetId(0), a);
            lines->GetPoint(ids->GetId(1), b);
            drawn[int(edge->GetComponent(c, 0))] += std::sqrt(vtkMath::Distance2BetweenPoints(a, b));
        }
        CHECK(drawn.size() == 12);
        std::map<long, int> lengths;
        for (int e = 1; e <= 12; ++e) {
            QString problem;
            const auto d = edgeDirection(m, e, &problem);
            CHECK(d && problem.isEmpty());
            int axes = 0;
            for (int k = 0; d && k < 3; ++k)
                axes += std::abs(std::abs((*d)[k]) - 1) < 1e-12 ? 1 : 0;
            CHECK(axes == 1);
            ++lengths[std::lround(drawn[e])];
            CHECK(std::abs(drawn[e] - std::lround(drawn[e])) < 1e-9);
        }
        CHECK((lengths == std::map<long, int>{{10, 4}, {20, 4}, {30, 4}}));
    }
    // A second-order mesh is the first-order one with middle nodes: each
    // segment drawn through its middle, so twice as many.
    const vtkIdType linear = geometryEdges(mesh("box.step", 1))->GetNumberOfCells();
    const vtkIdType quadratic = geometryEdges(mesh("box.step", 2))->GetNumberOfCells();
    CHECK(linear > 0 && quadratic == 2 * linear);
}

CASE(each_faces_signature_is_handed_on_as_the_geometry_has_it)
{
    // The box: six planes, each a side of 10 x 20 x 30 at the origin, its
    // centre the middle of the side.
    const ResultsSeries box = mesh("box.step", 1);
    const std::vector<std::pair<double, std::array<double, 3>>> sides{
        {600, {0, 10, 15}}, {600, {10, 10, 15}}, {300, {5, 0, 15}},
        {300, {5, 20, 15}}, {200, {5, 10, 0}},   {200, {5, 10, 30}}};
    std::set<size_t> found;
    for (int f = 1; f <= 6; ++f) {
        const auto s = faceSignature(box, f);
        CHECK(s && s->kind == "plane");
        for (size_t k = 0; s && k < sides.size(); ++k) {
            const auto &c = sides[k].second;
            if (std::abs(s->area - sides[k].first) < 1e-9 && std::abs(s->centre[0] - c[0]) < 1e-9
                && std::abs(s->centre[1] - c[1]) < 1e-9 && std::abs(s->centre[2] - c[2]) < 1e-9)
                found.insert(k);
        }
    }
    CHECK(found.size() == 6);
    // Face 1 is x = 0 (the spec example's "Back").
    const auto back = faceSignature(box, 1);
    CHECK(back && std::abs(back->centre[0]) < 1e-9 && std::abs(back->area - 600) < 1e-9);
    CHECK(!faceSignature(box, 0) && !faceSignature(box, 7));
    // The dogbone: 10 planes and 4 cylinders, the R30 transitions, each a
    // strip 4 mm wide (the thickness) along an arc of angle t, sin t =
    // sqrt(30^2 - 25^2) / 30: it runs from the narrow part, 5 mm in from
    // the grip's edge, to where it meets the grip.
    const ResultsSeries bone = mesh("dogbone.step", 1);
    const double strip = 4 * 30 * std::asin(std::sqrt(275.0) / 30);
    int planes = 0, cylinders = 0;
    for (int f = 1; f <= 14; ++f) {
        const auto s = faceSignature(bone, f);
        CHECK(s);
        if (!s)
            continue;
        planes += s->kind == "plane";
        if (s->kind == "cylinder") {
            ++cylinders;
            CHECK(std::abs(s->area - strip) < 1e-9 * strip);
        }
    }
    CHECK(planes == 10 && cylinders == 4);
    CHECK(!faceSignature(bone, 15));
}

CASE(a_curved_edge_has_no_one_direction)
{
    // dogbone.step: 36 EDGE_CURVEs, 8 of them on its four R30 arcs'
    // CIRCLEs (top and bottom), so 28 straight.
    const ResultsSeries m = mesh("dogbone.step", 2);
    CHECK(edgeCount(m) == 36);
    int straight = 0, curved = 0;
    for (int e = 1; e <= 36; ++e) {
        QString problem;
        if (edgeDirection(m, e, &problem))
            ++straight;
        else if (problem == QString("edge %1 is curved, so it has no one direction").arg(e))
            ++curved;
    }
    CHECK(straight == 28 && curved == 8);
    QString problem;
    CHECK(!edgeDirection(m, 37, &problem) && problem == "there is no edge 37");
}

CASE(a_place_is_named_by_a_corner_or_a_round_edges_center)
{
    // The dogbone's 8 arcs and no other edge are round: R30, tangent to the
    // narrow part (y -5 to 5), so each center is at y 35 or -35.
    const vtkSmartPointer<vtkPolyData> bone = geometryEdges(mesh("dogbone.step", 2));
    int round = 0;
    for (int e = 1; e <= 36; ++e)
        if (const auto c = edgeCenter(bone, e)) {
            ++round;
            CHECK(std::abs(std::abs((*c)[1]) - 35) < 1e-3);
        }
    CHECK(round == 8);
    CHECK(!edgeCenter(bone, 37));
    // Two round ducts cut to meet at an angle meet in an ellipse, half on
    // each side: curved, with no center to click.
    const vtkSmartPointer<vtkPolyData> mitre = geometryEdges(mesh("duct-mitre.step", 1));
    std::set<int> centered;
    for (int e = 1; e <= 10; ++e)
        if (edgeCenter(mitre, e))
            centered.insert(e);
    CHECK((centered == std::set<int>{2, 4, 5, 8, 9}));  // the file's five drawn CIRCLEs; 3 and 6 are its ELLIPSEs
    // The box seen along z, a pixel to 0.1 mm: a corner within reach, of the
    // two in line the nearer; along an edge, away from its ends, no place.
    const vtkSmartPointer<vtkPolyData> box = geometryEdges(mesh("box.step", 1));
    auto drawn = [](const double *p) { return std::array<double, 3>{10 * p[0], 10 * p[1], -p[2]}; };
    const auto corner = cornerOrCenter(box, {103, 196}, 8, drawn);
    CHECK(corner && !corner->center && corner->at == (std::array<double, 3>{10, 20, 30}));
    CHECK(!cornerOrCenter(box, {110, 196}, 8, drawn) && !cornerOrCenter(box, {100, 100}, 8, drawn));
    // And a round edge clicked anywhere along it is its center.
    const auto hole = cornerOrCenter(geometryEdges(mesh("boxhole.step", 1)), {50, 121}, 8, drawn);
    CHECK(hole && hole->center && std::abs(hole->at[0] - 5) < 1e-6 && std::abs(hole->at[1] - 10) < 1e-6 && std::abs(hole->at[2] - 30) < 1e-9);
}

// Gmsh's hexahedra (and so any element with four-cornered faces): the
// box meshed by the Gmsh toolkit with 20-node hexahedra (fixture
// calculix/box-gmsh-hex-force), its surface drawn as gf_mesh's is. By
// hand: the box's surface is 2 (10 x 20 + 10 x 30 + 20 x 30) = 2200 mm2,
// each face's its own (Face1 and 2: 600; 3 and 4: 300; 5 and 6: 200), and
// the triangles turned outward enclose its 6000 mm3.
CASE(a_mesh_of_hexahedra_has_its_surface_drawn_face_by_face)
{
    const QString dir = QString(GF_FIXTURES) + "/calculix/box-gmsh-hex-force/";
    QFile f(dir + "geometry.json");
    CHECK(f.open(QIODevice::ReadOnly));
    QString error;
    const gf::core::ResultsSeries mesh = gf::gmsh::namedMesh(gf::gmsh::readMsh(dir + "mesh.msh"),
                                                             QJsonDocument::fromJson(f.readAll()).object(), {}, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        return;
    vtkSmartPointer<vtkPolyData> surface = outerSurface(mesh);
    vtkDataArray *face = surface->GetCellData()->GetArray("face");
    CHECK(face && surface->GetNumberOfCells() > 0);
    if (!face)
        return;
    std::map<int, double> area;
    double volume = 0;
    for (vtkIdType t = 0; t < surface->GetNumberOfCells(); ++t) {
        vtkIdType n;
        const vtkIdType *p;
        surface->GetCellPoints(t, n, p);
        double a[3], b[3], c[3];
        surface->GetPoint(p[0], a);
        surface->GetPoint(p[1], b);
        surface->GetPoint(p[2], c);
        area[int(face->GetTuple1(t))] += vtkTriangle::TriangleArea(a, b, c);
        volume += (a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0])
                   + a[2] * (b[0] * c[1] - b[1] * c[0]))
                  / 6;
    }
    const std::map<int, double> byHand = {{1, 600}, {2, 600}, {3, 300}, {4, 300}, {5, 200}, {6, 200}};
    CHECK(area.size() == 6);
    for (const auto &[g, a] : byHand)
        CHECK(area.count(g) && std::abs(area[g] - a) < 1e-9 * a);
    CHECK(std::abs(volume - 6000) < 1e-9 * 6000);
    // Its edges drawn once each, through the middle nodes: on a face of
    // 4 x 6 hexahedra (Face1, 20 x 30 mm at 5 mm), 4 x 7 + 6 x 5 = 58
    // sides, two lines each; the box's six faces share their rims.
    vtkSmartPointer<vtkPolyData> edges = outerEdges(mesh);
    // Sides on the box: each face a grid of i x j cells has i (j + 1) + j (i + 1)
    // sides; a rim side is on two faces. Faces 1, 2: 4 x 6; 3, 4: 2 x 6; 5, 6: 2 x 4.
    auto sides = [](int i, int j) { return i * (j + 1) + j * (i + 1); };
    const int rims = 4 * (2 + 4 + 6);  // the 12 box edges, cut 2, 4 or 6 times, 4 of each
    const int all = 2 * (sides(4, 6) + sides(2, 6) + sides(2, 4)) - rims;
    CHECK(edges->GetNumberOfLines() == 2 * all);
}

// The far of two 10 mm cubes hidden: the near one is closed by the face they meet
// at, now seen and facing out of it, along +x; with none hidden, only the outside.
CASE(a_hidden_solid_uncovers_the_face_it_was_joined_by)
{
    for (int order : {1, 2}) {
        QString error;
        const ResultsSeries m = meshStep(QString(GF_FIXTURES) + "/step/twoboxes.step", {4, order}, &error);
        CHECK(error.isEmpty());
        const auto every = solidSurfaces(m), edges = solidEdges(m), outside = outerSurface(m);
        const auto all = withoutSolids(every, {});
        CHECK(all->GetNumberOfCells() == outside->GetNumberOfCells() && std::abs(enclosed(all) - 2000) < 1e-6);
        CHECK(withoutSolids(edges, {})->GetNumberOfLines() == outerEdges(m)->GetNumberOfLines());
        const int bond = [&] {  // the one face of two solids
            for (int f = 1;; ++f)
                if (solidsOfFace(m, f).size() != 1)
                    return f;
        }();
        CHECK(solidsOfFace(m, bond).size() == 2 && !outwardNormal(outside, {bond}, &error));
        const int near = m.sets.empty() ? 0 : solidSignature(m, 1)->centre[0] < 10 ? 1 : 2;
        for (int hidden : {near, 3 - near}) {
            const auto shown = withoutSolids(every, {hidden}), lines = withoutSolids(edges, {hidden});
            CHECK(std::abs(enclosed(shown) - 1000) < 1e-6);
            const auto n = outwardNormal(shown, {bond}, &error);
            CHECK(n && std::abs((*n)[0] - (hidden == near ? -1 : 1)) < 1e-9);
            double b[6];
            lines->GetCellsBounds(b);
            CHECK(std::abs(b[1] - b[0] - 10) < 1e-9 && lines->GetNumberOfLines() > 0);
            // A closed surface of T element faces has 3 T / 2 edges.
            CHECK(2 * lines->GetNumberOfLines() == 3 * shown->GetNumberOfCells() / (order == 2 ? 2 : 1));
        }
        CHECK(withoutSolids(every, {1, 2})->GetNumberOfCells() == 0);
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
