#include "calculix/BoltCut.h"

#include "core/SideFaces.h"

#include <QJsonObject>
#include <QRegularExpression>

#include <vtkCell.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkIdList.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkUnsignedCharArray.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>

namespace gf::calculix {

namespace {

using Vec = std::array<double, 3>;

double dot(const Vec &a, const Vec &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec minus(const Vec &a, const Vec &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec plus(const Vec &a, const Vec &b, double times) { return {a[0] + times * b[0], a[1] + times * b[1], a[2] + times * b[2]}; }

struct Fault {
    QString text;
};

// A side of the mesh on one of the geometry's faces.
struct Side {
    std::vector<vtkIdType> corners;
    vtkIdType cell = -1;
};

struct Cylinder {
    Vec at{}, along{};
    double radius = 0, from = 0, to = 0;  // its ends, along from `at`
    bool shank = false;                   // the material inside it; else a hole
};

// The cylinder through a face's sides; none if they do not lie on one.
std::optional<Cylinder> cylinderOf(vtkUnstructuredGrid *grid, const std::vector<Side> &sides)
{
    // Its axis is the way none of its normals point.
    double sum[3][3] = {}, *rows[3] = {sum[0], sum[1], sum[2]};
    std::set<vtkIdType> nodes;
    for (const Side &s : sides) {
        Vec a, b, c;
        grid->GetPoint(s.corners[0], a.data());
        grid->GetPoint(s.corners[1], b.data());
        grid->GetPoint(s.corners[2], c.data());
        Vec n;
        const Vec u = minus(b, a), v = minus(c, a);
        vtkMath::Cross(u.data(), v.data(), n.data());
        const double size = std::sqrt(dot(n, n));
        if (!(size > 0))
            continue;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                sum[i][j] += n[i] * n[j] / size;
        nodes.insert(s.corners.begin(), s.corners.end());
    }
    double values[3], vectors[3][3], *columns[3] = {vectors[0], vectors[1], vectors[2]};
    vtkMath::Jacobi(rows, values, columns);  // largest first
    const double all = values[0] + values[1] + values[2];
    // A flat face has no second way its normals point; a ball a third. What is
    // left, a cone among them, is told by its nodes below.
    if (!(all > 0) || values[1] < 0.01 * all || values[2] > 0.1 * all)
        return std::nullopt;
    Cylinder out;
    out.along = {vectors[0][2], vectors[1][2], vectors[2][2]};
    for (int d = 2; d >= 0; --d)  // the same way round whatever the solver gave: up the axis nearest it
        if (std::abs(out.along[d]) > 0.5) {
            if (out.along[d] < 0)
                for (double &x : out.along)
                    x = -x;
            break;
        }
    const Vec e1{vectors[0][0], vectors[1][0], vectors[2][0]}, e2{vectors[0][1], vectors[1][1], vectors[2][1]};
    // The circle through them, seen along it: x^2 + y^2 = 2 a x + 2 b y + c.
    double m[3][3] = {}, right[3] = {}, *mRows[3] = {m[0], m[1], m[2]};
    Vec first;
    grid->GetPoint(*nodes.begin(), first.data());
    for (vtkIdType p : nodes) {
        Vec x;
        grid->GetPoint(p, x.data());
        x = minus(x, first);
        const double r[3] = {2 * dot(x, e1), 2 * dot(x, e2), 1}, square = std::pow(dot(x, e1), 2) + std::pow(dot(x, e2), 2);
        for (int i = 0; i < 3; ++i) {
            right[i] += r[i] * square;
            for (int j = 0; j < 3; ++j)
                m[i][j] += r[i] * r[j];
        }
    }
    if (vtkMath::SolveLinearSystem(mRows, right, 3) == 0)
        return std::nullopt;
    out.at = plus(plus(first, e1, right[0]), e2, right[1]);
    out.radius = std::sqrt(std::max(0.0, right[2] + right[0] * right[0] + right[1] * right[1]));
    // A flat triangle on a round face leans a little, and so did the axis its
    // normals gave. The nodes are on the cylinder itself: fitted to them.
    for (int round = 0; round < 20; ++round) {
        double jj[5][5] = {}, jr[5] = {}, *jRows[5] = {jj[0], jj[1], jj[2], jj[3], jj[4]};
        for (vtkIdType p : nodes) {
            Vec x;
            grid->GetPoint(p, x.data());
            x = minus(x, out.at);
            const double z = dot(x, out.along);
            const Vec w = plus(x, out.along, -z);
            const double r = std::sqrt(dot(w, w));
            if (!(r > 0))
                return std::nullopt;
            const double one = dot(w, e1) / r, two = dot(w, e2) / r;
            const double row[5] = {-z * one, -z * two, -one, -two, -1};  // tilted, moved, wider
            for (int i = 0; i < 5; ++i) {
                jr[i] -= row[i] * (r - out.radius);
                for (int j = 0; j < 5; ++j)
                    jj[i][j] += row[i] * row[j];
            }
        }
        if (vtkMath::SolveLinearSystem(jRows, jr, 5) == 0)
            break;
        out.along = plus(plus(out.along, e1, jr[0]), e2, jr[1]);
        const double size = std::sqrt(dot(out.along, out.along));
        for (double &v : out.along)
            v /= size;
        out.at = plus(plus(out.at, e1, jr[2]), e2, jr[3]);
        out.radius += jr[4];
        if (std::abs(jr[0]) + std::abs(jr[1]) < 1e-13)
            break;
    }
    for (double &v : out.along)
        v = std::abs(v) < 1e-9 ? 0 : v;
    out.from = 1e300;
    out.to = -1e300;
    for (vtkIdType p : nodes) {
        Vec x;
        grid->GetPoint(p, x.data());
        x = minus(x, out.at);
        const double z = dot(x, out.along), r = std::sqrt(std::max(0.0, dot(x, x) - z * z));
        if (std::abs(r - out.radius) > 0.01 * out.radius)
            return std::nullopt;
        out.from = std::min(out.from, z);
        out.to = std::max(out.to, z);
    }
    // Which side the material is on.
    double inside = 0;
    for (const Side &s : sides) {
        Vec here{}, there{};
        for (vtkIdType p : s.corners) {
            Vec x;
            grid->GetPoint(p, x.data());
            here = plus(here, x, 1.0 / double(s.corners.size()));
        }
        vtkIdType n;
        const vtkIdType *pts;
        grid->GetCellPoints(s.cell, n, pts);
        for (vtkIdType k = 0; k < n; ++k) {
            Vec x;
            grid->GetPoint(pts[k], x.data());
            there = plus(there, x, 1.0 / double(n));
        }
        auto off = [&](const Vec &x) {
            const Vec v = minus(x, out.at);
            const double z = dot(v, out.along);
            return std::sqrt(std::max(0.0, dot(v, v) - z * z));
        };
        inside += off(there) < off(here) ? 1 : -1;
    }
    out.shank = inside > 0;
    return out;
}

// 1 when `n` at `on`, a point of the element's side, points out of it, else -1.
double outward(vtkUnstructuredGrid *grid, vtkIdType cell, const Vec &on, const Vec &n)
{
    vtkIdType count;
    const vtkIdType *pts;
    grid->GetCellPoints(cell, count, pts);
    Vec middle{};
    for (vtkIdType k = 0; k < count; ++k) {
        Vec x;
        grid->GetPoint(pts[k], x.data());
        middle = plus(middle, x, 1.0 / double(count));
    }
    return dot(minus(on, middle), n) >= 0 ? 1 : -1;
}

QString place(const Vec &x)
{
    auto one = [](double v) { return QString::number(std::abs(v) < 1e-9 ? 0 : v, 'g', 4); };
    return QString("(%1, %2, %3)").arg(one(x[0]), one(x[1]), one(x[2]));
}

} // namespace

gf::core::ResultsSeries cutBolts(const gf::core::ResultsSeries &mesh, const gf::core::Setup &setup, std::vector<Bolt> *bolts,
                                 QString *error)
{
    using Load = gf::core::Load;
    bolts->clear();
    error->clear();
    std::vector<Load> tightened;
    for (const gf::core::AnalysisStep &step : setup.steps)
        for (const Load &l : step.loads)
            if (l.kind == Load::Kind::Bolt)
                tightened.push_back(l);
    if (tightened.empty())
        return mesh;
    try {
        if (mesh.points.empty() || !mesh.points.front().grid)
            throw Fault{"no mesh"};
        vtkUnstructuredGrid *was = mesh.points.front().grid;
        const std::map<gf::core::SideKey, int> faceOf = gf::core::sideFaces(was);
        if (faceOf.empty())
            throw Fault{"a bolt's shank is found by its face, and the mesh does not say which face each side of it lies on: "
                        "mesh the part again"};
        // Each element's sides, by their corners.
        std::map<gf::core::SideKey, std::vector<vtkIdType>> cellsAt;
        std::map<int, std::vector<Side>> onFace;
        std::vector<std::vector<std::vector<vtkIdType>>> sidesOf(static_cast<size_t>(was->GetNumberOfCells()));
        for (vtkIdType c = 0; c < was->GetNumberOfCells(); ++c) {
            vtkCell *cell = was->GetCell(c);
            for (int f = 0; f < cell->GetNumberOfFaces(); ++f) {
                vtkCell *side = cell->GetFace(f);
                std::vector<vtkIdType> all(side->GetPointIds()->begin(), side->GetPointIds()->end());
                // A quadratic side's corners come first.
                const size_t corners = side->GetNumberOfPoints() == 3 || side->GetNumberOfPoints() == 6 ? 3 : 4;
                const std::vector<vtkIdType> its(all.begin(), all.begin() + long(corners));
                const gf::core::SideKey key = gf::core::sideKey(its);
                cellsAt[key].push_back(c);
                if (const auto at = faceOf.find(key); at != faceOf.end())
                    onFace[at->second].push_back({its, c});
                sidesOf[size_t(c)].push_back(std::move(all));
            }
        }

        auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
        grid->DeepCopy(was);
        gf::core::ResultsSeries out;
        out.provenance = mesh.provenance;
        std::map<vtkIdType, vtkIdType> original;   // of each double
        std::vector<std::vector<vtkIdType>> nodesOf(static_cast<size_t>(was->GetNumberOfCells()));
        std::set<vtkIdType> touched;                // the nodes cut already
        vtkDataArray *ids = grid->GetPointData()->GetArray("node id");
        long long lastId = 0;
        for (vtkIdType p = 0; p < was->GetNumberOfPoints(); ++p)
            lastId = std::max(lastId, ids ? static_cast<long long>(ids->GetTuple1(p)) : p + 1);
        std::map<gf::core::SideKey, int> sides = faceOf;

        for (const Load &load : tightened) {
            const gf::core::Group *g = setup.group(load.group);
            const QString called = QString("the bolt \"%1\"").arg(load.group);
            // The group's faces, those of one shank together (a cylinder may
            // be made of two halves).
            std::vector<std::vector<Side>> shanks;
            std::vector<Cylinder> of;
            for (int face : g ? g->faces : std::vector<int>{}) {
                const std::vector<Side> &its = onFace[face];
                if (its.empty())
                    throw Fault{QString("%1: face %2 is not on the outside of the mesh").arg(called).arg(face)};
                const std::optional<Cylinder> c = cylinderOf(was, its);
                if (!c)
                    throw Fault{QString("%1: face %2 is not a cylinder: name the round face of its shank").arg(called).arg(face)};
                if (!c->shank)
                    throw Fault{QString("%1: face %2 is a hole's: name the round face of the shank in it").arg(called).arg(face)};
                size_t k = 0;
                for (; k < of.size(); ++k) {
                    const Vec v = minus(c->at, of[k].at);
                    const double z = dot(v, of[k].along);
                    const bool sameAxis = std::abs(dot(c->along, of[k].along)) > 0.9999
                                          && dot(v, v) - z * z < 1e-4 * c->radius * c->radius
                                          && std::abs(c->radius - of[k].radius) < 0.01 * c->radius;
                    // Two in a row along one axis are two bolts, unless they overlap.
                    if (sameAxis && z + c->from < of[k].to && z + c->to > of[k].from)
                        break;
                }
                if (k == of.size()) {
                    of.push_back(*c);
                    shanks.push_back(its);
                } else {
                    shanks[k].insert(shanks[k].end(), its.begin(), its.end());
                    of[k] = cylinderOf(was, shanks[k]).value_or(of[k]);
                }
            }
            if (of.empty())
                throw Fault{called + " has no faces"};
            for (size_t k = 0; k < of.size(); ++k) {
                const Cylinder &c = of[k];
                Bolt bolt;
                bolt.group = load.group;
                bolt.name = of.size() == 1 ? load.group : QString("%1, %2 of %3").arg(load.group).arg(k + 1).arg(of.size());
                bolt.force = load.force;
                bolt.along = c.along;
                bolt.radius = c.radius;
                const double middle = (c.from + c.to) / 2;
                bolt.at = plus(c.at, c.along, middle);
                for (double &x : bolt.at)
                    x = std::abs(x) < 1e-9 * c.radius ? 0 : x;
                const QString here = QString("\"%1\", at %2").arg(bolt.name, place(bolt.at));
                // The shank's elements, on this side of the middle or that.
                std::map<vtkIdType, bool> beyond;
                for (vtkIdType e = 0; e < was->GetNumberOfCells(); ++e) {
                    vtkIdType n;
                    const vtkIdType *pts;
                    was->GetCellPoints(e, n, pts);
                    Vec centre{};
                    for (vtkIdType p = 0; p < n; ++p) {
                        Vec x;
                        was->GetPoint(pts[p], x.data());
                        centre = plus(centre, x, 1.0 / double(n));
                    }
                    const Vec v = minus(centre, c.at);
                    const double z = dot(v, c.along);
                    if (z > c.from && z < c.to && dot(v, v) - z * z < c.radius * c.radius)
                        beyond[e] = z > middle;
                }
                std::set<vtkIdType> cut;
                double area = 0;  // seen along the shank
                for (const auto &[e, up] : beyond) {
                    if (!up)
                        continue;
                    for (const std::vector<vtkIdType> &side : sidesOf[size_t(e)]) {
                        const std::vector<vtkIdType> corners(side.begin(), side.begin() + (side.size() == 3 || side.size() == 6 ? 3 : 4));
                        for (vtkIdType other : cellsAt[gf::core::sideKey(corners)])
                            if (const auto at = beyond.find(other); at != beyond.end() && !at->second) {
                                cut.insert(side.begin(), side.end());
                                Vec first;
                                was->GetPoint(corners[0], first.data());
                                for (size_t t = 2; t < corners.size(); ++t) {
                                    Vec a, b2, n;
                                    was->GetPoint(corners[t - 1], a.data());
                                    was->GetPoint(corners[t], b2.data());
                                    const Vec u = minus(a, first), v = minus(b2, first);
                                    vtkMath::Cross(u.data(), v.data(), n.data());
                                    // Out of the element beyond, so against `along`; a jagged
                                    // cut's faces that lean back count against.
                                    area += dot(n, c.along) / 2 * outward(was, e, first, n);
                                }
                            }
                    }
                }
                if (cut.empty())
                    throw Fault{here + ": the mesh has too few elements along the shank to cut it across; two or more are needed"};
                for (vtkIdType e = 0; e < was->GetNumberOfCells(); ++e) {
                    vtkIdType n;
                    const vtkIdType *pts;
                    was->GetCellPoints(e, n, pts);
                    if (!beyond.count(e) && std::any_of(pts, pts + n, [&](vtkIdType p) { return cut.count(p) > 0; }))
                        throw Fault{here + ": halfway along the shank something is joined to it, or the shank is too short for "
                                           "elements this size. It must stand free there (a clearance in its hole), with two or more "
                                           "elements along it"};
                }
                bolt.whole = std::abs(area) / (vtkMath::Pi() * c.radius * c.radius);
                // Doubled, and the elements beyond moved on to the doubles.
                std::map<vtkIdType, vtkIdType> twin;
                for (vtkIdType p : cut) {
                    if (touched.count(p))
                        throw Fault{here + ": tightened twice: its shank is in two bolts"};
                    touched.insert(p);
                    const vtkIdType q = grid->GetPoints()->InsertNextPoint(was->GetPoint(p));
                    twin[p] = q;
                    original[q] = p;
                    bolt.nodes.push_back({p, q});
                }
                for (const auto &[e, up] : beyond) {
                    if (!up)
                        continue;
                    vtkNew<vtkIdList> its;
                    was->GetCellPoints(e, its);
                    bool moved = false;
                    for (vtkIdType &p : *its)
                        if (const auto at = twin.find(p); at != twin.end()) {
                            p = at->second;
                            moved = true;
                        }
                    if (!moved)
                        continue;
                    nodesOf[size_t(e)].assign(its->begin(), its->end());
                    for (const std::vector<vtkIdType> &side : sidesOf[size_t(e)]) {
                        std::vector<vtkIdType> corners(side.begin(), side.begin() + (side.size() == 3 || side.size() == 6 ? 3 : 4));
                        const auto at = faceOf.find(gf::core::sideKey(corners));
                        if (at == faceOf.end() || std::none_of(corners.begin(), corners.end(), [&](vtkIdType p) { return twin.count(p); }))
                            continue;
                        sides.erase(at->first);
                        for (vtkIdType &p : corners)
                            if (const auto t = twin.find(p); t != twin.end())
                                p = t->second;
                        sides[gf::core::sideKey(corners)] = at->second;
                    }
                }
                bolts->push_back(bolt);
            }
        }

        // The elements, on their nodes now.
        vtkNew<vtkCellArray> cells;
        for (vtkIdType e = 0; e < was->GetNumberOfCells(); ++e) {
            if (!nodesOf[size_t(e)].empty()) {
                cells->InsertNextCell(vtkIdType(nodesOf[size_t(e)].size()), nodesOf[size_t(e)].data());
                continue;
            }
            vtkIdType n;
            const vtkIdType *pts;
            was->GetCellPoints(e, n, pts);
            cells->InsertNextCell(n, pts);
        }
        vtkNew<vtkUnsignedCharArray> types;
        for (vtkIdType e = 0; e < was->GetNumberOfCells(); ++e)
            types->InsertNextValue(static_cast<unsigned char>(was->GetCellType(e)));
        grid->SetCells(types, cells);
        // Each double bears what its original does, but an id of its own.
        for (const auto &[q, p] : original) {
            for (int a = 0; a < grid->GetPointData()->GetNumberOfArrays(); ++a)
                grid->GetPointData()->GetAbstractArray(a)->InsertTuple(q, p, was->GetPointData()->GetAbstractArray(a));
            ++lastId;
            if (ids)
                ids->SetTuple1(q, double(lastId));
        }
        for (Bolt &b : *bolts)
            b.length = ++lastId;
        gf::core::setSideFaces(grid, sides);
        out.points = {{mesh.points.front().time, grid, mesh.points.front().name}};
        for (gf::core::NamedSet set : mesh.sets) {
            if (set.nodes) {
                const std::set<vtkIdType> has(set.members.begin(), set.members.end());
                for (const auto &[q, p] : original)
                    if (has.count(p))
                        set.members.push_back(q);
            }
            out.sets.push_back(set);
        }
        return out;
    } catch (const Fault &f) {
        bolts->clear();
        *error = f.text;
        return {};
    }
}

std::vector<std::vector<BoltState>> boltStates(const QString &dat, const std::vector<Bolt> &bolts, QString *error)
{
    error->clear();
    std::vector<std::vector<BoltState>> out(bolts.size());
    static const QRegularExpression heading("^ (displacements|forces) .* for set GFBOLTS and time\\s+(\\S+)");
    bool forces = false, ours = false;
    double time = 0;
    for (const QString &line : dat.split('\n')) {
        if (const auto m = heading.match(line); m.hasMatch()) {
            ours = true;
            forces = m.captured(1) == "forces";
            time = m.captured(2).toDouble();
            continue;
        }
        const QStringList w = line.simplified().split(' ', Qt::SkipEmptyParts);
        if (w.isEmpty())
            continue;
        bool number = false;
        const long long id = w[0].toLongLong(&number);
        if (!number) {
            ours = false;
            continue;
        }
        if (!ours || w.size() < 2)
            continue;
        for (size_t b = 0; b < bolts.size(); ++b)
            if (bolts[b].length == id) {
                bool ok = false;
                const double v = w[1].toDouble(&ok);
                if (!ok) {
                    *error = "a line that is no number: " + line.simplified();
                    return {};
                }
                if (out[b].empty() || out[b].back().time != time)
                    out[b].push_back({time, 0, 0});
                (forces ? out[b].back().force : out[b].back().drawn) = v;
            }
    }
    for (const std::vector<BoltState> &b : out)
        if (b.empty())
            *error = "the bolts' forces are not in it";
    return out;
}

QJsonArray boltReport(const gf::core::Setup &setup, const std::vector<Bolt> &bolts,
                      const std::vector<std::vector<BoltState>> &states)
{
    QJsonArray out;
    for (size_t b = 0; b < bolts.size() && b < states.size(); ++b) {
        QJsonArray steps;
        double end = 0;
        for (const gf::core::AnalysisStep &step : setup.steps) {
            if (step.kind != "static")
                break;  // a mode pulls with nothing
            end += step.increments.period.value_or(1);
            const BoltState *last = nullptr;
            for (const BoltState &s : states[b])
                if (s.time <= end * (1 + 1e-6))
                    last = &s;
            if (last)
                steps.append(QJsonObject{{"step", step.name}, {"force", last->force}, {"drawn in", last->drawn}});
        }
        out.append(QJsonObject{{"name", bolts[b].name},
                               {"group", bolts[b].group},
                               {"at", QJsonArray{bolts[b].at[0], bolts[b].at[1], bolts[b].at[2]}},
                               {"tightened to", bolts[b].force},
                               {"steps", steps}});
    }
    return out;
}

QStringList boltWords(const QJsonArray &report, gf::core::Units units)
{
    const QString length = units == gf::core::Units::MetreNewtonSecond ? "m" : "mm";
    QStringList out;
    for (const QJsonValue &v : report) {
        const QJsonObject bolt = v.toObject();
        const QJsonArray steps = bolt["steps"].toArray();
        QStringList then;
        for (const QJsonValue &s : steps)
            then << QString("%1 N at the end of %2").arg(s["force"].toDouble(), 0, 'g', 5).arg(s["step"].toString());
        out << QString("bolt %1: drawn in %2 %3; it pulls with %4")
                   .arg(bolt["name"].toString())
                   .arg(steps.isEmpty() ? 0 : steps[0]["drawn in"].toDouble(), 0, 'g', 4)
                   .arg(length, then.join(", "));
    }
    return out;
}

QStringList boltNotes(const gf::core::Setup &setup, const std::vector<Bolt> &bolts, const QJsonArray &report)
{
    QStringList out;
    if (!gf::core::tightensBolts(setup))
        return out;
    for (const Bolt &b : bolts)
        if (b.whole < 0.9) {
            out << QString("bolt %1: %2 % of a round shank is in the part (cut at a plane of symmetry?); the %3 N is what that much of it "
                           "is tightened to").arg(b.name).arg(100 * b.whole, 0, 'f', 0).arg(b.force, 0, 'g', 6);
        }
    const std::vector<gf::core::Load> &loads = setup.steps.front().loads;
    if (std::any_of(loads.begin(), loads.end(), [](const gf::core::Load &l) { return l.kind != gf::core::Load::Kind::Bolt; }))
        out << QString("step %1 tightens the bolts and loads the part at once: at its end each bolt pulls with just the force given, "
                       "whatever the loads do. To see how they change it, give them in a step after it").arg(setup.steps.front().name);
    for (const QJsonValue &v : report)
        for (const QJsonValue &s : v["steps"].toArray())
            if (s["force"].toDouble() < 0) {
                out << QString("bolt %1 pushes instead of pulling at the end of step %2 (%3 N): the joint has lost its grip there, or "
                               "its parts are joined and not in contact")
                           .arg(v["name"].toString(), s["step"].toString()).arg(s["force"].toDouble(), 0, 'g', 5);
                break;
            }
    return out;
}

} // namespace gf::calculix
