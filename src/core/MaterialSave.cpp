#include "core/MaterialSave.h"

#include "core/FileWrite.h"
#include "core/MaterialCard.h"
#include "core/MaterialChoice.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUuid>

#include <yaml-cpp/yaml.h>

#include <vector>

namespace gf::core {

namespace {

// FreeCAD's models (their UUIDs in MaterialCard), the values of each, and the
// factor from a millimetre study's unit to the one written.
struct Property {
    const char *name, *unitMm, *unitM;
    double fromMm;
};
struct Model {
    const char *name, *uuid;
    std::vector<Property> properties;
};
const std::vector<Model> models{
    {"IsotropicLinearElastic", "f6f9e48c-b116-4e82-ad7f-3659a9219c50",
     {{"YoungsModulus", "MPa", "Pa", 1}, {"PoissonRatio", "", "", 1}}},
    {"OrthotropicLinearElastic", "b19ccc6b-a431-418e-91c2-0ac8c649d146",
     {{"YoungsModulusX", "MPa", "Pa", 1}, {"YoungsModulusY", "MPa", "Pa", 1}, {"YoungsModulusZ", "MPa", "Pa", 1},
      {"PoissonRatioXY", "", "", 1}, {"PoissonRatioXZ", "", "", 1}, {"PoissonRatioYZ", "", "", 1},
      {"ShearModulusXY", "MPa", "Pa", 1}, {"ShearModulusXZ", "MPa", "Pa", 1}, {"ShearModulusYZ", "MPa", "Pa", 1}}},
    {"Density", "454661e5-265b-4320-8e6f-fcf6223ac3af", {{"Density", "kg/m^3", "kg/m^3", 1e12}}},
    {"Fluid", "1ae66d8c-1ba1-4211-ad12-b9917573b202", {{"KinematicViscosity", "mm^2/s", "m^2/s", 1}}},
    {"Thermal", "9959d007-a970-4ea7-bae4-3eb1b8b883c7",
     {{"ThermalConductivity", "W/m/K", "W/m/K", 1},
      {"ThermalExpansionCoefficient", "1/K", "1/K", 1},
      {"SpecificHeat", "J/kg/K", "J/kg/K", 1e-6}}},
    {"Electromagnetic", "b2eb5f48-74b3-4193-9fbb-948674f427f3",
     {{"RelativePermittivity", "", "", 1}, {"ElectricalConductivity", "S/m", "S/m", 1}, {"RelativePermeability", "", "", 1}}}};

// A file's name on every platform.
QString fileName(QString name)
{
    static const QRegularExpression unfit(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
    name.replace(unfit, "-");
    while (name.endsWith('.') || name.endsWith(' '))
        name.chop(1);
    return name;
}

} // namespace

bool canBeCard(const Material &material)
{
    return material.ceramic.isEmpty() && material.hyperfoam.empty() && (!material.values.empty() || !material.card.isEmpty());
}

SavedCard saveMaterialCard(const Setup &given, const QString &studyDir, const QString &name, const QString &library, const QDate &when)
{
    SavedCard out;
    Setup setup = given;
    if (!fillFromCards(setup, studyDir, &out.error))
        return out;
    const Material *m = setup.material(name);
    if (!m || !canBeCard(*m)) {
        out.error = m ? QString("%1 has no values a card holds").arg(name) : QString("there is no material named %1").arg(name);
        return out;
    }

    const bool mm = setup.units == Units::MillimetreNewtonSecond;
    std::map<QString, QString> written;
    for (const Model &model : models)
        for (const Property &p : model.properties)
            if (const auto v = m->values.find(p.name); v != m->values.end()) {
                const QString unit = mm ? p.unitMm : p.unitM;
                written[p.name] = QString::number(mm ? v->second * p.fromMm : v->second, 'g', 15) + (unit.isEmpty() ? "" : " " + unit);
            }
    if (written.empty()) {
        out.error = QString("%1 has no values a card holds").arg(name);
        return out;
    }
    for (const auto &[key, value] : m->values)
        if (!written.count(key))
            out.left << valueLabel(key).toLower();
    if (!m->plastic.isEmpty())
        out.left << "the plastic curve";
    if (m->strike)
        out.left << "the law for an impact";
    if (m->tears)
        out.left << "the law it tears by";
    for (const auto &[key, table] : m->byTemperature)
        out.left << valueLabel(key).toLower() + " against temperature";

    // The first free name, as an import's; the same values there already are not kept twice.
    const QString base = fileName(name);
    if (base.isEmpty()) {
        out.error = "a card needs a name";
        return out;
    }
    QString named = name;
    out.path = library + "/" + base + ".FCMat";
    for (int n = 2; QFileInfo::exists(out.path); ++n) {
        const MaterialCard there = readMaterialCard(out.path, setup.units);
        bool same = there.ok() && there.unread.empty() && there.values.size() == written.size();
        for (const auto &[key, value] : there.values)
            same = same && written.count(key) && written.at(key) == value.asWritten;
        if (same) {
            out.already = true;
            return out;
        }
        named = QString("%1 %2").arg(name).arg(n);
        out.path = library + QString("/%1-%2.FCMat").arg(base).arg(n);
    }

    // Where each value came from; a card's maker and licence go along with its values.
    QStringList from;
    for (const auto &[key, value] : written)
        from << QString("%1: %2").arg(valueLabel(key), m->source.count(key) ? m->source.at(key) : QString("entered in the study"));
    QString about = QString("Saved from the study %1, %2. %3.").arg(QDir(studyDir).dirName(), when.toString(Qt::ISODate), from.join("; "));
    if (!m->card.isEmpty()) {
        const MaterialCard card = readMaterialCard(QDir(studyDir).filePath(m->card), setup.units);
        QStringList by;
        if (!card.author.isEmpty())
            by << "by " + card.author;
        if (!card.license.isEmpty())
            by << card.license;
        if (!by.isEmpty())
            about += QString(" %1 is %2.").arg(QFileInfo(m->card).fileName(), by.join(", "));
    }

    YAML::Emitter yaml;
    auto quoted = [&](const char *key, const QString &value) {
        yaml << YAML::Key << key << YAML::Value << YAML::DoubleQuoted << value.toStdString();
    };
    yaml << YAML::BeginDoc << YAML::BeginMap << YAML::Key << "General" << YAML::Value << YAML::BeginMap;
    quoted("UUID", QUuid::createUuid().toString(QUuid::WithoutBraces));
    quoted("Name", named);
    quoted("Description", about);
    yaml << YAML::EndMap << YAML::Key << "Models" << YAML::Value << YAML::BeginMap;
    for (const Model &model : models) {
        bool any = false;
        for (const Property &p : model.properties)
            if (const auto w = written.find(p.name); w != written.end()) {
                if (!any) {
                    yaml << YAML::Key << model.name << YAML::Value << YAML::BeginMap;
                    quoted("UUID", model.uuid);
                }
                any = true;
                quoted(p.name, w->second);
            }
        if (any)
            yaml << YAML::EndMap;
    }
    yaml << YAML::EndMap << YAML::EndMap;

    if (!QDir().mkpath(library) || !replaceFile(out.path, QByteArray(yaml.c_str()) + "\n", &out.error)) {
        if (out.error.isEmpty())
            out.error = "cannot make the folder " + library;
        out.path.clear();
        return out;
    }
    // Read as a study will: one it would refuse is not left there.
    const MaterialCard back = readMaterialCard(out.path, setup.units);
    if (!back.ok() || back.values.size() != written.size()) {
        out.error = !back.ok() ? back.error : back.unread.empty() ? QString("not all of it was read back") : back.unread.begin()->second;
        QFile::remove(out.path);
        out.path.clear();
    }
    return out;
}

} // namespace gf::core
