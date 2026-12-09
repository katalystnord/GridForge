// Netgen's RepairSecondOrder (our fork), on quadratic tetrahedra made by
// hand and folded on purpose: a middle node pushed so far that the
// element turns inside out. Whether Netgen folds one when it meshes a part
// differs between machines (the ring folded one here, none on CI), so
// the repair is held to these, the same everywhere.

#include "mesh/Quality.h"

#include <meshing.hpp>

#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <utility>
#include <vector>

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

// Netgen's TET10: corners, then the middle nodes of 01 02 03 12 13 23.
constexpr int edges[6][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};
const double corner[4][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

// One straight TET10; with its four sides as surface elements (TRIG6)
// when onSurface, so that every middle node is on the surface.
struct Tet {
    netgen::Mesh mesh;
    netgen::PointIndex p[10];
    explicit Tet(bool onSurface)
    {
        for (int i = 0; i < 4; ++i)
            p[i] = mesh.AddPoint(netgen::Point<3>(corner[i][0], corner[i][1], corner[i][2]));
        for (int k = 0; k < 6; ++k) {
            const auto *a = corner[edges[k][0]], *b = corner[edges[k][1]];
            p[4 + k] = mesh.AddPoint(netgen::Point<3>((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2));
        }
        mesh.AddFaceDescriptor(netgen::FaceDescriptor(1, 1, 0, 0));
        netgen::Element el(netgen::TET10);
        for (int i = 0; i < 10; ++i)
            el[i] = p[i];
        el.SetIndex(netgen::VolumeRegionIndex::FromNr1(1));
        mesh.AddVolumeElement(el);
        if (onSurface) {
            // Each side: its corners and the middle nodes of its edges, as
            // TRIG6 orders them (the middle node opposite each corner).
            auto middle = [&](int a, int b) {
                for (int k = 0; k < 6; ++k)
                    if ((edges[k][0] == a && edges[k][1] == b) || (edges[k][0] == b && edges[k][1] == a))
                        return p[4 + k];
                return netgen::PointIndex();
            };
            for (const auto &s : {std::array<int, 3>{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {0, 3, 2}}) {
                netgen::Element2d tri(netgen::TRIG6);
                tri[0] = p[s[0]];
                tri[1] = p[s[1]];
                tri[2] = p[s[2]];
                tri[3] = middle(s[1], s[2]);
                tri[4] = middle(s[0], s[2]);
                tri[5] = middle(s[0], s[1]);
                tri.SetIndex(netgen::FaceRegionIndex::FromNr1(1));
                mesh.AddSurfaceElement(tri);
            }
        }
    }
    netgen::Point<3> at(int i) { return mesh[p[i]]; }
    void put(int i, double x, double y, double z) { mesh[p[i]] = netgen::Point<3>(x, y, z); }
    // Judged by GridForge's own check (mesh/Quality), written apart from
    // the fork's: VTK's order is corners, then 01 12 20 03 13 23.
    long long folded()
    {
        vtkNew<vtkPoints> points;
        for (int i = 0; i < 10; ++i)
            points->InsertNextPoint(at(i)(0), at(i)(1), at(i)(2));
        vtkNew<vtkUnstructuredGrid> g;
        g->SetPoints(points);
        const vtkIdType ids[10] = {0, 1, 2, 3, 4, 7, 5, 6, 8, 9};
        g->InsertNextCell(VTK_QUADRATIC_TETRA, 10, ids);
        const gf::mesh::Quality q = gf::mesh::measure(g);
        return q.folded + q.inverted;
    }
};

double dist(const netgen::Point<3> &a, const netgen::Point<3> &b)
{
    return std::hypot(a(0) - b(0), a(1) - b(1), a(2) - b(2));
}

} // namespace

// A sound element is left as it is.
CASE(a_sound_element_is_left_alone)
{
    Tet t(true);
    t.put(4, 0.5, -0.1, 0);  // bowed a little, as a curved face would
    const netgen::Point<3> before = t.at(4);
    const netgen::SecondOrderRepair r = netgen::Refinement::RepairSecondOrder(t.mesh);
    CHECK(r.folded == 0 && r.mended == 0 && r.left == 0);
    CHECK(dist(t.at(4), before) == 0);
    CHECK(t.folded() == 0);
}

// Middle nodes inside the part are put straight: that costs the
// geometry nothing.
CASE(a_middle_node_inside_is_put_straight)
{
    Tet t(false);
    t.put(4, 0.5, 0.9, 0.9);  // edge 01's middle, pushed across the element
    CHECK(t.folded() == 1);
    const netgen::SecondOrderRepair r = netgen::Refinement::RepairSecondOrder(t.mesh);
    CHECK(r.folded == 1 && r.mended == 1 && r.left == 0);
    CHECK(r.drawnIn == 0 && r.maxOffset == 0);
    CHECK(dist(t.at(4), netgen::Point<3>(0.5, 0, 0)) < 1e-15);
    CHECK(t.folded() == 0);
}

// A middle node on the surface is drawn towards straight, no further than
// needed, and how far it moved from where the geometry put it is said.
CASE(a_middle_node_on_the_surface_is_drawn_in_no_further_than_needed)
{
    Tet t(true);
    // At (0.5, 0.4, 0.4) it is folded; drawn in to half its bow, still;
    // to a quarter, sound (worked out apart, 2026-12-09, with the same
    // Jacobian in numpy): so it moves three quarters of the way.
    const netgen::Point<3> pushed(0.5, 0.4, 0.4);
    t.put(4, pushed(0), pushed(1), pushed(2));
    CHECK(t.folded() == 1);
    const netgen::SecondOrderRepair r = netgen::Refinement::RepairSecondOrder(t.mesh);
    std::printf("  (moved %.4f of %.4f)\n", r.maxOffset, dist(pushed, netgen::Point<3>(0.5, 0, 0)));
    CHECK(r.folded == 1 && r.mended == 1 && r.left == 0 && r.drawnIn > 0);
    CHECK(t.folded() == 0);
    // Moved by what it says, and not all the way, where part of the way does.
    CHECK(std::abs(dist(t.at(4), pushed) - r.maxOffset) < 1e-12);
    CHECK(std::abs(r.maxOffset - 0.75 * dist(pushed, netgen::Point<3>(0.5, 0, 0))) < 1e-12);
    // The other middle nodes, sound where they were, not moved at all.
    for (int k = 1; k < 6; ++k) {
        const auto *a = corner[edges[k][0]], *b = corner[edges[k][1]];
        CHECK(dist(t.at(4 + k), netgen::Point<3>((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2)) == 0);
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
    return failures ? 1 : 0;
}
