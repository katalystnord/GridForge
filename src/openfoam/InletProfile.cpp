#include "openfoam/InletProfile.h"

#include <array>
#include <cmath>
#include <numeric>
#include <set>

namespace gf::openfoam {

namespace {

using Point = std::array<double, 3>;

Point minus(const Point &a, const Point &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double dot(const Point &a, const Point &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double twiceArea(const Point &a, const Point &b, const Point &c)
{
    const Point u = minus(b, a), v = minus(c, a);
    return std::sqrt(std::max(0.0, dot(u, u) * dot(v, v) - dot(u, v) * dot(u, v)));
}

struct Triangle {
    std::array<int, 3> node;
    double area;
};

} // namespace

std::map<QString, std::vector<double>> developedProfile(const gf::core::PolyMesh &mesh, const QStringList &inlets,
                                                        const QStringList &walls, QString *error)
{
    // The unknowns: each corner of the inlet's faces, and each face's middle.
    std::map<int, int> number;  // point of the mesh -> unknown
    std::vector<Point> at;
    std::vector<Triangle> triangles;
    struct Face {
        int middle;
        size_t first, count;  // its triangles
    };
    std::map<QString, std::vector<Face>> faces;
    for (const gf::core::PolyPatch &patch : mesh.patches) {
        if (!inlets.contains(patch.name))
            continue;
        for (int f = patch.start; f < patch.start + patch.size; ++f) {
            const std::vector<int> &loop = mesh.faces[size_t(f)];
            Point middle{};
            for (int p : loop)
                for (int d = 0; d < 3; ++d)
                    middle[size_t(d)] += mesh.points[size_t(p)][size_t(d)] / double(loop.size());
            const int m = int(at.size());
            at.push_back(middle);
            std::vector<int> corners;
            for (int p : loop) {
                const auto [it, fresh] = number.emplace(p, int(at.size()));
                if (fresh)
                    at.push_back(mesh.points[size_t(p)]);
                corners.push_back(it->second);
            }
            faces[patch.name].push_back({m, triangles.size(), loop.size()});
            for (size_t k = 0; k < corners.size(); ++k) {
                const int a = corners[k], b = corners[(k + 1) % corners.size()];
                triangles.push_back({{m, a, b}, 0.5 * twiceArea(middle, at[size_t(a)], at[size_t(b)])});
            }
        }
    }
    const size_t n = at.size();
    if (n == 0) {
        *error = "the inlet has no faces";
        return {};
    }
    std::vector<char> still(n, 0);
    for (const gf::core::PolyPatch &patch : mesh.patches)
        if (walls.contains(patch.name))
            for (int f = patch.start; f < patch.start + patch.size; ++f)
                for (int p : mesh.faces[size_t(f)])
                    if (const auto it = number.find(p); it != number.end())
                        still[size_t(it->second)] = 1;

    // The pieces that hang together, each by its lowest unknown.
    std::vector<int> piece(n);
    std::iota(piece.begin(), piece.end(), 0);
    auto root = [&](int k) {
        while (piece[size_t(k)] != k)
            k = piece[size_t(k)] = piece[size_t(piece[size_t(k)])];
        return k;
    };
    for (const Triangle &t : triangles)
        for (int k : {1, 2}) {
            const int a = root(t.node[0]), b = root(t.node[size_t(k)]);
            piece[size_t(std::max(a, b))] = std::min(a, b);
        }
    std::set<int> held;
    for (size_t k = 0; k < n; ++k)
        if (still[k])
            held.insert(root(int(k)));
    for (size_t k = 0; k < n; ++k)
        if (!held.count(root(int(k)))) {
            *error = "a fully developed flow is slowed by the walls around it, and no wall meets the inlet; give its speed "
                     "as uniform";
            return {};
        }

    // Linear elements: a corner's row is what the opposite edges give, their
    // dot product over four times the area.
    std::vector<std::map<int, double>> rows(n);
    std::vector<double> load(n, 0);
    for (const Triangle &t : triangles) {
        if (!(t.area > 0))
            continue;
        std::array<Point, 3> opposite;
        for (size_t i = 0; i < 3; ++i)
            opposite[i] = minus(at[size_t(t.node[(i + 2) % 3])], at[size_t(t.node[(i + 1) % 3])]);
        for (size_t i = 0; i < 3; ++i) {
            load[size_t(t.node[i])] += t.area / 3;
            for (size_t j = 0; j < 3; ++j)
                rows[size_t(t.node[i])][t.node[j]] += dot(opposite[i], opposite[j]) / (4 * t.area);
        }
    }
    // Conjugate gradients over the free ones, each scaled by its diagonal.
    std::vector<double> w(n, 0), r(n, 0), z(n, 0), p(n, 0), q(n, 0);
    auto dots = [&](const std::vector<double> &a, const std::vector<double> &b) {
        double s = 0;
        for (size_t k = 0; k < n; ++k)
            s += a[k] * b[k];
        return s;
    };
    auto scaled = [&] {
        for (size_t k = 0; k < n; ++k) {
            const auto it = rows[k].find(int(k));
            z[k] = still[k] || it == rows[k].end() || !(it->second > 0) ? 0 : r[k] / it->second;
        }
    };
    for (size_t k = 0; k < n; ++k)
        r[k] = still[k] ? 0 : load[k];
    scaled();
    p = z;
    double rz = dots(r, z);
    const double first = rz;
    for (size_t turn = 0; turn < 10 * n + 100 && rz > 1e-24 * first; ++turn) {
        for (size_t k = 0; k < n; ++k) {
            double s = 0;
            if (!still[k])
                for (const auto &[j, a] : rows[k])
                    s += a * p[size_t(j)];
            q[k] = s;
        }
        const double step = rz / dots(p, q);
        for (size_t k = 0; k < n; ++k)
            w[k] += step * p[k], r[k] -= step * q[k];
        scaled();
        const double next = dots(r, z);
        for (size_t k = 0; k < n; ++k)
            p[k] = z[k] + next / rz * p[k];
        rz = next;
    }

    // Each face's own mean, then each piece's made 1.
    std::map<int, std::pair<double, double>> total;  // piece -> flow, area
    std::map<QString, std::vector<double>> out;
    std::map<QString, std::vector<int>> of;
    for (const auto &[name, list] : faces)
        for (const Face &f : list) {
            double flow = 0, area = 0;
            for (size_t k = f.first; k < f.first + f.count; ++k) {
                const Triangle &t = triangles[k];
                flow += t.area * (w[size_t(t.node[0])] + w[size_t(t.node[1])] + w[size_t(t.node[2])]) / 3;
                area += t.area;
            }
            out[name].push_back(area > 0 ? flow / area : 0);
            of[name].push_back(root(f.middle));
            auto &[flows, areas] = total[of[name].back()];
            flows += flow, areas += area;
        }
    for (auto &[name, values] : out)
        for (size_t k = 0; k < values.size(); ++k) {
            const auto &[flows, areas] = total[of[name][k]];
            values[k] *= flows > 0 ? areas / flows : 0;
        }
    error->clear();
    return out;
}

} // namespace gf::openfoam
