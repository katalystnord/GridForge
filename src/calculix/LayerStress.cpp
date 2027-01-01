#include "calculix/LayerStress.h"

#include "calculix/InpWriter.h"
#include "core/Orientation.h"

#include <QJsonArray>

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkIdList.h>
#include <vtkNew.h>
#include <vtkPointData.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <set>

namespace gf::calculix {

const char *const kFilmStressFirst = "STRESS in the film, first side (derived)";
const char *const kFilmStressFar = "STRESS in the film, far side (derived)";

namespace {

using Vec = std::array<double, 3>;
using Six = std::array<double, 6>;

double dot(const Vec &a, const Vec &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec cross(const Vec &a, const Vec &b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
Vec less(const Vec &a, const Vec &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec unit(Vec v)
{
    const double l = std::sqrt(dot(v, v));
    for (double &d : v)
        d /= l;
    return v;
}

// A prism as it lies in the film: its group, its rim, its neighbor further in.
struct Prism {
    vtkIdType cell = -1, above = -1;
    int layer = -1;
    bool rim = false;
    Vec middle{};            // of its first side, as it was made
    std::array<vtkIdType, 6> corners{};
    std::array<double, 2> x{};  // the material's X by the first side's two edges from its first corner
    Vec way{}, across{};        // X and Y laid in the film, as it was made
    double thick = 0;
};

// A pull through the film below this share of the largest stress along it is not told from none.
constexpr double kTold = 1e-5;

struct Extreme {
    double value = 0, time = 0;
    Vec at{};
    bool any = false, rim = false;
    void take(double v, double t, const Vec &where, bool atRim)
    {
        if (std::isfinite(v) && (!any || v > value))
            *this = {v, t, where, true, atRim};
    }
};

QString four(double v) { return QString::number(std::abs(v) < 1e-12 ? 0 : v, 'g', 4); }

// The largest, and where it is at the rim, also the largest away from it.
QString words(const Extreme &all, const Extreme &inside, double sign, const QString &unit, bool times)
{
    QString out = QString("%1 %2 at (%3, %4, %5)").arg(four(sign * all.value), unit, four(all.at[0]), four(all.at[1]), four(all.at[2]));
    if (times)
        out += QString(", time %1").arg(all.time, 0, 'g', 6);
    if (all.rim)
        out += inside.any ? QString(", by the rim; %1 away from it").arg(four(sign * inside.value)) : QString(", by the rim");
    return out;
}
QJsonObject json(const Extreme &all, const Extreme &inside, double sign)
{
    QJsonObject out{{"stress", sign * all.value}, {"at", QJsonArray{all.at[0], all.at[1], all.at[2]}}, {"time", all.time}, {"by the rim", all.rim}};
    if (inside.any)
        out["away from the rim"] = sign * inside.value;
    return out;
}

// `v` at the first place of `at` (0, 0), by the plane nearest to all of them, and how it rises along the two ways;
// its own, and no rise, where they are too few or in a row.
Vec plane(const std::vector<std::array<double, 2>> &at, const std::vector<double> &v)
{
    double a[3][4] = {};
    for (size_t k = 0; k < at.size(); ++k) {
        const double r[4] = {1, at[k][0], at[k][1], v[k]};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 4; ++j)
                a[i][j] += r[i] * r[j];
    }
    auto det = [&](int c0, int c1, int c2) {
        return a[0][c0] * (a[1][c1] * a[2][c2] - a[1][c2] * a[2][c1]) - a[0][c1] * (a[1][c0] * a[2][c2] - a[1][c2] * a[2][c0])
               + a[0][c2] * (a[1][c0] * a[2][c1] - a[1][c1] * a[2][c0]);
    };
    const double whole = det(0, 1, 2);
    if (at.size() < 4 || !(whole > 1e-6 * a[0][0] * a[1][1] * a[2][2]))
        return {v.front(), 0, 0};
    return {det(3, 1, 2) / whole, det(0, 3, 2) / whole, det(0, 1, 3) / whole};
}

} // namespace

std::vector<PointStresses> pointStresses(const QByteArray &dat)
{
    std::vector<PointStresses> out;
    bool in = false;
    for (qsizetype at = 0; at < dat.size();) {
        qsizetype end = dat.indexOf('\n', at);
        if (end < 0)
            end = dat.size();
        const QByteArrayView line(dat.constData() + at, end - at);
        at = end + 1;
        if (line.contains("(elem, integ.pnt.,sxx,syy,szz,sxy,sxz,syz)")) {
            in = true;
            PointStresses next;
            next.time = line.sliced(line.lastIndexOf(' ') + 1).trimmed().toDouble();
            out.push_back(next);
            continue;
        }
        if (!in || line.trimmed().isEmpty())
            continue;
        const char *from = line.data();  // ends at a newline or the array's own 0, so the numbers do
        char *to = nullptr;
        const long long element = std::strtoll(from, &to, 10);
        if (to == from || to > line.data() + line.size()) {
            in = false;  // another table's head
            continue;
        }
        std::strtol(to, &to, 10);
        Six s{};
        for (double &v : s)
            v = std::strtod(to, &to);
        auto &elements = out.back().elements;
        if (elements.empty() || elements.back().first != element)
            elements.push_back({element, {}});
        elements.back().second.push_back(s);
    }
    return out;
}

std::array<Six, 2> prismSides(const std::vector<Six> &nine)
{
    const double g = std::sqrt(0.6);
    std::array<Six, 2> out{};
    for (size_t k = 0; k < 6; ++k) {
        double level[3] = {0, 0, 0};
        for (size_t p = 0; p < 9 && p < nine.size(); ++p)
            level[p / 3] += nine[p][k] / 3;
        const double slope = (level[2] - level[0]) / (2 * g), bow = ((level[0] + level[2]) / 2 - level[1]) / (g * g);
        out[0][k] = level[1] - slope + bow;
        out[1][k] = level[1] + slope + bow;
    }
    return out;
}

std::vector<std::pair<double, bool>> largeSteps(const QByteArray &deck)
{
    std::vector<std::pair<double, bool>> out;
    bool times = false;
    for (const QByteArray &row : deck.split('\n')) {
        const QByteArray line = row.trimmed().toUpper();
        if (line.startsWith("**") || line.isEmpty())
            continue;
        if (times && !line.startsWith('*')) {
            const QList<QByteArray> n = line.split(',');
            if (const double period = n.value(1).trimmed().toDouble(); period > 0)
                out.back().first += period - 1;
        }
        times = line.startsWith("*STATIC") && !out.empty();
        if (line.startsWith("*STEP"))
            out.push_back({(out.empty() ? 0 : out.back().first) + 1, line.contains("NLGEOM") && !line.contains("NLGEOM=NO")});
    }
    return out;
}

QStringList addLayerStress(gf::core::ResultsSeries &results, const gf::core::Setup &setup, const QByteArray &dat, const QByteArray &deck, QJsonObject *report, QString *why)
{
    const bool asked = std::any_of(setup.steps.begin(), setup.steps.end(), [](const gf::core::AnalysisStep &s) { return s.output.contains(gf::core::kStressByLayer); });
    if (!asked || results.points.empty())
        return {};
    auto cannot = [&](const QString &what) {
        *why = what;
        return QStringList();
    };
    vtkUnstructuredGrid *mesh = results.points.front().grid;
    vtkDataArray *ids = mesh->GetCellData()->GetArray("element id");
    std::vector<QString> layers;
    std::vector<int> layerOf(size_t(mesh->GetNumberOfCells()), -1);
    for (const auto &[group, material] : setup.assign)
        for (const gf::core::NamedSet &s : results.sets)
            if (!s.nodes && (s.name == group || s.name == inpName(group))) {
                for (vtkIdType c : s.members)
                    layerOf[size_t(c)] = int(layers.size());
                layers.push_back(group);
                break;
            }
    std::vector<Prism> prisms;
    std::map<long long, size_t> byId;
    std::map<std::array<vtkIdType, 3>, size_t> standing;  // by the corners of its first side
    std::map<std::pair<vtkIdType, vtkIdType>, int> shared; // a side's edge: how many prisms have it
    auto triangle = [](const Prism &p, size_t from) {
        std::array<vtkIdType, 3> t{p.corners[from], p.corners[from + 1], p.corners[from + 2]};
        std::sort(t.begin(), t.end());
        return t;
    };
    auto edge = [](const Prism &p, size_t k) { return std::minmax(p.corners[k], p.corners[(k + 1) % 3]); };
    vtkNew<vtkIdList> at;
    for (vtkIdType c = 0; c < mesh->GetNumberOfCells(); ++c) {
        if (mesh->GetCellType(c) != VTK_QUADRATIC_WEDGE)
            continue;
        mesh->GetCellPoints(c, at);
        Prism p;
        p.cell = c, p.layer = layerOf[size_t(c)];
        Vec x[3];
        for (int k = 0; k < 6; ++k) {
            p.corners[size_t(k)] = at->GetId(k);
            if (k < 3)
                mesh->GetPoint(at->GetId(k), x[k].data());
        }
        for (size_t d = 0; d < 3; ++d)
            p.middle[d] = (x[0][d] + x[1][d] + x[2][d]) / 3;
        // The material's X laid in the film, and said by the triangle's own two edges: so it goes where they go.
        const Vec a = less(x[1], x[0]), b = less(x[2], x[0]), n = unit(cross(a, b));
        Vec way{1, 0, 0};
        if (p.layer >= 0)
            if (const auto axes = gf::core::orientationAxes(setup.orientationOf(layers[size_t(p.layer)]), p.middle))
                way = (*axes)[0];
        if (std::abs(dot(way, n)) > 0.999)  // straight through it: the model's axis most square to that
            way = gf::core::mostSquare(n);
        const double aa = dot(a, a), ab = dot(a, b), bb = dot(b, b), wa = dot(way, a), wb = dot(way, b), det = aa * bb - ab * ab;
        p.x = {(wa * bb - wb * ab) / det, (wb * aa - wa * ab) / det};
        for (size_t d = 0; d < 3; ++d)
            p.way[d] = p.x[0] * a[d] + p.x[1] * b[d];
        p.way = unit(p.way), p.across = cross(n, p.way);
        for (size_t k = 3; k < 6; ++k) {
            Vec far;
            mesh->GetPoint(p.corners[k], far.data());
            p.thick += dot(less(far, x[k - 3]), n) / 3;
        }
        byId[ids ? static_cast<long long>(ids->GetTuple1(c)) : c + 1] = prisms.size();
        standing[triangle(p, 0)] = prisms.size();
        for (size_t k = 0; k < 3; ++k)
            ++shared[edge(p, k)];
        prisms.push_back(p);
    }
    if (prisms.empty())
        return cannot("the mesh has no film's prisms");
    for (Prism &p : prisms) {
        for (size_t k = 0; k < 3; ++k)
            p.rim = p.rim || shared[edge(p, k)] == 1;
        if (const auto next = standing.find(triangle(p, 3)); next != standing.end())
            p.above = vtkIdType(next->second);
    }
    // The prisms about each one at its own height, itself first, and where they lie along its X and Y.
    std::map<vtkIdType, std::vector<size_t>> about;
    for (size_t k = 0; k < prisms.size(); ++k)
        for (size_t c = 0; c < 3; ++c)
            about[prisms[k].corners[c]].push_back(k);
    std::vector<std::vector<size_t>> near(prisms.size());
    std::vector<std::vector<std::array<double, 2>>> nearAt(prisms.size());
    for (size_t k = 0; k < prisms.size(); ++k) {
        const Prism &p = prisms[k];
        near[k] = {k};
        for (size_t c = 0; c < 3; ++c)
            for (size_t other : about[p.corners[c]])
                if (prisms[other].layer == p.layer && std::find(near[k].begin(), near[k].end(), other) == near[k].end())
                    near[k].push_back(other);
        for (size_t other : near[k])
            nearAt[k].push_back({dot(less(prisms[other].middle, p.middle), p.way), dot(less(prisms[other].middle, p.middle), p.across)});
    }
    // Where something may drag along a side: what is held, moved, pushed by a force, or touched there.
    std::set<QString> dragged;
    for (const gf::core::Support &s : setup.supports)
        dragged.insert(s.group);  // a spring too: how much it carries is not looked up
    for (const gf::core::AnalysisStep &s : setup.steps) {
        for (const gf::core::Support &held : s.supports)
            dragged.insert(held.group);
        for (const gf::core::Load &l : s.loads)
            if (l.kind != gf::core::Load::Kind::Pressure)
                dragged.insert(l.group);
    }
    for (const gf::core::Contact &c : setup.contacts)
        dragged.insert({c.dependent, c.independent});
    // A group has a side of a prism where it has all its corners; two groups that meet at a corner have none together.
    using Nodes = std::vector<std::set<vtkIdType>>;
    auto has = [](const Nodes &groups, const Prism &p, size_t from) {
        return std::any_of(groups.begin(), groups.end(), [&](const auto &g) { return g.count(p.corners[from]) && g.count(p.corners[from + 1]) && g.count(p.corners[from + 2]); });
    };
    Nodes held, pressed;
    for (const gf::core::NamedSet &s : results.sets)
        if (s.nodes && std::any_of(dragged.begin(), dragged.end(), [&](const QString &g) { return s.name == g || s.name == inpName(g); }))
            held.emplace_back(s.members.begin(), s.members.end());
    for (const gf::core::AnalysisStep &s : setup.steps)
        for (const gf::core::Load &l : s.loads)
            for (const gf::core::NamedSet &of : results.sets)
                if (l.kind == gf::core::Load::Kind::Pressure && of.nodes && (of.name == l.group || of.name == inpName(l.group)))
                    pressed.emplace_back(of.members.begin(), of.members.end());
    auto isPressed = [&](const Prism &p, size_t from) { return has(pressed, p, from); };
    auto isFree = [&](const Prism &p, size_t from) { return !has(held, p, from); };
    std::vector<bool> under(prisms.size(), false);
    for (const Prism &p : prisms)
        if (p.above >= 0)
            under[size_t(p.above)] = true;
    const std::vector<PointStresses> printed = pointStresses(dat);
    const std::vector<std::pair<double, bool>> steps = largeSteps(deck);
    std::vector<bool> lowest(prisms.size(), true);  // of its layer
    for (const Prism &p : prisms)
        if (p.above >= 0 && prisms[size_t(p.above)].layer == p.layer)
            lowest[size_t(p.above)] = false;
    // By layer, side (first, far), way (X, Y), and the most and the least: everywhere, and away from the rim.
    struct Both {
        Extreme all, inside;
        void take(double v, double t, const Prism &p)
        {
            all.take(v, t, p.middle, p.rim);
            if (!p.rim)
                inside.take(v, t, p.middle, false);
        }
    };
    std::map<std::array<int, 4>, Both> ofLayers;
    std::map<std::pair<int, int>, std::array<Both, 2>> ofBorders;  // the pull apart, the shear
    int states = 0;
    double along = 0;  // the largest stress along the film, which the rest is measured by
    for (gf::core::TimePoint &t : results.points) {
        const auto block = std::find_if(printed.begin(), printed.end(), [&](const PointStresses &p) { return std::abs(p.time - t.time) <= 1e-6 * std::max(1.0, std::abs(t.time)); });
        if (block == printed.end() || !t.name.isEmpty())
            continue;
        ++states;
        const auto step = std::find_if(steps.begin(), steps.end(), [&](const auto &s) { return t.time <= s.first * (1 + 1e-6); });
        vtkDataArray *moved = step != steps.end() && step->second ? t.grid->GetPointData()->GetArray("DISP") : nullptr;
        vtkNew<vtkDoubleArray> sides[2];
        for (int s = 0; s < 2; ++s) {
            sides[s]->SetName(s ? kFilmStressFar : kFilmStressFirst);
            sides[s]->SetNumberOfComponents(6);
            const char *const names[6] = {"X", "Y", "THROUGH", "XY", "Y-THROUGH", "X-THROUGH"};
            for (int k = 0; k < 6; ++k)
                sides[s]->SetComponentName(k, names[k]);
            sides[s]->SetNumberOfTuples(mesh->GetNumberOfCells());
            sides[s]->Fill(NAN);
        }
        std::vector<std::optional<std::array<Six, 2>>> inFilm(prisms.size());
        std::vector<Vec> normals(prisms.size());               // as it lies now
        std::vector<std::array<Vec, 2>> ways(prisms.size());  // its X and Y too
        for (const auto &[id, nine] : block->elements) {
            const auto which = byId.find(id);
            if (which == byId.end())
                continue;
            if (nine.size() != 9)
                return cannot(QString("CalculiX printed %1 points of a prism, not 9").arg(nine.size()));
            const Prism &p = prisms[which->second];
            const std::array<Six, 2> model = prismSides(nine);
            std::array<Six, 2> film;
            for (size_t side = 0; side < 2; ++side) {
                Vec x[3];
                for (size_t k = 0; k < 3; ++k) {
                    Vec by{};
                    mesh->GetPoint(p.corners[3 * side + k], x[k].data());
                    if (moved)
                        moved->GetTuple(p.corners[3 * side + k], by.data());
                    for (size_t d = 0; d < 3; ++d)
                        x[k][d] += by[d];
                }
                const Vec a = less(x[1], x[0]), b = less(x[2], x[0]);
                // A prism's triangles turn the way its volume is above 0: this points from the first side to the far one.
                const Vec n = unit(cross(a, b));
                Vec way;
                for (size_t d = 0; d < 3; ++d)
                    way[d] = p.x[0] * a[d] + p.x[1] * b[d];
                way = unit(way);
                const std::array<Vec, 3> axes{way, cross(n, way), n};
                if (side == 0)
                    normals[which->second] = n, ways[which->second] = {axes[0], axes[1]};
                const Six &s = model[side];  // xx, yy, zz, xy, xz, yz
                auto in = [&](size_t i, size_t j) {
                    const Vec &e = axes[j];
                    return dot(axes[i], {s[0] * e[0] + s[3] * e[1] + s[4] * e[2], s[3] * e[0] + s[1] * e[1] + s[5] * e[2], s[4] * e[0] + s[5] * e[1] + s[2] * e[2]});
                };
                film[side] = {in(0, 0), in(1, 1), in(2, 2), in(0, 1), in(1, 2), in(0, 2)};
            }
            inFilm[which->second] = film;
        }
        // Through the film the stress is small beside that along it, and scatters from prism to prism.
        const auto raw = inFilm;
        // What the layer's own stresses pull it along by, for each thickness of it, at its first side and its far one.
        std::vector<std::array<Vec, 2>> pulls(prisms.size());
        const Vec none{NAN, NAN, NAN};
        std::vector<std::array<Vec, 2>> shears(prisms.size(), {none, none});
        std::vector<Vec> middles(prisms.size(), none);  // the shear, meaned over the thickness
        for (size_t k = 0; k < prisms.size(); ++k) {
            if (!raw[k] || !std::all_of(near[k].begin(), near[k].end(), [&](size_t o) { return raw[o].has_value(); }))
                continue;
            const Prism &p = prisms[k];
            auto fit = [&](size_t side, size_t c) {
                std::vector<double> v;
                for (size_t other : near[k])
                    v.push_back((*raw[other])[side][c]);
                return plane(nearAt[k], v);
            };
            for (size_t side : {0, 1}) {
                for (size_t c : {2, 4, 5})
                    (*inFilm[k])[side][c] = NAN;
                const Vec x = fit(side, 0), y = fit(side, 1), xy = fit(side, 3);
                for (size_t d = 0; d < 3; ++d)
                    pulls[k][side][d] = (x[1] + xy[2]) * p.way[d] + (xy[1] + y[2]) * p.across[d];
            }
        }
        for (size_t k = 0; k < prisms.size(); ++k) {
            if (under[k])
                continue;
            std::vector<size_t> stack;
            for (vtkIdType p = vtkIdType(k); p >= 0 && inFilm[size_t(p)]; p = prisms[size_t(p)].above)
                stack.push_back(size_t(p));
            const bool firstFree = !stack.empty() && isFree(prisms[stack.front()], 0), farFree = !stack.empty() && isFree(prisms[stack.back()], 3);
            if (!firstFree && !farFree)
                continue;  // nothing to start from
            // From the first side up, each layer hands on what it is pulled by; at a far side left free nothing is
            // left, and what is, is shared out over the thickness, or taken off where only that side is free.
            std::vector<Vec> shear{Vec{}};
            std::vector<double> height{0};
            for (size_t p : stack) {
                Vec next = shear.back();
                for (size_t d = 0; d < 3; ++d)
                    next[d] -= (pulls[p][0][d] + pulls[p][1][d]) / 2 * prisms[p].thick;
                shear.push_back(next);
                height.push_back(height.back() + prisms[p].thick);
            }
            const Vec left = shear.back();
            for (size_t h = 0; farFree && h < shear.size(); ++h)
                for (size_t d = 0; d < 3; ++d)
                    shear[h][d] -= left[d] * (firstFree ? height[h] / height.back() : 1);
            for (size_t p = 0; p < stack.size(); ++p) {
                const size_t k2 = stack[p];
                shears[k2] = {shear[p], shear[p + 1]};
                for (size_t d = 0; d < 3; ++d)  // a parabola between the two
                    middles[k2][d] = (shear[p][d] + shear[p + 1][d]) / 2 + (pulls[k2][1][d] - pulls[k2][0][d]) * prisms[k2].thick / 12;
                for (size_t side : {0, 1}) {
                    (*inFilm[k2])[side][4] = dot(shear[p + side], prisms[k2].across);
                    (*inFilm[k2])[side][5] = dot(shear[p + side], prisms[k2].way);
                }
            }
        }
        // The same way through the film: what its shear hands on, and what the stress along it pulls by where it is bent.
        for (size_t k = 0; k < prisms.size(); ++k) {
            if (under[k])
                continue;
            std::vector<size_t> stack;
            for (vtkIdType p = vtkIdType(k); p >= 0 && inFilm[size_t(p)]; p = prisms[size_t(p)].above)
                stack.push_back(size_t(p));
            const bool firstFree = !stack.empty() && isFree(prisms[stack.front()], 0) && !isPressed(prisms[stack.front()], 0),
                       farFree = !stack.empty() && isFree(prisms[stack.back()], 3) && !isPressed(prisms[stack.back()], 3);
            if (!firstFree && !farFree)
                continue;
            std::vector<double> pull{0}, height{0};
            for (size_t p : stack) {
                const Prism &here = prisms[p];
                auto fit = [&](const std::function<double(size_t)> &of) {
                    std::vector<double> v;
                    for (size_t other : near[p])
                        v.push_back(of(other));
                    return plane(nearAt[p], v);
                };
                double gain = -fit([&](size_t o) { return dot(middles[o], here.way); })[1] - fit([&](size_t o) { return dot(middles[o], here.across); })[2];
                // How the film's normal leans from place to place, by the film's own two ways there.
                Vec lean[3];
                for (size_t d = 0; d < 3; ++d)
                    lean[d] = fit([&](size_t o) { return normals[o][d]; });
                const Vec alongX{lean[0][1], lean[1][1], lean[2][1]}, alongY{lean[0][2], lean[1][2], lean[2][2]};
                const Six &a = (*inFilm[p])[0], &b = (*inFilm[p])[1];
                gain += (a[0] + b[0]) / 2 * dot(ways[p][0], alongX) + (a[1] + b[1]) / 2 * dot(ways[p][1], alongY)
                        + (a[3] + b[3]) / 2 * (dot(ways[p][0], alongY) + dot(ways[p][1], alongX));
                pull.push_back(pull.back() + gain * here.thick);
                height.push_back(height.back() + here.thick);
            }
            const double left = pull.back();
            for (size_t h = 0; farFree && h < pull.size(); ++h)
                pull[h] -= left * (firstFree ? height[h] / height.back() : 1);
            for (size_t p = 0; p < stack.size(); ++p)
                for (size_t side : {0, 1})
                    (*inFilm[stack[p]])[side][2] = pull[p + side];
        }
        for (size_t k = 0; k < prisms.size(); ++k)
            if (inFilm[k])
                for (size_t side : {0, 1}) {
                    sides[side]->SetTuple(prisms[k].cell, (*inFilm[k])[side].data());
                    for (size_t way : {0, 1})
                        along = std::max(along, std::abs((*inFilm[k])[side][way]));
                }
        for (size_t k = 0; k < prisms.size(); ++k) {
            const Prism &p = prisms[k];
            if (!inFilm[k] || p.layer < 0)
                continue;
            const bool top = p.above < 0 || prisms[size_t(p.above)].layer != p.layer;
            for (int side : {0, 1})
                if (side ? top : lowest[k])
                    for (int way : {0, 1}) {
                        const double v = (*inFilm[k])[size_t(side)][size_t(way)];
                        ofLayers[{p.layer, side, way, 0}].take(v, t.time, p);
                        ofLayers[{p.layer, side, way, 1}].take(-v, t.time, p);
                    }
            if (p.above < 0 || !top || !inFilm[size_t(p.above)])
                continue;
            // The same on both sides of a border; each prism's is a little off, so their middle.
            const Six &under = (*inFilm[k])[1], &over = (*inFilm[size_t(p.above)])[0];
            auto both = [&](size_t c) { return (under[c] + over[c]) / 2; };
            auto &border = ofBorders[{p.layer, prisms[size_t(p.above)].layer}];
            border[0].take(both(2), t.time, p);
            border[1].take(std::hypot(both(4), both(5)), t.time, p);
        }
        for (const auto &s : sides)
            t.grid->GetCellData()->AddArray(s);
    }
    if (!states)
        return cannot("CalculiX printed no stress at the prisms' points");
    results.provenance << QString("derived by GridForge: %1 and %2, from the stress CalculiX printed at each prism's points").arg(kFilmStressFirst, kFilmStressFar);
    const QString unit = setup.units == gf::core::Units::MetreNewtonSecond ? "Pa" : "MPa";
    QStringList said;
    QJsonArray layersTold, bordersTold;
    for (size_t l = 0; l < layers.size(); ++l) {
        if (!ofLayers.count({int(l), 0, 0, 0}))
            continue;
        QJsonObject told{{"group", layers[l]}};
        for (int side : {0, 1}) {
            QStringList ways;
            QJsonObject here;
            for (int way : {0, 1}) {
                const Both &most = ofLayers[{int(l), side, way, 0}], &least = ofLayers[{int(l), side, way, 1}];
                const char *name = way ? "Y" : "X";
                ways << QString("along %1 from %2 to %3").arg(name, words(least.all, least.inside, -1, unit, states > 1), words(most.all, most.inside, 1, unit, states > 1));
                here[name] = QJsonObject{{"least", json(least.all, least.inside, -1)}, {"most", json(most.all, most.inside, 1)}};
            }
            said << QString("%1, %2: ").arg(layers[l], side ? "far side" : "first side") + ways.join("; ");
            told[side ? "far side" : "first side"] = here;
        }
        layersTold.append(told);
    }
    for (const auto &[pair, both] : ofBorders) {
        const auto &[under, over] = pair;
        if (under < 0 || over < 0)
            continue;
        said << QString("between %1 and %2: ").arg(layers[size_t(under)], layers[size_t(over)])
                    + (both[0].all.value > kTold * along ? "pulled apart by up to " + words(both[0].all, both[0].inside, 1, unit, states > 1)
                                                         : QString("pulled apart by less than %1 %2, too little beside the stress along the film to tell").arg(four(kTold * along), unit))
                    + "; sheared by up to " + words(both[1].all, both[1].inside, 1, unit, states > 1);
        bordersTold.append(QJsonObject{{"between", QJsonArray{layers[size_t(under)], layers[size_t(over)]}},
                                       {"pulled apart", json(both[0].all, both[0].inside, 1)}, {"told apart from none above", kTold * along}, {"sheared", json(both[1].all, both[1].inside, 1)}});
    }
    if (!bordersTold.isEmpty())
        said << "within about a thickness of a film's free rim, layers that are unlike pull at each other harder than this: that is where one "
                "would begin to come off, and laminate theory, which these numbers follow, does not see it";
    if (report)
        *report = QJsonObject{{"unit", unit}, {"layers", layersTold}, {"borders", bordersTold}};
    return said;
}

} // namespace gf::calculix
