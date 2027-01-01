#include "opencfs/PiezoCase.h"
#include "opencfs/Tetrahedra.h"

#include "core/SideFaces.h"
#include "core/Stress.h"
#include "mesh/Boundary.h"

#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numbers>
#include <numeric>
#include <set>

namespace gf::opencfs {

namespace {

using Six = std::array<double, 6>;  // xx yy zz yz xz xy, the shears engineering ones

// A side's area, m2, its middle nodes counted: seven points, exact to the fifth power.
double areaOf(const std::vector<V> &x)
{
    const double r = std::sqrt(15.0), a = (6 - r) / 21, b = (6 + r) / 21, wa = (155 - r) / 1200, wb = (155 + r) / 1200;
    const std::array<std::array<double, 3>, 7> points{{{1 / 3., 1 / 3., 9 / 40.}, {a, a, wa}, {1 - 2 * a, a, wa}, {a, 1 - 2 * a, wa}, {b, b, wb}, {1 - 2 * b, b, wb}, {b, 1 - 2 * b, wb}}};
    double area = 0;
    for (const auto &[u, v, w] : points) {
        const double t = 1 - u - v;
        std::vector<std::array<double, 2>> g;
        if (x.size() == 6)
            g = {{1 - 4 * t, 1 - 4 * t}, {4 * u - 1, 0}, {0, 4 * v - 1}, {4 * (t - u), -4 * u}, {4 * v, 4 * u}, {-4 * v, 4 * (t - v)}};
        else
            g = {{-1, -1}, {1, 0}, {0, 1}};
        V du{0, 0, 0}, dv{0, 0, 0};
        for (size_t k = 0; k < g.size(); ++k)
            for (size_t d = 0; d < 3; ++d) {
                du[d] += g[k][0] * x[k][d];
                dv[d] += g[k][1] * x[k][d];
            }
        area += w / 2 * std::hypot(du[1] * dv[2] - du[2] * dv[1], du[2] * dv[0] - du[0] * dv[2], du[0] * dv[1] - du[1] * dv[0]);
    }
    return area;
}

// How many of the six ways a stiff body can move the held directions stop.
int stopped(std::array<Six, 6> g)
{
    double most = 0;
    for (size_t k = 0; k < 6; ++k)
        most = std::max(most, g[k][k]);
    int rank = 0;
    for (; rank < 6; ++rank) {
        size_t at = 0;
        for (size_t k = 1; k < 6; ++k)
            at = g[k][k] > g[at][at] ? k : at;
        const double pivot = g[at][at];
        if (!(pivot > 1e-9 * most) || most == 0)
            break;
        const Six row = g[at];
        for (size_t i = 0; i < 6; ++i)
            for (size_t j = 0; j < 6; ++j)
                g[i][j] -= row[i] * row[j] / pivot;
    }
    return rank;
}

QString tensor(const double *v, size_t rows, size_t columns)
{
    QString text;
    for (size_t i = 0; i < rows; ++i)
        for (size_t j = 0; j < columns; ++j)
            text += digits(v[i * columns + j]) + (j + 1 == columns ? "\n" : " ");
    return QString("<tensor dim1=\"%1\" dim2=\"%2\"><real>\n%3</real></tensor>").arg(rows).arg(columns).arg(text);
}

} // namespace

PiezoCase piezoCase(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return PiezoCase{};
    };
    error->clear();
    if (setup.steps.size() != 1 || !gf::core::isPiezo(setup))
        return fail("openCFS is given one piezoelectric step here");
    const gf::core::AnalysisStep &step = setup.steps.front();
    PiezoCase out;
    out.resonances = step.kind == gf::core::kPiezoResonance;
    const QString a = "a " + step.kind + " step";
    if (const QString no = gf::core::materialNotTaken(setup, "openCFS"); !no.isEmpty())
        return fail(no);
    if (!setup.contacts.empty())
        return fail(a + " takes no contact: solids that touch are meshed as one, bonded");
    if (mesh.points.empty() || !mesh.points.front().grid || mesh.points.front().grid->GetNumberOfCells() == 0)
        return fail("the mesh is empty");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const vtkIdType nodes = grid->GetNumberOfPoints(), cells = grid->GetNumberOfCells();
    if (const int other = otherThanTetrahedra(grid))
        return fail(QString("the mesh has other elements than tetrahedra (VTK's type %1); %2 is solved on tetrahedra only yet").arg(other).arg(a));
    const Middles middle = middlesOf(grid);
    const bool millimeters = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const double toMeters = millimeters ? 1e-3 : 1, toPascal = millimeters ? 1e6 : 1;

    // Which way each solid is poled, then what each is made of: a ceramic
    // poled two ways is two parts.
    std::vector<int> way(size_t(cells), -1);
    for (size_t k = 0; k < step.poling.size(); ++k) {
        const gf::core::NamedSet *in = cellSet(mesh, step.poling[k].group);
        if (!in)
            return fail(QString("the mesh has no solids of group \"%1\"").arg(step.poling[k].group));
        for (vtkIdType c : in->members)
            way[size_t(c)] = int(k);
    }
    out.partOf.assign(size_t(cells), -1);
    std::map<std::pair<QString, int>, int> partAt;
    for (const auto &[group, name] : setup.assign) {
        const gf::core::Material *m = setup.material(name);
        const gf::core::NamedSet *in = cellSet(mesh, group);
        if (!m || !in)
            return fail(m ? QString("the mesh has no solids of group \"%1\"").arg(group) : QString("no material \"%1\"").arg(name));
        const gf::core::Ceramic *ceramic = gf::core::ceramic(m->ceramic);
        for (vtkIdType c : in->members) {
            const int k = way[size_t(c)];
            if (ceramic && k < 0)
                return fail(QString("\"%1\" is %2 and not poled: say which way, in \"poling\"").arg(group, m->ceramic));
            if (!ceramic && k >= 0)
                return fail(QString("\"%1\" is poled, but \"%2\" is no piezoelectric ceramic").arg(step.poling[size_t(k)].group, name));
            const auto [at, fresh] = partAt.try_emplace({name, k}, int(out.parts.size()));
            out.partOf[size_t(c)] = at->second;
            if (!fresh)
                continue;
            PiezoPart part;
            part.material = name;
            part.ceramic = ceramic != nullptr;
            if (ceramic) {
                part.is = *gf::core::poled(*ceramic, step.poling[size_t(k)].along);
                part.density = ceramic->density;
            } else {
                if (!setup.mapped.empty())
                    return fail(QString("\"%1\": values place by place are not taken here; CalculiX takes them").arg(name));
                if (core::byDirection(*m))
                    return fail(QString("\"%1\" has a stiffness by direction; beside a ceramic one the same all ways round is taken").arg(name));
                const auto e = m->values.find("YoungsModulus"), nu = m->values.find("PoissonRatio"), rho = m->values.find("Density");
                if (e == m->values.end() || nu == m->values.end())
                    return fail(QString("\"%1\" needs its Young's modulus and its Poisson's ratio, or to be a piezoelectric ceramic").arg(name));
                if (!m->plastic.isEmpty() || !m->hyperfoam.empty() || m->strike)
                    return fail(QString("\"%1\": %2 is linear, and takes a stiffness alone").arg(name, a));
                if (out.resonances && (rho == m->values.end() || !(rho->second > 0)))
                    return fail(QString("\"%1\" needs its density: what a part rings at goes by its mass").arg(name));
                const double young = e->second * toPascal, shear = young / (2 * (1 + nu->second)), beside = young * nu->second / ((1 + nu->second) * (1 - 2 * nu->second));
                for (size_t i = 0; i < 3; ++i) {
                    for (size_t j = 0; j < 3; ++j)
                        part.is.stiffness[i][j] = beside + (i == j ? 2 * shear : 0);
                    part.is.stiffness[i + 3][i + 3] = shear;
                }
                part.density = rho == m->values.end() ? 0 : rho->second * (millimeters ? 1e12 : 1);
            }
            out.parts.push_back(part);
        }
    }
    if (std::count(out.partOf.begin(), out.partOf.end(), -1) > 0)
        return fail("a solid has no material");
    if (std::none_of(out.parts.begin(), out.parts.end(), [](const PiezoPart &p) { return p.ceramic; }))
        return fail("nothing is made of a piezoelectric ceramic; give one of the solids PZT-4, PZT-5A, PZT-5H or PZT-8");

    // The ceramic alone: which points have a potential, and what is joined to what.
    std::vector<vtkIdType> joined(static_cast<size_t>(nodes));
    std::iota(joined.begin(), joined.end(), vtkIdType(0));
    auto root = [&](vtkIdType p) {
        while (joined[size_t(p)] != p)
            p = joined[size_t(p)] = joined[size_t(joined[size_t(p)])];
        return p;
    };
    std::vector<bool> charged(size_t(nodes), false);
    std::set<gf::core::SideKey> ceramicSides;
    const auto all = gf::mesh::cellFaces(grid);
    for (vtkIdType c = 0; c < cells; ++c) {
        if (!out.parts[size_t(out.partOf[size_t(c)])].ceramic)
            continue;
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        for (vtkIdType k = 0; k < n; ++k) {
            charged[size_t(p[k])] = true;
            joined[size_t(root(p[k]))] = root(p[0]);
        }
        for (const auto &side : all[size_t(c)])
            ceramicSides.insert(gf::core::sideKey(side));
    }
    for (vtkIdType p = 0; p < nodes; ++p)
        if (charged[size_t(p)])
            out.charged.push_back(p);

    // Every side by its geometry face: the outside's, and those between two solids.
    const gf::mesh::OutsideFaces outside = gf::mesh::outsideFaces(mesh, error);
    if (!error->isEmpty())
        return {};
    std::map<int, std::vector<std::vector<vtkIdType>>> sidesOf;
    std::set<int> outer;
    std::set<gf::core::SideKey> seen;
    for (const gf::mesh::OutsideFace &f : outside.faces) {
        sidesOf[f.face].push_back(sideNodes(f.corners, middle));
        outer.insert(f.face);
        seen.insert(gf::core::sideKey(f.corners));
    }
    for (const auto &[key, face] : gf::core::sideFaces(grid))
        if (!seen.count(key))
            sidesOf[face].push_back(sideNodes({key[0], key[1], key[2]}, middle));

    // One group of sides for each electrode, support and load: a face may be
    // several of them.
    std::vector<std::vector<vtkIdType>> sides;
    std::vector<size_t> sideOf;
    size_t groups = 0;
    QString surfaces;
    auto surface = [&](const QString &group, const QString &as) {  // its number, from 1; 0 with *error
        for (int f : setup.group(group)->faces) {
            const auto at = sidesOf.find(f);
            if (at == sidesOf.end()) {
                *error = QString("face %1 of \"%2\" is not in the mesh").arg(f).arg(group);
                return size_t(0);
            }
            for (const auto &side : at->second) {
                sides.push_back(side);
                sideOf.push_back(groups);
            }
        }
        surfaces += QString("      <surfRegion name=\"e%1\"/> <!-- %2, %3 -->\n").arg(groups + 1).arg(said(group), as);
        return ++groups;
    };

    QString electric, mechanic, charges;
    std::map<vtkIdType, size_t> held;
    std::set<vtkIdType> pinned;
    for (const gf::core::Potential &p : step.potentials) {
        const size_t first = sides.size(), e = out.electrodes.size();
        const size_t n = surface(p.group, "an electrode");
        if (n == 0)
            return {};
        PiezoElectrode electrode{p.group, p.volts, p.unconnected, true, {}};
        std::set<vtkIdType> its;
        for (size_t k = first; k < sides.size(); ++k) {
            if (!ceramicSides.count(gf::core::sideKey({sides[k][0], sides[k][1], sides[k][2]})))
                return fail(QString("the electrode \"%1\" lies, at %2, on something else than ceramic; only a ceramic has a potential here")
                                .arg(p.group, place(pointOf(grid, sides[k][0]))));
            its.insert(sides[k].begin(), sides[k].end());
        }
        for (int f : setup.group(p.group)->faces)
            electrode.outside = electrode.outside && outer.count(f);
        electrode.nodes.assign(its.begin(), its.end());
        for (vtkIdType node : its) {
            const auto [had, fresh] = held.emplace(node, e);
            if (!fresh && (p.unconnected || out.electrodes[had->second].unconnected || out.electrodes[had->second].volts != p.volts))
                return fail(QString("the electrodes \"%1\" and \"%2\" touch, at %3; leave a gap between them, or make them one")
                                .arg(out.electrodes[had->second].group, p.group, place(pointOf(grid, node))));
            if (!p.unconnected)
                pinned.insert(root(node));
        }
        out.electrodes.push_back(electrode);
        // Among resonances openCFS takes 0 V as ground only (26.12).
        electric += p.unconnected    ? QString("        <constraint name=\"e%1\"/>\n").arg(n)
                    : p.volts == 0 ? QString("        <ground name=\"e%1\"/>\n").arg(n)
                                   : QString("        <potential name=\"e%1\" value=\"%2\"/>\n").arg(n).arg(digits(p.volts));
        if (electrode.outside)
            charges += QString("<surfRegion name=\"e%1\" outputIds=\"txt\"/>").arg(n);
    }
    for (vtkIdType p : out.charged)
        if (!pinned.count(root(p)))
            return fail(QString("the ceramic at %1 has no electrode held at a potential, so its own is not settled; hold one at 0 V").arg(place(pointOf(grid, p))));

    // What holds it, and whether that is enough.
    double box[6];
    grid->GetBounds(box);
    const V center{(box[0] + box[1]) / 2, (box[2] + box[3]) / 2, (box[4] + box[5]) / 2};
    const double size = std::hypot(box[1] - box[0], box[3] - box[2], box[5] - box[4]);
    const std::vector<vtkIdType> piece = piecesOf(grid);
    std::map<vtkIdType, std::array<Six, 6>> stops;  // by piece
    for (vtkIdType p = 0; p < nodes; ++p) {
        if (piece[size_t(p)] < 0)
            return fail(QString("the mesh has a node in no element, at %1").arg(place(pointOf(grid, p))));
        stops.try_emplace(piece[size_t(p)]);
    }
    for (const gf::core::Support &s : setup.supports) {
        if (s.elastic)
            return fail(QString("\"%1\": an elastic support is not taken by %2 yet").arg(s.group, a));
        if (setup.group(s.group)->faces.empty())
            return fail(QString("\"%1\": %2 is held by faces").arg(s.group, a));
        const size_t first = sides.size(), n = surface(s.group, "held");
        if (n == 0)
            return {};
        std::set<vtkIdType> its;
        for (size_t k = first; k < sides.size(); ++k)
            its.insert(sides[k].begin(), sides[k].end());
        std::array<std::optional<double>, 3> by{s.displacement.x, s.displacement.y, s.displacement.z};
        if (s.fixed)
            by = {0.0, 0.0, 0.0};
        if (s.symmetry) {
            int across = -1;
            for (int d = 0; d < 3; ++d) {
                double low = 1e300, high = -1e300;
                for (vtkIdType p : its) {
                    low = std::min(low, pointOf(grid, p)[size_t(d)]);
                    high = std::max(high, pointOf(grid, p)[size_t(d)]);
                }
                if (high - low <= 1e-9 * size)
                    across = d;
            }
            if (across < 0)
                return fail(QString("\"%1\" is not a plane square to x, y or z; symmetry needs one").arg(s.group));
            by[size_t(across)] = 0.0;
        }
        QString still, moved;
        for (size_t d = 0; d < 3; ++d) {
            if (!by[d])
                continue;
            if (out.resonances && *by[d] != 0)
                return fail(QString("\"%1\" is moved; what a part rings at takes supports that hold still").arg(s.group));
            (*by[d] == 0 ? still : moved) += *by[d] == 0 ? QString("<comp dof=\"%1\"/>").arg(QChar('x' + int(d)))
                                                         : QString("<comp dof=\"%1\" value=\"%2\"/>").arg(QChar('x' + int(d))).arg(digits(*by[d] * toMeters));
            for (vtkIdType p : its) {
                const V x = pointOf(grid, p);
                const V r{(x[0] - center[0]) / size, (x[1] - center[1]) / size, (x[2] - center[2]) / size};
                Six how{};  // the point's movement along d for each way the body can move
                how[d] = 1;
                how[3 + (d + 1) % 3] = r[(d + 2) % 3];
                how[3 + (d + 2) % 3] = -r[(d + 1) % 3];
                auto &g = stops[piece[size_t(p)]];
                for (size_t i = 0; i < 6; ++i)
                    for (size_t j = 0; j < 6; ++j)
                        g[i][j] += how[i] * how[j];
            }
        }
        if (!still.isEmpty())
            mechanic += QString("        <fix name=\"e%1\">%2</fix>\n").arg(n).arg(still);
        if (!moved.isEmpty())
            mechanic += QString("        <displacement name=\"e%1\">%2</displacement>\n").arg(n).arg(moved);
    }
    for (const auto &[p, g] : stops) {
        const int by = stopped(g);
        out.free += 6 - by;
        if (!out.resonances && by < 6)
            return fail(QString("the part at %1 can still move or turn as a whole, so how far is not settled: hold some faces fixed, or three planes "
                                "of symmetry").arg(place(pointOf(grid, p))));
    }
    for (const gf::core::Load &l : step.loads) {
        const size_t first = sides.size(), n = surface(l.group, "loaded");
        if (n == 0)
            return {};
        for (int f : setup.group(l.group)->faces)
            if (!outer.count(f))
                return fail(QString("face %1 of \"%2\" is between two solids; a load acts on the outside").arg(f).arg(l.group));
        if (l.kind == gf::core::Load::Kind::Pressure) {
            mechanic += QString("        <pressure name=\"e%1\" value=\"%2\"/>\n").arg(n).arg(digits(l.pressure * toPascal));
            continue;
        }
        double area = 0;
        for (size_t k = first; k < sides.size(); ++k) {
            std::vector<V> x;
            for (vtkIdType p : sides[k]) {
                x.push_back(pointOf(grid, p));
                for (double &v : x.back())
                    v *= toMeters;
            }
            area += areaOf(x);
        }
        mechanic += QString("        <traction name=\"e%1\">").arg(n);
        const std::array<double, 3> force{l.vector.x.value_or(0), l.vector.y.value_or(0), l.vector.z.value_or(0)};
        for (size_t d = 0; d < 3; ++d)
            if (force[d] != 0)
                mechanic += QString("<comp dof=\"%1\" value=\"%2\"/>").arg(QChar('x' + int(d))).arg(digits(force[d] / area));
        if (force == std::array<double, 3>{})
            return fail(QString("the force on \"%1\" is 0").arg(l.group));
        mechanic += "</traction>\n";
    }
    if (!out.resonances && step.loads.empty() && std::all_of(step.potentials.begin(), step.potentials.end(), [](const auto &p) { return p.unconnected || p.volts == 0; })
        && std::none_of(setup.supports.begin(), setup.supports.end(), [](const gf::core::Support &s) { return s.displacement.x.value_or(0) != 0 || s.displacement.y.value_or(0) != 0 || s.displacement.z.value_or(0) != 0; }))
        return fail(QString("step %1: nothing drives it; hold an electrode at another potential than 0 V, or give it a force or a pressure").arg(step.name));

    // The search starts far below what a stiff block of this size rings at.
    double slowest = 1e300;
    for (const PiezoPart &p : out.parts)
        slowest = std::min(slowest, p.density > 0 ? std::sqrt(p.is.stiffness[3][3] / p.density) : slowest);
    if (out.resonances)
        out.shift = 0.01 * slowest / (2 * size * toMeters);

    std::vector<int> regionOf(static_cast<size_t>(cells));
    for (size_t c = 0; c < regionOf.size(); ++c)
        regionOf[c] = out.partOf[c] + 1;
    out.mesh = gmshText(grid, regionOf, int(out.parts.size()), sides, sideOf, groups, toMeters);

    out.materials = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<cfsMaterialDataBase xmlns=\"http://www.cfs++.org/material\">\n";
    QString regions, every, ceramics;
    for (size_t r = 0; r < out.parts.size(); ++r) {
        const PiezoPart &p = out.parts[r];
        QString what = said(p.material);
        for (const auto &[key, at] : partAt)
            if (at == int(r) && p.ceramic) {
                const auto &along = step.poling[size_t(key.second)].along;
                what += QString(": %1 poled along %2 %3 %4").arg(setup.material(p.material)->ceramic, digits(along[0]), digits(along[1]), digits(along[2]));
            }
        out.materials += QString("  <!-- %1 -->\n  <material name=\"m%2\">\n<mechanical><density><linear><real>%3</real></linear></density>\n<elasticity><linear>%4</linear></elasticity></mechanical>\n")
                             .arg(what, QString::number(r + 1), digits(p.density > 0 ? p.density : 1), tensor(p.is.stiffness[0].data(), 6, 6));  // at once: a name may hold a %1
        if (p.ceramic)
            out.materials += QString("<electric><permittivity><linear>%1</linear></permittivity></electric>\n<piezo><piezoCoupling><linear>%2</linear></piezoCoupling></piezo>\n")
                                 .arg(tensor(p.is.permittivity[0].data(), 3, 3), tensor(p.is.coupling[0].data(), 3, 6));
        out.materials += "  </material>\n";
        regions += QString("      <region name=\"r%1\" material=\"m%1\"/> <!-- %2 -->\n").arg(r + 1).arg(what);
        const QString one = QString("<region name=\"r%1\"/>").arg(r + 1);
        every += one;
        ceramics += p.ceramic ? one : QString();
    }
    out.materials += "</cfsMaterialDataBase>\n";
    const QString analysis = out.resonances ? QString("<eigenFrequency><isQuadratic>no</isQuadratic><numModes>%1</numModes><freqShift>%2</freqShift>"
                                                      "<writeModes>yes</writeModes></eigenFrequency>").arg(step.modes + out.free).arg(digits(out.shift))
                                            : QString("<static/>");
    if (!charges.isEmpty() && !out.resonances)
        charges = "<storeResults><surfRegionResult type=\"elecCharge\"><surfRegionList>" + charges + "</surfRegionList></surfRegionResult></storeResults>";
    else
        charges.clear();
    out.input = QString("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                        "<cfsSimulation xmlns=\"http://www.cfs++.org/simulation\">\n"
                        "  <!-- %1, written by GridForge; meters, pascals and volts -->\n"
                        "  <fileFormats>\n"
                        "    <input><gmsh fileName=\"job.msh\"/></input>\n"
                        "    <output><hdf5 id=\"h5\"/><text id=\"txt\"/></output>\n"
                        "    <materialData file=\"mat.xml\" format=\"xml\"/>\n"
                        "  </fileFormats>\n"
                        "  <domain geometryType=\"3d\">\n"
                        "    <regionList>\n%2    </regionList>\n"
                        "    <surfRegionList>\n%3    </surfRegionList>\n"
                        "  </domain>\n"
                        "  <sequenceStep>\n"
                        "    <analysis>%4</analysis>\n"
                        "    <pdeList>\n"
                        "    <mechanic subType=\"3d\">\n"
                        "      <regionList>%5</regionList>\n"
                        "      <bcsAndLoads>\n%6      </bcsAndLoads>\n"
                        "      <storeResults><nodeResult type=\"mechDisplacement\"><allRegions outputIds=\"h5\"/></nodeResult></storeResults>\n"
                        "    </mechanic>\n"
                        "    <electrostatic>\n"
                        "      <regionList>%7</regionList>\n"
                        "      <bcsAndLoads>\n%8      </bcsAndLoads>\n"
                        "      <storeResults><nodeResult type=\"elecPotential\"><allRegions outputIds=\"h5\"/></nodeResult></storeResults>\n"
                        "    </electrostatic>\n"
                        "    </pdeList>\n"
                        "    <couplingList><direct><piezoDirect><regionList>%7</regionList>%9</piezoDirect></direct></couplingList>\n"
                        // openCFS's own direct solver did not end in 100 s with an unconnected
                        // electrode at 7400 nodes; SuperLU took 21 (2026-12-27).
                        "    <linearSystems><system><solverList><superlu/></solverList></system></linearSystems>\n"
                        "  </sequenceStep>\n"
                        "</cfsSimulation>\n").arg(said(step.name), regions, surfaces, analysis, every, mechanic, ceramics, electric, charges);
    return out;
}

gf::core::ResultsSeries piezoResults(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const PiezoCase &made,
                                     const std::vector<PiezoState> &states, PiezoAnswers *answers, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return gf::core::ResultsSeries{};
    };
    error->clear();
    *answers = {};
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const size_t nodes = size_t(grid->GetNumberOfPoints());
    const bool millimeters = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const double toMeters = millimeters ? 1e-3 : 1, toPascal = millimeters ? 1e6 : 1;
    const std::vector<Weighed> points = fine();

    gf::core::ResultsSeries out;
    out.sets = mesh.sets;
    out.provenance = mesh.provenance;
    std::vector<size_t> order(states.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return std::abs(states[a].frequency) < std::abs(states[b].frequency); });
    if (made.resonances) {
        if (states.size() <= size_t(made.free))
            return fail("openCFS found no resonance above 0 Hz");
        // A free part's come out near 0 Hz, by rounding.
        const size_t free = size_t(made.free);
        if (free > 0 && !(std::abs(states[order[free - 1]].frequency) < 1e-2 * std::abs(states[order[free]].frequency)))
            return fail(QString("openCFS gave other resonances at 0 Hz than the %1 a part this free has: %2 and %3 Hz follow each other")
                            .arg(made.free).arg(states[order[free - 1]].frequency).arg(states[order[free]].frequency));
        order.erase(order.begin(), order.begin() + made.free);
        order.resize(std::min(order.size(), size_t(setup.steps.front().modes)));
    } else if (states.size() != 1) {
        return fail(QString("%1 answers where one was asked for").arg(states.size()));
    }

    for (size_t which : order) {
        const PiezoState &state = states[which];
        if (state.moved.size() != 3 * nodes || state.potential.size() != made.charged.size())
            return fail(QString("%1 movements and %2 potentials for a mesh of %3 nodes").arg(state.moved.size() / 3).arg(state.potential.size()).arg(nodes));
        std::vector<double> potential(nodes, 0);
        for (size_t k = 0; k < made.charged.size(); ++k)
            potential[size_t(made.charged[k])] = state.potential[k];

        std::vector<Six> stress(nodes, Six{});
        std::vector<double> weight(nodes, 0), balance(nodes, 0);
        std::map<QString, PiezoAnswers::Largest> largest;
        double bent = 0, mass = 0;
        for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
            vtkIdType n;
            const vtkIdType *p;
            grid->GetCellPoints(c, n, p);
            std::vector<V> x(static_cast<size_t>(n));
            for (size_t k = 0; k < x.size(); ++k) {
                x[k] = pointOf(grid, p[k]);
                for (double &v : x[k])
                    v *= toMeters;
            }
            const PiezoPart &part = made.parts[size_t(made.partOf[size_t(c)])];
            // The strain and the field at a point, then the stress and the charge's flow.
            auto at = [&](const Shapes &s, Six *strain, Six *t, V *flow) {
                V field{0, 0, 0};
                *strain = {};
                for (size_t k = 0; k < x.size(); ++k) {
                    const double *u = &state.moved[3 * size_t(p[k])];
                    const V &g = s.gradient[k];
                    for (size_t d = 0; d < 3; ++d) {
                        (*strain)[d] += g[d] * u[d];
                        field[d] -= part.ceramic ? g[d] * potential[size_t(p[k])] : 0;
                    }
                    (*strain)[3] += g[1] * u[2] + g[2] * u[1];
                    (*strain)[4] += g[0] * u[2] + g[2] * u[0];
                    (*strain)[5] += g[0] * u[1] + g[1] * u[0];
                }
                *t = {};
                *flow = {0, 0, 0};
                for (size_t i = 0; i < 6; ++i) {
                    for (size_t j = 0; j < 6; ++j)
                        (*t)[i] += part.is.stiffness[i][j] * (*strain)[j];
                    for (size_t d = 0; d < 3; ++d) {
                        (*t)[i] -= part.is.coupling[d][i] * field[d];
                        (*flow)[d] += part.is.coupling[d][i] * (*strain)[i];
                    }
                }
                for (size_t d = 0; d < 3; ++d)
                    for (size_t e = 0; e < 3; ++e)
                        (*flow)[d] += part.is.permittivity[d][e] * field[e];
            };
            Six strain, t;
            V flow;
            double volume = 0;
            for (const V &where : gauss()) {
                const Shapes s = shapesAt(x, where);
                const double w = s.size / 24;
                volume += w;
                at(s, &strain, &t, &flow);
                for (size_t i = 0; i < 6; ++i)
                    bent += strain[i] * t[i] * w;
                for (size_t k = 0; part.ceramic && k < x.size(); ++k)
                    balance[size_t(p[k])] -= (s.gradient[k][0] * flow[0] + s.gradient[k][1] * flow[1] + s.gradient[k][2] * flow[2]) * w;
            }
            if (made.resonances) {
                for (const Weighed &w : points) {
                    const Shapes s = shapesAt(x, w.at);
                    V u{0, 0, 0};
                    for (size_t k = 0; k < x.size(); ++k)
                        for (size_t d = 0; d < 3; ++d)
                            u[d] += s.value[k] * state.moved[3 * size_t(p[k]) + d];
                    mass += part.density * (u[0] * u[0] + u[1] * u[1] + u[2] * u[2]) * s.size * w.weight;
                }
                continue;
            }
            PiezoAnswers::Largest &most = largest[part.material];
            most.material = part.material;
            for (size_t k = 0; k < x.size(); ++k) {
                at(shapesAt(x, parentOf(k)), &strain, &t, &flow);
                for (size_t i = 0; i < 6; ++i)
                    stress[size_t(p[k])][i] += volume * t[i];
                weight[size_t(p[k])] += volume;
                if (const double size = gf::core::vonMises({t[0], t[1], t[2], t[5], t[3], t[4]}); size > most.stress) {
                    most.stress = size;
                    most.at = pointOf(grid, p[k]);
                }
            }
        }

        double furthest = 0;
        size_t there = 0;
        for (size_t p = 0; p < nodes; ++p)
            if (const double far = std::hypot(state.moved[3 * p], state.moved[3 * p + 1], state.moved[3 * p + 2]); far > furthest * (1 + 1e-9)) {
                furthest = far;
                there = p;
            }
        double scale = 1 / toMeters, volts = 1;
        if (made.resonances) {
            if (!(furthest > 0) || !(mass > 0) || !std::isfinite(bent))
                return fail(QString("the resonance at %1 Hz moves nothing").arg(state.frequency));
            answers->resonances.push_back({std::abs(state.frequency), std::sqrt(std::max(0.0, bent / mass)) / (2 * std::numbers::pi)});
            // The furthest made 1 in the study's lengths, and the potential with it.
            scale = 1 / furthest;
            volts = toMeters / furthest;
        } else {
            answers->moved = furthest;
            answers->movedAt = pointOf(grid, vtkIdType(there));
            std::map<double, double> byVolts;
            bool open = false;
            for (const PiezoElectrode &e : made.electrodes) {
                double q = 0;
                for (vtkIdType p : e.nodes)
                    q += balance[size_t(p)];
                answers->charges.push_back(q);
                answers->volts.push_back(e.unconnected ? potential[size_t(e.nodes.front())] : e.volts);
                open = open || e.unconnected;
                byVolts[e.volts] += q;
            }
            // Not what a force or a support moved by hand pressed out of it.
            const std::vector<gf::core::Support> &held = setup.supports;
            const bool moved = std::any_of(held.begin(), held.end(), [](const gf::core::Support &s) {
                return s.displacement.x.value_or(0) != 0 || s.displacement.y.value_or(0) != 0 || s.displacement.z.value_or(0) != 0;
            });
            if (byVolts.size() == 2 && !open && !moved && setup.steps.front().loads.empty())
                answers->capacitance = byVolts.rbegin()->second / (byVolts.rbegin()->first - byVolts.begin()->first);
            for (const auto &[name, l] : largest)
                answers->largest.push_back(l);
        }

        vtkNew<vtkUnstructuredGrid> filled;
        filled->CopyStructure(grid);
        filled->GetPointData()->PassData(grid->GetPointData());
        filled->GetCellData()->PassData(grid->GetCellData());
        filled->GetFieldData()->PassData(grid->GetFieldData());
        auto array = [&](const char *name, int width, const std::function<double(size_t, int)> &value) {
            vtkNew<vtkDoubleArray> v;
            v->SetName(name);
            v->SetNumberOfComponents(width);
            v->SetNumberOfTuples(vtkIdType(nodes));
            for (size_t p = 0; p < nodes; ++p)
                for (int d = 0; d < width; ++d)
                    v->SetComponent(vtkIdType(p), d, value(p, d));
            filled->GetPointData()->AddArray(v);
            return v.Get();
        };
        array("DISP", 3, [&](size_t p, int d) { return state.moved[3 * p + size_t(d)] * scale; });
        array("potential", 1, [&](size_t p, int) { return potential[p] * volts; });
        if (made.resonances) {
            const double f = std::abs(state.frequency);
            out.points.push_back({f, filled.Get(), QString("mode %1, %2 Hz").arg(answers->resonances.size()).arg(f, 0, 'g', 7)});
            continue;
        }
        constexpr size_t from[6] = {0, 1, 2, 5, 3, 4};  // xx yy zz xy yz zx, as every stress here
        gf::core::addDerivedStresses(filled, array("STRESS", 6, [&](size_t p, int i) { return stress[p][from[i]] / weight[p] / toPascal; }));
        out.points.push_back({1, filled.Get(), {}});
    }
    return out;
}

} // namespace gf::opencfs
