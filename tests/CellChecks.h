#pragma once

// Checks on VTK cells, whichever file they came from: every node
// where VTK's cell definition expects it, and the volume they enclose.
// Shared by the hand-off tests (ccx's results, Gmsh's meshes).

#include <vtkCell.h>
#include <vtkCellType.h>
#include <vtkUnstructuredGrid.h>
#include <vector>
#include <vtkPoints.h>
#include <vtkNew.h>
#include <vtkGenericCell.h>

#include "core/ResultsSeries.h"
#include "core/SideFaces.h"

#include <algorithm>
#include <array>
#include <map>
#include <cmath>

#include <QStringList>

namespace gf::test {

inline std::array<double, 3> point(vtkUnstructuredGrid *g, vtkIdType p)
{
    std::array<double, 3> x{};
    g->GetPoint(p, x.data());
    return x;
}

// Every face of every cell, as VTK defines its faces, has its normal
// pointing away from the cell's centre: the node order is VTK's, not
// mirrored or twisted. For quadratic cells, every edge's middle node sits
// halfway between its ends (to the tolerance: a file that rounds its
// coordinates, as the .frd does, puts it less exactly), as VTK's edge
// definition expects.
inline int misplacedCells(vtkUnstructuredGrid *g, double tolerance = 1e-9)
{
    int bad = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        vtkCell *cell = g->GetCell(c);
        std::array<double, 3> centre{};
        int corners = cell->GetNumberOfPoints();
        switch (cell->GetCellType()) {
        case VTK_QUADRATIC_TETRA: corners = 4; break;
        case VTK_QUADRATIC_WEDGE: corners = 6; break;
        case VTK_QUADRATIC_HEXAHEDRON: corners = 8; break;
        }
        for (int k = 0; k < corners; ++k)
            for (int d = 0; d < 3; ++d)
                centre[d] += point(g, cell->GetPointId(k))[d] / corners;
        bool ok = true;
        for (int f = 0; f < cell->GetNumberOfFaces(); ++f) {
            vtkCell *face = cell->GetFace(f);
            const auto a = point(g, face->GetPointId(0)), b = point(g, face->GetPointId(1)),
                       e = point(g, face->GetPointId(2));
            const std::array<double, 3> u{b[0] - a[0], b[1] - a[1], b[2] - a[2]},
                v{e[0] - a[0], e[1] - a[1], e[2] - a[2]};
            const std::array<double, 3> n{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
                                          u[0] * v[1] - u[1] * v[0]};
            const double out = n[0] * (a[0] - centre[0]) + n[1] * (a[1] - centre[1])
                               + n[2] * (a[2] - centre[2]);
            ok = ok && out > 0;
        }
        if (cell->GetCellType() == VTK_QUADRATIC_EDGE) {
            // A quadratic edge is its own edge: its third node sits halfway.
            const auto a = point(g, cell->GetPointId(0)), b = point(g, cell->GetPointId(1)),
                       m = point(g, cell->GetPointId(2));
            for (int d = 0; d < 3; ++d)
                ok = ok && std::abs(m[d] - (a[d] + b[d]) / 2) < tolerance;
        }
        if (cell->GetCellDimension() == 2) {
            // A surface cell's corners turn one way round: not twisted.
            const int n = cell->GetCellType() == VTK_QUADRATIC_TRIANGLE || cell->GetCellType() == VTK_TRIANGLE ? 3 : 4;
            std::array<double, 3> first{};
            for (int k = 0; k < n; ++k) {
                const auto a = point(g, cell->GetPointId(k)), b = point(g, cell->GetPointId((k + 1) % n)),
                           e = point(g, cell->GetPointId((k + 2) % n));
                const std::array<double, 3> u{b[0] - a[0], b[1] - a[1], b[2] - a[2]},
                    v{e[0] - b[0], e[1] - b[1], e[2] - b[2]};
                const std::array<double, 3> t{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
                                              u[0] * v[1] - u[1] * v[0]};
                if (k == 0)
                    first = t;
                ok = ok && t[0] * first[0] + t[1] * first[1] + t[2] * first[2] > 0;
            }
        }
        for (int k = 0; k < cell->GetNumberOfEdges(); ++k) {
            vtkCell *edge = cell->GetEdge(k);
            if (edge->GetNumberOfPoints() != 3)
                continue;
            const auto a = point(g, edge->GetPointId(0)), b = point(g, edge->GetPointId(1)),
                       m = point(g, edge->GetPointId(2));
            for (int d = 0; d < 3; ++d)
                ok = ok && std::abs(m[d] - (a[d] + b[d]) / 2) < tolerance;
        }
        bad += ok ? 0 : 1;
    }
    return bad;
}

// The volume the 3D cells enclose, from their faces as VTK defines them
// (the divergence theorem over each face, its corners fanned into
// triangles). A cell whose faces turn inward counts negative, so a mesh
// with its cells inside out does not add up to its volume.
inline double enclosedVolume(vtkUnstructuredGrid *g)
{
    double total = 0;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        vtkCell *cell = g->GetCell(c);
        if (cell->GetCellDimension() != 3)
            continue;
        for (int f = 0; f < cell->GetNumberOfFaces(); ++f) {
            vtkCell *face = cell->GetFace(f);
            const int corners = face->GetCellType() == VTK_QUADRATIC_TRIANGLE
                                        || face->GetCellType() == VTK_TRIANGLE
                                    ? 3
                                    : 4;
            const auto a = point(g, face->GetPointId(0));
            for (int k = 1; k + 1 < corners; ++k) {
                const auto b = point(g, face->GetPointId(k)), e = point(g, face->GetPointId(k + 1));
                total += (a[0] * (b[1] * e[2] - b[2] * e[1]) - a[1] * (b[0] * e[2] - b[2] * e[0])
                          + a[2] * (b[0] * e[1] - b[1] * e[0]))
                         / 6;
            }
        }
    }
    return total;
}

// A cell's volume as a finite-element solver takes it: the integral of
// its Jacobian over its parametric shape (a wedge: a triangle of r, s
// times t from 0 to 1, by the 3-point rule on the triangle and 2-point
// Gauss in t, exact for a linear wedge's Jacobian). Where a prism's
// sides twist (its top nodes moved by different amounts) its faces are
// not flat; this is the volume both prisms beside a twisted face agree
// on, so the cells tile the part exactly.
inline double isoparametricVolume(vtkUnstructuredGrid *g, vtkIdType c)
{
    vtkNew<vtkGenericCell> cell;
    g->GetCell(c, cell);
    const int n = cell->GetNumberOfPoints();
    std::vector<double> derivs(size_t(3 * n));
    auto det = [&](const double pc[3]) {
        cell->InterpolateDerivs(pc, derivs.data());
        double J[3][3] = {};
        for (int k = 0; k < n; ++k) {
            double x[3];
            cell->GetPoints()->GetPoint(k, x);
            for (int a = 0; a < 3; ++a)
                for (int b = 0; b < 3; ++b)
                    J[a][b] += x[a] * derivs[size_t(b * n + k)];
        }
        return J[0][0] * (J[1][1] * J[2][2] - J[1][2] * J[2][1]) - J[0][1] * (J[1][0] * J[2][2] - J[1][2] * J[2][0])
               + J[0][2] * (J[1][0] * J[2][1] - J[1][1] * J[2][0]);
    };
    if (cell->GetCellType() == VTK_TETRA) {
        const double pc[3] = {0.25, 0.25, 0.25};
        return std::abs(det(pc)) / 6;
    }
    const double tri[3][2] = {{1.0 / 6, 1.0 / 6}, {2.0 / 3, 1.0 / 6}, {1.0 / 6, 2.0 / 3}};
    const double line[2] = {0.5 - 0.5 / std::sqrt(3.0), 0.5 + 0.5 / std::sqrt(3.0)};
    double v = 0;
    for (const auto &rs : tri)
        for (double t : line) {
            const double pc[3] = {rs[0], rs[1], t};
            v += det(pc) * (1.0 / 6) * 0.5;  // a triangle point weighs 1/6 (of the unit triangle's 1/2), a t point 1/2
        }
    return std::abs(v);
}

// The outside sides of a mesh (each cell's faces, by VTK's definition,
// used once) that it does not say the face of (core/SideFaces), or whose
// corners the said face's node set ("Face<n>") does not hold: 0 when
// every side is said, and said rightly. *sides counts the outside sides.
inline int sidesUnsaid(const gf::core::ResultsSeries &mesh, int *sides = nullptr)
{
    vtkUnstructuredGrid *g = mesh.points.front().grid;
    const std::map<gf::core::SideKey, int> said = gf::core::sideFaces(g);
    std::map<gf::core::SideKey, int> uses;
    vtkNew<vtkGenericCell> cell;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        g->GetCell(c, cell);
        for (int f = 0; f < cell->GetNumberOfFaces(); ++f) {
            vtkCell *face = cell->GetFace(f);
            const int t = face->GetCellType();
            const int corners = t == VTK_TRIANGLE || t == VTK_QUADRATIC_TRIANGLE ? 3 : 4;
            std::vector<vtkIdType> ids;
            for (int k = 0; k < corners; ++k)
                ids.push_back(face->GetPointId(k));
            ++uses[gf::core::sideKey(ids)];
        }
    }
    int unsaid = 0, outside = 0;
    for (const auto &[key, n] : uses) {
        if (n != 1)
            continue;
        ++outside;
        const auto at = said.find(key);
        const gf::core::NamedSet *face = nullptr;
        for (const gf::core::NamedSet &s : mesh.sets)
            if (at != said.end() && s.nodes && s.name == QString("Face%1").arg(at->second))
                face = &s;
        bool held = face != nullptr;
        for (vtkIdType p : key)
            held = held && (p < 0 || std::binary_search(face->members.begin(), face->members.end(), p));
        unsaid += held ? 0 : 1;
    }
    if (sides)
        *sides = outside;
    return unsaid;
}

// A deck or mesh written today against the one kept, all but the first
// line (the build that wrote it). Line for line on Linux, where the kept
// ones were written. Elsewhere a line may differ only in its numbers, each
// within 1e-12 of the kept one's size: another processor's arithmetic
// (fused multiply-add on ARM) moves the last digits, nothing else (macOS
// ports run, 2026-12-13: a force share -437.50000000000097 against
// -437.50000000000153). A number that is 0 but for rounding (2.2e-15 beside
// 20) has no size of its own to go by, and may differ by 1e-14 of the largest
// on its line (Windows ports run, 2026-12-30). Every other difference fails as before.
inline bool sameFileBody(const QStringList &today, const QStringList &kept, bool exact =
#ifdef __linux__
                                                                                     true
#else
                                                                                     false
#endif
)
{
    if (today.size() != kept.size())
        return false;
    for (qsizetype i = 1; i < today.size(); ++i) {
        if (today[i] == kept[i])
            continue;
        if (exact)
            return false;
        const QStringList a = today[i].split(','), b = kept[i].split(',');
        if (a.size() != b.size())
            return false;
        double most = 0;  // the first is an id
        for (qsizetype k = 1; k < b.size(); ++k)
            most = std::max(most, std::abs(b[k].trimmed().toDouble()));
        for (qsizetype k = 0; k < a.size(); ++k) {
            if (a[k] == b[k])
                continue;
            bool okA = false, okB = false;
            const double x = a[k].trimmed().toDouble(&okA), y = b[k].trimmed().toDouble(&okB);
            if (!okA || !okB || !(std::abs(x - y) <= std::max(1e-12 * std::max(std::abs(x), std::abs(y)), k > 0 ? 1e-14 * most : 0)))
                return false;
        }
    }
    return true;
}

} // namespace gf::test
