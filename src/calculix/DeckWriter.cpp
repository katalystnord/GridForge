#include "calculix/DeckWriter.h"
#include "calculix/FrequencyResponse.h"
#include "core/SideFaces.h"

#include "calculix/InpWriter.h"
#include "core/ApplicationInfo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstring>
#include <functional>
#include <map>
#include <numeric>
#include <numbers>
#include <set>
#include <vtkBoundingBox.h>

#include <vtkCell.h>
#include <vtkGenericCell.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkStaticCellLocator.h>
#include <vtkTriangle.h>
#include <vtkUnstructuredGrid.h>
#include <vtkCellData.h>
#include <vtkCellType.h>
#include <vtkDataArray.h>
#include <vtkMath.h>
#include <vtkPointData.h>

namespace gf::calculix {

namespace {

struct Fault {
    QString text;
};
[[noreturn]] void fault(const QString &text) { throw Fault{text}; }

const gf::core::NamedSet *find(const gf::core::ResultsSeries &mesh, const QString &name, bool nodes)
{
    for (const gf::core::NamedSet &s : mesh.sets)
        if (s.name == name && s.nodes == nodes)
            return &s;
    return nullptr;
}

// The axis (0, 1, 2) a group's nodes all lie across, as a plane normal to
// it; -1 if they do not.
int planeAxis(const gf::core::ResultsSeries &mesh, const QString &group)
{
    const gf::core::NamedSet *set = find(mesh, group, true);
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    if (!set || set->members.empty())
        return -1;
    double bounds[6];
    grid->GetBounds(bounds);
    const double size = std::hypot(bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]);
    std::array<double, 3> low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
    for (vtkIdType p : set->members) {
        double x[3];
        grid->GetPoint(p, x);
        for (int d = 0; d < 3; ++d) {
            low[d] = std::min(low[d], x[d]);
            high[d] = std::max(high[d], x[d]);
        }
    }
    int axis = -1;
    for (int d = 0; d < 3; ++d)
        if (high[d] - low[d] <= 1e-9 * size) {
            if (axis >= 0)
                return -1;  // flat in two directions: a line or a point
            axis = d;
        }
    return axis;
}

// An element's face on the outside of the mesh: the cell, ccx's face
// number, the face's corners and, for a quadratic element, its middle
// nodes, its area, and each node's share of the area under an even load.
struct OuterFace {
    vtkIdType cell;
    int side;
    std::vector<vtkIdType> corners, middles;
    double area;
    std::vector<std::pair<vtkIdType, double>> shares;
    bool guessed = false;  // on the group by its nodes; the mesh did not say its face
};

// ccx's faces of each solid, in its own node numbering from 1: the
// corners, then the middles, as ccx 2.23's calcnormal.f has them (ifacet,
// ifaceq, ifacew1 and ifacew2). Face k is ccx's Sk and Pk.
struct FaceTable {
    std::vector<int> corners, middles;
};
const std::vector<FaceTable> &facesOf(int cell)
{
    static const std::vector<FaceTable> tet = {
        {{1, 3, 2}, {7, 6, 5}}, {{1, 2, 4}, {5, 9, 8}}, {{2, 3, 4}, {6, 10, 9}}, {{1, 4, 3}, {8, 10, 7}}};
    static const std::vector<FaceTable> hex = {
        {{4, 3, 2, 1}, {11, 10, 9, 12}}, {{5, 6, 7, 8}, {13, 14, 15, 16}}, {{1, 2, 6, 5}, {9, 18, 13, 17}},
        {{2, 3, 7, 6}, {10, 19, 14, 18}}, {{3, 4, 8, 7}, {11, 20, 15, 19}}, {{4, 1, 5, 8}, {12, 17, 16, 20}}};
    static const std::vector<FaceTable> wedge = {{{1, 3, 2}, {9, 8, 7}},
                                                 {{4, 5, 6}, {10, 11, 12}},
                                                 {{1, 2, 5, 4}, {7, 14, 10, 13}},
                                                 {{2, 3, 6, 5}, {8, 15, 11, 14}},
                                                 {{3, 1, 4, 6}, {9, 13, 12, 15}}};
    static const std::vector<FaceTable> none;
    switch (cell) {
    case VTK_TETRA: case VTK_QUADRATIC_TETRA: return tet;
    case VTK_HEXAHEDRON: case VTK_QUADRATIC_HEXAHEDRON: return hex;
    case VTK_WEDGE: case VTK_QUADRATIC_WEDGE: return wedge;
    }
    return none;
}

// One point of a sum over a face or an element: how much of its area or
// volume it stands for, and each node's shape function there.
struct GaussPoint {
    double size = 0;
    std::array<double, 3> normal{};  // a face's, square to it there
    std::vector<std::pair<vtkIdType, double>> shape;
};

// An element's Gauss points: ccx's own 1 and 4 of a 4 and a 10-node
// tetrahedron; 3 along each side of the others, enough for their volume.
std::vector<GaussPoint> pointsOf(vtkUnstructuredGrid *grid, vtkIdType c)
{
    std::vector<std::array<double, 4>> at;  // where, and the weight
    const double g[3] = {0.5 - std::sqrt(0.15), 0.5, 0.5 + std::sqrt(0.15)}, w[3] = {5.0 / 18, 8.0 / 18, 5.0 / 18};
    switch (grid->GetCellType(c)) {
    case VTK_TETRA:
        at = {{0.25, 0.25, 0.25, 1.0 / 6}};
        break;
    case VTK_QUADRATIC_TETRA: {
        const double near = 0.585410196624969, far = 0.138196601125011;
        for (int k = 0; k < 4; ++k)
            at.push_back({k == 1 ? near : far, k == 2 ? near : far, k == 3 ? near : far, 1.0 / 24});
        break;
    }
    case VTK_WEDGE:
    case VTK_QUADRATIC_WEDGE:
        for (const auto &[r, t] : {std::pair{1.0 / 6, 1.0 / 6}, std::pair{2.0 / 3, 1.0 / 6}, std::pair{1.0 / 6, 2.0 / 3}})
            for (int k = 0; k < 3; ++k)
                at.push_back({r, t, g[k], w[k] / 6});
        break;
    case VTK_HEXAHEDRON:
    case VTK_QUADRATIC_HEXAHEDRON:
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                for (int k = 0; k < 3; ++k)
                    at.push_back({g[i], g[j], g[k], w[i] * w[j] * w[k]});
        break;
    default:
        return {};
    }
    vtkCell *cell = grid->GetCell(c);
    const int n = int(cell->GetNumberOfPoints());
    std::vector<GaussPoint> out;
    for (const std::array<double, 4> &a : at) {
        std::vector<double> N(size_t(n), 0), d(size_t(3 * n), 0);
        cell->InterpolateFunctions(a.data(), N.data());
        cell->InterpolateDerivs(a.data(), d.data());
        double j[3][3] = {};
        GaussPoint p;
        for (int k = 0; k < n; ++k) {
            double x[3];
            cell->GetPoints()->GetPoint(k, x);
            for (int r = 0; r < 3; ++r)
                for (int m = 0; m < 3; ++m)
                    j[r][m] += d[size_t(n * r + k)] * x[m];
            p.shape.push_back({cell->GetPointId(k), N[size_t(k)]});
        }
        p.size = a[3]
                 * std::abs(j[0][0] * (j[1][1] * j[2][2] - j[1][2] * j[2][1])
                            - j[0][1] * (j[1][0] * j[2][2] - j[1][2] * j[2][0])
                            + j[0][2] * (j[1][0] * j[2][1] - j[1][1] * j[2][0]));
        out.push_back(p);
    }
    return out;
}

// For each point of the mesh, the same node in a grid of the results; -1 where it has none.
std::vector<vtkIdType> pointsIn(vtkUnstructuredGrid *mesh, vtkUnstructuredGrid *at)
{
    vtkDataArray *ids = mesh->GetPointData()->GetArray("node id"), *named = at->GetPointData()->GetArray("node id");
    std::map<long long, vtkIdType> of;
    for (vtkIdType p = 0; p < at->GetNumberOfPoints(); ++p)
        of[named ? static_cast<long long>(named->GetTuple1(p)) : p + 1] = p;
    std::vector<vtkIdType> to(size_t(mesh->GetNumberOfPoints()), -1);
    for (vtkIdType p = 0; p < mesh->GetNumberOfPoints(); ++p)
        if (const auto it = of.find(ids ? static_cast<long long>(ids->GetTuple1(p)) : p + 1); it != of.end())
            to[size_t(p)] = it->second;
    return to;
}

// The cells a heat source is in: its group's, or every one.
std::vector<vtkIdType> cellsOf(const gf::core::ResultsSeries &mesh, const QString &group)
{
    if (const gf::core::NamedSet *cells = group.isEmpty() ? nullptr : find(mesh, group, false))
        return cells->members;
    std::vector<vtkIdType> all;
    if (group.isEmpty())
        for (vtkIdType c = 0; c < mesh.points.front().grid->GetNumberOfCells(); ++c)
            all.push_back(c);
    return all;
}

double volumeOf(const gf::core::ResultsSeries &mesh, const QString &group)
{
    double volume = 0;
    for (vtkIdType c : cellsOf(mesh, group))
        for (const GaussPoint &p : pointsOf(mesh.points.front().grid, c))
            volume += p.size;
    return volume;
}

// A face's Gauss points on its own shape, curved where its middles are off
// the line: 1 on a 3-node triangle and 3 on a 6-node one, as ccx has them;
// 3 x 3 on a quadrilateral of 4 or 8 (corners, then the middles of sides
// 1-2, 2-3, ...).
// `fine`: enough points on a triangle for a load that grows across it.
std::vector<GaussPoint> pointsOf(vtkUnstructuredGrid *grid, const OuterFace &face, bool fine = false)
{
    std::vector<vtkIdType> nodes = face.corners;
    nodes.insert(nodes.end(), face.middles.begin(), face.middles.end());
    std::vector<std::array<double, 3>> x(nodes.size());
    for (size_t k = 0; k < nodes.size(); ++k)
        grid->GetPoint(nodes[k], x[k].data());
    std::vector<GaussPoint> out;
    auto add = [&](const std::vector<double> &N, const std::vector<double> &dXi, const std::vector<double> &dEta,
                   double w1, double w2) {
        double u[3] = {0, 0, 0}, v[3] = {0, 0, 0};
        for (size_t k = 0; k < nodes.size(); ++k)
            for (int d = 0; d < 3; ++d) {
                u[d] += dXi[k] * x[k][d];
                v[d] += dEta[k] * x[k][d];
            }
        GaussPoint p;
        // In this order: the committed decks hold it to the last digit.
        p.size = std::sqrt(std::pow(u[1] * v[2] - u[2] * v[1], 2) + std::pow(u[2] * v[0] - u[0] * v[2], 2)
                           + std::pow(u[0] * v[1] - u[1] * v[0], 2))
                 * w1 * w2;
        vtkMath::Cross(u, v, p.normal.data());
        vtkMath::Normalize(p.normal.data());
        for (size_t k = 0; k < nodes.size(); ++k)
            p.shape.push_back({nodes[k], N[k]});
        out.push_back(p);
    };
    if (fine && (nodes.size() == 3 || nodes.size() == 6)) {
        // Six points, exact to the fourth degree (Dunavant 1985).
        for (const auto &[a, w] : {std::pair{0.445948490915965, 0.223381589678011}, std::pair{0.091576213509771, 0.109951743655322}})
            for (const auto &[r, t] : {std::pair{a, a}, std::pair{1 - 2 * a, a}, std::pair{a, 1 - 2 * a}}) {
                const double o = 1 - r - t;
                if (nodes.size() == 3)
                    add({o, r, t}, {-1, 1, 0}, {-1, 0, 1}, w / 2, 1);
                else
                    add({o * (2 * o - 1), r * (2 * r - 1), t * (2 * t - 1), 4 * o * r, 4 * r * t, 4 * t * o},
                        {1 - 4 * o, 4 * r - 1, 0, 4 * (o - r), 4 * t, -4 * t},
                        {1 - 4 * o, 0, 4 * t - 1, -4 * r, 4 * r, 4 * (o - t)}, w / 2, 1);
            }
        return out;
    }
    if (nodes.size() == 3) {
        add({1.0 / 3, 1.0 / 3, 1.0 / 3}, {-1, 1, 0}, {-1, 0, 1}, 0.5, 1);
        return out;
    }
    if (nodes.size() == 6) {
        static const double at[3][2] = {{1.0 / 6, 1.0 / 6}, {2.0 / 3, 1.0 / 6}, {1.0 / 6, 2.0 / 3}};
        for (const auto &[r, t] : at) {
            const double o = 1 - r - t;
            add({o * (2 * o - 1), r * (2 * r - 1), t * (2 * t - 1), 4 * o * r, 4 * r * t, 4 * t * o},
                {1 - 4 * o, 4 * r - 1, 0, 4 * (o - r), 4 * t, -4 * t},
                {1 - 4 * o, 0, 4 * t - 1, -4 * r, 4 * r, 4 * (o - t)}, 1.0 / 6, 1);
        }
        return out;
    }
    const bool eight = nodes.size() == 8;
    static const double a[8] = {-1, 1, 1, -1, 0, 1, 0, -1}, b[8] = {-1, -1, 1, 1, -1, 0, 1, 0};
    static const double g[3] = {-std::sqrt(0.6), 0, std::sqrt(0.6)}, w[3] = {5.0 / 9, 8.0 / 9, 5.0 / 9};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            const double xi = g[i], eta = g[j];
            std::vector<double> N(nodes.size()), dXi(nodes.size()), dEta(nodes.size());
            for (size_t k = 0; k < nodes.size(); ++k) {
                const double p = a[k], q = b[k];
                if (!eight) {
                    N[k] = (1 + xi * p) * (1 + eta * q) / 4;
                    dXi[k] = p * (1 + eta * q) / 4;
                    dEta[k] = q * (1 + xi * p) / 4;
                } else if (k < 4) {
                    N[k] = (1 + xi * p) * (1 + eta * q) * (xi * p + eta * q - 1) / 4;
                    dXi[k] = p * (1 + eta * q) * (2 * xi * p + eta * q) / 4;
                    dEta[k] = q * (1 + xi * p) * (xi * p + 2 * eta * q) / 4;
                } else if (p == 0) {
                    N[k] = (1 - xi * xi) * (1 + eta * q) / 2;
                    dXi[k] = -xi * (1 + eta * q);
                    dEta[k] = q * (1 - xi * xi) / 2;
                } else {
                    N[k] = (1 + xi * p) * (1 - eta * eta) / 2;
                    dXi[k] = p * (1 - eta * eta) / 2;
                    dEta[k] = -eta * (1 + xi * p);
                }
            }
            add(N, dXi, dEta, w[i], w[j]);
        }
    return out;
}

// A quadrilateral face's area and each node's share of it under an even
// load. On a flat rectangle: a quarter at each corner of a 4-node face;
// -1/12 at each corner and 1/3 at each middle of an 8-node one.
void quadShares(vtkUnstructuredGrid *grid, OuterFace &face)
{
    face.area = 0;
    for (const GaussPoint &p : pointsOf(grid, face)) {
        face.area += p.size;
        face.shares.resize(p.shape.size());
        for (size_t k = 0; k < p.shape.size(); ++k)
            face.shares[k] = {p.shape[k].first, face.shares[k].second + p.shape[k].second * p.size};
    }
}

// Each node's force where faces are turned by a moment about their middle: a load on them that grows
// with the distance from the axis, a x (r - c), as the stress in a round
// shaft and across a bent section does. In all it is the moment and no force.
using Vec = std::array<double, 3>;
Vec cross(const Vec &a, const Vec &b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
std::map<vtkIdType, Vec> turned(vtkUnstructuredGrid *grid, const std::vector<OuterFace> &faces, const Vec &moment)
{
    struct At {
        Vec x{};
        GaussPoint p;
    };
    std::vector<At> points;
    double area = 0;
    Vec c{};
    for (const OuterFace &f : faces)
        for (GaussPoint &p : pointsOf(grid, f, true)) {
            At a;
            for (const auto &[node, share] : p.shape) {
                double x[3];
                grid->GetPoint(node, x);
                for (size_t d = 0; d < 3; ++d)
                    a.x[d] += share * x[d];
            }
            for (size_t d = 0; d < 3; ++d)
                c[d] += p.size * a.x[d];
            area += p.size;
            a.p = std::move(p);
            points.push_back(std::move(a));
        }
    for (double &d : c)
        d /= area;
    double j[3][3] = {};  // of the area about c, by which `a` gives the moment
    for (At &a : points) {
        double r2 = 0;
        for (size_t d = 0; d < 3; ++d) {
            a.x[d] -= c[d];
            r2 += a.x[d] * a.x[d];
        }
        for (size_t d = 0; d < 3; ++d)
            for (size_t e = 0; e < 3; ++e)
                j[d][e] += a.p.size * ((d == e ? r2 : 0) - a.x[d] * a.x[e]);
    }
    double inverse[3][3];
    vtkMath::Invert3x3(j, inverse);
    Vec a{};
    for (size_t d = 0; d < 3; ++d)
        for (size_t e = 0; e < 3; ++e)
            a[d] += inverse[d][e] * moment[e];
    std::map<vtkIdType, Vec> out;
    for (const At &p : points) {
        const Vec t = cross(a, p.x);
        for (const auto &[node, share] : p.p.shape)
            for (size_t d = 0; d < 3; ++d)
                out[node][d] += share * p.p.size * t[d];
    }
    return out;
}

// The sides a group's faces are, on the outside of the mesh. Where the
// mesh says which face each outside side is on (core/SideFaces), the
// sides on the group's faces; otherwise every outside side whose corners
// all lie in the group's nodes, which also takes a side with its corners
// on the group's edges (an end cap's at the rim of a curved face), and
// *byNodes is set so that the deck says so.
std::vector<OuterFace> outerFaces(const gf::core::ResultsSeries &mesh, const gf::core::Setup &setup,
                                  const std::map<gf::core::SideKey, int> &sides, const QString &group,
                                  bool *byNodes)
{
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const gf::core::NamedSet *set = find(mesh, group, true);
    std::vector<bool> on(grid->GetNumberOfPoints(), false);
    for (vtkIdType p : set ? set->members : std::vector<vtkIdType>{})
        on[p] = true;
    const gf::core::Group *g = setup.group(group);
    // On the group: by the side's face where the mesh says it (and the
    // group is one of the set-up's), else by its nodes, said as guessed.
    auto onGroup = [&](const std::vector<vtkIdType> &corners, bool *guessed) {
        const auto at = g ? sides.find(gf::core::sideKey(corners)) : sides.end();
        *guessed = at == sides.end();
        if (*guessed)
            return std::all_of(corners.begin(), corners.end(), [&](vtkIdType p) { return on[p]; });
        return std::count(g->faces.begin(), g->faces.end(), at->second) > 0;
    };
    // Faces used once are outside.
    std::map<std::vector<vtkIdType>, int> uses;
    std::vector<std::pair<std::vector<vtkIdType>, OuterFace>> candidates;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        vtkIdType n;
        const vtkIdType *pts;
        grid->GetCellPoints(c, n, pts);
        const std::vector<int> *order = ccxOrder(grid->GetCellType(c));
        if (!order)
            continue;
        const std::vector<FaceTable> &faces = facesOf(grid->GetCellType(c));
        const bool quadratic = n == 10 || n == 15 || n == 20;
        for (size_t f = 0; f < faces.size(); ++f) {
            std::vector<vtkIdType> corners;
            for (int k : faces[f].corners)
                corners.push_back(pts[(*order)[size_t(k - 1)]]);
            std::vector<vtkIdType> key = corners;
            std::sort(key.begin(), key.end());
            ++uses[key];
            bool guessed = false;
            if (!onGroup(corners, &guessed))
                continue;
            OuterFace face{c, int(f) + 1, corners, {}, 0, {}, guessed};
            if (quadratic)
                for (int k : faces[f].middles)
                    face.middles.push_back(pts[(*order)[size_t(k - 1)]]);
            if (corners.size() == 4) {
                quadShares(grid, face);
            } else {
                double p0[3], p1[3], p2[3];
                grid->GetPoint(corners[0], p0);
                grid->GetPoint(corners[1], p1);
                grid->GetPoint(corners[2], p2);
                const double u[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]},
                             v[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
                face.area = 0.5 * std::sqrt(std::pow(u[1] * v[2] - u[2] * v[1], 2)
                                            + std::pow(u[2] * v[0] - u[0] * v[2], 2)
                                            + std::pow(u[0] * v[1] - u[1] * v[0], 2));
                // A third to each corner of a linear triangle, a third to
                // each middle of a quadratic one (its corners take none).
                for (vtkIdType p : face.middles.empty() ? face.corners : face.middles)
                    face.shares.push_back({p, face.area / 3});
            }
            candidates.push_back({key, face});
        }
    }
    std::vector<OuterFace> out;
    for (const auto &[key, f] : candidates)
        if (uses[key] == 1) {
            out.push_back(f);
            *byNodes = *byNodes || f.guessed;
        }
    return out;
}

QString boundary(const gf::core::ResultsSeries &mesh, const QString &group, bool fixed, bool symmetry,
                 const gf::core::Movement &move, const QString &where)
{
    const QString set = inpName(group);
    if (fixed)
        return set + ", 1, 3, 0\n";
    if (symmetry) {
        const int axis = planeAxis(mesh, group);
        if (axis < 0)
            fault(QString("%1: group \"%2\" is not a plane normal to x, y or z; symmetry needs one in version 1")
                      .arg(where, group));
        return QString("%1, %2, %2, 0\n").arg(set).arg(axis + 1);
    }
    QString out;
    const std::optional<double> by[3] = {move.x, move.y, move.z};
    for (int d = 0; d < 3; ++d)
        if (by[d])
            out += QString("%1, %2, %2, %3\n").arg(set).arg(d + 1).arg(inpNumber(*by[d]));
    return out;
}

// Each bolt's node for its length, and the two sides of its cut tied to it.
QString boltCards(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const std::vector<Bolt> &bolts)
{
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    vtkDataArray *ids = grid->GetPointData()->GetArray("node id");
    auto id = [&](vtkIdType p) { return ids ? static_cast<long long>(ids->GetTuple1(p)) : p + 1; };
    // A node of the cut is tied by its equations: nothing else may hold it.
    std::map<vtkIdType, const Bolt *> cut;
    for (const Bolt &b : bolts)
        for (const auto &[one, other] : b.nodes)
            cut[one] = cut[other] = &b;
    // Save a plane of symmetry the shank is cut at, from the start: it holds
    // both nodes of a pair alike across the bolt, and no equation is needed there.
    std::set<std::pair<vtkIdType, int>> held;
    auto free = [&](const QString &group, const QString &what, const gf::core::Support *support) {
        const gf::core::NamedSet *set = find(mesh, group, true);
        for (vtkIdType p : set ? set->members : std::vector<vtkIdType>{}) {
            const auto at = cut.find(p);
            if (at == cut.end())
                continue;
            const std::optional<double> by[3] = {support ? support->displacement.x : 0, support ? support->displacement.y : 0,
                                                 support ? support->displacement.z : 0};
            const int plane = support && support->symmetry ? planeAxis(mesh, group) : -1;
            for (int d = 0; d < 3; ++d) {
                if (support && !support->fixed && (support->symmetry ? d != plane : !by[d]))
                    continue;
                if (!support || std::abs(at->second->along[size_t(d)]) > 1e-9)
                    fault(QString("%1 \"%2\" is on the shank of the bolt \"%3\", halfway along it, where it is tightened: leave the "
                                  "shank free there")
                              .arg(what, group, at->second->name));
                held.insert({p, d});
            }
        }
    };
    for (const gf::core::Support &s : setup.supports)
        free(s.group, "the support", s.elastic ? nullptr : &s);
    for (const gf::core::AnalysisStep &step : setup.steps) {
        for (const gf::core::Support &s : step.supports)
            free(s.group, "the support", nullptr);
        for (const gf::core::Load &l : step.loads)
            if (l.kind == gf::core::Load::Kind::Displacement)
                free(l.group, "the displacement", nullptr);
    }
    for (const gf::core::Contact &c : setup.contacts)
        free(c.dependent, "the contact's side", nullptr);
    QString nodes, ties;
    for (const Bolt &b : bolts) {
        nodes += QString("%1, %2, %3, %4\n").arg(b.length).arg(inpNumber(b.at[0]), inpNumber(b.at[1]), inpNumber(b.at[2]));
        ties += QString("** bolt %1: cut across at (%2, %3, %4); node %5's first direction is the length it is drawn in\n")
                    .arg(b.name, inpNumber(b.at[0]), inpNumber(b.at[1]), inpNumber(b.at[2])).arg(b.length);
        for (const auto &[one, other] : b.nodes)
            for (int d = 0; d < 3; ++d) {
                if (held.count({one, d}))
                    continue;
                const bool along = std::abs(b.along[size_t(d)]) > 1e-9;
                ties += QString("*EQUATION\n%1\n%2, %4, 1, %3, %4, -1").arg(along ? 3 : 2).arg(id(other)).arg(id(one)).arg(d + 1);
                ties += along ? QString(", %1, 1, %2\n").arg(b.length).arg(inpNumber(b.along[size_t(d)])) : QString("\n");
            }
    }
    return "*NODE, NSET=GFBOLTS\n" + nodes + ties;
}

// 1 where a face's normal there points out of the part, else -1.
double outwards(vtkUnstructuredGrid *grid, const OuterFace &face, const GaussPoint &p)
{
    double out[3] = {};  // from the element's middle to the face's
    for (vtkIdType c : face.corners)
        for (int d = 0; d < 3; ++d)
            out[d] += grid->GetPoint(c)[d] / double(face.corners.size());
    vtkCell *cell = grid->GetCell(face.cell);
    for (int k = 0; k < cell->GetNumberOfPoints(); ++k)
        for (int d = 0; d < 3; ++d)
            out[d] -= cell->GetPoints()->GetPoint(k)[d] / double(cell->GetNumberOfPoints());
    return vtkMath::Dot(out, p.normal.data()) < 0 ? -1 : 1;
}

// Two ways along a face there, square to its normal and to each other.
std::array<std::array<double, 3>, 2> alongFace(const std::array<double, 3> &normal)
{
    int least = 0;
    for (int d = 1; d < 3; ++d)
        if (std::abs(normal[size_t(d)]) < std::abs(normal[size_t(least)]))
            least = d;
    double axis[3] = {};
    axis[least] = 1;
    std::array<std::array<double, 3>, 2> out;
    vtkMath::Cross(normal.data(), axis, out[0].data());
    vtkMath::Normalize(out[0].data());
    vtkMath::Cross(normal.data(), out[0].data(), out[1].data());
    return out;
}

// A spring's node moves in its first direction only, and where there is heat it
// stays as warm as the part was: ccx solves for a temperature at every node.
QString springsHeld(const gf::core::Setup &setup)
{
    QString held = "GFSPRINGS, 2, 3\n";
    if (!setup.steps.empty() && gf::core::isHeat(setup.steps.front()))
        held += QString("GFSPRINGS, 11, 11, %1\n").arg(inpNumber(setup.steps.front().startTemperature));
    return held;
}

// The elastic supports: a spring at each point the faces' loads are summed at. A
// node of its own stands for how far the face has moved across itself there, times
// the root of the stiffness that point answers for, so one spring of stiffness 1
// serves them all. Springs at the faces' own nodes would need negative ones at
// the corners of some faces. Empty: there are none.
QString springCards(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const std::vector<Bolt> &bolts,
                    const std::map<gf::core::SideKey, int> &sides, bool *byNodes)
{
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    vtkDataArray *ids = grid->GetPointData()->GetArray("node id");
    vtkDataArray *elementIds = grid->GetCellData()->GetArray("element id");
    auto id = [&](vtkIdType p) { return ids ? static_cast<long long>(ids->GetTuple1(p)) : p + 1; };
    long long node = 0, element = 0;
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p)
        node = std::max(node, id(p));
    for (const Bolt &b : bolts)
        node = std::max(node, static_cast<long long>(b.length));
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
        element = std::max(element, elementIds ? static_cast<long long>(elementIds->GetTuple1(c)) : c + 1);
    QString said, nodes, springs[2], ties;  // the springs that pull too, and those that only push
    for (const gf::core::Support &s : setup.supports) {
        if (!s.elastic)
            continue;
        said += QString("** %1 rests on springs, %2 of pressure for each length it moves across itself%3\n")
                    .arg(s.group, inpNumber(*s.elastic),
                         s.pushesOnly         ? QString("; they only push")
                         : s.elasticAlong > 0 ? QString(", %1 of shear for each it slides").arg(inpNumber(s.elasticAlong))
                                              : QString());
        for (const OuterFace &face : outerFaces(mesh, setup, sides, s.group, byNodes))
            for (const GaussPoint &p : pointsOf(grid, face)) {
                double at[3] = {};
                for (const auto &[n, share] : p.shape)
                    for (int d = 0; d < 3; ++d)
                        at[d] += share * grid->GetPoint(n)[d];
                // One spring one way, and its node.
                auto spring = [&](double root, const std::array<double, 3> &way) {
                    QStringList terms{QString("%1, 1, -1").arg(++node)};
                    for (const auto &[n, share] : p.shape) {
                        for (int d = 0; d < 3; ++d)
                            if (std::abs(share * way[size_t(d)]) > 1e-12)
                                terms << QString("%1, %2, %3").arg(id(n)).arg(d + 1).arg(inpNumber(root * share * way[size_t(d)]));
                    }
                    nodes += QString("%1, %2, %3, %4\n").arg(node).arg(inpNumber(at[0]), inpNumber(at[1]), inpNumber(at[2]));
                    springs[s.pushesOnly] += QString("%1, %2\n").arg(++element).arg(node);
                    ties += QString("*EQUATION\n%1\n").arg(terms.size());
                    for (qsizetype k = 0; k < terms.size(); k += 4)
                        ties += terms.mid(k, 4).join(", ") + "\n";
                };
                spring(outwards(grid, face, p) * std::sqrt(*s.elastic * p.size), p.normal);  // positive: pushed upon
                if (s.elasticAlong > 0)
                    for (const auto &way : alongFace(p.normal))
                        spring(std::sqrt(s.elasticAlong * p.size), way);
            }
    }
    if (said.isEmpty())
        return {};
    // The point: ccx takes a stiffness without one for a direction.
    QString text = said + "*NODE, NSET=GFSPRINGS\n" + nodes;
    if (!springs[0].isEmpty())
        text += "*ELEMENT, TYPE=SPRING1, ELSET=GFSPRING\n" + springs[0] + "*SPRING, ELSET=GFSPRING\n1\n1.\n";
    if (!springs[1].isEmpty())
        text += "*ELEMENT, TYPE=SPRING1, ELSET=GFPUSH\n" + springs[1]
                + "*SPRING, ELSET=GFPUSH, NONLINEAR\n1\n0.,-1.e9\n0.,0.\n1.e9,1.e9\n";
    return text + ties
           + (gf::core::shrinks(setup) ? QString("*INITIAL CONDITIONS, TYPE=TEMPERATURE\nGFSPRINGS, 0\n")
              : setup.steps.empty() || !gf::core::isHeat(setup.steps.front())
                  ? QString()
                  : QString("*INITIAL CONDITIONS, TYPE=TEMPERATURE\nGFSPRINGS, %1\n").arg(inpNumber(setup.steps.front().startTemperature)));
}

// Nodes, and a way each is held in.
using Held = std::set<std::pair<vtkIdType, std::array<double, 3>>>;

// Which way a part can still move, held at these nodes in these directions;
// empty when it cannot. ccx solves such a part all the same, with no
// word: 1000 N on a box that nothing held moved it 3.4e11 mm, "solved"
// (review 2026-12-26). Each held direction stops a motion of the whole, six
// numbers (three along, three about the middle); what none of them stops is
// free. Of each piece of the mesh by itself.
QString freeToMove(vtkUnstructuredGrid *grid, const Held &held)
{
    std::vector<vtkIdType> piece(size_t(grid->GetNumberOfPoints()));
    std::iota(piece.begin(), piece.end(), 0);
    auto root = [&](vtkIdType p) {
        while (piece[size_t(p)] != p)
            p = piece[size_t(p)] = piece[size_t(piece[size_t(p)])];
        return p;
    };
    std::set<vtkIdType> used;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        for (vtkIdType k = 1; k < n; ++k)
            piece[size_t(root(p[k]))] = root(p[0]);
        if (n > 0)
            used.insert(p[0]);
    }
    std::map<vtkIdType, vtkBoundingBox> boxes;
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p)
        boxes[root(p)].AddPoint(grid->GetPoint(p));
    std::map<vtkIdType, std::array<std::array<double, 6>, 6>> stops;
    for (vtkIdType p : used)
        stops[root(p)];  // zeros: a piece nothing holds
    for (const auto &[p, way] : held) {
        const vtkIdType of = root(p);
        const vtkBoundingBox &box = boxes[of];
        double middle[3], x[3];
        box.GetCenter(middle);
        grid->GetPoint(p, x);
        const double size = std::max(box.GetDiagonalLength(), 1e-300);
        for (int k = 0; k < 3; ++k)
            x[k] = (x[k] - middle[k]) / size;
        // The motion at x of a turn w about the middle is w cross x; along
        // the way held, that is w by x cross it.
        const Vec turn = cross({x[0], x[1], x[2]}, way);
        const std::array<double, 6> row{way[0], way[1], way[2], turn[0], turn[1], turn[2]};
        for (size_t i = 0; i < 6; ++i)
            for (size_t j = 0; j < 6; ++j)
                stops[of][i][j] += row[i] * row[j];
    }
    for (auto &[of, m] : stops) {
        double *a[6], v[6][6], *vectors[6], values[6];
        for (size_t i = 0; i < 6; ++i)
            a[i] = m[i].data(), vectors[i] = v[i];
        vtkMath::JacobiN(a, 6, values, vectors);  // the largest first
        std::array<double, 6> loose{};  // how much of each motion is free
        bool any = false;
        for (int k = 0; k < 6; ++k)
            if (!(values[k] > 1e-13 * values[0])) {
                any = true;
                for (size_t i = 0; i < 6; ++i)
                    loose[i] += v[i][k] * v[i][k];
            }
        if (!any)
            continue;
        if (!(values[0] > 0))
            return "nothing holds it";
        static const char *motions[6] = {"move along x", "move along y", "move along z",
                                         "turn about x", "turn about y", "turn about z"};
        QStringList named;
        for (size_t i = 0; i < 6; ++i)
            if (loose[i] > 0.1)
                named << motions[i];
        return "it can still " + (named.isEmpty() ? QString("move") : named.join(", "));
    }
    return {};
}

// ccx's order (elastics.f): the moduli along 1, 2 and 3, the ratios 12, 13 and 23, the
// shear moduli 12 and 13, eight to a line, and 23 on the next.
QString elasticByDirection(const gf::core::NineValues &v)
{
    QStringList first;
    for (double x : {v.ex, v.ey, v.ez, v.nxy, v.nxz, v.nyz, v.gxy, v.gxz})
        first << inpNumber(x);
    return "*ELASTIC, TYPE=ENGINEERING CONSTANTS\n" + first.join(", ") + "\n" + inpNumber(v.gyz) + "\n";
}

// Whether a part's mass is known: by its material's density, or by a file's, whose elements without
// one are asked of the material in mappedSections.
bool weighed(const gf::core::Setup &setup, const QString &group, const gf::core::Material &m)
{
    const auto from = setup.mapped.find(group);
    return m.values.count("Density") || (from != setup.mapped.end() && !from->second.density.isEmpty());
}

// A part whose values a file gives place by place (study spec 4.3). Its directions by
// *DISTRIBUTION, one to an element. Its density in groups 1 % wide, a material to each, as
// Bonemat does: on a published beam 1 % and 5 % groups gave stresses 0.4 % and 1.3 % off
// the one solved with a stiffness of each element's own.
QString mappedSections(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const QString &group, const gf::core::Material &m,
                       const gf::core::Mapped &from, const QString &wholeName, int number)
{
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    vtkDataArray *ids = grid->GetCellData()->GetArray("element id"), *mappedX = grid->GetCellData()->GetArray(gf::core::kMappedX),
                 *mappedY = grid->GetCellData()->GetArray(gf::core::kMappedY), *density = grid->GetCellData()->GetArray(gf::core::kMappedDensity);
    const std::vector<vtkIdType> cells = cellsOf(mesh, group);
    auto id = [&](vtkIdType c) { return QString::number(ids ? static_cast<long long>(ids->GetTuple1(c)) : c + 1); };
    const bool ways = gf::core::byDirection(m), turned = !from.x.isEmpty() || !from.y.isEmpty();
    QString out = QString("** %1 takes values place by place from %2\n").arg(gf::core::oneLine(group), gf::core::oneLine(from.file));
    QString oriented;
    const gf::core::Orientation own = setup.orientationOf(group);
    if (ways && (turned || own.center)) {
        QString lines = "0, 1, 0, 0, 0, 1, 0\n";
        for (vtkIdType c : cells) {
            std::array<double, 3> x{NAN, NAN, NAN}, y = x;
            if (turned && mappedX && mappedY) {
                mappedX->GetTuple(c, x.data()), mappedY->GetTuple(c, y.data());
            } else if (!turned) {
                double b[6];
                grid->GetCellBounds(c, b);
                if (const auto axes = gf::core::orientationAxes(own, {0.5 * (b[0] + b[1]), 0.5 * (b[2] + b[3]), 0.5 * (b[4] + b[5])}))
                    x = (*axes)[0], y = (*axes)[1];
            }
            if (!std::isfinite(x[0] + x[1] + x[2] + y[0] + y[1] + y[2]))
                fault(QString("mapped.%1: element %2 of the job's mesh has no directions").arg(group, id(c)));
            lines += id(c);
            for (double v : {x[0], x[1], x[2], y[0], y[1], y[2]})
                lines += ", " + inpNumber(v);
            lines += "\n";
        }
        out += QString("*DISTRIBUTION, NAME=WAYS%1, LOCATION=ELEMENT\n%2*ORIENTATION, NAME=LIES%1, SYSTEM=RECTANGULAR\nWAYS%1\n").arg(number).arg(lines);
        oriented = QString(", ORIENTATION=LIES%1").arg(number);
    } else if (ways) {
        const auto axes = gf::core::orientationAxes(own, {});
        QStringList numbers;
        for (size_t a : {size_t(0), size_t(1)})
            for (double v : (*axes)[a])
                numbers << inpNumber(v);
        out += QString("*ORIENTATION, NAME=LIES%1, SYSTEM=RECTANGULAR\n%2\n").arg(number).arg(numbers.join(", "));
        oriented = QString(", ORIENTATION=LIES%1").arg(number);
    }
    if (from.density.isEmpty())
        return out + QString("*SOLID SECTION, ELSET=%1, MATERIAL=%2%3\n").arg(inpName(group), wholeName, oriented);

    if (!m.plastic.isEmpty() || !m.hyperfoam.empty() || m.strike)
        fault(QString("mapped.%1: a density place by place with %2, which is not linear, is not checked yet").arg(group, m.name));
    const auto usual = m.values.find("Density");
    constexpr double kWidth = 0.01;
    std::map<int, std::vector<vtkIdType>> groups;
    size_t without = 0;
    for (vtkIdType c : cells) {
        double rho = density ? density->GetTuple1(c) : NAN;
        if (!std::isfinite(rho) && usual != m.values.end())
            rho = usual->second, ++without;
        if (!(rho > 0) || !std::isfinite(rho))
            fault(QString("mapped.%1: %2 has no density for element %3, and %4 has no Density of its own to take there").arg(group, from.file, id(c), m.name));
        groups[int(std::lround(std::log(rho) / kWidth))].push_back(c);
    }
    const auto at = [&](int k) { return std::exp(kWidth * k); };
    out += QString("** its density %1 to %2, in %3 groups 1 % wide%4\n")
               .arg(inpNumber(at(groups.begin()->first)), inpNumber(at(groups.rbegin()->first))).arg(groups.size())
               .arg(m.byDensity.empty() ? QString("; the stiffness is the same throughout") : QString("; the stiffness by the material's tables against density"));
    if (without)
        out += QString("** %1 elements without one there take the material's own\n").arg(without);
    int k = 0;
    for (const auto &[bin, members] : groups) {
        const double rho = at(bin);
        const QString name = QString("MAPPED%1_%2").arg(number).arg(++k);
        out += QString("*ELSET, ELSET=%1\n").arg(name);
        for (size_t e = 0; e < members.size(); ++e)
            out += id(members[e]) + (e + 1 == members.size() || e % 10 == 9 ? "\n" : ", ");
        out += QString("*MATERIAL, NAME=%1\n").arg(name);
        gf::core::Material here = m;
        for (const auto &[key, table] : m.byDensity)
            here.values[key] = gf::core::valueAtDensity(m, key, rho);
        if (ways) {
            QString why;
            const auto nine = gf::core::nineValues(here, &why);
            if (!nine)
                fault(QString("material %1, at a density of %2: %3").arg(m.name, QString::number(rho), why));
            out += elasticByDirection(*nine);
        } else {
            out += QString("*ELASTIC\n%1, %2\n").arg(inpNumber(here.values.at("YoungsModulus")), inpNumber(here.values.at("PoissonRatio")));
        }
        out += QString("*DENSITY\n%1\n*SOLID SECTION, ELSET=%2, MATERIAL=%2%3\n").arg(inpNumber(rho), name, oriented);
    }
    return out;
}

QString write(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const QString &meshFile,
              const std::vector<Bolt> &bolts)
{
    // Said of a group whose solids take their material by another's name, they would do nothing.
    auto needsMaterial = [&](const char *what, const QString &group) {
        if (setup.assign.count(group))
            return;
        const QStringList by = gf::core::materialGroupsOf(setup, group);
        fault(QString("%1.%2: no material is given to %2 itself%3").arg(what, group, by.isEmpty() ? QString() : QString("; its solids take theirs by %1, so say it of that").arg(by.join(" and "))));
    };
    for (const auto &[group, from] : setup.mapped)
        needsMaterial("mapped", group);
    for (const auto &[group, turned] : setup.orientations)
        needsMaterial("orientations", group);
    if (mesh.points.empty() || !mesh.points.front().grid)
        fault("no mesh");
    for (const gf::core::AnalysisStep &step : setup.steps)
        if (step.kind == "flow")
            fault(QString("step %1: a flow, which CalculiX's structural solver does not solve; OpenFOAM's toolkit "
                          "does")
                      .arg(step.name));
    if (const QString no = gf::core::materialNotTaken(setup, "CalculiX", {"shrinkage"}); !no.isEmpty())
        fault(no);
    // Which face each outside side is on, where the mesh says (outerFaces).
    const std::map<gf::core::SideKey, int> sides = gf::core::sideFaces(mesh.points.front().grid);
    bool byNodes = false;

    const bool impact = !setup.steps.empty() && setup.steps.front().kind == gf::core::kImpact;

    // Every solid of the mesh has one material.
    std::map<int, QString> materialOf;
    for (const auto &[group, material] : setup.assign)
        if (const gf::core::Group *g = setup.group(group))
            for (int solid : g->solids)
                materialOf[solid] = material;
    for (int solid = 1; find(mesh, QString("Solid%1").arg(solid), false); ++solid)
        if (!materialOf.count(solid))
            fault(QString("solid %1 has no material").arg(solid));

    QString text;
    text += QString("** written by %1 %2 (build %3)\n")
                .arg(gf::core::applicationName(), gf::core::applicationVersion(), gf::core::applicationBuild());
    text += setup.units == gf::core::Units::MillimetreNewtonSecond
                ? "** units: mm-N-s (lengths mm, forces N, stresses MPa)\n"
                : "** units: m-N-s (lengths m, forces N, stresses Pa)\n";
    QString materials;
    // The first material in use that needs large displacements, and why
    // (a plastic one, or a hyperfoam, which ccx solves with them on anyway).
    QString largeName, largeWhy, foamName;
    // Heat (study spec 4.11): the only step, so all materials are for it.
    const gf::core::AnalysisStep *hot =
        !setup.steps.empty() && gf::core::isHeat(setup.steps.front()) ? &setup.steps.front() : nullptr;
    const bool heatOnly = hot && hot->kind == "heat";
    // Tearing: in an impact elements go; in static steps how near is told. Others leave it out.
    const bool watchesTearing = !setup.steps.empty() && std::all_of(setup.steps.begin(), setup.steps.end(), [](const gf::core::AnalysisStep &step) {
        return step.kind == gf::core::kImpact || step.kind == "static";
    });
    const bool anyTears = watchesTearing && std::any_of(setup.assign.begin(), setup.assign.end(), [&](const auto &a) {
        const gf::core::Material *m = setup.material(a.second);
        return m && m->tears;
    });
    // ccx tells its Johnson-Cook materials apart by the first 9 letters of their
    // names alone, and gives the first that fits without a word (2.23 and 2.24,
    // solidsections.f; its issue 364): each gets a number before its name.
    auto materialName = [&](const QString &name) {
        for (size_t k = 0; impact && k < setup.materials.size(); ++k)
            if (setup.materials[k].name == name && setup.materials[k].strike)
                return QString("JC%1_%2").arg(k + 1).arg(inpName(name)).left(60);
        return inpName(name);
    };
    // A stiffness by direction, about a line: ccx's axes there are out from it,
    // round it and along it, so the material's own come in that order, in a
    // material of their own (the same one may lie straight in another part).
    auto roundName = [&](const QString &name) {
        for (size_t k = 0; k < setup.materials.size(); ++k)
            if (setup.materials[k].name == name)
                return QString("ROUND%1_%2").arg(k + 1).arg(inpName(name)).left(60);
        return inpName(name);
    };
    for (const gf::core::Material &m : setup.materials) {
        bool used = false, straight = false, round = false;
        const bool ways = gf::core::byDirection(m) && !heatOnly;
        for (const auto &[group, material] : setup.assign) {
            if (material != m.name)
                continue;
            used = true;
            if (!ways && !m.shrinkage)
                continue;
            (setup.orientationOf(group).center && !setup.mapped.count(group) ? round : straight) = true;
        }
        std::optional<gf::core::NineValues> nine;
        if (ways && used) {
            QString why;
            nine = gf::core::nineValues(m, &why);
            if (!nine)
                fault(QString("material %1: %2").arg(m.name, why));
            if (!m.plastic.isEmpty())
                fault(QString("material %1: its stiffness goes by direction, and a plastic curve is one metal's, the same all ways round").arg(m.name));
            if (hot || impact)
                fault(QString("step %1: %2 with %3, whose stiffness goes by direction, is not checked yet")
                          .arg(setup.steps.front().name, impact ? QString("an impact") : QString("thermal stress"), m.name));
        }
        const bool foam = !m.hyperfoam.empty();
        QStringList given;
        QStringList written = heatOnly ? QStringList() : (ways ? gf::core::valuesByDirection() : QStringList{"YoungsModulus", "PoissonRatio"}) + QStringList{"Density"};
        if (hot)
            written << "ThermalConductivity";
        if (hot && !heatOnly)
            written << "ThermalExpansionCoefficient";
        // Over time, what warms is weighed: density and specific heat.
        const bool warming = hot && hot->overTime;
        if (warming)
            written << (heatOnly ? QStringList{"Density", "SpecificHeat"} : QStringList{"SpecificHeat"});
        for (const QString &key : written)
            if (m.values.count(key) && (!foam || key == "Density" || key.startsWith("Thermal"))) {
                const auto source = m.source.find(key);
                QString value = inpNumber(m.values.at(key));
                if (const auto table = m.byTemperature.find(key); table != m.byTemperature.end())
                    value = hot ? QString("%1 at %2 K to %3 at %4 K, by a table")
                                      .arg(inpNumber(table->second.front()[1]), inpNumber(table->second.front()[0]),
                                           inpNumber(table->second.back()[1]), inpNumber(table->second.back()[0]))
                                : value + ", its table's at 293.15 K";
                given << QString("%1 %2 (%3)")
                             .arg(key, value,
                                  source != m.source.end() ? source->second : QString("entered in the study"));
            }
        QStringList needed;
        if (!foam && !heatOnly && !ways)
            needed << "YoungsModulus" << "PoissonRatio";
        if (hot && used)
            needed << "ThermalConductivity";
        if (hot && used && !heatOnly)
            needed << "ThermalExpansionCoefficient";
        if (warming && used)
            needed << "Density" << "SpecificHeat";
        for (const QString &key : needed)
            if (!m.values.count(key))
                    fault(m.card.isEmpty()
                              ? QString("material %1: no %2 given in the study, and it has no card").arg(m.name, key)
                              : QString("material %1: no %2, neither in the study nor in its card").arg(m.name, key));
        if (!given.isEmpty())
            text += QString("** material %1: %2\n").arg(m.name, given.join(", "));
        const qsizetype begins = materials.size();
        materials += QString("*MATERIAL, NAME=%1\n").arg(materialName(m.name));
        // A value's data lines: one, or with temperatures one to each, last on
        // the line, which ccx takes straight between and holds beyond.
        auto lines = [&](const QString &key, const QString &beside = {}) {
            const auto table = m.byTemperature.find(key);
            if (!hot || table == m.byTemperature.end())
                return inpNumber(m.values.at(key)) + beside + "\n";
            QString out;
            for (const auto &[kelvin, value] : table->second)
                out += inpNumber(value) + beside + ", " + inpNumber(kelvin) + "\n";
            return out;
        };
        if (const auto it = m.values.find("ThermalConductivity"); hot && it != m.values.end() && !(it->second > 0))
            fault(QString("material %1: a thermal conductivity of %2; it is above 0")
                      .arg(m.name, inpNumber(it->second)));
        if (heatOnly) {
            // Temperatures alone: no stiffness is read.
        } else if (foam) {
            // ccx reads mu1, alpha1, mu2, alpha2, [mu3, alpha3,] nu1, nu2,
            // [nu3 on a line of its own] (hyperfoams.f). Its N=1 has no
            // stiffness in ccx 2.23 (rubber.f computes a foam's stress only
            // for kode < -15, and N=1 is -15), so one term is written as two,
            // the second with mu 0: the same energy.
            if (!m.fittedTo.isEmpty())
                text += QString("** material %1: a hyperfoam fitted to %2: %3\n").arg(m.name, m.fittedTo, m.fittedHow);
            std::vector<gf::core::FoamTerm> terms = m.hyperfoam;
            if (terms.size() == 1) {
                terms.push_back({0, 1, 0});
                text += QString("** material %1: a hyperfoam of 1 term, written as N=2 with a second term of mu 0: "
                                "ccx 2.23 gives N=1 no stiffness\n")
                            .arg(m.name);
            }
            QStringList first, nus;
            for (const gf::core::FoamTerm &t : terms) {
                first << inpNumber(t.mu) << inpNumber(t.alpha);
                nus << inpNumber(t.nu);
            }
            materials += QString("*HYPERFOAM, N=%1\n").arg(terms.size());
            if (terms.size() == 2)
                materials += (first + nus).join(", ") + "\n";
            else
                materials += (first + nus.mid(0, 2)).join(", ") + "\n" + nus[2] + "\n";
        } else if (ways) {
            if (!nine)
                materials.truncate(begins);  // no part is made of it: nothing says it is whole
            else
                materials += elasticByDirection(*nine);
        } else {
            materials += "*ELASTIC\n" + lines("YoungsModulus", ", " + inpNumber(m.values.at("PoissonRatio")));
        }
        if (hot && m.values.count("ThermalConductivity"))
            materials += "*CONDUCTIVITY\n" + lines("ThermalConductivity");
        if (hot && !heatOnly && m.values.count("ThermalExpansionCoefficient"))
            // By a table, the mean from 20 degrees C to each temperature, as data
            // sheets give it; the part is free of strain at its start all the same.
            materials += QString("*EXPANSION, ZERO=%1\n")
                             .arg(inpNumber(m.byTemperature.count("ThermalExpansionCoefficient") ? 293.15 : hot->startTemperature))
                         + lines("ThermalExpansionCoefficient");
        if (warming && m.values.count("SpecificHeat"))
            materials += "*SPECIFIC HEAT\n" + lines("SpecificHeat");
        if ((!heatOnly || warming) && m.values.count("Density"))
            materials += QString("*DENSITY\n%1\n").arg(inpNumber(m.values.at("Density")));
        if (!heatOnly && !m.plastic.isEmpty())
            materials += QString("*INCLUDE, INPUT=%1\n").arg(m.plastic);
        if (used && foam && foamName.isEmpty())
            foamName = m.name;
        if (const auto &law = m.strike; law && !heatOnly) {
            if (used && !impact)
                fault(QString("material %1 yields by Johnson-Cook, a law for parts struck fast: give it a plastic curve for a %2 step")
                          .arg(m.name, setup.steps.empty() ? QString("static") : setup.steps.front().kind));
            text += QString("** material %1: yields by Johnson-Cook, from %2 at %3 per second; what it warms by yielding is left out\n")
                        .arg(m.name, inpNumber(law->a), inpNumber(law->rate));
            // The last three: the power, melting and transition of its softening by
            // heat, none below the transition, out of reach here.
            materials += QString("*PLASTIC, HARDENING=JOHNSON COOK\n%1, %2, %3, 1, 1.e10, 1.e9\n*RATE DEPENDENT, TYPE=JOHNSON COOK\n%4, %5\n")
                             .arg(inpNumber(law->a), inpNumber(law->b), inpNumber(law->n), inpNumber(law->c), inpNumber(law->rate));
        }
        if (const auto &law = m.tears; law && watchesTearing) {
            text += QString("** material %1: tears where its plastic strain has used up D1 + D2 exp(D3 triaxiality), D1 %2, D2 %3, D3 %4 (ccx "
                            "takes the third the other way round)%5\n")
                        .arg(m.name, inpNumber(law->d1), inpNumber(law->d2), inpNumber(law->d3),
                             impact ? QString("; an element that has is taken out") : QString("; here only how near it comes is told, and nothing is taken out"));
            materials += QString("*DAMAGE INITIATION, CRITERION=JOHNSON COOK\n%1, %2, %3, %4, 0, 1.e10, 1.e9, %5\n%6\n")
                             .arg(inpNumber(law->d1), inpNumber(law->d2), inpNumber(law->d3 == 0 ? 0 : -law->d3), inpNumber(law->d4), inpNumber(law->rate),
                                  impact ? QString("1") : QString("1.e30"));
        }
        // Shrinkage as a thermal expansion over one degree, which the first step
        // brings in; about a line ccx's axes are out from it (Y), round it (Z), along it (X).
        auto shrinking = [](double a, double b, double c) {
            return QString("*EXPANSION, TYPE=ORTHO, ZERO=0\n%1, %2, %3\n").arg(inpNumber(0 - a), inpNumber(0 - b), inpNumber(0 - c));
        };
        if (used && m.shrinkage) {
            const auto [x, y, z] = *m.shrinkage;
            materials += shrinking(x, y, z);
            text += QString("** material %1: free, it would shrink by %2 %, %3 % and %4 % along its X, Y and Z; written as an "
                            "expansion over one degree, the temperature going from 0 to 1 in the first step\n")
                        .arg(m.name, inpNumber(100 * x), inpNumber(100 * y), inpNumber(100 * z));
        }
        if ((nine || (m.shrinkage && !ways)) && round) {
            // The rest of it (its density) is the same.
            const QString body = materials.mid(begins);
            QString other = QString(body).replace(QString("*MATERIAL, NAME=%1\n").arg(materialName(m.name)), QString("*MATERIAL, NAME=%1\n").arg(roundName(m.name)));
            if (nine)
                other.replace(elasticByDirection(*nine), elasticByDirection(gf::core::aboutALine(*nine)));
            if (m.shrinkage)
                other.replace(shrinking((*m.shrinkage)[0], (*m.shrinkage)[1], (*m.shrinkage)[2]),
                              shrinking((*m.shrinkage)[1], (*m.shrinkage)[2], (*m.shrinkage)[0]));
            text += QString("** %1 is %2 as its axes lie about a line: out from it Y, round it Z, along it X\n").arg(roundName(m.name), m.name);
            materials = materials.left(begins) + (straight ? body : QString()) + other;
        }
        if (used && largeName.isEmpty() && (foam || !m.plastic.isEmpty() || m.strike)) {
            largeName = m.name;
            largeWhy = foam ? "is a hyperfoam" : "is plastic";
        }
    }
    // Springs that only push are solved as if they pulled, without a word, unless
    // the step is one ccx goes through again and again (2.23).
    for (const gf::core::Support &held : setup.supports)
        if (held.pushesOnly && largeName.isEmpty()) {
            largeName = "the elastic support " + held.group;
            largeWhy = "only pushes";
        }

    if (impact) {
        if (setup.steps.front().moving.empty() && setup.steps.front().loads.empty())
            fault(QString("step %1: nothing moves; say which part does and how fast, or give it a load").arg(setup.steps.front().name));
        if (setup.contacts.empty() && std::none_of(setup.supports.begin(), setup.supports.end(), [](const auto &s) { return s.elastic.has_value(); }))
            fault(QString("step %1: nothing can be hit: give the faces that meet as a contact pair, or the parts go through each other; "
                          "or let a face land on an elastic support")
                      .arg(setup.steps.front().name));
        // Checked for materials that spring back and those that yield; each weighs.
        if (!foamName.isEmpty())
            fault(QString("step %1: an impact with %2, a hyperfoam, is not checked yet").arg(setup.steps.front().name, foamName));
        for (const auto &[group, material] : setup.assign)
            if (const gf::core::Material *m = setup.material(material); m && !m->values.count("Density"))
                fault(QString("step %1: an impact needs the mass, but material %2 has no Density").arg(setup.steps.front().name, m->name));
        if (anyTears) {
            const auto sides = gf::core::sideFaces(mesh.points.front().grid);
            std::map<vtkIdType, QString> tearing;
            for (const auto &[group, material] : setup.assign)
                if (const gf::core::Material *m = setup.material(material); m && m->tears)
                    for (vtkIdType cell : cellsOf(mesh, group))
                        tearing[cell] = group;
            bool byNodes = false;
            auto on = [&](const QString &group, const char *what) {
                for (const OuterFace &f : outerFaces(mesh, setup, sides, group, &byNodes))
                    if (const auto it = tearing.find(f.cell); it != tearing.end())
                        fault(QString("step %1: %2 on %3, whose elements may tear away, is not checked yet").arg(setup.steps.front().name, what, it->second));
            };
            for (const gf::core::Load &l : setup.steps.front().loads)
                if (l.kind == gf::core::Load::Kind::Force || l.kind == gf::core::Load::Kind::Pressure || l.kind == gf::core::Load::Kind::Moment)
                    on(l.group, l.kind == gf::core::Load::Kind::Pressure ? "a pressure" : "a force");
            for (const gf::core::Support &s : setup.supports)
                if (s.elastic)
                    on(s.group, "an elastic support");
        }
    }

    const gf::core::Material *shrinking = gf::core::shrinks(setup);
    if (shrinking && gf::core::tightensBolts(setup))
        fault(QString("material %1 shrinks, beside bolts that are tightened: the two together are not checked yet").arg(shrinking->name));
    if (shrinking)
        for (const gf::core::AnalysisStep &step : setup.steps)
            if (step.kind != "static")
                fault(QString("step %1: material %2 shrinks, which is made in static steps only so far, and this is a %3 step")
                          .arg(step.name, shrinking->name, step.kind));
    QString deck = QString("*INCLUDE, INPUT=%1\n").arg(meshFile) + materials;
    int lying = 0;
    for (const auto &[group, material] : setup.assign) {
        const gf::core::Material *m = setup.material(material);
        // A table for a value the material does not go by would be passed over in silence.
        if (m && !heatOnly)
            for (const auto &[key, table] : m->byDensity)
                if (gf::core::valuesByDirection().contains(key) != gf::core::byDirection(*m))
                    fault(QString("material %1 has a table of %2 against density, and its stiffness is %3").arg(material, key,
                                  gf::core::byDirection(*m) ? "given by direction (YoungsModulusX and the rest)" : "the same in all directions (YoungsModulus and PoissonRatio)"));
        if (const auto from = setup.mapped.find(group); m && !heatOnly && from != setup.mapped.end()) {
            if (m->shrinkage)
                fault(QString("%1 takes values place by place from a file, and its material %2 shrinks: the two together are not checked yet").arg(group, material));
            deck += mappedSections(setup, mesh, group, *m, from->second, materialName(material), ++lying);
            continue;
        }
        if (heatOnly || !m || (!gf::core::byDirection(*m) && !m->shrinkage)) {
            deck += QString("*SOLID SECTION, ELSET=%1, MATERIAL=%2\n").arg(inpName(group), materialName(material));
            continue;
        }
        // Two points: on X and in the plane of X and Y; or two on the line.
        const gf::core::Orientation g = setup.orientationOf(group);
        std::array<double, 6> points{};
        if (g.center) {
            const double size = std::sqrt(g.x[0] * g.x[0] + g.x[1] * g.x[1] + g.x[2] * g.x[2]);
            for (size_t k : {size_t(0), size_t(1), size_t(2)})
                points[k] = (*g.center)[k], points[k + 3] = (*g.center)[k] + g.x[k] / size;
        } else {
            const auto axes = gf::core::orientationAxes(g, {});
            for (size_t k : {size_t(0), size_t(1), size_t(2)})
                points[k] = (*axes)[0][k], points[k + 3] = (*axes)[1][k];
        }
        QStringList numbers;
        for (double p : points)
            numbers << inpNumber(p);
        deck += QString("** %1 in %2: %3%9\n*ORIENTATION, NAME=LIES%4, SYSTEM=%5\n%6\n*SOLID SECTION, ELSET=%7, MATERIAL=%8, ORIENTATION=LIES%4\n")
                    .arg(gf::core::oneLine(material), gf::core::oneLine(group), gf::core::orientationWords(g), QString::number(++lying),  // all at once: a name may hold a "%4"
                         g.center ? QString("CYLINDRICAL") : QString("RECTANGULAR"), numbers.join(", "), inpName(group),
                         g.center ? roundName(material) : materialName(material),
                         setup.orientations.count(group) ? QString() : QString(" (the study does not say, so as the model's)"));
    }

    if (shrinking)
        deck += "*INITIAL CONDITIONS, TYPE=TEMPERATURE\nNALL, 0\n";
    if (hot) {
        for (const gf::core::Contact &c : setup.contacts) {
            if (!c.conductance)
                fault(QString("step %1: how well does heat pass between %2 and %3? Their contact needs a conductance; without one ccx "
                              "passes none").arg(hot->name, c.dependent, c.independent));
            // ccx passes heat only where untied faces are into each other: none
            // across a gap of 0.0001 mm, a quarter too little on a round fit.
            if (!heatOnly && !c.tied)
                fault(QString("step %1: %2 and %3 are not tied; ccx loses heat between faces free to part. Tie them, or solve a "
                              "heat step for the temperatures alone").arg(hot->name, c.dependent, c.independent));
        }
        if (!heatOnly && !largeName.isEmpty())
            fault(QString("step %1: thermal stress with %2, which %3, is not checked yet")
                      .arg(hot->name, largeName, largeWhy));
        // A flux or a source alone sets no level: ccx climbs to 6e11 degrees
        // and stops, "too many cutbacks" (2.23).
        // Over time heat alone is enough: the part warms as long as it lasts.
        if (!gf::core::hasHeat(*hot))
            fault(QString("step %1: nothing sets the temperature; it needs a face held at one, a film or radiation%2")
                      .arg(hot->name, hot->overTime ? ", or heat put in" : ""));
        if (hot->overTime) {
            // The times kept, met exactly, one a line.
            deck += "*TIME POINTS, NAME=KEPT\n";
            const int kept = int(std::lround(hot->overTime->duration / hot->overTime->keepEvery));
            for (int k = 1; k <= kept; ++k)
                deck += inpNumber(k == kept ? hot->overTime->duration : k * hot->overTime->keepEvery) + "\n";
            // What changes over time: each load's own values, against a size of 1.
            for (size_t k = 0; k < hot->loads.size(); ++k)
                for (const auto &[letter, table] : {std::pair{"T", &hot->loads[k].temperatures}, {"H", &hot->loads[k].heats}})
                    if (!table->points.empty()) {
                        deck += QString("*AMPLITUDE, NAME=%1%2\n").arg(letter).arg(k + 1);
                        for (const auto &[time, value] : gf::core::unrolled(*table, hot->overTime->duration))
                            deck += QString("%1, %2\n").arg(inpNumber(time), inpNumber(value));
                    }
        }
        const bool radiates = std::any_of(hot->loads.begin(), hot->loads.end(), [](const gf::core::Load &l) {
            return l.kind == gf::core::Load::Kind::Radiation;
        });
        if (radiates)
            deck += QString("*PHYSICAL CONSTANTS, ABSOLUTE ZERO=0, STEFAN BOLTZMANN=%1\n")
                        .arg(inpNumber(gf::core::stefanBoltzmann(setup.units)));
        // A steady state is the same wherever its search starts, but with
        // radiation as the way out ccx does not find it from far below (2.23:
        // "too many cutbacks", 5883 K left where 1450 is right). So a heat step
        // starts it where the whole part, at one temperature, would balance. A
        // thermal stress step's start is where the part is free of strain: kept.
        std::optional<double> balance;
        std::vector<double> solids;
        if (radiates && heatOnly && (!hot->overTime || hot->overTime->fromSteady))
            solids = balancedSolids(setup, gf::core::loadsAt(*hot, 0), mesh);
        if (radiates && solids.empty() && heatOnly && (!hot->overTime || hot->overTime->fromSteady))
            balance = balancedTemperature(setup, gf::core::loadsAt(*hot, 0), mesh);
        deck += !solids.empty() ? QString("** temperatures in K; the search for the steady state starts with each solid at the "
                                          "temperature where its heat in and out would about balance, were it all at one\n")
                : balance ? QString("** temperatures in K; the search for the steady state starts from %1, where heat in and "
                                  "out would balance in a part all at one temperature\n").arg(inpNumber(*balance))
                        : QString("** temperatures in K; before the step %1 throughout\n").arg(inpNumber(hot->startTemperature));
        deck += QString("*INITIAL CONDITIONS, TYPE=TEMPERATURE\nNALL, %1\n").arg(inpNumber(balance.value_or(hot->startTemperature)));
        if (!solids.empty()) {
            vtkDataArray *ids = mesh.points.front().grid->GetPointData()->GetArray("node id");
            for (size_t p = 0; p < solids.size(); ++p)
                deck += QString("%1, %2\n").arg(ids ? static_cast<long long>(ids->GetTuple1(vtkIdType(p))) : static_cast<long long>(p) + 1)
                            .arg(inpNumber(solids[p]));
        }
    }

    // Contact, face to face (ccx's SURFACE TO SURFACE penalty): each group
    // a surface of its outer element faces, written once; a linear
    // pressure-overclosure, its slope the stiffness; friction if given.
    if (!setup.contacts.empty()) {
        vtkDataArray *elementIds = mesh.points.front().grid->GetCellData()->GetArray("element id");
        std::map<vtkIdType, double> modulus;  // each element's material's
        if (impact)
            for (const auto &[group, material] : setup.assign)
                if (const gf::core::Material *m = setup.material(material); m && m->values.count("YoungsModulus"))
                    for (vtkIdType cell : cellsOf(mesh, group))
                        modulus[cell] = m->values.at("YoungsModulus");
        auto modulusOf = [&](vtkIdType cell) {
            const auto it = modulus.find(cell);
            return it == modulus.end() ? 0 : it->second;
        };
        // Of a part that tears, every face of every element, inner ones too: with its outer
        // ones alone what hits it goes on unhindered through what lies behind the first to go.
        std::map<vtkIdType, QString> tearing;  // each element's part
        if (impact)
            for (const auto &[group, material] : setup.assign)
                if (const gf::core::Material *m = setup.material(material); m && m->tears)
                    for (vtkIdType cell : cellsOf(mesh, group))
                        tearing[cell] = group;
        auto tears = [&](const QString &group) -> QString {
            if (!tearing.empty())
                for (const OuterFace &f : outerFaces(mesh, setup, sides, group, &byNodes))
                    if (const auto it = tearing.find(f.cell); it != tearing.end())
                        return it->second;
            return {};
        };
        std::set<QString> surfaces;
        auto surface = [&](const QString &group, int pair) {
            if (!surfaces.insert(group).second)
                return QString();
            const std::vector<OuterFace> faces = outerFaces(mesh, setup, sides, group, &byNodes);
            if (faces.empty())
                fault(QString("contact %1: group \"%2\" has no face on the outside of the mesh; where solids "
                              "touch, contact needs them meshed apart")
                          .arg(pair)
                          .arg(group));
            QString out = QString("*SURFACE, NAME=%1, TYPE=ELEMENT\n").arg(inpName(group));
            if (const QString part = tears(group); !part.isEmpty()) {
                out.prepend(QString("** %1 tears: every face of its elements is in the contact, so that what hits it meets what lies behind "
                                    "the first to go\n").arg(part));
                for (const auto &[cell, of] : tearing)
                    if (of == part)
                        for (int side = 1; side <= mesh.points.front().grid->GetCell(cell)->GetNumberOfFaces(); ++side)
                            out += QString("%1, S%2\n").arg(elementIds ? static_cast<long long>(elementIds->GetTuple1(cell)) : cell + 1).arg(side);
                return out;
            }
            for (const OuterFace &f : faces)
                out += QString("%1, S%2\n")
                           .arg(elementIds ? static_cast<long long>(elementIds->GetTuple1(f.cell)) : f.cell + 1)
                           .arg(f.side);
            return out;
        };
        for (size_t i = 0; i < setup.contacts.size(); ++i) {
            gf::core::Contact c = setup.contacts[i];
            const int pair = static_cast<int>(i + 1);
            if (const QString theirs = tears(c.independent), ours = tears(c.dependent); !theirs.isEmpty() || (c.tied && !ours.isEmpty())) {
                if (c.tied)
                    fault(QString("contact %1: %2 tears; a part that tears joined to another is not checked yet").arg(pair).arg(theirs.isEmpty() ? ours : theirs));
                if (!ours.isEmpty())
                    fault(QString("contact %1: %2 and %3 both tear; ccx follows tearing on one side of a contact. Take it off the harder one")
                              .arg(pair).arg(ours, theirs));
                fault(QString("contact %1: %2 tears, so its faces are the dependent side: swap %3 and %4").arg(pair).arg(theirs, c.dependent, c.independent));
            }
            if (impact && c.tied) {
                // ccx takes no tied contact pair in explicit steps (its
                // calcstabletimeinccont.f); its *TIE joins node by node.
                double area = 0;
                const std::vector<OuterFace> faces = outerFaces(mesh, setup, sides, c.dependent, &byNodes);
                for (const OuterFace &f : faces)
                    area += f.area;
                if (faces.empty() || !(area > 0))
                    fault(QString("contact %1: group \"%2\" has no face on the outside of the mesh to be tied").arg(pair).arg(c.dependent));
                const double near = std::sqrt(area / double(faces.size()) * 4 / std::sqrt(3.0)) / 10;
                deck += QString("** contact %1: %2 (dependent) against %3 (independent), tied: each node of %2 joined to the face of %3 it "
                                "lies on, or within %4 of, a tenth of an element's side\n")
                            .arg(pair).arg(c.dependent, c.independent, QString::number(near, 'g', 3));
                deck += surface(c.dependent, pair) + surface(c.independent, pair);
                deck += QString("*TIE, NAME=Contact%1, POSITION TOLERANCE=%2\n%3, %4\n")
                            .arg(pair).arg(QString::number(near, 'g', 3), inpName(c.dependent), inpName(c.independent));
                continue;
            }
            if (impact && !(c.stiffness > 0)) {
                // The softer side's own, over one element: ten times it overshoots
                // the force by a fifth, a tenth gives way 2 % (docs/impact.md).
                double area = 0, softest = 0;
                const std::vector<OuterFace> faces = outerFaces(mesh, setup, sides, c.dependent, &byNodes);
                for (const OuterFace &f : faces)
                    area += f.area;
                for (const QString &group : {c.dependent, c.independent})
                    for (const OuterFace &f : outerFaces(mesh, setup, sides, group, &byNodes))
                        if (const double e = modulusOf(f.cell); e > 0 && (softest == 0 || e < softest))
                            softest = e;
                if (faces.empty() || !(area > 0) || !(softest > 0))
                    fault(QString("contact %1: group \"%2\" has no face on the outside of the mesh to be hit").arg(pair).arg(c.dependent));
                const double across = std::sqrt(area / double(faces.size()) * 4 / std::sqrt(3.0));
                c.stiffness = softest / across;
                deck += QString("** contact %1: no stiffness given; Young's modulus of the softer side, %2, over the side of an element there, %3\n")
                            .arg(pair).arg(inpNumber(softest), QString::number(across, 'g', 4));
                c.stiffness = QString::number(c.stiffness, 'g', 3).toDouble();
            }
            const QString interaction = QString("Contact%1").arg(pair);
            const QString conducts = hot ? "*GAP CONDUCTANCE\n" + inpNumber(*c.conductance) + "\n" : QString();
            if (heatOnly) {
                // Nothing moves, and only tied faces pass heat across what
                // little is between two meshes; the stiffness tells it nothing.
                deck += QString("** contact %1: %2 (dependent) against %3 (independent), for heat alone: %4 per area and degree; "
                                "tied, so that it passes wherever they are across from each other (the stiffness means nothing here)\n")
                            .arg(pair)
                            .arg(c.dependent, c.independent, inpNumber(*c.conductance));
                deck += surface(c.dependent, pair) + surface(c.independent, pair);
                deck += QString("*SURFACE INTERACTION, NAME=%1\n*SURFACE BEHAVIOR, PRESSURE-OVERCLOSURE=TIED\n1\n*FRICTION\n1, 1\n%2"
                                "*CONTACT PAIR, INTERACTION=%1, TYPE=SURFACE TO SURFACE\n%3, %4\n")
                            .arg(interaction, conducts, inpName(c.dependent), inpName(c.independent));
                continue;
            }
            if (c.mortar) {
                // Mortar: hard with no surface behavior (the manual's
                // *SURFACE BEHAVIOR), linear with a stiffness.
                deck += QString("** contact %1: %2 (dependent) against %3 (independent), mortar, %4\n")
                            .arg(pair)
                            .arg(c.dependent, c.independent,
                                 c.stiffness > 0
                                     ? QString("pressure %1 per length of overclosure").arg(inpNumber(c.stiffness))
                                     : QString("hard: no surface behavior, so none goes into the other (ccx then "
                                               "warns of no elastic constants for %1, an interaction it keeps among "
                                               "its materials)")
                                           .arg(interaction));
                deck += surface(c.dependent, pair) + surface(c.independent, pair);
                deck += QString("*SURFACE INTERACTION, NAME=%1\n").arg(interaction);
                if (c.stiffness > 0)
                    deck += "*SURFACE BEHAVIOR, PRESSURE-OVERCLOSURE=LINEAR\n" + inpNumber(c.stiffness) + "\n";
                deck += QString("*CONTACT PAIR, INTERACTION=%1, TYPE=MORTAR\n%2, %3\n")
                            .arg(interaction, inpName(c.dependent), inpName(c.independent));
                continue;
            }
            QString said = QString("** contact %1: %2 (dependent) against %3 (independent), face to face%4: pressure %5 "
                                   "per length of overclosure%6")
                               .arg(pair)
                               .arg(c.dependent, c.independent, c.tied ? QString(", tied") : QString(),
                                    inpNumber(c.stiffness), c.tied ? QString(" or opening") : QString());
            if (c.tied)
                said += ", stick slope " + inpNumber(*c.stickSlope)
                        + "; the friction coefficient (1) means nothing when tied, but ccx's *FRICTION needs one";
            else if (c.friction)
                said += ", friction " + inpNumber(*c.friction);
            // None given: ccx 2.23 takes half the first material's first elastic
            // constant; 2.24 takes none, and the faces slide freely without a word
            // (its issue 359). Written out, both hold alike.
            std::optional<double> slope = c.stickSlope;
            if (c.friction && !slope && !setup.materials.empty()) {
                const gf::core::Material &first = setup.materials.front();
                if (!first.hyperfoam.empty())
                    slope = first.hyperfoam.front().mu / 2;
                else if (const auto e = first.values.find("YoungsModulus"); e != first.values.end())
                    slope = e->second / 2;
            }
            if (slope && !c.tied)
                said += ", stick slope " + inpNumber(*slope)
                        + (c.stickSlope ? QString() : QString(" (none given: half the first material's stiffness)"));
            deck += said + "\n" + surface(c.dependent, pair) + surface(c.independent, pair);
            deck += QString("*SURFACE INTERACTION, NAME=%1\n*SURFACE BEHAVIOR, PRESSURE-OVERCLOSURE=%2\n%3\n")
                        .arg(interaction, c.tied ? QString("TIED") : QString("LINEAR"), inpNumber(c.stiffness));
            // Tied: ccx 2.23 stops without a stick slope on *FRICTION, and
            // refuses a coefficient of 0 (frictions.f); the coefficient
            // itself is irrelevant to tied faces (the manual's *SURFACE
            // BEHAVIOR).
            if (c.tied)
                deck += "*FRICTION\n1, " + inpNumber(*c.stickSlope) + "\n";
            else if (c.friction)
                deck += "*FRICTION\n" + inpNumber(*c.friction)
                        + (slope ? ", " + inpNumber(*slope) : QString()) + "\n";
            deck += conducts;
            deck += QString("*CONTACT PAIR, INTERACTION=%1, TYPE=SURFACE TO SURFACE\n%2, %3\n")
                        .arg(interaction, inpName(c.dependent), inpName(c.independent));
        }
    }

    if (heatOnly && !setup.supports.empty())
        deck += "** the supports are left out: temperatures alone need none\n";
    if (!heatOnly && !setup.supports.empty()) {
        const QString springs = springCards(setup, mesh, bolts, sides, &byNodes);
        deck += springs + "*BOUNDARY\n" + (springs.isEmpty() ? QString() : springsHeld(setup));
        for (size_t i = 0; i < setup.supports.size(); ++i) {
            const gf::core::Support &s = setup.supports[i];
            if (s.elastic)
                continue;
            deck += boundary(mesh, s.group, s.fixed, s.symmetry, s.displacement, QString("supports[%1]").arg(i));
        }
    }

    if (impact && !setup.steps.front().moving.empty()) {
        // Each node once: solids meshed as one share those between them.
        vtkUnstructuredGrid *grid = mesh.points.front().grid;
        vtkDataArray *ids = grid->GetPointData()->GetArray("node id");
        std::map<vtkIdType, const gf::core::Moving *> of;
        QString rows;
        for (const gf::core::Moving &m : setup.steps.front().moving) {
            deck += QString("** %1 moves at %2, %3, %4 as it starts\n").arg(m.group, inpNumber(m.velocity[0]), inpNumber(m.velocity[1]), inpNumber(m.velocity[2]));
            for (vtkIdType c : cellsOf(mesh, m.group)) {
                vtkIdType n;
                const vtkIdType *pts;
                grid->GetCellPoints(c, n, pts);
                for (vtkIdType k = 0; k < n; ++k)
                    of.emplace(pts[k], &m);
            }
        }
        for (const auto &[p, m] : of)
            for (int d = 0; d < 3; ++d)
                if (m->velocity[size_t(d)] != 0)
                    rows += QString("%1, %2, %3\n").arg(ids ? static_cast<long long>(ids->GetTuple1(p)) : static_cast<long long>(p) + 1).arg(d + 1)
                                .arg(inpNumber(m->velocity[size_t(d)]));
        if (rows.isEmpty())
            fault("what moves has no solid in the mesh");
        deck += "*INITIAL CONDITIONS, TYPE=VELOCITY\n" + rows;
    }

    if (gf::core::tightensBolts(setup) && bolts.empty())
        fault("the bolts' shanks are not cut in this mesh");
    if (!bolts.empty())
        deck += boltCards(setup, mesh, bolts);

    static const std::map<QString, std::pair<bool, QString>> outputs = {
        {"displacement", {true, "U"}}, {"reaction", {true, "RF"}}, {"stress", {false, "S"}},
        {"strain", {false, "E"}},      {"plastic strain", {false, "PEEQ"}}, {"velocity", {true, "V"}},
        // Heat's: the heat flow is what each held node gives the part.
        {"temperature", {true, "NT"}}, {"heat flow", {true, "RFL"}}, {"heat flux", {false, "HFL"}},
        // ccx's estimate of the stress error at each node, in percent
        // (its results' ERROR, "STR(%)"): what a later mesh is sized by.
        {"stress error", {false, "ERR"}},
        // Worked out from the stress when the results are read (calculix/MaterialAxes).
        {gf::core::kStressInMaterialAxes, {false, "S"}},
        // From the prisms' own points (calculix/LayerStress).
        {gf::core::kStressByLayer, {false, "S"}}};
    const bool byLayer = std::any_of(setup.steps.begin(), setup.steps.end(), [](const auto &s) { return s.output.contains(gf::core::kStressByLayer); });
    if (byLayer) {
        bool film = true;
        for (vtkIdType c = 0; c < mesh.points.front().grid->GetNumberOfCells(); ++c)
            film = film && mesh.points.front().grid->GetCellType(c) == VTK_QUADRATIC_WEDGE;
        if (!film)
            fault(QString("output \"%1\" is a film's, meshed as one (the mesh step's \"film\"); this mesh is not").arg(gf::core::kStressByLayer));
    }
    // The forces in effect, each group's share at each node and direction.
    // ccx adds what one step gives a node twice, but a later step's replaces
    // an earlier one's (forcadd.f, 2.23): so where a step's force meets
    // another group's at a shared edge, that one's share is written again.
    using NodeForces = std::map<std::pair<long long, int>, double>;
    std::map<QString, NodeForces> acting;
    // The pressures, the same way (loadadd.f): each group's on each element
    // side. And each group's gravity: ccx takes one in another direction for
    // one more, beside the first (bodyadd.f).
    using SidePressures = std::map<std::pair<long long, int>, double>;
    std::map<QString, SidePressures> pressing;
    std::map<QString, std::vector<std::array<double, 3>>> pulling;
    Held held;
    bool byHand = false;
    auto hold = [&](const QString &group, bool fixed, bool symmetry, const gf::core::Movement &move) {
        const gf::core::NamedSet *set = find(mesh, group, true);
        if (!set)
            return;
        const int axis = symmetry && !fixed ? planeAxis(mesh, group) : -1;
        const bool by[3] = {fixed || axis == 0 || move.x.has_value(), fixed || axis == 1 || move.y.has_value(),
                            fixed || axis == 2 || move.z.has_value()};
        for (auto p : set->members)
            for (int d = 0; d < 3; ++d)
                if (by[d])
                    held.insert({vtkIdType(p), {double(d == 0), double(d == 1), double(d == 2)}});
    };
    // On springs: square to each face, and along it where they hold that too.
    auto holdSupport = [&](const gf::core::Support &s) {
        if (!s.elastic)
            return hold(s.group, s.fixed, s.symmetry, s.displacement);
        for (const OuterFace &f : outerFaces(mesh, setup, sides, s.group, &byNodes))
            for (const GaussPoint &p : pointsOf(mesh.points.front().grid, f))
                for (const auto &[n, share] : p.shape) {
                    held.insert({n, p.normal});
                    if (s.elasticAlong > 0)
                        for (const auto &way : alongFace(p.normal))
                            held.insert({n, way});
                }
    };
    QString movedFromStart;  // the supports' own movements, held still in the empty step ahead
    bool wasLarge = false;  // an earlier step's large displacements, which ccx keeps on until told NO
    std::map<QString, QString> spinning;  // each set's axis, as written
    std::set<QString> wasThrough;  // the groups whose force acts through a point
    // Heat over time from a steady state: that state first, a step of its own
    // that keeps nothing, as long as the one after it so that ccx's running time
    // is that of the results and one duration (the adapter takes it off).
    std::vector<gf::core::AnalysisStep> steps = setup.steps;
    // ccx forgets the velocities of *INITIAL CONDITIONS in the *FREQUENCY step that finds the
    // modes, and says nothing (2.23 and 2.24, checked): so what moves as the swing starts is thrown to
    // its speed, every bit of its mass, over the first two time steps. 3, -1/2 and 0 of the
    // speed over a time step, straight between: all of the speed, and as if at time 0.
    if (!steps.empty() && steps.back().kind == gf::core::kResponseOverTime)
        for (const gf::core::Moving &m : steps.back().moving) {
            const double dt = gf::core::fittedSteps(*steps.back().overTime).length;
            gf::core::Load thrown;
            thrown.kind = gf::core::Load::Kind::Gravity;
            thrown.group = m.group;
            thrown.vector.x = m.velocity[0] / dt, thrown.vector.y = m.velocity[1] / dt, thrown.vector.z = m.velocity[2] / dt;
            thrown.share.points = {{0, 3}, {dt, -0.5}, {2 * dt, 0}};
            deck += QString("** step %1: %2 moves at %3, %4, %5 as it starts: thrown to it over the first two time steps, as ccx drops a "
                            "velocity given before the modes\n")
                        .arg(steps.back().name, m.group, inpNumber(m.velocity[0]), inpNumber(m.velocity[1]), inpNumber(m.velocity[2]));
            steps.back().loads.push_back(thrown);
        }
    const bool settled = hot && hot->overTime && hot->overTime->fromSteady;
    if (settled) {
        gf::core::AnalysisStep first = gf::core::loadsAt(*hot, 0);
        first.overTime.reset();
        first.output.clear();
        first.raw.clear();
        steps.insert(steps.begin(), first);
    }
    for (bool first = true; const gf::core::AnalysisStep &step : steps) {
        // After it, supports and forces stand; heat's loads are given anew.
        const bool resumed = settled && step.overTime;
        if (step.replace)
            acting.clear(), spinning.clear(), pressing.clear(), pulling.clear();
        // Every material a load by mass acts on needs a density.
        auto needDensity = [&](const QString &on, const char *what) {
            for (const auto &[group, material] : setup.assign) {
                const gf::core::Group *g = setup.group(group);
                bool acted = on.isEmpty() || on == group;
                if (!acted && g)
                    for (int solid : setup.group(on)->solids)
                        acted = acted || std::count(g->solids.begin(), g->solids.end(), solid);
                const gf::core::Material *m = setup.material(material);
                if (acted && m && !weighed(setup, group, *m))
                    fault(QString("step %1: %2, but material %3 has no Density").arg(step.name, what, m->name));
            }
        };
        // How a part swings is told alone: no load of a step before is
        // ended, or written again, among those that swing.
        if (gf::core::ofModes(step))
            acting.clear(), pressing.clear(), pulling.clear();
        std::map<QString, NodeForces> set;  // by this step
        std::map<QString, SidePressures> pressed;
        std::map<QString, std::vector<std::array<double, 3>>> pulled;
        // A response over time's loads, each by its own table. ccx stops when two
        // with different ones meet at a node or on a face ("it is not allowed to
        // define two concentrated loads/fluxes with different amplitudes in one
        // step"), and takes the last one's for both of two gravities the same way
        // without a word (2.23, checked): so where they meet, their sum is
        // written, by a table of its own.
        const bool swings = step.kind == gf::core::kResponseOverTime || impact;  // loads by tables over time
        const qsizetype modelEnds = deck.size();  // tables are the model's, before the step
        using Parts = std::vector<std::pair<size_t, double>>;  // each load's number and size there
        // For each half of the cycle; over time there is one.
        std::map<std::pair<long long, int>, Parts> forcesHere[2], pressuresHere[2];
        struct Pull {
            QString on;
            double way[3];
            Parts parts;
        };
        std::vector<Pull> pulls[2];
        deck += QString("** step %1\n").arg(step.name);
        if (step.replace)
            deck += QString("** step %1 replaces what came before: the earlier steps' loads and supports end here; "
                            "the supports from the start are written again, as OP=NEW drops them too\n")
                        .arg(step.name);
        QString goesOn;  // an impact's steps after the first, and how many
        QString gone;    // the card that ends the loads before a swing
        int more = 0;
        const bool buckle = step.kind == "buckle";
        if (buckle && step.loads.empty())
            fault(QString("step %1: a buckling step needs a load, the one it finds the factors of").arg(step.name));
        if (buckle && !largeName.isEmpty())
            fault(QString("step %1: buckling with %2, which %3, is not checked yet; ccx's buckling is linear")
                      .arg(step.name, largeName, largeWhy));
        // ccx's *BUCKLE makes no contact elements (arpackbu.c; 2.23 and 2.24, checked): the
        // parts come loose, and the factors are about 1 whatever the load.
        if (buckle && !setup.contacts.empty())
            fault(QString("step %1: buckling with contact cannot be: ccx leaves the contact out of it, and its factors then mean "
                          "nothing. Mesh the solids as one where they touch, and take the contact off").arg(step.name));
        const bool frequency = step.kind == "frequency";
        if (frequency) {
            if (!largeName.isEmpty())
                fault(QString("step %1: natural frequencies with %2, which %3, are not checked yet; ccx's are linear")
                          .arg(step.name, largeName, largeWhy));
            // With the loads before it, what touches at their end stays so; without
            // them ccx leaves the parts apart, each ringing by itself.
            if (!setup.contacts.empty() && !step.preload)
                fault(QString("step %1: natural frequencies with contact need its preload: without the loads before it "
                              "ccx leaves the parts apart, each ringing by itself").arg(step.name));
            if (!setup.contacts.empty() && setup.contacts.front().mortar)
                fault(QString("step %1: natural frequencies with mortar contact stop ccx 2.23; take mortar off the contact").arg(step.name));
            // Every solid's mass counts; ccx stops without it.
            for (const auto &[group, material] : setup.assign) {
                const gf::core::Material *m = setup.material(material);
                if (m && !weighed(setup, group, *m))
                    fault(QString("step %1: natural frequencies need the mass, but material %2 has no Density")
                              .arg(step.name, m->name));
            }
        }
        if (gf::core::ofModes(step)) {
            const QString what = step.response ? "a frequency response" : "a response over time";
            if (!largeName.isEmpty())
                fault(QString("step %1: %4 with %2, which %3, cannot be: it is made of the part's modes, which "
                              "are linear").arg(step.name, largeName, largeWhy, what));
            // As for the modes alone; which ccx does it right: needsRepairs.
            if (!setup.contacts.empty() && !step.preload)
                fault(QString("step %1: %2 of parts in contact needs a static step before it, which presses them together: without one "
                              "ccx leaves them apart, each swinging by itself").arg(step.name, what));
            if (!setup.contacts.empty() && setup.contacts.front().mortar)
                fault(QString("step %1: %2 with mortar contact cannot be: ccx finds no modes with it; take mortar off the contact")
                          .arg(step.name, what));
            for (const auto &[group, material] : setup.assign) {
                const gf::core::Material *m = setup.material(material);
                if (m && !weighed(setup, group, *m))
                    fault(QString("step %1: %3 needs the mass, but material %2 has no Density")
                              .arg(step.name, m->name, what));
            }
            if (step.loads.empty())
                fault(QString("step %1: %2 needs a load, the one that shakes the part%3")
                          .arg(step.name, what, step.response ? "" : ", or a part of it moving as it starts"));
            if (setup.supports.empty() && step.supports.empty()) {
                // Its up to six free movements are modes at 0 Hz, which ccx sums as well (checked by hand).
                if (step.preload)
                    fault(QString("step %1: nothing holds the part, so it cannot stand under the loads before the shaking; hold it, or take "
                                  "those steps away").arg(step.name));
                for (const gf::core::Load &l : setup.steps.back().loads)
                    if (l.kind == gf::core::Load::Kind::Gravity)
                        fault(QString("step %1: nothing holds the part, so it stands on nothing that could shake it; give it a force or a "
                                      "pressure, or a support").arg(step.name));
                // ccx leaves it out where a frequency is 0, and only there: some of the six, not all.
                if (step.dampingLaw && step.dampingLaw->mass != 0)
                    fault(QString("step %1: nothing holds the part, and damping by its mass would hold back its movement as a whole, which "
                                  "ccx leaves out; give the damping as a share of critical").arg(step.name));
                deck += QString("** step %1: nothing holds the part: its movement as a whole is among the modes, at 0 Hz\n").arg(step.name);
            }
            for (const std::vector<gf::core::Support> *some : {&setup.supports, &step.supports})
                for (const gf::core::Support &held : *some)
                    if (!held.fixed && !held.symmetry)
                        for (const std::optional<double> &by : {held.displacement.x, held.displacement.y, held.displacement.z})
                            if (by.value_or(0) != 0)
                                fault(QString("step %1: %2 is moved by %3; %4 takes supports that hold still. Shake "
                                              "the part by a gravity load, the acceleration of what it stands on")
                                          .arg(step.name, held.group).arg(*by).arg(what));
        }
        if (step.nonlinearGeometry == false && !foamName.isEmpty())
            fault(QString("step %1: large displacements turned off, but %2 is a hyperfoam, which ccx always solves "
                          "with them on")
                      .arg(step.name, foamName));
        if (step.nonlinearGeometry == false)
            for (const gf::core::Support &held : setup.supports)
                if (held.pushesOnly)
                    fault(QString("step %1: large displacements turned off, but the elastic support %2 only pushes, and ccx would let it "
                                  "pull with them off").arg(step.name, held.group));
        const bool nlgeom = step.nonlinearGeometry.value_or(!largeName.isEmpty() || shrinking);
        if (nlgeom && !step.nonlinearGeometry && largeName.isEmpty())
            deck += QString("** step %1: large displacements (NLGEOM), turned on by itself: %2 shrinks, which can curl a thin part far\n")
                        .arg(step.name, shrinking->name);
        else if (nlgeom && !step.nonlinearGeometry)
            deck += QString("** step %1: large displacements (NLGEOM), turned on by itself: %2 %3\n")
                        .arg(step.name, largeName, largeWhy);
        // Increments given: the *STATIC data line, and room for ccx to take
        // the smallest over the whole period (it stops a step at 100
        // increments unless told; its own smallest is 1e-5 of the period).
        const gf::core::Increments &inc = step.increments;
        const bool given = inc.initial || inc.period || inc.min || inc.max;
        const double period = inc.period.value_or(1);
        QString stepLine = nlgeom ? "*STEP, NLGEOM" : wasLarge ? "*STEP, NLGEOM=NO" : "*STEP";
        QString staticLines = "*STATIC\n";
        if (given) {
            const double smallest = inc.min.value_or(1e-5 * period);
            stepLine += QString(", INC=%1").arg(static_cast<long long>(std::ceil(period / smallest)));
            QStringList fields{inpNumber(inc.initial.value_or(period)), inpNumber(period)};
            if (inc.min || inc.max)
                fields << inpNumber(smallest) << inpNumber(inc.max.value_or(period));
            staticLines += fields.join(", ") + "\n";
        }
        if (buckle) {
            // ccx's *BUCKLE (2.23, checked): the factors the step's own loads
            // are multiplied by; earlier loads are not scaled nor a preload.
            deck += QString("** step %1: buckling, %2: the factors its own loads are multiplied by to buckle%3\n")
                        .arg(step.name, step.modes == 1 ? QString("1 mode") : QString("%1 modes").arg(step.modes),
                             step.preload ? QString(", on top of the loads before it as a preload; the supports hold")
                                          : QString("; the supports hold, earlier loads are no part of it"));
            deck += QString("*STEP%1\n*BUCKLE\n%2\n").arg(step.preload ? ", PERTURBATION" : "").arg(step.modes);
        } else if (frequency) {
            // ccx's *FREQUENCY (2.23, checked): the lowest modes; without
            // PERTURBATION no load changes them.
            deck += QString("** step %1: natural frequencies, the %2; the supports hold, %3\n")
                        .arg(step.name, step.modes == 1 ? QString("lowest mode")
                                                        : QString("%1 lowest modes").arg(step.modes),
                             step.preload ? QString("with the stress the loads before it leave") : QString("loads are no part of it"));
            deck += QString("*STEP%1\n*FREQUENCY\n%2\n").arg(step.preload ? ", PERTURBATION" : "").arg(step.modes);
        } else if (impact) {
            // Explicit (2.23, checked): ccx's implicit steps stop where two parts
            // first touch. It keeps no TIME POINTS there, so each time kept ends a
            // step of its own; the motion goes on over them as in one. Two numbers
            // are asked for; the first it replaces with its own.
            const int kept = int(std::lround(step.overTime->duration / step.overTime->keepEvery));
            const QString each = inpNumber(step.overTime->duration / kept);
            goesOn = QString("*STEP, NLGEOM, INC=1000000000\n*DYNAMIC, EXPLICIT\n%1, %1\n").arg(each);
            more = kept - 1;
            deck += QString("** step %1: an impact followed for %2 s, in %3 steps so that %3 times are kept; ccx finds the steps in time\n")
                        .arg(step.name, inpNumber(step.overTime->duration), QString::number(kept))
                    + goesOn;
        } else if (gf::core::ofModes(step)) {
            // The modes first, with what holds the part; how it swings at each
            // frequency, or over time, after, as a sum of them.
            deck += QString("** step %1: the %2 lowest modes%3, for what follows to be made of\n*STEP%4\n*FREQUENCY, STORAGE=YES\n%2\n")
                        .arg(step.name, QString::number(step.modes), step.preload ? " with the stress the loads before it leave" : "", step.preload ? ", PERTURBATION" : "");
        } else if (gf::core::isHeat(step)) {
            // Uncoupled: the temperatures first, then the stress they
            // cause. The same answers as coupled where the deformation does
            // not change the heat's path (docs/heat.md).
            const QString card = heatOnly ? "*HEAT TRANSFER" : "*UNCOUPLED TEMPERATURE-DISPLACEMENT";
            if (step.overTime) {
                // ccx's steps are backward differences, true to the first
                // order, and with no longest one it lets them grow to where
                // they are 5 K in 100 off (docs/heat.md). The first a tenth:
                // what is held is held at once.
                const gf::core::OverTime &t = *step.overTime;
                deck += QString("** step %1: %2 over %3 s, in steps of at most %4 s\n*STEP, INC=1000000\n%5\n%6, %3, %7, %4\n")
                            .arg(step.name, step.kind, inpNumber(t.duration), inpNumber(t.timeStep), card,
                                 inpNumber(t.timeStep / 10), inpNumber(std::min(1e-5 * t.duration, t.timeStep / 10)));
            } else {
                deck += QString("** step %1: %2, steady%3\n*STEP\n%4, STEADY STATE\n")
                            .arg(step.name, step.kind, settled ? QString(", as in its first moment, to start from") : QString(), card);
                if (settled)
                    deck += QString("%1, %1\n").arg(inpNumber(hot->overTime->duration));
            }
        } else {
            if (&step == &steps.front() && startsEmpty(setup)) {
                // What the supports move by is this step's, not the empty one's.
                QString still;
                for (const gf::core::Support &s : setup.supports) {
                    const std::optional<double> by[3] = {s.displacement.x, s.displacement.y, s.displacement.z};
                    if (s.elastic || std::none_of(by, by + 3, [](const auto &d) { return d.value_or(0) != 0; }))
                        continue;
                    for (int d = 0; d < 3; ++d)
                        if (by[d])
                            still += QString("%1, %2, %2, 0\n").arg(inpName(s.group)).arg(d + 1);
                    movedFromStart += boundary(mesh, s.group, false, false, s.displacement, "supports");
                }
                const QString brief = inpNumber(1e-9 * period);
                deck += QString("** an empty step ahead of it, as in a deck's first step ccx loses friction from increment to increment\n"
                                "%1\n*STATIC\n%2, %2\n").arg(nlgeom ? "*STEP, NLGEOM" : "*STEP", brief)
                        + (still.isEmpty() ? QString() : "*BOUNDARY\n" + still) + "*END STEP\n";
            }
            deck += stepLine + "\n" + staticLines;
            if (shrinking && &step == &steps.front())
                deck += "*TEMPERATURE\nNALL, 1\n";
            wasLarge = nlgeom;
        }
        // What holds it: the supports and movements up to here.
        if (step.replace || &step == &steps.front()) {
            held.clear();
            for (const gf::core::Support &s : setup.supports)
                holdSupport(s);
        }
        for (const gf::core::Support &s : step.supports)
            holdSupport(s);
        for (const gf::core::Load &l : step.loads)
            if (l.kind == gf::core::Load::Kind::Displacement)
                hold(l.group, false, false, l.displacement);
        byHand = byHand || !step.raw.isEmpty();
        QString moves = step.replace ? QString() : movedFromStart;
        movedFromStart.clear();
        // ccx's OP=NEW (boundarys.f) drops the start's supports with the
        // rest, so a replacing step holds them again.
        if (step.replace)
            for (size_t i = 0; i < setup.supports.size(); ++i) {
                const gf::core::Support &s = setup.supports[i];
                if (s.elastic) {
                    if (!moves.contains("GFSPRINGS"))
                        moves += springsHeld(setup);
                    continue;
                }
                moves += boundary(mesh, s.group, s.fixed, s.symmetry, s.displacement, QString("supports[%1]").arg(i));
            }
        for (size_t i = 0; i < step.supports.size() && !resumed; ++i) {
            const gf::core::Support &s = step.supports[i];
            moves += boundary(mesh, s.group, s.fixed, s.symmetry, s.displacement,
                              QString("step %1, supports[%2]").arg(step.name).arg(i));
        }
        // Bolts keep the length they were tightened to, in the modes as in what is made of them.
        const QString tight = bolts.empty() ? QString() : QString("** every bolt held at the length it was tightened to\n*BOUNDARY, FIXED\nGFBOLTS, 1, 1\n");
        // ccx reads the two after the first and the last mode, and damps every mode by them.
        const QString byLaw = "damping by the mass and the stiffness",
                      lawCard = !step.dampingLaw ? QString()
                                                 : QString("*MODAL DAMPING, RAYLEIGH\n1, %1, %2, %3\n")
                                                       .arg(step.modes).arg(inpNumber(step.dampingLaw->mass), inpNumber(step.dampingLaw->stiffness));
        if (step.response) {
            const gf::core::ResponseRange &r = *step.response;
            deck += (moves.isEmpty() ? QString() : "*BOUNDARY\n" + moves) + tight + "*END STEP\n";
            moves.clear();
            // 3 is ccx's own bias: the points close up towards each natural
            // frequency, and each is one of them.
            const bool together = std::all_of(step.loads.begin(), step.loads.end(), [&](const auto &l) { return l.lag == step.loads.front().lag; });
            QString own;  // after the card's one line for all: ccx keeps the last it reads
            for (const auto &[mode, z] : step.dampingByMode)
                own += QString("%1, %1, %2\n").arg(mode).arg(inpNumber(z));
            deck += QString("** step %1: the loads come and go %5, from %2 to %3 Hz; %6\n"
                            "*STEP%7\n*STEADY STATE DYNAMICS\n%2, %3, %4, 3.\n%8")
                        .arg(step.name, inpNumber(r.from), inpNumber(r.to), QString::number(r.points), together ? "together" : "each by its own lag", step.dampingLaw ? byLaw : QString("damping %1 of critical").arg(inpNumber(r.damping)),
                             step.preload ? ", PERTURBATION" : "",
                             step.dampingLaw ? lawCard : QString("*MODAL DAMPING\n1, %1, %2\n").arg(step.modes).arg(inpNumber(r.damping)))
                    + own;
        }
        if (swings && !impact) {
            const gf::core::OverTime &t = *step.overTime;
            const gf::core::FittedSteps fitted = gf::core::fittedSteps(t);
            deck += (moves.isEmpty() ? QString() : "*BOUNDARY\n" + moves) + tight + "*END STEP\n";
            moves.clear();
            deck += QString("** step %1: from %5 over %2 s, in steps of %3 s, the loads straight from one to the next; %4\n"
                            "*STEP%6, INC=1000000\n*MODAL DYNAMIC\n%3, %2\n")
                        .arg(step.name, inpNumber(t.duration), inpNumber(fitted.length),
                             step.dampingLaw ? byLaw : *step.damping > 0 ? QString("damping %1 of critical").arg(inpNumber(*step.damping)) : QString("no damping"),
                             step.preload ? "standing still under the loads before it" : step.moving.empty() ? "rest" : "a speed", step.preload ? ", PERTURBATION" : "");
            deck += lawCard;
            // ccx (2.23 and 2.24, checked) lets the gravity and the pressures of
            // the steps before swing it a second time; the forces it does not.
            if (step.preload)
                gone = QString("** step %1: the loads before it hold it as it stands, and are no part of the swing\n*DLOAD, OP=NEW\n").arg(step.name);
            // A mode on no line has none.
            if (*step.damping > 0 || !step.dampingByMode.empty())
                deck += "*MODAL DAMPING\n";
            if (*step.damping > 0)
                deck += QString("1, %1, %2\n").arg(step.modes).arg(inpNumber(*step.damping));
            for (const auto &[mode, z] : step.dampingByMode)
                deck += QString("%1, %1, %2\n").arg(mode).arg(inpNumber(z));
        }
        QString cloads, dloads, films, fluxes, radiations;
        QString cavityCards;
        QStringList cavityNames;
        for (const gf::core::Load &l : step.loads)
            if (!l.cavity.isEmpty() && !cavityNames.contains(l.cavity))
                cavityNames << l.cavity;
        QString changing;  // the loads by a table, each on a card of its own that names it
        vtkDataArray *nodeIds = mesh.points.front().grid->GetPointData()->GetArray("node id");
        vtkDataArray *elementIds = mesh.points.front().grid->GetCellData()->GetArray("element id");
        auto nodeId = [&](vtkIdType p) { return nodeIds ? static_cast<long long>(nodeIds->GetTuple1(p)) : p + 1; };
        auto elementId = [&](vtkIdType c) {
            return elementIds ? static_cast<long long>(elementIds->GetTuple1(c)) : c + 1;
        };
        // A lagging load is its cosine now and, under LOAD CASE=2, less its sine a
        // quarter of a cycle on: ccx (2.23, checked) swings by F cos - F2 sin.
        // An unbalance is two forces square to its axis and to each other, the second a
        // quarter of a cycle behind, both by a table of the frequency.
        std::vector<gf::core::Load> asked;
        for (const gf::core::Load &l : step.loads) {
            asked.push_back(l);
            if (l.kind != gf::core::Load::Kind::Unbalance)
                continue;
            const Vec along{l.vector.x.value_or(0), l.vector.y.value_or(0), l.vector.z.value_or(0)};
            const double size = std::hypot(along[0], along[1], along[2]);
            const Vec axis{along[0] / size, along[1] / size, along[2] / size};
            // It starts at the one of x, y and z after the axis' largest, made square to it.
            size_t most = 0;
            for (size_t d = 1; d < 3; ++d)
                if (std::abs(axis[d]) > std::abs(axis[most]) * (1 + 1e-9))
                    most = d;
            const size_t from = (most + 1) % 3;
            Vec one{};
            for (size_t d = 0; d < 3; ++d)
                one[d] = (d == from ? 1 : 0) - axis[from] * axis[d];
            const double long_ = std::hypot(one[0], one[1], one[2]);
            for (double &d : one)
                d /= long_;
            const Vec two = cross(axis, one);
            deck += QString("** step %1: an unbalance of %2 g mm on %3 goes round (%4, %5, %6) by the right hand, from (%7, %8, %9)%10\n")
                        .arg(step.name, inpNumber(size), l.group, inpNumber(axis[0]), inpNumber(axis[1]), inpNumber(axis[2]),
                             inpNumber(one[0]), inpNumber(one[1]), inpNumber(one[2]), l.lag == 0 ? QString() : QString(", %1 degrees behind").arg(inpNumber(l.lag)));
            asked.back().vector = {size * one[0], size * one[1], size * one[2]};
            asked.push_back(asked.back());
            asked.back().vector = {size * two[0], size * two[1], size * two[2]};
            asked.back().lag += 90;
        }
        struct Part {
            int half;          // 0 now, 1 a quarter of a cycle on
            bool unbalanced;   // its size at 1 rad/s in millionths, by the square of the speed
            gf::core::Load load;
        };
        std::vector<Part> all[2];
        for (const gf::core::Load &l : asked) {
            const bool off = l.kind == gf::core::Load::Kind::Unbalance;
            const double angle = std::remainder(l.lag, 360) * std::numbers::pi / 180;
            if (l.lag != 0 && !off)
                deck += QString("** step %1: the %2 on %3 lags by %4 degrees\n")
                            .arg(step.name, l.kind == gf::core::Load::Kind::Pressure  ? QString("pressure")
                                            : l.kind == gf::core::Load::Kind::Force   ? QString("force")
                                            : l.kind == gf::core::Load::Kind::Moment  ? QString("moment")
                                                                                      : QString("shaking"),
                                 l.group.isEmpty() ? QString("every solid") : l.group, inpNumber(l.lag));
            for (const auto &[half, share] : {std::pair{0, l.lag == 0 ? 1.0 : std::cos(angle)}, {1, l.lag == 0 ? 0.0 : -std::sin(angle)}}) {
                if (std::abs(share) < 1e-12)
                    continue;
                gf::core::Load part = l;
                part.pressure *= share;
                for (std::optional<double> *d : {&part.vector.x, &part.vector.y, &part.vector.z})
                    if (*d && share != 1)
                        **d *= share;
                if (off)
                    part.kind = gf::core::Load::Kind::Force;
                all[size_t(half)].push_back({half, off, part});
            }
        }
        all[0].insert(all[0].end(), all[1].begin(), all[1].end());
        const std::vector<Part> &pieces = all[0];
        // Loads by tables are gathered first: where they meet, ccx takes only one.
        const bool gathered = swings || std::any_of(pieces.begin(), pieces.end(), [](const Part &p) { return p.unbalanced || !p.load.share.points.empty(); });
        deck += gone;
        QString cloadsLater, dloadsLater;
        QString cloadsNow, dloadsNow;  // set aside when the later half begins
        bool later = false;
        for (size_t number = 1; const auto &[half, unbalanced, whatever] : pieces) {
            if (half == 1 && !later) {
                later = true;
                cloadsNow = std::exchange(cloads, {});
                dloadsNow = std::exchange(dloads, {});
            }
            using Kind = gf::core::Load::Kind;
            gf::core::Load l = whatever;
            const bool byT = !l.temperatures.points.empty(), byH = !l.heats.points.empty();
            const QString ofT = byT ? QString(", AMPLITUDE=T%1").arg(number) : QString();
            const QString ofH = byH ? QString(", %1AMPLITUDE=H%2").arg(l.kind == Kind::Film ? "FILM " : "").arg(number) : QString();
            ++number;
            if (resumed && !gf::core::isHeat(l.kind))
                continue;
            if (byT)
                l.temperature = 1;
            if (byH)
                l.heat = 1;
            QString &fluxCard = byH ? changing : fluxes;
            QString &filmCard = byT || byH ? changing : films;
            if (l.kind == Kind::Film && (byT || byH))
                changing += "*FILM" + ofT + ofH + "\n";
            QString &radiationCard = byT ? changing : radiations;
            if (l.kind == Kind::Radiation && byT)
                changing += "*RADIATE" + ofT + "\n";
            if ((l.kind == Kind::HeatFlux || l.kind == Kind::HeatSource) && byH)
                changing += "*DFLUX" + ofH + "\n";
            if ((l.kind == Kind::Pressure || l.kind == Kind::Force || l.kind == Kind::Moment || l.kind == Kind::HeatFlux || l.kind == Kind::Film
                 || l.kind == Kind::Radiation)
                && outerFaces(mesh, setup, sides, l.group, &byNodes).empty())
                fault(QString("step %1: group \"%2\" has no face on the outside of the mesh for the load to act on")
                          .arg(step.name, l.group));
            // Some of its faces inside, between two solids: the load went on
            // the others alone, with no word (review 2026-12-26).
            if (const gf::core::Group *g = setup.group(l.group);
                g && !sides.empty()
                && (l.kind == Kind::Pressure || l.kind == Kind::Force || l.kind == Kind::HeatFlux || l.kind == Kind::Film)) {
                std::set<int> outside;
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                    if (const auto at = sides.find(gf::core::sideKey(f.corners)); at != sides.end())
                        outside.insert(at->second);
                for (int f : g->faces)
                    if (!outside.empty() && !outside.count(f))
                        fault(QString("step %1: group \"%2\": face %3 is inside the part, between two solids, where a "
                                      "load does not act; take it out of the group")
                                  .arg(step.name, l.group)
                                  .arg(f));
            }
            if (l.kind == Kind::Bolt) {
                for (const Bolt &b : bolts)
                    if (b.group == l.group) {
                        deck += QString("** step %1: bolt %2 tightened to %3\n").arg(step.name, b.name, inpNumber(b.force));
                        cloads += QString("%1, 1, %2\n").arg(b.length).arg(inpNumber(b.force));
                    }
            } else if (l.kind == Kind::Displacement) {
                moves += boundary(mesh, l.group, false, false, l.displacement, "step " + step.name);
            } else if (l.kind == Kind::Temperature) {
                (byT ? changing : moves) += (byT ? "*BOUNDARY" + ofT + "\n" : QString())
                                            + QString("%1, 11, 11, %2\n").arg(inpName(l.group), inpNumber(l.temperature));
            } else if (l.kind == Kind::Film) {
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                    filmCard += QString("%1, F%2, %3, %4\n")
                                 .arg(elementId(f.cell))
                                 .arg(f.side)
                                 .arg(inpNumber(l.temperature), inpNumber(l.heat));
            } else if (l.kind == Kind::Radiation && !l.cavity.isEmpty()) {
                // ccx reads a cavity's name as a number. Closed, its faces see
                // nothing past the others: the temperature there means nothing.
                const int cavity = int(cavityNames.indexOf(l.cavity)) + 1;
                deck += QString("** step %1: %2 radiates, emissivity %3, in cavity %4 (%5), %6\n")
                            .arg(step.name, l.group, inpNumber(l.heat), QString::number(cavity),
                                 l.cavity, l.closed ? QString("closed") : QString("open to %1").arg(inpNumber(l.temperature)));
                cavityCards += QString("*RADIATE, CAVITY=%1\n").arg(cavity);
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                    cavityCards += QString("%1, R%2CR, %3, %4\n")
                                       .arg(elementId(f.cell))
                                       .arg(f.side)
                                       .arg(inpNumber(l.closed ? hot->startTemperature : l.temperature), inpNumber(l.heat));
            } else if (l.kind == Kind::Radiation) {
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                    radiationCard += QString("%1, R%2, %3, %4\n")
                                         .arg(elementId(f.cell))
                                         .arg(f.side)
                                         .arg(inpNumber(l.temperature), inpNumber(l.heat));
            } else if (l.kind == Kind::HeatFlux) {
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                    fluxCard += QString("%1, S%2, %3\n").arg(elementId(f.cell)).arg(f.side).arg(inpNumber(l.heat));
            } else if (l.kind == Kind::HeatSource) {
                double heat = l.heat;
                if (l.total) {
                    // A power, spread evenly over the volume of its solids.
                    const double volume = volumeOf(mesh, l.group);
                    if (!(volume > 0))
                        fault(QString("step %1: group \"%2\" has no solid in the mesh to make heat in")
                                  .arg(step.name, l.group));
                    heat = l.heat / volume;
                    deck += QString("** step %1: %2 in all made in %3, over its volume of %4\n")
                                .arg(step.name, byH ? QString("what its table says") : inpNumber(l.heat),
                                     l.group.isEmpty() ? QString("every solid") : l.group, QString::number(volume, 'g', 6));
                }
                fluxCard += QString("%1, BF, %2\n")
                              .arg(l.group.isEmpty() ? QString("EALL") : inpName(l.group), inpNumber(heat));
            } else if (l.kind == Kind::Pressure) {
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes)) {
                    if (gathered) {
                        pressuresHere[half][{elementId(f.cell), f.side}].push_back({number - 2, l.pressure});
                        continue;
                    }
                    dloads += QString("%1, P%2, %3\n").arg(elementId(f.cell)).arg(f.side).arg(inpNumber(l.pressure));
                    pressed[l.group][{elementId(f.cell), f.side}] += l.pressure;
                }
            } else if (l.kind == Kind::Force) {
                // Each node's share of each face it is on (outerFaces: a
                // quadratic triangle's corners take none, an 8-node
                // quadrilateral's take less than none), over the whole area.
                std::map<vtkIdType, double> weight;
                double total = 0;
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes)) {
                    for (const auto &[p, share] : f.shares)
                        weight[p] += share;
                    total += f.area;
                }
                std::map<long long, vtkIdType> byId;
                for (const auto &[p, w] : weight)
                    byId[nodeId(p)] = p;
                std::optional<double> by[3] = {l.vector.x, l.vector.y, l.vector.z};
                // Through a point it also turns the faces, and is whole: the
                // directions not pieces are 0, and an earlier one's are over.
                std::map<vtkIdType, Vec> turns;
                if (l.at) {
                    // What the force spread evenly makes about the point,
                    // node by node, taken off again.
                    vtkUnstructuredGrid *grid = mesh.points.front().grid;
                    Vec moment{};
                    for (const auto &[p, w] : weight) {
                        Vec arm;
                        grid->GetPoint(p, arm.data());
                        for (size_t d = 0; d < 3; ++d)
                            arm[d] -= (*l.at)[d];
                        const Vec its = cross(arm, {by[0].value_or(0) * w / total, by[1].value_or(0) * w / total, by[2].value_or(0) * w / total});
                        for (size_t d = 0; d < 3; ++d)
                            moment[d] -= its[d];
                    }
                    turns = turned(grid, outerFaces(mesh, setup, sides, l.group, &byNodes), moment);
                    for (const auto &[p, f] : turns)
                        byId[nodeId(p)] = p;  // corners too, which an even load gives nothing
                    for (std::optional<double> &d : by)
                        d = d.value_or(0);
                    deck += QString("** step %1: the force on %2 acts through (%3, %4, %5): spread evenly, and as the moment that makes "
                                    "about their middle\n")
                                .arg(step.name, l.group, inpNumber((*l.at)[0]), inpNumber((*l.at)[1]), inpNumber((*l.at)[2]));
                }
                const bool whole = l.at || wasThrough.count(l.group);
                if (whole)
                    for (const auto &[at, share] : acting[l.group])
                        set[l.group].insert({at, 0});
                if (l.at)
                    wasThrough.insert(l.group);
                else
                    wasThrough.erase(l.group);
                for (const auto &[id, p] : byId)
                    for (int d = 0; d < 3; ++d) {
                        const double more = l.at ? turns[p][size_t(d)] : 0;
                        // The group's force is this one now: what an earlier step gave it in
                        // a direction not said here ends (0), as it does in one said to be 0.
                        if (by[d].value_or(0) != 0 || more != 0 || acting[l.group].count({id, d + 1})) {
                            const double share = by[d].value_or(0) * weight[p] / total + more;
                            if (gathered) {
                                forcesHere[half][{id, d + 1}].push_back({number - 2, share});
                                continue;
                            }
                            cloads += QString("%1, %2, %3\n").arg(id).arg(d + 1).arg(inpNumber(share));
                            set[l.group][{id, d + 1}] += share;
                        }
                    }
                if (whole)
                    for (const auto &[at, share] : set[l.group])
                        if (share == 0)
                            cloads += QString("%1, %2, 0\n").arg(at.first).arg(at.second);
            } else if (l.kind == Kind::Moment) {
                const Vec moment{l.vector.x.value_or(0), l.vector.y.value_or(0), l.vector.z.value_or(0)};
                deck += QString("** step %1: %2 turned by a moment of (%3, %4, %5) about their middle\n")
                            .arg(step.name, l.group, inpNumber(moment[0]), inpNumber(moment[1]), inpNumber(moment[2]));
                const std::map<vtkIdType, Vec> turns =
                    turned(mesh.points.front().grid, outerFaces(mesh, setup, sides, l.group, &byNodes), moment);
                double most = 0;
                for (const auto &[p, f] : turns)
                    for (double d : f)
                        most = std::max(most, std::abs(d));
                // Apart from the group's force: either may change alone.
                const QString its = l.group + "\n moment";
                std::map<long long, Vec> byId;
                for (const auto &[p, f] : turns)
                    byId[nodeId(p)] = f;
                for (const auto &[id, f] : byId)
                    for (int d = 0; d < 3; ++d) {
                        const double share = std::abs(f[size_t(d)]) > 1e-12 * most ? f[size_t(d)] : 0;
                        if (share == 0 && !acting[its].count({id, d + 1}))
                            continue;
                        if (gathered) {
                            forcesHere[half][{id, d + 1}].push_back({number - 2, share});
                            continue;
                        }
                        cloads += QString("%1, %2, %3\n").arg(id).arg(d + 1).arg(inpNumber(share));
                        set[its][{id, d + 1}] += share;
                    }
            } else if (l.kind == Kind::Spin) {
                needDensity(l.group, "a spin");
                const QString on = l.group.isEmpty() ? QString("EALL") : inpName(l.group);
                const double omega = l.rpm * std::numbers::pi / 30;
                const Vec axis{l.vector.x.value_or(0), l.vector.y.value_or(0), l.vector.z.value_or(0)};
                const double size = std::hypot(axis[0], axis[1], axis[2]);
                QString about;
                for (double v : *l.at)
                    about += ", " + inpNumber(v);
                for (double v : axis)
                    about += ", " + inpNumber(v / size);
                deck += QString("** step %1: %2 spins at %3 rpm, %4 rad/s; ccx takes its square\n")
                            .arg(step.name, l.group.isEmpty() ? QString("every solid") : l.group, inpNumber(l.rpm), QString::number(omega, 'g', 8));
                // About another axis ccx would add it to the earlier step's.
                if (const auto was = spinning.find(on); !step.replace && was != spinning.end() && was->second != about)
                    dloads += QString("%1, CENTRIF, 0%2\n").arg(on, was->second);
                spinning[on] = about;
                dloads += QString("%1, CENTRIF, %2%3\n").arg(on, inpNumber(omega * omega), about);
            } else {
                const double x = l.vector.x.value_or(0), y = l.vector.y.value_or(0), z = l.vector.z.value_or(0);
                const double size = std::sqrt(x * x + y * y + z * z);
                if (size == 0)
                    fault(QString("step %1: gravity of size 0").arg(step.name));
                needDensity(l.group, "gravity");
                const QString on = l.group.isEmpty() ? QString("EALL") : inpName(l.group);
                if (gathered) {
                    const auto same = std::find_if(pulls[half].begin(), pulls[half].end(), [&](const Pull &p) {
                        return p.on == on && std::abs((p.way[0] * x + p.way[1] * y + p.way[2] * z) / size - 1) < 1e-9;
                    });
                    if (same != pulls[half].end())
                        same->parts.push_back({number - 2, size});
                    else
                        pulls[half].push_back({on, {x / size, y / size, z / size}, {{number - 2, size}}});
                    continue;
                }
                auto gravity = [&](double g, const std::array<double, 3> &along) {
                    dloads += QString("%1, GRAV, %2, %3, %4, %5\n")
                                  .arg(on, inpNumber(g), inpNumber(along[0]), inpNumber(along[1]), inpNumber(along[2]));
                };
                const std::array<double, 3> along{x / size, y / size, z / size};
                // An earlier step's in another direction ends first.
                if (const auto before = pulling.find(l.group); before != pulling.end() && !buckle) {
                    for (const std::array<double, 3> &was : before->second)
                        if (std::abs(was[0] * along[0] + was[1] * along[1] + was[2] * along[2] - 1) > 1e-10) {
                            gravity(0, was);
                            deck += QString("** step %1: the gravity of an earlier step, in another direction, ends "
                                            "here\n")
                                        .arg(step.name);
                        }
                    pulling.erase(before);
                }
                gravity(size, along);
                pulled[l.group].push_back(along);
            }
        }
        if (later) {
            cloadsLater = std::exchange(cloads, cloadsNow);
            dloadsLater = std::exchange(dloads, dloadsNow);
        }
        if (gathered) {
            QString tables;
            QStringList said;  // cards with a table, in the order they are first used
            std::map<QString, QString> cards;
            // Which loads, and in what proportion, in billionths of the largest there.
            std::map<std::vector<std::pair<size_t, long long>>, QString> together;
            using Rows = std::vector<std::array<double, 2>>;
            // 1 g mm is 1e-6 t mm and 1e-6 kg m: newtons either way. ccx goes straight from
            // one row to the next: a hundredth apart, a square is held to 3 in 100000.
            Rows square;
            if (step.response) {
                const gf::core::ResponseRange &r = *step.response;
                const int rows = int(std::ceil(std::log(r.to / r.from) / std::log(1.01)));
                for (int k = 0; k <= rows; ++k) {
                    const double hz = k == rows ? r.to : r.from * std::pow(r.to / r.from, double(k) / rows);
                    square.push_back({hz, 1e-6 * std::pow(2 * std::numbers::pi * hz, 2)});
                }
            }
            std::vector<Rows> rows;  // each load's table; none: all of it, always
            for (const Part &p : pieces)
                rows.push_back(impact && p.load.share.points.empty() ? Rows{{0, 1}, {step.overTime->duration, 1}} : p.unbalanced ? square : p.load.share.points.empty() ? Rows{}
                               : step.response ? p.load.share.points : gf::core::unrolled(p.load.share, step.overTime->duration));
            auto nameOf = [&](size_t k) { return rows[k].empty() ? QString() : pieces[k].unbalanced ? QString("UNBALANCE") : QString("L%1").arg(k + 1); };
            auto write = [&](const QString &name, const Rows &points) {
                tables += "*AMPLITUDE, NAME=" + name + (impact ? ", TIME=TOTAL TIME\n" : "\n");  // its steps go on
                for (const auto &[at, share] : points)
                    tables += QString("%1, %2\n").arg(inpNumber(at), inpNumber(share));
            };
            QStringList written;
            for (size_t k = 0; k < pieces.size(); ++k)
                if (const QString name = nameOf(k); !name.isEmpty() && !written.contains(name)) {
                    write(name, rows[k]);
                    written << name;
                }
            // The size to write, and the card for it: a load's own table, none
            // for one that acts at once and stays, or the sum's.
            auto put = [&](const QString &card, const Parts &parts, const std::function<QString(double)> &line) {
                double sum = 0, largest = 0;
                bool alike = true;
                for (const auto &[k, size] : parts) {
                    alike = alike && rows[k] == rows[parts.front().first];
                    sum += size;
                    if (std::abs(size) > std::abs(largest))
                        largest = size;
                }
                QString by = nameOf(parts.front().first);
                if (!alike && largest == 0)
                    return;
                if (!alike) {
                    sum = largest;
                    std::vector<std::pair<size_t, long long>> which;
                    for (const auto &[k, size] : parts)
                        which.push_back({k, std::llround(size / largest * 1e9)});
                    QString &name = together[which];
                    if (name.isEmpty()) {
                        name = QString("SUM%1").arg(together.size());
                        std::set<double> places;
                        if (swings)
                            places.insert(0);
                        for (const auto &[k, size] : parts)
                            for (const auto &[at, share] : rows[k])
                                places.insert(at);
                        const double whole = *places.rbegin();
                        Rows points;
                        for (double at : places) {
                            if (!points.empty() && at - points.back()[0] < 1e-9 * whole)
                                continue;  // one time, told twice with a rounding between
                            double value = 0;
                            for (const auto &[k, size] : parts)
                                value += size / largest * gf::core::valueOverTime({rows[k], false}, rows[k].empty() ? at : std::max(at, rows[k].front()[0]), 1);
                            points.push_back({at, value});
                        }
                        if (points.size() < 2)
                            points.push_back({step.overTime->duration, points[0][1]});
                        write(name, points);
                    }
                    by = name;
                }
                const QString head = by.isEmpty() ? card : card + ", AMPLITUDE=" + by;
                if (!cards.count(head))
                    said << head;
                cards[head] += line(sum);
            };
            for (int half = 0; half < 2; ++half) {
                const QString of = half == 0 ? QString() : QString(", LOAD CASE=2");
                for (const auto &[at, parts] : forcesHere[half])
                    put("*CLOAD" + of, parts, [&](double size) { return QString("%1, %2, %3\n").arg(at.first).arg(at.second).arg(inpNumber(size)); });
                for (const auto &[at, parts] : pressuresHere[half])
                    put("*DLOAD" + of, parts, [&](double size) { return QString("%1, P%2, %3\n").arg(at.first).arg(at.second).arg(inpNumber(size)); });
                for (const Pull &p : pulls[half])
                    put("*DLOAD" + of, p.parts, [&](double size) {
                        return QString("%1, GRAV, %2, %3, %4, %5\n")
                            .arg(p.on, inpNumber(size), inpNumber(p.way[0]), inpNumber(p.way[1]), inpNumber(p.way[2]));
                    });
            }
            for (const QString &head : said)
                deck += head + "\n" + cards[head];
            if (!together.empty())
                tables += QString("** SUM: where loads with tables of their own meet, which ccx takes only as one, their sum\n");
            deck.insert(modelEnds, tables);
        }
        // A buckling step's forces are its own, scaled alone; no step is
        // after it.
        if (!buckle) {
            for (const auto &[group, forces] : set)
                for (const auto &[at, share] : forces)
                    acting[group].erase(at);  // the group's new force, not the old
            NodeForces again;
            for (const auto &[group, forces] : set)
                for (const auto &[at, share] : forces)
                    for (const auto &[other, held] : acting)
                        if (const auto kept = held.find(at); kept != held.end())
                            again[at] = 0;
            for (auto &[at, sum] : again)
                for (const auto &[other, held] : acting)
                    if (const auto kept = held.find(at); kept != held.end())
                        sum += kept->second;
            for (const auto &[at, sum] : again)
                cloads += QString("%1, %2, %3\n").arg(at.first).arg(at.second).arg(inpNumber(sum));
            if (!again.empty())
                deck += QString("** step %1: at %2 of its nodes' directions the force of an earlier step is written "
                                "again, which ccx would drop\n")
                            .arg(step.name, QString::number(again.size()));
            for (const auto &[group, forces] : set)
                for (const auto &[at, share] : forces)
                    acting[group][at] = share;
        }
        if (!buckle) {
            // The pressures of other groups on a side this step presses.
            for (const auto &[group, sides] : pressed)
                pressing.erase(group);  // the group's new pressure, not the old
            SidePressures again;
            for (const auto &[group, sides] : pressed)
                for (const auto &[at, p] : sides)
                    for (const auto &[other, held] : pressing)
                        if (held.count(at))
                            again[at] = 0;
            for (auto &[at, sum] : again)
                for (const auto &[other, held] : pressing)
                    if (const auto kept = held.find(at); kept != held.end())
                        sum += kept->second;
            for (const auto &[at, sum] : again)
                dloads += QString("%1, P%2, %3\n").arg(at.first).arg(at.second).arg(inpNumber(sum));
            if (!again.empty())
                deck += QString("** step %1: on %2 of its element sides the pressure of an earlier step is written "
                                "again, which ccx would drop\n")
                            .arg(step.name, QString::number(again.size()));
            for (const auto &[group, sides] : pressed)
                pressing[group] = sides;
            for (const auto &[group, along] : pulled)
                pulling[group] = along;
        }
        // A replacing step writes each card, empty or not, with OP=NEW: on
        // the step's first card of its kind, the only one ccx reads it on.
        const QString op = step.replace ? ", OP=NEW" : "";
        // The force that tightened is taken off as the length is held: what
        // the bolt pulls with is then the joint's to say.
        const bool holds = !bolts.empty() && !first;
        if (holds && step.kind != "frequency")
            for (const Bolt &b : bolts)
                cloads += QString("%1, 1, 0\n").arg(b.length);
        first = false;
        if (step.replace || !moves.isEmpty())
            deck += "*BOUNDARY" + op + "\n" + moves;
        if (holds && gf::core::ofModes(step))
            // No more by the shaking: held as before, ccx takes the length itself for a swing.
            deck += "*BOUNDARY\nGFBOLTS, 1, 1, 0\n";
        else if (holds)
            deck += QString("** step %1: every bolt held at the length it was tightened to\n*BOUNDARY, FIXED\nGFBOLTS, 1, 1\n").arg(step.name);
        if (step.replace || !cloads.isEmpty())
            deck += "*CLOAD" + op + "\n" + cloads;
        if (step.replace || !dloads.isEmpty())
            deck += "*DLOAD" + op + "\n" + dloads;
        if (!cloadsLater.isEmpty())
            deck += "*CLOAD, LOAD CASE=2\n" + cloadsLater;
        if (!dloadsLater.isEmpty())
            deck += "*DLOAD, LOAD CASE=2\n" + dloadsLater;
        if (!cavityNames.isEmpty())
            deck += "** what the faces of cavities see of each other: written by ccx (this deck with WRITE ONLY for READ), then\n"
                    "** fitted by GridForge so that what one face gives another is what that one takes\n"
                    "*VIEWFACTOR, READ\n";
        QString heats = (films.isEmpty() ? QString() : "*FILM\n" + films)
                        + (radiations.isEmpty() ? QString() : "*RADIATE\n" + radiations) + cavityCards
                        + (fluxes.isEmpty() ? QString() : "*DFLUX\n" + fluxes) + changing;
        // The steady state's own dropped: on the first card of each kind.
        if (resumed)
            for (const char *card : {"*FILM", "*RADIATE", "*DFLUX"})
                if (const qsizetype at = heats.indexOf(card); at >= 0)
                    heats.insert(at + qsizetype(std::strlen(card)), ", OP=NEW");
        deck += heats;
        QStringList node, element;
        bool contactOut = false;
        for (const QString &o : step.output) {
            if (o == "contact") {
                // The gap and the pressure, at the dependent side's nodes.
                if (setup.contacts.empty())
                    fault(QString("step %1: output \"contact\" asks for contact results, and the set-up has no "
                                  "contact")
                              .arg(step.name));
                if (heatOnly)
                    fault(QString("step %1: output \"contact\" is the gap and the pressure; a heat step moves nothing").arg(step.name));
                contactOut = true;
                continue;
            }
            const auto it = outputs.find(o);
            if (it == outputs.end())
                fault(QString("step %1: output \"%2\" is not one of displacement, reaction, stress, strain, "
                              "plastic strain, velocity, stress error, stress in material axes, contact, temperature, heat flux, heat flow")
                          .arg(step.name, o));
            const bool ofHeat = o == "temperature" || o == "heat flux" || o == "heat flow";
            if (ofHeat && !hot)
                fault(QString("step %1: output \"%2\" is a heat or a thermal stress step's").arg(step.name, o));
            if (gf::core::ofModes(step) && o != "displacement" && o != "stress" && o != "reaction")
                fault(QString("step %1: output \"%2\"; a %3 gives displacement, reaction and stress").arg(step.name, o, step.kind));
            if (!ofHeat && heatOnly)
                fault(QString("step %1: output \"%2\"; a heat step gives temperature, heat flux and heat flow")
                          .arg(step.name, o));
            if (QStringList &list = it->second.first ? node : element; !list.contains(it->second.second))
                list << it->second.second;
        }
        // Limits are held against the stress.
        if ((step.kind == "static" || step.kind == "thermal stress") && gf::core::hasLimits(setup) && !element.contains("S"))
            element << "S";
        // What GridForge tells of an impact needs how fast its nodes go.
        if (impact && !node.contains("V"))
            node << "V";
        if (impact && !largeName.isEmpty() && !element.contains("PEEQ"))
            element << "PEEQ";  // where it dents for good
        if (anyTears)
            element << "DUCT";  // how near to tearing
        const qsizetype outputsFrom = deck.size();
        const QString when = impact          ? QString(", FREQUENCY=1000000000")
                             : swings        ? QString(", FREQUENCY=%1").arg(gf::core::fittedSteps(*step.overTime).perKept)
                             : step.overTime ? QString(", TIME POINTS=KEPT")
                                             : QString();
        if (!node.isEmpty())
            deck += "*NODE FILE" + when + "\n" + node.join(", ") + "\n";
        if (!element.isEmpty())
            deck += "*EL FILE" + when + "\n" + element.join(", ") + "\n";
        if (step.output.contains(gf::core::kStressByLayer))
            deck += "*EL PRINT, ELSET=EALL, GLOBAL=YES" + when + "\nS\n";
        // ccx counts a thermal stress step over time as dynamic and wants its
        // energies set up from the first step ("energy output requests, if any,
        // must be specified in the first step"): one asked for does it.
        if (settled && !resumed && !heatOnly)
            deck += "*EL PRINT, ELSET=EALL, TOTALS=ONLY\nELSE\n";
        const bool parts = std::any_of(setup.contacts.begin(), setup.contacts.end(), [](const auto &c) { return !c.tied; });
        if (contactOut && (parts || !impact))
            deck += "*CONTACT FILE" + (impact ? when : QString()) + "\nCDIS, CSTR\n";
        if (impact) {
            // Each pair once: how hard it presses, and how much the parts move.
            for (const gf::core::Contact &c : setup.contacts)
                if (!c.tied)
                    deck += QString("*CONTACT PRINT, SLAVE=%1, MASTER=%2, FREQUENCY=1000000000\nCF\n").arg(inpName(c.dependent), inpName(c.independent));
            deck += "*EL PRINT, ELSET=EALL, TOTALS=ONLY, FREQUENCY=1000000000\nELKE\n";
            // A line for each element still there: what has none has torn.
            for (const auto &[group, material] : setup.assign)
                if (const gf::core::Material *m = setup.material(material); m && m->tears)
                    deck += QString("*EL PRINT, ELSET=%1, FREQUENCY=1000000000\nEVOL\n").arg(inpName(group));
        }
        if (!bolts.empty() && step.kind != "frequency" && !gf::core::ofModes(step))
            deck += "*NODE PRINT, NSET=GFBOLTS\nU, RF\n";
        if (!step.raw.isEmpty())
            deck += "** given by hand in the study:\n" + step.raw.join('\n') + "\n";
        const QString outputsAsked = deck.mid(outputsFrom);
        // Not of a free part's natural frequencies or swing, or of one that
        // flies, which are asked for as they are; nor where contact, bolts, or
        // lines given by hand, may hold it.
        if (!heatOnly && !frequency && !impact && !gf::core::ofModes(step) && !byHand
            && ((setup.contacts.empty() && bolts.empty()) || held.empty()))
            if (const QString free = freeToMove(mesh.points.front().grid, held); !free.isEmpty())
                fault(QString("step %1: the part is not held: %2. Add a support, or a symmetry plane, that stops it")
                          .arg(step.name, free));
        deck += "*END STEP\n";
        for (int k = 0; k < more; ++k)
            deck += goesOn + outputsAsked + "*END STEP\n";
    }
    if (byNodes)
        text += "** faces of groups taken from their nodes: the mesh does not say which face each side is on\n";
    return text + deck;
}

} // namespace

bool startsEmpty(const gf::core::Setup &setup)
{
    return !setup.steps.empty() && setup.steps.front().kind == "static"
           && std::any_of(setup.contacts.begin(), setup.contacts.end(),
                          [](const gf::core::Contact &c) { return c.friction.value_or(0) > 0 && !c.tied && !c.mortar; });
}

QString needsRepairs(const gf::core::Setup &setup)
{
    const QString ships = QString(" needs the CalculiX that GridForge ships, with its repairs: the released one ");
    for (const gf::core::AnalysisStep &step : setup.steps) {
        if (gf::core::ofModes(step) && (!setup.contacts.empty() || gf::core::tightensBolts(setup)))
            return QString("step %1: shaking parts in contact, or bolted,").arg(step.name) + ships + "gives wrong answers there without a word";
        for (const auto &[group, material] : setup.assign)
            if (const gf::core::Material *m = setup.material(material); m && m->tears && (step.kind == gf::core::kImpact || step.kind == "static"))
                return QString("step %1: %2, which tears,").arg(step.name, group) + ships + "may stop in the middle, or give the law to another part";
    }
    return {};
}

QString analysisInp(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const QString &meshFile,
                    QString *error, const std::vector<Bolt> &bolts)
{
    try {
        QString text = write(setup, mesh, meshFile, bolts);
        if (error)
            error->clear();
        return text;
    } catch (const Fault &f) {
        if (error)
            *error = f.text;
        return {};
    }
}

std::vector<Side> sidesOf(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const QString &group, QString *error)
{
    const std::map<gf::core::SideKey, int> sides = gf::core::sideFaces(mesh.points.front().grid);
    bool byNodes = false;
    std::vector<Side> out;
    std::set<int> outside;
    for (const OuterFace &f : outerFaces(mesh, setup, sides, group, &byNodes)) {
        out.push_back({f.corners, f.middles});
        if (const auto at = sides.find(gf::core::sideKey(f.corners)); at != sides.end())
            outside.insert(at->second);
    }
    if (out.empty())
        *error = QString("group \"%1\" has no face on the outside of the mesh for the load to act on").arg(group);
    if (const gf::core::Group *g = setup.group(group); g && !outside.empty())
        for (int f : g->faces)
            if (!outside.count(f)) {
                *error = QString("group \"%1\": face %2 is inside the part, between two solids, where a load does not act; take it out of "
                                 "the group").arg(group).arg(f);
                return {};
            }
    return out;
}

int planeAxisOf(const gf::core::ResultsSeries &mesh, const QString &group) { return planeAxis(mesh, group); }

std::map<vtkIdType, std::array<double, 3>> forcesOf(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh,
                                                    const gf::core::Load &load, QString *error)
{
    using Kind = gf::core::Load::Kind;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const Vec by{load.vector.x.value_or(0), load.vector.y.value_or(0), load.vector.z.value_or(0)};
    std::map<vtkIdType, Vec> out;
    auto add = [&out](const std::map<vtkIdType, Vec> &more) {
        for (const auto &[p, f] : more)
            for (size_t d = 0; d < 3; ++d)
                out[p][d] += f[d];
    };
    if (load.kind == Kind::Gravity) {
        std::vector<char> in(size_t(grid->GetNumberOfCells()), 0);
        for (vtkIdType c : cellsOf(mesh, load.group))
            in[size_t(c)] = 1;
        for (const auto &[group, name] : setup.assign) {
            const gf::core::Material *m = setup.material(name);
            for (vtkIdType c : cellsOf(mesh, group)) {
                if (!in[size_t(c)])
                    continue;
                in[size_t(c)] = 0;  // once, whatever groups it is in
                if (!m || !m->values.count("Density")) {
                    *error = QString("material %1: no Density, which gravity needs").arg(name);
                    return {};
                }
                for (const GaussPoint &p : pointsOf(grid, c))
                    for (const auto &[node, share] : p.shape)
                        for (size_t d = 0; d < 3; ++d)
                            out[node][d] += m->values.at("Density") * p.size * share * by[d];
            }
        }
        return out;
    }
    if (sidesOf(setup, mesh, load.group, error).empty())
        return {};
    bool byNodes = false;
    const std::vector<OuterFace> faces = outerFaces(mesh, setup, gf::core::sideFaces(grid), load.group, &byNodes);
    if (load.kind == Kind::Moment)
        return turned(grid, faces, by);
    double total = 0;
    for (const OuterFace &f : faces)
        total += f.area;
    for (const OuterFace &f : faces)
        for (const auto &[p, share] : f.shares)
            for (size_t d = 0; d < 3; ++d)
                out[p][d] += by[d] * share / total;
    if (load.at) {  // what it makes about the point it acts through, taken off again
        Vec moment{};
        for (const auto &[p, f] : out) {
            Vec arm;
            grid->GetPoint(p, arm.data());
            for (size_t d = 0; d < 3; ++d)
                arm[d] -= (*load.at)[d];
            const Vec its = cross(arm, f);
            for (size_t d = 0; d < 3; ++d)
                moment[d] -= its[d];
        }
        add(turned(grid, faces, moment));
    }
    return out;
}

std::optional<double> balancedTemperature(const gf::core::Setup &setup, const gf::core::AnalysisStep &step,
                                          const gf::core::ResultsSeries &mesh)
{
    using Kind = gf::core::Load::Kind;
    // Held somewhere, that is what it settles about.
    if (std::any_of(step.loads.begin(), step.loads.end(), [](const gf::core::Load &l) { return l.kind == Kind::Temperature; }))
        return std::nullopt;
    const size_t nodes = size_t(mesh.points.front().grid->GetNumberOfPoints());
    // The heat in with the part all at T: a - b T - c T^4, from three of them.
    auto in = [&](double t) {
        const std::vector<double> each = heatAtNodes(setup, step, mesh, std::vector<double>(nodes, t));
        return std::accumulate(each.begin(), each.end(), 0.0);
    };
    const double a = in(0), low = (a - in(100)) / 100, high = (a - in(1000)) / 1000;
    const double c = (high - low) / (1e9 - 1e6), b = low - c * 1e6;
    if (!(a > 0) || !(low > 0))
        return std::nullopt;
    double least = 0, most = 1;
    auto left = [&](double t) { return a - b * t - c * t * t * t * t; };
    while (left(most) > 0 && most < 1e6)
        most *= 2;
    for (int k = 0; k < 60; ++k)
        (left((least + most) / 2) > 0 ? least : most) = (least + most) / 2;
    return std::max(1.0, std::round(most));  // a start, said shortly
}

namespace {

using Swing = std::array<std::complex<double>, 3>;  // x cos(wt) - y sin(wt), as ccx's halves; over time, x alone

// The groups held still, each once; *all false where something else holds the part too.
QStringList heldGroups(const gf::core::Setup &setup, const gf::core::AnalysisStep &step, const gf::core::ResultsSeries &mesh, bool *all)
{
    QStringList groups;
    *all = true;
    for (const auto *list : {&setup.supports, &step.supports})
        for (const gf::core::Support &s : *list) {
            if (s.elastic)
                continue;  // its springs' force is another matter: Springs
            if (!find(mesh, s.group, true))
                *all = false;
            else if (!groups.contains(s.group))
                groups << s.group;
        }
    return groups;
}

// A node's value in ccx's one or two fields.
struct Halves {
    vtkDataArray *first, *second;
    const std::vector<vtkIdType> &to;
    Swing at(vtkIdType node) const
    {
        Swing v{};
        if (first && to[size_t(node)] >= 0)
            for (int d = 0; d < 3; ++d)
                v[size_t(d)] = {first->GetComponent(to[size_t(node)], d), second ? second->GetComponent(to[size_t(node)], d) : 0};
        return v;
    }
};

Swing sumOver(const std::set<vtkIdType> &nodes, const Halves &of)
{
    Swing sum{};
    for (vtkIdType p : nodes) {
        const Swing v = of.at(p);
        for (size_t d = 0; d < 3; ++d)
            sum[d] += v[d];
    }
    return sum;
}

// An elastic support's springs: what they push the part with, from how far each of its nodes moves.
struct Springs {
    QString group;
    std::map<vtkIdType, std::array<std::array<double, 3>, 3>> pull;
    Swing at(const Halves &moved) const
    {
        Swing force{};
        for (const auto &[node, k] : pull) {
            const Swing u = moved.at(node);
            for (size_t d = 0; d < 3; ++d)
                for (size_t e = 0; e < 3; ++e)
                    force[d] -= k[d][e] * u[e];
        }
        return force;
    }
};

std::vector<Springs> springsUnder(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh)
{
    std::vector<Springs> out;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const auto sides = gf::core::sideFaces(grid);
    bool byNodes = false;
    for (const gf::core::Support &s : setup.supports) {
        if (!s.elastic)
            continue;
        Springs under{s.group, {}};
        for (const OuterFace &f : outerFaces(mesh, setup, sides, s.group, &byNodes))
            for (const GaussPoint &p : pointsOf(grid, f))
                for (const auto &[node, share] : p.shape)
                    for (size_t d = 0; d < 3; ++d)
                        for (size_t e = 0; e < 3; ++e)
                            under.pull[node][d][e] += p.size * share * ((*s.elastic - s.elasticAlong) * p.normal[d] * p.normal[e] + (d == e ? s.elasticAlong : 0));
        out.push_back(std::move(under));
    }
    return out;
}

// Each node's part of the mass, by the elements' own shapes: what moves, moves with it. Each element's
// density is its own where a file gives it.
std::map<vtkIdType, double> massAtNodes(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh)
{
    std::map<vtkIdType, double> out;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    for (const auto &[group, material] : setup.assign)
        if (const gf::core::Material *m = setup.material(material)) {
            const auto from = setup.mapped.find(group);
            vtkDataArray *own = from != setup.mapped.end() && !from->second.density.isEmpty() ? grid->GetCellData()->GetArray(gf::core::kMappedDensity) : nullptr;
            const double usual = m->values.count("Density") ? m->values.at("Density") : 0;
            for (vtkIdType c : cellsOf(mesh, group)) {
                const double there = own ? own->GetTuple1(c) : NAN, rho = std::isfinite(there) ? there : usual;
                for (const GaussPoint &p : pointsOf(grid, c))
                    for (const auto &[node, share] : p.shape)
                        out[node] += p.size * rho * share;
            }
        }
    return out;
}

double sizeOf(const Swing &f)
{
    double rr = 0, ii = 0, ri = 0;
    for (const auto &c : f)
        rr += c.real() * c.real(), ii += c.imag() * c.imag(), ri += c.real() * c.imag();
    return largestInCycle(rr, ii, ri);
}

QString leftOutNote(const gf::core::AnalysisStep &step, double missing, double pushed)
{
    if (!(pushed > 0) || !(missing > 0.02 * pushed))
        return {};
    return QString("the %1 modes leave out %2 N of the %3 N that push the part, so the forces in what holds it may be off by as much %4; ask for "
                   "more modes")
        .arg(step.modes).arg(missing, 0, 'g', 2).arg(pushed, 0, 'g', 3)
        .arg(step.response ? "at every frequency: little at a resonance, much away from one" : "while the push is at its greatest");
}

} // namespace

gf::core::TimeTable supportForces(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const gf::core::ResultsSeries &results,
                                  QString *note)
{
    using Kind = gf::core::Load::Kind;
    note->clear();
    gf::core::TimeTable table;
    if (setup.steps.empty() || !gf::core::ofModes(setup.steps.back()) || mesh.points.empty() || results.points.empty()
        || !results.points.front().grid->GetPointData()->GetArray("FORC"))
        return table;
    const gf::core::AnalysisStep &step = setup.steps.back();
    const bool cycle = bool(step.response);
    bool all = true;
    const QStringList groups = heldGroups(setup, step, mesh, &all);
    const std::vector<Springs> springs = springsUnder(setup, mesh);
    if (groups.isEmpty() && springs.empty())
        return table;
    table.heads << (cycle ? "frequency Hz" : "time s");
    std::vector<std::set<vtkIdType>> nodes;
    std::set<vtkIdType> held;  // a node on two of them is held once
    for (const QString &g : groups) {
        table.heads << QString("force in %1 N").arg(g);
        const std::vector<vtkIdType> &of = find(mesh, g, true)->members;
        nodes.emplace_back(of.begin(), of.end());
        held.insert(of.begin(), of.end());
    }
    for (const Springs &s : springs)
        table.heads << QString("force in %1 N").arg(s.group);
    const bool balanced = all && std::all_of(step.loads.begin(), step.loads.end(), [](const gf::core::Load &l) {
        return l.kind == Kind::Force || l.kind == Kind::Moment || l.kind == Kind::Gravity;
    });
    // The damping's share is in no support's force. On springs it counts: far above the
    // natural frequency it is most of what goes through (what the push and the mass leave).
    const bool passed = balanced && cycle && !springs.empty();
    if (passed)
        table.heads << "force passed on with damping N";
    table.columns.resize(size_t(table.heads.size()));
    const std::map<vtkIdType, double> masses = balanced ? massAtNodes(setup, mesh) : std::map<vtkIdType, double>();
    double mass = 0;
    for (const auto &[node, m] : masses)
        mass += m;
    // What pushes the part at a frequency or a time.
    std::vector<std::vector<std::array<double, 2>>> shares;
    for (const gf::core::Load &l : step.loads)
        shares.push_back(l.share.points.empty() || cycle ? l.share.points : gf::core::unrolled(l.share, step.overTime->duration));
    auto pushAt = [&](double at) {
        Swing push{};
        for (size_t k = 0; k < step.loads.size(); ++k)
            if (const gf::core::Load &l = step.loads[k]; l.kind != Kind::Moment) {
                const double size = (l.kind == Kind::Gravity ? mass : 1) * (shares[k].empty() ? 1 : gf::core::valueAt(shares[k], at)),
                             lag = l.lag * std::numbers::pi / 180;
                const std::array<double, 3> v{l.vector.x.value_or(0), l.vector.y.value_or(0), l.vector.z.value_or(0)};
                for (size_t d = 0; d < 3; ++d)
                    push[d] += size * v[d] * std::complex<double>(std::cos(lag), -std::sin(lag));
            }
        return push;
    };
    struct Row {
        double at;
        Swing over, moved;  // the push and what holds; the mass times how far it is out
    };
    std::vector<Row> rows;
    double pushed = 0;
    for (const gf::core::TimePoint &t : results.points) {
        vtkPointData *pd = t.grid->GetPointData();
        const std::vector<vtkIdType> to = pointsIn(mesh.points.front().grid, t.grid);
        const Halves force{pd->GetArray("FORC"), pd->GetArray("FORCI"), to}, moved{pd->GetArray("DISP"), pd->GetArray("DISPI"), to};
        const bool told = force.first && (force.second || !cycle);
        table.columns[0].push_back(t.time);
        for (size_t g = 0; g < nodes.size(); ++g)
            table.columns[g + 1].push_back(told ? sizeOf(sumOver(nodes[g], force)) : NAN);
        const bool followed = moved.first && (moved.second || !cycle);
        for (size_t g = 0; g < springs.size(); ++g)
            table.columns[nodes.size() + g + 1].push_back(followed ? sizeOf(springs[g].at(moved)) : NAN);
        if (passed)
            table.columns.back().push_back(NAN);
        if (!balanced || !told || !followed)
            continue;
        Row row{t.time, sumOver(held, force), {}};
        const Swing push = pushAt(t.time);
        pushed = std::max(pushed, sizeOf(push));
        for (size_t d = 0; d < 3; ++d)
            row.over[d] += push[d];
        for (const auto &[node, m] : masses) {
            const Swing u = moved.at(node);
            for (size_t d = 0; d < 3; ++d)
                row.moved[d] += m * u[d];
        }
        if (passed) {
            const double w = 2 * std::numbers::pi * t.time;
            Swing whole = push;
            for (size_t d = 0; d < 3; ++d)
                whole[d] += w * w * row.moved[d];
            table.columns.back().back() = sizeOf(whole);
        }
        rows.push_back(row);
    }
    // On springs what the modes leave out cannot be told from what the damping carries.
    if (rows.empty() || !springs.empty())
        return table;
    // Pushed, held and thrown about by its own mass: nothing is left over but what the modes leave out.
    if (cycle) {
        // Where the mass is thrown about least, the damping, which is in neither, matters least.
        double least = INFINITY, missing = 0;
        for (Row &r : rows) {
            const double w = 2 * std::numbers::pi * r.at;
            for (size_t d = 0; d < 3; ++d) {
                r.moved[d] *= w * w;
                r.over[d] += r.moved[d];
            }
            if (const double much = sizeOf(r.moved); much < least)
                least = much, missing = sizeOf(r.over);
        }
        *note = leftOutNote(step, missing, pushed);
    } else if (rows.size() >= 10) {
        // Weighed by p = (t (T - t))^2, which begins and ends without a slope, the mass times its
        // acceleration is as good as the mass times how far it is out, weighed by p'': no
        // acceleration is told, and none from times far apart would do. What is left out goes
        // with the push, so it is taken against the push weighed the same.
        const double end = rows.back().at;
        Swing over{}, load{};
        double before = 0;
        for (size_t k = 0; k < rows.size(); ++k) {
            const double t = rows[k].at, next = k + 1 < rows.size() ? rows[k + 1].at : t, width = (next - before) / 2 / end, x = t / end;
            before = t;
            const double p = x * x * (1 - x) * (1 - x), bent = (2 - 12 * x + 12 * x * x) / (end * end);
            const Swing push = pushAt(t);
            for (size_t d = 0; d < 3; ++d) {
                over[d] += width * (p * rows[k].over[d] - bent * rows[k].moved[d]);
                load[d] += width * p * push[d];
            }
        }
        if (const double weighed = sizeOf(load); weighed > 0)
            *note = leftOutNote(step, sizeOf(over) / weighed * pushed, pushed);
    }
    return table;
}

QStringList foamNotes(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const gf::core::ResultsSeries &results)
{
    QStringList out;
    std::map<QString, std::set<vtkIdType>> cells;
    for (const auto &[group, material] : setup.assign)
        if (const gf::core::Material *m = setup.material(material); m && !m->fittedTo.isEmpty() && !mesh.points.empty())
            for (vtkIdType c : cellsOf(mesh, group))
                cells[material].insert(c);
    for (const auto &[name, in] : cells) {
        const gf::core::Material &m = *setup.material(name);
        struct Way {
            const char *word;
            double tested, most = 0;
            QString when;
            std::set<vtkIdType> past;
        };
        std::array<Way, 2> ways{Way{"pressed", m.testPressed, 0, {}, {}}, Way{"pulled", m.testPulled, 0, {}, {}}};
        vtkUnstructuredGrid *grid = mesh.points.front().grid;
        vtkNew<vtkGenericCell> cell;
        for (const gf::core::TimePoint &t : results.points) {
            vtkDataArray *moved = t.grid->GetPointData()->GetArray("DISP");
            if (!moved)
                continue;
            const std::vector<vtkIdType> to = pointsIn(grid, t.grid);
            for (vtkIdType c : in) {
                grid->GetCell(c, cell);
                std::vector<double> u(size_t(3 * cell->GetNumberOfPoints()), 0.0);
                for (int i = 0; i < cell->GetNumberOfPoints(); ++i)
                    if (const vtkIdType at = to[size_t(cell->GetPointId(i))]; at >= 0)
                        for (int d = 0; d < 3; ++d)
                            u[size_t(3 * i + d)] = moved->GetComponent(at, d);
                // Between the middle and each corner, where a tetrahedron's own points are.
                double middle[3];
                cell->GetParametricCenter(middle);
                const double *corners = cell->GetParametricCoords();
                const int count = cell->GetCellDimension() == 3 ? cell->GetNumberOfPoints() - (cell->IsLinear() ? 0 : cell->GetNumberOfEdges()) : 0;
                for (int k = 0; k < count; ++k) {
                    double at[3], g[9], c3[3][3], *rows[3], values[3], vectors[3][3], *columns[3];
                    for (int d = 0; d < 3; ++d)
                        at[d] = middle[d] + 0.447 * (corners[3 * k + d] - middle[d]);
                    cell->Derivatives(0, at, u.data(), 3, g);
                    for (int d : {0, 1, 2})
                        g[4 * d] += 1;
                    for (int i = 0; i < 3; ++i) {
                        rows[i] = c3[i];
                        columns[i] = vectors[i];
                        for (int j = 0; j < 3; ++j)
                            c3[i][j] = g[i] * g[j] + g[3 + i] * g[3 + j] + g[6 + i] * g[6 + j];
                    }
                    vtkMath::Jacobi(rows, values, columns);  // the stretches squared, the largest first
                    const double by[2] = {1 - std::sqrt(std::max(0.0, values[2])), std::sqrt(std::max(0.0, values[0])) - 1};
                    // What is pressed widens as its Poisson's ratio says: no pull of its own.
                    const double widened = std::pow(std::max(1e-3, 1 - std::max(0.0, by[0])), -m.hyperfoam.front().nu) - 1;
                    for (size_t w : {size_t(0), size_t(1)}) {
                        // A hundredth over is the mesh's own scatter, not another state.
                        if (by[w] > 0.01 + (w ? std::max(ways[w].tested, widened) : ways[w].tested))
                            ways[w].past.insert(c);
                        if (by[w] > ways[w].most * (1 + 1e-6))
                            ways[w].most = by[w], ways[w].when = QString::number(t.time, 'g', 4);
                    }
                }
            }
        }
        for (const Way &w : ways)
            if (!w.past.empty())
                out << QString("%1 is %2 by up to %3 % (at time %4), and %5: %6 of its %7 elements %8 past the test it was fitted to, "
                               "where its stress is a guess")
                           .arg(name, w.word)
                           .arg(100 * w.most, 0, 'f', 1)
                           .arg(w.when, w.tested > 0 ? QString("its test went to %1 %").arg(100 * w.tested, 0, 'g', 3) : QString("its test did not go that way"))
                           .arg(w.past.size())
                           .arg(in.size())
                           .arg(w.past.size() == 1 ? "is" : "are");
    }
    return out;
}

std::set<vtkIdType> tornCells(const gf::core::ResultsSeries &mesh, vtkUnstructuredGrid *at)
{
    std::set<vtkIdType> out;
    vtkDataArray *torn = at->GetCellData()->GetArray(kTornName), *ids = at->GetCellData()->GetArray("element id");
    if (!torn)
        return out;
    // ccx writes no element that was gone before the first time kept: absent is torn too.
    std::set<long long> there;
    for (vtkIdType c = 0; c < at->GetNumberOfCells(); ++c)
        if (torn->GetTuple1(c) == 0)
            there.insert(ids ? static_cast<long long>(ids->GetTuple1(c)) : c + 1);
    vtkDataArray *own = mesh.points.front().grid->GetCellData()->GetArray("element id");
    for (vtkIdType c = 0; c < mesh.points.front().grid->GetNumberOfCells(); ++c)
        if (!there.count(own ? static_cast<long long>(own->GetTuple1(c)) : c + 1))
            out.insert(c);
    return out;
}

double shareTorn(const gf::core::ResultsSeries &mesh, vtkUnstructuredGrid *at, const QString &group, int *elements)
{
    const std::set<vtkIdType> torn = tornCells(mesh, at);
    double whole = 0, gone = 0;
    *elements = 0;
    for (vtkIdType c : cellsOf(mesh, group)) {
        for (const GaussPoint &p : pointsOf(mesh.points.front().grid, c))
            (torn.count(c) ? gone : whole) += p.size;
        *elements += torn.count(c) ? 1 : 0;
    }
    return gone + whole > 0 ? gone / (gone + whole) : 0;
}

std::array<double, 3> meanVelocity(const gf::core::ResultsSeries &mesh, vtkUnstructuredGrid *at, const QString &group)
{
    std::array<double, 3> sum{};
    vtkDataArray *speeds = at->GetPointData()->GetArray("VELO");
    double whole = 0;
    if (!speeds)
        return sum;
    const std::vector<vtkIdType> to = pointsIn(mesh.points.front().grid, at);
    const std::set<vtkIdType> torn = tornCells(mesh, at);
    for (vtkIdType c : cellsOf(mesh, group))
        for (const GaussPoint &p : torn.count(c) ? std::vector<GaussPoint>{} : pointsOf(mesh.points.front().grid, c)) {
            whole += p.size;
            for (const auto &[node, share] : p.shape)
                if (to[size_t(node)] >= 0)
                    for (int d = 0; d < 3; ++d)
                        sum[size_t(d)] += p.size * share * speeds->GetComponent(to[size_t(node)], d);
        }
    for (double &d : sum)
        d /= whole > 0 ? whole : 1;
    return sum;
}

double strainEnergy(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, vtkUnstructuredGrid *at)
{
    vtkDataArray *stress = at->GetPointData()->GetArray("STRESS");
    if (!stress || stress->GetNumberOfComponents() != 6)
        return NAN;
    const std::vector<vtkIdType> to = pointsIn(mesh.points.front().grid, at);
    const std::set<vtkIdType> torn = tornCells(mesh, at);
    double sum = 0;
    for (const auto &[group, material] : setup.assign) {
        const gf::core::Material *m = setup.material(material);
        if (!m || !m->values.count("YoungsModulus") || !m->values.count("PoissonRatio"))
            return NAN;
        const double e = m->values.at("YoungsModulus"), nu = m->values.at("PoissonRatio");
        for (vtkIdType c : cellsOf(mesh, group))
            for (const GaussPoint &p : torn.count(c) ? std::vector<GaussPoint>{} : pointsOf(mesh.points.front().grid, c)) {
                double s[6] = {};
                for (const auto &[node, share] : p.shape)
                    if (to[size_t(node)] >= 0)
                        for (int k = 0; k < 6; ++k)
                            s[k] += share * stress->GetComponent(to[size_t(node)], k);
                const double straight = s[0] * s[0] + s[1] * s[1] + s[2] * s[2], shear = s[3] * s[3] + s[4] * s[4] + s[5] * s[5];
                sum += p.size / (2 * e) * (straight - 2 * nu * (s[0] * s[1] + s[1] * s[2] + s[2] * s[0]) + 2 * (1 + nu) * shear);
            }
    }
    return sum;
}

double energyOfMotion(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh)
{
    double sum = 0;
    if (setup.steps.empty())
        return 0;
    for (const gf::core::Moving &m : setup.steps.front().moving)
        for (const auto &[group, material] : setup.assign)
            if (const gf::core::Material *of = setup.material(material); of && of->values.count("Density")) {
                const std::vector<int> &all = setup.group(m.group)->solids, &here = setup.group(group)->solids;
                for (int solid : all)
                    if (std::count(here.begin(), here.end(), solid))
                        sum += of->values.at("Density") * volumeOf(mesh, QString("Solid%1").arg(solid)) / 2
                               * (m.velocity[0] * m.velocity[0] + m.velocity[1] * m.velocity[1] + m.velocity[2] * m.velocity[2]);
            }
    return sum;
}

QJsonArray elasticReport(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const gf::core::ResultsSeries &results,
                         QString *why)
{
    why->clear();
    QJsonArray out;
    if (mesh.points.empty() || std::none_of(setup.supports.begin(), setup.supports.end(), [](const auto &s) { return bool(s.elastic); }))
        return out;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    // The last of each step's time points; a mode is no state of the part.
    std::vector<std::pair<QString, vtkUnstructuredGrid *>> ends;
    double end = 0;
    for (const gf::core::AnalysisStep &step : setup.steps) {
        if (step.kind != "static" && step.kind != "thermal stress")
            break;
        end += step.overTime ? step.overTime->duration : step.increments.period.value_or(1);
        vtkUnstructuredGrid *last = nullptr;
        for (const gf::core::TimePoint &t : results.points)
            if (t.name.isEmpty() && t.time <= end * (1 + 1e-6))
                last = t.grid;
        if (last)
            ends.push_back({step.name, last});
    }
    vtkDataArray *ids = grid->GetPointData()->GetArray("node id");
    const auto sides = gf::core::sideFaces(grid);
    bool byNodes = false;
    for (const gf::core::Support &s : setup.supports) {
        if (!s.elastic)
            continue;
        const std::vector<OuterFace> faces = outerFaces(mesh, setup, sides, s.group, &byNodes);
        QJsonArray steps;
        for (const auto &[name, at] : ends) {
            vtkDataArray *moved = at->GetPointData()->GetArray("DISP"), *named = at->GetPointData()->GetArray("node id");
            if (!moved) {
                *why = QString("step %1 gives no displacement, which they are found from").arg(name);
                return {};
            }
            std::map<long long, vtkIdType> of;
            for (vtkIdType p = 0; p < at->GetNumberOfPoints(); ++p)
                of[named ? static_cast<long long>(named->GetTuple1(p)) : p + 1] = p;
            double force[3] = {}, area = 0, pulled = 0, lifted = 0, push = 0, pull = 0;
            for (const OuterFace &f : faces) {
                for (const GaussPoint &p : pointsOf(grid, f)) {
                    double across = 0;  // how far it has moved out of the part
                    double all[3] = {};
                    const double sense = outwards(grid, f, p);
                    for (const auto &[node, share] : p.shape) {
                        const auto here = of.find(ids ? static_cast<long long>(ids->GetTuple1(node)) : node + 1);
                        if (here == of.end())
                            continue;
                        double u[3];
                        moved->GetTuple(here->second, u);
                        across += sense * share * vtkMath::Dot(u, p.normal.data());
                        for (int d = 0; d < 3; ++d)
                            all[d] += share * u[d];
                    }
                    const double pressure = s.pushesOnly ? std::max(0.0, *s.elastic * across) : *s.elastic * across;
                    for (int d = 0; d < 3; ++d)
                        force[d] -= p.size * (pressure * sense * p.normal[size_t(d)] + s.elasticAlong * (all[d] - across * sense * p.normal[size_t(d)]));
                    area += p.size;
                    pulled += pressure < 0 ? p.size : 0;
                    lifted += s.pushesOnly && across < 0 ? p.size : 0;
                    push = std::max(push, pressure);
                    pull = std::max(pull, -pressure);
                }
            }
            steps.append(QJsonObject{{"step", name},
                                     {"force", QJsonObject{{"x", force[0]}, {"y", force[1]}, {"z", force[2]}}},
                                     {"largest pressure", push},
                                     {"largest pull", pull},
                                     {"share pulled", area > 0 ? pulled / area : 0}});
            if (s.pushesOnly) {
                QJsonObject its = steps.last().toObject();
                its["share lifted off"] = area > 0 ? lifted / area : 0;
                steps.replace(steps.size() - 1, its);
            }
        }
        if (!steps.isEmpty())
            out.append(s.elasticAlong > 0 ? QJsonObject{{"group", s.group}, {"stiffness", *s.elastic}, {"stiffness along", s.elasticAlong}, {"steps", steps}}
                                          : QJsonObject{{"group", s.group}, {"stiffness", *s.elastic}, {"steps", steps}});
    }
    return out;
}

QStringList elasticWords(const QJsonArray &report)
{
    QStringList out;
    for (const QJsonValue &v : report) {
        QStringList then;
        for (const QJsonValue &s : v["steps"].toArray()) {
            const double f[3] = {s["force"]["x"].toDouble(), s["force"]["y"].toDouble(), s["force"]["z"].toDouble()};
            const double most = std::max({std::abs(f[0]), std::abs(f[1]), std::abs(f[2])});
            QStringList parts;  // what is nothing beside the largest left at 0
            for (double d : f)
                parts << QString::number(std::abs(d) < 1e-5 * most ? 0 : d, 'g', 5);
            then << QString("(%1) N at the end of %2%3")
                        .arg(parts.join(", "), s["step"].toString(),
                             s["share lifted off"].toDouble() > 0.0005 ? QString(" (lifted off on %1 % of its faces)").arg(100 * s["share lifted off"].toDouble(), 0, 'g', 3)
                                                                       : QString());
        }
        out << QString("elastic support %1: it gives the part %2").arg(v["group"].toString(), then.join(", "));
    }
    return out;
}

QStringList elasticNotes(const QJsonArray &report, gf::core::Units units)
{
    const QString stress = units == gf::core::Units::MetreNewtonSecond ? "Pa" : "MPa";
    QStringList out;
    for (const QJsonValue &v : report)
        for (const QJsonValue &s : v["steps"].toArray())
            if (s["largest pull"].toDouble() > 0.01 * s["largest pressure"].toDouble()) {
                out << QString("elastic support %1 pulls on %2 % of its faces at the end of step %3, by up to %4 %5: right where the part is "
                               "stuck to what it rests on. A part that would lift off there needs one that only pushes")
                           .arg(v["group"].toString()).arg(100 * s["share pulled"].toDouble(), 0, 'f', 0).arg(s["step"].toString())
                           .arg(s["largest pull"].toDouble(), 0, 'g', 3).arg(stress);
                break;
            }
    return out;
}

std::vector<ContactHeat> heatAcrossContacts(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh,
                                            const std::vector<double> &temperatures)
{
    std::vector<ContactHeat> out;
    if (mesh.points.empty())
        return out;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const auto sides = gf::core::sideFaces(grid);
    bool byNodes = false;
    for (const gf::core::Contact &c : setup.contacts) {
        if (!c.conductance)
            continue;
        // The independent side's faces, curved as they are.
        vtkNew<vtkUnstructuredGrid> others;
        others->SetPoints(grid->GetPoints());
        others->Allocate();
        for (const OuterFace &f : outerFaces(mesh, setup, sides, c.independent, &byNodes)) {
            std::vector<vtkIdType> nodes = f.corners;
            nodes.insert(nodes.end(), f.middles.begin(), f.middles.end());
            others->InsertNextCell(nodes.size() == 3   ? VTK_TRIANGLE
                                   : nodes.size() == 6 ? VTK_QUADRATIC_TRIANGLE
                                   : nodes.size() == 4 ? VTK_QUAD
                                                       : VTK_QUADRATIC_QUAD,
                                   vtkIdType(nodes.size()), nodes.data());
        }
        ContactHeat h{c.dependent, c.independent};
        if (others->GetNumberOfCells() == 0)
            continue;
        vtkNew<vtkStaticCellLocator> near;
        near->SetDataSet(others);
        near->BuildLocator();
        vtkNew<vtkGenericCell> cell;
        double area = 0, across = 0;
        for (const OuterFace &f : outerFaces(mesh, setup, sides, c.dependent, &byNodes)) {
            double a[3], b[3], d[3], n[3];
            grid->GetPoint(f.corners[0], a);
            grid->GetPoint(f.corners[1], b);
            grid->GetPoint(f.corners[2], d);
            vtkTriangle::ComputeNormal(a, b, d, n);
            for (const GaussPoint &p : pointsOf(grid, f)) {
                area += p.size;
                double x[3] = {0, 0, 0}, here = 0;
                for (const auto &[node, w] : p.shape) {
                    double at[3];
                    grid->GetPoint(node, at);
                    for (int k = 0; k < 3; ++k)
                        x[k] += w * at[k];
                    here += w * temperatures[size_t(node)];
                }
                double closest[3], apart2 = 0;
                vtkIdType id = -1;
                int part = 0;
                near->FindClosestPoint(x, closest, cell, id, part, apart2);
                if (id < 0)
                    continue;
                // Straight across (within 25 degrees, for faces that are curved),
                // or as good as touching.
                // Measured here: VTK's is to a flat piece of a curved face.
                const double apart = std::sqrt(vtkMath::Distance2BetweenPoints(x, closest));
                const double along = std::abs((closest[0] - x[0]) * n[0] + (closest[1] - x[1]) * n[1] + (closest[2] - x[2]) * n[2]);
                if (apart > 0.01 * std::sqrt(f.area) && along < 0.9 * apart)
                    continue;
                others->GetCell(id, cell);
                std::vector<double> w(size_t(cell->GetNumberOfPoints()));
                double local[3], again[3], d2 = 0;
                cell->EvaluatePosition(closest, again, part, local, d2, w.data());
                double there = 0;
                for (vtkIdType k = 0; k < cell->GetNumberOfPoints(); ++k)
                    there += w[size_t(k)] * temperatures[size_t(cell->GetPointId(k))];
                across += p.size;
                h.difference += p.size * (here - there);
                h.widest = std::max(h.widest, apart);
            }
        }
        h.flow = *c.conductance * h.difference;
        h.difference = across > 0 ? h.difference / across : 0;
        h.opposite = area > 0 ? across / area : 0;
        out.push_back(h);
    }
    return out;
}

std::vector<CavityFace> cavityFaces(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh)
{
    std::vector<CavityFace> out;
    if (setup.steps.empty() || mesh.points.empty())
        return out;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    vtkDataArray *ids = grid->GetCellData()->GetArray("element id");
    const auto sides = gf::core::sideFaces(grid);
    QStringList names;
    bool byNodes = false;
    for (const gf::core::Load &l : setup.steps.front().loads) {
        if (l.cavity.isEmpty())
            continue;
        if (!names.contains(l.cavity))
            names << l.cavity;
        for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes)) {
            CavityFace one{ids ? static_cast<long long>(ids->GetTuple1(f.cell)) : f.cell + 1, f.side, int(names.indexOf(l.cavity)) + 1, 0};
            for (const GaussPoint &p : pointsOf(grid, f))
                one.area += p.size;
            out.push_back(one);
        }
    }
    std::sort(out.begin(), out.end(), [](const CavityFace &a, const CavityFace &b) {
        return std::pair(a.element, a.side) < std::pair(b.element, b.side);
    });
    return out;
}

std::vector<Cavity> cavities(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh)
{
    std::vector<Cavity> out;
    if (setup.steps.empty() || mesh.points.empty())
        return out;
    const auto sides = gf::core::sideFaces(mesh.points.front().grid);
    std::vector<std::map<std::pair<vtkIdType, vtkIdType>, int>> edges;
    bool byNodes = false;
    for (const gf::core::Load &l : setup.steps.front().loads) {
        if (l.cavity.isEmpty())
            continue;
        auto at = std::find_if(out.begin(), out.end(), [&](const Cavity &c) { return c.name == l.cavity; });
        if (at == out.end()) {
            at = out.insert(out.end(), Cavity{l.cavity, l.closed, 0});
            edges.emplace_back();
        }
        if (l.closed)
            for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                for (size_t k = 0; k < f.corners.size(); ++k)
                    ++edges[size_t(at - out.begin())][std::minmax(f.corners[k], f.corners[(k + 1) % f.corners.size()])];
    }
    for (size_t c = 0; c < out.size(); ++c)
        for (const auto &[edge, uses] : edges[c])
            out[c].openEdges += uses == 1 ? 1 : 0;
    return out;
}

std::vector<double> balancedSolids(const gf::core::Setup &setup, const gf::core::AnalysisStep &step,
                                   const gf::core::ResultsSeries &mesh)
{
    using Kind = gf::core::Load::Kind;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const size_t nodes = size_t(grid->GetNumberOfPoints());
    if (std::none_of(step.loads.begin(), step.loads.end(), [](const gf::core::Load &l) { return !l.cavity.isEmpty(); }))
        return {};
    // The solids: what hangs together by its elements.
    std::vector<size_t> up(nodes);
    std::iota(up.begin(), up.end(), size_t(0));
    auto top = [&](size_t p) {
        while (up[p] != p)
            p = up[p] = up[up[p]];
        return p;
    };
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        vtkIdType n;
        const vtkIdType *pts;
        grid->GetCellPoints(c, n, pts);
        for (vtkIdType k = 1; k < n; ++k)
            up[top(size_t(pts[k]))] = top(size_t(pts[0]));
    }
    // Two that pass heat across a contact are one, for a start.
    for (const gf::core::Contact &c : setup.contacts)
        if (const auto *one = find(mesh, c.dependent, true), *other = find(mesh, c.independent, true);
            one && other && !one->members.empty() && !other->members.empty())
            up[top(size_t(one->members.front()))] = top(size_t(other->members.front()));
    std::map<size_t, size_t> number;
    std::vector<size_t> solid(nodes);
    for (size_t p = 0; p < nodes; ++p)
        solid[p] = number.emplace(top(p), number.size()).first->second;
    const size_t count = number.size();

    // Each solid's heat in but for cavities, all at T: a - b T - c T^4.
    auto in = [&](double t) {
        const std::vector<double> each = heatAtNodes(setup, step, mesh, std::vector<double>(nodes, t));
        std::vector<double> sum(count, 0);
        for (size_t p = 0; p < nodes; ++p)
            sum[solid[p]] += each[p];
        return sum;
    };
    const std::vector<double> at0 = in(0), at100 = in(100), at1000 = in(1000);
    std::vector<double> heldAt(count, 0);
    std::vector<int> held(count, 0);
    // What each solid shows each cavity: its emissivities times its areas. A
    // cavity's faces all look into one common middle, which passes it all on.
    struct Side {
        size_t solid, cavity;
        double shows;
    };
    std::vector<Side> shown;
    QStringList names;
    std::vector<double> past, around;
    const auto sides = gf::core::sideFaces(grid);
    const double sigma = gf::core::stefanBoltzmann(setup.units);
    bool byNodes = false;
    for (const gf::core::Load &l : step.loads) {
        if (l.kind == Kind::Temperature) {
            if (const gf::core::NamedSet *set = find(mesh, l.group, true))
                for (vtkIdType p : set->members) {
                    heldAt[solid[size_t(p)]] += l.temperature;
                    ++held[solid[size_t(p)]];
                }
        } else if (!l.cavity.isEmpty()) {
            if (!names.contains(l.cavity)) {
                names << l.cavity;
                past.push_back(0);
                around.push_back(l.temperature);
            }
            const size_t cavity = size_t(names.indexOf(l.cavity));
            for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes)) {
                const size_t of = solid[size_t(f.corners.front())];
                auto at = std::find_if(shown.begin(), shown.end(), [&](const Side &x) { return x.solid == of && x.cavity == cavity; });
                if (at == shown.end())
                    at = shown.insert(shown.end(), Side{of, cavity, 0});
                at->shows += sigma * l.heat * f.area;
                if (!l.closed)
                    past[cavity] += sigma * f.area / 2;  // how much is open is not known here: half
            }
        }
    }
    std::vector<double> kelvins(count, 0);
    for (size_t s = 0; s < count; ++s)
        if (held[s])
            kelvins[s] = heldAt[s] / held[s];
    double least = 1e300, most = 0;  // the cavities' middles begin between what is known
    for (const gf::core::Load &l : step.loads)
        if (l.kind == Kind::Temperature || l.kind == Kind::Film || (l.kind == Kind::Radiation && !l.closed)) {
            least = std::min(least, l.temperature);
            most = std::max(most, l.temperature);
        }
    if (!(most > 0))
        return {};
    std::vector<double> middle(past.size(), std::pow((least + most) / 2, 4));
    // Solid by solid, then cavity by cavity, till nothing moves.
    constexpr double kHottest = 1e5;
    for (int round = 0; round < 100000; ++round) {
        double moved = 0;
        for (size_t s = 0; s < count; ++s) {
            if (held[s])
                continue;
            const double low = (at0[s] - at100[s]) / 100, high = (at0[s] - at1000[s]) / 1000;
            double a = at0[s], c = std::max(0.0, (high - low) / (1e9 - 1e6));
            const double b = std::max(0.0, low - c * 1e6);
            for (const Side &x : shown)
                if (x.solid == s) {
                    a += x.shows * middle[x.cavity];
                    c += x.shows;
                }
            double cold = 0, hot = kHottest;
            for (int k = 0; k < 60; ++k) {
                const double t = (cold + hot) / 2;
                (a - b * t - c * t * t * t * t > 0 ? cold : hot) = t;
            }
            moved = std::max(moved, std::abs(hot - kelvins[s]));
            kelvins[s] = hot;
        }
        std::vector<double> sum(past.size()), weight(past.size());
        for (size_t v = 0; v < past.size(); ++v) {
            weight[v] = past[v];
            sum[v] = past[v] * std::pow(around[v], 4);
        }
        for (const Side &x : shown) {
            weight[x.cavity] += x.shows;
            sum[x.cavity] += x.shows * std::pow(kelvins[x.solid], 4);
        }
        for (size_t v = 0; v < past.size(); ++v)
            middle[v] = weight[v] > 0 ? sum[v] / weight[v] : middle[v];
        if (moved < 0.01)
            break;
    }
    for (double &t : kelvins) {
        if (!(t < 0.99 * kHottest) || !(t > 0))
            return {};
        t = std::max(1.0, std::round(t));  // a start, said shortly
    }
    std::vector<double> out(nodes);
    for (size_t p = 0; p < nodes; ++p)
        out[p] = kelvins[solid[p]];
    return out;
}

std::vector<double> heatAtNodes(const gf::core::Setup &setup, const gf::core::AnalysisStep &step,
                                const gf::core::ResultsSeries &mesh, const std::vector<double> &temperature)
{
    using Kind = gf::core::Load::Kind;
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    std::vector<double> out(size_t(grid->GetNumberOfPoints()), 0);
    const auto sides = gf::core::sideFaces(mesh.points.front().grid);
    for (const gf::core::Load &l : step.loads) {
        if (l.kind == Kind::HeatSource) {
            const double volume = l.total ? volumeOf(mesh, l.group) : 1, heat = volume > 0 ? l.heat / volume : 0;
            for (vtkIdType c : cellsOf(mesh, l.group))
                for (const GaussPoint &p : pointsOf(grid, c))
                    for (const auto &[node, share] : p.shape)
                        out[size_t(node)] += heat * p.size * share;
        } else if (l.kind == Kind::HeatFlux || l.kind == Kind::Film || (l.kind == Kind::Radiation && l.cavity.isEmpty())) {
            bool byNodes = false;
            for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                for (const GaussPoint &p : pointsOf(grid, f)) {
                    double heat = l.heat;
                    if (l.kind == Kind::Film || l.kind == Kind::Radiation) {
                        double here = 0;
                        for (const auto &[node, share] : p.shape)
                            here += share * temperature.at(size_t(node));
                        heat *= l.kind == Kind::Film ? l.temperature - here
                                                     : gf::core::stefanBoltzmann(setup.units)
                                                           * (std::pow(l.temperature, 4) - std::pow(here, 4));
                    }
                    for (const auto &[node, share] : p.shape)
                        out[size_t(node)] += heat * p.size * share;
                }
        }
    }
    return out;
}

} // namespace gf::calculix
