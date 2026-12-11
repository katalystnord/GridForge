// The polyhedral dual of GridForge's tetrahedra (src/mesh/Dual.h), and its
// hand-off as an OpenFOAM case's mesh (src/openfoam/PolyMeshWriter.h),
// read back by VTK's own OpenFOAM reader (vtkOpenFOAMReader, Kitware's,
// not ours).
//
// The answers by hand: the dual has a cell for each node of the
// tetrahedra; every cell is closed and of positive volume; on a part whose
// faces are flat, the cells fill it exactly (the box: 6000 mm3) and each
// geometry face's patch tiles it exactly (the box's faces: 600, 600, 300,
// 300, 200, 200 mm2).

#include "core/PolyMesh.h"
#include "mesh/Dual.h"
#include "mesh/Layers.h"
#include "mesh/Mesher.h"
#include "mesh/Surface.h"
#include "openfoam/PolyMeshWriter.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkCompositeDataSet.h>
#include <vtkGenericCell.h>
#include <vtkIdList.h>
#include <vtkInformation.h>
#include <vtkMultiBlockDataSet.h>
#include <vtkNew.h>
#include <vtkOpenFOAMReader.h>
#include <vtkPolyData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <vector>

using gf::core::PolyMesh;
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

ResultsSeries tetrahedra(const char *step, double size)
{
    QString error;
    ResultsSeries m = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/" + step, {size, 1}, &error);
    if (!error.isEmpty())
        std::printf("  (%s: %s)\n", step, qPrintable(error));
    return m;
}

bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance * std::abs(b); }

} // namespace

CASE(each_node_of_the_box_becomes_a_closed_cell_and_together_they_fill_it)
{
    const ResultsSeries tets = tetrahedra("box.step", 5);
    QString error;
    const PolyMesh dual = gf::mesh::dualMesh(tets, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    CHECK(dual.cells == tets.points.front().grid->GetNumberOfPoints());
    const gf::mesh::PolyQuality q = gf::mesh::measure(dual);
    CHECK(q.notClosed == 0 && q.notPositive == 0 && q.outOfOrder == 0);
    CHECK(near(q.volume, 6000, 1e-12));
    // A patch per geometry face, named as the mesh's sets, each tiling its
    // face exactly.
    const double areas[6] = {600, 600, 300, 300, 200, 200};
    CHECK(dual.patches.size() == 6);
    for (size_t p = 0; p < dual.patches.size() && p < 6; ++p) {
        CHECK(dual.patches[p].name == QString("Face%1").arg(p + 1));
        CHECK(near(q.patchArea[p], areas[p], 1e-12));
    }
    CHECK(q.maxNonOrthogonality < 90 && q.sound());
    std::printf("  (box: %d cells from %lld tetrahedra; non-orthogonality %.1f at most, %.1f on average)\n", dual.cells,
                (long long)tets.points.front().grid->GetNumberOfCells(), q.maxNonOrthogonality,
                q.averageNonOrthogonality);
}

CASE(the_faces_are_in_the_order_a_finite_volume_solver_asks)
{
    QString error;
    const PolyMesh dual = gf::mesh::dualMesh(tetrahedra("box.step", 5), &error);
    // Internal faces first, by owner then neighbour, owner below
    // neighbour; then the patches in runs that cover the rest exactly.
    bool ordered = true;
    for (int f = 0; f < dual.internalFaces(); ++f) {
        ordered = ordered && dual.owner[f] < dual.neighbour[f];
        if (f > 0)
            ordered = ordered && (dual.owner[f - 1] < dual.owner[f]
                                  || (dual.owner[f - 1] == dual.owner[f] && dual.neighbour[f - 1] < dual.neighbour[f]));
    }
    CHECK(ordered);
    int at = dual.internalFaces();
    for (const gf::core::PolyPatch &p : dual.patches) {
        CHECK(p.start == at && p.size > 0);
        at += p.size;
    }
    CHECK(at == int(dual.faces.size()) && dual.owner.size() == dual.faces.size());
    // Every cell has faces; every point is used.
    std::set<int> owners(dual.owner.begin(), dual.owner.end());
    owners.insert(dual.neighbour.begin(), dual.neighbour.end());
    CHECK(int(owners.size()) == dual.cells);
    std::set<int> used;
    for (const auto &f : dual.faces)
        used.insert(f.begin(), f.end());
    CHECK(used.size() == dual.points.size());
}

CASE(touching_solids_joined_share_their_face_inside_and_a_curved_hole_stays_closed)
{
    QString error;
    // The two boxes joined: the face between them is inside, no patch.
    const PolyMesh two = gf::mesh::dualMesh(tetrahedra("twoboxes.step", 5), &error);
    CHECK(error.isEmpty());
    gf::mesh::PolyQuality q = gf::mesh::measure(two);
    CHECK(q.sound() && near(q.volume, 2000, 1e-12) && two.patches.size() == 10);
    // The box with a hole: the hole's surface is curved, so its patch is
    // made of chords and the volume is near, not exact; every cell closed.
    const ResultsSeries holed = tetrahedra("boxhole.step", 3);
    const PolyMesh hole = gf::mesh::dualMesh(holed, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (boxhole: %s)\n", qPrintable(error));
    q = gf::mesh::measure(hole);
    CHECK(q.sound() && hole.patches.size() == 7);
    // OpenCASCADE's volume of the box with the hole (box.geo less the
    // cylinder): within 1 % of it.
    CHECK(near(q.volume, 5623.0088815692106, 1e-2));
    // Each patch against the tetrahedra's own outside triangles on its
    // face (the dual cannot follow the geometry better than they do). By
    // hand: the hole (radius 2) is cut into 12 chords at this size, so the
    // flat faces around it hold 200 - 3 r^2 = 188 mm2 of triangles (a
    // dodecagon's area is 3 r^2); a flat patch tiles its triangles exactly.
    // On the hole, the dual's fans join the triangles' centres across
    // each 30-degree fold, inside the chords by cos(15) at most: the patch
    // lies between the triangles' area times cos(15) and that area.
    std::map<int, double> tri;
    {
        vtkSmartPointer<vtkPolyData> surface = gf::mesh::outerSurface(holed);
        vtkDataArray *face = surface->GetCellData()->GetArray("face");
        for (vtkIdType t = 0; t < surface->GetNumberOfCells(); ++t) {
            vtkIdType n;
            const vtkIdType *p;
            surface->GetCellPoints(t, n, p);
            double a[3], b[3], c[3];
            surface->GetPoint(p[0], a);
            surface->GetPoint(p[1], b);
            surface->GetPoint(p[2], c);
            const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            tri[int(face->GetTuple1(t))] += 0.5 * std::sqrt(std::pow(u[1] * v[2] - u[2] * v[1], 2)
                                                            + std::pow(u[2] * v[0] - u[0] * v[2], 2)
                                                            + std::pow(u[0] * v[1] - u[1] * v[0], 2));
        }
    }
    // (The circle's nodes lie on it to OpenCASCADE's projection, a few
    // parts in a billion: 188.0000004.)
    CHECK(near(tri[3], 188, 1e-8) && near(tri[5], 188, 1e-8));
    for (size_t p = 0; p < hole.patches.size() && p < 6; ++p)
        CHECK(hole.patches[p].name == QString("Face%1").arg(p + 1) && near(q.patchArea[p], tri[int(p) + 1], 1e-12));
    CHECK(hole.patches.size() == 7 && q.patchArea[6] <= tri[7] && q.patchArea[6] >= tri[7] * std::cos(15 * 3.14159265358979323846 / 180));
    std::printf("  (boxhole: volume %.4f; non-orthogonality %.1f at most)\n", q.volume, q.maxNonOrthogonality);
}

CASE(a_triangle_on_two_faces_by_its_corners_takes_the_face_its_neighbours_lie_in)
{
    // A triangle whose corners all lie where two faces meet (a curved
    // edge can do this) is on both faces by its corners. Made so here: one
    // triangle on the box's y = 0 face (Face3), its corners put in Face1's
    // set too. Its neighbours on Face3 lie as it does; Face1's are square
    // to it. It must stay on Face3, so the patches still tile 600 and 300.
    ResultsSeries tets = tetrahedra("box.step", 5);
    vtkUnstructuredGrid *g = tets.points.front().grid;
    gf::core::NamedSet *face1 = nullptr, *face3 = nullptr;
    for (gf::core::NamedSet &set : tets.sets)
        if (set.nodes && set.name == "Face1")
            face1 = &set;
        else if (set.nodes && set.name == "Face3")
            face3 = &set;
    CHECK(face1 && face3);
    if (!face1 || !face3)
        return;
    // A triangle of Face3 none of whose corners is on Face1 (x > 0).
    vtkSmartPointer<vtkPolyData> surface = gf::mesh::outerSurface(tets);
    vtkDataArray *face = surface->GetCellData()->GetArray("face");
    vtkIdType chosen = -1;
    for (vtkIdType t = 0; t < surface->GetNumberOfCells() && chosen < 0; ++t) {
        if (int(face->GetTuple1(t)) != 3)
            continue;
        vtkIdType n;
        const vtkIdType *p;
        surface->GetCellPoints(t, n, p);
        bool inside = true;
        for (vtkIdType k = 0; k < 3; ++k)
            inside = inside && g->GetPoint(p[k])[0] > 1e-9;
        if (inside)
            chosen = t;
    }
    CHECK(chosen >= 0);
    vtkIdType n;
    const vtkIdType *p;
    surface->GetCellPoints(chosen, n, p);
    for (vtkIdType k = 0; k < 3; ++k)
        face1->members.push_back(p[k]);
    QString error;
    const PolyMesh dual = gf::mesh::dualMesh(tets, &error);
    CHECK(error.isEmpty());
    const gf::mesh::PolyQuality q = gf::mesh::measure(dual);
    CHECK(q.sound() && dual.patches.size() == 6);
    CHECK(dual.patches.size() == 6 && near(q.patchArea[0], 600, 1e-12) && near(q.patchArea[2], 300, 1e-12));
}

// The checks OpenFOAM's checkMesh makes by default, on meshes made by
// hand with answers worked by hand (its definitions: OpenFOAM-dev,
// src/meshCheck/primitiveMeshCheck.C, read 2026-12-11).
namespace {
// A box from lo to hi as one cell's six faces, turned out of it: x- x+
// y- y+ z- z+. Points are added to mesh.
std::vector<std::vector<int>> boxFaces(PolyMesh &mesh, std::array<double, 3> lo, std::array<double, 3> hi)
{
    const int at = int(mesh.points.size());
    for (int k = 0; k < 8; ++k)
        mesh.points.push_back({k & 1 ? hi[0] : lo[0], k & 2 ? hi[1] : lo[1], k & 4 ? hi[2] : lo[2]});
    auto q = [&](int a, int b, int c, int d) { return std::vector<int>{at + a, at + b, at + c, at + d}; };
    return {q(0, 4, 6, 2), q(1, 3, 7, 5), q(0, 1, 5, 4), q(2, 6, 7, 3), q(0, 2, 3, 1), q(4, 5, 7, 6)};
}
} // namespace

CASE(a_finite_volume_mesh_is_checked_as_openfoams_checkmesh_checks_it)
{
    // A unit cube A beside a box B, x 1 to 2, y 0 to 3, z 0 to 1. B's
    // side at x = 1 is two faces: the cube's face between them (y 0 to 1)
    // and a boundary face (y 1 to 3). By hand, the shared face: the
    // centres' line d = (1.5, 1.5, 0.5) - (0.5, 0.5, 0.5) = (1, 1, 0), at
    // 45 degrees to its normal; it crosses the face's plane at y = 1, the
    // face's centre at y = 0.5: 0.5 off, over the face's reach that way,
    // 0.5 (more than a fifth of |d|, 0.28): skewness 1. B's boundary face
    // on x = 1: centre (1, 2, 0.5), 0.5 off the normal through B's
    // centre, over its reach of 1: 0.5. B's faces' areas on x, y and z:
    // 6, 2 and 6: aspect ratio 3 (against a cube of volume 3,
    // 14 / 6 / 3^(2/3) = 1.12).
    PolyMesh m;
    // A's corners 0 to 7 (x by 1, y by 2, z by 4); B's own beyond them.
    m.faces = boxFaces(m, {0, 0, 0}, {1, 1, 1});
    for (const std::array<double, 3> &x : std::vector<std::array<double, 3>>{
             {1, 3, 0}, {2, 0, 0}, {2, 3, 0}, {1, 3, 1}, {2, 0, 1}, {2, 3, 1}})
        m.points.push_back(x);  // 8 to 13
    // The shared face (A's x+, 1 3 7 5) first, owned by A; A's others.
    std::swap(m.faces[0], m.faces[1]);
    m.owner = {0, 0, 0, 0, 0, 0};
    m.neighbour = {1};
    // B's, each turned out of it (worked by hand from two edges' cross
    // product): x- above y = 1, x+, y-, y+, z- and z+ (five points each,
    // through (1, 1, z), so every edge is used once each way).
    for (const std::vector<int> &f : std::vector<std::vector<int>>{
             {3, 7, 11, 8}, {9, 10, 13, 12}, {1, 9, 12, 5}, {8, 11, 13, 10}, {1, 3, 8, 10, 9}, {5, 12, 13, 11, 7}}) {
        m.faces.push_back(f);
        m.owner.push_back(1);
    }
    m.cells = 2;
    m.patches = {{"walls", 1, int(m.faces.size()) - 1}};
    gf::mesh::PolyQuality q = gf::mesh::measure(m);
    CHECK(q.notClosed == 0 && q.openEdges == 0 && near(q.volume, 4, 1e-12));
    CHECK(near(q.maxNonOrthogonality, 45, 1e-9) && q.severeNonOrthogonal == 0);
    CHECK(near(q.maxSkewness, 1, 1e-9) && q.skewFaces == 0);
    CHECK(near(q.maxAspectRatio, 3, 1e-9) && q.highAspectCells == 0);
    CHECK(q.wrongPyramids == 0 && q.noArea == 0 && q.boundaryOpenness < 1e-12);
    CHECK(q.sound() && gf::mesh::unsound(q).isEmpty());
    if (!q.sound() || std::abs(q.maxSkewness - 1) > 1e-9)
        std::printf("  (two cells: %s; %s)\n", qPrintable(gf::mesh::unsound(q).join("; ")),
                    qPrintable(gf::mesh::soundness(q)));

    // A box 1 by 1 by 2000: its sides' areas on x and y 4000 each, on z 2:
    // aspect ratio 2000, over checkMesh's 1000.
    PolyMesh tall;
    tall.faces = boxFaces(tall, {0, 0, 0}, {1, 1, 2000});
    tall.owner.assign(6, 0);
    tall.cells = 1;
    tall.patches = {{"walls", 0, 6}};
    q = gf::mesh::measure(tall);
    CHECK(near(q.maxAspectRatio, 2000, 1e-12) && q.highAspectCells == 1 && !q.sound());
    CHECK(gf::mesh::unsound(q) == QStringList{"1 cell of aspect ratio over 1000 (2000 at most)"});

    // A cube with its top turned into it: the cell no longer closes, the
    // boundary's areas sum to 2 of their 6, and the top's pyramid from the
    // centre is of negative volume (-1/6).
    PolyMesh turned;
    turned.faces = boxFaces(turned, {0, 0, 0}, {1, 1, 1});
    std::reverse(turned.faces[5].begin(), turned.faces[5].end());
    turned.owner.assign(6, 0);
    turned.cells = 1;
    turned.patches = {{"walls", 0, 6}};
    q = gf::mesh::measure(turned);
    CHECK(q.wrongPyramids == 1 && near(q.boundaryOpenness, 1.0 / 3, 1e-12) && !q.sound());
    const QStringList words = gf::mesh::unsound(q);
    CHECK(words.contains("the boundary not closed (its faces' areas sum to 0.333 of their total)"));
    CHECK(words.contains("1 face pyramid of negative volume (a face turned the wrong way, or a cell's centre outside "
                         "it)"));
}

CASE(the_average_non_orthogonality_is_checkmeshs_angle_of_the_mean_cosine)
{
    // checkMesh's average is the angle whose cosine is the faces' mean
    // cosine (OpenFOAM 14, src/meshCheck/polyMeshCheck/
    // polyMeshCheckQuality.C: radToDeg(acos(sumDDotS/nDDotS))), not the
    // mean of the angles. Its own run on a plate's tetrahedra said 16.08
    // where the mean of the angles was 14.4. Here: the two cells of the
    // test above (their face at 45 degrees) and a unit cube C beside A on
    // x-, sharing A's x- face square on (0 degrees). The mean angle is
    // 22.5; checkMesh's, acos((cos 45 + 1) / 2) = 31.40 degrees.
    PolyMesh m;
    m.faces = boxFaces(m, {0, 0, 0}, {1, 1, 1});
    for (const std::array<double, 3> &x : std::vector<std::array<double, 3>>{
             {1, 3, 0}, {2, 0, 0}, {2, 3, 0}, {1, 3, 1}, {2, 0, 1}, {2, 3, 1}})
        m.points.push_back(x);  // 8 to 13
    for (const std::array<double, 3> &x : std::vector<std::array<double, 3>>{
             {-1, 0, 0}, {-1, 1, 0}, {-1, 0, 1}, {-1, 1, 1}})
        m.points.push_back(x);  // 14 to 17
    // A's x+ (shared with B) and x- (shared with C) first, both owned by A.
    std::swap(m.faces[0], m.faces[1]);
    m.owner = {0, 0, 0, 0, 0, 0};
    m.neighbour = {1, 2};
    for (const std::vector<int> &f : std::vector<std::vector<int>>{
             {3, 7, 11, 8}, {9, 10, 13, 12}, {1, 9, 12, 5}, {8, 11, 13, 10}, {1, 3, 8, 10, 9}, {5, 12, 13, 11, 7}}) {
        m.faces.push_back(f);
        m.owner.push_back(1);
    }
    // C's own, turned out of it: x-, y-, y+, z-, z+.
    for (const std::vector<int> &f : std::vector<std::vector<int>>{
             {14, 16, 17, 15}, {14, 0, 4, 16}, {15, 17, 6, 2}, {14, 15, 2, 0}, {16, 4, 6, 17}}) {
        m.faces.push_back(f);
        m.owner.push_back(2);
    }
    m.cells = 3;
    m.patches = {{"walls", 2, int(m.faces.size()) - 2}};
    const gf::mesh::PolyQuality q = gf::mesh::measure(m);
    CHECK(q.notClosed == 0 && q.openEdges == 0 && q.outOfOrder == 0 && near(q.volume, 5, 1e-12));
    CHECK(near(q.maxNonOrthogonality, 45, 1e-9));
    const double expected = std::acos((std::sqrt(0.5) + 1) / 2) * 180 / 3.14159265358979323846;
    CHECK(near(q.averageNonOrthogonality, expected, 1e-9));
    if (!near(q.averageNonOrthogonality, expected, 1e-9))
        std::printf("  (average %.6f, expected %.6f)\n", q.averageNonOrthogonality, expected);
}

CASE(quadratic_tetrahedra_are_refused_by_name)
{
    QString error;
    const ResultsSeries tets = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {5, 2}, &error);
    CHECK(gf::mesh::dualMesh(tets, &error).cells == 0);
    CHECK(error == "the dual is made of linear tetrahedra; this mesh has quadratic ones (order 2)");
}

CASE(the_case_is_read_by_vtks_own_openfoam_reader_as_written)
{
    QString error;
    const PolyMesh dual = gf::mesh::dualMesh(tetrahedra("box.step", 5), &error);
    QTemporaryDir dir;
    const QString caseDir = dir.filePath("box-dual");
    // In metres, as OpenFOAM reads points (user guide 4.1.1.1, "a vector
    // in units of metres"): the box's 10 x 20 x 30 mm is 0.01 x 0.02 x 0.03.
    CHECK(gf::openfoam::writeCase(dual, caseDir, "box-dual", 0.001, &error) && error.isEmpty());
    for (const char *f : {"constant/polyMesh/points", "constant/polyMesh/faces", "constant/polyMesh/owner",
                          "constant/polyMesh/neighbour", "constant/polyMesh/boundary", "system/controlDict",
                          "box-dual.foam"})
        CHECK(QFile::exists(QDir(caseDir).filePath(f)));
    vtkNew<vtkOpenFOAMReader> reader;
    reader->SetFileName(QDir(caseDir).filePath("box-dual.foam").toUtf8().constData());
    reader->UpdateInformation();
    reader->EnableAllPatchArrays();
    reader->Update();
    vtkMultiBlockDataSet *out = reader->GetOutput();
    CHECK(out && out->GetNumberOfBlocks() >= 1);
    if (!out || out->GetNumberOfBlocks() == 0)
        return;
    // The internal mesh: one polyhedron per cell, each closed, filling the
    // box (its volume from the faces VTK read: the divergence theorem).
    auto *internal = vtkUnstructuredGrid::SafeDownCast(out->GetBlock(0));
    CHECK(internal && internal->GetNumberOfCells() == dual.cells);
    if (!internal)
        return;
    double volume = 0;
    vtkNew<vtkGenericCell> cell;
    for (vtkIdType c = 0; c < internal->GetNumberOfCells(); ++c) {
        // A polyhedron, or the shape VTK's reader finds in one: a cell at
        // the box's corner with six four-sided faces it reads as a
        // hexahedron (4 of the 8, by how their triangles fall).
        CHECK(internal->GetCellType(c) == VTK_POLYHEDRON || internal->GetCellType(c) == VTK_HEXAHEDRON);
        internal->GetCell(c, cell);
        for (int f = 0; f < cell->GetNumberOfFaces(); ++f) {
            vtkCell *face = cell->GetFace(f);
            const vtkIdType n = face->GetNumberOfPoints();
            double a[3];
            face->GetPoints()->GetPoint(0, a);
            for (vtkIdType k = 1; k + 1 < n; ++k) {
                double b[3], e[3];
                face->GetPoints()->GetPoint(k, b);
                face->GetPoints()->GetPoint(k + 1, e);
                volume += (a[0] * (b[1] * e[2] - b[2] * e[1]) - a[1] * (b[0] * e[2] - b[2] * e[0])
                           + a[2] * (b[0] * e[1] - b[1] * e[0]))
                          / 6;
            }
        }
    }
    // VTK orients each polyhedron's faces its own way: the magnitude is
    // the check.
    // VTK keeps the points it reads as floats: to a float's digits.
    CHECK(near(std::abs(volume), 6000e-9, 1e-5));
    double bounds[6];
    internal->GetBounds(bounds);
    CHECK(near(bounds[1] - bounds[0], 0.01, 1e-6) && near(bounds[3] - bounds[2], 0.02, 1e-6)
          && near(bounds[5] - bounds[4], 0.03, 1e-6));
    std::printf("  (VTK's reader: %lld cells, volume %.6g m3)\n", (long long)internal->GetNumberOfCells(), volume);
    // The patches by name, each of its faces.
    std::map<std::string, vtkIdType> patches;
    auto *boundary = vtkMultiBlockDataSet::SafeDownCast(out->GetBlock(1));
    for (unsigned b = 0; boundary && b < boundary->GetNumberOfBlocks(); ++b)
        if (auto *p = vtkPolyData::SafeDownCast(boundary->GetBlock(b)))
            patches[boundary->GetMetaData(b)->Get(vtkCompositeDataSet::NAME())] = p->GetNumberOfCells();
    CHECK(patches.size() == 6);
    for (const gf::core::PolyPatch &p : dual.patches)
        CHECK(patches.count(p.name.toStdString()) && patches[p.name.toStdString()] == p.size);
}

CASE(the_dual_with_wall_layers_is_read_by_vtks_reader_as_written)
{
    // Polyhedra inside, prisms at the box's four long sides (mesh/Layers,
    // dualWithLayers), through the case files and VTK's reader: as many
    // cells, filling 6000 mm3.
    QString error;
    gf::mesh::LayerRecipe r;
    r.walls = {3, 4, 5, 6};
    r.firstThickness = 0.5;
    gf::mesh::LayerReport report;
    const PolyMesh poly = gf::mesh::dualWithLayers(gf::mesh::addLayers(tetrahedra("box.step", 5), r, &report, &error),
                                                   &error);
    CHECK(error.isEmpty());
    QTemporaryDir dir;
    const QString caseDir = dir.filePath("layered");
    CHECK(gf::openfoam::writeCase(poly, caseDir, "layered", 0.001, &error));
    vtkNew<vtkOpenFOAMReader> reader;
    reader->SetFileName(QDir(caseDir).filePath("layered.foam").toUtf8().constData());
    reader->Update();
    auto *internal = vtkUnstructuredGrid::SafeDownCast(reader->GetOutput()->GetBlock(0));
    CHECK(internal && internal->GetNumberOfCells() == poly.cells);
    if (!internal)
        return;
    double volume = 0;
    vtkNew<vtkGenericCell> cell;
    for (vtkIdType c = 0; c < internal->GetNumberOfCells(); ++c) {
        internal->GetCell(c, cell);
        double v = 0;
        for (int f = 0; f < cell->GetNumberOfFaces(); ++f) {
            vtkCell *face = cell->GetFace(f);
            double a[3];
            face->GetPoints()->GetPoint(0, a);
            for (vtkIdType k = 1; k + 1 < face->GetNumberOfPoints(); ++k) {
                double b[3], e[3];
                face->GetPoints()->GetPoint(k, b);
                face->GetPoints()->GetPoint(k + 1, e);
                v += (a[0] * (b[1] * e[2] - b[2] * e[1]) - a[1] * (b[0] * e[2] - b[2] * e[0])
                      + a[2] * (b[0] * e[1] - b[1] * e[0]))
                     / 6;
            }
        }
        volume += std::abs(v);
    }
    CHECK(near(volume, 6000e-9, 1e-5));  // in metres; VTK reads the points as floats
    std::printf("  (VTK's reader: %lld cells, volume %.6f)\n", (long long)internal->GetNumberOfCells(), volume);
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
