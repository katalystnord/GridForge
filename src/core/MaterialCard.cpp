#include "core/MaterialCard.h"

#include <QDir>
#include <QFileInfo>

#include <yaml-cpp/yaml.h>

#include <algorithm>

namespace gf::core {

namespace {

const std::string isotropicLinearElastic = "f6f9e48c-b116-4e82-ad7f-3659a9219c50";
// LinearElastic inherits the Density model in FreeCAD
// (Resources/Models/Mechanical/LinearElastic.yml), and 135 of FreeCAD
// 26.3's 146 cards keep their density there; IsotropicLinearElastic does
// not inherit it.
const std::string linearElastic = "7b561d1d-fb9b-44f6-9da9-56a4f74d7536";
const std::string densityModel = "454661e5-265b-4320-8e6f-fcf6223ac3af";
const std::string standardModel = "1e2c0088-904a-4537-925f-64064c07d700";  // MaterialStandard
// FreeCAD's Fluid model (Resources/Models/Fluid/Fluid.yml): it inherits
// the density and adds the viscosities.
const std::string fluidModel = "1ae66d8c-1ba1-4211-ad12-b9917573b202";

// FreeCAD's OrthotropicLinearElastic model: a stiffness by direction (study
// spec 4.3), core/Orientation's nine values.
const std::string orthotropicLinearElastic = "b19ccc6b-a431-418e-91c2-0ac8c649d146";

// Each unit's factor to MPa (pressures) or to kg/m^3 (densities).
const std::map<QString, double> pressure = {{"Pa", 1e-6}, {"kPa", 1e-3}, {"MPa", 1},
                                            {"GPa", 1e3}, {"N/mm^2", 1}, {"N/m^2", 1e-6}};
const std::map<QString, double> density = {{"kg/m^3", 1},    {"g/cm^3", 1e3}, {"t/m^3", 1e3},
                                           {"kg/mm^3", 1e9}, {"g/mm^3", 1e6}, {"t/mm^3", 1e12}};
// Each unit's factor to m^2/s (kinematic viscosities).
const std::map<QString, double> viscosity = {{"m^2/s", 1}, {"cm^2/s", 1e-4}, {"mm^2/s", 1e-6}};

// FreeCAD's Thermal model (Resources/Models/Thermal/Thermal.yml). Its
// reference temperature is not read yet.
const std::string thermalModel = "9959d007-a970-4ea7-bae4-3eb1b8b883c7";
const QStringList thermalProperties = {"ThermalConductivity", "ThermalExpansionCoefficient", "SpecificHeat"};
// Each unit's factor to W/(m K), 1/K and J/(kg K). Micro is written with
// either of its two signs (U+00B5, U+03BC).
const std::map<QString, std::map<QString, double>> thermal = {
    {"ThermalConductivity", {{"W/m/K", 1}}},
    {"ThermalExpansionCoefficient",
     {{"1/K", 1}, {"m/m/K", 1}, {"mm/mm/K", 1}, {QString::fromUtf8("\xc2\xb5m/m/K"), 1e-6},
      {QString::fromUtf8("\xce\xbcm/m/K"), 1e-6}, {"um/m/K", 1e-6}}},
    {"SpecificHeat", {{"J/kg/K", 1}, {"kJ/kg/K", 1e3}}}};
const std::map<QString, QString> thermalUnits = {{"ThermalConductivity", "W/m/K"},
                                                 {"ThermalExpansionCoefficient", "1/K, m/m/K, mm/mm/K, um/m/K"},
                                                 {"SpecificHeat", "J/kg/K, kJ/kg/K"}};

// FreeCAD's Electromagnetic model: the relative permittivity is read, for an
// electric field (study spec 4.16), and the electrical conductivity, for a
// current (4.17), in S/m whatever the study's units; and the relative
// permeability, for a magnetic field (4.19).
const std::string electromagneticModel = "b2eb5f48-74b3-4193-9fbb-948674f427f3";
// A value of these not understood is said, and the card kept for the rest.
const QStringList besideStrength = thermalProperties + QStringList{"RelativePermittivity", "ElectricalConductivity", "RelativePermeability"};

struct Fault {
    QString text;
};

QString text(const YAML::Node &node, const char *key)
{
    const YAML::Node v = node[key];
    return v && v.IsScalar() ? QString::fromStdString(v.as<std::string>()) : QString();
}

// "200000 MPa" in the study's units; `kind` is the property's name.
double convert(const QString &text, const QString &property, Units units)
{
    const QString trimmed = text.trimmed();
    const int space = trimmed.indexOf(' ');
    QString number = space < 0 ? trimmed : trimmed.left(space);
    // One comma and no point: a decimal comma, as FreeCAD's quantity lexer
    // reads it (src/Base/Quantity.l, 26.3); its own PC-Molded card has one.
    if (number.count(',') == 1 && !number.contains('.'))
        number.replace(',', '.');
    const QString unit = space < 0 ? QString() : trimmed.mid(space + 1).trimmed();
    bool ok = false;
    const double value = number.toDouble(&ok);
    const QString where = QString("%1 \"%2\"").arg(property, text);
    if (!ok)
        throw Fault{where + ": not a number"};
    if (property.startsWith("PoissonRatio")) {
        if (!unit.isEmpty())
            throw Fault{where + ": Poisson's ratio has no unit"};
        return value;
    }
    if (property == "RelativePermittivity") {
        if (!unit.isEmpty())
            throw Fault{where + ": a relative permittivity has no unit"};
        if (!(value >= 1))  // FreeCAD's Graphite card says 0.7
            throw Fault{where + ": below 1, that of empty space"};
        return value;
    }
    if (property == "RelativePermeability") {
        if (!unit.isEmpty())
            throw Fault{where + ": a relative permeability has no unit"};
        if (!(value > 0))
            throw Fault{where + ": it is above 0"};
        return value;
    }
    if (property == "ElectricalConductivity") {
        static const std::map<QString, double> siemens{{"S/m", 1}, {"kS/m", 1e3}, {"MS/m", 1e6}};
        const auto it = siemens.find(unit);
        if (it == siemens.end())
            throw Fault{QString("%1: %2 is not a unit GridForge converts (S/m, kS/m, MS/m)").arg(where, unit.isEmpty() ? QString("no unit") : unit)};
        if (!(value > 0))
            throw Fault{where + ": it is above 0"};
        return value * it->second;
    }
    if (property == "KinematicViscosity") {
        const auto it = viscosity.find(unit);
        if (it == viscosity.end())
            throw Fault{QString("%1: %2 is not a unit GridForge converts (m^2/s, cm^2/s, mm^2/s)")
                            .arg(where, unit.isEmpty() ? QString("no unit") : unit)};
        const double base = value * it->second;  // m^2/s
        return units == Units::MillimetreNewtonSecond ? base * 1e6 : base;
    }
    if (const auto table = thermal.find(property); table != thermal.end()) {
        const auto it = table->second.find(unit);
        if (it == table->second.end())
            throw Fault{QString("%1: %2 is not a unit GridForge converts (%3)")
                            .arg(where, unit.isEmpty() ? QString("no unit") : unit, thermalUnits.at(property))};
        // In mm, N, s: W/(m K) is N/(s K), one to one; J/(kg K) is 1e6 mJ/(t K).
        return value * it->second
               * (property == "SpecificHeat" && units == Units::MillimetreNewtonSecond ? 1e6 : 1);
    }
    const bool isPressure = property.startsWith("YoungsModulus") || property.startsWith("ShearModulus");
    const auto &table = isPressure ? pressure : density;
    const auto it = table.find(unit);
    if (it == table.end())
        throw Fault{QString("%1: %2 is not a unit GridForge converts (%3)")
                        .arg(where, unit.isEmpty() ? QString("no unit") : unit,
                             isPressure ? "Pa, kPa, MPa, GPa, N/mm^2, N/m^2"
                                        : "kg/m^3, g/cm^3, t/m^3, kg/mm^3, g/mm^3, t/mm^3")};
    const double base = value * it->second;  // MPa, or kg/m^3
    if (units == Units::MillimetreNewtonSecond)
        return isPressure ? base : base * 1e-12;  // t/mm^3
    return isPressure ? base * 1e6 : base;        // Pa, kg/m^3
}

} // namespace

MaterialCard readMaterialCard(const QString &path, Units units)
{
    MaterialCard card;
    const QString file = QFileInfo(path).fileName();
    card.name = QFileInfo(path).completeBaseName();
    if (!QFileInfo(path).isFile()) {
        card.error = "cannot read " + path;
        return card;
    }
    try {
        const YAML::Node root = YAML::LoadFile(path.toStdString());
        if (!root.IsMap())
            throw Fault{"not a material card"};
        if (const YAML::Node general = root["General"]; general && general.IsMap()) {
            if (!text(general, "Name").isEmpty())
                card.name = text(general, "Name");
            card.uuid = text(general, "UUID");
            card.author = text(general, "Author");
            card.license = text(general, "License");
        }
        if (const YAML::Node inherits = root["Inherits"]; inherits && inherits.IsMap())
            for (const auto &parent : inherits)  // FreeCAD keeps one; so do we
                if (parent.second.IsMap())
                    card.parentUuid = text(parent.second, "UUID");
        // FreeCAD's appearance cards have no Models: nothing a solver reads.
        const YAML::Node models = root["Models"];
        for (const auto &entry : models && models.IsMap() ? models : YAML::Node(YAML::NodeType::Map)) {
            const YAML::Node model = entry.second;
            if (!model.IsMap() || !model["UUID"])
                continue;
            const std::string uuid = model["UUID"].as<std::string>();
            if (uuid == standardModel) {
                card.standardCode = text(model, "StandardCode");
                card.materialNumber = text(model, "MaterialNumber");
                continue;
            }
            QStringList properties;
            if (uuid == isotropicLinearElastic)
                properties = {"YoungsModulus", "PoissonRatio"};
            else if (uuid == linearElastic)
                properties = {"YoungsModulus", "PoissonRatio", "Density"};
            else if (uuid == orthotropicLinearElastic)
                properties = valuesByDirection();
            else if (uuid == densityModel)
                properties = {"Density"};
            else if (uuid == fluidModel)
                properties = {"Density", "KinematicViscosity"};
            else if (uuid == thermalModel)
                properties = thermalProperties;
            else if (uuid == electromagneticModel)
                properties = {"RelativePermittivity", "ElectricalConductivity", "RelativePermeability"};
            for (const QString &property : properties) {
                const YAML::Node v = model[property.toStdString()];
                if (!v)
                    continue;
                const QString written = QString::fromStdString(v.as<std::string>());
                try {
                    card.values[property] = {convert(written, property, units), written, v.Mark().line + 1, {}};
                } catch (const Fault &f) {
                    // Said, and the card kept for the strength it gives.
                    if (!besideStrength.contains(property))
                        throw;
                    card.unread[property] = f.text;
                }
            }
        }
    } catch (const Fault &f) {
        card.values.clear();
        card.error = QString("%1: %2").arg(file, f.text);
    } catch (const YAML::Exception &e) {
        card.values.clear();
        card.error = QString("%1: not a material card: %2").arg(file, QString::fromStdString(e.what()));
    }
    return card;
}

bool fillFromCards(Setup &setup, const QString &studyDir, QString *error)
{
    // A stiffness is the same all ways round or by direction. What gives one
    // first settles which, the study before its card and the card before those it
    // inherits from; the other's values are passed over. By direction where one
    // gives both: it says more.
    static const QStringList allRound{"YoungsModulus", "PoissonRatio"};
    auto settled = [](Material &m, const std::map<QString, CardValue> &from, const QString &key) {
        const bool all = allRound.contains(key), byWay = valuesByDirection().contains(key);
        if (!all && !byWay)
            return true;
        const auto gives = [&](const QStringList &names) {
            return std::any_of(names.begin(), names.end(), [&](const QString &n) { return m.values.count(n) > 0; });
        };
        if (gives(valuesByDirection()))
            return byWay;
        if (gives(allRound))
            return all;
        return byWay || std::none_of(valuesByDirection().begin(), valuesByDirection().end(), [&](const QString &n) { return from.count(n) > 0; });
    };
    for (Material &m : setup.materials) {
        for (const auto &[key, value] : m.values)
            m.source.emplace(key, "entered in the study");  // a job's set-up already says
        if (m.card.isEmpty())
            continue;
        const MaterialCard card = readMaterialCard(QDir(studyDir).filePath(m.card), setup.units);
        if (!card.ok()) {
            if (error)
                *error = QString("material %1: %2").arg(m.name, card.error);
            return false;
        }
        for (const auto &[key, value] : card.values)
            if (!m.values.count(key) && settled(m, card.values, key)) {
                m.values[key] = value.value;
                m.source[key] = QString("%1 in %2").arg(value.asWritten, QFileInfo(m.card).fileName());
            }
        // What the card leaves to the cards it inherits from; not a value
        // it gives that could not be read.
        for (const QString &file : m.parents) {
            const MaterialCard parent = readMaterialCard(QDir(studyDir).filePath(file), setup.units);
            if (!parent.ok()) {
                if (error)
                    *error = QString("material %1: %2").arg(m.name, parent.error);
                return false;
            }
            for (const auto &[key, value] : parent.values)
                if (!m.values.count(key) && !card.unread.count(key) && settled(m, parent.values, key)) {
                    m.values[key] = value.value;
                    m.source[key] = QString("%1 in %2, which %3 inherits")
                                        .arg(value.asWritten, QFileInfo(file).fileName(), QFileInfo(m.card).fileName());
                }
        }
    }
    if (error)
        error->clear();
    return true;
}

bool byDirection(const Material &m, const QString &studyDir, Units units)
{
    if (byDirection(m))
        return true;
    if (m.card.isEmpty() || !m.hyperfoam.empty() || !m.ceramic.isEmpty() || m.values.count("YoungsModulus") || m.values.count("PoissonRatio"))
        return false;
    const MaterialCard card = readMaterialCard(QDir(studyDir).filePath(m.card), units);
    return std::any_of(valuesByDirection().begin(), valuesByDirection().end(), [&](const QString &n) { return card.values.count(n) > 0; });
}

} // namespace gf::core
