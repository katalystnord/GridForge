#include "mesh/Layers.h"

#include "core/SideFaces.h"

#include "mesh/Boundary.h"
#include "mesh/BoxGrid.h"

#include <vtkCellData.h>
#include <vtkCellType.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkIntArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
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
V unit(const V &a)
{
    const double l = length(a);
    return l > 0 ? times(a, 1 / l) : a;
}

// The least d (smallest |d|) with rows[i] . d = b[i]: d = A^T y, where
// (A A^T) y = b, solved by Gaussian elimination with a little added to the
// diagonal, so that rows that say the same thing twice do no harm.
V leastMove(const std::vector<V> &rows, const std::vector<double> &b)
{
    const size_t n = rows.size();
    std::vector<std::vector<double>> m(n, std::vector<double>(n + 1, 0));
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < n; ++j)
            m[i][j] = dot(rows[i], rows[j]) + (i == j ? 1e-12 : 0);
        m[i][n] = b[i];
    }
    for (size_t c = 0; c < n; ++c) {
        size_t pivot = c;
        for (size_t r = c + 1; r < n; ++r)
            if (std::abs(m[r][c]) > std::abs(m[pivot][c]))
                pivot = r;
        std::swap(m[c], m[pivot]);
        if (std::abs(m[c][c]) < 1e-300)
            continue;
        for (size_t r = 0; r < n; ++r)
            if (r != c) {
                const double f = m[r][c] / m[c][c];
                for (size_t k = c; k <= n; ++k)
                    m[r][k] -= f * m[c][k];
            }
    }
    V d{0, 0, 0};
    for (size_t i = 0; i < n; ++i)
        if (std::abs(m[i][i]) >= 1e-300)
            d = plus(d, times(rows[i], m[i][n] / m[i][i]));
    return d;
}

// Where a ray from o along unit u first meets triangle (a, b, c), at a
// distance above 0; -1 if it does not (Moller and Trumbore's test).
double rayHits(const V &o, const V &u, const V &a, const V &b, const V &c)
{
    const V e1 = sub(b, a), e2 = sub(c, a), p = cross(u, e2);
    const double det = dot(e1, p);
    const double scale = std::max(dot(e1, e1), dot(e2, e2));
    if (std::abs(det) <= 1e-12 * scale)
        return -1;  // the ray along the triangle's plane
    const V s = sub(o, a);
    const double bu = dot(s, p) / det;
    if (bu < -1e-9 || bu > 1 + 1e-9)
        return -1;
    const V q = cross(s, e1);
    const double bv = dot(u, q) / det;
    if (bv < -1e-9 || bu + bv > 1 + 1e-9)
        return -1;
    const double t = dot(e2, q) / det;
    return t > 1e-12 * std::sqrt(scale) ? t : -1;
}

double sixVolume(const V &a, const V &b, const V &c, const V &d) { return dot(cross(sub(b, a), sub(c, a)), sub(d, a)); }

QString n6(double x) { return QString::number(x, 'g', 6); }

} // namespace

double LayerRecipe::total() const
{
    double t = 0, layer = firstThickness;
    for (int k = 0; k < layers; ++k, layer *= growth)
        t += layer;
    return t;
}

double LayerReport::coverage() const
{
    double full = 0, all = 0;
    for (const LayerFace &f : faces) {
        full += f.fullArea;
        all += f.area;
    }
    return all > 0 ? full / all : 0;
}

QStringList summary(const LayerReport &report)
{
    QStringList lines;
    lines << QString("%1 prisms; %2 % of the walls' area at the full thickness")
                 .arg(report.prisms)
                 .arg(QString::number(100 * report.coverage(), 'f', 1));
    for (const LayerFace &f : report.faces)
        lines << QString("face %1: %2 triangles, %3 asked, %4")
                     .arg(f.face)
                     .arg(f.triangles)
                     .arg(n6(f.asked))
                     .arg(f.least == f.asked ? QString("made") : QString("made %1 to %2").arg(n6(f.least), n6(f.most)));
    lines << report.reasons;
    return lines;
}

gf::core::ResultsSeries addLayers(const gf::core::ResultsSeries &mesh, const LayerRecipe &recipe, LayerReport *report,
                                  QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return gf::core::ResultsSeries{};
    };
    *report = {};
    if (mesh.points.empty() || !mesh.points.front().grid)
        return fail("no mesh to put layers on");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        if (grid->GetCellType(c) == VTK_QUADRATIC_TETRA)
            return fail("wall layers are put on linear tetrahedra; this mesh has quadratic ones (order 2)");
        // A core of cubes (Recipe::hexCore) is let be: its cubes are a cube
        // clear of the walls, the layers' room the shell's.
        if (grid->GetCellType(c) != VTK_TETRA && grid->GetCellType(c) != VTK_HEXAHEDRON)
            return fail("wall layers are put on tetrahedra (and a core of cubes); this mesh has other cells");
    }
    if (recipe.walls.empty())
        return fail("no wall is named for layers");
    if (recipe.layers < 1)
        return fail(QString("the layers are %1; one or more").arg(recipe.layers));
    if (!(recipe.firstThickness > 0))
        return fail(QString("the first layer's thickness is %1; it is above 0").arg(recipe.firstThickness));
    if (!(recipe.growth > 0))
        return fail(QString("the layers' growth is %1; it is above 0").arg(recipe.growth));

    QString unsettled;
    const Outside out = outside(mesh, &unsettled);
    if (!unsettled.isEmpty())
        return fail(unsettled);
    std::set<int> faces;
    for (const OutsideTriangle &t : out.triangles)
        faces.insert(t.face);
    // A face with no fluid on it (a block's underside, on the ground) is
    // a set of no nodes: nothing to put layers on, and no fault.
    std::set<int> walls;
    for (int w : recipe.walls) {
        const auto set = std::find_if(mesh.sets.begin(), mesh.sets.end(), [&](const gf::core::NamedSet &s) {
            return s.nodes && s.name == QString("Face%1").arg(w);
        });
        if (faces.count(w))
            walls.insert(w);
        else if (set == mesh.sets.end() || !set->members.empty())
            return fail(QString("the mesh has no face %1 for layers").arg(w));
    }
    if (walls.empty())
        return fail("there is no fluid on the faces named for layers");

    const vtkIdType nodes = grid->GetNumberOfPoints(), cells = grid->GetNumberOfCells();
    std::vector<V> x(static_cast<size_t>(nodes));
    for (vtkIdType p = 0; p < nodes; ++p)
        grid->GetPoint(p, x[size_t(p)].data());
    // The tetrahedra (and where each was among the cells), and the
    // cubes' nodes, held still.
    std::vector<std::array<vtkIdType, 4>> tet;
    std::vector<vtkIdType> cellOfTet;
    std::vector<bool> held(static_cast<size_t>(nodes), false);
    for (vtkIdType c = 0; c < cells; ++c) {
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        if (grid->GetCellType(c) == VTK_TETRA) {
            tet.push_back({p[0], p[1], p[2], p[3]});
            cellOfTet.push_back(c);
        } else {
            for (vtkIdType k = 0; k < n; ++k)
                held[size_t(p[k])] = true;
        }
    }

    // Each outside node's faces, each with its normal there (the angle-
    // weighted mean of its triangles' outward normals).
    std::vector<std::map<int, V>> normalsAt(static_cast<size_t>(nodes));
    for (const OutsideTriangle &t : out.triangles) {
        const V n = unit(cross(sub(x[size_t(t.corners[1])], x[size_t(t.corners[0])]),
                               sub(x[size_t(t.corners[2])], x[size_t(t.corners[0])])));
        for (int k = 0; k < 3; ++k) {
            const vtkIdType v = t.corners[size_t(k)];
            const V a = unit(sub(x[size_t(t.corners[size_t((k + 1) % 3)])], x[size_t(v)])),
                    b = unit(sub(x[size_t(t.corners[size_t((k + 2) % 3)])], x[size_t(v)]));
            const double angle = std::acos(std::clamp(dot(a, b), -1.0, 1.0));
            V &sum = normalsAt[size_t(v)][t.face];
            sum = plus(sum, times(n, angle));
        }
    }
    // The faces between two solids (twoboxes' x = 10) are faces without
    // layers too, from inside: their nodes slide in them and a wall node
    // on their rim moves along them, so each solid keeps its volume
    // (review 2026-11-28: the face had moved 0.22 mm, 1009.4 and 990.6
    // mm3). Their triangles are the tetrahedra's sides between cells of
    // two solids, each on the inside face whose Face<n> set holds its
    // three corners, its normal turned out of the lower-numbered solid.
    {
        std::vector<int> solidOf(static_cast<size_t>(cells), 0);
        std::map<int, const std::vector<vtkIdType> *> faceSets;
        for (const gf::core::NamedSet &s : mesh.sets) {
            bool number = false;
            if (!s.nodes && s.name.startsWith("Solid")) {
                const int k = s.name.mid(5).toInt(&number);
                for (vtkIdType c : number ? s.members : std::vector<vtkIdType>{})
                    solidOf[size_t(c)] = k;
            } else if (s.nodes && s.name.startsWith("Face")) {
                const int f = s.name.mid(4).toInt(&number);
                if (number && !faces.count(f))  // a face inside, not on the outside
                    faceSets[f] = &s.members;
            }
        }
        std::vector<std::vector<int>> insideFacesAt(static_cast<size_t>(nodes));
        for (const auto &[f, members] : faceSets)
            for (vtkIdType v : *members)
                insideFacesAt[size_t(v)].push_back(f);
        static const int sides[4][3] = {{0, 1, 3}, {1, 2, 3}, {2, 0, 3}, {0, 2, 1}};  // VTK's, out of the cell
        std::map<std::array<vtkIdType, 3>, std::pair<size_t, int>> seen;  // side -> (tetrahedron, its side)
        for (size_t t = 0; t < tet.size(); ++t)
            for (int k = 0; k < 4; ++k) {
                std::array<vtkIdType, 3> key{tet[t][size_t(sides[k][0])], tet[t][size_t(sides[k][1])],
                                             tet[t][size_t(sides[k][2])]};
                std::sort(key.begin(), key.end());
                const auto [at, fresh] = seen.emplace(key, std::pair{t, k});
                if (fresh)
                    continue;
                const auto [u, ku] = at->second;
                const int a = solidOf[size_t(cellOfTet[u])], b = solidOf[size_t(cellOfTet[t])];
                if (a == b || a == 0 || b == 0)
                    continue;
                // The inside face holding all three corners; on none or on
                // several (a side whose corners are all on its rim), none.
                int face = 0, holding = 0;
                for (int f : insideFacesAt[size_t(key[0])])
                    if (std::count(insideFacesAt[size_t(key[1])].begin(), insideFacesAt[size_t(key[1])].end(), f)
                        && std::count(insideFacesAt[size_t(key[2])].begin(), insideFacesAt[size_t(key[2])].end(), f)) {
                        face = f;
                        ++holding;
                    }
                if (holding != 1)
                    continue;
                // The side as the lower-numbered solid's cell has it, out of it.
                const size_t from = a < b ? u : t;
                const int side = a < b ? ku : k;
                const std::array<vtkIdType, 3> c{tet[from][size_t(sides[side][0])], tet[from][size_t(sides[side][1])],
                                                 tet[from][size_t(sides[side][2])]};
                const V n = unit(cross(sub(x[size_t(c[1])], x[size_t(c[0])]), sub(x[size_t(c[2])], x[size_t(c[0])])));
                for (int i = 0; i < 3; ++i) {
                    const vtkIdType v = c[size_t(i)];
                    const V p = unit(sub(x[size_t(c[size_t((i + 1) % 3)])], x[size_t(v)])),
                            q = unit(sub(x[size_t(c[size_t((i + 2) % 3)])], x[size_t(v)]));
                    const double angle = std::acos(std::clamp(dot(p, q), -1.0, 1.0));
                    V &sum = normalsAt[size_t(v)][face];
                    sum = plus(sum, times(n, angle));
                }
            }
    }
    for (auto &m : normalsAt)
        for (auto &[f, n] : m)
            n = unit(n);
    std::vector<bool> onWall(static_cast<size_t>(nodes), false), outsideNode(static_cast<size_t>(nodes), false);
    for (vtkIdType v = 0; v < nodes; ++v)
        for (const auto &[f, n] : normalsAt[size_t(v)]) {
            outsideNode[size_t(v)] = true;
            onWall[size_t(v)] = onWall[size_t(v)] || walls.count(f);
        }

    // Layers end in a face without them by sliding along it; where that
    // face turns away from the fluid (a part's own edge) it does not go
    // on into the fluid, and sliding would draw it out into a fin that is
    // not on the part.
    for (const auto &[e, pair] : out.edges) {
        if (pair.size() != 2)
            continue;
        const OutsideTriangle &one = out.triangles[size_t(pair[0])], &other = out.triangles[size_t(pair[1])];
        if (walls.count(one.face) == walls.count(other.face))
            continue;
        const OutsideTriangle &with = walls.count(one.face) ? one : other, &without = walls.count(one.face) ? other : one;
        const V n = unit(cross(sub(x[size_t(with.corners[1])], x[size_t(with.corners[0])]),
                               sub(x[size_t(with.corners[2])], x[size_t(with.corners[0])])));
        const V along = unit(sub(x[size_t(e.second)], x[size_t(e.first)]));
        V to{0, 0, 0};
        for (vtkIdType w : without.corners)
            if (w != e.first && w != e.second)
                to = sub(x[size_t(w)], x[size_t(e.first)]);
        to = unit(sub(to, times(along, dot(to, along))));
        if (dot(to, n) > 0.05)  // some 3 degrees past straight on
            return fail(QString("layers on Face%1 cannot end at its edge with Face%2, which turns away from it there: "
                                "give Face%2 layers too")
                            .arg(with.face)
                            .arg(without.face));
    }

    for (vtkIdType v = 0; v < nodes; ++v)
        if (onWall[size_t(v)] && held[size_t(v)])
            return fail(QString("a wall for layers touches a cube of the core at (%1, %2, %3); the core is to be a "
                                "cube clear of the walls")
                            .arg(x[size_t(v)][0])
                            .arg(x[size_t(v)][1])
                            .arg(x[size_t(v)][2]));
    // Each wall node's move for the whole thickness: the thickness from
    // every wall face it is on, along every other face it is on.
    const double total = recipe.total();
    std::vector<V> move(static_cast<size_t>(nodes), V{0, 0, 0});
    std::vector<double> scale(static_cast<size_t>(nodes), 1);
    std::vector<QString> why(static_cast<size_t>(nodes));
    for (vtkIdType v = 0; v < nodes; ++v) {
        if (!onWall[size_t(v)])
            continue;
        std::vector<V> rows;
        std::vector<double> b;
        for (const auto &[f, n] : normalsAt[size_t(v)]) {
            rows.push_back(walls.count(f) ? times(n, -1) : n);
            b.push_back(walls.count(f) ? 1 : 0);
        }
        move[size_t(v)] = times(leastMove(rows, b), total);
    }

    // The wall opposite: each wall node may take at most four tenths of
    // the room along its move, so that layers from both sides leave a
    // fifth of it between them for the tetrahedra (snappyHexMesh caps its
    // layers by their share of the distance to the middle likewise).
    // Only a wall nearer than the move over four tenths counts: the triangles
    // whose boxes the way there meets are all that need be asked.
    double sides = 0;
    std::vector<std::pair<V, V>> boxes;
    for (const OutsideTriangle &t : out.triangles) {
        V low = x[size_t(t.corners[0])], high = low;
        for (vtkIdType c : t.corners)
            for (size_t d = 0; d < 3; ++d)
                low[d] = std::min(low[d], x[size_t(c)][d]), high[d] = std::max(high[d], x[size_t(c)][d]);
        const double side = std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
        sides += side;
        for (size_t d = 0; d < 3; ++d)
            low[d] -= 1e-6 * side, high[d] += 1e-6 * side;
        boxes.emplace_back(low, high);
    }
    BoxGrid sorted(boxes.empty() ? 1 : sides / double(boxes.size()));
    for (const auto &[low, high] : boxes)
        sorted.add(low, high);
    for (vtkIdType v = 0; v < nodes; ++v) {
        if (!onWall[size_t(v)] || length(move[size_t(v)]) == 0)
            continue;
        const V u = unit(move[size_t(v)]);
        double nearest = -1;
        const double reach = 1.000001 * length(move[size_t(v)]) / 0.4;
        V low = x[size_t(v)], high = low;
        for (size_t d = 0; d < 3; ++d)
            (u[d] < 0 ? low : high)[d] += u[d] * reach;
        sorted.touching(low, high, [&](int i) {
            const OutsideTriangle &t = out.triangles[size_t(i)];
            if (std::find(t.corners.begin(), t.corners.end(), v) != t.corners.end())
                return;
            const double h = rayHits(x[size_t(v)], u, x[size_t(t.corners[0])], x[size_t(t.corners[1])], x[size_t(t.corners[2])]);
            if (h > 0 && (nearest < 0 || h < nearest))
                nearest = h;
        });
        const double asked = length(move[size_t(v)]);
        if (nearest > 0 && asked > 0.4 * nearest) {
            scale[size_t(v)] = 0.4 * nearest / asked;
            why[size_t(v)] = QString("the wall opposite is %1 mm away").arg(n6(nearest));
        }
    }

    // The nodes' neighbours, for spreading the moves inside.
    std::vector<std::set<vtkIdType>> next(static_cast<size_t>(nodes));
    for (const auto &t : tet)
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                if (i != j)
                    next[size_t(t[size_t(i)])].insert(t[size_t(j)]);
    // A node on faces without layers slides in them: its move with the
    // part across each such face taken out (on two, along their line; on
    // three or more, it stays).
    auto slide = [&](vtkIdType v, V d) {
        std::vector<V> across;
        for (const auto &[f, n] : normalsAt[size_t(v)])
            if (!walls.count(f))
                across.push_back(n);
        if (across.size() >= 3)
            return V{0, 0, 0};
        if (across.size() == 2) {
            const V line = unit(cross(across[0], across[1]));
            return length(line) > 0 ? times(line, dot(d, line)) : V{0, 0, 0};
        }
        if (across.size() == 1)
            return sub(d, times(across[0], dot(d, across[0])));
        return d;
    };

    std::vector<V> shift(static_cast<size_t>(nodes), V{0, 0, 0});
    auto spread = [&] {
        for (vtkIdType v = 0; v < nodes; ++v)
            shift[size_t(v)] = onWall[size_t(v)] ? times(move[size_t(v)], scale[size_t(v)]) : V{0, 0, 0};
        // Gauss-Seidel on the mean of the neighbours' moves, the wall
        // nodes held, until it settles.
        for (int round = 0; round < 500; ++round) {
            double change = 0;
            for (vtkIdType v = 0; v < nodes; ++v) {
                if (onWall[size_t(v)] || held[size_t(v)])
                    continue;
                V mean{0, 0, 0};
                for (vtkIdType w : next[size_t(v)])
                    mean = plus(mean, shift[size_t(w)]);
                mean = times(mean, 1.0 / double(next[size_t(v)].size()));
                if (outsideNode[size_t(v)])
                    mean = slide(v, mean);
                change = std::max(change, length(sub(mean, shift[size_t(v)])));
                shift[size_t(v)] = mean;
            }
            if (change <= 1e-12 * total)
                break;
        }
    };
    // A tetrahedron at its moved corners (a wall node at the layers'
    // inner end) keeps a tenth of its volume at least, or the walls near
    // it are thinned.
    auto turned = [&](size_t c) {
        V p[4];
        for (int k = 0; k < 4; ++k)
            p[k] = plus(x[size_t(tet[c][size_t(k)])], shift[size_t(tet[c][size_t(k)])]);
        const double was = sixVolume(x[size_t(tet[c][0])], x[size_t(tet[c][1])], x[size_t(tet[c][2])], x[size_t(tet[c][3])]);
        return sixVolume(p[0], p[1], p[2], p[3]) < 0.1 * was;
    };
    int rounds = 0;
    for (;; ++rounds) {
        spread();
        std::set<vtkIdType> thin;
        for (size_t c = 0; c < tet.size(); ++c)
            if (turned(c)) {
                std::set<vtkIdType> near;
                for (vtkIdType v : tet[c])
                    if (onWall[size_t(v)])
                        near.insert(v);
                if (near.empty())
                    for (vtkIdType v : tet[c])
                        for (vtkIdType w : next[size_t(v)])
                            if (onWall[size_t(w)])
                                near.insert(w);
                thin.insert(near.begin(), near.end());
            }
        if (thin.empty())
            break;
        if (rounds == 40) {
            // Said at the node thinned most, and how far (forty cuts of 0.8
            // at most: about 0.00013 of the thickness, not "a hundredth").
            const vtkIdType most = *std::min_element(thin.begin(), thin.end(), [&](vtkIdType p, vtkIdType q) {
                return scale[size_t(p)] < scale[size_t(q)];
            });
            return fail(QString("the layers do not fit behind the walls near (%1, %2, %3), even thinned to %4 of "
                                "their thickness")
                            .arg(x[size_t(most)][0])
                            .arg(x[size_t(most)][1])
                            .arg(x[size_t(most)][2])
                            .arg(scale[size_t(most)], 0, 'g', 2));
        }
        for (vtkIdType v : thin) {
            scale[size_t(v)] *= 0.8;
            const QString turning = "a tetrahedron behind it would turn over";
            if (why[size_t(v)].isEmpty())
                why[size_t(v)] = turning;
            else if (!why[size_t(v)].endsWith(turning))
                why[size_t(v)] += "; then " + turning;
        }
    }

    // The new mesh: the nodes as they were (a wall node stays on its
    // wall), moved where the spread moved them; the layers' nodes after.
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    vtkDataArray *oldIds = grid->GetPointData()->GetArray("node id");
    vtkNew<vtkIntArray> nodeIds;
    nodeIds->SetName("node id");
    long long lastId = 0;
    for (vtkIdType v = 0; v < nodes; ++v) {
        const V p = onWall[size_t(v)] ? x[size_t(v)] : plus(x[size_t(v)], shift[size_t(v)]);
        points->InsertNextPoint(p.data());
        const long long id = oldIds ? static_cast<long long>(oldIds->GetTuple1(v)) : v + 1;
        nodeIds->InsertNextValue(int(id));
        lastId = std::max(lastId, id);
    }
    // Each layer's share of the thickness, from the wall.
    std::vector<double> reach(size_t(recipe.layers) + 1, 0);
    for (int k = 1, layer = 0; k <= recipe.layers; ++k, ++layer)
        reach[size_t(k)] = reach[size_t(k - 1)] + recipe.firstThickness * std::pow(recipe.growth, layer);
    std::vector<std::vector<vtkIdType>> layerNode(static_cast<size_t>(nodes));
    for (vtkIdType v = 0; v < nodes; ++v) {
        if (!onWall[size_t(v)])
            continue;
        layerNode[size_t(v)].push_back(v);
        for (int k = 1; k <= recipe.layers; ++k) {
            const V p = plus(x[size_t(v)], times(shift[size_t(v)], reach[size_t(k)] / total));
            layerNode[size_t(v)].push_back(points->InsertNextPoint(p.data()));
            nodeIds->InsertNextValue(int(++lastId));
        }
    }
    auto inner = [&](vtkIdType v) { return onWall[size_t(v)] ? layerNode[size_t(v)].back() : v; };

    auto out3 = vtkSmartPointer<vtkUnstructuredGrid>::New();
    out3->SetPoints(points);
    out3->GetPointData()->AddArray(nodeIds);
    vtkDataArray *oldElements = grid->GetCellData()->GetArray("element id");
    vtkNew<vtkIntArray> elementIds;
    elementIds->SetName("element id");
    vtkNew<vtkIntArray> layerOf;
    layerOf->SetName("layer");
    long long lastElement = 0;
    // The cells in their order, so the solids' element sets still hold:
    // each tetrahedron at its wall nodes' inner ends, each cube as it was.
    for (vtkIdType c = 0; c < cells; ++c) {
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        std::vector<vtkIdType> ids(p, p + n);
        if (grid->GetCellType(c) == VTK_TETRA)
            for (vtkIdType &v : ids)
                v = inner(v);
        out3->InsertNextCell(grid->GetCellType(c), n, ids.data());
        const long long id = oldElements ? static_cast<long long>(oldElements->GetTuple1(c)) : c + 1;
        elementIds->InsertNextValue(int(id));
        layerOf->InsertNextValue(0);
        lastElement = std::max(lastElement, id);
    }
    // The tetrahedron each outside triangle is on, for its solid.
    std::map<std::array<vtkIdType, 3>, size_t> tetOf;  // -> the cell, among all
    for (size_t c = 0; c < tet.size(); ++c)
        for (const auto &s : std::array<std::array<int, 3>, 4>{{{0, 1, 3}, {1, 2, 3}, {2, 0, 3}, {0, 2, 1}}}) {
            std::array<vtkIdType, 3> key{tet[c][size_t(s[0])], tet[c][size_t(s[1])], tet[c][size_t(s[2])]};
            std::sort(key.begin(), key.end());
            tetOf[key] = size_t(cellOfTet[c]);
        }
    std::map<size_t, std::vector<vtkIdType>> prismsOfTet;
    for (const OutsideTriangle &t : out.triangles) {
        if (!walls.count(t.face))
            continue;
        std::array<vtkIdType, 3> key = t.corners;
        std::sort(key.begin(), key.end());
        const size_t owner = tetOf[key];
        for (int k = 1; k <= recipe.layers; ++k) {
            // VTK's wedge: its base (on the wall side) turned away from its
            // top, as the outside triangle is.
            const vtkIdType ids[6] = {layerNode[size_t(t.corners[0])][size_t(k - 1)],
                                      layerNode[size_t(t.corners[1])][size_t(k - 1)],
                                      layerNode[size_t(t.corners[2])][size_t(k - 1)],
                                      layerNode[size_t(t.corners[0])][size_t(k)],
                                      layerNode[size_t(t.corners[1])][size_t(k)],
                                      layerNode[size_t(t.corners[2])][size_t(k)]};
            prismsOfTet[owner].push_back(out3->InsertNextCell(VTK_WEDGE, 6, ids));
            elementIds->InsertNextValue(int(++lastElement));
            layerOf->InsertNextValue(k);
            ++report->prisms;
        }
    }
    out3->GetCellData()->AddArray(elementIds);
    out3->GetCellData()->AddArray(layerOf);
    vtkNew<vtkDoubleArray> ratio;
    ratio->SetName("layer thickness ratio");
    ratio->SetNumberOfTuples(out3->GetNumberOfPoints());
    ratio->Fill(0);
    for (vtkIdType v = 0; v < nodes; ++v)
        if (onWall[size_t(v)])
            ratio->SetValue(v, scale[size_t(v)]);
    out3->GetPointData()->AddArray(ratio);
    // The input's field data, copied, so that the input keeps its own.
    vtkNew<vtkFieldData> fields;
    fields->ShallowCopy(grid->GetFieldData());
    out3->SetFieldData(fields);
    // The face of each outside side, carried over (core/SideFaces). A
    // wall's triangles stay where they were, the prisms' bases. A side on
    // a face without layers that touches a wall moves to its wall nodes'
    // inner ends, and beside it each layer's quadrilateral stands on the
    // same face, along each of its edges between two wall nodes.
    if (const std::map<gf::core::SideKey, int> before = gf::core::sideFaces(grid); !before.empty()) {
        std::map<gf::core::SideKey, int> after = before;
        for (const auto &[key, face] : before) {
            std::vector<vtkIdType> corners;
            for (vtkIdType v : key)
                if (v >= 0)
                    corners.push_back(v);
            const bool touches = std::any_of(corners.begin(), corners.end(), [&](vtkIdType v) { return onWall[size_t(v)]; });
            if (walls.count(face) || !touches || corners.size() != 3)
                continue;
            after.erase(key);
            std::vector<vtkIdType> moved;
            for (vtkIdType v : corners)
                moved.push_back(inner(v));
            after[gf::core::sideKey(moved)] = face;
            for (size_t i = 0; i < 3; ++i) {
                const vtkIdType a = corners[i], b = corners[(i + 1) % 3];
                if (!onWall[size_t(a)] || !onWall[size_t(b)])
                    continue;
                for (int k = 1; k <= recipe.layers; ++k)
                    after[gf::core::sideKey({layerNode[size_t(a)][size_t(k - 1)], layerNode[size_t(b)][size_t(k - 1)],
                                             layerNode[size_t(b)][size_t(k)], layerNode[size_t(a)][size_t(k)]})] = face;
            }
        }
        gf::core::setSideFaces(out3, after);
    }

    // The sets: a face's nodes with the layers' nodes on it (a face
    // without layers, where they end); a solid's with its prisms and
    // their nodes.
    gf::core::ResultsSeries result;
    for (const gf::core::NamedSet &s : mesh.sets) {
        gf::core::NamedSet n = s;
        bool ok = false;
        const int f = s.name.startsWith("Face") ? s.name.mid(4).toInt(&ok) : 0;
        if (s.nodes && ok && !walls.count(f)) {
            for (vtkIdType v : s.members)
                if (onWall[size_t(v)])
                    n.members.insert(n.members.end(), layerNode[size_t(v)].begin() + 1, layerNode[size_t(v)].end());
        } else if (s.name.startsWith("Solid")) {
            std::set<vtkIdType> members(s.members.begin(), s.members.end());
            if (s.nodes) {
                for (vtkIdType v : s.members)
                    if (onWall[size_t(v)])
                        members.insert(layerNode[size_t(v)].begin() + 1, layerNode[size_t(v)].end());
            } else {
                for (vtkIdType c : s.members)
                    if (const auto it = prismsOfTet.find(size_t(c)); it != prismsOfTet.end())
                        members.insert(it->second.begin(), it->second.end());
            }
            n.members.assign(members.begin(), members.end());
        }
        result.sets.push_back(n);
    }

    // The report: each wall face, its least and most thickness made, and
    // the reasons, the thinnest first.
    std::map<int, LayerFace> byFace;
    for (const OutsideTriangle &t : out.triangles) {
        if (!walls.count(t.face))
            continue;
        LayerFace &f = byFace[t.face];
        f.face = t.face;
        f.asked = total;
        const double area = 0.5 * length(cross(sub(x[size_t(t.corners[1])], x[size_t(t.corners[0])]),
                                               sub(x[size_t(t.corners[2])], x[size_t(t.corners[0])])));
        bool full = true;
        for (vtkIdType v : t.corners) {
            const double made = total * scale[size_t(v)];
            f.least = f.triangles == 0 && v == t.corners[0] ? made : std::min(f.least, made);
            f.most = std::max(f.most, made);
            full = full && scale[size_t(v)] == 1;
        }
        ++f.triangles;
        f.area += area;
        f.fullArea += full ? area : 0;
    }
    for (const auto &[n, f] : byFace)
        report->faces.push_back(f);
    std::vector<std::pair<double, QString>> reasons;
    std::set<QString> said;
    std::vector<vtkIdType> order;
    for (vtkIdType v = 0; v < nodes; ++v)
        if (onWall[size_t(v)] && scale[size_t(v)] < 1)
            order.push_back(v);
    std::sort(order.begin(), order.end(), [&](vtkIdType a, vtkIdType b) { return scale[size_t(a)] < scale[size_t(b)]; });
    for (vtkIdType v : order) {
        int face = 0;
        for (const auto &[f, n] : normalsAt[size_t(v)])
            if (walls.count(f) && !face)
                face = f;
        const QString key = QString("%1 %2").arg(face).arg(why[size_t(v)]);
        if (!said.insert(key).second)
            continue;
        report->reasons << QString("face %1: %2 of %3 mm at (%4, %5, %6): %7")
                               .arg(face)
                               .arg(n6(total * scale[size_t(v)]), n6(total), n6(x[size_t(v)][0]), n6(x[size_t(v)][1]),
                                    n6(x[size_t(v)][2]))
                               .arg(why[size_t(v)]);
    }

    result.points.push_back({0.0, out3});
    QStringList wallNames;
    for (int w : walls)
        wallNames << QString::number(w);
    result.provenance = mesh.provenance;
    result.provenance << QString("wall layers: GridForge's, on faces %1: %2 layers from %3, growing by %4, %5 in all; "
                                 "%6 prisms; %7 % of the walls' area at the full thickness")
                             .arg(wallNames.join(", "))
                             .arg(recipe.layers)
                             .arg(n6(recipe.firstThickness), n6(recipe.growth), n6(total))
                             .arg(report->prisms)
                             .arg(QString::number(100 * report->coverage(), 'f', 1));
    if (rounds > 0)
        result.provenance << QString("wall layers thinned in %1 rounds where a tetrahedron behind them would turn over")
                                 .arg(rounds);
    return result;
}

} // namespace gf::mesh
