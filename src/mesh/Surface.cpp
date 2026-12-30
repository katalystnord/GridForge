#include "mesh/Surface.h"
#include "core/SideFaces.h"

#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkFieldData.h>
#include <vtkGenericCell.h>
#include <vtkIdList.h>
#include <vtkIntArray.h>
#include <vtkPolyData.h>
#include <vtkNew.h>
#include <vtkStringArray.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vtkMath.h>
#include <set>
#include <vector>
#include <functional>

namespace gf::mesh {

namespace {

// An element face seen once is on the outside: its corners as met (so the
// normal points out), three or four, and for a quadratic element the
// middle node of each of its sides, corner 0-1, 1-2, ..., last-0.
struct OuterFace {
    std::vector<vtkIdType> corners;
    std::vector<vtkIdType> middles;
    bool quadratic = false;
    int solid = 0, other = 0;  // whose side it is, and what it is joined to; if asked for
};

// The solid elements' faces nothing else shares, in the order first met,
// so the same mesh gives the same surface. Tetrahedra by their own table
// (as since the window was first drawn); hexahedra and wedges by VTK's
// faces, whose normals point out of the cell (CellChecks).
//
// Told each element's solid, also those two solids share, once out of each.
std::vector<OuterFace> outerFaces(vtkUnstructuredGrid *grid, const std::vector<int> &solidOf = {})
{
    using Key = std::vector<vtkIdType>;
    std::map<Key, std::pair<int, OuterFace>> seen;  // sorted corners -> count, face
    std::map<Key, OuterFace> across;                // the same face out of a second solid
    int solid = 0;                                  // the element's now
    std::vector<Key> order;
    // VTK's faces of a tetrahedron, normals outward, and its middle nodes:
    // point 4 on edge 0-1, 5 on 1-2, 6 on 0-2, 7 on 0-3, 8 on 1-3, 9 on 2-3.
    static const int sides[4][3] = {{0, 1, 3}, {1, 2, 3}, {2, 0, 3}, {0, 2, 1}};
    auto middle = [](int a, int b) {
        static const int at[4][4] = {{-1, 4, 6, 7}, {4, -1, 5, 8}, {6, 5, -1, 9}, {7, 8, 9, -1}};
        return at[a][b];
    };
    auto add = [&](const OuterFace &f) {
        Key key = f.corners;
        std::sort(key.begin(), key.end());
        auto [at, fresh] = seen.try_emplace(key, 0, f);
        if (fresh)
            order.push_back(key);
        if (fresh)
            at->second.second.solid = solid;
        else if (at->second.second.solid != solid)
            across.insert({key, f}).first->second.solid = solid;
        ++at->second.first;
    };
    // The linear triangles of tetrahedra and wedges, sorted: a cube's square
    // met by two of them (a core of cubes in a shell of tetrahedra) is
    // given as those two, as Boundary's cellFaces does, so that it is
    // shared and inside (review 2026-11-28: drawn and picked as surface).
    std::set<Key> triangles;
    vtkNew<vtkGenericCell> cell;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        const int type = grid->GetCellType(c);
        if (type == VTK_TETRA) {
            vtkIdType n;
            const vtkIdType *p;
            grid->GetCellPoints(c, n, p);
            for (const auto &side : sides) {
                Key key{p[side[0]], p[side[1]], p[side[2]]};
                std::sort(key.begin(), key.end());
                triangles.insert(key);
            }
        } else if (type == VTK_WEDGE) {
            grid->GetCell(c, cell);
            for (int k = 0; k < cell->GetNumberOfFaces(); ++k)
                if (vtkCell *face = cell->GetFace(k); face->GetCellType() == VTK_TRIANGLE) {
                    Key key{face->GetPointId(0), face->GetPointId(1), face->GetPointId(2)};
                    std::sort(key.begin(), key.end());
                    triangles.insert(key);
                }
        }
    }
    auto has = [&](vtkIdType a, vtkIdType b, vtkIdType c) {
        Key key{a, b, c};
        std::sort(key.begin(), key.end());
        return triangles.count(key) > 0;
    };
    auto addSquare = [&](const OuterFace &f) {
        const auto &q = f.corners;
        if (!f.quadratic && q.size() == 4) {
            for (int d = 0; d < 2; ++d) {
                const vtkIdType a = q[d], b = q[d + 1], c = q[d + 2], e = q[(d + 3) % 4];
                if (has(a, b, c) && has(a, c, e)) {
                    add(OuterFace{{a, b, c}, {}, false});
                    add(OuterFace{{a, c, e}, {}, false});
                    return;
                }
            }
        }
        add(f);
    };
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        const int type = grid->GetCellType(c);
        solid = solidOf.empty() ? 0 : solidOf[size_t(c)];
        if (type == VTK_TETRA || type == VTK_QUADRATIC_TETRA) {
            vtkIdType n;
            const vtkIdType *p;
            grid->GetCellPoints(c, n, p);
            for (const auto &side : sides) {
                OuterFace f;
                f.corners = {p[side[0]], p[side[1]], p[side[2]]};
                f.quadratic = type == VTK_QUADRATIC_TETRA;
                if (f.quadratic)
                    f.middles = {p[middle(side[0], side[1])], p[middle(side[1], side[2])],
                                 p[middle(side[2], side[0])]};
                add(f);
            }
            continue;
        }
        if (type != VTK_HEXAHEDRON && type != VTK_QUADRATIC_HEXAHEDRON && type != VTK_WEDGE
            && type != VTK_QUADRATIC_WEDGE)
            continue;
        grid->GetCell(c, cell);
        for (int k = 0; k < cell->GetNumberOfFaces(); ++k) {
            vtkCell *face = cell->GetFace(k);
            const int corners = face->GetCellType() == VTK_TRIANGLE || face->GetCellType() == VTK_QUADRATIC_TRIANGLE
                                    ? 3
                                    : 4;
            OuterFace f;
            f.quadratic = face->GetNumberOfPoints() > corners;
            for (int j = 0; j < corners; ++j)
                f.corners.push_back(face->GetPointId(j));
            // VTK's quadratic faces: the corners, then each side's middle.
            for (int j = 0; f.quadratic && j < corners; ++j)
                f.middles.push_back(face->GetPointId(corners + j));
            addSquare(f);
        }
    }
    std::vector<OuterFace> out;
    for (const Key &key : order)
        if (const auto &[count, f] = seen.at(key); count == 1) {
            out.push_back(f);
        } else if (const auto second = across.find(key); second != across.end()) {
            out.push_back(f);
            out.back().other = second->second.solid;
            out.push_back(second->second);
            out.back().other = f.solid;
        }
    return out;
}

// A face's triangles for drawing, each the way round the face is: a
// triangle as it is; a quadrilateral as two; a quadratic triangle as four
// through its middles; a quadratic quadrilateral as a triangle at each
// corner and two across its middles.
std::vector<std::array<vtkIdType, 3>> triangles(const OuterFace &f)
{
    const auto &c = f.corners;
    const auto &m = f.middles;
    if (c.size() == 3 && !f.quadratic)
        return {{c[0], c[1], c[2]}};
    if (c.size() == 3)
        return {{c[0], m[0], m[2]}, {m[0], c[1], m[1]}, {m[2], m[1], c[2]}, {m[0], m[1], m[2]}};
    if (!f.quadratic)
        return {{c[0], c[1], c[2]}, {c[0], c[2], c[3]}};
    return {{c[0], m[0], m[3]}, {m[0], c[1], m[1]}, {m[1], c[2], m[2]}, {m[2], c[3], m[3]},
            {m[0], m[1], m[2]}, {m[0], m[2], m[3]}};
}

// The solid each element is of, by the Solid<n> sets.
std::vector<int> solidOfCells(const gf::core::ResultsSeries &mesh)
{
    std::vector<int> out;
    if (mesh.points.empty() || !mesh.points.front().grid)
        return out;
    out.assign(size_t(mesh.points.front().grid->GetNumberOfCells()), 0);
    for (const gf::core::NamedSet &s : mesh.sets) {
        bool ok = false;
        const int solid = !s.nodes && s.name.startsWith("Solid") ? s.name.mid(5).toInt(&ok) : 0;
        for (vtkIdType c : ok ? s.members : std::vector<vtkIdType>{})
            if (c >= 0 && c < vtkIdType(out.size()))
                out[size_t(c)] = solid;
    }
    return out;
}

vtkSmartPointer<vtkIntArray> named(const char *name)
{
    auto out = vtkSmartPointer<vtkIntArray>::New();
    out->SetName(name);
    return out;
}

vtkSmartPointer<vtkPolyData> surfaceOf(const gf::core::ResultsSeries &mesh, const std::vector<int> &solidOf)
{
    auto out = vtkSmartPointer<vtkPolyData>::New();
    if (mesh.points.empty() || !mesh.points.front().grid)
        return out;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    out->SetPoints(grid->GetPoints());

    // Which geometry faces each node lies on, from the Face<n> sets.
    std::vector<std::vector<int>> facesOf(grid->GetNumberOfPoints());
    for (const gf::core::NamedSet &s : mesh.sets) {
        if (!s.nodes || !s.name.startsWith("Face"))
            continue;
        bool ok = false;
        const int f = s.name.mid(4).toInt(&ok);
        if (!ok || f < 1)
            continue;
        for (vtkIdType m : s.members)
            if (m >= 0 && m < vtkIdType(facesOf.size()))
                facesOf[m].push_back(f);
    }

    vtkNew<vtkCellArray> drawn;
    const auto face = named("face"), solid = named("solid"), other = named("other");
    // The face each side is on, where the mesh says (core/SideFaces): a
    // cap's triangle with every corner on a curved face's rim was taken
    // for the curved face.
    const std::map<gf::core::SideKey, int> said = gf::core::sideFaces(grid);
    for (const OuterFace &f : outerFaces(grid, solidOf)) {
        const auto &c = f.corners;
        // Else the face all its corners lie on; the lowest if several do.
        const auto at = said.find(gf::core::sideKey(c));
        int on = at != said.end() ? at->second : 0;
        for (int g : at != said.end() ? std::vector<int>{} : facesOf[c[0]]) {
            const auto has = [g](const std::vector<int> &v) { return std::find(v.begin(), v.end(), g) != v.end(); };
            if (std::all_of(c.begin() + 1, c.end(), [&](vtkIdType p) { return has(facesOf[p]); })
                && (on == 0 || g < on))
                on = g;
        }
        for (const std::array<vtkIdType, 3> &t : triangles(f)) {
            drawn->InsertNextCell({t[0], t[1], t[2]});
            face->InsertNextValue(on);
            solid->InsertNextValue(f.solid);
            other->InsertNextValue(f.other);
        }
    }
    out->SetPolys(drawn);
    out->GetCellData()->AddArray(face);
    if (!solidOf.empty()) {
        out->GetCellData()->AddArray(solid);
        out->GetCellData()->AddArray(other);
    }
    return out;
}

vtkSmartPointer<vtkPolyData> edgesOf(const gf::core::ResultsSeries &mesh, const std::vector<int> &solidOf)
{
    auto out = vtkSmartPointer<vtkPolyData>::New();
    if (mesh.points.empty() || !mesh.points.front().grid)
        return out;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    out->SetPoints(grid->GetPoints());
    vtkNew<vtkCellArray> lines;
    const auto solid = named("solid"), other = named("other");
    std::set<std::array<vtkIdType, 4>> drawn;
    for (const OuterFace &f : outerFaces(grid, solidOf))
        for (size_t k = 0; k < f.corners.size(); ++k) {
            const vtkIdType a = f.corners[k], b = f.corners[(k + 1) % f.corners.size()];
            if (!drawn.insert({std::min(a, b), std::max(a, b), f.solid, f.other}).second)
                continue;  // the face beside it drew it
            if (f.quadratic) {
                lines->InsertNextCell({a, f.middles[k]});
                lines->InsertNextCell({f.middles[k], b});
            } else {
                lines->InsertNextCell({a, b});
            }
            for (int k2 = 0; k2 < (f.quadratic ? 2 : 1); ++k2) {
                solid->InsertNextValue(f.solid);
                other->InsertNextValue(f.other);
            }
        }
    out->SetLines(lines);
    if (!solidOf.empty()) {
        out->GetCellData()->AddArray(solid);
        out->GetCellData()->AddArray(other);
    }
    return out;
}

} // namespace

vtkSmartPointer<vtkPolyData> outerSurface(const gf::core::ResultsSeries &mesh) { return surfaceOf(mesh, {}); }
vtkSmartPointer<vtkPolyData> outerEdges(const gf::core::ResultsSeries &mesh) { return edgesOf(mesh, {}); }
vtkSmartPointer<vtkPolyData> solidSurfaces(const gf::core::ResultsSeries &mesh) { return surfaceOf(mesh, solidOfCells(mesh)); }
vtkSmartPointer<vtkPolyData> solidEdges(const gf::core::ResultsSeries &mesh) { return edgesOf(mesh, solidOfCells(mesh)); }

vtkSmartPointer<vtkPolyData> withoutSolids(vtkPolyData *every, const std::set<int> &hidden)
{
    auto out = vtkSmartPointer<vtkPolyData>::New();
    vtkDataArray *solid = every->GetCellData()->GetArray("solid"), *other = every->GetCellData()->GetArray("other");
    vtkDataArray *face = every->GetCellData()->GetArray("face");
    out->SetPoints(every->GetPoints());
    if (!solid || !other)
        return out;
    const bool lines = every->GetNumberOfLines() > 0;
    vtkNew<vtkCellArray> cells;
    const auto kept = named("face");
    std::set<std::pair<vtkIdType, vtkIdType>> drawn;  // an edge two of the faces kept share, once
    for (vtkIdType c = 0; c < every->GetNumberOfCells(); ++c) {
        const int joined = int(other->GetComponent(c, 0));
        if (hidden.count(int(solid->GetComponent(c, 0))) || (joined > 0 && !hidden.count(joined)))
            continue;
        vtkIdType n = 0;
        const vtkIdType *ids = nullptr;
        every->GetCellPoints(c, n, ids);
        if (lines && !drawn.insert({std::min(ids[0], ids[1]), std::max(ids[0], ids[1])}).second)
            continue;
        cells->InsertNextCell(n, ids);
        if (face)
            kept->InsertNextValue(int(face->GetComponent(c, 0)));
    }
    if (lines)
        out->SetLines(cells);
    else
        out->SetPolys(cells);
    if (face)
        out->GetCellData()->AddArray(kept);
    return out;
}

namespace {

// Each triangle of the faces asked for: its face, its area-weighted normal
// (half the cross product, out of the solid) and its centroid.
struct Piece {
    int face;
    std::array<double, 3> normal, centroid;
    double area;
};

std::vector<Piece> piecesOf(vtkPolyData *surface, const std::vector<int> &faces)
{
    std::vector<Piece> out;
    vtkDataArray *face = surface->GetCellData()->GetArray("face");
    if (!face)
        return out;
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; c < surface->GetNumberOfCells(); ++c) {
        const int f = int(face->GetComponent(c, 0));
        if (std::find(faces.begin(), faces.end(), f) == faces.end())
            continue;
        surface->GetCellPoints(c, ids);
        double a[3], b[3], d[3];
        surface->GetPoint(ids->GetId(0), a);
        surface->GetPoint(ids->GetId(1), b);
        surface->GetPoint(ids->GetId(2), d);
        const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {d[0] - a[0], d[1] - a[1], d[2] - a[2]};
        const std::array<double, 3> n = {0.5 * (u[1] * v[2] - u[2] * v[1]), 0.5 * (u[2] * v[0] - u[0] * v[2]),
                                         0.5 * (u[0] * v[1] - u[1] * v[0])};
        out.push_back({f, n, {(a[0] + b[0] + d[0]) / 3, (a[1] + b[1] + d[1]) / 3, (a[2] + b[2] + d[2]) / 3},
                       std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2])});
    }
    return out;
}

std::array<double, 3> unit(const std::array<double, 3> &v)
{
    const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return l > 0 ? std::array<double, 3>{v[0] / l, v[1] / l, v[2] / l} : v;
}

double dot(const std::array<double, 3> &a, const std::array<double, 3> &b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

} // namespace

std::optional<std::array<double, 3>> outwardNormal(vtkPolyData *surface, const std::vector<int> &faces,
                                                   QString *problem)
{
    auto fail = [&](const QString &why) {
        if (problem)
            *problem = why;
        return std::nullopt;
    };
    // A face is flat when every triangle on it faces as the whole face does;
    // a millionth of a radian's leeway for rounding in the mesh's points.
    constexpr double flat = 1 - 1e-6;
    const std::vector<Piece> pieces = piecesOf(surface, faces);
    std::array<double, 3> total{}, first{};
    int firstFace = 0;
    for (int f : faces) {
        std::array<double, 3> sum{};
        bool any = false;
        for (const Piece &p : pieces)
            if (p.face == f) {
                any = true;
                for (int k = 0; k < 3; ++k)
                    sum[k] += p.normal[k];
            }
        if (!any)
            return fail(QString("face %1 is not on the surface").arg(f));
        const std::array<double, 3> n = unit(sum);
        for (const Piece &p : pieces)
            if (p.face == f && p.area > 0 && dot(unit(p.normal), n) < flat)
                return fail(QString("face %1 is curved, so it has no one normal").arg(f));
        if (firstFace == 0) {
            first = n;
            firstFace = f;
        } else if (dot(first, n) < flat) {
            return fail(QString("faces %1 and %2 do not face the same way").arg(std::min(firstFace, f)).arg(std::max(firstFace, f)));
        }
        for (int k = 0; k < 3; ++k)
            total[k] += sum[k];
    }
    if (firstFace == 0)
        return fail("no faces");
    if (problem)
        problem->clear();
    return unit(total);
}

std::optional<RoundAxis> roundAxis(vtkPolyData *surface, const std::vector<int> &faces, QString *problem)
{
    auto fail = [&](const QString &why) {
        if (problem)
            *problem = why;
        return std::nullopt;
    };
    const QString which = faces.size() == 1 ? QString("face %1 is").arg(faces.front()) : QString("the faces are");
    vtkDataArray *face = surface->GetCellData()->GetArray("face");
    std::set<vtkIdType> on;
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; face && c < surface->GetNumberOfCells(); ++c)
        if (std::count(faces.begin(), faces.end(), int(face->GetComponent(c, 0)))) {
            surface->GetCellPoints(c, ids);
            for (vtkIdType k = 0; k < ids->GetNumberOfIds(); ++k)
                on.insert(ids->GetId(k));
        }
    const std::vector<Piece> pieces = piecesOf(surface, faces);
    if (on.size() < 6)
        return fail(which + " not on the surface, or too few triangles to tell its shape");
    // To start from: its normals are square to the axis, so their spread along it is the least.
    double spread[3][3] = {}, turned[3][3], found[3];
    double *rows[3] = {spread[0], spread[1], spread[2]}, *vectors[3] = {turned[0], turned[1], turned[2]};
    for (const Piece &p : pieces)
        for (int i = 0; i < 3 && p.area > 0; ++i)
            for (int j = 0; j < 3; ++j)
                spread[i][j] += p.normal[size_t(i)] * p.normal[size_t(j)] / p.area;
    vtkMath::Jacobi(rows, found, vectors);  // largest first
    if (!(found[1] > 1e-3 * found[0]))
        return fail(which + " flat, not round");
    using Vec = std::array<double, 3>;
    const Vec w = unit({turned[0][2], turned[1][2], turned[2][2]}), u = unit({turned[0][0], turned[1][0], turned[2][0]});
    const Vec v{w[1] * u[2] - w[2] * u[1], w[2] * u[0] - w[0] * u[2], w[0] * u[1] - w[1] * u[0]};
    const Vec middle = centreOf(surface, faces);
    // In u, v and w from its middle: the axis passes (a, b) and leans (c, d) for each length along w.
    // A circle through them all first, then Gauss and Newton's steps on all five.
    std::vector<Vec> points;
    for (vtkIdType id : on) {
        double x[3];
        surface->GetPoint(id, x);
        const Vec from{x[0] - middle[0], x[1] - middle[1], x[2] - middle[2]};
        points.push_back({dot(from, u), dot(from, v), dot(from, w)});
    }
    auto solve = [](auto &m, auto &r) {  // by elimination, the largest pivot first
        const size_t n = r.size();
        for (size_t k = 0; k < n; ++k) {
            size_t best = k;
            for (size_t i = k + 1; i < n; ++i)
                if (std::abs(m[i][k]) > std::abs(m[best][k]))
                    best = i;
            std::swap(m[k], m[best]);
            std::swap(r[k], r[best]);
            if (!(std::abs(m[k][k]) > 0))
                return false;
            for (size_t i = k + 1; i < n; ++i) {
                const double f = m[i][k] / m[k][k];
                for (size_t j = k; j < n; ++j)
                    m[i][j] -= f * m[k][j];
                r[i] -= f * r[k];
            }
        }
        for (size_t k = n; k-- > 0;) {
            for (size_t j = k + 1; j < n; ++j)
                r[k] -= m[k][j] * r[j];
            r[k] /= m[k][k];
        }
        return true;
    };
    std::array<std::array<double, 3>, 3> cm{};
    std::array<double, 3> cr{};
    for (const Vec &p : points) {
        const double row[3] = {2 * p[0], 2 * p[1], 1}, right = p[0] * p[0] + p[1] * p[1];
        for (size_t i = 0; i < 3; ++i) {
            cr[i] += row[i] * right;
            for (size_t j = 0; j < 3; ++j)
                cm[i][j] += row[i] * row[j];
        }
    }
    if (!solve(cm, cr))
        return fail(which + " not round");
    double a = cr[0], b = cr[1], c = 0, d = 0, radius = std::sqrt(std::max(0.0, cr[2] + a * a + b * b));
    for (int turn = 0; turn < 20; ++turn) {
        std::array<std::array<double, 5>, 5> m{};
        std::array<double, 5> r{};
        for (const Vec &p : points) {
            const double x = p[0] - a - c * p[2], y = p[1] - b - d * p[2], off = std::hypot(x, y);
            if (off == 0)
                continue;
            const double row[5] = {-x / off, -y / off, -x * p[2] / off, -y * p[2] / off, -1};
            for (size_t i = 0; i < 5; ++i) {
                r[i] -= row[i] * (off - radius);
                for (size_t j = 0; j < 5; ++j)
                    m[i][j] += row[i] * row[j];
            }
        }
        if (!solve(m, r))
            return fail(which + " not round, or too little of a cylinder to tell its axis");
        a += r[0], b += r[1], c += r[2], d += r[3], radius += r[4];
    }
    RoundAxis out;
    out.along = unit({w[0] + c * u[0] + d * v[0], w[1] + c * u[1] + d * v[1], w[2] + c * u[2] + d * v[2]});
    const Vec at{middle[0] + a * u[0] + b * v[0], middle[1] + a * u[1] + b * v[1], middle[2] + a * u[2] + b * v[2]};
    // What a mesh's rounding left of an axis along x, y or z; and its first number above 0.
    double sign = 0;
    for (double &x : out.along)
        x = std::abs(x) < 1e-5 ? 0 : x, sign = sign == 0 ? x : sign;
    out.along = unit(out.along);
    for (double &x : out.along)
        x = sign < 0 && x != 0 ? -x : x;
    double worst = 0, reach = 0;
    for (const Vec &p : points)
        reach = std::max(reach, std::hypot(p[0], p[1]));
    for (vtkIdType id : on) {
        double x[3];
        surface->GetPoint(id, x);
        const Vec from{x[0] - at[0], x[1] - at[1], x[2] - at[2]};
        const double by = dot(from, out.along);
        worst = std::max(worst, std::abs(std::sqrt(std::max(0.0, dot(from, from) - by * by)) - radius));
    }
    // Beside the faces' own size too: any face is near an enormous enough cylinder, by that one's.
    if (!std::isfinite(radius) || !(radius > 0) || !(worst < 1e-3 * std::min(radius, reach)))
        return fail(which + " not a cylinder's: it has no one axis");
    const double by = dot(at, out.along);
    for (size_t k = 0; k < 3; ++k) {
        out.at[k] = at[k] - by * out.along[k];
        if (std::abs(out.at[k]) < 1e-5 * radius)
            out.at[k] = 0;
    }
    out.radius = radius;
    if (problem)
        problem->clear();
    return out;
}

std::array<double, 3> meanNormal(vtkPolyData *surface, const std::vector<int> &faces)
{
    std::array<double, 3> sum{};
    for (const Piece &p : piecesOf(surface, faces))
        for (int k = 0; k < 3; ++k)
            sum[k] += p.normal[k];
    return unit(sum);
}

std::array<double, 3> centreOf(vtkPolyData *surface, const std::vector<int> &faces)
{
    std::array<double, 3> c{};
    double area = 0;
    for (const Piece &p : piecesOf(surface, faces)) {
        for (int k = 0; k < 3; ++k)
            c[k] += p.area * p.centroid[k];
        area += p.area;
    }
    if (area > 0)
        for (double &x : c)
            x /= area;
    return c;
}

namespace {

vtkDataArray *fieldArray(const gf::core::ResultsSeries &mesh, const char *name)
{
    if (mesh.points.empty() || !mesh.points.front().grid)
        return nullptr;
    return mesh.points.front().grid->GetFieldData()->GetArray(name);
}

} // namespace

int edgeCount(const gf::core::ResultsSeries &mesh)
{
    vtkDataArray *ends = fieldArray(mesh, "edge ends");
    return ends ? int(ends->GetNumberOfTuples()) : 0;
}

vtkSmartPointer<vtkPolyData> geometryEdges(const gf::core::ResultsSeries &mesh)
{
    auto out = vtkSmartPointer<vtkPolyData>::New();
    vtkDataArray *segments = fieldArray(mesh, "edge segments");
    if (mesh.points.empty() || !segments)
        return out;
    out->SetPoints(mesh.points.front().grid->GetPoints());
    vtkNew<vtkCellArray> lines;
    vtkNew<vtkIntArray> edge;
    edge->SetName("edge");
    for (vtkIdType i = 0; i < segments->GetNumberOfTuples(); ++i) {
        double t[3];
        segments->GetTuple(i, t);
        lines->InsertNextCell({vtkIdType(t[1]), vtkIdType(t[2])});
        edge->InsertNextValue(int(t[0]));
    }
    out->SetLines(lines);
    out->GetCellData()->AddArray(edge);
    return out;
}

std::optional<std::array<double, 3>> edgeDirection(const gf::core::ResultsSeries &mesh, int edge, QString *problem)
{
    auto fail = [&](const QString &why) {
        if (problem)
            *problem = why;
        return std::nullopt;
    };
    vtkDataArray *ends = fieldArray(mesh, "edge ends");
    vtkDataArray *straight = fieldArray(mesh, "edge straight");
    if (!ends || !straight || edge < 1 || edge > ends->GetNumberOfTuples())
        return fail(QString("there is no edge %1").arg(edge));
    if (straight->GetComponent(edge - 1, 0) == 0)
        return fail(QString("edge %1 is curved, so it has no one direction").arg(edge));
    double e[6];
    ends->GetTuple(edge - 1, e);
    const std::array<double, 3> d = unit({e[3] - e[0], e[4] - e[1], e[5] - e[2]});
    if (problem)
        problem->clear();
    return d;
}

std::optional<gf::core::FaceSignature> faceSignature(const gf::core::ResultsSeries &mesh, int face)
{
    if (mesh.points.empty() || !mesh.points.front().grid)
        return std::nullopt;
    vtkFieldData *data = mesh.points.front().grid->GetFieldData();
    auto *kind = vtkStringArray::SafeDownCast(data->GetAbstractArray("face kind"));
    vtkDataArray *area = data->GetArray("face area"), *centre = data->GetArray("face centre");
    if (!kind || !area || !centre || face < 1 || face > kind->GetNumberOfValues()
        || face > area->GetNumberOfTuples() || face > centre->GetNumberOfTuples())
        return std::nullopt;
    gf::core::FaceSignature s;
    s.kind = QString::fromStdString(kind->GetValue(face - 1));
    s.area = area->GetComponent(face - 1, 0);
    centre->GetTuple(face - 1, s.centre.data());
    return s;
}

std::optional<gf::core::SolidSignature> solidSignature(const gf::core::ResultsSeries &mesh, int solid)
{
    if (mesh.points.empty() || !mesh.points.front().grid)
        return std::nullopt;
    vtkFieldData *data = mesh.points.front().grid->GetFieldData();
    vtkDataArray *volume = data->GetArray("solid volume"), *centre = data->GetArray("solid centre");
    if (!volume || !centre || solid < 1 || solid > volume->GetNumberOfTuples() || solid > centre->GetNumberOfTuples())
        return std::nullopt;
    gf::core::SolidSignature s;
    s.volume = volume->GetComponent(solid - 1, 0);
    centre->GetTuple(solid - 1, s.centre.data());
    return s;
}

std::optional<std::array<double, 3>> edgeCenter(vtkPolyData *edges, int edge)
{
    using P = std::array<double, 3>;
    auto minus = [](const P &a, const P &b) { return P{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
    auto dot = [](const P &a, const P &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    vtkDataArray *of = edges->GetCellData()->GetArray("edge");
    std::vector<P> on;
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; of && c < edges->GetNumberOfCells(); ++c) {
        if (int(of->GetComponent(c, 0)) != edge)
            continue;
        edges->GetCellPoints(c, ids);
        for (vtkIdType k = 0; k < ids->GetNumberOfIds(); ++k) {
            P p;
            edges->GetPoint(ids->GetId(k), p.data());
            on.push_back(p);
        }
    }
    if (on.size() < 4)
        return std::nullopt;  // one segment: nothing to tell a curve by
    // The circle through three of its points far from each other; round if
    // every other lies on it too.
    const auto farthest = [&](const std::function<double(const P &)> &far) {
        return *std::max_element(on.begin(), on.end(), [&](const P &a, const P &b) { return far(a) < far(b); });
    };
    const P a = on.front(), b = farthest([&](const P &p) { return dot(minus(p, a), minus(p, a)); }), u = minus(b, a);
    const double uu = dot(u, u);
    if (!(uu > 0))
        return std::nullopt;
    auto offLine = [&](const P &p) {
        const P v = minus(p, a);
        return dot(v, v) - dot(v, u) * dot(v, u) / uu;
    };
    const P c = farthest(offLine), v = minus(c, a);
    const double vv = dot(v, v), uv = dot(u, v), det = uu * vv - uv * uv;
    if (!(det > 1e-6 * uu * uu))
        return std::nullopt;  // straight
    const double s = vv * (uu - uv) / (2 * det), t = uu * (vv - uv) / (2 * det);
    P center;
    for (int d = 0; d < 3; ++d)
        center[d] = a[d] + s * u[d] + t * v[d];
    const double r = std::sqrt(dot(minus(a, center), minus(a, center)));
    const P n{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    for (const P &p : on) {
        const P w = minus(p, center);
        if (std::abs(std::sqrt(dot(w, w)) - r) > 1e-3 * r || std::abs(dot(w, n)) > 1e-3 * r * std::sqrt(dot(n, n)))
            return std::nullopt;
    }
    return center;
}

std::optional<NamedPlace> cornerOrCenter(vtkPolyData *edges, const std::array<double, 2> &at, double reach,
                                         const std::function<std::array<double, 3>(const double *)> &drawn)
{
    vtkDataArray *of = edges->GetCellData()->GetArray("edge");
    if (!of)
        return std::nullopt;
    // An edge's ends are the points only one of its segments has.
    std::map<std::pair<int, vtkIdType>, int> times;
    std::map<int, double> depth;  // of each edge under the pixel
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; c < edges->GetNumberOfCells(); ++c) {
        const int edge = int(of->GetComponent(c, 0));
        edges->GetCellPoints(c, ids);
        for (const vtkIdType k : {vtkIdType(0), ids->GetNumberOfIds() - 1})
            ++times[{edge, ids->GetId(k)}];
        for (vtkIdType k = 0; k + 1 < ids->GetNumberOfIds(); ++k) {
            const std::array<double, 3> p = drawn(edges->GetPoint(ids->GetId(k))), q = drawn(edges->GetPoint(ids->GetId(k + 1)));
            const double x = q[0] - p[0], y = q[1] - p[1], long2 = x * x + y * y;
            const double t = long2 > 0 ? std::clamp(((at[0] - p[0]) * x + (at[1] - p[1]) * y) / long2, 0., 1.) : 0;
            if (std::hypot(p[0] + t * x - at[0], p[1] + t * y - at[1]) > reach)
                continue;
            const double z = p[2] + t * (q[2] - p[2]);
            const auto [seen, first] = depth.insert({edge, z});
            if (!first)
                seen->second = std::min(seen->second, z);
        }
    }
    std::optional<NamedPlace> best;
    double nearest = 0;
    for (const auto &[key, n] : times) {
        if (n != 1)
            continue;
        NamedPlace p;
        edges->GetPoint(key.second, p.at.data());
        p.edge = key.first;
        const std::array<double, 3> v = drawn(p.at.data());
        if (std::hypot(v[0] - at[0], v[1] - at[1]) <= reach && (!best || v[2] < nearest)) {
            best = p;
            nearest = v[2];
        }
    }
    if (best)
        return best;
    for (const auto &[edge, z] : depth)
        if (!best || z < nearest)
            if (const auto center = edgeCenter(edges, edge)) {
                best = NamedPlace{*center, true, edge};
                nearest = z;
            }
    return best;
}

} // namespace gf::mesh
