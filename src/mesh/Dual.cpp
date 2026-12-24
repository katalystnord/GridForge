#include "mesh/Dual.h"

#include "core/SideFaces.h"
#include "mesh/Boundary.h"

#include <vtkCell.h>
#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkPoints.h>
#include <vtkCellType.h>
#include <vtkGenericCell.h>
#include <vtkNew.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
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

// Whether the outside is sharp at an edge between two of its triangles:
// the space inside turns more than 210 degrees there (a part's own edge,
// seen from the fluid round it). n and m are the triangles' normals out of
// the mesh, `beyond` goes from the edge to the second's third corner.
bool turnsAway(const V &n, const V &m, const V &beyond)
{
    static const double most = std::cos(30 * 3.14159265358979323846 / 180);
    return dot(beyond, n) > 0 && dot(n, m) < most * length(n) * length(m);
}

} // namespace

namespace {

struct DualFace {
    std::vector<int> loop;
    int owner, neighbour;    // neighbour -1 on the boundary
    int patch = 0;           // the geometry face, for a boundary face
    int splitTriangle = -1;  // a parted node's: the outside triangle it is a third of
};

struct DualBuild {
    std::vector<V> points;
    std::vector<DualFace> faces;
    int cells = 0;                    // the nodes'
    std::vector<int> extraCellNodes;  // the further cells', each its node
    std::vector<OutsideTriangle> outside;
    int outsideAt = 0;  // where the outside triangles' centres start among the points
    std::map<Edge, int> middleOf;
    std::map<vtkIdType, int> pointOfNode;
    std::map<std::array<vtkIdType, 3>, int> outsideTriangle;  // sorted corners -> outside triangle
};

// The dual's points and faces (dualMesh's work), not yet ordered. With
// `split` a geometry face (0: none), every edge on that face gets its
// middle and every node on it its own point, and each node's fan there
// goes through every edge's middle: so cells built beyond the face from
// the same centres and middles (dualWithLayers' columns) meet it exactly.
// A node on a sharp edge (turnsAway) is parted: one cell round it would
// wrap the edge, so it gets one for each of its tetrahedra, the part of
// each that is nearest it, as OpenFOAM's polyDualMesh -concaveMultiCells
// does.
QString buildDual(const gf::core::ResultsSeries &mesh, int split, DualBuild &b)
{
    auto fail = [&](const QString &why) { return why; };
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

    // The outside, each triangle on its geometry face (mesh/Boundary).
    QString unsettled;
    const Outside found = gf::mesh::outside(mesh, &unsettled);
    if (!unsettled.isEmpty())
        return fail(unsettled);
    const std::vector<OutsideTriangle> &outside = found.triangles;
    const std::map<Edge, std::vector<int>> &outsideOf = found.edges;

    // Feature edges: outside edges between two geometry faces; their
    // nodes are feature nodes.
    std::set<Edge> feature, middled;
    std::set<vtkIdType> featureNode;
    for (const auto &[e, tris] : outsideOf)
        if (outside[size_t(tris[0])].face != outside[size_t(tris[1])].face) {
            feature.insert(e);
            featureNode.insert(e.first);
            featureNode.insert(e.second);
        }
    // On the split face, every edge has its middle and every node a point.
    middled = feature;
    for (const auto &[e, tris] : outsideOf)
        if (split && (outside[size_t(tris[0])].face == split || outside[size_t(tris[1])].face == split)) {
            middled.insert(e);
            featureNode.insert(e.first);
            featureNode.insert(e.second);
        }

    std::set<vtkIdType> parted;
    for (const auto &[e, tris] : outsideOf) {
        if (tris.size() != 2)
            continue;
        auto normal = [&](int t) {
            const auto &c = outside[size_t(t)].corners;
            return cross(sub(node[size_t(c[1])], node[size_t(c[0])]), sub(node[size_t(c[2])], node[size_t(c[0])]));
        };
        V beyond{0, 0, 0};
        for (vtkIdType w : outside[size_t(tris[1])].corners)
            if (w != e.first && w != e.second)
                beyond = sub(node[size_t(w)], node[size_t(e.first)]);
        if (turnsAway(normal(tris[0]), normal(tris[1]), beyond)) {
            parted.insert(e.first);
            parted.insert(e.second);
        }
    }
    // A parted node's cells: the first of its tetrahedra's is its own, the
    // others' come after every node's. Its edges all have their middles.
    std::vector<int> extraCellNodes;
    std::map<std::pair<vtkIdType, int>, int> partOf;  // (parted node, tetrahedron) -> its cell
    if (!parted.empty()) {
        std::set<vtkIdType> met;
        for (size_t c = 0; c < tet.size(); ++c)
            for (vtkIdType v : tet[c]) {
                if (!parted.count(v))
                    continue;
                if (met.insert(v).second) {
                    partOf[{v, int(c)}] = int(v);
                } else {
                    partOf[{v, int(c)}] = int(nodes) + int(extraCellNodes.size());
                    extraCellNodes.push_back(int(v));
                }
                for (vtkIdType w : tet[c])
                    if (w != v)
                        middled.insert(edge(v, w));
            }
        featureNode.insert(parted.begin(), parted.end());
    }
    auto cellOf = [&](vtkIdType v, int tetrahedron) {
        return parted.count(v) ? partOf.at({v, tetrahedron}) : int(v);
    };

    // The dual's points: each tetrahedron's centre, then each outside
    // triangle's, each feature edge's middle, each feature node.
    std::vector<V> points;
    for (const auto &t : tet)
        points.push_back(times(plus(plus(node[size_t(t[0])], node[size_t(t[1])]), plus(node[size_t(t[2])], node[size_t(t[3])])), 0.25));
    const int outsideAt = int(points.size());
    for (const OutsideTriangle &t : outside)
        points.push_back(times(plus(plus(node[size_t(t.corners[0])], node[size_t(t.corners[1])]), node[size_t(t.corners[2])]),
                               1.0 / 3));
    std::map<Edge, int> middleOf;
    for (const Edge &e : middled) {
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

    // The triangles at parted nodes: the tetrahedra on their sides, and
    // each its centre, an inside one's a new point.
    std::map<std::array<vtkIdType, 3>, std::vector<int>> sidesOf;
    std::map<std::array<vtkIdType, 3>, int> centreOf;
    if (!parted.empty())
        for (size_t c = 0; c < tet.size(); ++c)
            for (int skip = 0; skip < 4; ++skip) {
                std::array<vtkIdType, 3> key{};
                int n = 0;
                for (int k = 0; k < 4; ++k)
                    if (k != skip)
                        key[size_t(n++)] = tet[c][size_t(k)];
                if (!parted.count(key[0]) && !parted.count(key[1]) && !parted.count(key[2]))
                    continue;
                std::sort(key.begin(), key.end());
                sidesOf[key].push_back(int(c));
            }
    for (const auto &[key, sides] : sidesOf) {
        if (const auto t = outsideTriangle.find(key); t != outsideTriangle.end()) {
            centreOf[key] = outsideAt + t->second;
            continue;
        }
        centreOf[key] = int(points.size());
        points.push_back(times(plus(plus(node[size_t(key[0])], node[size_t(key[1])]), node[size_t(key[2])]), 1.0 / 3));
    }
    auto centreOfTriangle = [&](vtkIdType a, vtkIdType b, vtkIdType c) {
        std::array<vtkIdType, 3> key{a, b, c};
        std::sort(key.begin(), key.end());
        const auto it = centreOf.find(key);
        return it == centreOf.end() ? -1 : it->second;
    };
    auto turnedTo = [&](std::vector<int> loop, const V &toward) {
        if (dot(areaVector(loop, points), toward) < 0)
            std::reverse(loop.begin(), loop.end());
        return loop;
    };

    // Internal faces: one for each edge, between its two nodes' cells (at a
    // parted node one for each tetrahedron round the edge).
    std::vector<DualFace> faces;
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
        const bool apart = parted.count(a) || parted.count(b);
        size_t walked = 0;
        for (size_t steps = 0; steps <= ring.size(); ++steps) {
            loop.push_back(at);
            ++walked;
            const auto o = others(at);
            const vtkIdType next = o[0] == from ? o[1] : o[0];
            if (apart)
                faces.push_back({turnedTo({middleOf.at(e), centreOfTriangle(a, b, from), at, centreOfTriangle(a, b, next)},
                                          sub(node[size_t(b)], node[size_t(a)])),
                                 cellOf(a, at), cellOf(b, at), 0, -1});
            if (const int t = outsideAcross(a, b, next); t >= 0) {
                loop.push_back(outsideAt + t);
                if (middleOf.count(e))
                    loop.push_back(middleOf[e]);
                break;
            }
            // Past a triangle that a parted node cuts: through its centre.
            if (const int c = centreOfTriangle(a, b, next); c >= 0)
                loop.push_back(c);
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
        if (firstOutside < 0 && walked != ring.size())
            return fail("the tetrahedra around an inside edge do not close round it");
        if (firstOutside >= 0 && walked != ring.size())
            return fail("the tetrahedra around an outside edge do not reach round it");
        if (!apart)
            faces.push_back({turnedTo(loop, sub(node[size_t(b)], node[size_t(a)])), int(a), int(b), 0, -1});
    }
    // Between a parted node's own cells, a third of each triangle at it.
    for (const auto &[key, sides] : sidesOf)
        for (int k = 0; k < 3 && sides.size() == 2; ++k) {
            const vtkIdType v = key[size_t(k)], w = key[size_t((k + 1) % 3)], u = key[size_t((k + 2) % 3)];
            if (!parted.count(v))
                continue;
            const std::vector<int> third{pointOfNode.at(v), middleOf.at(edge(v, w)), centreOf.at(key), middleOf.at(edge(v, u))};
            faces.push_back({turnedTo(third, sub(points[size_t(sides[1])], points[size_t(sides[0])])), cellOf(v, sides[0]),
                             cellOf(v, sides[1]), 0, -1});
        }
    const size_t internal = faces.size();

    // Boundary faces: for each outside node, each run of its outside
    // triangles not cut by a feature edge.
    std::map<vtkIdType, std::vector<int>> trianglesAt;
    for (size_t t = 0; t < outside.size(); ++t)
        for (vtkIdType p : outside[t].corners)
            trianglesAt[p].push_back(int(t));
    for (const auto &[v, tris] : trianglesAt) {
        if (parted.count(v)) {
            // A third of each triangle, its tetrahedron's cell's.
            for (int t : tris) {
                const auto &c = outside[size_t(t)].corners;
                const size_t k = size_t(std::find(c.begin(), c.end(), v) - c.begin());
                std::array<vtkIdType, 3> key = c;
                std::sort(key.begin(), key.end());
                faces.push_back({{pointOfNode.at(v), middleOf.at(edge(v, c[(k + 1) % 3])), outsideAt + t,
                                  middleOf.at(edge(v, c[(k + 2) % 3]))},
                                 cellOf(v, sidesOf.at(key).front()), -1, outside[size_t(t)].face, t});
            }
            continue;
        }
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
            const auto &pair = outsideOf.at(edge(v, w));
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
            std::vector<vtkIdType> crossed;  // the edge (v, w) left by each triangle of the run, to the next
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
                crossed.push_back(out);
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
            // Each triangle's centre, and the middle of each edge crossed
            // that has one (on the split face, every edge has).
            for (size_t r = 0; r < run.size(); ++r) {
                loop.push_back(outsideAt + run[r]);
                if (r < crossed.size())
                    if (const auto m = middleOf.find(edge(v, crossed[r])); m != middleOf.end())
                        loop.push_back(m->second);
            }
            if (startEdge >= 0)
                loop.push_back(middleOf[edge(v, endEdge)]);
            // Turned out of the solid, as its triangles are.
            V outward{0, 0, 0};
            for (int r : run)
                outward = plus(outward, cross(sub(node[size_t(outside[size_t(r)].corners[1])], node[size_t(outside[size_t(r)].corners[0])]),
                                              sub(node[size_t(outside[size_t(r)].corners[2])], node[size_t(outside[size_t(r)].corners[0])])));
            if (dot(areaVector(loop, points), outward) < 0)
                std::reverse(loop.begin(), loop.end());
            faces.push_back({loop, int(v), -1, outside[size_t(first)].face, -1});
        }
    }

    b.points = points;
    b.faces = faces;
    b.cells = int(nodes);
    b.extraCellNodes = extraCellNodes;
    b.outside = outside;
    b.outsideAt = outsideAt;
    b.middleOf = middleOf;
    b.pointOfNode = pointOfNode;
    b.outsideTriangle = outsideTriangle;
    return {};
}

// A polyhedral mesh of these points and faces: the internal faces by owner,
// then neighbour; then each patch's, by owner; the points used, in the
// order the faces first use them.
gf::core::PolyMesh assemble(const std::vector<V> &points, std::vector<DualFace> faces, int cells)
{
    std::stable_partition(faces.begin(), faces.end(), [](const DualFace &f) { return f.neighbour >= 0; });
    const auto internal = std::find_if(faces.begin(), faces.end(), [](const DualFace &f) { return f.neighbour < 0; });
    std::stable_sort(faces.begin(), internal, [](const DualFace &x, const DualFace &y) {
        return x.owner != y.owner ? x.owner < y.owner : x.neighbour < y.neighbour;
    });
    std::stable_sort(internal, faces.end(), [](const DualFace &x, const DualFace &y) {
        return x.patch != y.patch ? x.patch < y.patch : x.owner < y.owner;
    });
    gf::core::PolyMesh out;
    out.cells = cells;
    std::vector<int> used(points.size(), -1);
    for (size_t k = 0; k < faces.size(); ++k) {
        const DualFace &f = faces[k];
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
        if (f.neighbour >= 0) {
            out.neighbour.push_back(f.neighbour);
        } else {
            if (out.patches.empty() || out.patches.back().name != QString("Face%1").arg(f.patch))
                out.patches.push_back({QString("Face%1").arg(f.patch), int(k), 0});
            ++out.patches.back().size;
        }
    }
    return out;
}

} // namespace

gf::core::PolyMesh dualMesh(const gf::core::ResultsSeries &mesh, QString *error)
{
    DualBuild b;
    if (const QString why = buildDual(mesh, 0, b); !why.isEmpty()) {
        *error = why;
        return {};
    }
    for (DualFace &f : b.faces)
        if (f.neighbour >= 0 && f.owner > f.neighbour) {
            std::swap(f.owner, f.neighbour);
            std::reverse(f.loop.begin(), f.loop.end());
        }
    gf::core::PolyMesh out = assemble(b.points, b.faces, b.cells + int(b.extraCellNodes.size()));
    out.extraCellNodes = b.extraCellNodes;
    const vtkIdType tets = mesh.points.front().grid->GetNumberOfCells();
    out.provenance << "dual: GridForge's, of " + QString::number(tets) + " linear tetrahedra: a cell for each of their "
                          + QString::number(b.cells) + " nodes, a face for each edge"
                   << QString("patches: %1, one for each geometry face (its Face<n> set), its edges kept by the faces "
                              "around them")
                          .arg(out.patches.size());
    if (!b.extraCellNodes.empty())
        out.provenance << QString("dual: %1 further cells at the part's sharp edges, where a node has one for each of its "
                                  "tetrahedra")
                              .arg(b.extraCellNodes.size());
    for (const QString &line : mesh.provenance)
        out.provenance << "tetrahedra: " + line;
    return out;
}

namespace {

// dualWithLayers' work, the columns of the wall nodes in `alsoCut` cut too;
// *wallNode: each node of a column (and so its cells') wall node.
gf::core::PolyMesh layeredDual(const gf::core::ResultsSeries &layered, const std::set<vtkIdType> &alsoCut,
                               std::map<vtkIdType, vtkIdType> *wallNode, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return gf::core::PolyMesh{};
    };
    if (layered.points.empty() || !layered.points.front().grid)
        return fail("no mesh to make the dual of");
    vtkUnstructuredGrid *grid = layered.points.front().grid;
    vtkDataArray *layerOf = grid->GetCellData()->GetArray("layer");
    if (!layerOf)
        return fail("the mesh has no wall layers (no cell data \"layer\")");
    const vtkIdType nodes = grid->GetNumberOfPoints();
    auto position = [&](vtkIdType p) {
        V x;
        grid->GetPoint(p, x.data());
        return x;
    };
    // The tetrahedra and the prisms; each wall node's column of layer
    // nodes (a prism's base corner i and top corner i + 3 are one column).
    std::vector<vtkIdType> tets, prisms;
    int layers = 0;
    std::map<vtkIdType, vtkIdType> up;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        const int type = grid->GetCellType(c);
        if (type == VTK_TETRA) {
            tets.push_back(c);
        } else if (type == VTK_WEDGE) {
            prisms.push_back(c);
            layers = std::max(layers, int(layerOf->GetTuple1(c)));
            vtkIdType n;
            const vtkIdType *p;
            grid->GetCellPoints(c, n, p);
            for (int k = 0; k < 3; ++k)
                up[p[k]] = p[k + 3];
        } else {
            return fail("the dual with layers is made of linear tetrahedra and the layers' prisms; this mesh has "
                        "other cells");
        }
    }
    // The wall's triangles (the first layer's bases, turned out of the
    // mesh), each with its geometry face.
    QString unsettled;
    const OutsideFaces outsideAll = outsideFaces(layered, &unsettled);
    if (!unsettled.isEmpty())
        return fail(unsettled);
    std::map<std::vector<vtkIdType>, int> patchOf;
    for (const OutsideFace &f : outsideAll.faces) {
        std::vector<vtkIdType> key = f.corners;
        std::sort(key.begin(), key.end());
        patchOf[key] = f.face;
    }
    struct Wall {
        std::array<vtkIdType, 3> corners;
        int face;
    };
    std::vector<Wall> wall;
    for (vtkIdType c : prisms) {
        if (int(layerOf->GetTuple1(c)) != 1)
            continue;
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        std::vector<vtkIdType> key{p[0], p[1], p[2]};
        std::sort(key.begin(), key.end());
        const auto f = patchOf.find(key);
        if (f == patchOf.end())
            return fail("a first layer's prism has its base off the outside");
        wall.push_back({{p[0], p[1], p[2]}, f->second});
    }
    // Each wall node's column, from the wall (level 0) to the layers'
    // inner end (level N).
    std::map<vtkIdType, std::vector<vtkIdType>> column;
    for (const Wall &t : wall)
        for (vtkIdType v : t.corners)
            if (!column.count(v)) {
                std::vector<vtkIdType> c{v};
                for (int k = 0; k < layers; ++k) {
                    const auto it = up.find(c.back());
                    if (it == up.end())
                        return fail("a wall node's column of layers ends short");
                    c.push_back(it->second);
                }
                column[v] = c;
                for (int k = 0; k < layers; ++k)
                    (*wallNode)[c[size_t(k)]] = v;
            }

    // The tetrahedra alone, their nodes numbered anew; the layers' inner
    // surface a face of their own, numbered after every geometry face, on
    // which the dual's fans take every edge's middle.
    std::vector<vtkIdType> subOf(static_cast<size_t>(nodes), -1), full;
    vtkNew<vtkPoints> subPoints;
    subPoints->SetDataTypeToDouble();
    auto subGrid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    for (vtkIdType c : tets) {
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        vtkIdType ids[4];
        for (int k = 0; k < 4; ++k) {
            if (subOf[size_t(p[k])] < 0) {
                subOf[size_t(p[k])] = subPoints->InsertNextPoint(grid->GetPoint(p[k]));
                full.push_back(p[k]);
            }
            ids[k] = subOf[size_t(p[k])];
        }
        subGrid->InsertNextCell(VTK_TETRA, 4, ids);
    }
    subGrid->SetPoints(subPoints);
    gf::core::ResultsSeries tetrahedra;
    tetrahedra.points.push_back({0.0, subGrid});
    int split = 0;
    for (const gf::core::NamedSet &set : layered.sets) {
        bool ok = false;
        const int f = set.nodes && set.name.startsWith("Face") ? set.name.mid(4).toInt(&ok) : 0;
        if (!ok)
            continue;
        split = std::max(split, f + 1);
        gf::core::NamedSet kept{set.name, true, {}};
        for (vtkIdType v : set.members)
            if (subOf[size_t(v)] >= 0)
                kept.members.push_back(subOf[size_t(v)]);
        tetrahedra.sets.push_back(kept);
    }
    std::map<vtkIdType, vtkIdType> wallNodeOf;  // an inner end (full) -> its wall node
    gf::core::NamedSet inner{QString("Face%1").arg(split), true, {}};
    for (const auto &[v, c] : column) {
        wallNodeOf[c.back()] = v;
        if (subOf[size_t(c.back())] < 0)
            return fail("a column of layers does not reach the tetrahedra");
        inner.members.push_back(subOf[size_t(c.back())]);
    }
    std::sort(inner.members.begin(), inner.members.end());
    tetrahedra.sets.push_back(inner);
    // Which face each side is on, as the mesher said it: by its nodes alone
    // a side in a narrow channel lies on two.
    {
        std::map<gf::core::SideKey, int> said;
        for (const auto &[key, face] : gf::core::sideFaces(grid)) {
            std::vector<vtkIdType> corners;
            for (vtkIdType v : key)
                if (v >= 0 && subOf[size_t(v)] >= 0)
                    corners.push_back(subOf[size_t(v)]);
            if (corners.size() == 3 && key[3] < 0)
                said[gf::core::sideKey(corners)] = face;
        }
        if (!said.empty()) {
            for (const Wall &t : wall) {
                std::vector<vtkIdType> corners;
                for (vtkIdType v : t.corners)
                    corners.push_back(subOf[size_t(column[v].back())]);
                said[gf::core::sideKey(corners)] = split;
            }
            gf::core::setSideFaces(subGrid, said);
        }
    }
    DualBuild b;
    if (const QString why = buildDual(tetrahedra, split, b); !why.isEmpty())
        return fail(why);

    // The points of each level: a wall triangle's centre, a wall edge's
    // middle, a wall node; at the inner end (level N) the dual's own.
    std::vector<V> points = b.points;
    std::map<std::tuple<int, int, vtkIdType, vtkIdType, vtkIdType>, int> made;  // (level, kind, ids) -> point
    std::map<std::array<vtkIdType, 3>, int> dualTriangle;  // sorted inner-end corners (sub) -> outside triangle
    for (size_t t = 0; t < b.outside.size(); ++t) {
        std::array<vtkIdType, 3> key = b.outside[t].corners;
        std::sort(key.begin(), key.end());
        dualTriangle[key] = int(t);
    }
    auto at = [&](vtkIdType v, int level) { return column[v][size_t(level)]; };
    auto nodePoint = [&](vtkIdType v, int level) {
        if (level == layers)
            return b.pointOfNode.at(subOf[size_t(at(v, level))]);
        auto [it, fresh] = made.try_emplace({level, 0, v, 0, 0}, int(points.size()));
        if (fresh)
            points.push_back(position(at(v, level)));
        return it->second;
    };
    auto middlePoint = [&](vtkIdType v, vtkIdType w, int level) {
        if (level == layers)
            return b.middleOf.at(edge(subOf[size_t(at(v, level))], subOf[size_t(at(w, level))]));
        auto [it, fresh] = made.try_emplace({level, 1, std::min(v, w), std::max(v, w), 0}, int(points.size()));
        if (fresh)
            points.push_back(times(plus(position(at(v, level)), position(at(w, level))), 0.5));
        return it->second;
    };
    auto centrePoint = [&](const Wall &t, int level) {
        if (level == layers) {
            std::array<vtkIdType, 3> key{subOf[size_t(at(t.corners[0], level))], subOf[size_t(at(t.corners[1], level))],
                                         subOf[size_t(at(t.corners[2], level))]};
            std::sort(key.begin(), key.end());
            return b.outsideAt + dualTriangle.at(key);
        }
        std::array<vtkIdType, 3> key = t.corners;
        std::sort(key.begin(), key.end());
        auto [it, fresh] = made.try_emplace({level, 2, key[0], key[1], key[2]}, int(points.size()));
        if (fresh)
            points.push_back(times(plus(plus(position(at(t.corners[0], level)), position(at(t.corners[1], level))),
                                        position(at(t.corners[2], level))),
                                   1.0 / 3));
        return it->second;
    };

    // Each wall node's fan of wall triangles, in order round it, and the
    // runs of it on one geometry face (where the wall meets a face without
    // layers the fan is open, and the node is a point of its loops).
    std::map<std::pair<vtkIdType, vtkIdType>, std::vector<int>> wallEdge;
    std::map<vtkIdType, std::vector<int>> trianglesAt;
    for (size_t t = 0; t < wall.size(); ++t)
        for (int k = 0; k < 3; ++k) {
            const vtkIdType v = wall[t].corners[size_t(k)], w = wall[t].corners[size_t((k + 1) % 3)];
            wallEdge[edge(v, w)].push_back(int(t));
            trianglesAt[v].push_back(int(t));
        }
    auto otherCorners = [&](int t, vtkIdType v) {
        std::array<vtkIdType, 2> w{};
        int n = 0;
        for (vtkIdType p : wall[size_t(t)].corners)
            if (p != v)
                w[size_t(n++)] = p;
        return w;
    };
    auto outwardAt = [&](const std::vector<int> &tris) {
        V o{0, 0, 0};
        for (int t : tris) {
            const auto &c = wall[size_t(t)].corners;
            o = plus(o, cross(sub(position(c[1]), position(c[0])), sub(position(c[2]), position(c[0]))));
        }
        return o;
    };
    // The wall's sharp edges (turnsAway). A column round such an edge would
    // wrap it, its cell's centre in the part; so it is parted there, a
    // cell on each side.
    std::set<std::pair<vtkIdType, vtkIdType>> sharp;
    for (const auto &[e, tris] : wallEdge) {
        if (tris.size() != 2)
            continue;
        const V n = outwardAt({tris[0]}), m = outwardAt({tris[1]});
        const V from = position(e.first);
        V beyond{0, 0, 0};
        for (vtkIdType w : wall[size_t(tris[1])].corners)
            if (w != e.first && w != e.second)
                beyond = sub(position(w), from);
        if (turnsAway(n, m, beyond))
            sharp.insert(e);
    }
    // The wall nodes whose polyhedron above is parted (buildDual).
    std::set<vtkIdType> partedAbove;
    for (const DualFace &f : b.faces)
        if (f.neighbour < 0 && f.patch == split && f.splitTriangle >= 0)
            partedAbove.insert(wallNodeOf.at(full[size_t(f.owner < b.cells ? f.owner : b.extraCellNodes[size_t(f.owner - b.cells)])]));
    // Each wall node's pieces: its fan of triangles, whole; at a sharp edge
    // (or under a parted polyhedron) a piece for each triangle. Larger ones,
    // from sharp edge to sharp edge, had their centres outside themselves:
    // round the end of an edge on another wall (an elbow's), and where the
    // walls are curved, a thin shell (a tee's, a mitred bend's).
    struct Piece {
        std::vector<int> fan;
        std::vector<vtkIdType> crossed;  // the edge (v, w) after each triangle
        bool open = false;               // not all the way round
        vtkIdType start = -1;            // an open piece's first edge
    };
    std::map<vtkIdType, std::vector<Piece>> piecesAt;
    std::map<std::pair<vtkIdType, int>, int> pieceOf;  // (wall node, triangle) -> its piece
    for (const auto &[v, tris] : trianglesAt) {
        // The fan in order: from an open edge if there is one.
        int first = tris.front();
        vtkIdType came = -1;
        for (int t : tris)
            for (vtkIdType w : otherCorners(t, v))
                if (wallEdge[edge(v, w)].size() == 1 && came < 0) {
                    first = t;
                    came = w;
                }
        const bool open = came >= 0;
        if (!open)
            came = otherCorners(first, v)[0];
        const vtkIdType openStart = came;
        std::vector<int> fan;
        std::vector<vtkIdType> crossed;  // the edge (v, w) after each triangle
        for (int t = first;;) {
            fan.push_back(t);
            const auto w = otherCorners(t, v);
            const vtkIdType out = w[0] == came ? w[1] : w[0];
            crossed.push_back(out);
            const auto &across = wallEdge[edge(v, out)];
            if (across.size() == 1)
                break;  // the open fan's end
            const int next = across[0] == t ? across[1] : across[0];
            if (next == first)
                break;  // round
            came = out;
            t = next;
            if (fan.size() > tris.size())
                return fail("a wall node's triangles do not go round it");
        }
        bool cut = partedAbove.count(v) > 0 || alsoCut.count(v) > 0;
        for (vtkIdType w : crossed)
            cut = cut || sharp.count(edge(v, w));
        std::vector<Piece> &pieces = piecesAt[v];
        if (!cut) {
            pieces.push_back({fan, crossed, open, open ? openStart : vtkIdType(-1)});
        } else {
            vtkIdType start = open ? openStart : crossed.back();
            for (size_t r = 0; r < fan.size(); ++r) {
                pieces.push_back({{fan[r]}, {crossed[r]}, true, start});
                start = crossed[r];
            }
        }
        for (size_t q = 0; q < pieces.size(); ++q)
            for (int t : pieces[q].fan)
                pieceOf[{v, t}] = int(q);
    }

    // The cells: cell k is node k's, as in the plain dual: a polyhedron its
    // tetrahedra's node's, a column's cell the node's at its outer level.
    // A parted column's further cells after them, each with its node.
    if (vtkIdType(b.cells) + vtkIdType(column.size()) * layers != nodes)
        return fail(QString("%1 cells for a mesh of %2 nodes").arg(b.cells + int(column.size()) * layers).arg(nodes));
    std::vector<int> extraCellNodes;
    for (int v : b.extraCellNodes)  // the polyhedra's first
        extraCellNodes.push_back(int(full[size_t(v)]));
    std::map<vtkIdType, int> furtherAt;  // a parted column's first further cell
    for (const auto &[v, pieces] : piecesAt) {
        furtherAt[v] = int(nodes) + int(extraCellNodes.size());
        for (size_t q = 1; q < pieces.size(); ++q)
            for (int k = 1; k <= layers; ++k)
                extraCellNodes.push_back(int(at(v, k - 1)));
    }
    auto cellOf = [&](vtkIdType v, int piece, int k) {
        return piece == 0 ? int(at(v, k - 1)) : furtherAt.at(v) + (piece - 1) * layers + (k - 1);
    };

    // The dual's cells by their numbers here; each outside triangle of it
    // on the inner ends, its wall triangle.
    auto polyhedron = [&](int c) { return c < b.cells ? int(full[size_t(c)]) : int(nodes) + c - b.cells; };
    std::map<int, int> wallOf;
    for (size_t t = 0; t < wall.size(); ++t)
        wallOf[centrePoint(wall[t], layers) - b.outsideAt] = int(t);

    std::vector<DualFace> faces;
    // The dual's faces; those around the inner ends now between each
    // polyhedron and its wall node's top cell, turned out of the
    // tetrahedra into it (a parted column's made below, piece by piece).
    for (const DualFace &f : b.faces) {
        DualFace own = f;
        own.owner = polyhedron(f.owner);
        if (f.neighbour >= 0) {
            own.neighbour = polyhedron(f.neighbour);
        } else if (f.patch == split) {
            const int node = f.owner < b.cells ? f.owner : b.extraCellNodes[size_t(f.owner - b.cells)];
            const vtkIdType v = wallNodeOf.at(full[size_t(node)]);
            int piece = 0;
            if (f.splitTriangle >= 0) {
                piece = pieceOf.at({v, wallOf.at(f.splitTriangle)});
            } else if (piecesAt.at(v).size() > 1) {
                continue;
            }
            own.neighbour = cellOf(v, piece, layers);
            own.patch = 0;
        }
        faces.push_back(own);
    }
    auto turned = [&](std::vector<int> loop, const V &toward) {
        if (dot(areaVector(loop, points), toward) < 0)
            std::reverse(loop.begin(), loop.end());
        return loop;
    };
    for (const auto &[v, pieces] : piecesAt)
        for (size_t q = 0; q < pieces.size(); ++q) {
            const Piece &piece = pieces[q];
            const V outward = outwardAt(piece.fan);
            // A level's loop round v, as the dual's fan there goes: each
            // triangle's centre and the middle of the edge it is left by;
            // an open piece from the node and its first edge's middle.
            auto loopAt = [&](int level) {
                std::vector<int> loop;
                if (piece.open) {
                    loop.push_back(nodePoint(v, level));
                    loop.push_back(middlePoint(v, piece.start, level));
                }
                for (size_t r = 0; r < piece.fan.size(); ++r) {
                    loop.push_back(centrePoint(wall[size_t(piece.fan[r])], level));
                    loop.push_back(middlePoint(v, piece.crossed[r], level));
                }
                return loop;
            };
            // The levels between layers, from cell k to k + 1; a parted
            // column's last, to the polyhedron.
            for (int k = 1; k < layers; ++k)
                faces.push_back({turned(loopAt(k), times(outward, -1)), cellOf(v, int(q), k), cellOf(v, int(q), k + 1), 0, -1});
            if (pieces.size() > 1) {
                if (!partedAbove.count(v))
                    faces.push_back({turned(loopAt(layers), times(outward, -1)), cellOf(v, int(q), layers),
                                     int(at(v, layers)), 0, -1});
                // Between this piece and the next, at the edge they share.
                const Piece &next = pieces[(q + 1) % pieces.size()];
                const vtkIdType w = piece.crossed.back();
                if (next.start == w) {
                    const V across = sub(points[size_t(centrePoint(wall[size_t(next.fan.front())], 0))],
                                         points[size_t(centrePoint(wall[size_t(piece.fan.back())], 0))]);
                    for (int k = 1; k <= layers; ++k)
                        faces.push_back({turned({nodePoint(v, k - 1), middlePoint(v, w, k - 1), middlePoint(v, w, k),
                                                 nodePoint(v, k)},
                                                across),
                                         cellOf(v, int(q), k), cellOf(v, int((q + 1) % pieces.size()), k), 0, -1});
                }
            }
            // The wall (level 0): a face for each run of the piece on one
            // geometry face, the node a point of each where the runs part.
            const std::vector<int> &fan = piece.fan;
            const std::vector<vtkIdType> &crossed = piece.crossed;
            bool parted = piece.open;
            for (size_t r = 1; r < fan.size(); ++r)
                parted = parted || wall[size_t(fan[r])].face != wall[size_t(fan[0])].face;
            if (!parted) {
                faces.push_back({turned(loopAt(0), outward), cellOf(v, int(q), 1), -1, wall[size_t(fan[0])].face, -1});
                continue;
            }
            // Start a run at a change of face (or the open start).
            size_t s0 = 0;
            if (!piece.open)
                for (size_t r = 0; r < fan.size(); ++r)
                    if (wall[size_t(fan[r])].face != wall[size_t(fan[(r + fan.size() - 1) % fan.size()])].face) {
                        s0 = r;
                        break;
                    }
            vtkIdType entry = piece.open ? piece.start : crossed[(s0 + fan.size() - 1) % fan.size()];
            for (size_t r = 0; r < fan.size();) {
                auto triangle = [&](size_t i) { return fan[(s0 + i) % fan.size()]; };
                const int face = wall[size_t(triangle(r))].face;
                std::vector<int> loop{nodePoint(v, 0), middlePoint(v, entry, 0)};
                std::vector<int> run;
                while (r < fan.size() && wall[size_t(triangle(r))].face == face) {
                    loop.push_back(centrePoint(wall[size_t(triangle(r))], 0));
                    run.push_back(triangle(r));
                    entry = crossed[(s0 + r) % fan.size()];
                    ++r;
                    if (r < fan.size() && wall[size_t(triangle(r))].face == face)
                        loop.push_back(middlePoint(v, entry, 0));
                }
                loop.push_back(middlePoint(v, entry, 0));
                faces.push_back({turned(loop, outwardAt(run)), cellOf(v, int(q), 1), -1, face, -1});
            }
        }
    // The columns' sides: between the columns of each wall edge's ends,
    // through the centres of the triangles beside it and its middle, a
    // strip for each layer; where the wall ends at a face without layers,
    // that face's strips from each end to the middle.
    for (const auto &[e, tris] : wallEdge) {
        const vtkIdType v = e.first, w = e.second;
        const V along = sub(position(w), position(v));
        for (int k = 1; k <= layers; ++k) {
            // Through one triangle's centre alone at the wall's end and at
            // an edge an end's fan is cut at (there one side for each
            // triangle).
            auto side = [&](std::vector<int> loop, int t) {
                const int a = cellOf(v, pieceOf.at({v, t}), k), c = cellOf(w, pieceOf.at({w, t}), k);
                faces.push_back({turned(std::move(loop), along), a, c, 0, -1});
            };
            auto half = [&](int t) {
                side({centrePoint(wall[size_t(t)], k - 1), middlePoint(v, w, k - 1), middlePoint(v, w, k),
                      centrePoint(wall[size_t(t)], k)},
                     t);
            };
            // (Neither end cut there: one side, or two cells would share two
            // faces.)
            if (tris.size() == 2 && pieceOf.at({v, tris[0]}) == pieceOf.at({v, tris[1]})
                && pieceOf.at({w, tris[0]}) == pieceOf.at({w, tris[1]}))
                side({centrePoint(wall[size_t(tris[0])], k - 1), middlePoint(v, w, k - 1),
                      centrePoint(wall[size_t(tris[1])], k - 1), centrePoint(wall[size_t(tris[1])], k),
                      middlePoint(v, w, k), centrePoint(wall[size_t(tris[0])], k)},
                     tris[0]);
            else
                for (int t : tris)
                    half(t);
            if (tris.size() == 1) {
                // The face without layers there: the layers' side, from
                // each end to the middle, in that face's patch.
                std::vector<vtkIdType> key{at(v, k - 1), at(w, k - 1), at(w, k), at(v, k)};
                std::sort(key.begin(), key.end());
                const auto patch = patchOf.find(key);
                if (patch == patchOf.end())
                    return fail("the layers' side where the wall ends is off the outside");
                const V out = sub(times(plus(position(v), position(w)), 0.5),
                                  times(plus(plus(position(wall[size_t(tris[0])].corners[0]),
                                                  position(wall[size_t(tris[0])].corners[1])),
                                             position(wall[size_t(tris[0])].corners[2])),
                                        1.0 / 3));
                for (const vtkIdType end : {v, w}) {
                    std::vector<int> side{nodePoint(end, k - 1), middlePoint(v, w, k - 1), middlePoint(v, w, k),
                                          nodePoint(end, k)};
                    if (dot(areaVector(side, points), out) < 0)
                        std::reverse(side.begin(), side.end());
                    faces.push_back({side, cellOf(end, pieceOf.at({end, tris[0]}), k), -1, patch->second, -1});
                }
            }
        }
    }

    // Each face from its lower-numbered cell to the higher.
    for (DualFace &f : faces)
        if (f.neighbour >= 0 && f.owner > f.neighbour) {
            std::swap(f.owner, f.neighbour);
            std::reverse(f.loop.begin(), f.loop.end());
        }

    gf::core::PolyMesh out = assemble(points, faces, int(nodes) + int(extraCellNodes.size()));
    out.extraCellNodes = extraCellNodes;
    out.provenance << QString("dual with layers: GridForge's: a polyhedron for each of the %1 nodes of %2 tetrahedra, "
                              "and under each of the %3 wall nodes a column of %4 polygonal prisms, its cross-section "
                              "the node's own (its triangles' centres and edges' middles), meeting the polyhedron above "
                              "face to face")
                          .arg(b.cells)
                          .arg(tets.size())
                          .arg(column.size())
                          .arg(layers);
    for (const QString &line : layered.provenance)
        out.provenance << "mesh: " + line;
    return out;
}

} // namespace

gf::core::PolyMesh dualWithLayers(const gf::core::ResultsSeries &layered, QString *error)
{
    // Where a sharp edge fades into a smooth wall (a mitred bend's), or a
    // wall bends within a thin layer, how much is too much for one cell
    // depends on how thin it is. So a column with a cell whose centre lies
    // outside it is cut as at a sharp edge, and the mesh built again.
    std::set<vtkIdType> cut;
    for (int pass = 0;; ++pass) {
        std::map<vtkIdType, vtkIdType> wallNode;
        gf::core::PolyMesh out = layeredDual(layered, cut, &wallNode, error);
        if (out.faces.empty() || pass == 3)
            return out;
        const size_t before = cut.size();
        for (int c : measure(out).wrongCells)
            if (const auto v = wallNode.find(out.nodeOfCell(c)); v != wallNode.end())
                cut.insert(v->second);
        if (cut.size() == before)
            return out;
    }
}

gf::core::PolyMesh cellsAsPolyMesh(const gf::core::ResultsSeries &mesh, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return gf::core::PolyMesh{};
    };
    if (mesh.points.empty() || !mesh.points.front().grid)
        return fail("no mesh");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        const int type = grid->GetCellType(c);
        if (type != VTK_TETRA && type != VTK_WEDGE && type != VTK_HEXAHEDRON)
            return fail("a finite-volume mesh is made of linear cells; this mesh has others (quadratic, order 2, or "
                        "another kind)");
    }
    QString unsettled;
    const OutsideFaces outside = outsideFaces(mesh, &unsettled);
    if (!unsettled.isEmpty())
        return fail(unsettled);
    // Every face, as the cell it is first met in turns it (out of itself);
    // met again, it is between the two, owned by the lower.
    struct Shared {
        std::vector<vtkIdType> turned;
        vtkIdType first, second = -1;
    };
    std::map<std::vector<vtkIdType>, Shared> seen;
    const auto all = cellFaces(grid);
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        for (const auto &ids : all[size_t(c)]) {
            std::vector<vtkIdType> key = ids;
            std::sort(key.begin(), key.end());
            auto [it, fresh] = seen.try_emplace(key, Shared{ids, c});
            if (!fresh)
                it->second.second = c;
        }
    }
    struct Face {
        std::vector<int> loop;
        int owner, neighbour, patch;
    };
    std::vector<Face> internal, boundary;
    for (const auto &[key, s] : seen) {
        if (s.second < 0)
            continue;
        // Turned out of the lower cell: as first met if that is the lower.
        std::vector<int> loop(s.turned.begin(), s.turned.end());
        if (s.first > s.second)
            std::reverse(loop.begin(), loop.end());
        internal.push_back({loop, int(std::min(s.first, s.second)), int(std::max(s.first, s.second)), 0});
    }
    for (const OutsideFace &f : outside.faces)
        boundary.push_back({std::vector<int>(f.corners.begin(), f.corners.end()), int(f.cell), -1, f.face});
    std::sort(internal.begin(), internal.end(), [](const Face &a, const Face &b) {
        return a.owner != b.owner ? a.owner < b.owner : a.neighbour < b.neighbour;
    });
    std::stable_sort(boundary.begin(), boundary.end(), [](const Face &a, const Face &b) {
        return a.patch != b.patch ? a.patch < b.patch : a.owner < b.owner;
    });
    gf::core::PolyMesh out;
    out.cells = int(grid->GetNumberOfCells());
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p) {
        std::array<double, 3> x;
        grid->GetPoint(p, x.data());
        out.points.push_back(x);
    }
    for (const Face &f : internal) {
        out.faces.push_back(f.loop);
        out.owner.push_back(f.owner);
        out.neighbour.push_back(f.neighbour);
    }
    for (const Face &f : boundary) {
        if (out.patches.empty() || out.patches.back().name != QString("Face%1").arg(f.patch))
            out.patches.push_back({QString("Face%1").arg(f.patch), int(out.faces.size()), 0});
        ++out.patches.back().size;
        out.faces.push_back(f.loop);
        out.owner.push_back(f.owner);
    }
    out.provenance << QString("cells: the mesh's own, %1, as a polyhedral mesh; a patch for each geometry face")
                          .arg(out.cells);
    for (const QString &line : mesh.provenance)
        out.provenance << "mesh: " + line;
    return out;
}

PolyQuality measure(const gf::core::PolyMesh &mesh, double toMetres)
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
        for (size_t k = 0; k < loop.size(); ++k) {
            const V &p = P[size_t(loop[k])], &n = P[size_t(loop[(k + 1) % loop.size()])];
            a = plus(a, times(cross(sub(p, mid), sub(n, mid)), 0.5));
        }
        // As OpenFOAM's face::areaAndCentre: each triangle's centre
        // weighted by its area along the face's normal, so that a warped
        // face's centre does not hang on the first guess.
        const double magA = length(a);
        double total = 0;
        for (size_t k = 0; k < loop.size(); ++k) {
            const V &p = P[size_t(loop[k])], &n = P[size_t(loop[(k + 1) % loop.size()])];
            const double s = magA > 0 ? dot(times(cross(sub(p, mid), sub(n, mid)), 0.5), a) / magA : 0;
            c = plus(c, times(plus(plus(p, n), mid), s / 3));
            total += s;
        }
        area[f] = a;
        centre[f] = total > std::numeric_limits<double>::min() ? times(c, 1 / total) : mid;
        q.noArea += !(magA >= std::numeric_limits<double>::min()) ? 1 : 0;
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
    // Closed by its edges too: each edge of a cell's faces, turned out of
    // the cell, used once each way. (A point in one face's edge and not
    // in the face beside it adds no area, and only this finds it.)
    {
        std::vector<std::map<std::pair<int, int>, int>> edges(size_t(mesh.cells));
        for (size_t f = 0; f < mesh.faces.size(); ++f) {
            const auto &loop = mesh.faces[f];
            for (size_t k = 0; k < loop.size(); ++k) {
                const int a = loop[k], b = loop[(k + 1) % loop.size()];
                ++edges[size_t(mesh.owner[f])][{a, b}];
                if (int(f) < mesh.internalFaces())
                    ++edges[size_t(mesh.neighbour[f])][{b, a}];
            }
        }
        for (const auto &e : edges) {
            bool open = false;
            for (const auto &[ab, n] : e) {
                const auto back = e.find({ab.second, ab.first});
                open = open || n != 1 || back == e.end() || back->second != 1;
            }
            q.openEdges += open ? 1 : 0;
        }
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
    // The average as checkMesh's: the angle of the faces' mean cosine
    // (OpenFOAM 14, polyMeshCheckQuality.C), not the mean of the angles.
    double cosines = 0;
    for (int f = 0; f < mesh.internalFaces(); ++f) {
        const int o = mesh.owner[size_t(f)], n = mesh.neighbour[size_t(f)];
        if (o >= n || (f > 0 && (mesh.owner[size_t(f - 1)] > o || (mesh.owner[size_t(f - 1)] == o && mesh.neighbour[size_t(f - 1)] >= n))))
            ++q.outOfOrder;
        const V d = sub(cellCentre[size_t(n)], cellCentre[size_t(o)]);
        const double cosine = dot(area[size_t(f)], d) / std::max(length(area[size_t(f)]) * length(d), 1e-300);
        const double angle = std::acos(std::clamp(cosine, -1.0, 1.0)) * 180 / 3.14159265358979323846;
        q.maxNonOrthogonality = std::max(q.maxNonOrthogonality, angle);
        q.severeNonOrthogonal += angle > 70 ? 1 : 0;
        cosines += std::clamp(cosine, -1.0, 1.0);
    }
    // Skewness, as checkMesh's (meshCheck::faceSkewness): how far the
    // face's centre lies from where the line between its cells' centres
    // crosses it, over the face's reach in that direction (at least a
    // fifth of that line). A boundary face as if a mirror cell lay
    // beyond it (twice its distance, so 0.4).
    auto skewness = [&](size_t f, const V &own, const V &d, double least) {
        const V &s = area[f];
        const V cpf = sub(centre[f], own);
        const V sv = sub(cpf, times(d, dot(s, cpf) / (dot(s, d) + 1e-150)));
        const double magSv = length(sv);
        const V hat = times(sv, 1 / (magSv + 1e-150));
        double reach = least * length(d) + 1e-150;
        for (int p : mesh.faces[f])
            reach = std::max(reach, std::abs(dot(hat, sub(P[size_t(p)], centre[f]))));
        return magSv / reach;
    };
    for (size_t f = 0; f < mesh.faces.size(); ++f) {
        const V &own = cellCentre[size_t(mesh.owner[f])];
        double k;
        if (int(f) < mesh.internalFaces())
            k = skewness(f, own, sub(cellCentre[size_t(mesh.neighbour[f])], own), 0.2);
        else {
            const double magS = length(area[f]);
            const V n = magS > 0 ? times(area[f], 1 / magS) : V{0, 0, 0};
            k = skewness(f, own, times(n, dot(n, sub(centre[f], own))), 0.4);
        }
        q.maxSkewness = std::max(q.maxSkewness, k);
        q.skewFaces += k > 4 ? 1 : 0;
    }
    // Face pyramids (meshCheck::checkFacePyramids): from each side's cell
    // centre, a third of the face's area vector on the height, turned
    // into that cell; wrong below minus machine epsilon in cubic metres.
    const double least = -std::numeric_limits<double>::epsilon() / (toMetres * toMetres * toMetres);
    for (size_t f = 0; f < mesh.faces.size(); ++f) {
        if (dot(area[f], sub(centre[f], cellCentre[size_t(mesh.owner[f])])) / 3 < least)
            q.wrongCells.push_back(mesh.owner[f]);
        if (int(f) < mesh.internalFaces()
            && dot(area[f], sub(cellCentre[size_t(mesh.neighbour[f])], centre[f])) / 3 < least)
            q.wrongCells.push_back(mesh.neighbour[f]);
    }
    q.wrongPyramids = int(q.wrongCells.size());
    // A closed boundary (meshCheck::checkClosedBoundary): its faces' area
    // vectors sum to nothing, against the sum of their magnitudes.
    {
        V sumB{0, 0, 0};
        double magB = 0;
        for (size_t f = size_t(mesh.internalFaces()); f < mesh.faces.size(); ++f) {
            sumB = plus(sumB, area[f]);
            magB += length(area[f]);
        }
        for (int d = 0; d < 3; ++d)
            q.boundaryOpenness = std::max(q.boundaryOpenness, std::abs(sumB[size_t(d)]) / (magB + 1e-300));
    }
    // Aspect ratio (meshCheck::cellClosedness): each cell's faces' areas
    // projected on x, y and z, summed; the largest over the smallest, or
    // their total over a cube's of the same volume (6 v^(2/3)), whichever
    // is larger.
    {
        std::vector<V> projected(size_t(mesh.cells), V{0, 0, 0});
        for (size_t f = 0; f < mesh.faces.size(); ++f) {
            const V m{std::abs(area[f][0]), std::abs(area[f][1]), std::abs(area[f][2])};
            projected[size_t(mesh.owner[f])] = plus(projected[size_t(mesh.owner[f])], m);
            if (int(f) < mesh.internalFaces())
                projected[size_t(mesh.neighbour[f])] = plus(projected[size_t(mesh.neighbour[f])], m);
        }
        for (int c = 0; c < mesh.cells; ++c) {
            const V &m = projected[size_t(c)];
            const double spread = std::max({m[0], m[1], m[2]}) / (std::min({m[0], m[1], m[2]}) + 1e-150);
            const double v = std::max(1e-150, volume[size_t(c)]);
            const double ratio = std::max(spread, (m[0] + m[1] + m[2]) / 6 / std::pow(v, 2.0 / 3.0));
            q.maxAspectRatio = std::max(q.maxAspectRatio, ratio);
            q.highAspectCells += ratio > 1000 ? 1 : 0;
        }
    }
    q.averageNonOrthogonality =
        mesh.internalFaces() > 0 ? std::acos(cosines / mesh.internalFaces()) * 180 / 3.14159265358979323846 : 0;
    for (const gf::core::PolyPatch &p : mesh.patches) {
        double a = 0;
        for (int f = p.start; f < p.start + p.size; ++f)
            a += length(area[size_t(f)]);
        q.patchArea.push_back(a);
    }
    return q;
}

QStringList unsound(const PolyQuality &q)
{
    QStringList out;
    auto cells = [](int n) { return QString("%1 cell%2").arg(n).arg(n == 1 ? "" : "s"); };
    auto faces = [](int n) { return QString("%1 face%2").arg(n).arg(n == 1 ? "" : "s"); };
    if (q.notClosed + q.openEdges > 0)
        out << cells(q.notClosed + q.openEdges) + " not closed (by area or by edge)";
    if (q.boundaryOpenness > 1e-6)
        out << QString("the boundary not closed (its faces' areas sum to %1 of their total)")
                   .arg(q.boundaryOpenness, 0, 'g', 3);
    if (q.noArea > 0)
        out << faces(q.noArea) + " of no area";
    if (q.notPositive > 0)
        out << cells(q.notPositive) + " of no or negative volume";
    if (q.wrongPyramids > 0)
        out << QString("%1 face pyramid%2 of negative volume (a face turned the wrong way, or a cell's centre outside it)")
                   .arg(q.wrongPyramids)
                   .arg(q.wrongPyramids == 1 ? "" : "s");
    if (q.outOfOrder > 0)
        out << faces(q.outOfOrder) + " out of order";
    if (!(q.maxNonOrthogonality < 90))
        out << QString("non-orthogonality %1 degrees, 90 or more").arg(q.maxNonOrthogonality, 0, 'f', 1);
    if (q.skewFaces > 0)
        out << QString("%1 skewed over 4 (%2 at most)").arg(faces(q.skewFaces)).arg(q.maxSkewness, 0, 'f', 2);
    if (q.highAspectCells > 0)
        out << QString("%1 of aspect ratio over 1000 (%2 at most)")
                   .arg(cells(q.highAspectCells))
                   .arg(q.maxAspectRatio, 0, 'g', 4);
    return out;
}

QString soundness(const PolyQuality &q)
{
    return QString("non-orthogonality %1 degrees at most, %2 on average%3; skewness %4 at most; aspect ratio %5 at "
                   "most")
        .arg(q.maxNonOrthogonality, 0, 'f', 1)
        .arg(q.averageNonOrthogonality, 0, 'f', 1)
        .arg(q.severeNonOrthogonal > 0 ? QString(", %1 face%2 over 70 (severe, as OpenFOAM says)")
                                             .arg(q.severeNonOrthogonal)
                                             .arg(q.severeNonOrthogonal == 1 ? "" : "s")
                                       : QString())
        .arg(q.maxSkewness, 0, 'f', 2)
        .arg(q.maxAspectRatio, 0, 'g', 3);
}

} // namespace gf::mesh
