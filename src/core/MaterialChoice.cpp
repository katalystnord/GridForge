#include "core/MaterialChoice.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace gf::core {

namespace {

const QStringList order = QStringList{"YoungsModulus", "PoissonRatio"} + valuesByDirection() + QStringList{"Density", "KinematicViscosity",
                           "ThermalConductivity", "ThermalExpansionCoefficient", "SpecificHeat", "RelativePermittivity", "ElectricalConductivity", "SpeedOfSound", "RelativePermeability"};

QString number(double v) { return QString::number(v, 'g', 6); }

// A value's label inside a sentence: names of people keep their capital.
QString inSentence(const QString &key)
{
    const QString label = valueLabel(key);
    if (key.startsWith("ShearModulus"))
        return "shear modulus " + key.right(2);
    return key.startsWith("YoungsModulus") || key.startsWith("PoissonRatio") ? label : label.toLower();
}

} // namespace

QStringList neededValues(const Setup &setup)
{
    bool flow = false, solid = false, mass = false, heat = false, thermal = false, warming = false, electric = false, conducts = false, magnetic = false, sound = false;
    for (const AnalysisStep &step : setup.steps) {
        heat = heat || isHeat(step);
        thermal = thermal || step.kind == "thermal stress";
        warming = warming || (isHeat(step) && step.overTime);
        if (isElectric(step)) {
            (step.kind == kElectricField ? electric : step.kind == kMagneticField ? magnetic : conducts) = true;
            continue;
        }
        if (step.kind == kAcousticResonance) {
            sound = true;
            continue;
        }
        mass = mass || step.kind == kPiezoResonance;  // of what is not ceramic, which has its own
        if (step.kind != "heat")
            (step.kind == "flow" ? flow : solid) = true;
        mass = mass || step.kind == "frequency" || step.kind == kImpact || ofModes(step);
        for (const Load &load : step.loads)
            mass = mass || load.kind == Load::Kind::Gravity || load.kind == Load::Kind::Spin;
    }
    QStringList out;
    if (solid || (!flow && !heat && !electric && !conducts && !magnetic && !sound))
        out << "YoungsModulus" << "PoissonRatio";
    if (mass || flow || warming)
        out << "Density";
    if (flow)
        out << "KinematicViscosity";
    if (heat)
        out << "ThermalConductivity";
    if (thermal)
        out << "ThermalExpansionCoefficient";
    if (warming)
        out << "SpecificHeat";  // with the density: the heat that warms it
    if (electric)
        out << "RelativePermittivity";
    if (conducts)
        out << "ElectricalConductivity";
    if (magnetic)
        out << "RelativePermeability";  // and where the current runs its conductivity; air has none
    if (sound)
        out << "SpeedOfSound";
    return out;
}

QString valueLabel(const QString &key)
{
    if (key == "YoungsModulus")
        return "Young's modulus";
    if (key == "PoissonRatio")
        return "Poisson's ratio";
    if (valuesByDirection().contains(key))
        return key.startsWith("Y") ? "Young's modulus " + key.right(1) : (key.startsWith("P") ? "Poisson's ratio " : "Shear modulus ") + key.right(2);
    if (key == "Density")
        return "Density";
    if (key == "KinematicViscosity")
        return "Kinematic viscosity";
    if (key == "ThermalConductivity")
        return "Thermal conductivity";
    if (key == "ThermalExpansionCoefficient")
        return "Thermal expansion";
    if (key == "SpecificHeat")
        return "Specific heat";
    if (key == "RelativePermittivity")
        return "Relative permittivity";
    if (key == "ElectricalConductivity")
        return "Electrical conductivity";
    if (key == "SpeedOfSound")
        return "Speed of sound";
    if (key == "RelativePermeability")
        return "Relative permeability";
    return key;
}

QString valueUnit(const QString &key, Units units)
{
    const bool mm = units == Units::MillimetreNewtonSecond;
    if (key.startsWith("YoungsModulus") || key.startsWith("ShearModulus"))
        return mm ? "MPa" : "Pa";
    if (key == "Density")
        return mm ? "t/mm^3" : "kg/m^3";
    if (key == "KinematicViscosity")
        return mm ? "mm^2/s" : "m^2/s";
    if (key == "ThermalConductivity")
        return "W/(m K)";  // the same number in both: N/(s K)
    if (key == "ThermalExpansionCoefficient")
        return "1/K";
    if (key == "SpecificHeat")
        return mm ? "mJ/(t K)" : "J/(kg K)";
    if (key == "ElectricalConductivity")
        return "S/m";  // in both, as volts and amperes are
    if (key == "SpeedOfSound")
        return "m/s";  // in both, as it is looked up
    return {};
}

std::vector<ValueRow> valueRows(const LibraryCard &card, const QStringList &needed, Units units)
{
    std::vector<ValueRow> out;
    const bool ways = std::any_of(valuesByDirection().begin(), valuesByDirection().end(), [&](const QString &k) { return card.card.values.count(k) > 0; });
    for (const QString &key : order) {
        if (ways && (key == "YoungsModulus" || key == "PoissonRatio") && !card.card.values.count(key))
            continue;  // it has them by direction
        const auto it = card.card.values.find(key);
        const bool given = it != card.card.values.end();
        const auto unread = card.card.unread.find(key);
        const bool said = !given && unread != card.card.unread.end();
        if (!given && !said && !needed.contains(key))
            continue;
        ValueRow row;
        row.key = key;
        row.label = valueLabel(key);
        row.unit = valueUnit(key, units);
        row.needed = needed.contains(key);
        row.value = given ? number(it->second.value) : QString();
        row.source = given ? valueSource(card, key) : said ? unread->second : QString("not in this card");
        out.push_back(row);
    }
    return out;
}

QString unusableReason(const LibraryCard &card, const QStringList &needed)
{
    if (!card.card.ok())
        return card.card.error;
    // A stiffness by direction stands in for the one the same all ways round.
    const bool ways = std::any_of(valuesByDirection().begin(), valuesByDirection().end(), [&](const QString &k) { return card.card.values.count(k) > 0; });
    QStringList asked;
    for (const QString &key : needed)
        if (key == "YoungsModulus" && ways)
            asked << valuesByDirection();
        else if (key != "PoissonRatio" || !ways)
            asked << key;
    QStringList lacking;
    for (const QString &key : asked)
        if (!card.card.values.count(key))
            lacking << "no " + inSentence(key);
    return lacking.join(", ");
}

CompareTable compareCards(const std::vector<const LibraryCard *> &cards, Units units)
{
    CompareTable t;
    for (const LibraryCard *c : cards)
        t.columns << c->card.name;
    for (const QString &key : order) {
        CompareRow row;
        bool any = false;
        for (const LibraryCard *c : cards) {
            const auto it = c->card.values.find(key);
            any = any || it != c->card.values.end();
            row.cells << (it == c->card.values.end() ? QString("-") : number(it->second.value));
        }
        if (!any)
            continue;
        const QString unit = valueUnit(key, units);
        row.label = unit.isEmpty() ? valueLabel(key) : QString("%1 (%2)").arg(valueLabel(key), unit);
        t.rows.push_back(row);
    }
    return t;
}

QStringList remembered(const QStringList &recent, const QString &key)
{
    QStringList out = {key};
    for (const QString &k : recent)
        if (k != key && out.size() < 5)
            out << k;
    return out;
}

QString cardKey(const LibraryCard &card)
{
    const QString file = QFileInfo(card.path).fileName();
    const QString library = card.libraryId.isEmpty() ? card.library : card.libraryId;
    return library + ":" + (card.group.isEmpty() ? file : card.group + "/" + file);
}

QString libraryCardPath(const QString &key, const std::vector<LibraryFolder> &folders)
{
    const QString library = key.section(':', 0, 0), within = key.section(':', 1);
    if (within.isEmpty())
        return {};
    for (const LibraryFolder &f : folders) {
        if ((f.id.isEmpty() ? f.name : f.id) != library)
            continue;
        const QString root = QDir::cleanPath(f.path);
        const QString path = QDir::cleanPath(root + "/" + within);
        if (path.startsWith(root + "/") && QFileInfo(path).isFile())
            return path;
    }
    return {};
}

CardLink cardLink(const Material &material, const QString &studyFolder, const std::vector<LibraryFolder> &folders,
                  QString *libraryPath)
{
    if (libraryPath)
        libraryPath->clear();
    if (material.library.isEmpty() || material.card.isEmpty())
        return CardLink::None;
    const QString found = libraryCardPath(material.library, folders);
    if (found.isEmpty())
        return CardLink::Missing;
    if (libraryPath)
        *libraryPath = found;
    QFile a(found), b(QDir(studyFolder).filePath(material.card));
    if (!a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly))
        return CardLink::Differs;
    return a.readAll() == b.readAll() ? CardLink::Matches : CardLink::Differs;
}

} // namespace gf::core
