#include "core/StudyEdit.h"

#include "core/MaterialCard.h"
#include "core/MaterialChoice.h"
#include "core/PlasticCurve.h"
#include "core/FileWrite.h"
#include "core/TestCurve.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

namespace gf::core {

namespace {

const QString kCelsius = QString::fromUtf8("\u00b0C");

// The study's groups of faces, by name, sorted: what wall layers may go on.
QStringList faceGroupNames(const Setup &setup)
{
    QStringList names;
    for (const Group &g : setup.groups)
        if (!g.faces.empty())
            names << g.name;
    names.sort();
    return names;
}

} // namespace

namespace {

struct Units3 {
    QString length, force, stress, acceleration;
};
Units3 unitsOf(Units u)
{
    if (u == Units::MetreNewtonSecond)
        return {"m", "N", "Pa", "m/s2"};
    return {"mm", "N", "MPa", "mm/s2"};
}

std::optional<double> number(const QJsonValue &v)
{
    return v.isDouble() ? std::optional<double>(v.toDouble()) : std::nullopt;
}

// The pieces of a key: "load:0:1" -> {"load", "0", "1"}.
QStringList partsOf(const QString &key) { return key.split(':'); }

// After its numbers are edited, a load keeps the direction it says it was
// given in only while that still holds: along the same axis or line,
// turned round if the numbers were; otherwise it is given by components.
void keepDirection(QJsonObject &load, const QJsonObject &was, const QJsonObject &now)
{
    std::optional<Direction> d = parseDirection(load.value("direction").toString());
    if (!d)
        return;
    auto part = [](const QJsonObject &o, int i) { return o[QString(QChar('x' + i))].toDouble(); };
    bool holds = true;
    if (d->from == Direction::From::Axis) {
        const QString along(QChar('x' + d->axis));
        for (int i = 0; i < 3; ++i)
            holds = holds && (i == d->axis || part(now, i) == 0);
        holds = holds && now.contains(along);
        if (holds && part(now, d->axis) != 0)
            d->reversed = part(now, d->axis) < 0;
    } else {
        double cross = 0, dot = 0, a = 0, b = 0;
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3, k = (i + 2) % 3;
            const double c = part(was, j) * part(now, k) - part(was, k) * part(now, j);
            cross += c * c;
            dot += part(was, i) * part(now, i);
            a += part(was, i) * part(was, i);
            b += part(now, i) * part(now, i);
        }
        holds = b > 0 && std::sqrt(cross) <= 1e-9 * std::sqrt(a * b);
        if (holds && dot < 0)
            d->reversed = !d->reversed;
    }
    if (holds)
        load["direction"] = directionText(*d);
    else
        load.remove("direction");
}

} // namespace

std::vector<EditableField> editableFields(const Study &study, const QString &key)
{
    const QStringList p = partsOf(key);
    const Units3 u = unitsOf(study.setup.units);
    std::vector<EditableField> out;
    auto xyz = [&](const Movement &m, const QString &unit, const QString &blank) {
        for (const auto &[name, v] : {std::pair{"x", m.x}, std::pair{"y", m.y}, std::pair{"z", m.z}})
            out.push_back({name, name, unit, v, blank});
    };
    if (p.value(0) == "mesh") {
        const StudyStep *s = study.step(p.value(1));
        if (s && s->kind == "mesh" && (s->by == "gridforge" || s->by == "gmsh")) {
            // Who meshes: GridForge's own mesher, or the Gmsh toolkit.
            out.push_back({"mesher", "Mesher", {}, s->by == "gmsh" ? 1.0 : 0.0, {}, {"GridForge (Netgen)", "Gmsh"}});
            out.push_back({"maxSize", "Largest element", u.length, number(s->parameters["maxSize"]), {}});
            out.push_back({"order", "Order (1 or 2)", {}, number(s->parameters["order"]), "1"});
            std::optional<double> elements;
            if (s->parameters.contains("elements"))
                elements = s->parameters.value("elements").toString() == "hexahedra" ? 1.0 : 0.0;
            out.push_back({"elements", "Elements", {}, elements, "tetrahedra", {"tetrahedra", "hexahedra"}});
            out.push_back({"throughWall", "Elements through a wall", {}, number(s->parameters["throughWall"]), "2"});
            // Touching solids joined (one face between them), or kept apart
            // (a face each, for contact); automatic: apart with contact.
            std::optional<double> apart;
            if (s->parameters.contains("apart"))
                apart = s->parameters.value("apart").toBool() ? 1.0 : 0.0;
            out.push_back({"apart", "Solids that touch", {}, apart,
                           study.setup.contacts.empty() ? "automatic: joined" : "automatic: kept apart, for contact",
                           {"joined", "kept apart"}});
            // Wall layers (study spec 2.1): on a group of faces, chosen.
            const QStringList groups = faceGroupNames(study.setup);
            const QJsonObject layers = s->parameters["layers"].toObject();
            const QStringList on = [&] {
                QStringList names;
                for (const QJsonValue &v : layers["on"].toArray())
                    names << v.toString();
                return names;
            }();
            QStringList choices = QStringList{"none"} + groups;
            std::optional<double> onValue;
            if (on.size() == 1 && groups.contains(on[0]))
                onValue = groups.indexOf(on[0]) + 1.0;
            else if (!on.isEmpty()) {
                choices << on.join(", ");  // several, as the file names them: kept as one choice
                onValue = choices.size() - 1.0;
            }
            out.push_back({"layersOn", "Wall layers on", {}, onValue, "none", choices});
            out.push_back({"layerCount", "Wall layers", {}, number(layers["count"]), "3"});
            out.push_back({"firstLayer", "First layer", u.length, number(layers["firstThickness"]),
                           layers.isEmpty() ? QString() : QString("needed")});
            out.push_back({"layerGrowth", "Layer growth", {}, number(layers["growth"]), "1.2"});
            // A finite-volume case beside the mesh (study spec, "finiteVolume").
            std::optional<double> fv;
            if (const QString kind = s->parameters["finiteVolume"].toString(); kind == "dual")
                fv = 1.0;
            else if (kind == "cells")
                fv = 2.0;
            out.push_back({"finiteVolume", "Finite-volume case", {}, fv, "none", {"none", "polyhedral dual", "own cells"}});
            // The fluid around the part (study spec 2.1, "around"): the box's
            // corners, six numbers together, or none for the part itself.
            const QJsonArray around = s->parameters["around"].toArray();
            const char *corners[6] = {"x0", "y0", "z0", "x1", "y1", "z1"};
            const char *labels[6] = {"Fluid around, from x", "from y", "from z", "to x", "to y", "to z"};
            for (int k = 0; k < 6; ++k)
                out.push_back({QString("around:") + corners[k], labels[k], u.length,
                               around.size() == 6 ? std::optional<double>(around[k].toDouble()) : std::nullopt,
                               k == 0 ? "none: the part itself" : ""});
        }
    } else if (p.value(0) == "load" && p.size() == 3) {
        const int i = p[1].toInt(), k = p[2].toInt();
        if (i >= 0 && i < int(study.setup.steps.size()) && k >= 0 && k < int(study.setup.steps[i].loads.size())) {
            const Load &l = study.setup.steps[i].loads[k];
            const QString power = study.setup.units == Units::MillimetreNewtonSecond ? "mW" : "W";
            switch (l.kind) {
            case Load::Kind::Displacement:
                xyz(l.displacement, u.length, "free");
                break;
            case Load::Kind::Force:
                xyz(l.vector, u.force, "none");
                if (l.at)
                    for (int d = 0; d < 3; ++d)
                        out.push_back({QString("at:%1").arg(QChar('x' + d)), QString("Through %1").arg(QChar('x' + d)), u.length, (*l.at)[size_t(d)], {}});
                break;
            case Load::Kind::Unbalance:
                xyz(l.vector, "g mm", "none");
                break;
            case Load::Kind::Moment:
                xyz(l.vector, u.force + " " + u.length, "none");
                break;
            case Load::Kind::Gravity:
                xyz(l.vector, u.acceleration, "none");
                break;
            case Load::Kind::Spin:
                out.push_back({"rpm", "Turns a minute", "rpm", l.rpm, {}});
                break;
            case Load::Kind::Pressure:
                out.push_back({"pressure", "Pressure (positive inward)", u.stress, l.pressure, {}});
                break;
            case Load::Kind::Bolt:
                out.push_back({"force", "Each bolt tightened to", u.force, l.force, {}});
                break;
            // Temperatures in degrees Celsius for people; the file holds kelvin.
            // What a table gives over time is the load form's, not one number.
            case Load::Kind::Temperature:
                if (l.temperatures.points.empty())
                    out.push_back({"temperature", "Temperature", kCelsius, toCelsius(l.temperature), {}});
                break;
            case Load::Kind::HeatFlux:
                if (l.heats.points.empty())
                    out.push_back({"heat flux", "Heat flux (positive into the part)", power + "/" + u.length + "2", l.heat, {}});
                break;
            case Load::Kind::Film:
                if (l.heats.points.empty())
                    out.push_back({"coefficient", "Film coefficient", power + "/(" + u.length + "2 K)", l.heat, {}});
                if (l.temperatures.points.empty())
                    out.push_back({"temperature", "Temperature around it", kCelsius, toCelsius(l.temperature), {}});
                break;
            case Load::Kind::Radiation:
                out.push_back({"emissivity", "Emissivity (0 to 1)", {}, l.heat, {}});
                if (l.temperatures.points.empty() && !l.closed)
                    out.push_back({"temperature", "Temperature around it", kCelsius, toCelsius(l.temperature), {}});
                break;
            case Load::Kind::HeatSource:
                if (!l.heats.points.empty())
                    break;
                if (l.total)
                    out.push_back({"power", "Heat made inside, in all", power, l.heat, {}});
                else
                    out.push_back({"heat source", "Heat made inside", power + "/" + u.length + "3", l.heat, {}});
                break;
            }
        }
    } else if ((p.value(0) == "inlet" || p.value(0) == "outlet") && p.size() == 3) {
        // A flow's (the window has a form for them; a parameter study and a
        // script vary these).
        const int i = p[1].toInt(), k = p[2].toInt();
        if (i < 0 || i >= int(study.setup.steps.size()) || k < 0)
            return out;
        const AnalysisStep &st = study.setup.steps[i];
        if (p[0] == "outlet") {
            if (k < int(st.outlets.size()))
                out.push_back({"pressure", "Pressure", u.stress, st.outlets[k].pressure, {}});
        } else if (k < int(st.inlets.size())) {
            const Inlet &in = st.inlets[k];
            if (in.totalPressure)
                out.push_back({"total pressure", "Total pressure", u.stress, *in.totalPressure, {}});
            else
                out.push_back({"speed", "Speed", u.length + "/s", in.speed, {}});
            if (!st.turbulence.isEmpty()) {
                out.push_back({"turbulence intensity", "Turbulence intensity (0.05: 5 %)", {}, in.turbulenceIntensity, {}});
                out.push_back({"viscosity ratio", "Eddy viscosity over the fluid's", {}, in.viscosityRatio, {}});
            }
        }
    } else if (p.value(0) == "potential" && p.size() == 3) {
        const int i = p[1].toInt(), k = p[2].toInt();
        if (i >= 0 && i < int(study.setup.steps.size()) && k >= 0 && k < int(study.setup.steps[i].potentials.size()))
            if (const Potential &at = study.setup.steps[i].potentials[k]; at.unconnected)
                return out;
            else if (at.amps)
                out.push_back({"current", "Current into the part", "A", *at.amps, {}});
            else
                out.push_back({"potential", "Potential", "V", at.volts, {}});
    } else if (p.value(0) == "support" && p.size() == 2) {
        const int i = p[1].toInt();
        if (i >= 0 && i < int(study.setup.supports.size())) {
            const Support &s = study.setup.supports[i];
            if (s.elastic) {
                out.push_back({"stiffness", "Stiffness", u.stress + "/" + u.length, *s.elastic, {}});
                if (!s.pushesOnly)
                    out.push_back({"stiffness along", "Along the faces", u.stress + "/" + u.length,
                                   s.elasticAlong > 0 ? std::optional<double>(s.elasticAlong) : std::nullopt, "slides freely"});
            } else if (!s.fixed && !s.symmetry)
                xyz(s.displacement, u.length, "free");
        }
    } else if (p.value(0) == "step" && p.size() == 2) {
        const int i = p[1].toInt();
        if (i >= 0 && i < int(study.setup.steps.size())) {
            const AnalysisStep &st = study.setup.steps[i];
            if (isElectric(st))
                return out;  // its potentials are all there is
            if (st.kind == kPiezo)
                return out;
            if (st.kind == kAcousticResonance || st.kind == kPiezoResonance) {
                out.push_back({"modes", "Resonances, the lowest", {}, double(st.modes), {}});
                return out;
            }
            if (isHeat(st)) {
                out.push_back({"start temperature", "Temperature before", kCelsius, toCelsius(st.startTemperature), {}});
                out.push_back({"over time", "Temperatures", {}, st.overTime ? 1.0 : 0.0, {}, {"steady", "over time"}});
                if (st.overTime) {
                    const QJsonObject given =
                        study.setupJson["steps"].toArray().at(i).toObject()["over time"].toObject();
                    out.push_back({"duration", "Duration", "s", st.overTime->duration, {}});
                    out.push_back({"starts from", "Starts from", {}, st.overTime->fromSteady ? 1.0 : 0.0, {},
                                   {"the temperature before", "a steady state"}});
                    out.push_back({"time step", "Longest time step", "s", st.overTime->timeStep, {}});
                    out.push_back({"keep every", "Keep every", "s",
                                   given.contains("keep every") ? std::optional<double>(st.overTime->keepEvery) : std::nullopt,
                                   QString::number(st.overTime->keepEvery, 'g', 6)});
                }
                return out;
            }
            if (st.kind == "flow") {
                out.push_back({"over time", "Flow", {}, st.overTime ? 1.0 : 0.0, {}, {"steady", "over time"}});
                if (st.overTime) {
                    const QJsonObject given =
                        study.setupJson["steps"].toArray().at(i).toObject()["over time"].toObject();
                    out.push_back({"duration", "Duration", "s", st.overTime->duration, {}});
                    out.push_back({"starts from", "Starts from", {}, st.overTime->fromSteady ? 1.0 : 0.0, {}, {"rest", "a steady flow"}});
                    out.push_back({"time step", "Longest time step", "s", st.overTime->timeStep, {}});
                    out.push_back({"largest Courant number", "Largest Courant no.", {}, st.overTime->largestCourant,
                                   "no limit"});
                    out.push_back({"keep every", "Keep every", "s",
                                   given.contains("keep every") ? std::optional<double>(st.overTime->keepEvery) : std::nullopt,
                                   QString::number(st.overTime->keepEvery, 'g', 6)});
                }
                out.push_back({"turbulence", "Turbulence", {}, st.turbulence.isEmpty() ? 0.0 : 1.0, {},
                               {"laminar", kOmegaSst}});
                if (st.overTime)
                    return out;
                out.push_back({"iterations", "Iterations at most", {}, double(st.iterations), "2000"});
                return out;
            }
            if (st.response) {
                const QJsonObject given = study.setupJson["steps"].toArray().at(i).toObject();
                out.push_back({"from", "From", "Hz", st.response->from, {}});
                out.push_back({"to", "To", "Hz", st.response->to, {}});
                out.push_back({"damping", "Damping, of critical", {}, st.dampingLaw ? std::nullopt : std::optional<double>(st.response->damping), st.dampingLaw ? "by mass, stiffness" : ""});
                out.push_back({"modes", "Modes", {}, given.contains("modes") ? std::optional<double>(st.modes) : std::nullopt, "20"});
                out.push_back({"points", "Points, mode to mode", {},
                               given.contains("points") ? std::optional<double>(st.response->points) : std::nullopt, "10"});
                return out;
            }
            if (st.kind == kImpact) {
                const QJsonObject given = study.setupJson["steps"].toArray().at(i).toObject();
                out.push_back({"duration", "Duration", "s", st.overTime->duration, {}});
                out.push_back({"keep every", "Keep every", "s",
                               given["over time"].toObject().contains("keep every") ? std::optional<double>(st.overTime->keepEvery) : std::nullopt,
                               QString::number(st.overTime->keepEvery, 'g', 6)});
                return out;
            }
            if (st.kind == kResponseOverTime) {
                const QJsonObject given = study.setupJson["steps"].toArray().at(i).toObject();
                out.push_back({"duration", "Duration", "s", st.overTime->duration, {}});
                out.push_back({"time step", "Longest time step", "s", st.overTime->timeStep, {}});
                out.push_back({"keep every", "Keep every", "s",
                               given["over time"].toObject().contains("keep every") ? std::optional<double>(st.overTime->keepEvery) : std::nullopt,
                               QString::number(st.overTime->keepEvery, 'g', 6)});
                out.push_back({"damping", "Damping, of critical", {}, st.dampingLaw ? std::nullopt : st.damping, st.dampingLaw ? "by mass, stiffness" : ""});
                out.push_back({"modes", "Modes", {}, given.contains("modes") ? std::optional<double>(st.modes) : std::nullopt, "20"});
                return out;
            }
            if (st.kind == "frequency") {
                out.push_back({"modes", "Modes, the lowest", {}, double(st.modes), {}});
                out.push_back({"from", "Keep those from", "Hz", st.lowestFrequency, "the lowest"});
                out.push_back({"to", "Keep those up to", "Hz", st.highestFrequency, "the highest found"});
                if (i > 0)
                    out.push_back({"preload", "Preload: the loads before it", {}, st.preload ? 1.0 : 0.0, {}, {"no", "yes"}});
                return out;
            }
            if (st.kind == "buckle") {
                // How many buckling factors, and whether the loads before it
                // are its preload; nothing else is a buckling step's.
                out.push_back({"modes", "Modes", {}, double(st.modes), {}});
                out.push_back({"preload", "Preload: the loads before it", {}, st.preload ? 1.0 : 0.0, {}, {"no", "yes"}});
                return out;
            }
            const QString own = "the solver's own";
            out.push_back({"initial", "First increment", "s", st.increments.initial, own});
            out.push_back({"period", "Step time", "s", st.increments.period, "1"});
            out.push_back({"min", "Smallest increment", "s", st.increments.min, own});
            out.push_back({"max", "Largest increment", "s", st.increments.max, own});
            out.push_back({"replace", "Replaces what came before", {}, st.replace ? 1.0 : 0.0, {}, {"no", "yes"}});
            // Automatic: on when a material in use is plastic or a hyperfoam,
            // as the deck writes it.
            QString automatic = "automatic: off";
            for (const Material &m : study.setup.materials) {
                bool used = false;
                for (const auto &[group, material] : study.setup.assign)
                    used = used || material == m.name;
                if (used && (!m.plastic.isEmpty() || !m.hyperfoam.empty() || m.strike)) {
                    automatic = QString("automatic: on, %1 is %2")
                                    .arg(m.name, m.hyperfoam.empty() ? QString("plastic") : QString("a hyperfoam"));
                    break;
                }
            }
            std::optional<double> large;
            if (st.nonlinearGeometry)
                large = *st.nonlinearGeometry ? 1.0 : 0.0;
            out.push_back({"nonlinear geometry", "Large displacements", {}, large, automatic, {"off", "on"}});
        }
    } else if (p.value(0) == "contact" && p.size() == 2) {
        const int i = p[1].toInt();
        if (i >= 0 && i < int(study.setup.contacts.size())) {
            const Contact &c = study.setup.contacts[i];
            const QString perLength = u.stress + "/" + u.length;
            const EditableField conducts{"conductance", "Conductance", conductanceUnit(study.setup.units), c.conductance,
                                         "none: a heat step needs it"};
            if (c.mortar) {
                // Mortar: hard without a stiffness; nothing else of a pair's.
                out.push_back({"stiffness", "Stiffness", perLength,
                               c.stiffness > 0 ? std::optional<double>(c.stiffness) : std::nullopt, "hard"});
                out.push_back(conducts);
                return out;
            }
            if (c.tied && study.setup.steps.front().kind == kImpact) {
                out.push_back({"tied", "Tied", {}, 1.0, {}, {"no", "yes"}});  // joined node by node: nothing else counts
                return out;
            }
            out.push_back({"stiffness", "Stiffness", perLength, c.stiffness > 0 ? std::optional<double>(c.stiffness) : std::nullopt,
                           c.stiffness > 0 ? QString() : study.setup.steps.front().kind == kImpact ? QString("as the parts are") : QString("none: a heat step needs none")});
            out.push_back({"friction", "Friction coefficient", {}, c.friction, "frictionless"});
            out.push_back({"stick slope", "Stick slope", perLength, c.stickSlope, "ccx's own"});
            out.push_back({"tied", "Tied", {}, c.tied ? 1.0 : 0.0, {}, {"no", "yes"}});
            out.push_back(conducts);
        }
    } else if (p.value(0) == "material") {
        if (const Material *m = study.setup.material(key.section(':', 1))) {
            // Where a value is not typed: the card's, as the study's units
            // give it ("199900 MPa in tensense-ro.FCMat"), or that it has none.
            MaterialCard read;
            if (!m->card.isEmpty())
                read = readMaterialCard(QDir(study.folder).filePath(m->card), study.setup.units);
            auto hintFor = [&](const QString &name, const QString &unit) {
                if (m->card.isEmpty())
                    return QString("none given");
                const QString file = QFileInfo(m->card).fileName();
                if (!read.ok())
                    return QString("from its card");
                const auto it = read.values.find(name);
                if (it == read.values.end())
                    return "not in " + file;
                return QString("%1%2 in %3")
                    .arg(QString::number(it->second.value, 'g', 6), unit.isEmpty() ? QString() : " " + unit, file);
            };
            if (!m->ceramic.isEmpty())
                return out;  // all its numbers are the table's
            // A foam's stiffness is its terms (study spec 4.3): mu1, alpha1,
            // nu1, ... in place of Young's modulus and Poisson's ratio.
            for (size_t i = 0; i < m->hyperfoam.size(); ++i) {
                const FoamTerm &t = m->hyperfoam[i];
                const QString n = QString::number(i + 1);
                out.push_back({"mu" + n, "mu, term " + n, u.stress, t.mu, {}});
                out.push_back({"alpha" + n, "alpha, term " + n, {}, t.alpha, {}});
                out.push_back({"nu" + n, "nu, term " + n, {}, t.nu, {}});
            }
            const bool foam = !m->hyperfoam.empty();
            // By direction where the study's values are, or the card's and the study says no other.
            const bool ways = byDirection(*m, study.folder, study.setup.units);
            for (const QString &name : ways ? valuesByDirection() : QStringList()) {
                const auto it = m->values.find(name);
                const QString unit = valueUnit(name, study.setup.units);
                out.push_back({name, valueLabel(name), unit, it == m->values.end() ? std::nullopt : std::optional<double>(it->second), hintFor(name, unit)});
                if (const auto c = read.values.find(name); read.ok() && c != read.values.end())
                    out.back().inherited = c->second.value;
            }
            for (const auto &[name, label, unit] :
                 {std::tuple{"YoungsModulus", "Young's modulus", u.stress}, std::tuple{"PoissonRatio", "Poisson's ratio", QString()},
                  std::tuple{"Density", "Density", u.length == "mm" ? QString("t/mm3") : QString("kg/m3")},
                  std::tuple{"KinematicViscosity", "Kinematic viscosity", u.length + "2/s"},
                  std::tuple{"ThermalConductivity", "Thermal conductivity", QString("W/(m K)")},
                  std::tuple{"ThermalExpansionCoefficient", "Thermal expansion", QString("1/K")},
                  std::tuple{"SpecificHeat", "Specific heat", valueUnit("SpecificHeat", study.setup.units)},
                  std::tuple{"RelativePermittivity", "Relative permittivity", QString()},
                  std::tuple{"ElectricalConductivity", "Electrical conductivity", QString("S/m")},
                  std::tuple{"SpeedOfSound", "Speed of sound", QString("m/s")},
                  std::tuple{"RelativePermeability", "Relative permeability", QString()}}) {
                if (foam && QString(name) != "Density")
                    continue;
                if (ways && (QString(name) == "YoungsModulus" || QString(name) == "PoissonRatio"))
                    continue;
                // Heat's values, a fluid's and an electric field's, where the study is one, or
                // has them.
                if ((QString(name).startsWith("Thermal") || QString(name) == "KinematicViscosity"
                     || QString(name) == "SpecificHeat" || QString(name) == "RelativePermittivity" || QString(name) == "ElectricalConductivity" || QString(name) == "SpeedOfSound" || QString(name) == "RelativePermeability")
                    && !m->values.count(name)
                    // Asked of the conductor alone in a magnetic field, so offered to each.
                    && !(isMagnetic(study.setup) && QString(name) == "ElectricalConductivity")
                    && !neededValues(study.setup).contains(name))
                    continue;
                if (m->byTemperature.count(name))
                    continue;  // a table's own form has it (setValueByTemperature)
                const auto it = m->values.find(name);
                out.push_back({name, label, unit, it == m->values.end() ? std::nullopt : std::optional<double>(it->second),
                               hintFor(name, unit)});
                if (const auto c = read.values.find(name); read.ok() && c != read.values.end())
                    out.back().inherited = c->second.value;
            }
            // How it yields when struck fast, where the study is an impact.
            const bool impact = !study.setup.steps.empty() && study.setup.steps.front().kind == kImpact;
            if (const auto &law = m->strike; law || (impact && !foam && m->plastic.isEmpty())) {
                const QString none = law ? QString("needed") : QString("none: it springs back");
                auto put = [&](const char *name, const char *label, const QString &unit, double StrikeLaw::*of) {
                    out.push_back({name, label, unit, law ? std::optional<double>(*law.*of) : std::nullopt, none});
                };
                put("jc A", "Johnson-Cook A", u.stress, &StrikeLaw::a);
                put("jc B", "Johnson-Cook B", u.stress, &StrikeLaw::b);
                put("jc n", "Johnson-Cook n", {}, &StrikeLaw::n);
                put("jc C", "Johnson-Cook C", {}, &StrikeLaw::c);
                put("jc reference rate", "Its reference rate", "1/s", &StrikeLaw::rate);
                out.back().hint = "1";
            }
            // Where it tears, for one that yields in an impact.
            if (const auto &law = m->tears; law || (impact && (m->strike || !m->plastic.isEmpty()))) {
                const QString none = law ? QString("needed") : QString("none: it never tears");
                auto put = [&](const char *name, const char *label, const QString &unit, double TearLaw::*of, const QString &hint) {
                    out.push_back({name, label, unit, law ? std::optional<double>(*law.*of) : std::nullopt, hint});
                };
                put("tear D1", "Tearing D1", {}, &TearLaw::d1, none);
                put("tear D2", "Tearing D2", {}, &TearLaw::d2, none);
                put("tear D3", "Tearing D3", {}, &TearLaw::d3, "0; most metals below");
                put("tear D4", "Tearing D4", {}, &TearLaw::d4, "0");
                put("tear reference rate", "Its reference rate", "1/s", &TearLaw::rate, m->strike ? QString::number(m->strike->rate) : QString("1"));
            }
        }
    }
    return out;
}

QJsonObject withEdit(const QJsonObject &study, const QString &key, const Edit &edit, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QJsonObject();
    };
    const QStringList p = partsOf(key);
    // Which names this key takes, and where in study.json they live.
    QJsonObject root = study;
    auto apply = [&](QJsonObject target, const QStringList &names, const Edit *part = nullptr) -> std::optional<QJsonObject> {
        for (const auto &[name, value] : part ? *part : edit) {
            if (!names.contains(name)) {
                fail(QString("%1 has no %2 to edit").arg(key, name));
                return std::nullopt;
            }
            if (value)
                target[name] = *value;
            else
                target.remove(name);
        }
        return target;
    };

    if (p.value(0) == "mesh") {
        QJsonArray steps = root.value("steps").toArray();
        for (int i = 0; i < steps.size(); ++i) {
            QJsonObject s = steps[i].toObject();
            if (s.value("id").toString() != p.value(1) || s.value("kind").toString() != "mesh")
                continue;
            QJsonObject given = s.value("parameters").toObject();
            Edit rest = edit;
            if (const auto m = rest.find("mesher"); m != rest.end()) {
                if (m->second && *m->second != 0 && *m->second != 1)
                    return fail("the mesher is 0 (GridForge) or 1 (Gmsh)");
                if (m->second && *m->second == 1)
                    s["by"] = QJsonObject{{"toolkit", "gmsh"}};
                else
                    s["by"] = "gridforge";
                rest.erase(m);
            }
            if (const auto e = rest.find("elements"); e != rest.end()) {
                if (e->second && *e->second != 0 && *e->second != 1)
                    return fail("the elements are 0 (tetrahedra) or 1 (hexahedra)");
                if (e->second && *e->second == 1)
                    given["elements"] = "hexahedra";
                else
                    given.remove("elements");
                rest.erase(e);
            }
            if (given.value("elements").toString() == "hexahedra" && s.value("by").toString() == "gridforge")
                return fail("GridForge's mesher makes tetrahedra; hexahedra are Gmsh's");
            if (const auto a = rest.find("apart"); a != rest.end()) {
                if (a->second && *a->second != 0 && *a->second != 1)
                    return fail("apart is one of 0 (joined), 1 (kept apart), or none (automatic)");
                if (a->second)
                    given["apart"] = *a->second == 1;
                else
                    given.remove("apart");
                rest.erase(a);
            }
            // Wall layers: the walls first, then their values.
            {
                QJsonObject layers = given.value("layers").toObject();
                const QStringList groups = faceGroupNames(readSetup(root.value("setup").toObject(), nullptr));
                bool touched = false;
                if (const auto w = rest.find("layersOn"); w != rest.end()) {
                    const double k = w->second.value_or(0);
                    const int several = layers.value("on").toArray().size() > 1 ? 1 : 0;
                    if (k != std::floor(k) || k < 0 || k > groups.size() + several)
                        return fail(QString("the walls are 0 (none) or one of the %1 groups of faces").arg(groups.size()));
                    if (k == 0)
                        layers = {};
                    else if (k <= groups.size())
                        layers["on"] = QJsonArray{groups[int(k) - 1]};
                    rest.erase(w);
                    touched = true;
                }
                for (const auto &[name, key] : {std::pair{"layerCount", "count"}, std::pair{"firstLayer", "firstThickness"},
                                                std::pair{"layerGrowth", "growth"}}) {
                    const auto f = rest.find(name);
                    if (f == rest.end())
                        continue;
                    if (layers.isEmpty() && f->second)
                        return fail("choose the walls first (Wall layers on)");
                    if (f->second) {
                        const double v = *f->second;
                        if (QString(name) == "layerCount" && (v < 1 || v != std::floor(v)))
                            return fail("the wall layers are a whole number, 1 or more");
                        if (QString(name) == "firstLayer" && !(v > 0))
                            return fail("the first layer's thickness must be above 0");
                        if (QString(name) == "layerGrowth" && !(v > 0))
                            return fail("the layers' growth must be above 0");
                        layers[key] = QString(name) == "layerCount" ? QJsonValue(int(v)) : QJsonValue(v);
                    } else {
                        layers.remove(key);
                    }
                    rest.erase(f);
                    touched = true;
                }
                if (touched) {
                    if (layers.isEmpty())
                        given.remove("layers");
                    else if (!(layers.value("firstThickness").toDouble() > 0))
                        return fail("wall layers need the first layer's thickness");
                    else
                        given["layers"] = layers;
                }
            }
            // The fluid's box: its corners, each changed or cleared; all six
            // or none.
            {
                const QJsonArray was = given.value("around").toArray();
                std::vector<std::optional<double>> at(6);
                if (was.size() == 6)
                    for (int k = 0; k < 6; ++k)
                        at[size_t(k)] = was[k].toDouble();
                const char *corners[6] = {"x0", "y0", "z0", "x1", "y1", "z1"};
                bool touched = false;
                for (int k = 0; k < 6; ++k)
                    if (const auto c = rest.find(QString("around:") + corners[k]); c != rest.end()) {
                        at[size_t(k)] = c->second;
                        rest.erase(c);
                        touched = true;
                    }
                if (touched) {
                    const auto n = std::count_if(at.begin(), at.end(), [](const auto &v) { return bool(v); });
                    if (n == 0) {
                        given.remove("around");
                    } else if (n < 6) {
                        return fail("the fluid's box: all six numbers, or none for the part itself");
                    } else {
                        std::vector<double> box;
                        QJsonArray written;
                        for (const auto &v : at)
                            box.push_back(*v), written.append(*v);
                        if (const QString why = regionProblem("box", box, 1); !why.isEmpty())
                            return fail("the fluid's box: " + why);
                        given["around"] = written;
                    }
                }
            }
            if (given.contains("around")) {
                if (given.value("apart").toBool())
                    return fail("the fluid around the part takes its solids joined, not kept apart");
                if (s.value("by").toString() != "gridforge")
                    return fail("the fluid around the part is GridForge's mesher's; Gmsh does not make it");
            }
            if (given.contains("inside")) {
                if (given.contains("around"))
                    return fail("the fluid is inside the part or around it, not both");
                if (given.value("apart").toBool())
                    return fail("the fluid inside the part takes its solids joined, not kept apart");
                if (s.value("by").toString() != "gridforge")
                    return fail("the fluid inside the part is GridForge's mesher's; Gmsh does not make it");
            }
            if (const auto f = rest.find("finiteVolume"); f != rest.end()) {
                const double k = f->second.value_or(0);
                if (k != 0 && k != 1 && k != 2)
                    return fail("the finite-volume case is 0 (none), 1 (the polyhedral dual) or 2 (the mesh's own cells)");
                if (k == 0)
                    given.remove("finiteVolume");
                else
                    given["finiteVolume"] = k == 1 ? "dual" : "cells";
                rest.erase(f);
            }
            std::optional<QJsonObject> params = given;
            for (const auto &[name, value] : rest) {
                if (name != "maxSize" && name != "order" && name != "throughWall")
                    return fail(QString("%1 has no %2 to edit").arg(key, name));
                if (value)
                    (*params)[name] = *value;
                else
                    params->remove(name);
            }
            if (!(params->value("maxSize").toDouble() > 0))
                return fail("the largest element must be above 0");
            const double order = params->value("order").toDouble(1);
            if (order != 1 && order != 2)
                return fail("the order is 1 or 2");
            if (params->contains("layers") && order != 1)
                return fail("wall layers go on straight-edged tetrahedra: set the order to 1 first");
            if (params->contains("finiteVolume") && order != 1)
                return fail("a finite-volume case is of straight-edged cells: set the order to 1 first");
            if (params->contains("throughWall")) {
                const double n = params->value("throughWall").toDouble(-1);
                if (n < 0 || n != std::floor(n))
                    return fail("the elements through a wall are a whole number, 0 or more (0: none added)");
            }
            s["parameters"] = *params;
            steps[i] = s;
            root["steps"] = steps;
            return root;
        }
        return fail("nothing to edit at " + key);
    }

    QJsonObject setup = root.value("setup").toObject();
    if (p.value(0) == "step" && p.size() == 2) {
        QJsonArray steps = setup.value("steps").toArray();
        const int i = p[1].toInt();
        if (i < 0 || i >= steps.size())
            return fail("nothing to edit at " + key);
        QJsonObject step = steps[i].toObject();
        QJsonObject increments = step.value("increments").toObject();
        const QString kind = step.value("kind").toString();
        const bool buckle = kind == "buckle", frequency = kind == "frequency";
        const bool heat = kind == "heat" || kind == "thermal stress";
        for (const auto &[name, value] : edit) {
            if (kind == "flow") {
                static const QStringList inTime{"duration", "time step", "largest Courant number", "keep every"};
                if (name == "starts from") {
                    if (!step.contains("over time"))
                        return fail(QString("%1 is steady; it has no %2 to edit").arg(key, name));
                    if (!value || (*value != 0 && *value != 1))
                        return fail("starts from is one of 0 (rest), 1 (the steady flow of its first moment)");
                    QJsonObject t = step["over time"].toObject();
                    if (*value == 1)
                        t["starts from"] = "steady flow";
                    else
                        t.remove("starts from");
                    step["over time"] = t;
                } else if (name == "over time") {
                    if (!value || (*value != 0 && *value != 1))
                        return fail("over time is one of 0 (steady), 1 (over time)");
                    if (*value == 1 && !step.contains("over time")) {
                        step["over time"] = QJsonObject{{"duration", 1}, {"time step", 0.01}};
                        step.remove("iterations");
                    } else if (*value == 0) {
                        step.remove("over time");
                        // A steady inlet's value is all of it, always.
                        QJsonArray inlets = step["inlets"].toArray();
                        for (qsizetype k = 0; k < inlets.size(); ++k) {
                            QJsonObject inlet = inlets[k].toObject();
                            inlet.remove("over time");
                            inlet.remove("repeats");
                            inlets[k] = inlet;
                        }
                        if (!inlets.isEmpty())
                            step["inlets"] = inlets;
                    }
                    // The solve asks for the kind that is.
                    QJsonArray study = root.value("steps").toArray();
                    for (qsizetype k = 0; k < study.size(); ++k) {
                        QJsonObject s = study[k].toObject();
                        QJsonObject parameters = s["parameters"].toObject();
                        if (s["kind"] != "solve" || !parameters["kind"].toString().startsWith("fluid.incompressible."))
                            continue;
                        parameters["kind"] = *value == 1 ? kTransientFlow : kSteadyFlow;
                        s["parameters"] = parameters;
                        study[k] = s;
                    }
                    root["steps"] = study;
                } else if (inTime.contains(name)) {
                    if (!step.contains("over time"))
                        return fail(QString("%1 is steady; it has no %2 to edit").arg(key, name));
                    QJsonObject t = step["over time"].toObject();
                    if (value)
                        t[name] = *value;
                    else
                        t.remove(name);
                    step["over time"] = t;
                } else if (name == "turbulence") {
                    if (!value || (*value != 0 && *value != 1))
                        return fail("turbulence is one of 0 (laminar), 1 (k-omega SST)");
                    if (*value == 1) {
                        step["turbulence"] = kOmegaSst;
                        continue;
                    }
                    step.remove("turbulence");  // laminar is the default
                    QJsonArray inlets = step["inlets"].toArray();
                    for (qsizetype k = 0; k < inlets.size(); ++k) {
                        QJsonObject inlet = inlets[k].toObject();
                        inlet.remove("turbulence intensity");
                        inlet.remove("viscosity ratio");
                        inlets[k] = inlet;
                    }
                    if (!inlets.isEmpty())
                        step["inlets"] = inlets;
                } else if (name == "iterations") {
                    if (value)
                        step[name] = *value;
                    else
                        step.remove(name);
                } else {
                    return fail(QString("%1 has no %2 to edit").arg(key, name));
                }
                continue;
            }
            const bool timed = name == "duration" || name == "time step" || name == "keep every" || name == "starts from";
            if (kind == kResponseOverTime || kind == kImpact) {
                if (kind == kImpact ? name != "duration" && name != "keep every"
                                    : (!timed || name == "starts from") && name != "damping" && name != "modes")
                    return fail(QString("%1 has no %2 to edit").arg(key, name));
                QJsonObject t = step["over time"].toObject();
                QJsonObject &in = timed ? t : step;
                if (value)
                    in[name] = *value;
                else
                    in.remove(name);
                step["over time"] = t;
                continue;
            }
            if (heat != (name == "start temperature" || name == "over time" || timed))
                return fail(QString("%1 has no %2 to edit").arg(key, name));
            if (name == "over time") {
                if (!value || (*value != 0 && *value != 1))
                    return fail("over time is one of 0 (steady), 1 (over time)");
                if (*value == 0) {
                    step.remove("over time");
                    // Steady, a table is one value: the largest in size of it.
                    auto one = [](QJsonValue v) {
                        double most = 0;
                        for (const QJsonValue &pair : v.toArray())
                            most = std::abs(pair[1].toDouble()) > std::abs(most) ? pair[1].toDouble() : most;
                        return v.isArray() ? QJsonValue(most) : v;
                    };
                    QJsonArray loads = step.value("loads").toArray();
                    for (qsizetype k = 0; k < loads.size(); ++k) {
                        QJsonObject load = loads[k].toObject();
                        load.remove("repeats");
                        for (const QString &what : load.keys())
                            if (what == "temperature" || what == "heat flux" || what == "heat source" || what == "film" || what == "radiation") {
                                QJsonObject inner = load.value(what).toObject();
                                for (const QString &part : inner.keys())
                                    inner[part] = one(inner.value(part));
                                load[what] = load.value(what).isObject() ? QJsonValue(inner) : one(load.value(what));
                            }
                        loads[k] = load;
                    }
                    if (!loads.isEmpty())
                        step["loads"] = loads;
                } else if (!step.contains("over time"))
                    step["over time"] = QJsonObject{{"duration", 600}, {"time step", 5}};
                continue;
            }
            if (timed) {
                if (!step.contains("over time"))
                    return fail(QString("%1 is steady; it has no %2 to edit").arg(key, name));
                QJsonObject t = step["over time"].toObject();
                if (name == "starts from") {
                    if (!value || (*value != 0 && *value != 1))
                        return fail("starts from is one of 0 (the temperature before), 1 (the steady state of its first moment)");
                    t.remove(name);
                    if (*value == 1)
                        t[name] = "steady heat";
                } else if (value)
                    t[name] = *value;
                else
                    t.remove(name);
                step["over time"] = t;
                continue;
            }
            if (heat) {
                if (value)
                    step[name] = toKelvin(*value);
                else
                    step.remove(name);  // room temperature
                continue;
            }
            if (kind == kFrequencyResponse) {
                static const QStringList its{"from", "to", "damping", "modes", "points"};
                if (!its.contains(name))
                    return fail(QString("%1 has no %2 to edit").arg(key, name));
                if (value)
                    step[name] = *value;
                else
                    step.remove(name);
                continue;
            }
            if (frequency && (name == "from" || name == "to")) {
                if (value)
                    step[name] = *value;
                else
                    step.remove(name);
                continue;
            }
            const bool sound = kind == kAcousticResonance || kind == kPiezoResonance;
            if (sound ? name != "modes" : (buckle || frequency) != (name == "modes" || name == "preload"))
                return fail(QString("%1 has no %2 to edit").arg(key, name));
            if (name == "preload") {
                if (!value || (*value != 0 && *value != 1))
                    return fail("preload is one of 0 (no), 1 (yes)");
                if (*value == 1)
                    step["preload"] = true;
                else
                    step.remove("preload");  // no preload is the default
            } else if (name == "modes") {
                if (value)
                    step["modes"] = *value;
                else
                    step.remove("modes");
            } else if (name == "initial" || name == "period" || name == "min" || name == "max") {
                if (value)
                    increments[name] = *value;
                else
                    increments.remove(name);
            } else if (name == "replace" || name == "nonlinear geometry") {
                const QString choices = name == "replace" ? "0 (no), 1 (yes)" : "0 (off), 1 (on), or none (automatic)";
                if (value && *value != 0 && *value != 1)
                    return fail(QString("%1 is one of %2").arg(name, choices));
                if (name == "replace" && !value)
                    return fail(QString("%1 is one of %2").arg(name, choices));
                // Replacing is off unless said; "nonlinear geometry" absent is automatic.
                if (value && (*value == 1 || name == "nonlinear geometry"))
                    step[name] = *value == 1;
                else
                    step.remove(name);
            } else {
                return fail(QString("%1 has no %2 to edit").arg(key, name));
            }
        }
        if (increments.isEmpty())
            step.remove("increments");
        else
            step["increments"] = increments;
        steps[i] = step;
        setup["steps"] = steps;
        root["setup"] = setup;
        return root;
    }
    if (p.value(0) == "contact" && p.size() == 2) {
        QJsonArray pairs = setup.value("contact").toArray();
        const int i = p[1].toInt();
        if (i < 0 || i >= pairs.size())
            return fail("nothing to edit at " + key);
        Edit numbers = edit;
        QJsonObject pair = pairs[i].toObject();
        if (const auto t = numbers.find("tied"); t != numbers.end()) {
            if (!t->second || (*t->second != 0 && *t->second != 1))
                return fail("tied is one of 0 (no), 1 (yes)");
            if (*t->second == 1)
                pair["tied"] = true;
            else
                pair.remove("tied");  // untied is the default
            numbers.erase(t);
        }
        const bool mortar = pair.value("method").toString() == "mortar";
        for (const auto &[name, value] : numbers) {
            if (name != "stiffness" && name != "conductance" && (mortar || (name != "friction" && name != "stick slope")))
                return fail(QString("%1 has no %2 to edit").arg(key, name));
            if (value)
                pair[name] = *value;
            else
                pair.remove(name);
        }
        pairs[i] = pair;
        setup["contact"] = pairs;
        root["setup"] = setup;
        return root;
    }
    if ((p.value(0) == "inlet" || p.value(0) == "outlet" || p.value(0) == "potential") && p.size() == 3) {
        const QString list = p[0] + "s";
        QJsonArray steps = setup.value("steps").toArray();
        const int i = p[1].toInt(), k = p[2].toInt();
        QJsonObject step = steps.at(i).toObject();
        QJsonArray of = step.value(list).toArray();
        if (i < 0 || i >= steps.size() || k < 0 || k >= of.size())
            return fail("nothing to edit at " + key);
        const auto changed = apply(of[k].toObject(), list == "inlets" ? QStringList{"speed", "total pressure", "turbulence intensity", "viscosity ratio"}
                                              : list == "outlets" ? QStringList{"pressure"}
                                                                  : of[k].toObject().contains("current") ? QStringList{"current"}
                                                                  : QStringList{"potential"});
        if (!changed)
            return {};
        of[k] = *changed;
        step[list] = of;
        steps[i] = step;
        setup["steps"] = steps;
    } else if (p.value(0) == "load" && p.size() == 3) {
        QJsonArray steps = setup.value("steps").toArray();
        const int i = p[1].toInt(), k = p[2].toInt();
        QJsonObject step = steps.at(i).toObject();
        QJsonArray loads = step.value("loads").toArray();
        if (i < 0 || i >= steps.size() || k < 0 || k >= loads.size())
            return fail("nothing to edit at " + key);
        QJsonObject load = loads[k].toObject();
        if (load.contains("pressure")) {
            const auto changed = apply(load, {"pressure"});
            if (!changed)
                return {};
            load = *changed;
        } else if (load.contains("bolt")) {
            const auto changed = apply(load.value("bolt").toObject(), {"force"});
            if (!changed)
                return {};
            load["bolt"] = *changed;
        } else if (load.contains("spin")) {
            const auto changed = apply(load.value("spin").toObject(), {"rpm"});
            if (!changed)
                return {};
            load["spin"] = *changed;
        } else if (load.value("heat source").isObject()) {
            const auto changed = apply(load.value("heat source").toObject(), {"power"});
            if (!changed)
                return {};
            load["heat source"] = *changed;
        } else if (load.contains("temperature") || load.contains("heat flux") || load.contains("heat source")) {
            const QString what = load.contains("temperature") ? "temperature"
                                 : load.contains("heat flux") ? "heat flux"
                                                              : "heat source";
            const auto changed = apply(load, {what});
            if (!changed)
                return {};
            load = *changed;
            if (what == "temperature" && edit.count(what) && load.contains(what))
                load[what] = toKelvin(load.value(what).toDouble());
        } else if (load.contains("film") || load.contains("radiation")) {
            const QString what = load.contains("film") ? "film" : "radiation";
            const auto changed = apply(load.value(what).toObject(), {what == "film" ? "coefficient" : "emissivity", "temperature"});
            if (!changed)
                return {};
            QJsonObject film = *changed;
            if (const auto t = edit.find("temperature"); t != edit.end() && t->second)
                film["temperature"] = toKelvin(*t->second);
            load[what] = film;
        } else {
            const QString kind = load.contains("displacement") ? "displacement" : load.contains("force") ? "force"
                                 : load.contains("moment") ? "moment" : load.contains("unbalance") ? "unbalance" : "gravity";
            const QJsonObject was = load[kind].toObject();
            // The point a force acts through, by names of its own.
            Edit own;
            QJsonObject through = load.value("at").toObject();  // [] would put one in
            for (const auto &[name, value] : edit)
                if (!name.startsWith("at:") || !load.contains("at"))
                    own[name] = value;
                else if (!value || !QStringList{"x", "y", "z"}.contains(name.mid(3)))
                    return fail("the point the force acts through needs x, y and z");
                else
                    through[name.mid(3)] = *value;
            if (load.contains("at"))
                load["at"] = through;
            const auto changed = apply(was, {"x", "y", "z"}, &own);
            if (!changed)
                return {};
            load[kind] = *changed;
            keepDirection(load, was, *changed);
        }
        loads[k] = load;
        step["loads"] = loads;
        steps[i] = step;
        setup["steps"] = steps;
    } else if (p.value(0) == "support" && p.size() == 2) {
        QJsonArray supports = setup.value("supports").toArray();
        const int i = p[1].toInt();
        const QString has = i < 0 || i >= supports.size() ? QString()
                            : supports[i].toObject().contains("displacement") ? QString("displacement")
                            : supports[i].toObject().contains("elastic")      ? QString("elastic") : QString();
        if (has.isEmpty())
            return fail("nothing to edit at " + key);
        QJsonObject s = supports[i].toObject();
        const auto changed = apply(s.value(has).toObject(), has == "elastic" ? QStringList{"stiffness", "stiffness along"} : QStringList{"x", "y", "z"});
        if (!changed)
            return {};
        s[has] = *changed;
        supports[i] = s;
        setup["supports"] = supports;
    } else if (p.value(0) == "material") {
        QJsonObject materials = setup.value("materials").toObject();
        const QString name = key.section(':', 1);
        if (!materials.contains(name))
            return fail("nothing to edit at " + key);
        QJsonObject m = materials.value(name).toObject();
        if (m.contains("hyperfoam")) {
            // A foam: its terms by name (mu1, alpha1, nu1, ...), and its density.
            QJsonArray terms = m.value("hyperfoam").toArray();
            Edit values;
            for (const auto &[field, value] : edit) {
                const QRegularExpressionMatch at =
                    QRegularExpression("^(mu|alpha|nu)([1-9])$").match(field);
                const int i = at.hasMatch() ? at.captured(2).toInt() - 1 : -1;
                if (field == "Density") {
                    values[field] = value;
                } else if (i >= 0 && i < terms.size()) {
                    QJsonObject t = terms[i].toObject();
                    if (value)
                        t[at.captured(1)] = *value;
                    else
                        t.remove(at.captured(1));
                    terms[i] = t;
                } else {
                    return fail(QString("%1 has no %2 to edit").arg(key, field));
                }
            }
            if (terms != m.value("hyperfoam").toArray())
                m.remove("fitted to");  // they are no longer the ones fitted
            m["hyperfoam"] = terms;
            QJsonObject v = m.value("values").toObject();
            for (const auto &[field, value] : values) {
                if (value)
                    v[field] = *value;
                else
                    v.remove(field);
            }
            if (v.isEmpty())
                m.remove("values");
            else
                m["values"] = v;
            materials[name] = m;
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        }
        Edit plain;
        QJsonObject laws[2] = {m.value("johnson cook").toObject(), m.value("tearing").toObject()};
        for (const auto &[field, value] : edit) {
            const int which = field.startsWith("jc ") ? 0 : field.startsWith("tear ") ? 1 : -1;
            if (which < 0)
                plain[field] = value;
            else if (value)
                laws[which][field.section(' ', 1)] = *value;
            else
                laws[which].remove(field.section(' ', 1));
        }
        for (int which : {0, 1})
            if (laws[which].isEmpty() || laws[which].keys() == QStringList{"reference rate"})
                m.remove(which == 0 ? "johnson cook" : "tearing");  // all blank: it springs back, or never tears
            else
                m[which == 0 ? "johnson cook" : "tearing"] = laws[which];
        const auto changed = apply(m.value("values").toObject(), valuesByDirection() + QStringList{"YoungsModulus", "PoissonRatio", "Density",
                                                                      "KinematicViscosity", "ThermalConductivity",
                                                                      "ThermalExpansionCoefficient", "SpecificHeat", "RelativePermittivity", "ElectricalConductivity", "SpeedOfSound", "RelativePermeability"}, &plain);
        if (!changed)
            return {};
        if (changed->isEmpty())
            m.remove("values");  // as a study that never typed one
        else
            m["values"] = *changed;
        materials[name] = m;
        setup["materials"] = materials;
    } else {
        return fail("nothing to edit at " + key);
    }
    root["setup"] = setup;
    return root;
}

namespace {

// Reads <folder>/study.json, changes it, checks the result as readStudy
// does, and writes it back; the file is left as it was on any fault.
bool rewriteStudy(const QString &folder, const std::function<QJsonObject(const QJsonObject &, QString *)> &change,
                  QString *error)
{
    const QString path = QDir(folder).filePath("study.json");
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error)
            *error = "cannot read " + path;
        return false;
    }
    const QJsonObject before = QJsonDocument::fromJson(in.readAll()).object();
    in.close();
    const QJsonObject after = change(before, error);
    if (after.isEmpty())
        return false;
    // Checked as the study is read, the whole of it (set-up, steps, their
    // links and parameters), before anything is written: no edit leaves a
    // study that will not open (review 2026-11-28).
    QString problem;
    readStudyJson(after, folder, &problem);
    if (!problem.isEmpty()) {
        if (error)
            *error = problem;
        return false;
    }
    if (!replaceFile(path, QJsonDocument(after).toJson(), error))
        return false;
    if (error)
        error->clear();
    return true;
}

} // namespace

bool editStudy(const QString &folder, const QString &key, const Edit &edit, QString *error)
{
    return rewriteStudy(
        folder, [&](const QJsonObject &study, QString *e) { return withEdit(study, key, edit, e); }, error);
}

bool createStudy(const QString &folder, const QString &geometry, double maxSize, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const QFileInfo part(geometry);
    if (!part.isFile())
        return fail("no geometry at " + geometry);
    QDir dir(folder);
    if (dir.exists("study.json"))
        return fail("there is a study in " + folder + " already");
    if (!dir.mkpath("inputs"))
        return fail("cannot make " + dir.filePath("inputs"));
    const QString name = part.fileName();
    if (!QFile::copy(geometry, dir.filePath("inputs/" + name)))
        return fail("cannot copy " + geometry + " into " + dir.filePath("inputs"));
    // The group file FreeCAD's macro writes beside its .brep.
    const QString groups = part.dir().filePath(part.completeBaseName() + ".groups.json");
    if (QFile::exists(groups) && !QFile::copy(groups, dir.filePath("inputs/" + QFileInfo(groups).fileName())))
        return fail("cannot copy " + groups + " into " + dir.filePath("inputs"));
    const QJsonObject study{
        {"format", "gridforge-study"},
        {"version", "1.0"},
        {"steps", QJsonArray{
             QJsonObject{{"id", "part"}, {"kind", "input"}, {"file", "inputs/" + name}},
             QJsonObject{{"id", "mesh"}, {"kind", "mesh"}, {"by", "gridforge"},
                         {"inputs", QJsonObject{{"geometry", "part.file"}}},
                         {"parameters", QJsonObject{{"maxSize", maxSize}, {"order", 2}}}},
             QJsonObject{{"id", "solve"}, {"kind", "solve"}, {"by", QJsonObject{{"toolkit", "calculix"}}},
                         {"inputs", QJsonObject{{"mesh", "mesh.mesh"}}},
                         {"parameters", QJsonObject{{"kind", "structural.static"}}}}}},
        {"setup", QJsonObject{{"units", "mm-N-s"},
                              {"groups", QJsonObject{}},
                              {"materials", QJsonObject{}},
                              {"assign", QJsonObject{}},
                              {"supports", QJsonArray{}},
                              {"steps", QJsonArray{QJsonObject{
                                            {"name", "Step 1"},
                                            {"kind", "static"},
                                            {"output", QJsonArray{"displacement", "reaction", "stress", "stress error"}}}}}}}};
    QString why;
    if (!replaceFile(dir.filePath("study.json"), QJsonDocument(study).toJson(), &why))
        return fail(why);
    if (error)
        error->clear();
    return true;
}

bool addGroup(const QString &folder, const Group &group, QString *error)
{
    const QString named = group.name.trimmed();
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            if (named.isEmpty())
                return fail("a group needs a name");
            if (group.faces.empty() && group.solids.empty())
                return fail("a group needs faces or solids");
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject groups = setup.value("groups").toObject();
            if (groups.contains(named))
                return fail(QString("there is a group named %1 already").arg(named));
            QJsonObject g;
            auto list = [](const std::vector<int> &n) {
                QJsonArray a;
                for (int i : std::set<int>(n.begin(), n.end()))
                    a.append(i);
                return a;
            };
            if (!group.faces.empty())
                g["faces"] = list(group.faces);
            if (!group.solids.empty())
                g["solids"] = list(group.solids);
            QJsonObject signed_;
            for (int f : group.faces)
                if (const auto at = group.signatures.find(f); at != group.signatures.end())
                    signed_[QString::number(f)] = faceSignatureJson(at->second);
            if (!signed_.isEmpty())
                g["signatures"] = signed_;
            groups[named] = g;
            setup["groups"] = groups;
            root["setup"] = setup;
            return root;
        },
        error);
}

namespace {

// A card copied into the study's inputs/ (the same file there already is
// taken as it is), its path in the study in *kept. Another card of that
// name there is refused, or with `numbered` kept, the copy numbered
// beside it ("Steel-Generic-2.FCMat").
bool keepCard(const QString &folder, const QString &card, QString *kept, QString *error, bool numbered = false)
{
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (!QFileInfo(card).isFile())
        return refuse("no card at " + card);
    const QDir dir(folder);
    *kept = "inputs/" + QFileInfo(card).fileName();
    QString target = dir.filePath(*kept);
    auto same = [&](const QString &there) {
        QFile a(card), b(there);
        return a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly) && a.readAll() == b.readAll();
    };
    for (int n = 2; numbered && QFile::exists(target) && !same(target); ++n) {
        *kept = QString("inputs/%1-%2.%3")
                    .arg(QFileInfo(card).completeBaseName())
                    .arg(n)
                    .arg(QFileInfo(card).suffix());
        target = dir.filePath(*kept);
    }
    if (QFile::exists(target)) {
        QFile a(card), b(target);
        if (!a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly) || a.readAll() != b.readAll())
            return refuse(QString("%1 holds another card already").arg(*kept));
    } else if (!dir.mkpath("inputs") || !QFile::copy(card, target)) {
        return refuse("cannot copy " + card + " into " + dir.filePath("inputs"));
    }
    return true;
}

// The cards a card inherits values from, copied as it is, into *kept as the
// material's "parents".
bool keepParents(const QString &folder, const QStringList &parents, QJsonArray *kept, QString *error)
{
    for (const QString &parent : parents) {
        QString copy;
        if (!keepCard(folder, parent, &copy, error, true))
            return false;
        kept->append(copy);
    }
    return true;
}

void nameParents(QJsonObject &material, const QJsonArray &parents)
{
    if (parents.isEmpty())
        material.remove("parents");
    else
        material["parents"] = parents;
}

} // namespace

bool addMaterial(const QString &folder, const QString &name, const std::map<QString, double> &values,
                 const QString &card, QString *error, const QString &library, const QStringList &parents)
{
    const QString named = name.trimmed();
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (named.isEmpty())
        return refuse("a material needs a name");
    if (card.isEmpty() && !values.count("YoungsModulus") && !values.count("ThermalConductivity") && !values.count("RelativePermittivity")
        && !values.count("ElectricalConductivity") && !values.count("SpeedOfSound") && !values.count("RelativePermeability"))
        return refuse("a material needs a FreeCAD card, its Young's modulus, its thermal conductivity, its relative permittivity, its electrical conductivity, its speed of sound or its relative permeability");
    const Study before = readStudy(folder, error);
    if (before.setup.material(named))
        return refuse(QString("there is a material named %1 already").arg(named));
    // The card copied into inputs/, so the study stays whole (spec 4.3).
    QString kept;
    QJsonArray above;
    if (!card.isEmpty() && (!keepCard(folder, card, &kept, error) || !keepParents(folder, parents, &above, error)))
        return false;
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject materials = setup.value("materials").toObject();
            QJsonObject m;
            if (!kept.isEmpty())
                m["card"] = kept;
            nameParents(m, above);
            if (!kept.isEmpty() && !library.isEmpty())
                m["library"] = library;
            QJsonObject v;
            for (const auto &[k, x] : values)
                v[k] = x;
            if (!v.isEmpty())
                m["values"] = v;
            materials[named] = m;
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        },
        error);
}

namespace {

// The study made a flow (study spec 4.10): its one step the flow, every
// GridForge mesh step's edges straight (OpenFOAM solves on the dual of
// linear tetrahedra), every solve step OpenFOAM's for the kind
// fluid.incompressible.steady. Refused while a support, a load or
// contact is set: they would be lost.
bool makeFlow(const QString &folder, const QString &name, const Study &before, QString *error)
{
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (!before.setup.supports.empty() || !before.setup.contacts.empty())
        return refuse("a flow takes no supports or contact; delete them first");
    for (const AnalysisStep &st : before.setup.steps)
        if (!st.supports.empty() || !st.loads.empty())
            return refuse(QString("step %1 has supports or loads, which a flow does not take; delete them first")
                              .arg(st.name));
    if (!before.setup.steps.empty() && before.setup.steps.front().kind == "flow")
        return refuse("the study is a flow already");
    if (byOpenCfs(before.setup))
        return refuse(withArticle(before.setup.steps.front().kind) + " is the only step of its study");
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            setup["steps"] = QJsonArray{QJsonObject{{"name", name}, {"kind", "flow"}}};
            root["setup"] = setup;
            QJsonArray steps = root.value("steps").toArray();
            for (qsizetype k = 0; k < steps.size(); ++k) {
                QJsonObject s = steps[k].toObject();
                QJsonObject parameters = s["parameters"].toObject();
                if (s["kind"] == "mesh" && s["by"] == "gridforge")
                    parameters["order"] = 1;
                else if (s["kind"] == "solve") {
                    parameters["kind"] = kSteadyFlow;
                    s["by"] = QJsonObject{{"toolkit", "openfoam"}};
                } else
                    continue;
                s["parameters"] = parameters;
                steps[k] = s;
            }
            root["steps"] = steps;
            return root;
        },
        error);
}

// A study made an electric field or current or an acoustic resonance or a magnetic field (study spec 4.16 to 4.19): that step its only one,
// its solve steps openCFS's; its mesh stays as it is, either order will do.
bool makeOpenCfs(const QString &folder, const QString &name, const QString &kind, const Study &before, QString *error)
{
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const bool piezo = kind == kPiezo || kind == kPiezoResonance;
    if ((!piezo && !before.setup.supports.empty()) || !before.setup.contacts.empty())
        return refuse(withArticle(kind) + (piezo ? " takes no contact; delete it first" : " takes no supports or contact; delete them first"));
    if (!before.setup.steps.empty()) {
        const AnalysisStep &st = before.setup.steps.front();
        if (st.kind == kind)
            return refuse(QString("the study is %1 already").arg(withArticle(kind)));
        if (byOpenCfs(st))
            return refuse(withArticle(st.kind) + " is the only step of its study");
        if (st.kind == "flow")
            return refuse("a flow is the only step of its study");
    }
    for (const AnalysisStep &st : before.setup.steps)
        if (!st.supports.empty() || !st.loads.empty() || !st.moving.empty())
            return refuse(QString("step %1 has supports or loads, which %2 does not take; delete them first").arg(st.name, withArticle(kind)));
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            setup["steps"] = QJsonArray{QJsonObject{{"name", name}, {"kind", kind}}};
            root["setup"] = setup;
            QJsonArray steps = root.value("steps").toArray();
            for (qsizetype k = 0; k < steps.size(); ++k) {
                QJsonObject s = steps[k].toObject();
                if (s["kind"] != "solve")
                    continue;
                QJsonObject parameters = s["parameters"].toObject();
                parameters["kind"] = kind == kElectricField ? kElectrostatic : kind == kElectricCurrent ? kElectricConduction : kind == kMagneticField ? kMagnetostatic : kind == kPiezo ? kPiezoStatic : kind == kPiezoResonance ? kPiezoModes : kAcousticModes;
                s["parameters"] = parameters;
                s["by"] = QJsonObject{{"toolkit", "opencfs"}};
                steps[k] = s;
            }
            root["steps"] = steps;
            return root;
        },
        error);
}

} // namespace

bool addStep(const QString &folder, const QString &name, QString *error, const QString &kind)
{
    const QString named = name.trimmed();
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (named.isEmpty())
        return refuse("a step needs a name");
    const bool heat = kind == "heat" || kind == "thermal stress", swings = kind == kResponseOverTime,
               response = kind == kFrequencyResponse || swings, impact = kind == kImpact;
    if (kind != "static" && kind != "buckle" && kind != "frequency" && kind != "flow" && kind != kElectricField && kind != kElectricCurrent && kind != kMagneticField && kind != kAcousticResonance && kind != kPiezo && kind != kPiezoResonance && !heat && !response && !impact)
        return refuse(QString("a step is static, buckle, frequency, frequency response, response over time, impact, flow, heat, electric field, electric current, magnetic field, acoustic resonance, piezoelectric, piezoelectric resonance or thermal stress, not %1").arg(kind));
    const Study before = readStudy(folder, error);
    if (kind == "flow")
        return makeFlow(folder, named, before, error);
    if (kind == kElectricField || kind == kElectricCurrent || kind == kMagneticField || kind == kAcousticResonance || kind == kPiezo || kind == kPiezoResonance)
        return makeOpenCfs(folder, named, kind, before, error);
    if (byOpenCfs(before.setup))
        return refuse(withArticle(before.setup.steps.front().kind) + " is the only step of its study");
    for (const AnalysisStep &st : before.setup.steps)
        if (st.name == named && kind != "heat" && kind != "thermal stress" && !((response || impact) && !loadsSet(before.setup)))
            return refuse(QString("there is a step named %1 already").arg(named));
    if (!before.setup.steps.empty() && before.setup.steps.front().kind == "flow")
        return refuse("a flow is the only step of its study");
    if (!before.setup.steps.empty() && isHeat(before.setup.steps.front()))
        return refuse(QString("a %1 step is the only step of its study").arg(before.setup.steps.front().kind));
    if (!before.setup.steps.empty() && before.setup.steps.front().kind == kImpact)
        return refuse("an impact step is the only step of its study");
    // What shakes the part comes last; a static step added then goes before it, and is its preload.
    const bool under = !before.setup.steps.empty() && ofModes(before.setup.steps.back());
    if (under && kind != "static")
        return refuse(QString("a %1 step is the last step of its study").arg(before.setup.steps.back().kind));
    const auto set = std::find_if(before.setup.steps.begin(), before.setup.steps.end(),
                                  [](const AnalysisStep &st) { return !st.loads.empty() || !st.supports.empty(); });
    const bool loaded = set != before.setup.steps.end();
    if ((heat || impact) && loaded)
        return refuse(QString("%1 is its study's only step, and step %2 has loads or supports, which would be "
                              "lost; take them out first, or start another study").arg(kind, set->name));
    // Heat is its study's one step, and so is what shakes a part with nothing set before it:
    // it takes the place of a first step nothing was set in. After loads it follows them.
    if (heat || response || impact) {
        return rewriteStudy(
            folder,
            [&](const QJsonObject &study, QString *) {
                QJsonObject root = study;
                QJsonObject setup = root.value("setup").toObject();
                QJsonArray output{"temperature", "heat flux", "heat flow"};
                if (kind == "thermal stress")
                    output = QJsonArray{"displacement", "reaction", "stress", "temperature", "heat flux", "heat flow"};
                QJsonObject step{{"name", named}, {"kind", kind}, {"output", output}};
                if (response) {
                    // To be made one's own in its Properties, as the window says.
                    step["output"] = QJsonArray{"displacement", "reaction", "stress"};
                    step["damping"] = 0.02;
                    if (swings) {
                        step["over time"] = QJsonObject{{"duration", 0.1}, {"time step", 0.0001}, {"keep every", 0.001}};
                    } else {
                        step["from"] = 10;
                        step["to"] = 1000;
                    }
                }
                if (impact) {
                    step["output"] = QJsonArray{"displacement", "stress"};
                    step["over time"] = QJsonObject{{"duration", 0.0002}};
                    // Set for steps that wait for a balance, a contact is far too stiff for this one.
                    QJsonArray pairs = setup.value("contact").toArray();
                    for (qsizetype k = 0; k < pairs.size(); ++k) {
                        QJsonObject pair = pairs[k].toObject();
                        pair.remove("stiffness");
                        pairs[k] = pair;
                    }
                    if (!pairs.isEmpty())
                        setup["contact"] = pairs;
                }
                QJsonArray steps;
                if (response && loaded) {
                    step["preload"] = true;
                    steps = setup.value("steps").toArray();
                }
                steps.append(step);
                setup["steps"] = steps;
                root["setup"] = setup;
                return root;
            },
            error);
    }
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonArray steps = setup.value("steps").toArray();
            QJsonObject step{{"name", named}, {"kind", kind}};
            if (kind == "frequency") {
                // The shapes: a mode's size is arbitrary, and so is its stress.
                step["output"] = QJsonArray{"displacement"};
                // Parts held together by contact or bolts ring as one only with
                // the loads that hold them.
                if (!steps.isEmpty() && (!before.setup.contacts.empty() || tightensBolts(before.setup)))
                    step["preload"] = true;
            } else if (!steps.isEmpty() && steps.last().toObject().contains("output"))
                step["output"] = steps.last().toObject()["output"];
            if (under) {
                QJsonObject shaken = steps.last().toObject();
                shaken["preload"] = true;
                steps.replace(steps.size() - 1, shaken);
                steps.insert(steps.size() - 1, step);
            } else {
                steps.append(step);
            }
            setup["steps"] = steps;
            root["setup"] = setup;
            return root;
        },
        error);
}

namespace {

// The study's steps changed by `change` (given them and *error; false to
// refuse), after checking there is a step at `index`.
bool changeSteps(const QString &folder, int index, const std::function<bool(QJsonArray &, QString *)> &change,
                 QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonArray steps = setup.value("steps").toArray();
            if (index < 0 || index >= steps.size()) {
                if (e)
                    *e = QString("nothing at step:%1").arg(index);
                return QJsonObject();
            }
            if (!change(steps, e))
                return QJsonObject();
            setup["steps"] = steps;
            root["setup"] = setup;
            return root;
        },
        error);
}

} // namespace

bool renameStep(const QString &folder, int index, const QString &name, QString *error)
{
    const QString named = name.trimmed();
    return changeSteps(
        folder, index,
        [&](QJsonArray &steps, QString *e) {
            if (named.isEmpty()) {
                if (e)
                    *e = "a step needs a name";
                return false;
            }
            for (int k = 0; k < steps.size(); ++k)
                if (k != index && steps[k].toObject()["name"].toString() == named) {
                    if (e)
                        *e = QString("there is a step named %1 already").arg(named);
                    return false;
                }
            QJsonObject step = steps[index].toObject();
            step["name"] = named;
            steps[index] = step;
            return true;
        },
        error);
}

bool setDampingLaw(const QString &folder, int index, double hertz, double share, double otherHertz, double otherShare, QString *error)
{
    const std::optional<DampingLaw> law = dampingThrough(hertz, share, otherHertz, otherShare, error);
    if (!law)
        return false;
    return changeSteps(
        folder, index,
        [&](QJsonArray &steps, QString *) {
            QJsonObject step = steps[index].toObject();
            step["damping"] = QJsonObject{{"mass", law->mass}, {"stiffness", law->stiffness}};
            step.remove("damping by mode");
            steps[index] = step;
            return true;
        },
        error);
}

bool setDampingOfMode(const QString &folder, int index, int mode, std::optional<double> damping, QString *error)
{
    return changeSteps(
        folder, index,
        [&](QJsonArray &steps, QString *) {
            QJsonObject step = steps[index].toObject();
            std::map<int, double> rows;
            for (const QJsonValue &row : step.value("damping by mode").toArray())
                rows[row.toArray().at(0).toInt()] = row.toArray().at(1).toDouble();
            if (damping)
                rows[mode] = *damping;
            else
                rows.erase(mode);
            QJsonArray out;
            for (const auto &[m, z] : rows)
                out.append(QJsonArray{m, z});
            if (out.isEmpty())
                step.remove("damping by mode");
            else
                step["damping by mode"] = out;
            steps[index] = step;
            return true;
        },
        error);
}

bool setMoving(const QString &folder, int index, const QString &group, const std::array<double, 3> &velocity, QString *error)
{
    return changeSteps(
        folder, index,
        [&](QJsonArray &steps, QString *) {
            QJsonObject step = steps[index].toObject(), way;
            const char *names[] = {"x", "y", "z"};
            for (int d = 0; d < 3; ++d)
                if (velocity[size_t(d)] != 0)
                    way[names[d]] = velocity[size_t(d)];
            QJsonArray out;
            bool had = false;
            for (const QJsonValue &v : step.value("moving").toArray()) {
                if (v.toObject().value("group").toString() != group)
                    out.append(v);
                else if (had = true; !way.isEmpty())
                    out.append(QJsonObject{{"group", group}, {"velocity", way}});
            }
            if (!had && !way.isEmpty())
                out.append(QJsonObject{{"group", group}, {"velocity", way}});
            if (out.isEmpty())
                step.remove("moving");
            else
                step["moving"] = out;
            steps[index] = step;
            return true;
        },
        error);
}

bool moveStep(const QString &folder, int index, int to, QString *error)
{
    return changeSteps(
        folder, index,
        [&](QJsonArray &steps, QString *e) {
            if (to < 0 || to >= steps.size()) {
                if (e)
                    *e = QString("step:%1 cannot move to %2: the steps are 0 to %3").arg(index).arg(to).arg(steps.size() - 1);
                return false;
            }
            const QJsonValue step = steps[index];
            steps.removeAt(index);
            steps.insert(to, step);
            return true;
        },
        error);
}

bool deleteStep(const QString &folder, int index, QString *error)
{
    return changeSteps(
        folder, index,
        [&](QJsonArray &steps, QString *e) {
            if (steps.size() == 1) {
                if (e)
                    *e = "a study needs at least one step";
                return false;
            }
            steps.removeAt(index);
            // Nothing before it any more, it has no preload.
            QJsonObject first = steps.first().toObject();
            first.remove("preload");
            steps.replace(0, first);
            return true;
        },
        error);
}

bool addContact(const QString &folder, const Contact &contact, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject pair{{"between", QJsonArray{contact.dependent, contact.independent}}};
            if (contact.stiffness > 0)
                pair["stiffness"] = contact.stiffness;
            if (contact.mortar)
                pair["method"] = "mortar";
            if (contact.friction)
                pair["friction"] = *contact.friction;
            if (contact.stickSlope)
                pair["stick slope"] = *contact.stickSlope;
            if (contact.tied)
                pair["tied"] = true;
            if (contact.conductance)
                pair["conductance"] = *contact.conductance;
            QJsonArray pairs = setup.value("contact").toArray();
            pairs.append(pair);
            setup["contact"] = pairs;
            // Each step asks for the contact results (the gap, the pressure); a
            // heat step moves nothing and has none.
            QJsonArray steps = setup.value("steps").toArray();
            for (int i = 0; i < steps.size(); ++i) {
                QJsonObject step = steps[i].toObject();
                QJsonArray output = step.value("output").toArray();
                if (step.value("kind").toString() != "heat" && !output.contains("contact")) {
                    output.append("contact");
                    step["output"] = output;
                    steps[i] = step;
                }
            }
            setup["steps"] = steps;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool removeContact(const QString &folder, int index, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonArray pairs = setup.value("contact").toArray();
            if (index < 0 || index >= pairs.size()) {
                if (e)
                    *e = QString("nothing at contact:%1").arg(index);
                return QJsonObject();
            }
            pairs.removeAt(index);
            if (pairs.isEmpty()) {
                setup.remove("contact");
                // No contact left to ask results of.
                QJsonArray steps = setup.value("steps").toArray();
                for (int i = 0; i < steps.size(); ++i) {
                    QJsonObject step = steps[i].toObject();
                    QJsonArray output = step.value("output").toArray();
                    for (int k = output.size() - 1; k >= 0; --k)
                        if (output[k].toString() == "contact")
                            output.removeAt(k);
                    if (step.contains("output"))
                        step["output"] = output;
                    steps[i] = step;
                }
                setup["steps"] = steps;
            } else
                setup["contact"] = pairs;
            root["setup"] = setup;
            return root;
        },
        error);
}

namespace {

QJsonObject orientationJson(const Orientation &g)
{
    auto three = [](const std::array<double, 3> &v) { return QJsonObject{{"x", v[0]}, {"y", v[1]}, {"z", v[2]}}; };
    QJsonObject out{{"X", three(g.x)}};
    if (g.center)
        out["center"] = three(*g.center);
    else
        out["Y"] = three(g.y);
    return out;
}

} // namespace

bool orient(const QString &folder, const QString &group, const Orientation &turned, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study, setup = root.value("setup").toObject(), all = setup.value("orientations").toObject();
            all[group] = orientationJson(turned);
            setup["orientations"] = all;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool makeByDirection(const QString &folder, const QString &material, QString *error)
{
    const Study before = readStudy(folder, error);
    const Material *m = before.setup.material(material);
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (!m)
        return fail(QString("there is no material named %1").arg(material));
    if (byDirection(*m, folder, before.setup.units))
        return fail(QString("%1's stiffness goes by direction already").arg(material));
    if (!m->plastic.isEmpty() || !m->hyperfoam.empty() || !m->ceramic.isEmpty() || m->strike)
        return fail(QString("%1 has a curve or a law of its own, which is the same in all directions").arg(material));
    if (!m->byDensity.empty())
        return fail(QString("%1 has a table against density, of a stiffness the same in all directions; take that out first").arg(material));
    std::map<QString, double> has = m->values;
    if (!m->card.isEmpty())
        for (const auto &[name, value] : readMaterialCard(QDir(folder).filePath(m->card), before.setup.units).values)
            has.insert({name, value.value});
    if (!has.count("YoungsModulus") || !has.count("PoissonRatio") || m->byTemperature.count("YoungsModulus") || m->byTemperature.count("PoissonRatio"))
        return fail(QString("give %1 one Young's modulus and one Poisson's ratio first, to start from").arg(material));
    const double e = has["YoungsModulus"], nu = has["PoissonRatio"];
    // To six digits, to be read and typed over: a millionth of it, far inside what is known of any.
    const double g = QString::number(e / (2 * (1 + nu)), 'g', 6).toDouble();
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study, setup = root.value("setup").toObject(), materials = setup.value("materials").toObject();
            QJsonObject one = materials.value(material).toObject(), values = one.value("values").toObject();
            values.remove("YoungsModulus");
            values.remove("PoissonRatio");
            for (const QString &name : valuesByDirection())
                values[name] = name.startsWith("Young") ? e : name.startsWith("Poisson") ? nu : g;
            one["values"] = values;
            materials[material] = one;
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool keepMapped(const QString &folder, const QString &path, QString *kept, QString *error)
{
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const QFileInfo given(path);
    if (!given.isFile())
        return refuse("no file at " + path);
    if (error)
        error->clear();
    const QDir dir(folder);
    const QString inputs = QFileInfo(dir.filePath("inputs")).canonicalFilePath();
    if (!inputs.isEmpty() && given.dir().canonicalPath() == inputs) {
        *kept = "inputs/" + given.fileName();
        return true;
    }
    if (!dir.mkpath("inputs"))
        return refuse("cannot make " + dir.filePath("inputs"));
    // Held side by side a piece at a time: it may be larger than the memory.
    auto same = [&](const QString &there) {
        QFile a(path), b(there);
        if (!a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly) || a.size() != b.size())
            return false;
        while (!a.atEnd())
            if (a.read(1 << 22) != b.read(1 << 22))
                return false;
        return true;
    };
    QString name = given.fileName();
    for (int n = 2; QFile::exists(dir.filePath("inputs/" + name)); ++n) {
        if (same(dir.filePath("inputs/" + name))) {
            *kept = "inputs/" + name;
            return true;
        }
        name = QString("%1-%2.%3").arg(given.completeBaseName()).arg(n).arg(given.suffix());
    }
    if (!QFile::copy(path, dir.filePath("inputs/" + name))) {
        QFile::remove(dir.filePath("inputs/" + name));  // half of one, on a full disk
        return refuse("cannot copy " + path + " into " + dir.filePath("inputs"));
    }
    *kept = "inputs/" + name;
    return true;
}

bool giveMapped(const QString &folder, const QString &group, const Mapped &from, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study, setup = root.value("setup").toObject(), all = setup.value("mapped").toObject();
            QJsonObject one{{"file", from.file}, {"length", from.length}};
            for (const auto &[key, names] : {std::pair{"X", from.x}, std::pair{"Y", from.y}})
                if (!names.isEmpty())
                    one[key] = names.size() == 1 ? QJsonValue(names.first()) : QJsonValue(QJsonArray::fromStringList(names));
            if (!from.density.isEmpty()) {
                one["density"] = from.density;
                one["density unit"] = from.densityUnit;
            }
            all[group] = one;
            setup["mapped"] = all;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool removeMapped(const QString &folder, const QString &group, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study, setup = root.value("setup").toObject(), all = setup.value("mapped").toObject();
            all.remove(group);
            setup["mapped"] = all;
            if (all.isEmpty())
                setup.remove("mapped");
            root["setup"] = setup;
            return root;
        },
        error);
}

bool removeOrientation(const QString &folder, const QString &group, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study, setup = root.value("setup").toObject(), all = setup.value("orientations").toObject();
            all.remove(group);
            setup["orientations"] = all;
            if (all.isEmpty())
                setup.remove("orientations");
            root["setup"] = setup;
            return root;
        },
        error);
}

bool setLimits(const QString &folder, const QString &material, const std::map<QString, double> &limits, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study, setup = root.value("setup").toObject(), materials = setup.value("materials").toObject();
            if (!materials.contains(material)) {
                if (e)
                    *e = QString("there is no material named %1").arg(material);
                return QJsonObject();
            }
            QJsonObject one = materials.value(material).toObject();
            one["limits"] = limitsJson(limits);
            if (limits.empty())
                one.remove("limits");
            materials[material] = one;
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool setSwelling(const QString &folder, const QString &material, const std::optional<Swelling> &swelling, bool neoHookean, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study, setup = root.value("setup").toObject(), materials = setup.value("materials").toObject();
            if (!materials.contains(material)) {
                if (e)
                    *e = QString("there is no material named %1").arg(material);
                return QJsonObject();
            }
            QJsonObject one = materials.value(material).toObject();
            one.remove("swelling");
            one.remove("law");
            if (swelling)
                one["swelling"] = swellingJson(*swelling);
            if (neoHookean)
                one["law"] = "neo-Hookean";
            materials[material] = one;
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool setFilm(const QString &folder, const QString &meshStep, const std::optional<QJsonObject> &film, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study;
            QJsonArray steps = root.value("steps").toArray();
            for (qsizetype k = 0; k < steps.size(); ++k) {
                QJsonObject step = steps[k].toObject(), parameters = step.value("parameters").toObject();
                if (step.value("id").toString() != meshStep || step.value("kind").toString() != "mesh")
                    continue;
                if (film && step.value("by").toString() != "gridforge") {
                    if (e)
                        *e = "GridForge's own mesher makes films; this mesh is another's";
                    return QJsonObject();
                }
                parameters.remove("film");
                if (film) {
                    parameters["film"] = *film;
                    if (parameters.value("order").toInt(2) == 1)
                        parameters.remove("order");
                }
                step["parameters"] = parameters;
                steps[k] = step;
                root["steps"] = steps;
                // As the mesher will be told it: refused here and not at the next mesh.
                QString why;
                meshParameters(parameters, readStudyJson(root, folder, &why).setup, &why);
                if (!why.isEmpty()) {
                    if (e)
                        *e = why;
                    return QJsonObject();
                }
                return root;
            }
            if (e)
                *e = QString("there is no mesh step named %1").arg(meshStep);
            return QJsonObject();
        },
        error);
}

bool solveWith(const QString &folder, const QString &toolkit, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study;
            QJsonArray steps = root.value("steps").toArray();
            bool any = false;
            for (qsizetype k = 0; k < steps.size(); ++k) {
                QJsonObject s = steps[k].toObject();
                if (s["kind"] != "solve")
                    continue;
                s["by"] = QJsonObject{{"toolkit", toolkit}};
                steps[k] = s;
                any = true;
            }
            if (!any) {
                if (e)
                    *e = "the study has no solve step";
                return QJsonObject();
            }
            root["steps"] = steps;
            return root;
        },
        error);
}

bool setValueByDensity(const QString &folder, const QString &material, const QString &key, const std::vector<std::array<double, 2>> &rows, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study, setup = root.value("setup").toObject(), materials = setup.value("materials").toObject();
            if (!materials.contains(material)) {
                if (e)
                    *e = QString("there is no material named %1").arg(material);
                return QJsonObject();
            }
            QJsonObject one = materials.value(material).toObject(), tables = one.value("by density").toObject();
            QJsonArray table;
            for (const auto &[density, value] : rows)
                table.append(QJsonArray{density, value});
            tables[key] = table;
            if (rows.empty())
                tables.remove(key);
            one["by density"] = tables;
            if (tables.isEmpty())
                one.remove("by density");
            materials[material] = one;
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool setStepOutput(const QString &folder, int step, const QString &output, bool asked, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study, setup = root.value("setup").toObject();
            QJsonArray steps = setup.value("steps").toArray();
            if (step < 0 || step >= steps.size()) {
                if (e)
                    *e = QString("there is no step %1").arg(step + 1);
                return QJsonObject();
            }
            QJsonObject one = steps[step].toObject();
            QJsonArray outputs;
            for (const QJsonValue &v : one.value("output").toArray())
                if (v.toString() != output)
                    outputs.append(v);
            if (asked)
                outputs.append(output);
            one["output"] = outputs;
            steps[step] = one;
            setup["steps"] = steps;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool addCeramic(const QString &folder, const QString &name, const QString &ceramic, QString *error)
{
    const QString named = name.trimmed();
    if (named.isEmpty() || readStudy(folder, error).setup.material(named)) {
        if (error)
            *error = named.isEmpty() ? QString("a material needs a name") : QString("there is a material named %1 already").arg(named);
        return false;
    }
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study, setup = root.value("setup").toObject(), materials = setup.value("materials").toObject();
            materials[named] = QJsonObject{{"ceramic", ceramic}};
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        },
        error);
}

QString poleSolids(const QString &folder, const QString &group, const std::vector<int> &solids, const std::array<double, 3> &along,
                   const QString &direction, QString *error)
{
    const Study before = readStudy(folder, error);
    if (!isPiezo(before.setup) || solids.empty()) {
        if (error)
            *error = solids.empty() ? "no solids to pole" : "only a piezoelectric step has poled solids";
        return {};
    }
    const std::set<int> these(solids.begin(), solids.end());
    QString in = group;
    for (const Group &g : before.setup.groups)
        if (g.faces.empty() && std::set<int>(g.solids.begin(), g.solids.end()) == these)
            in = g.name;
    const bool make = !before.setup.group(in);
    if (make && !addGroup(folder, Group{in, {}, solids, {}}, error))
        return {};
    QJsonObject entry{{"group", in}, {"along", QJsonObject{{"x", along[0]}, {"y", along[1]}, {"z", along[2]}}}};
    if (!direction.isEmpty())
        entry["direction"] = direction;
    QString key;
    const std::vector<Poling> &now = before.setup.steps.front().poling;
    for (size_t k = 0; k < now.size(); ++k)
        if (const Group *g = before.setup.group(now[k].group); g && std::set<int>(g->solids.begin(), g->solids.end()) == these)
            key = QString("poling:0:%1").arg(k);
    key = key.isEmpty() ? addItem(folder, "step:0", entry, error) : replaceItem(folder, key, entry, error);
    if (key.isEmpty() && make)
        deleteGroup(folder, in, nullptr);  // as it was
    return key;
}

bool addFoamMaterial(const QString &folder, const QString &name, const std::vector<FoamTerm> &terms,
                     QString *error, const QString &curve, const FoamFit *fit)
{
    const QString named = name.trimmed();
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (named.isEmpty())
        return refuse("a material needs a name");
    const Study before = readStudy(folder, error);
    if (before.setup.material(named))
        return refuse(QString("there is a material named %1 already").arg(named));
    QString kept;
    if (fit && !keepCard(folder, curve, &kept, error, true))
        return false;
    // The terms are checked as the study is read (rewriteStudy).
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject materials = setup.value("materials").toObject();
            QJsonArray list;
            for (const FoamTerm &t : terms)
                list.append(QJsonObject{{"mu", t.mu}, {"alpha", t.alpha}, {"nu", t.nu}});
            QJsonObject foam{{"hyperfoam", list}};
            if (!kept.isEmpty())
                foam["fitted to"] = QJsonObject{{"file", kept}, {"how", foamFitWords(*fit)}, {"pressed by", 1 - fit->least}, {"pulled by", fit->most - 1}};
            materials[named] = foam;
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        },
        error);
}

namespace {

// The study with its materials and who has which changed by `change`, which
// says why not in what it returns.
bool withMaterials(const QString &folder, const std::function<QString(QJsonObject &materials, QJsonObject &assign)> &change, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study, setup = root.value("setup").toObject();
            QJsonObject materials = setup.value("materials").toObject(), assign = setup.value("assign").toObject();
            if (const QString why = change(materials, assign); !why.isEmpty()) {
                if (e)
                    *e = why;
                return QJsonObject();
            }
            setup["materials"] = materials;
            setup["assign"] = assign;
            root["setup"] = setup;
            return root;
        },
        error);
}

} // namespace

bool renameMaterial(const QString &folder, const QString &from, const QString &to, QString *error)
{
    const QString named = to.trimmed();
    return withMaterials(
        folder,
        [&](QJsonObject &materials, QJsonObject &assign) {
            if (!materials.contains(from))
                return QString("there is no material named %1").arg(from);
            if (named.isEmpty())
                return QString("a material needs a name");
            if (named != from && materials.contains(named))
                return QString("there is a material named %1 already").arg(named);
            materials[named] = materials.take(from);
            for (const QString &group : assign.keys())
                if (assign[group].toString() == from)
                    assign[group] = named;
            return QString();
        },
        error);
}

bool deleteMaterial(const QString &folder, const QString &name, QString *error, QStringList *from)
{
    return withMaterials(
        folder,
        [&](QJsonObject &materials, QJsonObject &assign) {
            if (!materials.contains(name))
                return QString("there is no material named %1").arg(name);
            materials.remove(name);
            for (const QString &group : assign.keys())
                if (assign[group].toString() == name) {
                    assign.remove(group);
                    if (from)
                        *from << group;
                }
            return QString();
        },
        error);
}

bool assignMaterial(const QString &folder, const QString &group, const QString &material, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            const QJsonObject groups = setup.value("groups").toObject();
            if (!groups.contains(group))
                return fail(QString("there is no group named %1").arg(group));
            if (groups.value(group).toObject()["solids"].toArray().isEmpty())
                return fail(QString("group %1 holds no solids").arg(group));
            if (!setup.value("materials").toObject().contains(material))
                return fail(QString("there is no material named %1").arg(material));
            QJsonObject assign = setup.value("assign").toObject();
            assign[group] = material;
            setup["assign"] = assign;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool signGroup(const QString &folder, const QString &name, const std::map<int, FaceSignature> &signatures,
               QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject groups = setup.value("groups").toObject();
            if (!groups.contains(name)) {
                if (e)
                    *e = QString("there is no group named %1").arg(name);
                return QJsonObject();
            }
            QJsonObject group = groups.value(name).toObject();
            QJsonObject signed_;
            for (const QJsonValue &f : group.value("faces").toArray())
                if (const auto at = signatures.find(f.toInt()); at != signatures.end())
                    signed_[QString::number(f.toInt())] = faceSignatureJson(at->second);
            if (signed_.isEmpty())
                group.remove("signatures");
            else
                group["signatures"] = signed_;
            groups[name] = group;
            setup["groups"] = groups;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool replaceGeometry(const QString &folder, const QString &geometry, QString *error)
{
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const QFileInfo part(geometry);
    const QString suffix = part.suffix().toLower();
    if (!part.isFile())
        return refuse("cannot read " + geometry);
    if (suffix != "step" && suffix != "stp" && suffix != "brep" && suffix != "brp")
        return refuse(part.fileName() + " is not a geometry GridForge meshes (STEP or a FreeCAD .brep)");
    // Into inputs/: the same file is taken as it is; another of that name
    // goes beside it, numbered, so nothing is written over (tenet 10).
    const QDir dir(folder);
    if (!dir.mkpath("inputs"))
        return refuse("cannot make " + dir.filePath("inputs"));
    auto contents = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    const QByteArray bytes = contents(geometry);
    QString name = part.fileName();
    for (int n = 2; QFile::exists(dir.filePath("inputs/" + name)) && contents(dir.filePath("inputs/" + name)) != bytes; ++n)
        name = QString("%1-%2.%3").arg(part.completeBaseName()).arg(n).arg(part.suffix());
    if (!QFile::exists(dir.filePath("inputs/" + name)) && !QFile::copy(geometry, dir.filePath("inputs/" + name)))
        return refuse("cannot copy " + geometry + " into " + dir.filePath("inputs"));
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study;
            QJsonArray steps = root.value("steps").toArray();
            // The input the mesh takes its geometry from.
            QString id;
            for (const QJsonValue &v : steps) {
                const QJsonObject s = v.toObject();
                if (s.value("kind").toString() != "mesh")
                    continue;
                const QJsonValue link = s.value("inputs").toObject()["geometry"];
                id = (link.isArray() ? link.toArray().at(0).toString() : link.toString()).section('.', 0, 0);
                break;
            }
            for (int i = 0; i < steps.size(); ++i) {
                QJsonObject s = steps[i].toObject();
                if (s.value("id").toString() == id && s.value("kind").toString() == "input") {
                    s["file"] = "inputs/" + name;
                    steps[i] = s;
                    root["steps"] = steps;
                    return root;
                }
            }
            if (e)
                *e = "the study's mesh takes its geometry from no input";
            return QJsonObject();
        },
        error);
}

bool moveGroupFaces(const QString &folder, const QString &name, const std::map<int, int> &moved, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject groups = setup.value("groups").toObject();
            if (!groups.contains(name))
                return fail(QString("there is no group named %1").arg(name));
            QJsonObject group = groups.value(name).toObject();
            std::set<int> faces;
            for (const QJsonValue &f : group.value("faces").toArray())
                faces.insert(f.toInt());
            for (const auto &[from, to] : moved)
                if (!faces.count(from))
                    return fail(QString("group %1 has no face %2").arg(name).arg(from));
            for (const auto &[from, to] : moved)
                if (faces.count(to) && !moved.count(to))
                    return fail(QString("face %1 is face %2 now, and face %2 of the group is not found on this "
                                        "geometry: pick the group's faces anew")
                                    .arg(from)
                                    .arg(to));
            // Each face to its new number, its signature with it: the same
            // face, numbered anew.
            const QJsonObject was = group.value("signatures").toObject();
            QJsonObject signatures;
            std::set<int> now;
            for (int f : faces) {
                const auto at = moved.find(f);
                const int to = at == moved.end() ? f : at->second;
                now.insert(to);
                if (was.contains(QString::number(f)))
                    signatures[QString::number(to)] = was[QString::number(f)];
            }
            QJsonArray list;
            for (int f : now)
                list.append(f);
            group["faces"] = list;
            if (signatures.isEmpty())
                group.remove("signatures");
            else
                group["signatures"] = signatures;
            groups[name] = group;
            setup["groups"] = groups;
            root["setup"] = setup;
            return root;
        },
        error);
}

bool addFaceGroup(const QString &folder, const QString &name, const std::vector<int> &faces, QString *error,
                  const std::map<int, FaceSignature> &signatures)
{
    const QString named = name.trimmed();
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            if (named.isEmpty())
                return fail("a group needs a name");
            if (faces.empty())
                return fail("no faces picked");
            if (*std::min_element(faces.begin(), faces.end()) < 1)
                return fail("faces are numbered from 1");
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject groups = setup.value("groups").toObject();
            if (groups.contains(named))
                return fail(QString("there is a group named %1 already").arg(named));
            const std::set<int> once(faces.begin(), faces.end());
            QJsonArray list;
            for (int f : once)
                list.append(f);
            QJsonObject group{{"faces", list}};
            QJsonObject signed_;
            for (int f : once)
                if (const auto at = signatures.find(f); at != signatures.end())
                    signed_[QString::number(f)] = faceSignatureJson(at->second);
            if (!signed_.isEmpty())
                group["signatures"] = signed_;
            groups[named] = group;
            setup["groups"] = groups;
            root["setup"] = setup;
            return root;
        },
        error);
}

namespace {

// Each support and load that names a group, as where it is said to be
// ("the supports", "step Pull's displacement"), with a way to rename it.
// Walks setup.supports and each step's supports and loads. (The material
// assignment names groups as its keys; renameGroup and deleteGroup see to
// it themselves.)
void eachUse(QJsonObject &setup, const QString &group,
             const std::function<void(const QString &where, QJsonObject &item)> &use)
{
    if (!setup.contains("supports") && !setup.contains("steps"))
        return;
    QJsonArray supports = setup.value("supports").toArray();
    for (int i = 0; i < supports.size(); ++i) {
        QJsonObject o = supports[i].toObject();
        if (o.value("group").toString() == group) {
            use("the supports", o);
            supports[i] = o;
        }
    }
    if (setup.contains("supports"))
        setup["supports"] = supports;
    QJsonArray steps = setup.value("steps").toArray();
    for (int i = 0; i < steps.size(); ++i) {
        QJsonObject step = steps[i].toObject();
        const QString name = step.value("name").toString();
        for (const char *list : {"supports", "loads", "inlets", "outlets", "symmetry", "potentials", "openings", "poling", "moving"}) {
            QJsonArray items = step.value(list).toArray();
            for (int k = 0; k < items.size(); ++k) {
                QJsonObject o = items[k].toObject();
                if (o.value("group").toString() != group)
                    continue;
                QString what = QString(list) == "moving" ? "moving parts" : list;
                for (const char *kind : {"displacement", "force", "moment", "pressure", "gravity", "spin", "bolt", "unbalance"})
                    if (QString(list) == "loads" && o.contains(kind))
                        what = kind;
                use(QString("step %1's %2").arg(name, what), o);
                items[k] = o;
            }
            if (step.contains(list))
                step[list] = items;
        }
        steps[i] = step;
    }
    setup["steps"] = steps;
}

} // namespace

// The GridForge mesh step's "refine" (study spec 2.1), each group in it
// to `change` (which may rename or drop it), written back; an empty one
// taken out.
static void eachRefine(QJsonObject &root, const std::function<void(QJsonObject &refine)> &change)
{
    QJsonArray steps = root.value("steps").toArray();
    for (int i = 0; i < steps.size(); ++i) {
        QJsonObject step = steps[i].toObject();
        if (step.value("kind").toString() != "mesh"
            || (step.value("by").toString() != "gridforge" && step.value("by").toObject()["toolkit"].toString() != "gmsh"))
            continue;
        QJsonObject parameters = step.value("parameters").toObject();
        QJsonObject refine = parameters.value("refine").toObject();
        change(refine);
        if (refine.isEmpty())
            parameters.remove("refine");
        else
            parameters["refine"] = refine;
        step["parameters"] = parameters;
        steps[i] = step;
    }
    root["steps"] = steps;
}

// The mesh steps' wall layers: `change` given the names they go on.
static void eachLayers(QJsonObject &root, const std::function<void(QJsonArray &on)> &change)
{
    QJsonArray steps = root.value("steps").toArray();
    for (int i = 0; i < steps.size(); ++i) {
        QJsonObject step = steps[i].toObject(), parameters = step.value("parameters").toObject();
        QJsonObject layers = parameters.value("layers").toObject();
        if (step.value("kind").toString() != "mesh" || !layers.contains("on"))
            continue;
        QJsonArray on = layers.value("on").toArray();
        change(on);
        layers["on"] = on;
        parameters["layers"] = layers;
        step["parameters"] = parameters;
        steps[i] = step;
    }
    root["steps"] = steps;
}

bool renameGroup(const QString &folder, const QString &from, const QString &to, QString *error)
{
    const QString named = to.trimmed();
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject groups = setup.value("groups").toObject();
            if (!groups.contains(from))
                return fail(QString("there is no group named %1").arg(from));
            if (named.isEmpty())
                return fail("a group needs a name");
            if (named != from && groups.contains(named))
                return fail(QString("there is a group named %1 already").arg(named));
            groups[named] = groups.take(from);
            setup["groups"] = groups;
            QJsonObject assign = setup.value("assign").toObject();
            if (assign.contains(from)) {
                assign[named] = assign.take(from);
                setup["assign"] = assign;
            }
            for (const char *key : {"orientations", "mapped"})
                if (QJsonObject lies = setup.value(key).toObject(); lies.contains(from)) {
                    lies[named] = lies.take(from);
                    setup[key] = lies;
                }
            eachUse(setup, from, [&](const QString &, QJsonObject &item) { item["group"] = named; });
            if (setup.contains("contact")) {
                QJsonArray pairs = setup.value("contact").toArray();
                for (int i = 0; i < pairs.size(); ++i) {
                    QJsonObject pair = pairs[i].toObject();
                    QJsonArray between = pair.value("between").toArray();
                    for (int k = 0; k < between.size(); ++k)
                        if (between[k].toString() == from)
                            between[k] = named;
                    pair["between"] = between;
                    pairs[i] = pair;
                }
                setup["contact"] = pairs;
            }
            root["setup"] = setup;
            eachRefine(root, [&](QJsonObject &refine) {
                if (refine.contains(from))
                    refine[named] = refine.take(from);
            });
            eachLayers(root, [&](QJsonArray &on) {
                for (int k = 0; k < on.size(); ++k)
                    if (on[k].toString() == from)
                        on[k] = named;
            });
            // A comparison's force acts on a group too.
            QJsonArray steps = root.value("steps").toArray();
            for (int i = 0; i < steps.size(); ++i) {
                QJsonObject step = steps[i].toObject();
                QJsonObject parameters = step.value("parameters").toObject();
                if (step.value("kind").toString() != "compare")
                    continue;
                for (const char *of : {"forceOn", "seenOn"})
                    if (parameters.value(of).toString() == from)
                        parameters[of] = named;
                if (QJsonArray mirrors = parameters.value("mirrors").toArray(); mirrors.contains(from)) {
                    for (int k = 0; k < mirrors.size(); ++k)
                        if (mirrors[k].toString() == from)
                            mirrors[k] = named;
                    parameters["mirrors"] = mirrors;
                }
                step["parameters"] = parameters;
                steps[i] = step;
            }
            root["steps"] = steps;
            return root;
        },
        error);
}

bool deleteGroup(const QString &folder, const QString &name, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject groups = setup.value("groups").toObject();
            if (!groups.contains(name))
                return fail(QString("there is no group named %1").arg(name));
            QString usedBy = setup.value("assign").toObject().contains(name) ? QString("the material assignment") : QString();
            QJsonObject probe = setup;
            QJsonObject probeRoot = root;
            eachUse(probe, name, [&](const QString &where, QJsonObject &) {
                if (usedBy.isEmpty())
                    usedBy = where;
            });
            eachRefine(probeRoot, [&](QJsonObject &refine) {
                if (usedBy.isEmpty() && refine.contains(name))
                    usedBy = "the mesh's finer size";
            });
            eachLayers(probeRoot, [&](QJsonArray &on) {
                if (usedBy.isEmpty() && on.contains(name))
                    usedBy = "the mesh's wall layers";
            });
            const QJsonArray pairs = setup.value("contact").toArray();
            for (int i = 0; usedBy.isEmpty() && i < pairs.size(); ++i)
                if (pairs[i].toObject()["between"].toArray().contains(name))
                    usedBy = QString("contact %1").arg(i + 1);
            for (const QJsonValue &v : root.value("steps").toArray()) {
                const QJsonObject step = v.toObject();
                const QJsonObject p = step.value("parameters").toObject();
                if (usedBy.isEmpty() && step.value("kind").toString() == "compare"
                    && (p.value("forceOn").toString() == name || p.value("seenOn").toString() == name || p.value("mirrors").toArray().contains(name)))
                    usedBy = QString("comparison %1").arg(step.value("id").toString());
            }
            if (!usedBy.isEmpty())
                return fail(QString("%1 is used by %2; take that out first").arg(name, usedBy));
            groups.remove(name);
            setup["groups"] = groups;
            for (const char *key : {"orientations", "mapped"})
                if (QJsonObject lies = setup.value(key).toObject(); lies.contains(name)) {
                    lies.remove(name);
                    setup[key] = lies;
                }
            root["setup"] = setup;
            return root;
        },
        error);
}

namespace {

// Where an item lives in "setup": a list ("supports" or "loads") at the
// start (step -1, supports only) or in a step, and its place in it.
struct Slot {
    int step = -1;
    QString list;
    int index = -1;
};

std::optional<Slot> slotOf(const QString &key)
{
    const QStringList p = partsOf(key);
    if (p.value(0) == "support" && p.size() == 2)
        return Slot{-1, "supports", p[1].toInt()};
    if (p.value(0) == "support" && p.size() == 3)
        return Slot{p[1].toInt(), "supports", p[2].toInt()};
    if (p.value(0) == "load" && p.size() == 3)
        return Slot{p[1].toInt(), "loads", p[2].toInt()};
    // A flow step's (study spec 4.10).
    for (const char *list : {"inlet", "outlet", "symmetry"})
        if (p.value(0) == list && p.size() == 3)
            return Slot{p[1].toInt(), p[0] == "symmetry" ? QString("symmetry") : p[0] + "s", p[2].toInt()};
    if (p.value(0) == "potential" && p.size() == 3)
        return Slot{p[1].toInt(), "potentials", p[2].toInt()};
    if (p.value(0) == "opening" && p.size() == 3)
        return Slot{p[1].toInt(), "openings", p[2].toInt()};
    if (p.value(0) == "poling" && p.size() == 3)
        return Slot{p[1].toInt(), "poling", p[2].toInt()};
    return std::nullopt;
}

QString keyOf(const Slot &s)
{
    if (s.step < 0)
        return QString("support:%1").arg(s.index);
    const QString kind = s.list == "loads"      ? QString("load")
                         : s.list == "inlets"   ? QString("inlet")
                         : s.list == "outlets"  ? QString("outlet")
                         : s.list == "symmetry" ? QString("symmetry")
                         : s.list == "potentials" ? QString("potential")
                         : s.list == "openings" ? QString("opening")
                         : s.list == "poling"   ? QString("poling")
                                                  : QString("support");
    return QString("%1:%2:%3").arg(kind).arg(s.step).arg(s.index);
}

QJsonArray listAt(const QJsonObject &setup, const Slot &s)
{
    if (s.step < 0)
        return setup.value("supports").toArray();
    return setup.value("steps").toArray().at(s.step).toObject()[s.list].toArray();
}

void setListAt(QJsonObject &setup, const Slot &s, const QJsonArray &list)
{
    if (s.step < 0) {
        setup["supports"] = list;
        return;
    }
    QJsonArray steps = setup.value("steps").toArray();
    QJsonObject step = steps[s.step].toObject();
    if (list.isEmpty())
        step.remove(s.list);
    else
        step[s.list] = list;
    steps[s.step] = step;
    setup["steps"] = steps;
}

bool exists(const QJsonObject &setup, const Slot &s)
{
    if (s.step >= setup.value("steps").toArray().size())
        return false;
    return s.index >= 0 && s.index < listAt(setup, s).size();
}

// Which list of a place an entry goes in, or empty with *error. In a
// flow step: an inlet has a speed or a total pressure, an outlet a pressure, a plane of
// symmetry only its group; a support or a load is refused there.
QString listFor(const QJsonObject &entry, int step, QString *error, const QString &kind)
{
    const bool current = kind == kElectricCurrent || kind == kMagneticField;
    if (kind == kElectricField || current) {
        if (entry.contains("potential") || (current && entry.contains("current")))
            return "potentials";
        if (error)
            *error = QString("%1 step takes potentials%2, not supports or loads").arg(withArticle(kind), current ? " and a current" : "");
        return {};
    }
    if (kind == kPiezo || kind == kPiezoResonance) {
        if (entry.contains("along"))
            return "poling";
        if (entry.contains("potential") || entry.contains("unconnected"))
            return "potentials";
        if (kind == kPiezo && (entry.contains("force") || entry.contains("pressure")))
            return "loads";
        if (error)
            *error = kind == kPiezo ? "a piezoelectric step takes electrodes, polings, forces and pressures; what holds the part holds from the start, in every step"
                                    : "a piezoelectric resonance step takes electrodes and polings; what holds the part holds from the start, in every step";
        return {};
    }
    if (kind == kAcousticResonance) {
        if (entry.size() == 1 && entry.contains("group"))
            return "openings";
        if (error)
            *error = "an acoustic resonance step takes openings, not supports or loads";
        return {};
    }
    if (kind == "flow") {
        if (entry.contains("speed") || entry.contains("total pressure"))
            return "inlets";
        if (entry.contains("pressure") && entry.size() == 2)
            return "outlets";
        if (entry.size() == 1 && entry.contains("group"))
            return "symmetry";
        if (error)
            *error = "a flow step takes inlets, outlets and planes of symmetry, not supports or loads";
        return {};
    }
    const bool support = entry.contains("fixed") || entry.contains("symmetry") || entry.contains("elastic");
    if (step >= 0)
        return support ? "supports" : "loads";
    for (const char *load : {"force", "moment", "pressure", "gravity", "spin", "bolt", "unbalance", "potential", "current"})
        if (entry.contains(load)) {
            if (error)
                *error = QString(QString(load) == "unbalance" ? "an %1 is given in a step, not among the supports" : "a %1 is given in a step, not among the supports").arg(load);
            return {};
        }
    return "supports";
}

// The kind of the setup's step `step`; empty for what holds in every step.
QString kindOf(const QJsonObject &setup, int step)
{
    return step >= 0 ? setup.value("steps").toArray().at(step).toObject()["kind"].toString() : QString();
}

// The study with `change` made to its "setup".
QJsonObject withSetup(const QJsonObject &study, const std::function<bool(QJsonObject &)> &change)
{
    QJsonObject root = study;
    QJsonObject setup = root.value("setup").toObject();
    if (!change(setup))
        return {};
    root["setup"] = setup;
    return root;
}

} // namespace

QString addItem(const QString &folder, const QString &place, const QJsonObject &entry, QString *error)
{
    QString key;
    const bool done = rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            return withSetup(study, [&](QJsonObject &setup) {
                Slot s;
                if (place.startsWith("step:")) {
                    s.step = place.section(':', 1).toInt();
                    if (s.step < 0 || s.step >= setup.value("steps").toArray().size()) {
                        if (e)
                            *e = QString("there is no step %1").arg(s.step + 1);
                        return false;
                    }
                } else if (place != "supports") {
                    if (e)
                        *e = "no place called " + place;
                    return false;
                }
                s.list = listFor(entry, s.step, e, kindOf(setup, s.step));
                if (s.list.isEmpty())
                    return false;
                QJsonArray list = listAt(setup, s);
                s.index = list.size();
                list.append(entry);
                setListAt(setup, s, list);
                key = keyOf(s);
                return true;
            });
        },
        error);
    return done ? key : QString();
}

QString replaceItem(const QString &folder, const QString &key, const QJsonObject &entry, QString *error)
{
    QString now;
    const bool done = rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            return withSetup(study, [&](QJsonObject &setup) {
                const std::optional<Slot> s = slotOf(key);
                if (!s || !exists(setup, *s)) {
                    if (e)
                        *e = "nothing at " + key;
                    return false;
                }
                Slot to = *s;
                to.list = listFor(entry, s->step, e, kindOf(setup, s->step));
                if (to.list.isEmpty())
                    return false;
                QJsonArray list = listAt(setup, *s);
                if (to.list == s->list) {
                    list[s->index] = entry;
                    setListAt(setup, *s, list);
                } else {
                    list.removeAt(s->index);
                    setListAt(setup, *s, list);
                    QJsonArray other = listAt(setup, to);
                    to.index = other.size();
                    other.append(entry);
                    setListAt(setup, to, other);
                }
                now = keyOf(to);
                return true;
            });
        },
        error);
    return done ? now : QString();
}

bool removeItem(const QString &folder, const QString &key, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            return withSetup(study, [&](QJsonObject &setup) {
                const std::optional<Slot> s = slotOf(key);
                if (!s || !exists(setup, *s)) {
                    if (e)
                        *e = "nothing at " + key;
                    return false;
                }
                QJsonArray list = listAt(setup, *s);
                list.removeAt(s->index);
                setListAt(setup, *s, list);
                return true;
            });
        },
        error);
}

QJsonObject itemEntry(const QJsonObject &setup, const QString &key)
{
    const std::optional<Slot> s = slotOf(key);
    if (!s || !exists(setup, *s))
        return {};
    return listAt(setup, *s).at(s->index).toObject();
}

bool setFluidInside(const QString &folder, int wet, const std::vector<int> &openings, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            QJsonObject root = study;
            if (wet != 0 && openings.empty())
                return fail("the fluid inside needs a face it touches and the flat faces around its openings");
            const QJsonObject groups = root.value("setup").toObject()["groups"].toObject();
            QStringList onFaces;
            for (const QString &name : groups.keys())
                if (groups[name].toObject().contains("faces"))
                    onFaces << name;
            if (!onFaces.isEmpty())
                return fail(QString("the fluid's faces are numbered apart from the part's, and %1 would come to lie on "
                                    "other faces: delete %2 first, and make %2 again after")
                                .arg((onFaces.size() == 1 ? "group " : "groups ") + onFaces.join(", "),
                                     onFaces.size() == 1 ? "it" : "them"));
            QJsonArray steps = root.value("steps").toArray();
            bool found = false;
            for (int i = 0; i < steps.size(); ++i) {
                QJsonObject step = steps[i].toObject();
                if (step.value("kind").toString() != "mesh" || step.value("by").toString() != "gridforge")
                    continue;
                QJsonObject parameters = step.value("parameters").toObject();
                if (wet == 0) {
                    parameters.remove("inside");
                } else {
                    if (parameters.contains("around"))
                        return fail("the fluid is inside the part or around it, not both");
                    if (parameters.value("apart").toBool())
                        return fail("the fluid inside the part takes its solids joined, not kept apart");
                    QJsonArray at;
                    for (int f : openings)
                        at.append(f);
                    parameters["inside"] = QJsonObject{{"wet", wet}, {"openings", at}};
                }
                step["parameters"] = parameters;
                steps[i] = step;
                found = true;
            }
            if (!found)
                return fail("the study has no GridForge mesh step");
            root["steps"] = steps;
            return root;
        },
        error);
}

bool setFinerMesh(const QString &folder, const QString &group, double size, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            QJsonObject root = study;
            const QJsonObject g = root.value("setup").toObject()["groups"].toObject()[group].toObject();
            if (!root.value("setup").toObject()["groups"].toObject().contains(group))
                return fail(QString("there is no group named %1").arg(group));
            if (!g.contains("faces"))
                return fail(QString("%1 is solids; a finer mesh is set on faces").arg(group));
            if (!(size >= 0))
                return fail("a size is above 0 (0 takes it out)");
            bool found = false;
            eachRefine(root, [&](QJsonObject &refine) {
                found = true;
                if (size > 0)
                    refine[group] = size;
                else
                    refine.remove(group);
            });
            if (!found)
                return fail("the study has no GridForge mesh step");
            return root;
        },
        error);
}

namespace {

// A face group's name checked for a comparison's force, and the share.
QString comparisonFault(const QJsonObject &root, const QString &forceOn, int modelShare)
{
    const QJsonObject groups = root.value("setup").toObject()["groups"].toObject();
    if (!groups.contains(forceOn))
        return QString("there is no group named %1").arg(forceOn);
    if (!groups[forceOn].toObject().contains("faces"))
        return QString("the force acts on a group of faces; %1 is solids").arg(forceOn);
    if (modelShare < 1)
        return "the model's share is 1 or more (a quarter by symmetry: 4)";
    return {};
}

QJsonObject comparisonParameters(const QString &forceOn, const std::array<double, 3> &from,
                                 const std::array<double, 3> &to, int modelShare)
{
    return {{"forceOn", forceOn},
            {"gauge", QJsonArray{QJsonArray{from[0], from[1], from[2]}, QJsonArray{to[0], to[1], to[2]}}},
            {"modelShare", modelShare}};
}

// An id not yet used: base, then base-2, base-3, ...
QString freeId(const QJsonArray &steps, const QString &base)
{
    auto used = [&](const QString &id) {
        for (const QJsonValue &v : steps)
            if (v.toObject()["id"].toString() == id)
                return true;
        return false;
    };
    QString id = base;
    for (int n = 2; used(id); ++n)
        id = QString("%1-%2").arg(base).arg(n);
    return id;
}

} // namespace

namespace {

// A test's file brought into the study and compared with its first solve:
// the input step and the compare step, whose parameters `asked` gives (none
// with *e: refused). *id is the compare step's.
bool keepComparison(const QString &folder, const QString &file,
                    const std::function<QJsonObject(const QJsonObject &study, QString *e)> &asked, QString *id, QString *error)
{
    const QFileInfo source(file);
    if (!source.isFile()) {
        if (error)
            *error = "no file " + file;
        return false;
    }
    // Brought into the study (spec 1: the folder is the whole study),
    // unless it is there already.
    const QDir dir(folder);
    const QString kept = "inputs/" + source.fileName();
    const QString target = dir.filePath(kept);
    bool copied = false;
    if (QFileInfo(target).canonicalFilePath() != source.canonicalFilePath()) {
        if (QFile::exists(target)) {
            // The same one brought in before is used again; another one
            // under the same name is not put over it.
            QFile a(file), b(target);
            if (!a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly) || a.readAll() != b.readAll()) {
                if (error)
                    *error = QString("%1 holds another test already").arg(kept);
                return false;
            }
        } else if (!dir.mkpath("inputs") || !QFile::copy(file, target)) {
            if (error)
                *error = "cannot copy " + file + " into " + dir.filePath("inputs");
            return false;
        } else {
            copied = true;
        }
    }
    const bool done = rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            const QJsonObject parameters = asked(study, e);
            if (parameters.isEmpty())
                return QJsonObject();
            QJsonObject root = study;
            QJsonArray steps = root.value("steps").toArray();
            QString solve;
            for (const QJsonValue &v : steps)
                if (solve.isEmpty() && v.toObject()["kind"].toString() == "solve")
                    solve = v.toObject()["id"].toString();
            if (solve.isEmpty()) {
                if (e)
                    *e = "the study has no solve step to compare with";
                return QJsonObject();
            }
            const QString test = freeId(steps, "test");
            steps.append(QJsonObject{{"id", test}, {"kind", "input"}, {"file", kept}});
            *id = freeId(steps, "compare");
            steps.append(QJsonObject{{"id", *id},
                                     {"kind", "compare"},
                                     {"by", "gridforge"},
                                     {"inputs", QJsonObject{{"results", solve + ".results"}, {"measured", test + ".file"}}},
                                     {"parameters", parameters}});
            root["steps"] = steps;
            return root;
        },
        error);
    if (!done && copied)
        QFile::remove(target);
    return done;
}

} // namespace

bool addComparison(const QString &folder, const QString &curve, const QString &forceOn,
                   const std::array<double, 3> &from, const std::array<double, 3> &to, int modelShare, QString *id,
                   QString *error)
{
    // Read where the curve came from: TenSense's results are not copied.
    const std::optional<double> zero = tenSenseStrainZero(curve);
    return keepComparison(
        folder, curve,
        [&](const QJsonObject &study, QString *e) {
            if (const QString why = comparisonFault(study, forceOn, modelShare); !why.isEmpty()) {
                if (e)
                    *e = why;
                return QJsonObject();
            }
            QJsonObject parameters = comparisonParameters(forceOn, from, to, modelShare);
            if (zero)
                parameters["strainZero"] = *zero;
            return parameters;
        },
        id, error);
}

bool addFieldComparison(const QString &folder, const QString &field, const QJsonObject &parameters, QString *id, QString *error)
{
    return keepComparison(folder, field, [&](const QJsonObject &, QString *) { return parameters; }, id, error);
}

bool setFieldComparison(const QString &folder, const QString &id, const QJsonObject &parameters, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study;
            QJsonArray steps = root.value("steps").toArray();
            for (int i = 0; i < steps.size(); ++i) {
                QJsonObject step = steps[i].toObject();
                if (step.value("id").toString() != id || step.value("kind").toString() != "compare")
                    continue;
                step["parameters"] = parameters;
                steps[i] = step;
                root["steps"] = steps;
                return root;
            }
            if (e)
                *e = QString("there is no comparison %1").arg(id);
            return QJsonObject();
        },
        error);
}

bool setComparison(const QString &folder, const QString &id, const QString &forceOn,
                   const std::array<double, 3> &from, const std::array<double, 3> &to, int modelShare,
                   QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            if (const QString why = comparisonFault(study, forceOn, modelShare); !why.isEmpty())
                return fail(why);
            QJsonObject root = study;
            QJsonArray steps = root.value("steps").toArray();
            for (int i = 0; i < steps.size(); ++i) {
                QJsonObject step = steps[i].toObject();
                if (step.value("id").toString() != id || step.value("kind").toString() != "compare")
                    continue;
                QJsonObject parameters = comparisonParameters(forceOn, from, to, modelShare);
                if (const QJsonValue zero = step.value("parameters").toObject().value("strainZero"); !zero.isUndefined())
                    parameters["strainZero"] = zero;  // the curve's, which stays
                step["parameters"] = parameters;
                steps[i] = step;
                root["steps"] = steps;
                return root;
            }
            return fail(QString("there is no comparison %1").arg(id));
        },
        error);
}

namespace {

// A step's input link as study spec 2.1 allows it: "step.output", or a
// list of them; the steps it names.
QStringList linkedSteps(const QJsonValue &link)
{
    QStringList out;
    if (link.isString())
        out << link.toString().section('.', 0, 0);
    for (const QJsonValue &l : link.toArray())
        out << l.toString().section('.', 0, 0);
    return out;
}

} // namespace

bool removeComparison(const QString &folder, const QString &id, QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study;
            QJsonArray steps = root.value("steps").toArray();
            QString input;
            for (int i = 0; i < steps.size(); ++i) {
                const QJsonObject step = steps[i].toObject();
                if (step.value("id").toString() == id && step.value("kind").toString() == "compare") {
                    input = linkedSteps(step.value("inputs").toObject().value("measured")).value(0);
                    steps.removeAt(i);
                    break;
                }
            }
            if (input.isEmpty()) {
                if (e)
                    *e = QString("there is no comparison %1").arg(id);
                return QJsonObject();
            }
            // Its input step too, unless another step still takes it.
            bool used = false;
            for (const QJsonValue &v : steps)
                for (const QJsonValue &link : v.toObject().value("inputs").toObject())
                    used = used || linkedSteps(link).contains(input);
            for (int i = 0; !used && i < steps.size(); ++i)
                if (steps[i].toObject()["id"].toString() == input) {
                    steps.removeAt(i);
                    break;
                }
            root["steps"] = steps;
            return root;
        },
        error);
}

} // namespace gf::core


namespace gf::core {

QString freeMaterialName(const Setup &setup, const QString &base)
{
    QString name = base.trimmed();
    for (int n = 2; setup.material(name); ++n)
        name = QString("%1 %2").arg(base.trimmed()).arg(n);
    return name;
}

QString groupOfEverySolid(const Setup &setup, int solids)
{
    for (const Group &g : setup.groups) {
        std::set<int> held(g.solids.begin(), g.solids.end());
        bool every = solids > 0 && static_cast<int>(held.size()) == solids;
        for (int k = 1; every && k <= solids; ++k)
            every = held.count(k) > 0;
        if (every)
            return g.name;
    }
    return {};
}

bool giveMaterial(const QString &folder, const QString &group, const QString &material, QString *note,
                  QString *error)
{
    QStringList moved;
    const bool done = rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            auto fail = [&](const QString &why) {
                if (e)
                    *e = why;
                return QJsonObject();
            };
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject groups = setup.value("groups").toObject();
            if (!groups.contains(group))
                return fail(QString("there is no group named %1").arg(group));
            auto solidsOf = [&](const QString &name) {
                std::set<int> out;
                for (const QJsonValue &v : groups.value(name).toObject()["solids"].toArray())
                    out.insert(v.toInt());
                return out;
            };
            const std::set<int> mine = solidsOf(group);
            if (mine.empty())
                return fail(QString("group %1 holds no solids").arg(group));
            if (!setup.value("materials").toObject().contains(material))
                return fail(QString("there is no material named %1").arg(material));
            QJsonObject assign = setup.value("assign").toObject();
            for (const QString &other : assign.keys()) {
                if (other == group)
                    continue;
                const std::set<int> theirs = solidsOf(other);
                bool shared = false;
                std::set<int> rest;
                for (int k : theirs)
                    if (mine.count(k))
                        shared = true;
                    else
                        rest.insert(k);
                if (!shared)
                    continue;
                const QString had = assign.value(other).toString();
                assign.remove(other);
                if (!rest.empty()) {
                    // Its other solids keep the material, in a group of their
                    // own: the one that holds just them, or a new one.
                    QString own;
                    for (const QString &name : groups.keys())
                        if (own.isEmpty() && solidsOf(name) == rest)
                            own = name;
                    if (own.isEmpty()) {
                        const QString base = QString("%1 without %2").arg(other, group);
                        own = base;
                        for (int n = 2; groups.contains(own); ++n)
                            own = QString("%1 (%2)").arg(base).arg(n);
                        QJsonArray list;
                        for (int k : rest)
                            list.append(k);
                        groups[own] = QJsonObject{{"solids", list}};
                        setup["groups"] = groups;
                    }
                    assign[own] = had;
                    // They lie as they did.
                    for (const char *key : {"orientations", "mapped"})
                        if (QJsonObject lies = setup.value(key).toObject(); lies.contains(other) && !lies.contains(own)) {
                            lies[own] = lies.value(other);
                            setup[key] = lies;
                        }
                }
                moved << QString("%1 (group %2)").arg(had, other);
            }
            const QString before = assign.value(group).toString();
            if (!before.isEmpty() && before != material)
                moved << QString("%1 (group %2)").arg(before, group);
            assign[group] = material;
            setup["assign"] = assign;
            root["setup"] = setup;
            return root;
        },
        error);
    if (note)
        *note = done && !moved.isEmpty() ? "moved from " + moved.join(", ") : QString();
    return done;
}

bool setMaterialCard(const QString &folder, const QString &name, const QString &card, QStringList *dropped,
                     QString *error, const QString &library, const QStringList &parents)
{
    QString readError;
    const Study before = readStudy(folder, &readError);
    if (!before.setup.material(name)) {
        if (error)
            *error = readError.isEmpty() ? QString("there is no material named %1").arg(name) : readError;
        return false;
    }
    QString kept;
    QJsonArray above;
    if (!keepCard(folder, card, &kept, error) || !keepParents(folder, parents, &above, error))
        return false;
    QStringList gone;
    const bool done = rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject materials = setup.value("materials").toObject();
            QJsonObject m = materials.value(name).toObject();
            gone = m.value("values").toObject().keys();
            m.remove("values");
            // The old card's curve or foam is the old material's too.
            for (const auto &[key, words] : {std::pair{"plastic", "plastic curve"}, std::pair{"hyperfoam", "foam terms"}})
                if (m.contains(key)) {
                    m.remove(key);
                    gone << words;
                }
            m["card"] = kept;
            nameParents(m, above);
            if (library.isEmpty())
                m.remove("library");
            else
                m["library"] = library;
            materials[name] = m;
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        },
        error);
    if (dropped)
        *dropped = done ? gone : QStringList();
    return done;
}

} // namespace gf::core

namespace gf::core {

namespace {

// The material `name`'s object in study.json changed by `change`; false
// with *error, the file kept, for no such material.
bool changeMaterial(const QString &folder, const QString &name, const std::function<void(QJsonObject &)> &change,
                    QString *error)
{
    return rewriteStudy(
        folder,
        [&](const QJsonObject &study, QString *e) {
            QJsonObject root = study;
            QJsonObject setup = root.value("setup").toObject();
            QJsonObject materials = setup.value("materials").toObject();
            if (!materials.contains(name)) {
                if (e)
                    *e = QString("there is no material named %1").arg(name);
                return QJsonObject();
            }
            QJsonObject m = materials.value(name).toObject();
            change(m);
            materials[name] = m;
            setup["materials"] = materials;
            root["setup"] = setup;
            return root;
        },
        error);
}

} // namespace

bool updateMaterialCard(const QString &folder, const QString &name, const QString &libraryCard, QString *kept,
                        QString *error, const QStringList &parents)
{
    QString readError;
    if (!readStudy(folder, &readError).setup.material(name)) {
        if (error)
            *error = readError.isEmpty() ? QString("there is no material named %1").arg(name) : readError;
        return false;
    }
    QString copy;
    QJsonArray above;
    if (!keepCard(folder, libraryCard, &copy, error, true) || !keepParents(folder, parents, &above, error))
        return false;
    const bool done = changeMaterial(folder, name, [&](QJsonObject &m) {
        m["card"] = copy;
        nameParents(m, above);
    }, error);
    if (kept)
        *kept = done ? copy : QString();
    return done;
}

bool unlinkMaterial(const QString &folder, const QString &name, QString *error)
{
    return changeMaterial(folder, name, [](QJsonObject &m) { m.remove("library"); }, error);
}

bool setMaterialPlastic(const QString &folder, const QString &name, const PlasticCurve &curve, QString *error)
{
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    QString readError;
    const Study study = readStudy(folder, &readError);
    const Material *m = study.setup.material(name);
    if (!m)
        return refuse(readError.isEmpty() ? QString("there is no material named %1").arg(name) : readError);
    if (!m->hyperfoam.empty())
        return refuse(QString("%1 is a hyperfoam; a hyperfoam takes no plastic curve").arg(name));
    if (m->strike)
        return refuse(QString("%1 yields by Johnson-Cook; blank its values first, a material yields by one of them").arg(name));
    const PlasticCheck check = checkPlasticCurve(curve.points);
    if (!check.problems.isEmpty())
        return refuse("the plastic curve: " + check.problems.join("; "));

    // As Job names the copy in a job: what a deck could take too
    QString base = name;
    for (QChar &c : base)
        if (!c.isLetterOrNumber() && c != '-' && c != '.')
            c = '_';
    const QByteArray bytes = writePlasticBlock(curve).toUtf8();
    const QDir dir(folder);
    QString kept;
    for (int n = 1;; ++n) {
        kept = n == 1 ? QString("inputs/%1-plastic.inp").arg(base) : QString("inputs/%1-plastic-%2.inp").arg(base).arg(n);
        QFile there(dir.filePath(kept));
        if (!there.exists())
            break;
        if (there.open(QIODevice::ReadOnly) && there.readAll() == bytes)
            return changeMaterial(folder, name, [&](QJsonObject &entry) { entry["plastic"] = kept; }, error);
    }
    if (!dir.mkpath("inputs") || !replaceFile(dir.filePath(kept), bytes, error))
        return false;
    if (changeMaterial(folder, name, [&](QJsonObject &entry) { entry["plastic"] = kept; }, error))
        return true;
    QFile::remove(dir.filePath(kept));  // nothing left of an edit refused
    return false;
}

bool setValueByTemperature(const QString &folder, const QString &name, const QString &key,
                           const std::vector<std::array<double, 2>> &celsius, QString *error)
{
    return changeMaterial(folder, name, [&](QJsonObject &m) {
        QJsonObject values = m.value("values").toObject();
        if (!celsius.empty()) {
            QJsonArray rows;
            for (const auto &[t, value] : celsius)
                rows.append(QJsonArray{toKelvin(t), value});
            values[key] = rows;
        } else if (const QJsonArray rows = values.value(key).toArray(); !rows.isEmpty()) {
            std::vector<std::array<double, 2>> was;
            for (const QJsonValue &row : rows)
                was.push_back({row.toArray().at(0).toDouble(), row.toArray().at(1).toDouble()});
            values[key] = valueAt(was, 293.15);
        }
        m["values"] = values;
    }, error);
}

bool removeMaterialPlastic(const QString &folder, const QString &name, QString *error)
{
    return changeMaterial(folder, name, [](QJsonObject &m) { m.remove("plastic"); }, error);
}

} // namespace gf::core
