#include "opencfs/MagneticCase.h"
#include "opencfs/Tetrahedra.h"

#include "core/SideFaces.h"
#include "mesh/Boundary.h"

#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>
#include <set>

namespace gf::opencfs {

namespace {

// `cells` of the mesh as one of their own, its points numbered anew.
void takeOut(const gf::core::ResultsSeries &mesh, const std::vector<vtkIdType> &cells, MagneticCase &out)
{
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    std::vector<vtkIdType> pointTo(size_t(grid->GetNumberOfPoints()), -1), cellTo(size_t(grid->GetNumberOfCells()), -1);
    vtkNew<vtkUnstructuredGrid> part;
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    part->Allocate(vtkIdType(cells.size()));
    for (vtkIdType c : cells) {
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        std::vector<vtkIdType> own;
        for (vtkIdType k = 0; k < n; ++k) {
            vtkIdType &to = pointTo[size_t(p[k])];
            if (to < 0) {
                to = points->InsertNextPoint(grid->GetPoint(p[k]));
                out.pointOf.push_back(p[k]);
            }
            own.push_back(to);
        }
        cellTo[size_t(c)] = part->InsertNextCell(grid->GetCellType(c), n, own.data());
        out.cellOf.push_back(c);
    }
    part->SetPoints(points);
    std::map<gf::core::SideKey, int> sides;
    for (const auto &[key, face] : gf::core::sideFaces(grid)) {
        std::vector<vtkIdType> own;
        for (vtkIdType p : key)
            if (p >= 0)
                own.push_back(pointTo[size_t(p)]);
        if (std::find(own.begin(), own.end(), vtkIdType(-1)) == own.end())
            sides[gf::core::sideKey(own)] = face;
    }
    if (!sides.empty())
        gf::core::setSideFaces(part, sides);
    for (const gf::core::NamedSet &s : mesh.sets) {
        gf::core::NamedSet own{s.name, s.nodes, {}};
        for (vtkIdType m : s.members)
            if (const vtkIdType to = (s.nodes ? pointTo : cellTo)[size_t(m)]; to >= 0)
                own.members.push_back(to);
        if (!own.members.empty())
            out.conductor.sets.push_back(own);
    }
    gf::core::TimePoint at;
    at.grid = part;
    out.conductor.points.push_back(at);
}

} // namespace

MagneticCase magneticCase(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return MagneticCase{};
    };
    error->clear();
    if (setup.steps.size() != 1 || !gf::core::isMagnetic(setup))
        return fail("openCFS is given one magnetic field step here");
    const gf::core::AnalysisStep &step = setup.steps.front();
    if (!setup.contacts.empty())
        return fail("a magnetic field takes no contact: solids that touch are meshed as one, and the field passes between them");
    if (step.potentials.empty())
        return fail(QString("step %1: no current is given; it is what makes the field").arg(step.name));
    if (mesh.points.empty() || !mesh.points.front().grid || mesh.points.front().grid->GetNumberOfCells() == 0)
        return fail("the mesh is empty");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const vtkIdType cells = grid->GetNumberOfCells();
    if (const int other = otherThanTetrahedra(grid))
        return fail(QString("the mesh has other elements than tetrahedra (VTK's type %1); a magnetic field is solved on tetrahedra only yet").arg(other));
    const std::vector<vtkIdType> piece = piecesOf(grid);
    if (std::set<vtkIdType>(piece.begin(), piece.end()).size() != 1)
        return fail("the mesh is in pieces that do not touch; the field passes through what lies between, so mesh the air there as well");

    MagneticCase out;
    out.permeability.assign(size_t(cells), 0);
    out.material.assign(size_t(cells), {});
    std::vector<bool> conducts(size_t(cells), false);
    gf::core::Setup carrying = setup;  // the conductor's own set-up
    carrying.steps.front().kind = gf::core::kElectricCurrent;
    for (const auto &[group, name] : setup.assign) {
        const gf::core::Material *m = setup.material(name);
        const auto mu = m ? m->values.find("RelativePermeability") : std::map<QString, double>::const_iterator{};
        if (!m || mu == m->values.end())
            return fail(QString("\"%1\" needs its relative permeability for a magnetic field: 1 in air and copper, thousands in iron").arg(name));
        if (!(mu->second > 0) || !std::isfinite(mu->second))
            return fail(QString("\"%1\": a relative permeability of %2; it is above 0").arg(name).arg(mu->second));
        const gf::core::NamedSet *in = cellSet(mesh, group);
        if (!in)
            return fail(QString("the mesh has no solids of group \"%1\"").arg(group));
        const auto sigma = m->values.find("ElectricalConductivity");
        for (vtkIdType c : in->members) {
            out.permeability[size_t(c)] = mu->second * kVacuumPermeability;
            out.material[size_t(c)] = name;
            conducts[size_t(c)] = sigma != m->values.end();
        }
        if (sigma == m->values.end())
            carrying.assign.erase(group);
    }
    if (std::count(out.permeability.begin(), out.permeability.end(), 0.0) > 0)
        return fail("a solid has no material; what fills it decides its field, air as well");

    // The outside, and what the current enters and leaves by.
    const gf::mesh::OutsideFaces outside = gf::mesh::outsideFaces(mesh, error);
    if (!error->isEmpty())
        return {};
    std::map<int, size_t> holder;  // geometry face -> its group among the potentials
    for (size_t k = 0; k < step.potentials.size(); ++k)
        for (int f : setup.group(step.potentials[k].group)->faces)
            holder[f] = k;
    std::vector<vtkIdType> joined(size_t(grid->GetNumberOfPoints()));  // conducting cells by their shared points
    std::iota(joined.begin(), joined.end(), vtkIdType(0));
    const auto root = [&](vtkIdType p) {
        while (joined[size_t(p)] != p)
            p = joined[size_t(p)] = joined[size_t(joined[size_t(p)])];
        return p;
    };
    const auto first = [&](vtkIdType c) {
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        return p[0];
    };
    for (vtkIdType c = 0; c < cells; ++c) {
        if (!conducts[size_t(c)])
            continue;
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        for (vtkIdType k = 1; k < n; ++k)
            joined[size_t(root(p[k]))] = root(p[0]);
    }
    const Middles middle = middlesOf(grid);
    std::vector<std::vector<vtkIdType>> sides;
    std::vector<size_t> sideOf;
    std::set<vtkIdType> entered;
    std::set<int> met;
    for (const gf::mesh::OutsideFace &f : outside.faces) {
        const auto at = holder.find(f.face);
        sides.push_back(sideNodes(f.corners, middle));
        sideOf.push_back(at == holder.end() ? step.potentials.size() : at->second);
        if (at == holder.end())
            continue;
        met.insert(f.face);
        if (!conducts[size_t(f.cell)])
            return fail(QString("\"%1\" is on \"%2\", which has no electrical conductivity: a current enters what conducts")
                            .arg(step.potentials[at->second].group, out.material[size_t(f.cell)]));
        entered.insert(root(first(f.cell)));
    }
    for (const auto &[face, k] : holder)
        if (!met.count(face))
            return fail(QString("face %1 of \"%2\" is not on the outside of the mesh: a current that enters inside, or a coil closed on itself, is "
                                "not taken yet; let the conductor reach the outside of the air").arg(face).arg(step.potentials[k].group));
    std::vector<vtkIdType> carry;
    std::vector<bool> carries(size_t(cells), false);
    for (vtkIdType c = 0; c < cells; ++c)
        if (conducts[size_t(c)] && entered.count(root(first(c)))) {
            carry.push_back(c);
            carries[size_t(c)] = true;
        }
    takeOut(mesh, carry, out);
    for (auto it = carrying.assign.begin(); it != carrying.assign.end();)  // iron that conducts and carries none
        it = cellSet(out.conductor, it->first) ? std::next(it) : carrying.assign.erase(it);
    out.current = electricCase(carrying, out.conductor, error);
    if (!out.current.ok())
        return {};

    // A material that carries the current in one place and not in another is two regions.
    std::map<std::pair<QString, bool>, int> region;
    std::vector<int> &regionOf = out.regionOf;
    regionOf.assign(size_t(cells), 0);
    for (size_t c = 0; c < size_t(cells); ++c)
        region.try_emplace({out.material[c], carries[c]}, 0);
    for (auto &[key, r] : region)
        r = ++out.regions;
    for (size_t c = 0; c < size_t(cells); ++c)
        regionOf[c] = region.at({out.material[c], carries[c]});
    const size_t groups = step.potentials.size() + (std::count(sideOf.begin(), sideOf.end(), step.potentials.size()) > 0 ? 1 : 0);
    const double toMeters = setup.units == gf::core::Units::MillimetreNewtonSecond ? 1e-3 : 1;
    out.mesh = gmshText(grid, regionOf, out.regions, sides, sideOf, groups, toMeters);

    out.materials = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<cfsMaterialDataBase xmlns=\"http://www.cfs++.org/material\">\n";
    QString regions, surfaces, all, wires, parts, bounds, shut;
    for (const auto &[key, r] : region) {
        const gf::core::Material *m = setup.material(key.first);
        const double mu = m->values.at("RelativePermeability"), sigma = key.second ? m->values.at("ElectricalConductivity") : 0;
        out.materials += QString("  <!-- %1: relative permeability %2%3 -->\n").arg(said(m->name), digits(mu), key.second ? QString(", electrical conductivity, S/m, %1").arg(digits(sigma)) : QString());
        // The field's own conductivity is for eddy currents, which a steady one makes none of.
        out.materials += QString("  <material name=\"m%1\">%2<magnetic><electricConductivity><linear><isotropic><real>0</real></isotropic></linear></electricConductivity>"
                                 "<permeability><linear><isotropic><real>%3</real></isotropic></linear></permeability></magnetic></material>\n")
                             .arg(r).arg(key.second ? QString("<elecConduction><electricConductivity><linear><isotropic><real>%1</real></isotropic></linear></electricConductivity></elecConduction>").arg(digits(sigma)) : QString())
                             .arg(digits(mu * kVacuumPermeability));
        regions += QString("      <region name=\"r%1\" material=\"m%1\"/> <!-- %2%3 -->\n").arg(r).arg(said(m->name), key.second ? ", carrying the current" : "");
        all += QString("<region name=\"r%1\" polyId=\"field\"/>").arg(r);
        if (!key.second)
            continue;
        wires += QString("<region name=\"r%1\" polyId=\"current\"/>").arg(r);
        parts += QString("        <part id=\"%1\"><regionList><region name=\"r%1\"/></regionList>\n"
                         "          <direction><external normalise=\"no\"><sequenceStep index=\"1\"><quantity name=\"elecCurrentDensity\" pdeName=\"elecConduction\"/>"
                         "<timeFreqMapping><constant/></timeFreqMapping></sequenceStep></external></direction>\n"
                         "          <wireCrossSection area=\"1\"/></part>\n").arg(r);
    }
    out.materials += "</cfsMaterialDataBase>\n";
    for (size_t e = 0; e < groups; ++e) {
        const bool given = e < step.potentials.size();
        surfaces += QString("      <surfRegion name=\"e%1\"/> <!-- %2 -->\n").arg(e + 1).arg(given ? said(step.potentials[e].group) : QString("the rest of the outside"));
        if (given)
            bounds += QString("        <potential name=\"e%1\" value=\"%2\"/>\n").arg(e + 1).arg(digits(out.current.electrodes[e].volts));
        shut += QString("<fluxParallel name=\"e%1\"/>").arg(e + 1);
    }
    // openCFS steadies the field's equations with this share of 1/permeability
    // as a conductivity, by itself 1e-6. In the air beside iron that let some of
    // the current's field leak away: 0.2 to 0.6 % of the energy at a relative
    // permeability of 1000, more on a finer mesh. At 1e-9 none was seen, nor at
    // 10000 (docs/magnetic-fields.md); less still for what is more magnetic.
    double strongest = 1;
    for (double mu : out.permeability)
        strongest = std::max(strongest, mu / kVacuumPermeability);
    const double penalty = 1e-9 * std::min(1.0, 1e4 / strongest);
    // By name: the texts hold what the study calls things, which may hold a "%1".
    out.input = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                "<cfsSimulation xmlns=\"http://www.cfs++.org/simulation\">\n"
                "  <!-- " + said(step.name) + ", written by GridForge; meters, volts and tesla -->\n"
                "  <fileFormats>\n"
                "    <input><gmsh fileName=\"job.msh\"/></input>\n"
                "    <output><hdf5 id=\"h5\"/><text id=\"txt\"/></output>\n"
                "    <materialData file=\"mat.xml\" format=\"xml\"/>\n"
                "  </fileFormats>\n"
                "  <domain geometryType=\"3d\">\n"
                "    <regionList>\n" + regions + "    </regionList>\n"
                "    <surfRegionList>\n" + surfaces + "    </surfRegionList>\n"
                "  </domain>\n"
                "  <fePolynomialList><Legendre id=\"field\"><isoOrder>2</isoOrder></Legendre><Lagrange id=\"current\"><gridOrder/></Lagrange></fePolynomialList>\n"
                "  <sequenceStep index=\"1\">\n"
                "    <analysis><static/></analysis>\n"
                "    <pdeList><elecConduction>\n"
                "      <regionList>" + wires + "</regionList>\n"
                "      <bcsAndLoads>\n" + bounds + "      </bcsAndLoads>\n"
                "      <storeResults>\n"
                "        <elemResult type=\"elecCurrentDensity\"><allRegions outputIds=\"h5\"/></elemResult>\n"
                "        <nodeResult type=\"elecPotential\"><allRegions outputIds=\"h5\"/></nodeResult>\n"
                "        <regionResult type=\"elecPower\"><allRegions outputIds=\"txt\"/></regionResult>\n"
                "      </storeResults>\n"
                "    </elecConduction></pdeList>\n"
                "    <linearSystems><system><solverList><superlu/></solverList></system></linearSystems>\n"
                "  </sequenceStep>\n"
                "  <sequenceStep index=\"2\">\n"
                "    <analysis><static/></analysis>\n"
                "    <pdeList><magneticEdge>\n"
                "      <penaltyFactor>" + digits(penalty) + "</penaltyFactor>\n"
                "      <regionList>" + all + "</regionList>\n"
                "      <bcsAndLoads>" + shut + "</bcsAndLoads>\n"
                "      <coilList><coil id=\"c\"><source type=\"current\" value=\"1\"/>\n" + parts + "      </coil></coilList>\n"
                "      <storeResults>\n"
                "        <elemResult type=\"magFluxDensity\"><allRegions outputIds=\"h5\"/></elemResult>\n"
                "        <regionResult type=\"magEnergy\"><allRegions outputIds=\"txt\"/></regionResult>\n"
                "      </storeResults>\n"
                "    </magneticEdge></pdeList>\n"
                "    <linearSystems><system><solverList><cg><tol>1e-8</tol><maxIter>20000</maxIter></cg></solverList>"
                "<precondList><IC0/></precondList></system></linearSystems>\n"
                "  </sequenceStep>\n"
                "</cfsSimulation>\n";
    return out;
}

QString unsettled(const QString &info)
{
    if (info.contains("solutionIsOkay=\"no\""))
        return "openCFS's field did not settle: its iterations ended before the equations were met";
    if (!info.contains("solutionIsOkay=\"yes\""))
        return "openCFS did not say whether its field settled (job.info.xml)";
    return {};
}

gf::core::ResultsSeries magneticResults(const gf::core::ResultsSeries &mesh, const MagneticCase &made,
                                        const std::vector<double> &potential, const std::vector<V> &flux,
                                        double toMeters, MagneticAnswers *answers, QString *error)
{
    error->clear();
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const size_t nodes = size_t(grid->GetNumberOfPoints()), cells = size_t(grid->GetNumberOfCells());
    if (flux.size() != cells) {
        *error = QString("%1 values of the field for a mesh of %2 elements").arg(flux.size()).arg(cells);
        return {};
    }
    MagneticAnswers found;
    const gf::core::ResultsSeries current = electricResults(made.conductor, made.current, potential, toMeters, &found.current, error);
    if (!error->isEmpty())
        return {};
    for (double a : found.current.charges)
        found.amps += std::max(a, 0.0);
    const double scale = found.current.scale;
    std::map<int, QString> materialOf;
    for (size_t c = 0; c < cells; ++c) {
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(vtkIdType(c), n, p);
        std::vector<V> x(static_cast<size_t>(n));
        for (size_t a = 0; a < x.size(); ++a) {
            x[a] = pointOf(grid, p[a]);
            for (double &v : x[a])
                v *= toMeters;
        }
        double volume = 0;
        for (const V &at : gauss())
            volume += shapesAt(x, at).size / 24;
        const double size = std::hypot(flux[c][0], flux[c][1], flux[c][2]) * scale;
        found.energy += size * size / (2 * made.permeability[c]) * volume;
        materialOf[made.regionOf[c]] = made.material[c];
    }
    // A region at a time: where the material or the current ends the field jumps or bends.
    const AtNodes field = toNodes(grid, flux, made.regionOf);
    std::map<QString, ElectricAnswers::Largest> largest;
    for (size_t p = 0; p < nodes; ++p)
        for (const auto &[r, b] : field.of[p]) {
            ElectricAnswers::Largest &most = largest[materialOf[r]];
            most.material = materialOf[r];
            if (const double size = std::hypot(b[0], b[1], b[2]) * std::abs(scale); size > most.field) {
                most.field = size;
                most.at = pointOf(grid, vtkIdType(p));
            }
        }
    for (const auto &[name, l] : largest)
        found.largest.push_back(l);
    if (answers)
        *answers = found;

    gf::core::ResultsSeries out;
    out.sets = mesh.sets;
    out.provenance = mesh.provenance;
    vtkNew<vtkUnstructuredGrid> filled;
    filled->CopyStructure(grid);
    filled->GetPointData()->PassData(grid->GetPointData());
    filled->GetCellData()->PassData(grid->GetCellData());
    filled->GetFieldData()->PassData(grid->GetFieldData());
    auto array = [&](const char *name, int width, const std::function<double(size_t, int)> &value) {
        vtkNew<vtkDoubleArray> a;
        a->SetName(name);
        a->SetNumberOfComponents(width);
        a->SetNumberOfTuples(vtkIdType(nodes));
        for (size_t p = 0; p < nodes; ++p)
            for (int d = 0; d < width; ++d)
                a->SetComponent(vtkIdType(p), d, value(p, d));
        filled->GetPointData()->AddArray(a);
    };
    array("magnetic flux density", 3, [&](size_t p, int d) { return scale * field.mean(p)[size_t(d)]; });
    array("flux density", 1, [&](size_t p, int) {
        const V b = field.mean(p);
        return std::abs(scale) * std::hypot(b[0], b[1], b[2]);
    });
    std::vector<V> density(nodes, V{0, 0, 0});
    if (vtkDataArray *j = current.points.front().grid->GetPointData()->GetArray("current density"))
        for (size_t k = 0; k < made.pointOf.size(); ++k)
            j->GetTuple(vtkIdType(k), density[size_t(made.pointOf[k])].data());
    array("current density", 3, [&](size_t p, int d) { return density[p][size_t(d)]; });
    gf::core::TimePoint at;
    at.grid = filled;
    at.time = 1;
    out.points.push_back(at);
    return out;
}

} // namespace gf::opencfs
