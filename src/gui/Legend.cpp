#include "gui/Legend.h"

#include "core/Stress.h"
#include "gui/ColorMap.h"
#include "gui/CurvePlot.h"

#include <QRegularExpression>

#include <cmath>
#include <map>

namespace gf::gui {

namespace {

enum class Kind { None, Stress, Length, Force, Speed, Temperature, HeatFlux, HeatFlow, Volts, Field, Current, HeatMade, Tesla };

struct Known {
    const char *name;
    Kind kind;
};

const std::map<QString, Known> &knownFields()
{
    // CalculiX's (FrdToVtk), the OpenFOAM toolkit's (DualResults) and
    // GridForge's own (core/Stress), as ResultsFile offers them.
    static const std::map<QString, Known> known{
        {"von Mises stress (derived)", {"von Mises stress", Kind::Stress}},
        // Shaken (study spec 4.12): the most of each point's cycle.
        {gf::core::kCycleVonMisesName, {"Largest von Mises stress", Kind::Stress}},
        {gf::core::kCycleDisplacementName, {"Largest displacement", Kind::Length}},
        {QString(gf::core::kCycleShapeName) + " (magnitude)", {"Displacement, furthest out", Kind::Length}},
        // At random: each point's root mean square, whichever way.
        {gf::core::kRandomVonMisesName, {"von Mises stress, 1 sigma", Kind::Stress}},
        {gf::core::kRandomDisplacementName, {"Displacement, 1 sigma", Kind::Length}},
        {gf::core::kRandomAccelerationName, {"Acceleration, 1 sigma, g", Kind::None}},
        // A trained model's (core/ReducedModel).
        {"von Mises stress, standard deviation (predicted)", {"How sure: one standard deviation", Kind::Stress}},
        {"DISP (magnitude)", {"Displacement", Kind::Length}},
        {"displacement (magnitude)", {"Displacement", Kind::Length}},
        {"PE", {"Equivalent plastic strain", Kind::None}},
        {"DUCT", {"How near to tearing (1: it tears)", Kind::None}},
        {"CPRESS", {"Contact pressure", Kind::Stress}},
        {"COPEN", {"Contact opening", Kind::Length}},
        {"FORC (magnitude)", {"Force", Kind::Force}},
        {"reaction (magnitude)", {"Reaction force", Kind::Force}},
        // Heat's (study spec 4.11): ResultsFile shows ccx's kelvin in Celsius.
        {"NDTEMP", {"Temperature", Kind::Temperature}},
        {"FLUX (magnitude)", {"Heat flux", Kind::HeatFlux}},
        {"RFL", {"Heat into the part, per node", Kind::HeatFlow}},
        // A flow's (DualResults' dualFlowResults).
        {"speed", {"Speed", Kind::Speed}},
        {"velocity (magnitude)", {"Speed", Kind::Speed}},
        {"pressure", {"Pressure", Kind::Stress}},
        // An electric field's (opencfs/ElectricCase).
        {"potential", {"Potential", Kind::Volts}},
        {"field strength", {"Electric field", Kind::Field}},
        {"electric field (magnitude)", {"Electric field", Kind::Field}},
        {"current density (magnitude)", {"Current density", Kind::Current}},
        {"heat made", {"Heat made", Kind::HeatMade}},
        // A magnetic field's (opencfs/MagneticCase).
        {"flux density", {"Magnetic flux density", Kind::Tesla}},
        {"magnetic flux density (magnitude)", {"Magnetic flux density", Kind::Tesla}},
        // A resonance's (opencfs/AcousticCase): a shape has no size of its own.
        {"sound pressure", {"Sound pressure, its largest 1", Kind::None}},
    };
    return known;
}

} // namespace

LegendTitle legendTitle(const QString &field, gf::core::Units units)
{
    const auto it = knownFields().find(field);
    if (it == knownFields().end())
        return {field, {}};
    const bool metres = units == gf::core::Units::MetreNewtonSecond;
    QString unit;
    switch (it->second.kind) {
    case Kind::Stress: unit = metres ? "Pa" : "MPa"; break;
    case Kind::Length: unit = metres ? "m" : "mm"; break;
    case Kind::Force: unit = "N"; break;
    case Kind::Speed: unit = metres ? "m/s" : "mm/s"; break;
    case Kind::Temperature: unit = QString::fromUtf8("\u00b0C"); break;
    case Kind::HeatFlux: unit = metres ? "W/m^2" : "mW/mm^2"; break;
    case Kind::HeatFlow: unit = metres ? "W" : "mW"; break;
    case Kind::Volts: unit = "V"; break;
    case Kind::Field: unit = metres ? "V/m" : "V/mm"; break;
    case Kind::Current: unit = metres ? "A/m^2" : "A/mm^2"; break;
    case Kind::HeatMade: unit = metres ? "W/m^3" : "mW/mm^3"; break;
    case Kind::Tesla: unit = "T"; break;
    case Kind::None: break;
    }
    return {it->second.name, unit};
}

QString usualColorMap(const QString &field)
{
    const auto it = knownFields().find(field);
    switch (it == knownFields().end() ? Kind::None : it->second.kind) {
    case Kind::Temperature:
    case Kind::HeatFlux:
    case Kind::HeatMade: return QStringLiteral("heat");
    case Kind::Speed: return QStringLiteral("viridis");
    case Kind::Field:
    case Kind::Current: return QStringLiteral("violet");
    case Kind::Tesla: return QStringLiteral("teal");
    default: return QString::fromLatin1(colorMaps().front().key);
    }
}

bool signedField(const QString &field)
{
    return field == "pressure" || field == "sound pressure" || field == "RFL";
}

std::vector<double> legendLabels(double lo, double hi)
{
    if (!(hi > lo))
        return {lo};
    // An end that is nothing beside the range is a solver's rounding, where
    // the part is held: "5.916e-10" for 0 (seen 2026-12-26).
    for (double *end : {&lo, &hi})
        if (std::abs(*end) < 1e-6 * (hi - lo))
            *end = 0;
    // Round values a step apart, about eight over the range; none within
    // a third of a step of either end, which is written as it is.
    std::vector<double> labels{lo};
    const std::vector<double> ticks = niceTicks(lo, hi, 8);
    const double step = ticks.size() > 1 ? ticks[1] - ticks[0] : hi - lo;
    for (double t : ticks)
        if (t > lo + step / 3 && t < hi - step / 3)
            labels.push_back(t);
    labels.push_back(hi);
    return labels;
}

QStringList legendNote(const QString &field, const QStringList &provenance)
{
    if (provenance.isEmpty())
        return {};
    QStringList note;
    bool cells = false, frd = false;
    QString derivedFrom;
    bool derivedSaid = false;
    for (const QString &line : provenance) {
        if (line.startsWith("note:") && line.contains("cell's centre to the node"))
            cells = true;
        if (line.startsWith("source:") && line.trimmed().endsWith(".frd"))
            frd = true;
        if (line.startsWith("derived by GridForge:") && line.contains(field)) {
            derivedSaid = true;
            const QRegularExpressionMatch m = QRegularExpression(", from (\\S+)$").match(line);
            if (m.hasMatch())
                derivedFrom = m.captured(1);
        }
    }
    // ccx extrapolates its elements' values (stress, strain) from the
    // integration points to the nodes for the .frd (calculix/FrdToVtk.h);
    // its displacements and forces are the nodes' own. The contact fields
    // are not said either way. The OpenFOAM toolkit carries each cell's
    // value from its centre to the node (its results' note).
    const bool nodal = field.startsWith("DISP") || field.contains("displacement") || field.startsWith("FORC") || field == "NDTEMP" || field == "RFL" || field == "CPRESS" || field == "COPEN";
    note << (cells            ? QStringLiteral("At the nodes, carried from the cell centres")
             : frd && !nodal ? QStringLiteral("At the nodes, extrapolated by the solver")
                             : QStringLiteral("At the nodes"));
    if (field.contains("(derived)") || derivedSaid)
        note << (derivedFrom.isEmpty() ? QStringLiteral("Derived by GridForge")
                                       : QStringLiteral("Derived by GridForge from %1").arg(derivedFrom));
    return note;
}

QString resultsSource(const QString &resultsFile, const QString &solver, const QString &trust)
{
    const QRegularExpressionMatch m =
        QRegularExpression("/steps/([^/]+)/runs/(\\d+)/results/[^/]+$").match(QString(resultsFile).replace('\\', '/'));
    if (!m.hasMatch())
        return solver.isEmpty() ? QString() : QStringLiteral("Solved by %1").arg(solver);
    const QString run = QStringLiteral("%1, run %2").arg(m.captured(1), m.captured(2));
    return solver.isEmpty() ? run : QStringLiteral("%1, %2 by %3").arg(run, trust == "derived" ? trust : QStringLiteral("solved"), solver);
}

QString legendNoteLine(const QString &name, const QStringList &note)
{
    if (note.isEmpty())
        return {};
    QStringList lower;
    for (const QString &n : note)
        lower << (n.isEmpty() ? n : n.left(1).toLower() + n.mid(1));
    return name + ": " + lower.join("; ");
}

} // namespace gf::gui
