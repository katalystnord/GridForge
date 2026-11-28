#include "mesh/Dual.h"

#include <vtkCellType.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <vector>

namespace gf::mesh {

namespace {

using V = std::array<double, 3>;
V sub(const V &a, const V &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V plus(const V &a, const V &b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V times(const V &a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
double dot(const V &a, const V &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(const V &a, const V &b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double length(const V &a) { return std::sqrt(dot(a, a)); }

// A loop's area vector (Newell's): its normal by the right-hand rule,
// its length the area of a flat loop.
V areaVector(const std::vector<int> &loop, const std::vector<V> &points)
{
    V a{0, 0, 0};
    for (size_t k = 0; k < loop.size(); ++k)
        a = plus(a, cross(points[size_t(loop[k])], points[size_t(loop[(k + 1) % loop.size()])]));
    return times(a, 0.5);
}

using Edge = std::pair<vtkIdType, vtkIdType>;  // smaller first
Edge edge(vtkIdType a, vtkIdType b) { return {std::min(a, b), std::max(a, b)}; }

} // namespace

gf::core::PolyMesh dualMesh(const gf::core::ResultsSeries &mesh, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return gf::core::PolyMesh{};
    };
    if (mesh.points.empty() || !mesh.points.front().grid)
        return fail("no mesh to make the dual of");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const vtkIdType nodes = grid->GetNumberOfPoints(), cells = grid->GetNumberOfCells();
    for (vtkIdType c = 0; c < cells; ++c) {
        const int type = grid->GetCellType(c);
        if (type == VTK_QUADRATIC_TETRA)
            return fail("the dual is made of linear tetrahedra; this mesh has quadratic ones (order 2)");
        if (type != VTK_TETRA)
            return fail("the dual is made of tetrahedra; this mesh has other cells");
    }
    std::vector<V> node(static_cast<size_t>(nodes));
    for (vtkIdType p = 0; p < nodes; ++p)
        grid->GetPoint(p, node[size_t(p)].data());
    std::vector<std::array<vtkIdType, 4>> tet(static_cast<size_t>(cells));
    for (vtkIdType c = 0; c < cells; ++c) {
        const vtkIdType *p;
        vtkIdType n;
        grid->GetCellPoints(c, n, p);
        tet[size_t(c)] = {p[0], p[1], p[2], p[3]};
    }

    // The tetrahedra's faces; those of one tetrahedron are outside, its
    // corners turned outward (VTK's faces of a tetrahedron, as
    // mesh/Surface.cpp draws them).
    static const int sides[4][3] = {{0, 1, 3}, {1, 2, 3}, {2, 0, 3}, {0, 2, 1}};
    std::map<std::array<vtkIdType, 3>, std::pair<int, std::array<vtkIdType, 3>>> seen;  // sorted -> uses, turned
    for (vtkIdType c = 0; c < cells; ++c)
        for (const auto &s : sides) {
            const std::array<vtkIdType, 3> turned{tet[size_t(c)][size_t(s[0])], tet[size_t(c)][size_t(s[1])],
                                                  tet[size_t(c)][size_t(s[2])]};
            std::array<vtkIdType, 3> key = turned;
            std::sort(key.begin(), key.end());
            auto [at, fresh] = seen.try_emplace(key, 0, turned);
            ++at->second.first;
        }
    struct Outside {
        std::array<vtkIdType, 3> corners;
        int face = 0;          // the geometry face, from 1; 0 while not settled
        std::vector<int> may;  // the faces it may be on, while not settled
    };
    std::vector<Outside> outside;
    for (const auto &[key, use] : seen)
        if (use.first == 1)
            outside.push_back({use.second, 0, {}});

    // Each outside triangle's geometry face: the Face<n> set holding all
    // its corners. Where several do (its corners all where two faces
    // meet), the face of the neighbour lying most nearly as it does.
    std::vector<std::vector<int>> facesOf(static_cast<size_t>(nodes));
    for (const gf::core::NamedSet &s : mesh.sets) {
        bool ok = false;
        const int f = s.nodes && s.name.startsWith("Face") ? s.name.mid(4).toInt(&ok) : 0;
        if (ok && f >= 1)
            for (vtkIdType m : s.members)
                facesOf[size_t(m)].push_back(f);
    }
    std::map<Edge, std::vector<int>> outsideOf;  // outside edge -> its outside triangles
    for (size_t t = 0; t < outside.size(); ++t) {
        const auto &c = outside[t].corners;
        for (int k = 0; k < 3; ++k)
            outsideOf[edge(c[size_t(k)], c[size_t((k + 1) % 3)])].push_back(int(t));
        std::vector<int> may = facesOf[size_t(c[0])];
        for (int k = 1; k < 3; ++k) {
            std::vector<int> both;
            for (int f : may)
                if (std::find(facesOf[size_t(c[size_t(k)])].begin(), facesOf[size_t(c[size_t(k)])].end(), f)
                    != facesOf[size_t(c[size_t(k)])].end())
                    both.push_back(f);
            may = both;
        }
        if (may.empty())
            return fail(QString("an outside triangle at (%1, %2, %3) lies on no geometry face")
                            .arg(node[size_t(c[0])][0])
                            .arg(node[size_t(c[0])][1])
                            .arg(node[size_t(c[0])][2]));
        if (may.size() == 1)
            outside[t].face = may[0];
        else
            outside[t].may = may;
    }
    for (const auto &[e, tris] : outsideOf)
        if (tris.size() != 2)
            return fail(QString("an edge on the outside, from (%1, %2, %3), borders %4 outside triangles; the dual needs "
                                "a closed surface, two to each edge")
                            .arg(node[size_t(e.first)][0])
                            .arg(node[size_t(e.first)][1])
                            .arg(node[size_t(e.first)][2])
                            .arg(tris.size()));
    auto normal = [&](const Outside &t) {
        const V n = cross(sub(node[size_t(t.corners[1])], node[size_t(t.corners[0])]),
                          sub(node[size_t(t.corners[2])], node[size_t(t.corners[0])]));
        return times(n, 1 / std::max(length(n), 1e-300));
    };
    for (bool changed = true; changed;) {
        changed = false;
        for (Outside &t : outside) {
            if (t.face)
                continue;
            int best = 0;
            double nearest = -2;
            for (int k = 0; k < 3; ++k)
                for (int u : outsideOf[edge(t.corners[size_t(k)], t.corners[size_t((k + 1) % 3)])]) {
                    const Outside &o = outside[size_t(u)];
                    if (&o == &t || !o.face || std::find(t.may.begin(), t.may.end(), o.face) == t.may.end())
                        continue;
                    if (const double d = dot(normal(t), normal(o)); d > nearest) {
                        nearest = d;
                        best = o.face;
                    }
                }
            if (best) {
                t.face = best;
                changed = true;
            }
        }
    }
    for (const Outside &t : outside)
        if (!t.face)
            return fail(QString("an outside triangle at (%1, %2, %3) lies on faces %4 and %5, and its neighbours do not "
                                "settle which")
                            .arg(node[size_t(t.corners[0])][0])
                            .arg(node[size_t(t.corners[0])][1])
                            .arg(node[size_t(t.corners[0])][2])
                            .arg(t.may[0])
                            .arg(t.may[1]));

    // Feature edges: outside edges between two geometry faces; their
    // nodes are feature nodes.
    std::set<Edge> feature;
    std::set<vtkIdType> featureNode;
    for (const auto &[e, tris] : outsideOf)
        if (outside[size_t(tris[0])].face != outside[size_t(tris[1])].face) {
            feature.insert(e);
            featureNode.insert(e.first);
            featureNode.insert(e.second);
        }

    // The dual's points: each tetrahedron's centre, then each outside
    // triangle's, each feature edge's middle, each feature node.
    std::vector<V> points;
    for (const auto &t : tet)
        points.push_back(times(plus(plus(node[size_t(t[0])], node[size_t(t[1])]), plus(node[size_t(t[2])], node[size_t(t[3])])), 0.25));
    const int outsideAt = int(points.size());
    for (const Outside &t : outside)
        points.push_back(times(plus(plus(node[size_t(t.corners[0])], node[size_t(t.corners[1])]), node[size_t(t.corners[2])]),
                               1.0 / 3));
    std::map<Edge, int> middleOf;
    for (const Edge &e : feature) {
        middleOf[e] = int(points.size());
        points.push_back(times(plus(node[size_t(e.first)], node[size_t(e.second)]), 0.5));
    }
    std::map<vtkIdType, int> pointOfNode;
    for (vtkIdType v : featureNode) {
        pointOfNode[v] = int(points.size());
        points.push_back(node[size_t(v)]);
    }

    // The tetrahedra around each edge, and for an outside face (a, b, c)
    // which outside triangle it is.
    std::map<Edge, std::vector<int>> around;
    for (size_t c = 0; c < tet.size(); ++c)
        for (int i = 0; i < 4; ++i)
            for (int j = i + 1; j < 4; ++j)
                around[edge(tet[c][size_t(i)], tet[c][size_t(j)])].push_back(int(c));
    std::map<std::array<vtkIdType, 3>, int> outsideTriangle;
    for (size_t t = 0; t < outside.size(); ++t) {
        std::array<vtkIdType, 3> key = outside[t].corners;
        std::sort(key.begin(), key.end());
        outsideTriangle[key] = int(t);
    }
    auto outsideAcross = [&](vtkIdType a, vtkIdType b, vtkIdType c) {
        std::array<vtkIdType, 3> key{a, b, c};
        std::sort(key.begin(), key.end());
        const auto it = outsideTriangle.find(key);
        return it == outsideTriangle.end() ? -1 : it->second;
    };

    // Internal faces: one for each edge, between its two nodes' cells.
    struct Face {
        std::vector<int> loop;
        int owner, neighbour;  // neighbour -1 on the boundary
        int patch = 0;         // the geometry face, for a boundary face
    };
    std::vector<Face> faces;
    for (const auto &[e, ring] : around) {
        const vtkIdType a = e.first, b = e.second;
        // The other two corners of each tetrahedron around the edge.
        auto others = [&](int c) {
            std::array<vtkIdType, 2> o{};
            int n = 0;
            for (vtkIdType p : tet[size_t(c)])
                if (p != a && p != b)
                    o[size_t(n++)] = p;
            return o;
        };
        // Walk round the edge: from one tetrahedron to the next across
        // the face (a, b, x) they share.
        int start = ring.front();
        vtkIdType from = -1;
        const auto outsideEdge = outsideOf.find(e);
        int firstOutside = -1;
        if (outsideEdge != outsideOf.end()) {
            // Start where the ring meets the outside.
            firstOutside = outsideEdge->second[0];
            const auto &t = outside[size_t(firstOutside)].corners;
            vtkIdType x = -1;
            for (vtkIdType p : t)
                if (p != a && p != b)
                    x = p;
            for (int c : ring) {
                const auto o = others(c);
                if (o[0] == x || o[1] == x) {
                    start = c;
                    from = x;
                    break;
                }
            }
        }
        std::vector<int> loop;
        if (firstOutside >= 0)
            loop.push_back(outsideAt + firstOutside);
        int at = start;
        if (from < 0)
            from = others(start)[0];
        for (size_t steps = 0; steps <= ring.size(); ++steps) {
            loop.push_back(at);
            const auto o = others(at);
            const vtkIdType next = o[0] == from ? o[1] : o[0];
            if (const int t = outsideAcross(a, b, next); t >= 0) {
                loop.push_back(outsideAt + t);
                if (feature.count(e))
                    loop.push_back(middleOf[e]);
                break;
            }
            int following = -1;
            for (int c : ring)
                if (c != at) {
                    const auto oc = others(c);
                    if (oc[0] == next || oc[1] == next)
                        following = c;
                }
            if (following < 0 || following == start)
                break;
            from = next;
            at = following;
        }
        if (firstOutside < 0 && loop.size() != ring.size())
            return fail("the tetrahedra around an inside edge do not close round it");
        if (firstOutside >= 0 && loop.size() < ring.size() + 2)
            return fail("the tetrahedra around an outside edge do not reach round it");
        if (dot(areaVector(loop, points), sub(node[size_t(b)], node[size_t(a)])) < 0)
            std::reverse(loop.begin(), loop.end());
        faces.push_back({loop, int(a), int(b), 0});
    }
    const size_t internal = faces.size();

    // Boundary faces: for each outside node, each run of its outside
    // triangles not cut by a feature edge.
    std::map<vtkIdType, std::vector<int>> trianglesAt;
    for (size_t t = 0; t < outside.size(); ++t)
        for (vtkIdType p : outside[t].corners)
            trianglesAt[p].push_back(int(t));
    for (const auto &[v, tris] : trianglesAt) {
        std::set<int> left(tris.begin(), tris.end());
        // The triangle's other corner across its edge (v, w), and the
        // triangle beyond that edge.
        auto edgesAt = [&](int t) {
            std::array<vtkIdType, 2> w{};
            int n = 0;
            for (vtkIdType p : outside[size_t(t)].corners)
                if (p != v)
                    w[size_t(n++)] = p;
            return w;
        };
        auto beyond = [&](int t, vtkIdType w) {
            const auto &pair = outsideOf[edge(v, w)];
            return pair[0] == t ? pair[1] : pair[0];
        };
        while (!left.empty()) {
            // An open run starts at a triangle with a feature edge at v.
            int first = *left.begin();
            vtkIdType startEdge = -1;
            for (int t : left)
                for (vtkIdType w : edgesAt(t))
                    if (feature.count(edge(v, w)) && startEdge < 0) {
                        first = t;
                        startEdge = w;
                    }
            std::vector<int> run;
            int t = first;
            vtkIdType came = startEdge >= 0 ? startEdge : edgesAt(first)[0];
            vtkIdType endEdge = -1;
            while (true) {
                run.push_back(t);
                left.erase(t);
                const auto w = edgesAt(t);
                const vtkIdType out = w[0] == came ? w[1] : w[0];
                if (feature.count(edge(v, out))) {
                    endEdge = out;
                    break;
                }
                const int next = beyond(t, out);
                if (!left.count(next))
                    break;  // round: back at the first
                came = out;
                t = next;
            }
            std::vector<int> loop;
            if (startEdge >= 0) {
                loop.push_back(pointOfNode[v]);
                loop.push_back(middleOf[edge(v, startEdge)]);
            }
            for (int r : run)
                loop.push_back(outsideAt + r);
            if (startEdge >= 0)
                loop.push_back(middleOf[edge(v, endEdge)]);
            // Turned out of the solid, as its triangles are.
            V outward{0, 0, 0};
            for (int r : run)
                outward = plus(outward, cross(sub(node[size_t(outside[size_t(r)].corners[1])], node[size_t(outside[size_t(r)].corners[0])]),
                                              sub(node[size_t(outside[size_t(r)].corners[2])], node[size_t(outside[size_t(r)].corners[0])])));
            if (dot(areaVector(loop, points), outward) < 0)
                std::reverse(loop.begin(), loop.end());
            faces.push_back({loop, int(v), -1, outside[size_t(first)].face});
        }
    }

    // In the order a finite-volume solver asks: internal faces by owner,
    // then neighbour; then each geometry face's patch, by owner.
    std::stable_sort(faces.begin(), faces.begin() + long(internal), [](const Face &x, const Face &y) {
        return x.owner != y.owner ? x.owner < y.owner : x.neighbour < y.neighbour;
    });
    std::stable_sort(faces.begin() + long(internal), faces.end(), [](const Face &x, const Face &y) {
        return x.patch != y.patch ? x.patch < y.patch : x.owner < y.owner;
    });

    gf::core::PolyMesh out;
    out.cells = int(nodes);
    std::vector<int> used(points.size(), -1);
    for (const Face &f : faces) {
        std::vector<int> loop;
        for (int p : f.loop) {
            if (used[size_t(p)] < 0) {
                used[size_t(p)] = int(out.points.size());
                out.points.push_back(points[size_t(p)]);
            }
            loop.push_back(used[size_t(p)]);
        }
        out.faces.push_back(loop);
        out.owner.push_back(f.owner);
        if (f.neighbour >= 0)
            out.neighbour.push_back(f.neighbour);
    }
    for (size_t k = internal; k < faces.size(); ++k) {
        if (out.patches.empty() || out.patches.back().name != QString("Face%1").arg(faces[k].patch))
            out.patches.push_back({QString("Face%1").arg(faces[k].patch), int(k), 0});
        ++out.patches.back().size;
    }
    out.provenance << "dual: GridForge's, of " + QString::number(cells) + " linear tetrahedra: a cell for each of their "
                          + QString::number(nodes) + " nodes, a face for each edge"
                   << QString("patches: %1, one for each geometry face (its Face<n> set), its edges kept by the faces "
                              "around them")
                          .arg(out.patches.size());
    for (const QString &line : mesh.provenance)
        out.provenance << "tetrahedra: " + line;
    return out;
}

PolyQuality measure(const gf::core::PolyMesh &mesh)
{
    PolyQuality q;
    q.cells = mesh.cells;
    q.faces = int(mesh.faces.size());
    q.internalFaces = mesh.internalFaces();
    const auto &P = mesh.points;
    // Each face as OpenFOAM measures one: a fan of triangles from the
    // average of its points; its area vector their sum, its centre their
    // area-weighted centres.
    std::vector<V> area(mesh.faces.size()), centre(mesh.faces.size());
    for (size_t f = 0; f < mesh.faces.size(); ++f) {
        const auto &loop = mesh.faces[f];
        V mid{0, 0, 0};
        for (int p : loop)
            mid = plus(mid, P[size_t(p)]);
        mid = times(mid, 1.0 / double(loop.size()));
        V a{0, 0, 0}, c{0, 0, 0};
        double total = 0;
        for (size_t k = 0; k < loop.size(); ++k) {
            const V &p = P[size_t(loop[k])], &n = P[size_t(loop[(k + 1) % loop.size()])];
            const V t = times(cross(sub(p, mid), sub(n, mid)), 0.5);
            a = plus(a, t);
            const double s = length(t);
            c = plus(c, times(plus(plus(p, n), mid), s / 3));
            total += s;
        }
        area[f] = a;
        centre[f] = total > 0 ? times(c, 1 / total) : mid;
    }
    // Each cell: its faces' area vectors summed (nothing, if closed), its
    // volume and centre from pyramids on its faces from a point inside.
    std::vector<V> sum(size_t(mesh.cells), V{0, 0, 0}), guess(size_t(mesh.cells), V{0, 0, 0});
    std::vector<double> size(size_t(mesh.cells), 0), volume(size_t(mesh.cells), 0);
    std::vector<int> count(size_t(mesh.cells), 0);
    for (size_t f = 0; f < mesh.faces.size(); ++f) {
        const int o = mesh.owner[f];
        sum[size_t(o)] = plus(sum[size_t(o)], area[f]);
        size[size_t(o)] += length(area[f]);
        guess[size_t(o)] = plus(guess[size_t(o)], centre[f]);
        ++count[size_t(o)];
        if (int(f) < mesh.internalFaces()) {
            const int n = mesh.neighbour[f];
            sum[size_t(n)] = sub(sum[size_t(n)], area[f]);
            size[size_t(n)] += length(area[f]);
            guess[size_t(n)] = plus(guess[size_t(n)], centre[f]);
            ++count[size_t(n)];
        }
    }
    for (int c = 0; c < mesh.cells; ++c) {
        guess[size_t(c)] = times(guess[size_t(c)], 1.0 / std::max(1, count[size_t(c)]));
        q.notClosed += length(sum[size_t(c)]) > 1e-9 * size[size_t(c)] ? 1 : 0;
    }
    std::vector<V> moment(size_t(mesh.cells), V{0, 0, 0});
    for (size_t f = 0; f < mesh.faces.size(); ++f)
        for (int side = 0; side < 2; ++side) {
            if (side == 1 && int(f) >= mesh.internalFaces())
                break;
            const int c = side == 0 ? mesh.owner[f] : mesh.neighbour[f];
            const double v = dot(area[f], sub(centre[f], guess[size_t(c)])) / 3 * (side == 0 ? 1 : -1);
            volume[size_t(c)] += v;
            moment[size_t(c)] = plus(moment[size_t(c)], times(plus(times(centre[f], 0.75), times(guess[size_t(c)], 0.25)), v));
        }
    std::vector<V> cellCentre(size_t(mesh.cells));
    q.smallestCell = mesh.cells > 0 ? volume[0] : 0;
    for (int c = 0; c < mesh.cells; ++c) {
        q.volume += volume[size_t(c)];
        q.smallestCell = std::min(q.smallestCell, volume[size_t(c)]);
        q.notPositive += volume[size_t(c)] <= 0 ? 1 : 0;
        cellCentre[size_t(c)] = volume[size_t(c)] != 0 ? times(moment[size_t(c)], 1 / volume[size_t(c)]) : guess[size_t(c)];
    }
    double angles = 0;
    for (int f = 0; f < mesh.internalFaces(); ++f) {
        const int o = mesh.owner[size_t(f)], n = mesh.neighbour[size_t(f)];
        if (o >= n || (f > 0 && (mesh.owner[size_t(f - 1)] > o || (mesh.owner[size_t(f - 1)] == o && mesh.neighbour[size_t(f - 1)] >= n))))
            ++q.outOfOrder;
        const V d = sub(cellCentre[size_t(n)], cellCentre[size_t(o)]);
        const double cosine = dot(area[size_t(f)], d) / std::max(length(area[size_t(f)]) * length(d), 1e-300);
        const double angle = std::acos(std::clamp(cosine, -1.0, 1.0)) * 180 / 3.14159265358979323846;
        q.maxNonOrthogonality = std::max(q.maxNonOrthogonality, angle);
        angles += angle;
    }
    q.averageNonOrthogonality = mesh.internalFaces() > 0 ? angles / mesh.internalFaces() : 0;
    for (const gf::core::PolyPatch &p : mesh.patches) {
        double a = 0;
        for (int f = p.start; f < p.start + p.size; ++f)
            a += length(area[size_t(f)]);
        q.patchArea.push_back(a);
    }
    return q;
}

} // namespace gf::mesh
