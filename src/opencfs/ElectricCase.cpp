#include "opencfs/ElectricCase.h"
#include "opencfs/Tetrahedra.h"

#include "mesh/Boundary.h"

#include <vtkCellData.h>
#include <vtkNew.h>
#include <vtkFieldData.h>
#include <vtkDoubleArray.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>

namespace gf::opencfs {

ElectricCase electricCase(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error)
{
    auto fail = [&](const QString &why) {
        *error = why;
        return ElectricCase{};
    };
    error->clear();
    if (setup.steps.size() != 1 || !gf::core::isElectric(setup) || gf::core::isMagnetic(setup))
        return fail("openCFS is given one electric field or electric current step here");
    const gf::core::AnalysisStep &step = setup.steps.front();
    const bool conducts = step.kind == gf::core::kElectricCurrent;
    const QString an = "an " + step.kind;
    if (!setup.contacts.empty())
        return fail(QString("%1 takes no contact: solids that touch are meshed as one, and the %2 passes between them").arg(an, conducts ? "current" : "field"));
    if (!setup.supports.empty())
        return fail(an + " takes no supports; nothing moves in it");
    const gf::core::Potential *given = nullptr, *level = nullptr;  // the current, and what it runs to
    for (const gf::core::Potential &p : step.potentials) {
        if (p.amps && given)
            return fail(QString("step %1: \"%2\" and \"%3\" are both given a current; one is taken yet, beside potentials").arg(step.name, given->group, p.group));
        (p.amps ? given : level) = &p;
    }
    if (given && !level)
        return fail(QString("step %1: the current into \"%2\" has nowhere to go; hold other faces at a potential, 0 V for ground").arg(step.name, given->group));
    if (given && !std::all_of(step.potentials.begin(), step.potentials.end(), [&](const gf::core::Potential &p) { return p.amps || p.volts == level->volts; }))
        return fail(QString("step %1: beside the current into \"%2\", every other group is held at one potential").arg(step.name, given->group));
    if (step.potentials.empty())
        return fail(QString("step %1: nothing is held at a potential").arg(step.name));
    if (!given && std::all_of(step.potentials.begin(), step.potentials.end(),
                    [&](const gf::core::Potential &p) { return p.volts == step.potentials.front().volts; }))
        return fail(QString("step %1: everything held is at %2 V, so %3")
                        .arg(step.name).arg(step.potentials.front().volts)
                        .arg(conducts ? "no current runs; hold some faces at another potential, or give them a current"
                                      : "there is no field; hold some faces at another potential"));
    if (mesh.points.empty() || !mesh.points.front().grid || mesh.points.front().grid->GetNumberOfCells() == 0)
        return fail("the mesh is empty");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const vtkIdType nodes = grid->GetNumberOfPoints(), cells = grid->GetNumberOfCells();
    if (const int other = otherThanTetrahedra(grid))
        return fail(QString("the mesh has other elements than tetrahedra (VTK's type %1); %2 is solved on "
                            "tetrahedra only yet").arg(other).arg(an));
    const Middles middle = middlesOf(grid);

    // What fills each solid.
    ElectricCase out;
    out.conducts = conducts;
    const QString property = conducts ? "ElectricalConductivity" : "RelativePermittivity";
    out.coefficient.assign(size_t(cells), 0);
    out.material.assign(size_t(cells), {});
    std::map<QString, int> region;  // material -> 1 ...
    std::vector<int> regionOf(size_t(cells), 0);
    for (const auto &[group, name] : setup.assign) {
        const gf::core::Material *m = setup.material(name);
        const auto value = m ? m->values.find(property) : std::map<QString, double>::const_iterator{};
        if (!m || value == m->values.end())
            return fail(conducts ? QString("\"%1\" needs its electrical conductivity, in S/m, for an electric current").arg(name) : QString("\"%1\" needs its relative permittivity for an electric field: 1 in empty space, 1.0006 in air").arg(name));
        if (conducts && (!(value->second > 0) || !std::isfinite(value->second)))
            return fail(QString("\"%1\": an electrical conductivity of %2; it is above 0").arg(name).arg(value->second));
        if (!conducts && (!(value->second >= 1) || !std::isfinite(value->second)))
            return fail(QString("\"%1\": a relative permittivity of %2; it is 1 (empty space) or above").arg(name).arg(value->second));
        const gf::core::NamedSet *in = cellSet(mesh, group);
        if (!in)
            return fail(QString("the mesh has no solids of group \"%1\"").arg(group));
        const int r = region.try_emplace(name, int(region.size()) + 1).first->second;
        for (vtkIdType c : in->members) {
            out.coefficient[size_t(c)] = value->second * (conducts ? 1 : kVacuumPermittivity);
            out.material[size_t(c)] = name;
            regionOf[size_t(c)] = r;
        }
    }
    if (std::count(regionOf.begin(), regionOf.end(), 0) > 0)
        return fail(conducts ? "a solid has no material; what it is made of decides the current through it"
                             : "a solid has no material; what fills it decides its field, air as well");
    out.regions = int(region.size());

    // The faces held, by the geometry face each outside side lies on.
    const gf::mesh::OutsideFaces outside = gf::mesh::outsideFaces(mesh, error);
    if (!error->isEmpty())
        return {};
    std::map<int, size_t> holder;  // geometry face -> electrode
    for (const gf::core::Potential &p : step.potentials) {
        for (int f : setup.group(p.group)->faces)
            holder[f] = out.electrodes.size();
        out.electrodes.push_back({p.group, p.amps ? level->volts + 1 : p.volts, p.amps, {}});
    }
    std::vector<std::vector<vtkIdType>> sides;
    std::vector<size_t> sideOf;
    std::set<int> met;
    for (const gf::mesh::OutsideFace &f : outside.faces) {
        const auto at = holder.find(f.face);
        if (at == holder.end())
            continue;
        met.insert(f.face);
        sides.push_back(sideNodes(f.corners, middle));
        sideOf.push_back(at->second);
    }
    for (const auto &[face, e] : holder)
        if (!met.count(face))
            return fail(QString("face %1 of \"%2\" is not on the outside of the mesh: a potential on a face between two solids is not "
                                "taken yet").arg(face).arg(out.electrodes[e].group));
    std::map<vtkIdType, size_t> held;
    for (size_t k = 0; k < sides.size(); ++k)
        for (vtkIdType p : sides[k]) {
            const auto [had, fresh] = held.emplace(p, sideOf[k]);
            if (!fresh && out.electrodes[had->second].volts != out.electrodes[sideOf[k]].volts)
                return given ? fail(QString("\"%1\" and \"%2\" touch, at %3: a short circuit, where the current has no end; leave a gap between them")
                                        .arg(out.electrodes[had->second].group, out.electrodes[sideOf[k]].group, place(pointOf(grid, p))))
                             : fail(QString("\"%1\" at %2 V and \"%3\" at %4 V touch, at %5: a short circuit, where the field has no end; leave "
                                    "a gap between them")
                                .arg(out.electrodes[had->second].group).arg(out.electrodes[had->second].volts)
                                .arg(out.electrodes[sideOf[k]].group).arg(out.electrodes[sideOf[k]].volts)
                                .arg(place(pointOf(grid, p))));
        }
    for (const auto &[p, e] : held)
        out.electrodes[e].nodes.push_back(p);

    // Every piece of the mesh must be held somewhere: one that is not could
    // be at any potential.
    const std::vector<vtkIdType> piece = piecesOf(grid);  // -1: in no element
    std::set<vtkIdType> pinned;
    for (const auto &[p, e] : held)
        pinned.insert(piece[size_t(p)]);
    for (vtkIdType p = 0; p < nodes; ++p) {
        if (piece[size_t(p)] < 0)
            return fail(QString("the mesh has a node in no element, at %1").arg(place(pointOf(grid, p))));
        if (!pinned.count(piece[size_t(p)]))
            return fail(QString("a part of the mesh, at %1, is joined to nothing held at a potential, so its own is not settled").arg(place(pointOf(grid, p))));
    }

    // The mesh, as Gmsh's format 2.2 has it: the regions "r1" ..., the
    // faces held "e1" ....
    const double toMeters = setup.units == gf::core::Units::MillimetreNewtonSecond ? 1e-3 : 1;
    out.mesh = gmshText(grid, regionOf, out.regions, sides, sideOf, out.electrodes.size(), toMeters);

    // The materials and the case, what the study calls them in comments.
    out.materials = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<cfsMaterialDataBase xmlns=\"http://www.cfs++.org/material\">\n";
    QString regions, stored, bounds, surfaces;
    std::vector<QString> byNumber(size_t(out.regions) + 1);
    for (const auto &[name, r] : region)
        byNumber[size_t(r)] = name;
    for (int r = 1; r <= out.regions; ++r) {
        const gf::core::Material *m = setup.material(byNumber[size_t(r)]);
        const auto from = m->source.find(property);
        const double value = m->values.at(property);
        out.materials += QString("  <!-- %1: %4 %2%3 -->\n").arg(said(m->name)).arg(digits(value), from == m->source.end() ? QString() : ", " + said(from->second), conducts ? "electrical conductivity, S/m," : "relative permittivity");
        out.materials += QString("  <material name=\"m%1\"><%3><%4><linear><isotropic><real>%2</real></isotropic></linear>"
                                 "</%4></%3></material>\n").arg(r).arg(digits(value * (conducts ? 1 : kVacuumPermittivity)),
                                                                   conducts ? "elecConduction" : "electric", conducts ? "electricConductivity" : "permittivity");
        regions += QString("      <region name=\"r%1\" material=\"m%1\"/> <!-- %2 -->\n").arg(r).arg(said(m->name));
        stored += QString("<region name=\"r%1\"/>").arg(r);
    }
    out.materials += "</cfsMaterialDataBase>\n";
    for (size_t e = 0; e < out.electrodes.size(); ++e) {
        surfaces += QString("      <surfRegion name=\"e%1\"/> <!-- %2%3 -->\n").arg(e + 1).arg(said(out.electrodes[e].group),
                        out.electrodes[e].amps ? QString(": 1 V above the rest, then scaled to %1 A").arg(digits(*out.electrodes[e].amps)) : QString());
        bounds += QString("        <potential name=\"e%1\" value=\"%2\"/>\n").arg(e + 1).arg(digits(out.electrodes[e].volts));
    }
    out.input = QString("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                        "<cfsSimulation xmlns=\"http://www.cfs++.org/simulation\">\n"
                        "  <!-- %1, written by GridForge; meters and volts -->\n"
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
                        "    <analysis><static/></analysis>\n"
                        "    <pdeList><%6>\n"
                        "      <regionList>%4</regionList>\n"
                        "      <bcsAndLoads>\n%5      </bcsAndLoads>\n"
                        "      <storeResults>\n"
                        "        <nodeResult type=\"elecPotential\"><allRegions outputIds=\"h5\"/></nodeResult>\n"
                        "        <regionResult type=\"%7\"><allRegions outputIds=\"txt\"/></regionResult>\n"
                        "      </storeResults>\n"
                        "    </%6></pdeList>\n"
                        "    <linearSystems><system><solverList><superlu/></solverList></system></linearSystems>\n"
                        "  </sequenceStep>\n"
                        "</cfsSimulation>\n").arg(said(step.name), regions, surfaces, stored, bounds, conducts ? "elecConduction" : "electrostatic", conducts ? "elecPower" : "elecEnergy");
    return out;
}

std::vector<double> readPotential(const QString &path, const gf::core::ResultsSeries &mesh, double toMeters, QString *error)
{
    return readNodes(path, mesh, toMeters, "elecPotential", 1, error);
}

gf::core::ResultsSeries electricResults(const gf::core::ResultsSeries &mesh, const ElectricCase &made,
                                        const std::vector<double> &potential, double toMeters,
                                        ElectricAnswers *answers, QString *error)
{
    error->clear();
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const size_t nodes = size_t(grid->GetNumberOfPoints()), cells = size_t(grid->GetNumberOfCells());
    if (potential.size() != nodes || made.coefficient.size() != cells) {
        *error = QString("%1 potentials for a mesh of %2 nodes").arg(potential.size()).arg(nodes);
        return {};
    }
    std::vector<V> field(nodes, V{0, 0, 0});
    std::vector<double> weight(nodes, 0), balance(nodes, 0), heat(nodes, 0);
    std::map<QString, ElectricAnswers::Largest> largest;
    double energy = 0;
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
        const double coefficient = made.coefficient[c];
        auto fieldAt = [&](const Shapes &s) {
            V e{0, 0, 0};
            for (size_t a = 0; a < x.size(); ++a)
                for (size_t j = 0; j < 3; ++j)
                    e[j] -= s.gradient[a][j] * potential[size_t(p[a])];
            return e;
        };
        double volume = 0;
        for (const V &at : gauss()) {
            const Shapes s = shapesAt(x, at);
            const V e = fieldAt(s);
            const double w = s.size / 24;
            volume += w;
            energy += (made.conducts ? 1 : 0.5) * coefficient * (e[0] * e[0] + e[1] * e[1] + e[2] * e[2]) * w;
            for (size_t a = 0; a < x.size(); ++a)
                balance[size_t(p[a])] -= coefficient * (s.gradient[a][0] * e[0] + s.gradient[a][1] * e[1] + s.gradient[a][2] * e[2]) * w;
        }
        ElectricAnswers::Largest &most = largest[made.material[c]];
        most.material = made.material[c];
        for (size_t a = 0; a < x.size(); ++a) {
            V e = fieldAt(shapesAt(x, parentOf(a)));
            const size_t at = size_t(p[a]);
            if (made.conducts) {
                heat[at] += volume * coefficient * (e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
                for (double &v : e)
                    v *= coefficient;  // the current density
            }
            for (size_t j = 0; j < 3; ++j)
                field[at][j] += volume * e[j];
            weight[at] += volume;
            if (const double size = std::hypot(e[0], e[1], e[2]); size > most.field) {
                most.field = size;
                most.at = pointOf(grid, p[a]);
            }
        }
    }
    // A current given: all of it as many times the trial's as the current is.
    double scale = 1, ground = 0;
    for (const Electrode &e : made.electrodes)
        if (e.amps) {
            double trial = 0;
            for (vtkIdType p : e.nodes)
                trial += balance[size_t(p)];
            if (!(trial > 0) || !std::isfinite(trial)) {
                *error = QString("no current runs from \"%1\" at 1 V").arg(e.group);
                return {};
            }
            scale = *e.amps / trial;
            ground = e.volts - 1;
        }
    if (answers) {
        *answers = {};
        answers->energy = energy * scale * scale;
        answers->scale = scale;
        std::set<double> volts;
        for (const Electrode &e : made.electrodes) {
            double q = 0;
            for (vtkIdType p : e.nodes)
                q += balance[size_t(p)];
            answers->charges.push_back(q * scale);
            answers->volts.push_back(e.amps ? ground + scale : e.volts);
            volts.insert(answers->volts.back());
        }
        if (volts.size() == 2) {
            const double squared = std::pow(*volts.rbegin() - *volts.begin(), 2);
            (made.conducts ? answers->resistance : answers->capacitance) = made.conducts ? squared / answers->energy : 2 * energy / squared;
        }
        for (auto &[name, l] : largest) {
            l.field *= std::abs(scale);
            answers->largest.push_back(l);
        }
    }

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
    auto perLength = [&](size_t p, int d) { return field[p][size_t(d)] / weight[p] * (made.conducts ? scale * toMeters * toMeters : toMeters); };
    array("potential", 1, [&](size_t p, int) { return ground + scale * (potential[p] - ground); });
    if (made.conducts) {
        array("current density", 3, perLength);
        const double perVolume = scale * scale * (toMeters == 1 ? 1 : 1e-6);  // W/m3 in mW/mm3
        array("heat made", 1, [&](size_t p, int) { return heat[p] / weight[p] * perVolume; });
        out.points.push_back({1, filled.Get(), {}});
        return out;
    }
    array("electric field", 3, perLength);
    array("field strength", 1, [&](size_t p, int) { return std::hypot(perLength(p, 0), perLength(p, 1), perLength(p, 2)); });
    out.points.push_back({1, filled.Get(), {}});
    return out;
}

} // namespace gf::opencfs
