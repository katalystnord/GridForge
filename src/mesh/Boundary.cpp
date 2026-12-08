#include "mesh/Boundary.h"
#include "core/SideFaces.h"

#include <vtkCell.h>
#include <vtkCellType.h>
#include <vtkGenericCell.h>
#include <vtkNew.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <set>
#include <cmath>

namespace gf::mesh {

namespace {

using V = std::array<double, 3>;
V sub(const V &a, const V &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double dot(const V &a, const V &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(const V &a, const V &b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

std::pair<vtkIdType, vtkIdType> edge(vtkIdType a, vtkIdType b) { return {std::min(a, b), std::max(a, b)}; }

} // namespace

std::vector<std::vector<std::vector<vtkIdType>>> cellFaces(vtkUnstructuredGrid *grid)
{
    static const int sides[4][3] = {{0, 1, 3}, {1, 2, 3}, {2, 0, 3}, {0, 2, 1}};
    std::vector<std::vector<std::vector<vtkIdType>>> faces(size_t(grid->GetNumberOfCells()));
    std::set<std::array<vtkIdType, 3>> triangles;  // sorted
    vtkNew<vtkGenericCell> cell;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        const int type = grid->GetCellType(c);
        if (type == VTK_TETRA || type == VTK_QUADRATIC_TETRA) {
            vtkIdType n;
            const vtkIdType *p;
            grid->GetCellPoints(c, n, p);
            for (const auto &s : sides)
                faces[size_t(c)].push_back({p[s[0]], p[s[1]], p[s[2]]});
        } else {
            grid->GetCell(c, cell);
            for (int f = 0; f < cell->GetNumberOfFaces(); ++f) {
                vtkCell *face = cell->GetFace(f);
                const int t = face->GetCellType();
                const int corners = t == VTK_TRIANGLE || t == VTK_QUADRATIC_TRIANGLE ? 3
                                    : t == VTK_QUAD || t == VTK_QUADRATIC_QUAD     ? 4
                                                                                   : int(face->GetNumberOfPoints());
                std::vector<vtkIdType> ids;
                for (int k = 0; k < corners; ++k)
                    ids.push_back(face->GetPointId(k));
                faces[size_t(c)].push_back(ids);
            }
        }
        for (const auto &f : faces[size_t(c)])
            if (f.size() == 3) {
                std::array<vtkIdType, 3> key{f[0], f[1], f[2]};
                std::sort(key.begin(), key.end());
                triangles.insert(key);
            }
    }
    // A square both of whose halves, across one diagonal, are triangles of
    // other cells: given as those halves, turned as the square is.
    auto has = [&](vtkIdType a, vtkIdType b, vtkIdType c) {
        std::array<vtkIdType, 3> key{a, b, c};
        std::sort(key.begin(), key.end());
        return triangles.count(key) > 0;
    };
    for (auto &list : faces) {
        std::vector<std::vector<vtkIdType>> split;
        for (const auto &f : list) {
            if (f.size() == 4 && has(f[0], f[1], f[2]) && has(f[0], f[2], f[3])) {
                split.push_back({f[0], f[1], f[2]});
                split.push_back({f[0], f[2], f[3]});
            } else if (f.size() == 4 && has(f[1], f[2], f[3]) && has(f[1], f[3], f[0])) {
                split.push_back({f[1], f[2], f[3]});
                split.push_back({f[1], f[3], f[0]});
            } else {
                split.push_back(f);
            }
        }
        list = split;
    }
    return faces;
}

OutsideFaces outsideFaces(const gf::core::ResultsSeries &mesh, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return OutsideFaces{};
    };
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const vtkIdType nodes = grid->GetNumberOfPoints(), cells = grid->GetNumberOfCells();
    auto at = [&](vtkIdType p) {
        V x;
        grid->GetPoint(p, x.data());
        return x;
    };

    // Every cell's faces (cellFaces); a face of one cell only is outside.
    std::map<std::vector<vtkIdType>, std::pair<int, OutsideFace>> seen;  // sorted corners -> uses, face
    const auto all = cellFaces(grid);
    for (vtkIdType c = 0; c < cells; ++c)
        for (const auto &turned : all[size_t(c)]) {
            std::vector<vtkIdType> key = turned;
            std::sort(key.begin(), key.end());
            auto [it, fresh] = seen.try_emplace(key, 0, OutsideFace{turned, 0, c});
            ++it->second.first;
        }
    OutsideFaces out;
    std::vector<std::vector<int>> may;
    // Sorted by corners, as the triangles always were: the same mesh gives
    // the same outside.
    for (const auto &[key, use] : seen)
        if (use.first == 1) {
            out.faces.push_back(use.second);
            may.emplace_back();
        }

    std::vector<std::vector<int>> facesOf(static_cast<size_t>(nodes));
    for (const gf::core::NamedSet &s : mesh.sets) {
        bool ok = false;
        const int f = s.nodes && s.name.startsWith("Face") ? s.name.mid(4).toInt(&ok) : 0;
        if (ok && f >= 1)
            for (vtkIdType m : s.members)
                facesOf[size_t(m)].push_back(f);
    }
    // The face each side is on, where the mesh says (core/SideFaces);
    // else by its nodes, settled by its neighbours below.
    const std::map<gf::core::SideKey, int> said = gf::core::sideFaces(grid);
    for (size_t t = 0; t < out.faces.size(); ++t) {
        const auto &c = out.faces[t].corners;
        for (size_t k = 0; k < c.size(); ++k)
            out.edges[edge(c[k], c[(k + 1) % c.size()])].push_back(int(t));
        if (const auto at = said.find(gf::core::sideKey(c)); at != said.end()) {
            out.faces[t].face = at->second;
            continue;
        }
        std::vector<int> both = facesOf[size_t(c[0])];
        for (size_t k = 1; k < c.size(); ++k) {
            std::vector<int> kept;
            for (int f : both)
                if (std::find(facesOf[size_t(c[k])].begin(), facesOf[size_t(c[k])].end(), f) != facesOf[size_t(c[k])].end())
                    kept.push_back(f);
            both = kept;
        }
        if (both.empty()) {
            const V x = at(c[0]);
            return fail(QString("an outside face at (%1, %2, %3) lies on no geometry face").arg(x[0]).arg(x[1]).arg(x[2]));
        }
        if (both.size() == 1)
            out.faces[t].face = both[0];
        else
            may[t] = both;
    }
    for (const auto &[e, faces] : out.edges)
        if (faces.size() != 2) {
            const V x = at(e.first);
            return fail(QString("an edge on the outside, from (%1, %2, %3), borders %4 outside faces; a closed "
                                "surface has two to each edge")
                            .arg(x[0])
                            .arg(x[1])
                            .arg(x[2])
                            .arg(faces.size()));
        }
    // A face's normal: Newell's, so a quadrilateral that twists still has one.
    auto normal = [&](const OutsideFace &t) {
        V n{0, 0, 0};
        for (size_t k = 0; k < t.corners.size(); ++k) {
            const V p = at(t.corners[k]), q = at(t.corners[(k + 1) % t.corners.size()]);
            const V c = cross(p, q);
            n = {n[0] + c[0], n[1] + c[1], n[2] + c[2]};
        }
        const double l = std::sqrt(dot(n, n));
        return l > 0 ? V{n[0] / l, n[1] / l, n[2] / l} : n;
    };
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t t = 0; t < out.faces.size(); ++t) {
            OutsideFace &face = out.faces[t];
            if (face.face)
                continue;
            int best = 0;
            double nearest = -2;
            for (size_t k = 0; k < face.corners.size(); ++k)
                for (int u : out.edges[edge(face.corners[k], face.corners[(k + 1) % face.corners.size()])]) {
                    const OutsideFace &o = out.faces[size_t(u)];
                    if (size_t(u) == t || !o.face || std::find(may[t].begin(), may[t].end(), o.face) == may[t].end())
                        continue;
                    if (const double d = dot(normal(face), normal(o)); d > nearest) {
                        nearest = d;
                        best = o.face;
                    }
                }
            if (best) {
                face.face = best;
                changed = true;
            }
        }
    }
    for (size_t t = 0; t < out.faces.size(); ++t)
        if (!out.faces[t].face) {
            const V x = at(out.faces[t].corners[0]);
            return fail(QString("an outside face at (%1, %2, %3) lies on faces %4 and %5, and its neighbours do "
                                "not settle which")
                            .arg(x[0])
                            .arg(x[1])
                            .arg(x[2])
                            .arg(may[t][0])
                            .arg(may[t][1]));
        }
    return out;
}

Outside outside(const gf::core::ResultsSeries &mesh, QString *error)
{
    const OutsideFaces all = outsideFaces(mesh, error);
    Outside out;
    for (const OutsideFace &f : all.faces) {
        if (f.corners.size() != 3) {
            *error = "the outside has other faces than triangles";
            return {};
        }
        out.triangles.push_back({{f.corners[0], f.corners[1], f.corners[2]}, f.face});
    }
    out.edges = all.edges;
    return out;
}

} // namespace gf::mesh
