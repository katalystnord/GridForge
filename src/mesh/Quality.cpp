#include "mesh/Quality.h"

#include <QJsonArray>

#include <vtkCellData.h>
#include <vtkCellType.h>
#include <vtkCell3D.h>
#include <vtkDataArray.h>
#include <vtkGenericCell.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <vector>

namespace gf::mesh {

namespace {

using V = std::array<double, 3>;

V sub(const V &a, const V &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double dot(const V &a, const V &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(const V &a, const V &b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

const double pi = 3.14159265358979323846;

// Six times the signed volume: positive when corners 0 1 2 turn
// counter-clockwise seen from corner 3 (VTK's order).
double sixVolume(const V p[4]) { return dot(cross(sub(p[1], p[0]), sub(p[2], p[0])), sub(p[3], p[0])); }

double meanRatio(const V p[4])
{
    const double v = std::abs(sixVolume(p)) / 6;
    double edges = 0;
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j)
            edges += dot(sub(p[i], p[j]), sub(p[i], p[j]));
    return edges > 0 ? 12 * std::pow(3 * v, 2.0 / 3.0) / edges : 0;
}

// The smallest angle between two faces, in degrees: 180 less the angle
// between their outward normals.
double minDihedral(const V p[4])
{
    V normal[4];
    for (int k = 0; k < 4; ++k) {
        int f[3], n = 0;
        for (int i = 0; i < 4; ++i)
            if (i != k)
                f[n++] = i;
        V x = cross(sub(p[f[1]], p[f[0]]), sub(p[f[2]], p[f[0]]));
        if (dot(x, sub(p[k], p[f[0]])) > 0)  // outward: away from the corner opposite
            x = {-x[0], -x[1], -x[2]};
        const double length = std::sqrt(dot(x, x));
        normal[k] = length > 0 ? V{x[0] / length, x[1] / length, x[2] / length} : V{0, 0, 0};
    }
    double worst = 180;
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j)
            worst = std::min(worst, 180 - std::acos(std::clamp(dot(normal[i], normal[j]), -1.0, 1.0)) * 180 / pi);
    return worst;
}

// A quadratic tetrahedron (VTK's order: corners, then edges 01 12 20 03 13
// 23) whose Jacobian determinant is not positive, with the corners'
// orientation, at a corner, a middle node or the centre.
bool folded(const V p[10])
{
    static const int edge[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};
    static const double at[11][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1},
                                     {.5, 0, 0}, {.5, .5, 0}, {0, .5, 0}, {0, 0, .5},
                                     {.5, 0, .5}, {0, .5, .5}, {.25, .25, .25}};
    static const double dL[4][3] = {{-1, -1, -1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const double sign = sixVolume(p) >= 0 ? 1 : -1;
    for (const auto &r : at) {
        const double L[4] = {1 - r[0] - r[1] - r[2], r[0], r[1], r[2]};
        double dN[10][3];
        for (int k = 0; k < 4; ++k)
            for (int d = 0; d < 3; ++d)
                dN[k][d] = (4 * L[k] - 1) * dL[k][d];
        for (int k = 0; k < 6; ++k) {
            const int i = edge[k][0], j = edge[k][1];
            for (int d = 0; d < 3; ++d)
                dN[4 + k][d] = 4 * (L[i] * dL[j][d] + L[j] * dL[i][d]);
        }
        double J[3][3] = {};
        for (int n = 0; n < 10; ++n)
            for (int a = 0; a < 3; ++a)
                for (int b = 0; b < 3; ++b)
                    J[a][b] += p[n][a] * dN[n][b];
        const double det = J[0][0] * (J[1][1] * J[2][2] - J[1][2] * J[2][1])
                           - J[0][1] * (J[1][0] * J[2][2] - J[1][2] * J[2][0])
                           + J[0][2] * (J[1][0] * J[2][1] - J[1][1] * J[2][0]);
        if (det * sign <= 0)
            return true;
    }
    return false;
}

// The Jacobian determinant of any VTK 3D cell at a point given in its
// parametric coordinates, from VTK's own shape functions.
double jacobian(vtkCell *cell, const double pcoords[3], std::vector<double> &derivs)
{
    const int n = cell->GetNumberOfPoints();
    derivs.resize(size_t(3 * n));
    cell->InterpolateDerivs(pcoords, derivs.data());  // virtual on vtkCell: a quadratic cell is no vtkCell3D
    double J[3][3] = {};
    vtkPoints *points = cell->GetPoints();
    for (int k = 0; k < n; ++k) {
        double x[3];
        points->GetPoint(k, x);
        for (int a = 0; a < 3; ++a)
            for (int b = 0; b < 3; ++b)
                J[a][b] += x[a] * derivs[size_t(b * n + k)];
    }
    return J[0][0] * (J[1][1] * J[2][2] - J[1][2] * J[2][1]) - J[0][1] * (J[1][0] * J[2][2] - J[1][2] * J[2][0])
           + J[0][2] * (J[1][0] * J[2][1] - J[1][1] * J[2][0]);
}

// A hexahedron or wedge, linear or quadratic: inside out (the Jacobian's
// sign at its centre against the sign the cell type's own reference
// element has there; a linear cell also at each corner, as a corner
// pushed through the face opposite turns it there only) or folded (a
// quadratic cell right at its centre, wrong at a node).
struct Turned {
    bool inverted = false, folded = false;
};
Turned turned(vtkCell *cell)
{
    std::vector<double> derivs;
    const int n = cell->GetNumberOfPoints();
    const double *nodes = cell->GetParametricCoords();
    double centre[3];
    cell->GetParametricCenter(centre);
    // The reference element: the cell's points at their parametric
    // coordinates.
    vtkNew<vtkPoints> reference;
    for (int k = 0; k < n; ++k)
        reference->InsertNextPoint(nodes + 3 * k);
    vtkSmartPointer<vtkPoints> own = cell->GetPoints();
    vtkNew<vtkPoints> kept;
    kept->DeepCopy(own);
    cell->GetPoints()->DeepCopy(reference);
    // A valid cell's faces, as VTK defines them, point out of it (the
    // hand-off tests hold every fixture to that). VTK's reference wedge
    // does not: its base faces its top. So the sign a valid cell has is
    // the reference's, turned if the reference's faces point in.
    double inside[3] = {0, 0, 0};
    for (int k = 0; k < n; ++k)
        for (int d = 0; d < 3; ++d)
            inside[d] += nodes[3 * k + d] / n;
    vtkCell *face = cell->GetFace(0);
    double a[3], b[3], c[3];
    face->GetPoints()->GetPoint(0, a);
    face->GetPoints()->GetPoint(1, b);
    face->GetPoints()->GetPoint(2, c);
    const V normal = cross(sub(V{b[0], b[1], b[2]}, V{a[0], a[1], a[2]}), sub(V{c[0], c[1], c[2]}, V{a[0], a[1], a[2]}));
    const bool outward = dot(normal, sub(V{a[0], a[1], a[2]}, V{inside[0], inside[1], inside[2]})) > 0;
    const double sign = (jacobian(cell, centre, derivs) > 0) == outward ? 1 : -1;
    cell->GetPoints()->DeepCopy(kept);
    Turned t;
    t.inverted = jacobian(cell, centre, derivs) * sign <= 0;
    const bool quadratic = cell->IsLinear() == 0;
    for (int k = 0; !t.inverted && k < n; ++k)
        if (jacobian(cell, nodes + 3 * k, derivs) * sign <= 0) {
            if (quadratic)
                t.folded = true;
            else
                t.inverted = true;
        }
    return t;
}

// A wedge by its corners (VTK's order: the base 0 1 2, the top 3 4 5,
// corner k of the top over corner k of the base): the largest angle
// between a side edge and the base's normal, in degrees; its base's mean
// edge over its sides' mean length; and its height, its sides' mean length.
struct WedgeShape {
    double lean = 0, flatness = 0, height = 0;
};
WedgeShape wedgeShape(const V p[6])
{
    const V normal = cross(sub(p[1], p[0]), sub(p[2], p[0]));
    const double n = std::sqrt(dot(normal, normal));
    WedgeShape w;
    double sides = 0, base = 0;
    for (int k = 0; k < 3; ++k) {
        const V side = sub(p[k + 3], p[k]);
        const double length = std::sqrt(dot(side, side));
        sides += length / 3;
        const V edge = sub(p[(k + 1) % 3], p[k]);
        base += std::sqrt(dot(edge, edge)) / 3;
        if (length > 0 && n > 0) {
            // atan2 of the sine and cosine: exact near 0, where acos is not.
            const V across = cross(side, normal);
            const double a = std::atan2(std::sqrt(dot(across, across)), std::abs(dot(side, normal)));
            w.lean = std::max(w.lean, a * 180 / 3.14159265358979323846);
        }
    }
    w.height = sides;
    w.flatness = sides > 0 ? base / sides : 0;
    return w;
}

// A hexahedron by its corners (VTK's order: the bottom 0 1 2 3 counter-
// clockwise seen from above, the top 4 5 6 7 over them): its scaled
// Jacobian and edge ratio (Quality).
struct HexShape {
    double scaledJacobian = 1, edgeRatio = 1;
};
HexShape hexShape(const V p[8])
{
    HexShape h;
    auto unit = [](const V &v) {
        const double l = std::sqrt(dot(v, v));
        return l > 0 ? V{v[0] / l, v[1] / l, v[2] / l} : V{0, 0, 0};
    };
    for (int k = 0; k < 4; ++k) {
        // Each corner's three edges, turned so that a cube's give +1.
        const int b = k, t = k + 4;
        const V below[3] = {sub(p[(k + 1) % 4], p[b]), sub(p[(k + 3) % 4], p[b]), sub(p[t], p[b])};
        const V above[3] = {sub(p[4 + (k + 3) % 4], p[t]), sub(p[4 + (k + 1) % 4], p[t]), sub(p[b], p[t])};
        for (const V *e : {below, above})
            h.scaledJacobian = std::min(h.scaledJacobian, dot(cross(unit(e[0]), unit(e[1])), unit(e[2])));
    }
    const int edge[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    double shortest = INFINITY, longest = 0;
    for (const auto &e : edge) {
        const V d = sub(p[e[1]], p[e[0]]);
        const double l = std::sqrt(dot(d, d));
        shortest = std::min(shortest, l);
        longest = std::max(longest, l);
    }
    h.edgeRatio = shortest > 0 ? longest / shortest : INFINITY;
    return h;
}

QString count(long long n, const char *one, const char *many)
{
    return QString("%1 %2").arg(n).arg(n == 1 ? one : many);
}

} // namespace

Quality measure(vtkUnstructuredGrid *grid)
{
    Quality q;
    const vtkIdType cells = grid->GetNumberOfCells();
    q.meanRatio.assign(cells, -1);
    q.minMeanRatio = 1;
    q.minDihedral = 180;
    double sum = 0;
    vtkNew<vtkGenericCell> cell;
    std::map<vtkIdType, double> heights;  // each wedge's
    for (vtkIdType c = 0; c < cells; ++c) {
        const int type = grid->GetCellType(c);
        if (type == VTK_HEXAHEDRON || type == VTK_QUADRATIC_HEXAHEDRON || type == VTK_WEDGE
            || type == VTK_QUADRATIC_WEDGE) {
            grid->GetCell(c, cell);
            const Turned t = turned(cell);
            q.inverted += t.inverted ? 1 : 0;
            q.folded += t.folded ? 1 : 0;
            if (type == VTK_WEDGE || type == VTK_QUADRATIC_WEDGE) {
                vtkIdType n;
                const vtkIdType *pts;
                grid->GetCellPoints(c, n, pts);
                V p[6];
                for (int k = 0; k < 6; ++k)
                    grid->GetPoint(pts[k], p[k].data());
                const WedgeShape w = wedgeShape(p);
                ++q.wedges;
                q.maxLean = std::max(q.maxLean, w.lean);
                q.maxFlatness = std::max(q.maxFlatness, w.flatness);
                heights[c] = w.height;
            } else {
                vtkIdType n;
                const vtkIdType *pts;
                grid->GetCellPoints(c, n, pts);
                V p[8];
                for (int k = 0; k < 8; ++k)
                    grid->GetPoint(pts[k], p[k].data());
                const HexShape h = hexShape(p);
                q.minScaledJacobian = q.hexahedra == 0 ? h.scaledJacobian : std::min(q.minScaledJacobian, h.scaledJacobian);
                q.maxEdgeRatio = std::max(q.maxEdgeRatio, h.edgeRatio);
                ++q.hexahedra;
            }
            continue;
        }
        if (type != VTK_TETRA && type != VTK_QUADRATIC_TETRA) {
            ++q.notMeasured;
            continue;
        }
        vtkIdType n;
        const vtkIdType *pts;
        grid->GetCellPoints(c, n, pts);
        V p[10];
        for (vtkIdType k = 0; k < n && k < 10; ++k)
            grid->GetPoint(pts[k], p[k].data());
        ++q.tetrahedra;
        q.inverted += sixVolume(p) <= 0 ? 1 : 0;
        if (type == VTK_QUADRATIC_TETRA && sixVolume(p) > 0)
            q.folded += folded(p) ? 1 : 0;
        const double ratio = meanRatio(p);
        q.meanRatio[c] = ratio;
        sum += ratio;
        q.minMeanRatio = std::min(q.minMeanRatio, ratio);
        q.meanRatioBelow01 += ratio < 0.1 ? 1 : 0;
        q.meanRatioBelow03 += ratio < 0.3 ? 1 : 0;
        q.minDihedral = std::min(q.minDihedral, minDihedral(p));
    }
    // Wall layers: each layer over the one below it (the wedge whose top
    // is its base), and the step in thickness across each wall triangle.
    if (vtkDataArray *layer = grid->GetCellData()->GetArray("layer"); layer && !heights.empty()) {
        auto triangle = [&](vtkIdType c, int from) {
            vtkIdType n;
            const vtkIdType *pts;
            grid->GetCellPoints(c, n, pts);
            std::array<vtkIdType, 3> t{pts[from], pts[from + 1], pts[from + 2]};
            std::sort(t.begin(), t.end());
            return t;
        };
        std::map<std::array<vtkIdType, 3>, double> byTop;
        for (const auto &[c, h] : heights)
            byTop[triangle(c, 3)] = h;
        vtkDataArray *ratio = grid->GetPointData()->GetArray("layer thickness ratio");
        q.minGrowth = std::numeric_limits<double>::infinity();
        q.maxGrowth = 0;
        q.maxStep = 1;
        for (const auto &[c, h] : heights) {
            const int k = static_cast<int>(layer->GetTuple1(c));
            if (k >= 2) {
                const auto below = byTop.find(triangle(c, 0));
                if (below != byTop.end() && below->second > 0) {
                    q.minGrowth = std::min(q.minGrowth, h / below->second);
                    q.maxGrowth = std::max(q.maxGrowth, h / below->second);
                }
            } else if (k == 1 && ratio) {
                double least = std::numeric_limits<double>::infinity(), most = 0;
                for (vtkIdType id : triangle(c, 0)) {
                    least = std::min(least, ratio->GetTuple1(id));
                    most = std::max(most, ratio->GetTuple1(id));
                }
                if (least > 0)
                    q.maxStep = std::max(q.maxStep, most / least);
            }
        }
        q.layered = q.maxGrowth > 0 || ratio;
        if (q.maxGrowth == 0)
            q.minGrowth = 0;  // one layer: no growth to measure
    }
    if (q.tetrahedra == 0) {
        q.minMeanRatio = q.minDihedral = 0;
        return q;
    }
    q.averageMeanRatio = sum / static_cast<double>(q.tetrahedra);
    std::vector<vtkIdType> order;
    for (vtkIdType c = 0; c < cells; ++c)
        if (q.meanRatio[c] >= 0)
            order.push_back(c);
    const size_t keep = std::min<size_t>(5, order.size());
    std::partial_sort(order.begin(), order.begin() + static_cast<long>(keep), order.end(),
                      [&](vtkIdType a, vtkIdType b) {
                          return q.meanRatio[a] < q.meanRatio[b]
                                 || (q.meanRatio[a] == q.meanRatio[b] && a < b);
                      });
    q.worst.assign(order.begin(), order.begin() + static_cast<long>(keep));
    return q;
}

// The report without its wall layers (below).
static QJsonObject reportOf(const Quality &q, vtkUnstructuredGrid *grid);

QJsonObject toJson(const Quality &q, vtkUnstructuredGrid *grid)
{
    QJsonObject out = reportOf(q, grid);
    if (q.layered)
        out["wall layers"] = QJsonObject{{"growth", QJsonObject{{"min", q.minGrowth}, {"max", q.maxGrowth}}},
                                         {"step", q.maxStep}};
    return out;
}

static QJsonObject reportOf(const Quality &q, vtkUnstructuredGrid *grid)
{
    vtkDataArray *ids = grid ? grid->GetCellData()->GetArray("element id") : nullptr;
    QJsonArray worst;
    for (vtkIdType c : q.worst) {
        QJsonObject cell;
        if (ids)
            cell["element id"] = static_cast<qint64>(ids->GetTuple1(c));
        else
            cell["cell"] = static_cast<qint64>(c);
        cell["mean ratio"] = q.meanRatio[c];
        worst.append(cell);
    }
    return {
        {"format", "gridforge-mesh-quality"},
        {"version", "1.2"},  // 1.1 (2026-12-11): wedges, and wall layers where there are; 1.2: hexahedra
        {"solver ready", q.solverReady()},
        {"tetrahedra", q.tetrahedra},
        {"not measured", q.notMeasured},
        {"shape not measured", 0},  // kept for readers of 1.1: every cell checked is measured since 1.2
        {"inverted", q.inverted},
        {"folded", q.folded},
        {"mean ratio", QJsonObject{{"min", q.minMeanRatio},
                                   {"average", q.averageMeanRatio},
                                   {"below 0.3", q.meanRatioBelow03},
                                   {"below 0.1", q.meanRatioBelow01}}},
        {"smallest dihedral angle", q.minDihedral},
        {"wedges", QJsonObject{{"count", q.wedges}, {"lean", q.maxLean}, {"flatness", q.maxFlatness}}},
        {"hexahedra", QJsonObject{{"count", q.hexahedra},
                                  {"scaled jacobian", q.minScaledJacobian},
                                  {"edge ratio", q.maxEdgeRatio}}},
        {"worst", worst},
    };
}

QString elementsInWords(vtkUnstructuredGrid *grid)
{
    long long tet = 0, hex = 0, wedge = 0, other = 0;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
        switch (grid->GetCellType(c)) {
        case VTK_TETRA: case VTK_QUADRATIC_TETRA: ++tet; break;
        case VTK_HEXAHEDRON: case VTK_QUADRATIC_HEXAHEDRON: ++hex; break;
        case VTK_WEDGE: case VTK_QUADRATIC_WEDGE: ++wedge; break;
        default: ++other;
        }
    QStringList parts;
    if (tet)
        parts << count(tet, "tetrahedron", "tetrahedra");
    if (hex)
        parts << count(hex, "hexahedron", "hexahedra");
    if (wedge)
        parts << count(wedge, "wedge", "wedges");
    if (other)
        parts << count(other, "other cell", "other cells");
    if (parts.isEmpty())
        return "no elements";
    const QString last = parts.takeLast();
    return parts.isEmpty() ? last : parts.join(", ") + " and " + last;
}

QString flatWords(const Quality &q)
{
    return q.meanRatioBelow01 == 0 ? QString() : count(q.meanRatioBelow01, "element", "elements") + " very flat, where the answer is poor";
}

QStringList summary(const Quality &q)
{
    QStringList lines;
    if (q.solverReady() && q.notMeasured == 0) {
        const QString flat = flatWords(q);
        lines << "ready for a solver: no inverted or folded elements" + (flat.isEmpty() ? QString() : ", but " + flat);
    } else if (q.solverReady()) {
        lines << "no inverted or folded elements among those checked; " + count(q.notMeasured, "cell", "cells")
                     + " not checked";
    } else {
        QStringList faults;
        if (q.inverted)
            faults << count(q.inverted, "inverted element", "inverted elements");
        if (q.folded)
            faults << count(q.folded, "folded element", "folded elements");
        lines << "NOT ready for a solver: " + faults.join(", ");
    }
    if (q.tetrahedra > 0) {
        lines << QString("%1; mean ratio %2 at worst, %3 on average; smallest dihedral angle %4 degrees")
                     .arg(count(q.tetrahedra, "tetrahedron", "tetrahedra"))
                     .arg(q.minMeanRatio, 0, 'f', 3)
                     .arg(q.averageMeanRatio, 0, 'f', 3)
                     .arg(q.minDihedral, 0, 'f', 1);
        auto some = [](long long n) { return n ? QString::number(n) : QString("none"); };
        lines << QString("below 0.3: %1; below 0.1: %2").arg(some(q.meanRatioBelow03), some(q.meanRatioBelow01));
    }
    if (q.wedges > 0)
        lines << QString("%1; leaning %2 degrees from their base's normal at most; at most %3 times as wide as high")
                     .arg(count(q.wedges, "wedge", "wedges"))
                     .arg(q.maxLean, 0, 'f', 1)
                     .arg(q.maxFlatness, 0, 'f', 1);
    if (q.layered)
        lines << QString("wall layers: each %1 to %2 times as thick as the one below; the thickness steps %3 times "
                         "between neighbouring wall nodes at most")
                     .arg(q.minGrowth, 0, 'f', 3)
                     .arg(q.maxGrowth, 0, 'f', 3)
                     .arg(q.maxStep, 0, 'f', 2);
    if (q.hexahedra > 0)
        lines << QString("%1; scaled Jacobian %2 at worst (1: square corners); %3 longest edge at most %4 times %5 "
                         "shortest")
                     .arg(count(q.hexahedra, "hexahedron", "hexahedra"))
                     .arg(q.minScaledJacobian, 0, 'f', 3)
                     .arg(q.hexahedra == 1 ? "its" : "their")
                     .arg(q.maxEdgeRatio, 0, 'f', 1)
                     .arg(q.hexahedra == 1 ? "its" : "their");
    if (q.notMeasured > 0)
        lines << count(q.notMeasured, "cell", "cells")
                     + " not checked (version 1 checks tetrahedra, hexahedra and wedges)";
    return lines;
}

} // namespace gf::mesh
