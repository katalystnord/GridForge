#include "core/StudyOutline.h"

#include "core/MaterialCard.h"

#include <algorithm>
#include <QJsonArray>

#include <QFileInfo>

#include <cmath>
#include <map>

namespace gf::core {

namespace {

QString number(double x) { return QString::number(x, 'g', 12); }

struct UnitNames {
    QString length, force, stress, acceleration;
};

UnitNames unitsOf(Units u)
{
    if (u == Units::MetreNewtonSecond)
        return {"m", "N", "Pa", "m/s2"};
    return {"mm", "N", "MPa", "mm/s2"};
}

// "x 1.5, y 0, z 0" for the directions given.
// Heat's loads, in degrees Celsius for people (the files hold kelvin).
QString heatTitle(const Load &l)
{
    const QString where = l.group.isEmpty() ? QString("every solid") : l.group;
    return (l.kind == Load::Kind::Temperature ? "Temperature: "
            : l.kind == Load::Kind::HeatFlux  ? "Heat flux: "
            : l.kind == Load::Kind::Film      ? "Film: "
            : l.kind == Load::Kind::Radiation ? "Radiation: "
                                              : "Heat source: ")
           + where;
}

QString heatDetail(const Load &l, const UnitNames &u)
{
    const QString power = u.length == "mm" ? "mW" : "W", celsius = QString::fromUtf8("\u00b0C");
    // By a table: what it spans.
    auto shown = [](const ShareOverTime &table, double value, bool kelvin) {
        auto one = [kelvin](double v) { return number(kelvin ? toCelsius(v) : v); };
        const auto [least, most] = spanOf(table, value);
        return table.points.empty() ? one(value) : QString("%1 to %2 over time,").arg(one(least), one(most));
    };
    const QString temperature = shown(l.temperatures, l.temperature, true), heat = shown(l.heats, l.heat, false);
    if (l.kind == Load::Kind::Temperature)
        return temperature + " " + celsius;
    if (l.kind == Load::Kind::Film)
        return QString("%1 %2/(%3^2 K) to %4 %5")
            .arg(heat, power, u.length, temperature, celsius);
    if (l.kind == Load::Kind::Radiation) {
        if (l.closed)
            return QString("emissivity %1, closed cavity %2").arg(number(l.heat), l.cavity);
        if (!l.cavity.isEmpty())
            return QString("emissivity %1, cavity %2, open to %3 %4").arg(number(l.heat), l.cavity, temperature, celsius);
        return QString("emissivity %1, to %2 %3").arg(number(l.heat), temperature, celsius);
    }
    if (l.kind == Load::Kind::HeatFlux)
        return QString("%1 %2/%3^2 in").arg(heat, power, u.length);
    if (l.total)
        return QString("%1 %2 in all").arg(heat, power);
    return QString("%1 %2/%3^3").arg(heat, power, u.length);
}

QString components(const Movement &m)
{
    QStringList parts;
    if (m.x)
        parts << "x " + number(*m.x);
    if (m.y)
        parts << "y " + number(*m.y);
    if (m.z)
        parts << "z " + number(*m.z);
    return parts.join(", ");
}

QString polingWords(const Poling &p)
{
    if (p.direction)
        return (p.direction->from == Direction::From::Axis ? "along " : "") + directionText(*p.direction);
    Movement m;
    m.x = p.along[0], m.y = p.along[1], m.z = p.along[2];
    return "along " + components(m);
}

// A displacement or force as the user gave it: "2 mm along +z, others
// free", "50 N, inward normal of face 6", or by components as typed.
QString directed(const Movement &m, const std::optional<Direction> &d, const QString &unit, bool displacement)
{
    if (!d)
        return components(m) + " " + unit;
    const double x = m.x.value_or(0), y = m.y.value_or(0), z = m.z.value_or(0);
    QString text = number(std::sqrt(x * x + y * y + z * z)) + " " + unit;
    text += d->from == Direction::From::Normal ? ", " + directionText(*d)
            : d->from == Direction::From::Edge ? " " + directionText(*d)
                                               : " along " + directionText(*d);
    if (!displacement)
        return text;
    // The other directions: free, held, or as given.
    const int along = d->from == Direction::From::Axis ? d->axis
                      : std::abs(x) >= std::abs(y) && std::abs(x) >= std::abs(z) ? 0
                      : std::abs(y) >= std::abs(z) ? 1 : 2;
    const std::optional<double> parts[3] = {m.x, m.y, m.z};
    int held = 0, free = 0;
    Movement others;
    for (int i = 0; i < 3; ++i) {
        if (i == along)
            continue;
        held += parts[i] && *parts[i] == 0;
        free += !parts[i];
        (i == 0 ? others.x : i == 1 ? others.y : others.z) = parts[i];
    }
    if (free == 2)
        return text + ", others free";
    if (held == 2)
        return text + ", others held";
    return text + ", " + components(others);
}

// The point a force acts through, where it is not spread evenly.
QString throughWords(const Load &l)
{
    return l.at ? QString(", through x %1, y %2, z %3").arg(number((*l.at)[0]), number((*l.at)[1]), number((*l.at)[2])) : QString();
}

// "3000 rpm about (0, 0, 1) through (0, 0, 0)"
QString spinText(const Load &l)
{
    return QString("%1 rpm about (%2, %3, %4) through (%5, %6, %7)")
        .arg(number(l.rpm), number(l.vector.x.value_or(0)), number(l.vector.y.value_or(0)), number(l.vector.z.value_or(0)),
             number((*l.at)[0]), number((*l.at)[1]), number((*l.at)[2]));
}

// "500 N mm about +z"
QString momentText(const Load &l, const UnitNames &u)
{
    QString text = directed(l.vector, l.direction, l.kind == Load::Kind::Unbalance ? QString("g mm") : u.force + " " + u.length, false);
    text.replace(" along ", " about ");
    if (!l.direction)
        text += ", about each";
    return text;
}

QString numbers(const char *one, const char *many, const std::vector<int> &n)
{
    if (n.empty())
        return {};
    QStringList list;
    for (int k : n)
        list << QString::number(k);
    return QString("%1 %2").arg(n.size() == 1 ? one : many, list.join(", "));
}

QString toolkitName(const QString &id)
{
    if (id == "calculix")
        return "CalculiX";
    if (id == "openfoam")
        return "OpenFOAM";
    return id;
}

QString elasticText(const Support &s, const UnitNames &u)
{
    return QString("gives %1 %2 at 1 %3, across the faces%4")
        .arg(number(*s.elastic), u.stress, u.length,
             s.pushesOnly         ? QString(", which may lift off")
             : s.elasticAlong > 0 ? QString("; %1 along them").arg(number(s.elasticAlong))
                                  : QString());
}

OutlineItem support(const Support &s, const UnitNames &u, const QString &key)
{
    if (s.fixed)
        return {"Fixed: " + s.group, {}, "support", key, {}};
    if (s.symmetry)
        return {"Symmetry: " + s.group, {}, "support", key, {}};
    if (s.elastic)
        return {"Elastic: " + s.group, elasticText(s, u), "support", key, {}};
    return {"Displacement: " + s.group, components(s.displacement) + " " + u.length, "support", key, {}};
}

// A bolt's: more faces are more bolts (or a shank's halves: the run says).
QString boltText(const Load &l, const UnitNames &u)
{
    return QString("tightened to %1 %2, then held at that length").arg(number(l.force), u.force);
}

// An inlet's or a load's table over time; empty for none.
QString shareWords(const ShareOverTime &share, bool byFrequency = false)
{
    return share.points.empty() ? QString()
           : byFrequency        ? QString(", times a share given from %1 to %2 Hz").arg(number(share.points.front()[0]), number(share.points.back()[0]))
           : share.repeats      ? QString(", times a share that repeats every %1 s").arg(number(share.points.back()[0]))
                                : QString(", times a share given up to %1 s").arg(number(share.points.back()[0]));
}

// "damping 0.02, mode 3 0.05": the step's, and the modes with one of their own.
QString dampingWords(const AnalysisStep &st)
{
    if (st.dampingLaw)
        return "damping by mass and stiffness";
    QString text = "damping " + number(st.response ? st.response->damping : *st.damping);
    for (const auto &[mode, z] : st.dampingByMode)
        text += QString(", mode %1 %2").arg(mode).arg(number(z));
    return text;
}

// How far a shaking load comes behind the others; empty for not at all.
QString lagWords(const Load &l)
{
    return l.lag == 0 ? QString() : QString(", %1 degrees behind").arg(number(l.lag));
}

} // namespace

std::vector<OutlineItem> studyOutline(const Study &study)
{
    const Setup &setup = study.setup;
    const UnitNames u = unitsOf(setup.units);
    std::vector<OutlineItem> out;

    QStringList files;
    for (const StudyStep *s : study.stepsOf("input"))
        files << QFileInfo(s->file).fileName();
    out.push_back({"Geometry", files.join(", "), "geometry", "geometry", {}});
    // The checklist (window redesign, step 7): each set-up item done, or
    // what it still lacks.
    if (files.isEmpty())
        out.back().status = "missing", out.back().statusNote = "No geometry in the study";
    else
        out.back().status = "done";

    // Groups meshed finer (the GridForge mesh step's "refine"): group -> size.
    std::map<QString, double> finer;
    const std::vector<const StudyStep *> meshes = study.stepsOf("mesh");
    for (const StudyStep *m : meshes) {
        QString detail;
        if (m->by == "gridforge" || m->by == "gmsh") {
            detail = QString("%1, largest element %2 %3, %4")
                         .arg(m->by == "gmsh" ? "Gmsh" : "GridForge (Netgen)")
                         .arg(number(m->parameters["maxSize"].toDouble()), u.length,
                              m->parameters["order"].toInt() == 2 ? "quadratic" : "linear");
            if (m->parameters["elements"].toString() == "hexahedra")
                detail += ", hexahedra";
            const QJsonObject refine = m->parameters["refine"].toObject();
            if (!refine.isEmpty())
                detail += ", finer on " + refine.keys().join(", ");
            if (const QJsonObject layers = m->parameters["layers"].toObject(); !layers.isEmpty()) {
                QStringList on;
                for (const QJsonValue &v : layers["on"].toArray())
                    on << v.toString();
                detail += ", wall layers on " + on.join(", ");
            }
            if (const QJsonArray box = m->parameters["around"].toArray(); box.size() == 6)
                detail += QString(", the fluid around it, in the box %1, %2, %3 to %4, %5, %6 %7")
                              .arg(number(box[0].toDouble()), number(box[1].toDouble()), number(box[2].toDouble()),
                                   number(box[3].toDouble()), number(box[4].toDouble()), number(box[5].toDouble()),
                                   u.length);
            if (const QJsonObject inside = m->parameters["inside"].toObject(); !inside.isEmpty()) {
                const QJsonArray at = inside["openings"].toArray();
                QStringList rings;
                for (const QJsonValue &v : at)
                    rings << QString::number(v.toInt());
                detail += QString(", the fluid inside it, from face %1, closed at %2 %3")
                              .arg(inside["wet"].toInt())
                              .arg(rings.size() == 1 ? "face" : "faces", rings.join(", "));
            }
            if (const QString fv = m->parameters["finiteVolume"].toString(); fv == "dual")
                detail += ", its polyhedral dual as a finite-volume case";
            else if (fv == "cells")
                detail += ", its cells as a finite-volume case";
            if (m->parameters.contains("apart"))
                detail += m->parameters["apart"].toBool() ? ", solids kept apart" : ", solids joined";
            else if (!setup.contacts.empty())
                detail += ", solids kept apart for contact";
            for (auto it = refine.begin(); it != refine.end(); ++it)
                finer[it.key()] = it.value().toDouble();
        } else {
            detail = toolkitName(m->by);
        }
        // More than one: each named by its step, to be told apart.
        const QString title = meshes.size() > 1 ? "Mesh: " + m->id : QStringLiteral("Mesh");
        out.push_back({title, detail, "mesh", "mesh:" + m->id, {}});
    }

    QStringList unlaid;  // stiffer one way than another, and which way it lies not said
    OutlineItem materials{"Materials", {}, "materials", "materials", {}};
    bool anyPlastic = false;  // or a hyperfoam: either turns on large displacements
    for (const Material &m : setup.materials) {
        QStringList detail;
        detail << (!m.ceramic.isEmpty() ? "piezoelectric ceramic " + m.ceramic : m.card.isEmpty() ? QString("values in the study") : "card " + QFileInfo(m.card).fileName());
        if (byDirection(m, study.folder, setup.units)) {
            detail << "stiffness by direction";
            for (const auto &[group, given] : setup.assign)
                if (given == m.name && !setup.directions.count(group) && !setup.grainFromScan(group))
                    unlaid << QString("%1 lies in %2").arg(m.name, group);
        }
        if (!m.plastic.isEmpty()) {
            detail << "plastic";
            anyPlastic = true;
        }
        if (m.strike) {
            detail << "yields by Johnson-Cook";
            anyPlastic = true;
        }
        if (m.tears)
            detail << "tears";
        if (!m.hyperfoam.empty()) {
            detail << (m.hyperfoam.size() == 1 ? QString("hyperfoam of 1 term")
                                               : QString("hyperfoam of %1 terms").arg(m.hyperfoam.size()));
            if (!m.fittedTo.isEmpty())
                detail << "fitted to " + QFileInfo(m.fittedTo).fileName();
            anyPlastic = true;  // large displacements, as for a plastic material
        }
        materials.children.push_back({m.name, detail.join(", "), "material", "material:" + m.name, {}});
    }
    if (setup.assign.empty())
        materials.status = "missing", materials.statusNote = "No material is assigned to a solid yet";
    else if (!unlaid.isEmpty())
        materials.status = "missing", materials.statusNote = "Which way " + unlaid.join(", ") + " is not said yet";
    else
        materials.status = "done";
    out.push_back(materials);

    OutlineItem groups{"Groups", {}, "groups", "groups", {}};
    for (const Group &g : setup.groups) {
        QStringList detail;
        if (!g.faces.empty())
            detail << numbers("face", "faces", g.faces)
                          + (finer.count(g.name) ? QString(", meshed finer: %1 %2").arg(number(finer.at(g.name)), u.length)
                                                 : QString());
        if (!g.solids.empty())
            detail << numbers("solid", "solids", g.solids);
        groups.children.push_back({g.name, detail.join("; "), "group", "group:" + g.name, {}});
    }
    out.push_back(groups);

    // What holds the part: a support, in every step or in one, or a
    // displacement given in a step.
    const bool flow = !setup.steps.empty() && setup.steps.front().kind == "flow";
    const bool hot = !setup.steps.empty() && isHeat(setup.steps.front());
    // Temperatures alone need nothing held.
    const bool electric = isElectric(setup);
    const bool sound = isAcoustic(setup);
    const bool piezo = isPiezo(setup), rings = piezo && setup.steps.front().kind == kPiezoResonance;
    bool held = flow || electric || sound || (hot && setup.steps.front().kind == "heat") || !setup.supports.empty();
    for (const AnalysisStep &st : setup.steps) {
        held = held || !st.supports.empty();
        for (const Load &l : st.loads)
            held = held || l.kind == Load::Kind::Displacement;
    }
    if (!setup.supports.empty()) {
        OutlineItem supports{"Supports", "in every step", "supports", "supports", {}};
        for (size_t i = 0; i < setup.supports.size(); ++i)
            supports.children.push_back(support(setup.supports[i], u, QString("support:%1").arg(i)));
        supports.status = "done";
        out.push_back(supports);
    } else if (!held && !setup.steps.empty() && (rings || ofModes(setup.steps.back()))) {
        OutlineItem supports{"Supports", "none: it swings free", "supports", "supports", {}};
        supports.status = "done";
        out.push_back(supports);
    } else if (!held) {
        OutlineItem supports{"Supports", "none", "supports", "supports", {}};
        supports.status = "missing";
        supports.statusNote = "Nothing holds the part: add a support";
        out.push_back(supports);
    }

    if (!setup.contacts.empty()) {
        OutlineItem contact{"Contact", {}, "contacts", "contacts", {}};
        for (size_t i = 0; i < setup.contacts.size(); ++i) {
            const Contact &c = setup.contacts[i];
            QString detail = c.mortar ? (c.stiffness > 0 ? QString("mortar, %1 %2/%3").arg(number(c.stiffness), u.stress, u.length)
                                                                : QString("mortar, hard"))
                                   : c.tied && setup.steps.front().kind == kImpact ? QString("tied, joined node by node")
                                   : !(c.stiffness > 0) ? (setup.steps.front().kind == kImpact ? "face to face, as stiff as the parts are" + (c.friction ? ", friction " + number(*c.friction) : QString(", frictionless"))
                                                                               : QString("for heat alone"))
                                   : c.tied ? QString("face to face, tied, %1 %2/%3").arg(number(c.stiffness), u.stress, u.length)
                                          : QString("face to face, %1 %2/%3, %4")
                                                .arg(number(c.stiffness), u.stress, u.length,
                                                     c.friction ? "friction " + number(*c.friction) : QString("frictionless"));
            if (c.conductance)
                detail += QString(", passes %1 %2").arg(number(*c.conductance), conductanceUnit(setup.units));
            contact.children.push_back(
                {c.dependent + " against " + c.independent, detail, "contact", QString("contact:%1").arg(i), {}});
        }
        out.push_back(contact);
    }

    OutlineItem steps{"Steps", {}, "steps", "steps", {}};
    for (size_t i = 0; i < setup.steps.size(); ++i) {
        const AnalysisStep &st = setup.steps[i];
        QString detail = st.kind;
        if (st.kind == "flow")
            detail = (st.overTime ? QString("flow over %1 s, ").arg(number(st.overTime->duration)) : QString("steady flow, ")) + (st.turbulence.isEmpty() ? QString("laminar") : "turbulent, " + st.turbulence);
        else if (st.kind == "buckle")
            detail = (st.modes == 1 ? QString("buckling, 1 mode") : QString("buckling, %1 modes").arg(st.modes))
                     + (st.preload ? QString(", preloaded by the steps before") : QString());
        else if (st.kind == kAcousticResonance)
            detail = st.modes == 1 ? QString("acoustic resonance, the lowest") : QString("acoustic resonance, the %1 lowest").arg(st.modes);
        else if (st.kind == kPiezoResonance)
            detail = st.modes == 1 ? QString("piezoelectric resonance, the lowest") : QString("piezoelectric resonance, the %1 lowest").arg(st.modes);
        else if (st.kind == "frequency")
            detail = (st.modes == 1 ? QString("natural frequencies, 1 mode")
                                    : QString("natural frequencies, %1 modes").arg(st.modes))
                     + (st.lowestFrequency && st.highestFrequency
                            ? QString(", those from %1 to %2 Hz").arg(number(*st.lowestFrequency), number(*st.highestFrequency))
                        : st.lowestFrequency  ? QString(", those from %1 Hz").arg(number(*st.lowestFrequency))
                        : st.highestFrequency ? QString(", those up to %1 Hz").arg(number(*st.highestFrequency))
                                              : QString())
                     + (st.preload ? QString(", preloaded by the steps before") : QString());
        else if (st.response)
            detail = QString("frequency response, %1 to %2 Hz, ").arg(number(st.response->from), number(st.response->to)) + dampingWords(st)
                     + (st.preload ? QString(", preloaded by the steps before") : QString());
        else if (st.kind == kResponseOverTime)
            detail = QString("response over %1 s, ").arg(number(st.overTime->duration)) + dampingWords(st)
                     + (st.preload ? QString(", preloaded by the steps before") : QString());
        else if (st.kind == kImpact)
            detail = QString("impact, followed for %1 s").arg(number(st.overTime->duration));
        else if (isHeat(st))
            detail = QString(st.overTime && st.overTime->fromSteady ? "%1, %2, from a steady state (%3 %4 before)" : "%1, %2, from %3 %4")
                         .arg(st.kind, st.overTime ? QString("over %1 s").arg(number(st.overTime->duration)) : QString("steady"), number(toCelsius(st.startTemperature)), QString::fromUtf8("\u00b0C"));
        else if (st.nonlinearGeometry.value_or(anyPlastic))
            detail += ", large displacements";
        if (st.replace)
            detail += ", replaces what came before";
        OutlineItem item{st.name, detail, "step", QString("step:%1").arg(i), {}};
        for (const Moving &m : st.moving) {
            QStringList ways;
            for (int d = 0; d < 3; ++d)
                if (m.velocity[size_t(d)] != 0)
                    ways << QString("%1 %2").arg(QChar('x' + d)).arg(number(m.velocity[size_t(d)]));
            item.children.push_back({"Moving: " + m.group, QString("%1 %2/s as it starts").arg(ways.join(", "), u.length), "load", {}, {}});
        }
        for (size_t k = 0; k < st.supports.size(); ++k)
            item.children.push_back(support(st.supports[k], u, QString("support:%1:%2").arg(i).arg(k)));
        for (size_t k = 0; k < st.inlets.size(); ++k)
            item.children.push_back({"Inlet: " + st.inlets[k].group,
                                     (st.inlets[k].totalPressure
                                          ? QString("total pressure %1 %2").arg(number(*st.inlets[k].totalPressure), u.stress)
                                          : QString(st.inlets[k].developed ? "%1 %2/s in on average, fully developed" : "%1 %2/s in")
                                                .arg(number(st.inlets[k].speed), u.length))
                                         + shareWords(st.inlets[k].share)
                                         + (st.turbulence.isEmpty()
                                                ? QString()
                                                : QString(", turbulence %1 %").arg(number(100 * st.inlets[k].turbulenceIntensity))),
                                     "inlet",
                                     QString("inlet:%1:%2").arg(i).arg(k), {}});
        for (size_t k = 0; k < st.outlets.size(); ++k)
            item.children.push_back({"Outlet: " + st.outlets[k].group,
                                     QString("out at %1 %2").arg(number(st.outlets[k].pressure), u.stress), "outlet",
                                     QString("outlet:%1:%2").arg(i).arg(k), {}});
        for (qsizetype k = 0; k < st.symmetryPlanes.size(); ++k)
            item.children.push_back({"Symmetry: " + st.symmetryPlanes[k], "the fluid slides along it", "symmetry",
                                     QString("symmetry:%1:%2").arg(i).arg(k), {}});
        if (st.kind == "flow")
            item.children.push_back({"Walls", "every other face: the fluid still on it", "walls", {}, {}});
        for (size_t k = 0; k < st.potentials.size(); ++k) {
            const Potential &p = st.potentials[k];
            item.children.push_back({(p.amps ? "Current: " : piezo ? "Electrode: " : "Potential: ") + p.group,
                                     p.unconnected ? QString("unconnected: its potential settles itself")
                                     : rings ? QString("joined, 0 V")
                                     : p.amps ? number(std::abs(*p.amps)) + (*p.amps > 0 ? " A into the part" : " A out of the part")
                                            : number(p.volts) + (p.volts == 0 ? " V, ground" : " V"),
                                     p.amps ? "current" : "potential", QString("potential:%1:%2").arg(i).arg(k), {}});
        }
        for (size_t k = 0; k < st.poling.size(); ++k) {
            const Poling &p = st.poling[k];
            item.children.push_back({"Poled: " + p.group, polingWords(p), "poling", QString("poling:%1:%2").arg(i).arg(k), {}});
        }
        for (qsizetype k = 0; k < st.open.size(); ++k)
            item.children.push_back({"Opening: " + st.open[k], "open to the air: no sound pressure there", "opening", QString("opening:%1:%2").arg(i).arg(k), {}});
        if (sound)
            item.children.push_back({"Walls", "every other face: rigid, all sound thrown back", "walls", {}, {}});
        if (electric)
            item.children.push_back({"Other faces", st.kind == kMagneticField ? "no current and no field through them"
                                                    : st.kind == kElectricField ? "no charge on them: the field runs along them"
                                                                              : "insulated: no current through them", "walls", {}, {}});
        for (size_t k = 0; k < st.loads.size(); ++k) {
            const Load &l = st.loads[k];
            const QString key = QString("load:%1:%2").arg(i).arg(k);
            switch (l.kind) {
            case Load::Kind::Displacement:
                item.children.push_back({"Displacement: " + l.group, directed(l.displacement, l.direction, u.length, true),
                                         "load", key, {}});
                break;
            case Load::Kind::Force:
                item.children.push_back({"Force: " + l.group, directed(l.vector, l.direction, u.force, false) + throughWords(l) + shareWords(l.share, st.response.has_value()) + lagWords(l), "load", key, {}});
                break;
            case Load::Kind::Unbalance:
                item.children.push_back({"Unbalance: " + l.group, momentText(l, u) + lagWords(l), "load", key, {}});
                break;
            case Load::Kind::Moment:
                item.children.push_back({"Moment: " + l.group, momentText(l, u) + shareWords(l.share, st.response.has_value()) + lagWords(l), "load", key, {}});
                break;
            case Load::Kind::Pressure:
                item.children.push_back({"Pressure: " + l.group, number(l.pressure) + " " + u.stress + shareWords(l.share, st.response.has_value()) + lagWords(l), "load", key, {}});
                break;
            case Load::Kind::Gravity:
                item.children.push_back({"Gravity: " + (l.group.isEmpty() ? QString("every solid") : l.group),
                                         components(l.vector) + " " + u.acceleration + shareWords(l.share, st.response.has_value()) + lagWords(l)
                                             + (l.spectrum.empty() ? QString()
                                                                   : QString(", at random by a spectrum from %1 to %2 Hz").arg(number(l.spectrum.front()[0]), number(l.spectrum.back()[0]))),
                                         "load", key, {}});
                break;
            case Load::Kind::Spin:
                item.children.push_back({"Spin: " + (l.group.isEmpty() ? QString("every solid") : l.group), spinText(l), "load", key, {}});
                break;
            case Load::Kind::Bolt:
                item.children.push_back({"Bolt: " + l.group, boltText(l, u), "load", key, {}});
                break;
            case Load::Kind::Temperature:
            case Load::Kind::HeatFlux:
            case Load::Kind::Film:
            case Load::Kind::HeatSource:
            case Load::Kind::Radiation:
                item.children.push_back({heatTitle(l), heatDetail(l, u), "load", key, {}});
                break;
            }
        }
        steps.children.push_back(item);
    }
    if (flow) {
        const AnalysisStep &st = setup.steps.front();
        if (!st.inlets.empty() && !st.outlets.empty())
            steps.status = "done";
        else
            steps.status = "missing",
            steps.statusNote = st.inlets.empty() ? "The flow has no inlet yet" : "The flow has no outlet yet";
    } else if (sound) {
        steps.status = "done";  // it rings by itself
    } else if (electric) {
        const std::vector<Potential> &held = setup.steps.front().potentials;
        const bool driven = electricDriven(setup.steps.front());
        steps.status = driven ? "done" : "missing";
        if (!driven && takesCurrent(setup.steps.front()))
            steps.statusNote = held.empty() ? "Nothing is held at a potential yet"
                               : std::any_of(held.begin(), held.end(), [](const Potential &p) { return p.amps.has_value(); })
                                   ? "The current has nowhere to go: hold other faces at a potential, 0 V for ground"
                                   : "One potential alone drives no current: hold other faces at another, or give them a current";
        else if (!driven)
            steps.statusNote = held.empty() ? "Nothing is held at a potential yet"
                                            : "One potential alone makes no field: hold other faces at another";
    } else if (hot) {
        const bool level = hasHeat(setup.steps.front());
        steps.status = level ? "done" : "missing";
        if (!level)
            steps.statusNote = "Nothing sets the temperature: hold a face at one, or give it a film or radiation";
    } else if (loadsSet(setup))
        steps.status = "done";
    else
        steps.status = "missing", steps.statusNote = "No step has a load yet";
    out.push_back(steps);

    OutlineItem jobs{"Jobs", {}, "jobs", "jobs", {}};
    for (const StudyStep *s : study.stepsOf("solve"))
        jobs.children.push_back({s->id, toolkitName(s->by) + ", not run", "job", "job:" + s->id, {}});
    out.push_back(jobs);
    OutlineItem results{"Results", "none yet", "results", "results", {}};
    // Each comparison with a test, kept to run with every solve.
    for (const StudyStep *c : study.stepsOf("compare")) {
        const auto measured = c->inputs.find("measured");
        const StudyStep *test =
            measured == c->inputs.end() ? nullptr : study.step(measured->second.value(0).section('.', 0, 0));
        if (c->parameters.contains("seenOn")) {
            QString detail = QString("a camera's field on %1, %2 landmarks").arg(c->parameters["seenOn"].toString()).arg(c->parameters["landmarks"].toObject().size());
            if (c->parameters["modelShare"].toInt(1) > 1)
                detail += QString(", model 1/%1").arg(c->parameters["modelShare"].toInt());
            results.children.push_back({"Measured against predicted: " + (test ? QFileInfo(test->file).fileName() : c->id),
                                        detail, "compare", "compare:" + c->id, {}});
            continue;
        }
        const QJsonArray gauge = c->parameters["gauge"].toArray();
        double length = 0;
        for (int d = 0; d < 3; ++d) {
            const double span = gauge[1].toArray()[d].toDouble() - gauge[0].toArray()[d].toDouble();
            length += span * span;
        }
        QString detail = QString("force on %1, extensometer %2 %3")
                             .arg(c->parameters["forceOn"].toString(), number(std::sqrt(length)), u.length);
        if (c->parameters["modelShare"].toInt(1) > 1)
            detail += QString(", model 1/%1").arg(c->parameters["modelShare"].toInt());
        results.children.push_back({"Measured against predicted: " + (test ? QFileInfo(test->file).fileName() : c->id),
                                    detail, "compare", "compare:" + c->id, {}});
    }
    out.push_back(results);
    return out;
}

StepTable stepTable(const Study &study)
{
    const Setup &setup = study.setup;
    const UnitNames u = unitsOf(setup.units);
    const int n = int(setup.steps.size());
    StepTable t;
    for (const AnalysisStep &st : setup.steps)
        t.steps << st.name;

    auto supportText = [&](const Support &s) {
        return s.fixed ? QString("fixed") : s.symmetry ? QString("symmetry") : s.elastic ? elasticText(s, u) : components(s.displacement) + " " + u.length;
    };
    // Supports at the start hold in every step.
    for (size_t i = 0; i < setup.supports.size(); ++i) {
        const OutlineItem item = support(setup.supports[i], u, {});
        StepTable::Row row{item.title, {}};
        for (int k = 0; k < n; ++k)
            row.cells.push_back({supportText(setup.supports[i]), QString("support:%1").arg(i), false});
        t.rows.push_back(row);
    }

    // Loads and a step's supports, a row per title (kind and group), in
    // the order first met; a value set stays for the steps after.
    auto rowFor = [&](const QString &title) -> StepTable::Row & {
        for (StepTable::Row &r : t.rows)
            if (r.title == title)
                return r;
        t.rows.push_back({title, std::vector<StepCell>(n)});
        return t.rows.back();
    };
    std::map<QString, StepCell> standing;  // title -> what holds now
    for (int i = 0; i < n; ++i) {
        const AnalysisStep &st = setup.steps[i];
        if (st.replace)
            standing.clear();  // ccx's OP=NEW: what came before ends here
        if ((st.kind == "buckle" || st.kind == "frequency") && !st.preload)
            // ccx's *BUCKLE takes its own loads only, *FREQUENCY none; the
            // supports hold.
            // Preloaded (PERTURBATION), the loads before it stand in it.
            for (auto it = standing.begin(); it != standing.end();)
                it = it->second.key.startsWith("load:") ? standing.erase(it) : std::next(it);
        for (size_t k = 0; k < st.supports.size(); ++k) {
            const OutlineItem item = support(st.supports[k], u, {});
            rowFor(item.title);
            standing[item.title] = {supportText(st.supports[k]), QString("support:%1:%2").arg(i).arg(k), false};
        }
        std::map<QString, int> met;  // the loads of a title in this step
        for (size_t k = 0; k < st.loads.size(); ++k) {
            const Load &l = st.loads[k];
            QString title, text;
            switch (l.kind) {
            case Load::Kind::Displacement:
                title = "Displacement: " + l.group;
                text = directed(l.displacement, l.direction, u.length, true);
                break;
            case Load::Kind::Force:
                title = "Force: " + l.group;
                text = directed(l.vector, l.direction, u.force, false) + throughWords(l) + shareWords(l.share, st.response.has_value()) + lagWords(l);
                break;
            case Load::Kind::Unbalance:
                title = "Unbalance: " + l.group;
                text = momentText(l, u) + lagWords(l);
                break;
            case Load::Kind::Moment:
                title = "Moment: " + l.group;
                text = momentText(l, u) + shareWords(l.share, st.response.has_value()) + lagWords(l);
                break;
            case Load::Kind::Pressure:
                title = "Pressure: " + l.group;
                text = number(l.pressure) + " " + u.stress + shareWords(l.share, st.response.has_value()) + lagWords(l);
                break;
            case Load::Kind::Gravity:
                title = "Gravity: " + (l.group.isEmpty() ? QString("every solid") : l.group);
                text = components(l.vector) + " " + u.acceleration + shareWords(l.share, st.response.has_value()) + lagWords(l);
                break;
            case Load::Kind::Spin:
                title = "Spin: " + (l.group.isEmpty() ? QString("every solid") : l.group);
                text = spinText(l);
                break;
            case Load::Kind::Bolt:
                title = "Bolt: " + l.group;
                text = boltText(l, u);
                break;
            case Load::Kind::Temperature:
            case Load::Kind::HeatFlux:
            case Load::Kind::Film:
            case Load::Kind::HeatSource:
            case Load::Kind::Radiation:
                title = heatTitle(l);
                text = heatDetail(l, u);
                break;
            }
            // Two of a kind on one group in one step add up: a row each. Given
            // anew in a later step, they stand for all of the earlier ones.
            const int nth = ++met[title];
            if (nth == 1)
                for (int more = 2; standing.erase(QString("%1 (%2)").arg(title).arg(more)); ++more) {
                }
            else
                title = QString("%1 (%2)").arg(title).arg(nth);
            rowFor(title);
            standing[title] = {text, QString("load:%1:%2").arg(i).arg(k), false};
        }
        for (StepTable::Row &r : t.rows) {
            // Rows of the start's supports are filled already; the rest
            // take what holds now.
            const auto at = standing.find(r.title);
            if (at != standing.end() && i < int(r.cells.size()) && r.cells[i].key.isEmpty()) {
                StepCell c = at->second;
                // Set in an earlier step: kept.
                c.kept = !c.key.startsWith(QString("load:%1:").arg(i)) && !c.key.startsWith(QString("support:%1:").arg(i));
                r.cells[i] = c;
            }
        }
    }
    return t;
}

std::vector<int> facesOf(const Setup &setup, const QString &key)
{
    const QStringList parts = key.split(':');
    auto groupFaces = [&](const QString &name) {
        const Group *g = setup.group(name);
        return g ? g->faces : std::vector<int>{};
    };
    bool ok = true, ok2 = true;
    const int i = parts.value(1).toInt(&ok), k = parts.value(2).toInt(&ok2);
    const QString kind = parts.value(0);
    if (kind == "group")
        return groupFaces(key.mid(6));
    if (kind == "support" && parts.size() == 2 && ok && i >= 0 && size_t(i) < setup.supports.size())
        return groupFaces(setup.supports[size_t(i)].group);
    if ((kind == "support" || kind == "load" || kind == "potential" || kind == "opening") && parts.size() == 3 && ok && ok2 && i >= 0 && k >= 0
        && size_t(i) < setup.steps.size()) {
        const AnalysisStep &st = setup.steps[size_t(i)];
        if (kind == "support" && size_t(k) < st.supports.size())
            return groupFaces(st.supports[size_t(k)].group);
        if (kind == "load" && size_t(k) < st.loads.size())
            return groupFaces(st.loads[size_t(k)].group);
        if (kind == "potential" && size_t(k) < st.potentials.size())
            return groupFaces(st.potentials[size_t(k)].group);
        if (kind == "opening" && k < st.open.size())
            return groupFaces(st.open[k]);
    }
    if (kind == "contact" && parts.size() == 2 && ok && i >= 0 && size_t(i) < setup.contacts.size()) {
        std::vector<int> both = groupFaces(setup.contacts[size_t(i)].dependent);
        const std::vector<int> other = groupFaces(setup.contacts[size_t(i)].independent);
        both.insert(both.end(), other.begin(), other.end());
        return both;
    }
    return {};
}

} // namespace gf::core
