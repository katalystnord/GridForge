#include "openfoam/DualResults.h"

#include "core/Stress.h"

#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkPointData.h>

#include <array>
#include <cmath>
#include <tuple>

namespace gf::openfoam {

namespace {

using V = std::array<double, 3>;

V sub(const V &a, const V &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double dot(const V &a, const V &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// A face's area vector and centre (the area-weighted centres of the
// triangles of its fan from the mean of its points).
std::pair<V, V> areaAndCentre(const gf::core::PolyMesh &mesh, const std::vector<int> &face)
{
    V mean{0, 0, 0};
    for (int p : face)
        for (int k = 0; k < 3; ++k)
            mean[size_t(k)] += mesh.points[size_t(p)][size_t(k)] / double(face.size());
    V area{0, 0, 0}, centre{0, 0, 0};
    double total = 0;
    for (size_t k = 0; k < face.size(); ++k) {
        const V &a = mesh.points[size_t(face[k])], &b = mesh.points[size_t(face[(k + 1) % face.size()])];
        const V u = sub(a, mean), v = sub(b, mean);
        const V n{0.5 * (u[1] * v[2] - u[2] * v[1]), 0.5 * (u[2] * v[0] - u[0] * v[2]), 0.5 * (u[0] * v[1] - u[1] * v[0])};
        const double m = std::sqrt(dot(n, n));
        for (int i = 0; i < 3; ++i) {
            area[size_t(i)] += n[size_t(i)];
            centre[size_t(i)] += m * (mean[size_t(i)] + a[size_t(i)] + b[size_t(i)]) / 3;
        }
        total += m;
    }
    if (total > 0)
        for (double &c : centre)
            c /= total;
    else
        centre = mean;
    return {area, centre};
}

} // namespace

// The mesh to put results on: its points, cells and their arrays, without the
// tables a mesh carries for its maker (its boundary's faces, its edges), which
// a results file would hold again in every block at every time kept: 1.8 GB of
// a cylinder's 1.9 (2026-12-24).
vtkSmartPointer<vtkUnstructuredGrid> withoutTables(vtkUnstructuredGrid *grid)
{
    auto out = vtkSmartPointer<vtkUnstructuredGrid>::New();
    out->ShallowCopy(grid);
    out->SetFieldData(vtkSmartPointer<vtkFieldData>::New());
    return out;
}

std::vector<double> nodeValues(const gf::core::PolyMesh &dual, const std::vector<std::array<double, 3>> &nodes,
                               const FieldFile &field, QString *error)
{
    const size_t n = size_t(field.components), cells = size_t(dual.cells);
    if (nodes.size() != size_t(dual.nodes())) {
        *error = QString("%1 nodes for a dual of %2").arg(nodes.size()).arg(dual.nodes());
        return {};
    }
    std::vector<double> value(cells * n, 0);
    if (field.internal.uniform) {
        for (size_t c = 0; c < cells; ++c)
            for (size_t k = 0; k < n; ++k)
                value[c * n + k] = field.internal.data[k];
    } else if (field.internal.data.size() != cells * n) {
        *error = QString("a field of %1 cells on a mesh of %2").arg(field.internal.data.size() / std::max<size_t>(n, 1)).arg(cells);
        return {};
    } else
        value = field.internal.data;

    // Each face's centre; each cell's centre, as OpenFOAM's (pyramids from
    // the mean of its faces' centres, each weighted by its volume).
    std::vector<V> faceCentre(dual.faces.size()), faceArea(dual.faces.size());
    for (size_t f = 0; f < dual.faces.size(); ++f)
        std::tie(faceArea[f], faceCentre[f]) = areaAndCentre(dual, dual.faces[f]);
    std::vector<V> guess(cells, V{0, 0, 0});
    std::vector<int> count(cells, 0);
    auto add = [&](size_t c, size_t f) {
        for (int k = 0; k < 3; ++k)
            guess[c][size_t(k)] += faceCentre[f][size_t(k)];
        ++count[c];
    };
    for (size_t f = 0; f < dual.faces.size(); ++f) {
        add(size_t(dual.owner[f]), f);
        if (f < dual.neighbour.size())
            add(size_t(dual.neighbour[f]), f);
    }
    for (size_t c = 0; c < cells; ++c)
        for (double &g : guess[c])
            g /= std::max(count[c], 1);
    std::vector<V> moment(cells, V{0, 0, 0});
    std::vector<double> volume(cells, 0);
    auto pyramid = [&](size_t c, size_t f, double side) {
        const double v = side * dot(faceArea[f], sub(faceCentre[f], guess[c])) / 3;
        volume[c] += v;
        for (int k = 0; k < 3; ++k)
            moment[c][size_t(k)] += v * (0.75 * faceCentre[f][size_t(k)] + 0.25 * guess[c][size_t(k)]);
    };
    for (size_t f = 0; f < dual.faces.size(); ++f) {
        pyramid(size_t(dual.owner[f]), f, 1);
        if (f < dual.neighbour.size())
            pyramid(size_t(dual.neighbour[f]), f, -1);
    }
    std::vector<V> centre(cells);
    for (size_t c = 0; c < cells; ++c)
        for (int k = 0; k < 3; ++k)
            centre[c][size_t(k)] = volume[c] != 0 ? moment[c][size_t(k)] / volume[c] : guess[c][size_t(k)];

    // What each cell sees around it: its neighbours' centres and values.
    // Not its boundary faces' values: OpenFOAM gives a traction face the
    // cell's value and the gradient along the face's normal alone, which
    // is off wherever the cell's centre is not on that normal (the box:
    // 7.5e-5 mm off with them, 2.3e-6 without; OpenFOAM's own values at
    // the centres, 8.6e-7).
    struct Seen {
        size_t cell;
        V at;
        const double *value;
    };
    std::vector<std::vector<Seen>> around(cells);
    for (size_t f = 0; f < dual.neighbour.size(); ++f) {
        const size_t o = size_t(dual.owner[f]), m = size_t(dual.neighbour[f]);
        around[o].push_back({o, centre[m], &value[m * n]});
        around[m].push_back({m, centre[o], &value[o * n]});
    }
    // Each node: its cell's value carried from the cell's centre to the
    // node by the cell's least-squares gradient (weights 1/|d|^2, as
    // OpenFOAM's leastSquares), exact for a field linear in space.
    std::vector<double> out(cells * n, 0);
    for (size_t c = 0; c < cells; ++c) {
        double m[3][3] = {}, r[3][6] = {};
        for (const Seen &s : around[c]) {
            const V d = sub(s.at, centre[c]);
            const double w = 1 / std::max(dot(d, d), 1e-300);
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j)
                    m[i][j] += w * d[size_t(i)] * d[size_t(j)];
                for (size_t k = 0; k < n; ++k)
                    r[i][k] += w * d[size_t(i)] * (s.value[k] - value[c * n + k]);
            }
        }
        // m^-1 by its cofactors; a cell that sees too little keeps its value.
        const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
                         - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                         + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
        const V to = sub(nodes[size_t(dual.nodeOfCell(int(c)))], centre[c]);
        for (size_t k = 0; k < n; ++k)
            out[c * n + k] = value[c * n + k];
        if (!(std::abs(det) > 1e-12 * std::pow(m[0][0] + m[1][1] + m[2][2], 3)))
            continue;
        double inv[3][3];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                const int a = (j + 1) % 3, b = (j + 2) % 3, e = (i + 1) % 3, g = (i + 2) % 3;
                inv[i][j] = (m[a][e] * m[b][g] - m[a][g] * m[b][e]) / det;
            }
        for (size_t k = 0; k < n; ++k) {
            double change = 0;
            for (int i = 0; i < 3; ++i) {
                double grad = 0;
                for (int j = 0; j < 3; ++j)
                    grad += inv[i][j] * r[j][k];
                change += grad * to[size_t(i)];
            }
            out[c * n + k] += change;
        }
    }
    // A node with several cells (at a part's sharp edge): their mean.
    std::vector<int> has(nodes.size(), 1);
    for (size_t c = nodes.size(); c < cells; ++c) {
        const size_t v = size_t(dual.nodeOfCell(int(c)));
        ++has[v];
        for (size_t k = 0; k < n; ++k)
            out[v * n + k] += out[c * n + k];
    }
    out.resize(nodes.size() * n);
    for (size_t v = 0; v < nodes.size(); ++v)
        for (size_t k = 0; k < n; ++k)
            out[v * n + k] /= has[v];
    error->clear();
    return out;
}

gf::core::ResultsSeries dualResults(const gf::core::ResultsSeries &mesh, const gf::core::PolyMesh &dual,
                                    const FieldFile &displacement, const FieldFile &stress, double toLength,
                                    double toPascals, const std::set<QString> &held, QString *error)
{
    if (mesh.points.empty() || !mesh.points.front().grid) {
        *error = "no mesh";
        return {};
    }
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    if (grid->GetNumberOfPoints() != dual.nodes()) {
        *error = QString("a dual of %1 nodes for a mesh of %2").arg(dual.nodes()).arg(grid->GetNumberOfPoints());
        return {};
    }
    if (displacement.components != 3 || stress.components != 6) {
        *error = "the displacement must be a vector field and the stress a symmetric tensor field";
        return {};
    }
    std::vector<std::array<double, 3>> at(size_t(grid->GetNumberOfPoints()));
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p)
        grid->GetPoint(p, at[size_t(p)].data());
    const std::vector<double> d = nodeValues(dual, at, displacement, error);
    if (d.empty())
        return {};
    const std::vector<double> s = nodeValues(dual, at, stress, error);
    if (s.empty())
        return {};

    const vtkSmartPointer<vtkUnstructuredGrid> out = withoutTables(grid);
    const vtkIdType nodes = grid->GetNumberOfPoints();
    vtkNew<vtkDoubleArray> u, sigma;
    u->SetName("displacement");
    u->SetNumberOfComponents(3);
    for (int k = 0; k < 3; ++k)
        u->SetComponentName(k, k == 0 ? "x" : k == 1 ? "y" : "z");
    u->SetNumberOfTuples(nodes);
    sigma->SetName("stress");
    sigma->SetNumberOfComponents(6);
    const char *names[6] = {"xx", "yy", "zz", "xy", "yz", "zx"};
    for (int k = 0; k < 6; ++k)
        sigma->SetComponentName(k, names[k]);
    sigma->SetNumberOfTuples(nodes);
    // OpenFOAM's symmTensor is (xx xy xz yy yz zz); CalculiX's order is
    // (xx yy zz xy yz zx).
    const int from[6] = {0, 3, 5, 1, 4, 2};
    for (vtkIdType p = 0; p < nodes; ++p) {
        for (int k = 0; k < 3; ++k)
            u->SetComponent(p, k, d[size_t(p) * 3 + size_t(k)] * toLength);
        for (int k = 0; k < 6; ++k)
            sigma->SetComponent(p, k, s[size_t(p) * 6 + size_t(from[k])] / toPascals);
    }
    // Reactions: the stress on each held face (OpenFOAM's own, xx xy xz yy
    // yz zz) times its outward area, in m2, summed at its cell's node.
    vtkNew<vtkDoubleArray> reaction;
    reaction->SetName("reaction");
    reaction->SetNumberOfComponents(3);
    for (int k = 0; k < 3; ++k)
        reaction->SetComponentName(k, k == 0 ? "x" : k == 1 ? "y" : "z");
    reaction->SetNumberOfTuples(nodes);
    reaction->Fill(0);
    for (const gf::core::PolyPatch &p : dual.patches) {
        if (!held.count(p.name))
            continue;
        // A symmetry patch's value is not written: OpenFOAM's symmetry
        // condition takes it as the mean of the cell's tensor and its
        // mirror image across the face, (T + R T R) / 2, R = I - 2 n n.
        const auto it = stress.patches.find(p.name);
        const bool mirrored = it == stress.patches.end();
        if (!mirrored && !it->second.uniform && it->second.data.size() != size_t(p.size) * 6) {
            *error = QString("patch %1: %2 stresses on %3 faces").arg(p.name).arg(it->second.data.size() / 6).arg(p.size);
            return {};
        }
        if (mirrored && (stress.internal.uniform ? stress.internal.data.size() != 6 : stress.internal.data.size() != size_t(dual.cells) * 6)) {
            *error = QString("the stress on patch %1 is not in the file, for its reactions").arg(p.name);
            return {};
        }
        for (int k = 0; k < p.size; ++k) {
            const size_t f = size_t(p.start + k);
            const V area = areaAndCentre(dual, dual.faces[f]).first;
            const double square = 1 / (toLength * toLength);
            double own[6];
            const double *t = nullptr;
            if (mirrored) {
                const double *c = stress.internal.uniform ? stress.internal.data.data()
                                                          : &stress.internal.data[size_t(dual.owner[f]) * 6];
                const double length = std::sqrt(dot(area, area));
                const V n{area[0] / length, area[1] / length, area[2] / length};
                const double m[3][3] = {{c[0], c[1], c[2]}, {c[1], c[3], c[4]}, {c[2], c[4], c[5]}};
                double r[3][3], half[3][3];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        r[i][j] = (i == j ? 1 : 0) - 2 * n[size_t(i)] * n[size_t(j)];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j) {
                        double rtr = 0;
                        for (int a = 0; a < 3; ++a)
                            for (int b = 0; b < 3; ++b)
                                rtr += r[i][a] * m[a][b] * r[b][j];
                        half[i][j] = 0.5 * (m[i][j] + rtr);
                    }
                own[0] = half[0][0], own[1] = half[0][1], own[2] = half[0][2];
                own[3] = half[1][1], own[4] = half[1][2], own[5] = half[2][2];
                t = own;
            } else
                t = it->second.uniform ? it->second.data.data() : &it->second.data[size_t(k) * 6];
            // sigma . S, sigma symmetric: rows (xx xy xz), (xy yy yz), (xz yz zz).
            const double force[3] = {(t[0] * area[0] + t[1] * area[1] + t[2] * area[2]) * square,
                                     (t[1] * area[0] + t[3] * area[1] + t[4] * area[2]) * square,
                                     (t[2] * area[0] + t[4] * area[1] + t[5] * area[2]) * square};
            const vtkIdType node = dual.nodeOfCell(dual.owner[f]);
            for (int c = 0; c < 3; ++c)
                reaction->SetComponent(node, c, reaction->GetComponent(node, c) + force[c]);
        }
    }
    out->GetPointData()->AddArray(u);
    out->GetPointData()->AddArray(sigma);
    out->GetPointData()->AddArray(reaction);
    gf::core::addDerivedStresses(out, sigma);

    gf::core::ResultsSeries series;
    series.points.push_back({1, out, {}});
    series.sets = mesh.sets;
    series.provenance = mesh.provenance;
    error->clear();
    return series;
}

gf::core::ResultsSeries dualFlowResults(const gf::core::ResultsSeries &mesh, const gf::core::PolyMesh &dual,
                                        const FieldFile &velocity, const FieldFile &pressure, double toSpeed,
                                        double toPressure, const std::set<QString> &walls, QString *error)
{
    if (mesh.points.empty() || !mesh.points.front().grid) {
        *error = "no mesh";
        return {};
    }
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    if (grid->GetNumberOfPoints() != dual.nodes()) {
        *error = QString("a dual of %1 nodes for a mesh of %2").arg(dual.nodes()).arg(grid->GetNumberOfPoints());
        return {};
    }
    if (velocity.components != 3 || pressure.components != 1) {
        *error = "the velocity must be a vector field and the pressure a scalar field";
        return {};
    }
    std::vector<std::array<double, 3>> at(size_t(grid->GetNumberOfPoints()));
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p)
        grid->GetPoint(p, at[size_t(p)].data());
    const std::vector<double> u = nodeValues(dual, at, velocity, error);
    if (u.empty())
        return {};
    const std::vector<double> p = nodeValues(dual, at, pressure, error);
    if (p.empty())
        return {};
    // The nodes on a wall: their cells' faces on a wall patch.
    std::vector<char> onWall(size_t(dual.cells), 0);
    for (const gf::core::PolyPatch &patch : dual.patches)
        if (walls.count(patch.name))
            for (int f = patch.start; f < patch.start + patch.size; ++f)
                onWall[size_t(dual.nodeOfCell(dual.owner[size_t(f)]))] = 1;

    const vtkSmartPointer<vtkUnstructuredGrid> out = withoutTables(grid);
    vtkNew<vtkDoubleArray> v, speed, pr;
    v->SetName("velocity");
    v->SetNumberOfComponents(3);
    v->SetNumberOfTuples(grid->GetNumberOfPoints());
    speed->SetName("speed");
    speed->SetNumberOfTuples(grid->GetNumberOfPoints());
    pr->SetName("pressure");
    pr->SetNumberOfTuples(grid->GetNumberOfPoints());
    for (vtkIdType k = 0; k < grid->GetNumberOfPoints(); ++k) {
        const size_t c = size_t(k);
        double w[3] = {0, 0, 0};
        if (!onWall[c])
            for (int j = 0; j < 3; ++j)
                w[j] = u[c * 3 + size_t(j)] * toSpeed;
        v->SetTuple(k, w);
        speed->SetValue(k, std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]));
        pr->SetValue(k, p[c] * toPressure);
    }
    out->GetPointData()->AddArray(v);
    out->GetPointData()->AddArray(speed);
    out->GetPointData()->AddArray(pr);

    gf::core::ResultsSeries series;
    series.points.push_back({1, out, {}});
    series.sets = mesh.sets;
    series.provenance = mesh.provenance;
    error->clear();
    return series;
}

} // namespace gf::openfoam
