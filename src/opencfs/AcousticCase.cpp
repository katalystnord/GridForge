#include "opencfs/AcousticCase.h"
#include "opencfs/Tetrahedra.h"

#include "mesh/Boundary.h"

#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <set>

namespace gf::opencfs {

namespace {

struct Weighed {
    V at;
    double weight;  // of the parent's volume, a sixth
};

// The parent tetrahedron as a cube folded onto it, four points along each
// side: exact to the sixth power, and a quadratic element's pressure squared
// is the fourth.
std::vector<Weighed> fine()
{
    const double a = std::sqrt(3.0 / 7 - 2.0 / 7 * std::sqrt(1.2)), b = std::sqrt(3.0 / 7 + 2.0 / 7 * std::sqrt(1.2));
    const double wa = (18 + std::sqrt(30.0)) / 72, wb = (18 - std::sqrt(30.0)) / 72;
    const std::array<std::array<double, 2>, 4> line{{{(1 - b) / 2, wb}, {(1 - a) / 2, wa}, {(1 + a) / 2, wa}, {(1 + b) / 2, wb}}};
    std::vector<Weighed> out;
    for (const auto &[u, wu] : line)
        for (const auto &[v, wv] : line)
            for (const auto &[w, ww] : line)
                out.push_back({{u, v * (1 - u), w * (1 - u) * (1 - v)}, wu * wv * ww * (1 - u) * (1 - u) * (1 - v)});
    return out;
}

std::vector<V> nodesOf(vtkUnstructuredGrid *grid, vtkIdType cell, const vtkIdType **p, double toMeters)
{
    vtkIdType n;
    grid->GetCellPoints(cell, n, *p);
    std::vector<V> x(static_cast<size_t>(n));
    for (size_t a = 0; a < x.size(); ++a) {
        x[a] = pointOf(grid, (*p)[a]);
        for (double &v : x[a])
            v *= toMeters;
    }
    return x;
}

} // namespace

AcousticCase acousticCase(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return AcousticCase{};
    };
    error->clear();
    if (setup.steps.size() != 1 || setup.steps.front().kind != gf::core::kAcousticResonance)
        return fail("openCFS is given one acoustic resonance step here");
    const gf::core::AnalysisStep &step = setup.steps.front();
    if (!setup.contacts.empty())
        return fail("an acoustic resonance takes no contact: solids that touch are meshed as one, and the sound passes between them");
    if (!setup.supports.empty())
        return fail("an acoustic resonance takes no supports; its walls are rigid");
    if (mesh.points.empty() || !mesh.points.front().grid || mesh.points.front().grid->GetNumberOfCells() == 0)
        return fail("the mesh is empty");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const vtkIdType nodes = grid->GetNumberOfPoints(), cells = grid->GetNumberOfCells();
    if (const int other = otherThanTetrahedra(grid))
        return fail(QString("the mesh has other elements than tetrahedra (VTK's type %1); an acoustic resonance is solved on "
                            "tetrahedra only yet").arg(other));
    const Middles middle = middlesOf(grid);
    const bool millimeters = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const double toMeters = millimeters ? 1e-3 : 1;

    // What fills each solid. One fluid alone rings at frequencies its density
    // is no part of; where two meet, it is.
    AcousticCase out;
    std::set<QString> fluids;
    for (const auto &[group, name] : setup.assign)
        fluids.insert(name);
    out.speed.assign(size_t(cells), 0);
    out.density.assign(size_t(cells), 1);
    std::map<QString, int> region;
    std::vector<int> regionOf(size_t(cells), 0);
    std::map<QString, std::pair<double, double>> values;  // speed, density
    for (const auto &[group, name] : setup.assign) {
        const gf::core::Material *m = setup.material(name);
        const auto speed = m ? m->values.find("SpeedOfSound") : std::map<QString, double>::const_iterator{};
        if (!m || speed == m->values.end())
            return fail(QString("\"%1\" needs its speed of sound, in m/s, for an acoustic resonance: 343 in air at 20 \u00b0C").arg(name));
        if (!(speed->second > 0) || !std::isfinite(speed->second))
            return fail(QString("\"%1\": a speed of sound of %2; it is above 0").arg(name).arg(speed->second));
        double density = 1;
        if (fluids.size() > 1) {
            const auto given = m->values.find("Density");
            if (given == m->values.end())
                return fail(QString("\"%1\" needs its density: where two fluids meet, the sound that passes goes by it").arg(name));
            density = given->second * (millimeters ? 1e12 : 1);  // t/mm3
            if (!(density > 0) || !std::isfinite(density))
                return fail(QString("\"%1\": a density of %2; it is above 0").arg(name).arg(given->second));
        }
        values[name] = {speed->second, density};
        const gf::core::NamedSet *in = cellSet(mesh, group);
        if (!in)
            return fail(QString("the mesh has no solids of group \"%1\"").arg(group));
        const int r = region.try_emplace(name, int(region.size()) + 1).first->second;
        for (vtkIdType c : in->members) {
            out.speed[size_t(c)] = speed->second;
            out.density[size_t(c)] = density;
            regionOf[size_t(c)] = r;
        }
    }
    if (std::count(regionOf.begin(), regionOf.end(), 0) > 0)
        return fail("a solid has no material; the speed of sound in what fills it decides what it rings at");
    out.regions = int(region.size());

    // The openings, by the geometry face each outside side lies on.
    std::map<int, size_t> opening;  // geometry face -> which of step.open
    for (qsizetype k = 0; k < step.open.size(); ++k)
        for (int f : setup.group(step.open[k])->faces)
            opening[f] = size_t(k);
    std::vector<std::vector<vtkIdType>> sides;
    std::vector<size_t> sideOf;
    if (!opening.empty()) {
        const gf::mesh::OutsideFaces outside = gf::mesh::outsideFaces(mesh, error);
        if (!error->isEmpty())
            return {};
        std::set<int> met;
        for (const gf::mesh::OutsideFace &f : outside.faces)
            if (const auto at = opening.find(f.face); at != opening.end()) {
                met.insert(f.face);
                sides.push_back(sideNodes(f.corners, middle));
                sideOf.push_back(at->second);
            }
        for (const auto &[face, k] : opening)
            if (!met.count(face))
                return fail(QString("face %1 of \"%2\" is not on the outside of the mesh, so it is no opening").arg(face).arg(step.open[qsizetype(k)]));
    }

    const std::vector<vtkIdType> piece = piecesOf(grid);
    std::set<vtkIdType> closed;
    for (vtkIdType p = 0; p < nodes; ++p) {
        if (piece[size_t(p)] < 0)
            return fail(QString("the mesh has a node in no element, at %1").arg(place(pointOf(grid, p))));
        closed.insert(piece[size_t(p)]);
    }
    for (const auto &side : sides)
        closed.erase(piece[size_t(side.front())]);
    out.closed = int(closed.size());

    // The search starts far below the lowest a box of this size rings at.
    double bounds[6];
    grid->GetBounds(bounds);
    const double across = std::hypot(bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]) * toMeters;
    out.shift = 0.1 * *std::min_element(out.speed.begin(), out.speed.end()) / (2 * across);
    out.resolved = std::numeric_limits<double>::infinity();
    for (vtkIdType c = 0; c < cells; ++c) {
        const vtkIdType *p;
        const std::vector<V> x = nodesOf(grid, c, &p, toMeters);
        double longest = 0;
        for (const auto &[a, b] : kMiddles)
            longest = std::max(longest, std::hypot(x[size_t(a)][0] - x[size_t(b)][0], x[size_t(a)][1] - x[size_t(b)][1], x[size_t(a)][2] - x[size_t(b)][2]));
        out.resolved = std::min(out.resolved, out.speed[size_t(c)] / ((x.size() == 10 ? 5 : 10) * longest));
    }

    out.mesh = gmshText(grid, regionOf, out.regions, sides, sideOf, size_t(step.open.size()), toMeters);
    out.materials = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<cfsMaterialDataBase xmlns=\"http://www.cfs++.org/material\">\n";
    std::vector<QString> byNumber(size_t(out.regions) + 1);
    for (const auto &[name, r] : region)
        byNumber[size_t(r)] = name;
    QString regions, stored, surfaces, bounds_;
    for (int r = 1; r <= out.regions; ++r) {
        const QString &name = byNumber[size_t(r)];
        const auto [speed, density] = values[name];
        const gf::core::Material *m = setup.material(name);
        const auto from = m->source.find("SpeedOfSound");
        out.materials += QString("  <!-- %1: speed of sound, m/s, %2%3%4 -->\n").arg(said(name), digits(speed), from == m->source.end() ? QString() : ", " + said(from->second),
                                 fluids.size() > 1 ? QString() : QString("; a density of 1, which one fluid's resonances are no part of"));
        out.materials += QString("  <material name=\"m%1\"><acoustic><density><linear><real>%2</real></linear></density>"
                                 "<compressionModulus><linear><real>%3</real></linear></compressionModulus></acoustic></material>\n")
                             .arg(r).arg(digits(density), digits(density * speed * speed));
        regions += QString("      <region name=\"r%1\" material=\"m%1\"/> <!-- %2 -->\n").arg(r).arg(said(name));
        stored += QString("<region name=\"r%1\"/>").arg(r);
    }
    out.materials += "</cfsMaterialDataBase>\n";
    for (qsizetype k = 0; k < step.open.size(); ++k) {
        surfaces += QString("      <surfRegion name=\"e%1\"/> <!-- %2 -->\n").arg(k + 1).arg(said(step.open[k]));
        bounds_ += QString("        <soundSoft name=\"e%1\"/>\n").arg(k + 1);
    }
    if (!surfaces.isEmpty()) {
        surfaces = "    <surfRegionList>\n" + surfaces + "    </surfRegionList>\n";
        bounds_ = "      <bcsAndLoads>\n" + bounds_ + "      </bcsAndLoads>\n";
    }
    out.input = QString("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                        "<cfsSimulation xmlns=\"http://www.cfs++.org/simulation\">\n"
                        "  <!-- %1, written by GridForge; meters, hertz -->\n"
                        "  <fileFormats>\n"
                        "    <input><gmsh fileName=\"job.msh\"/></input>\n"
                        "    <output><hdf5/></output>\n"
                        "    <materialData file=\"mat.xml\" format=\"xml\"/>\n"
                        "  </fileFormats>\n"
                        "  <domain geometryType=\"3d\">\n"
                        "    <regionList>\n%2    </regionList>\n%3"
                        "  </domain>\n"
                        "  <sequenceStep>\n"
                        "    <analysis><eigenFrequency><isQuadratic>no</isQuadratic><numModes>%4</numModes>"
                        "<freqShift>%5</freqShift><writeModes>yes</writeModes></eigenFrequency></analysis>\n"
                        "    <pdeList><acoustic formulation=\"acouPressure\">\n"
                        "      <regionList>%6</regionList>\n%7"
                        "      <storeResults><nodeResult type=\"acouPressure\"><allRegions/></nodeResult></storeResults>\n"
                        "    </acoustic></pdeList>\n"
                        "  </sequenceStep>\n"
                        "</cfsSimulation>\n")
                    .arg(said(step.name), regions, surfaces, QString::number(step.modes + out.closed), digits(out.shift), stored, bounds_);
    return out;
}

gf::core::ResultsSeries acousticResults(const gf::core::ResultsSeries &mesh, const AcousticCase &made, int modes,
                                        const std::vector<double> &frequencies,
                                        const std::vector<std::vector<double>> &pressures, double toMeters,
                                        std::vector<Resonance> *found, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return gf::core::ResultsSeries{};
    };
    error->clear();
    found->clear();
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const size_t nodes = size_t(grid->GetNumberOfPoints()), count = pressures.size();
    if (made.speed.size() != size_t(grid->GetNumberOfCells()) || frequencies.size() != count)
        return fail("the resonances are of another mesh");
    for (const auto &p : pressures)
        if (p.size() != nodes)
            return fail(QString("%1 pressures for a mesh of %2 nodes").arg(p.size()).arg(nodes));

    // Each shape's own frequency: the energy in its motion over that in its
    // pressure (Rayleigh's quotient).
    std::vector<double> motion(count, 0), squeeze(count, 0);
    const std::vector<Weighed> points = fine();
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        const vtkIdType *p;
        const std::vector<V> x = nodesOf(grid, c, &p, toMeters);
        const double rho = made.density[size_t(c)], bulk = rho * made.speed[size_t(c)] * made.speed[size_t(c)];
        for (const Weighed &w : points) {
            const Shapes s = shapesAt(x, w.at);
            for (size_t k = 0; k < count; ++k) {
                double value = 0;
                V g{0, 0, 0};
                for (size_t a = 0; a < x.size(); ++a) {
                    const double at = pressures[k][size_t(p[a])];
                    value += s.value[a] * at;
                    for (size_t j = 0; j < 3; ++j)
                        g[j] += s.gradient[a][j] * at;
                }
                motion[k] += (g[0] * g[0] + g[1] * g[1] + g[2] * g[2]) / rho * s.size * w.weight;
                squeeze[k] += value * value / bulk * s.size * w.weight;
            }
        }
    }
    std::vector<double> checked(count, 0);
    for (size_t k = 0; k < count; ++k) {
        if (!(squeeze[k] > 0) || !std::isfinite(squeeze[k]) || !std::isfinite(frequencies[k]))
            return fail(QString("resonance %1 has no pressure anywhere").arg(k + 1));
        checked[k] = std::sqrt(motion[k] / squeeze[k]) / (2 * std::numbers::pi);
    }
    std::vector<size_t> order(count);
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return std::abs(frequencies[a]) < std::abs(frequencies[b]); });
    const size_t still = size_t(made.closed);
    if (count <= still)
        return fail("openCFS found no resonance above 0 Hz");
    // Those at 0 Hz come out near it, by rounding.
    if (still > 0 && !(checked[order[still - 1]] < 1e-3 * std::abs(frequencies[order[still]])))
        return fail(QString("openCFS gave no resonance at 0 Hz for each closed space: the lowest are %1 and %2 Hz")
                        .arg(frequencies[order[still - 1]]).arg(frequencies[order[still]]));
    order.erase(order.begin(), order.begin() + std::ptrdiff_t(still));
    order.resize(std::min(order.size(), size_t(std::max(1, modes))));

    gf::core::ResultsSeries out;
    out.sets = mesh.sets;
    out.provenance = mesh.provenance;
    for (size_t k : order) {
        // The largest made 1, and above 0: of two equally far from 0, the first node's.
        double most = 0;
        for (double v : pressures[k])
            if (std::abs(v) > std::abs(most) * (1 + 1e-6))
                most = v;
        vtkNew<vtkUnstructuredGrid> filled;
        filled->CopyStructure(grid);
        filled->GetPointData()->PassData(grid->GetPointData());
        filled->GetCellData()->PassData(grid->GetCellData());
        filled->GetFieldData()->PassData(grid->GetFieldData());
        vtkNew<vtkDoubleArray> pressure;
        pressure->SetName("sound pressure");
        pressure->SetNumberOfTuples(vtkIdType(nodes));
        for (size_t p = 0; p < nodes; ++p)
            pressure->SetValue(vtkIdType(p), pressures[k][p] / most);
        filled->GetPointData()->AddArray(pressure);
        const double f = std::abs(frequencies[k]);
        found->push_back({f, checked[k]});
        out.points.push_back({f, filled.Get(), QString("mode %1, %2 Hz").arg(found->size()).arg(f, 0, 'g', 7)});
    }
    return out;
}

} // namespace gf::opencfs
