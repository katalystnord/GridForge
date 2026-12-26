#include "calculix/DeckWriter.h"
#include "core/SideFaces.h"

#include "calculix/InpWriter.h"
#include "core/ApplicationInfo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <vtkBoundingBox.h>

#include <vtkCell.h>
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
std::vector<GaussPoint> pointsOf(vtkUnstructuredGrid *grid, const OuterFace &face)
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
        for (size_t k = 0; k < nodes.size(); ++k)
            p.shape.push_back({nodes[k], N[k]});
        out.push_back(p);
    };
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

// Which way a part can still move, held at these nodes in these directions
// (0 to 2); empty when it cannot. ccx solves such a part all the same, with no
// word: 1000 N on a box that nothing held moved it 3.4e11 mm, "solved"
// (review 2026-12-26). Each held direction stops a motion of the whole, six
// numbers (three along, three about the middle); what none of them stops is
// free. Of each piece of the mesh by itself.
QString freeToMove(vtkUnstructuredGrid *grid, const std::set<std::pair<vtkIdType, int>> &held)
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
    for (const auto &[p, d] : held) {
        const vtkIdType of = root(p);
        const vtkBoundingBox &box = boxes[of];
        double middle[3], x[3];
        box.GetCenter(middle);
        grid->GetPoint(p, x);
        const double size = std::max(box.GetDiagonalLength(), 1e-300);
        for (int k = 0; k < 3; ++k)
            x[k] = (x[k] - middle[k]) / size;
        std::array<double, 6> row{};
        row[size_t(d)] = 1;
        // The motion at x of a turn w about the middle is w cross x.
        row[size_t(3 + (d + 1) % 3)] = x[(d + 2) % 3];
        row[size_t(3 + (d + 2) % 3)] = -x[(d + 1) % 3];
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

QString write(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const QString &meshFile)
{
    if (mesh.points.empty() || !mesh.points.front().grid)
        fault("no mesh");
    for (const gf::core::AnalysisStep &step : setup.steps)
        if (step.kind == "flow")
            fault(QString("step %1: a flow, which CalculiX's structural solver does not solve; OpenFOAM's toolkit "
                          "does")
                      .arg(step.name));
    // Which face each outside side is on, where the mesh says (outerFaces).
    const std::map<gf::core::SideKey, int> sides = gf::core::sideFaces(mesh.points.front().grid);
    bool byNodes = false;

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
    for (const gf::core::Material &m : setup.materials) {
        bool used = false;
        for (const auto &[group, material] : setup.assign)
            used = used || material == m.name;
        const bool foam = !m.hyperfoam.empty();
        QStringList given;
        QStringList written = heatOnly ? QStringList() : QStringList{"YoungsModulus", "PoissonRatio", "Density"};
        if (hot)
            written << "ThermalConductivity";
        if (hot && !heatOnly)
            written << "ThermalExpansionCoefficient";
        for (const QString &key : written)
            if (m.values.count(key) && (!foam || key == "Density" || key.startsWith("Thermal"))) {
                const auto source = m.source.find(key);
                given << QString("%1 %2 (%3)")
                             .arg(key, inpNumber(m.values.at(key)),
                                  source != m.source.end() ? source->second : QString("entered in the study"));
            }
        QStringList needed;
        if (!foam && !heatOnly)
            needed << "YoungsModulus" << "PoissonRatio";
        if (hot && used)
            needed << "ThermalConductivity";
        if (hot && used && !heatOnly)
            needed << "ThermalExpansionCoefficient";
        for (const QString &key : needed)
            if (!m.values.count(key))
                    fault(m.card.isEmpty()
                              ? QString("material %1: no %2 given in the study, and it has no card").arg(m.name, key)
                              : QString("material %1: no %2, neither in the study nor in its card").arg(m.name, key));
        if (!given.isEmpty())
            text += QString("** material %1: %2\n").arg(m.name, given.join(", "));
        materials += QString("*MATERIAL, NAME=%1\n").arg(inpName(m.name));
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
        } else {
            materials += QString("*ELASTIC\n%1, %2\n")
                             .arg(inpNumber(m.values.at("YoungsModulus")), inpNumber(m.values.at("PoissonRatio")));
        }
        if (hot && m.values.count("ThermalConductivity"))
            materials += QString("*CONDUCTIVITY\n%1\n").arg(inpNumber(m.values.at("ThermalConductivity")));
        if (hot && !heatOnly && m.values.count("ThermalExpansionCoefficient"))
            materials += QString("*EXPANSION, ZERO=%1\n%2\n")
                             .arg(inpNumber(hot->startTemperature),
                                  inpNumber(m.values.at("ThermalExpansionCoefficient")));
        if (!heatOnly && m.values.count("Density"))
            materials += QString("*DENSITY\n%1\n").arg(inpNumber(m.values.at("Density")));
        if (!heatOnly && !m.plastic.isEmpty())
            materials += QString("*INCLUDE, INPUT=%1\n").arg(m.plastic);
        if (used && foam && foamName.isEmpty())
            foamName = m.name;
        if (used && largeName.isEmpty() && (foam || !m.plastic.isEmpty())) {
            largeName = m.name;
            largeWhy = foam ? "is a hyperfoam" : "is plastic";
        }
    }

    QString deck = QString("*INCLUDE, INPUT=%1\n").arg(meshFile) + materials;
    for (const auto &[group, material] : setup.assign)
        deck += QString("*SOLID SECTION, ELSET=%1, MATERIAL=%2\n").arg(inpName(group), inpName(material));

    if (hot) {
        if (!setup.contacts.empty())
            fault(QString("step %1: heat across contact is not checked yet").arg(hot->name));
        if (!heatOnly && !largeName.isEmpty())
            fault(QString("step %1: thermal stress with %2, which %3, is not checked yet")
                      .arg(hot->name, largeName, largeWhy));
        // A flux or a source alone sets no level: ccx climbs to 6e11 degrees
        // and stops, "too many cutbacks" (2.23).
        if (!gf::core::setsTemperature(*hot))
            fault(QString("step %1: nothing sets the temperature; it needs a face held at one, or a film").arg(hot->name));
        deck += QString("** temperatures in K; before the step %1 throughout\n*INITIAL CONDITIONS, TYPE=TEMPERATURE\n"
                        "NALL, %1\n")
                    .arg(inpNumber(hot->startTemperature));
    }

    // Contact, face to face (ccx's SURFACE TO SURFACE penalty): each group
    // a surface of its outer element faces, written once; a linear
    // pressure-overclosure, its slope the stiffness; friction if given.
    if (!setup.contacts.empty()) {
        vtkDataArray *elementIds = mesh.points.front().grid->GetCellData()->GetArray("element id");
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
            for (const OuterFace &f : faces)
                out += QString("%1, S%2\n")
                           .arg(elementIds ? static_cast<long long>(elementIds->GetTuple1(f.cell)) : f.cell + 1)
                           .arg(f.side);
            return out;
        };
        for (size_t i = 0; i < setup.contacts.size(); ++i) {
            const gf::core::Contact &c = setup.contacts[i];
            const int pair = static_cast<int>(i + 1);
            const QString interaction = QString("Contact%1").arg(pair);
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
            if (c.stickSlope && !c.tied)
                said += ", stick slope " + inpNumber(*c.stickSlope);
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
                        + (c.stickSlope ? ", " + inpNumber(*c.stickSlope) : QString()) + "\n";
            deck += QString("*CONTACT PAIR, INTERACTION=%1, TYPE=SURFACE TO SURFACE\n%2, %3\n")
                        .arg(interaction, inpName(c.dependent), inpName(c.independent));
        }
    }

    if (heatOnly && !setup.supports.empty())
        deck += "** the supports are left out: temperatures alone need none\n";
    if (!heatOnly && !setup.supports.empty()) {
        deck += "*BOUNDARY\n";
        for (size_t i = 0; i < setup.supports.size(); ++i) {
            const gf::core::Support &s = setup.supports[i];
            deck += boundary(mesh, s.group, s.fixed, s.symmetry, s.displacement, QString("supports[%1]").arg(i));
        }
    }

    static const std::map<QString, std::pair<bool, QString>> outputs = {
        {"displacement", {true, "U"}}, {"reaction", {true, "RF"}}, {"stress", {false, "S"}},
        {"strain", {false, "E"}},      {"plastic strain", {false, "PEEQ"}},
        // Heat's: the heat flow is what each held node gives the part.
        {"temperature", {true, "NT"}}, {"heat flow", {true, "RFL"}}, {"heat flux", {false, "HFL"}},
        // ccx's estimate of the stress error at each node, in percent
        // (its results' ERROR, "STR(%)"): what a later mesh is sized by.
        {"stress error", {false, "ERR"}}};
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
    std::set<std::pair<vtkIdType, int>> held;  // each node held, and its direction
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
                    held.insert({vtkIdType(p), d});
    };
    bool wasLarge = false;  // an earlier step's large displacements, which ccx keeps on until told NO
    for (const gf::core::AnalysisStep &step : setup.steps) {
        if (step.replace) {
            acting.clear();
            pressing.clear();
            pulling.clear();
        }
        std::map<QString, NodeForces> set;  // by this step
        std::map<QString, SidePressures> pressed;
        std::map<QString, std::vector<std::array<double, 3>>> pulled;
        deck += QString("** step %1\n").arg(step.name);
        if (step.replace)
            deck += QString("** step %1 replaces what came before: the earlier steps' loads and supports end here; "
                            "the supports from the start are written again, as OP=NEW drops them too\n")
                        .arg(step.name);
        const bool buckle = step.kind == "buckle";
        if (buckle && step.loads.empty())
            fault(QString("step %1: a buckling step needs a load, the one it finds the factors of").arg(step.name));
        if (buckle && !largeName.isEmpty())
            fault(QString("step %1: buckling with %2, which %3, is not checked yet; ccx's buckling is linear")
                      .arg(step.name, largeName, largeWhy));
        const bool frequency = step.kind == "frequency";
        if (frequency) {
            if (!largeName.isEmpty())
                fault(QString("step %1: natural frequencies with %2, which %3, are not checked yet; ccx's are linear")
                          .arg(step.name, largeName, largeWhy));
            if (!setup.contacts.empty())
                fault(QString("step %1: natural frequencies with contact are not checked yet").arg(step.name));
            // Every solid's mass counts; ccx stops without it.
            for (const auto &[group, material] : setup.assign) {
                const gf::core::Material *m = setup.material(material);
                if (m && !m->values.count("Density"))
                    fault(QString("step %1: natural frequencies need the mass, but material %2 has no Density")
                              .arg(step.name, m->name));
            }
        }
        if (step.nonlinearGeometry == false && !foamName.isEmpty())
            fault(QString("step %1: large displacements turned off, but %2 is a hyperfoam, which ccx always solves "
                          "with them on")
                      .arg(step.name, foamName));
        const bool nlgeom = step.nonlinearGeometry.value_or(!largeName.isEmpty());
        if (nlgeom && !step.nonlinearGeometry)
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
            deck += QString("** step %1: natural frequencies, the %2; the supports hold, loads are no part of it\n")
                        .arg(step.name, step.modes == 1 ? QString("lowest mode")
                                                        : QString("%1 lowest modes").arg(step.modes));
            deck += QString("*STEP\n*FREQUENCY\n%1\n").arg(step.modes);
        } else if (gf::core::isHeat(step)) {
            // Uncoupled: the temperatures first, then the stress they
            // cause. The same answers as coupled where the deformation does
            // not change the heat's path (docs/heat.md).
            deck += QString("** step %1: %2, steady\n*STEP\n%3, STEADY STATE\n")
                        .arg(step.name, step.kind,
                             heatOnly ? QString("*HEAT TRANSFER") : QString("*UNCOUPLED TEMPERATURE-DISPLACEMENT"));
        } else {
            deck += stepLine + "\n" + staticLines;
            wasLarge = nlgeom;
        }
        // What holds it: the supports and movements up to here.
        if (step.replace || &step == &setup.steps.front()) {
            held.clear();
            for (const gf::core::Support &s : setup.supports)
                hold(s.group, s.fixed, s.symmetry, s.displacement);
        }
        for (const gf::core::Support &s : step.supports)
            hold(s.group, s.fixed, s.symmetry, s.displacement);
        for (const gf::core::Load &l : step.loads)
            if (l.kind == gf::core::Load::Kind::Displacement)
                hold(l.group, false, false, l.displacement);
        byHand = byHand || !step.raw.isEmpty();
        QString moves;
        // ccx's OP=NEW (boundarys.f) drops the start's supports with the
        // rest, so a replacing step holds them again.
        if (step.replace)
            for (size_t i = 0; i < setup.supports.size(); ++i) {
                const gf::core::Support &s = setup.supports[i];
                moves += boundary(mesh, s.group, s.fixed, s.symmetry, s.displacement, QString("supports[%1]").arg(i));
            }
        for (size_t i = 0; i < step.supports.size(); ++i) {
            const gf::core::Support &s = step.supports[i];
            moves += boundary(mesh, s.group, s.fixed, s.symmetry, s.displacement,
                              QString("step %1, supports[%2]").arg(step.name).arg(i));
        }
        QString cloads, dloads, films, fluxes;
        vtkDataArray *nodeIds = mesh.points.front().grid->GetPointData()->GetArray("node id");
        vtkDataArray *elementIds = mesh.points.front().grid->GetCellData()->GetArray("element id");
        auto nodeId = [&](vtkIdType p) { return nodeIds ? static_cast<long long>(nodeIds->GetTuple1(p)) : p + 1; };
        auto elementId = [&](vtkIdType c) {
            return elementIds ? static_cast<long long>(elementIds->GetTuple1(c)) : c + 1;
        };
        for (const gf::core::Load &l : step.loads) {
            using Kind = gf::core::Load::Kind;
            if ((l.kind == Kind::Pressure || l.kind == Kind::Force || l.kind == Kind::HeatFlux || l.kind == Kind::Film)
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
            if (l.kind == Kind::Displacement) {
                moves += boundary(mesh, l.group, false, false, l.displacement, "step " + step.name);
            } else if (l.kind == Kind::Temperature) {
                moves += QString("%1, 11, 11, %2\n").arg(inpName(l.group), inpNumber(l.temperature));
            } else if (l.kind == Kind::Film) {
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                    films += QString("%1, F%2, %3, %4\n")
                                 .arg(elementId(f.cell))
                                 .arg(f.side)
                                 .arg(inpNumber(l.temperature), inpNumber(l.heat));
            } else if (l.kind == Kind::HeatFlux) {
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                    fluxes += QString("%1, S%2, %3\n").arg(elementId(f.cell)).arg(f.side).arg(inpNumber(l.heat));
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
                                .arg(step.name, inpNumber(l.heat),
                                     l.group.isEmpty() ? QString("every solid") : l.group, inpNumber(volume));
                }
                fluxes += QString("%1, BF, %2\n")
                              .arg(l.group.isEmpty() ? QString("EALL") : inpName(l.group), inpNumber(heat));
            } else if (l.kind == Kind::Pressure) {
                for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes)) {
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
                const std::optional<double> by[3] = {l.vector.x, l.vector.y, l.vector.z};
                for (const auto &[id, p] : byId)
                    for (int d = 0; d < 3; ++d)
                        // The group's force is this one now: what an earlier step gave it in
                        // a direction not said here ends (0), as it does in one said to be 0.
                        if (by[d].value_or(0) != 0 || acting[l.group].count({id, d + 1})) {
                            const double share = by[d].value_or(0) * weight[p] / total;
                            cloads += QString("%1, %2, %3\n").arg(id).arg(d + 1).arg(inpNumber(share));
                            set[l.group][{id, d + 1}] += share;
                        }
            } else {
                const double x = l.vector.x.value_or(0), y = l.vector.y.value_or(0), z = l.vector.z.value_or(0);
                const double size = std::sqrt(x * x + y * y + z * z);
                if (size == 0)
                    fault(QString("step %1: gravity of size 0").arg(step.name));
                // Every material the gravity acts on needs a density.
                for (const auto &[group, material] : setup.assign) {
                    const gf::core::Group *g = setup.group(group);
                    bool acted = l.group.isEmpty() || l.group == group;
                    if (!acted && g)
                        for (int solid : setup.group(l.group)->solids)
                            acted = acted || std::count(g->solids.begin(), g->solids.end(), solid);
                    const gf::core::Material *m = setup.material(material);
                    if (acted && m && !m->values.count("Density"))
                        fault(QString("step %1: gravity, but material %2 has no Density").arg(step.name, m->name));
                }
                const QString on = l.group.isEmpty() ? QString("EALL") : inpName(l.group);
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
                            .arg(step.name)
                            .arg(again.size());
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
                            .arg(step.name)
                            .arg(again.size());
            for (const auto &[group, sides] : pressed)
                pressing[group] = sides;
            for (const auto &[group, along] : pulled)
                pulling[group] = along;
        }
        // A replacing step writes each card, empty or not, with OP=NEW: on
        // the step's first card of its kind, the only one ccx reads it on.
        const QString op = step.replace ? ", OP=NEW" : "";
        if (step.replace || !moves.isEmpty())
            deck += "*BOUNDARY" + op + "\n" + moves;
        if (step.replace || !cloads.isEmpty())
            deck += "*CLOAD" + op + "\n" + cloads;
        if (step.replace || !dloads.isEmpty())
            deck += "*DLOAD" + op + "\n" + dloads;
        if (!films.isEmpty())
            deck += "*FILM\n" + films;
        if (!fluxes.isEmpty())
            deck += "*DFLUX\n" + fluxes;
        QStringList node, element;
        bool contactOut = false;
        for (const QString &o : step.output) {
            if (o == "contact") {
                // The gap and the pressure, at the dependent side's nodes.
                if (setup.contacts.empty())
                    fault(QString("step %1: output \"contact\" asks for contact results, and the set-up has no "
                                  "contact")
                              .arg(step.name));
                contactOut = true;
                continue;
            }
            const auto it = outputs.find(o);
            if (it == outputs.end())
                fault(QString("step %1: output \"%2\" is not one of displacement, reaction, stress, strain, "
                              "plastic strain, stress error, contact, temperature, heat flux, heat flow")
                          .arg(step.name, o));
            const bool ofHeat = o == "temperature" || o == "heat flux" || o == "heat flow";
            if (ofHeat && !hot)
                fault(QString("step %1: output \"%2\" is a heat or a thermal stress step's").arg(step.name, o));
            if (!ofHeat && heatOnly)
                fault(QString("step %1: output \"%2\"; a heat step gives temperature, heat flux and heat flow")
                          .arg(step.name, o));
            (it->second.first ? node : element) << it->second.second;
        }
        if (!node.isEmpty())
            deck += "*NODE FILE\n" + node.join(", ") + "\n";
        if (!element.isEmpty())
            deck += "*EL FILE\n" + element.join(", ") + "\n";
        if (contactOut)
            deck += "*CONTACT FILE\nCDIS, CSTR\n";
        if (!step.raw.isEmpty())
            deck += "** given by hand in the study:\n" + step.raw.join('\n') + "\n";
        // Not of a free part's natural frequencies, which are asked for as
        // they are; nor where contact, or lines given by hand, may hold it.
        if (!heatOnly && !frequency && !byHand && (setup.contacts.empty() || held.empty()))
            if (const QString free = freeToMove(mesh.points.front().grid, held); !free.isEmpty())
                fault(QString("step %1: the part is not held: %2. Add a support, or a symmetry plane, that stops it")
                          .arg(step.name, free));
        deck += "*END STEP\n";
    }
    if (byNodes)
        text += "** faces of groups taken from their nodes: the mesh does not say which face each side is on\n";
    return text + deck;
}

} // namespace

QString analysisInp(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const QString &meshFile,
                    QString *error)
{
    try {
        QString text = write(setup, mesh, meshFile);
        if (error)
            error->clear();
        return text;
    } catch (const Fault &f) {
        if (error)
            *error = f.text;
        return {};
    }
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
        } else if (l.kind == Kind::HeatFlux || l.kind == Kind::Film) {
            bool byNodes = false;
            for (const OuterFace &f : outerFaces(mesh, setup, sides, l.group, &byNodes))
                for (const GaussPoint &p : pointsOf(grid, f)) {
                    double heat = l.heat;
                    if (l.kind == Kind::Film) {
                        double here = 0;
                        for (const auto &[node, share] : p.shape)
                            here += share * temperature.at(size_t(node));
                        heat *= l.temperature - here;
                    }
                    for (const auto &[node, share] : p.shape)
                        out[size_t(node)] += heat * p.size * share;
                }
        }
    }
    return out;
}

} // namespace gf::calculix
