#pragma once

// A study's flow step (study spec 4.10) as OpenFOAM®'s incompressible
// solver takes it: the incompressibleFluid solver module of the OpenFOAM
// Foundation's OpenFOAM (written against version 14, its tutorial
// incompressibleFluid/pitzDailySteady and its source), steady or over time
// (a step's overTime: backward differences in time, each step gone over until
// settled, docs/flow-over-time.md), laminar or turbulent by k-omega SST (as
// its drivaerFastback and motorBikeSteady), a steady one by SIMPLE
// (consistent) until the residuals are under control. The
// files are text, for a case whose mesh (constant/polyMesh) has a patch
// for each geometry face, "Face<n>", as mesh/Dual makes it.
//
// What it takes: one flow step; one fluid, its kinematic viscosity and
// its density (the solver works with the pressure over the density, and
// the density gives it back); inlets, each a uniform speed into the
// fluid along each face's normal (flowRateInletVelocity's meanVelocity),
// the pressure free (zero gradient); outlets, each a static pressure, the
// velocity free; planes of symmetry; every other face a wall, the fluid
// still on it (noSlip). Anything else is refused by name.
//
// Units: the case is in SI, as OpenFOAM reads it: speeds in m/s, the
// viscosity in m^2/s, the pressure over the density in m^2/s^2. A study
// in mm-N-s has its speeds times 1e-3, viscosities times 1e-6,
// pressures (MPa) times 1e6 and densities (t/mm^3) times 1e12.

#include "core/PolyMesh.h"
#include "openfoam/FieldFile.h"
#include "core/Setup.h"

#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <utility>
#include <vector>

namespace gf::openfoam {

// The residual control: SIMPLE stops when the initial residuals of the
// pressure and of every velocity component are under these.
constexpr double kFlowPressureResidual = 1e-5;
constexpr double kFlowVelocityResidual = 1e-6;
// A turbulent flow's: the pressure as strictly; the velocity's as
// pitzDailySteady's, for the components across the stream, near nothing,
// hover at 1e-4 of their own size on a flow long settled (a pipe at Re
// 1e5, 1000 iterations, 2026-12-23); k's and omega's as drivaerFastback's.
constexpr double kTurbulentVelocityResidual = 1e-3;
constexpr double kTurbulenceResidual = 1e-4;

// The two lines of OpenFOAM, whose cases differ in names, not in numbers:
// the Foundation's (foamRun with a solver module; written against 14) and
// OpenCFD's (simpleFoam; written against v2512), which has a build for
// Windows.
enum class Line { Foundation, OpenCfd };

struct FlowCase {
    // Each file of the case but its mesh, by its path in the case.
    std::map<QString, QString> files;
    // The patches that must be of a type other than "patch": walls and
    // planes of symmetry.
    std::map<QString, QString> patchTypes;
    // The patches the fluid comes in through, leaves through, and is held
    // still on, by name.
    QStringList inlets, outlets, walls;
    // The fluid's density, kg/m^3: the solver's pressure times it is the
    // pressure in pascals.
    double density = 0;
    // The pressure the case is solved about, over the density (m^2/s^2):
    // taken off the outlets', to be added to the pressures the solver gives,
    // so that a drop of a pascal keeps its digits beside megapascals.
    double referencePressure = 0;
    // The force on each named group of walls: OpenFOAM's `forces` function
    // of this name in the case.
    struct WallForce {
        QString group, function;
        std::array<double, 3> reference{};  // the referencePressure's part of it, newtons
    };
    std::vector<WallForce> forces;
    // Its turbulence model, empty if laminar, and the residuals its SIMPLE
    // loop stops on.
    QString turbulence;
    double pressureResidual = kFlowPressureResidual, velocityResidual = kFlowVelocityResidual;
    // Over time: the step it is solved with, s (the longest, where a largest
    // Courant number cuts it), so that every time kept is landed on. 0: steady.
    double timeStep = 0;
    // The solver, as the results name it, and the file `forces` writes.
    QString solver = "incompressibleFluid", forceFile = "forces.dat";
    // The Reynolds number, where a length for it is known, and of what: a
    // channel's inlet, its hydraulic diameter 4 A / P, P the part of its
    // edge on a wall; a body in a stream, its largest extent.
    double reynolds = 0;
    bool body = false;
    // What each group was given, in words, for the job's log.
    QStringList said;
};

// The case for `setup`'s flow step on `mesh` (its points in the study's
// lengths), as `line` of OpenFOAM reads it. An empty case (no files), with *error, if the set-up asks
// for what this solver does not do here.
FlowCase flowCase(const gf::core::Setup &setup, const gf::core::PolyMesh &mesh, QString *error,
                  Line line = Line::Foundation);

// What a laminar flow at too high a Reynolds number, or a gas too fast to
// be incompressible, is told; empty where there is nothing to say. A pipe's
// flow is laminar to about 2300; a sphere's wake begins to shed eddies at
// about 270 (Johnson and Patel, J. Fluid Mech. 378, 1999), a cylinder's sooner.
constexpr double kLaminarChannel = 2300, kLaminarBody = 270;
QString reynoldsWords(const FlowCase &flow);
QString speedWords(const FlowCase &flow, double fastest);  // m/s

// A surfaceFieldValue.dat as OpenFOAM writes it: each line's time (the
// iteration, in a steady solve) and value, comments skipped.
std::vector<std::pair<double, double>> surfaceValues(const QByteArray &text);

// A forces.dat as OpenFOAM writes it: each line's time and the force on
// its patches, in newtons, the pressure's part and the friction's (its
// moments not read); comments, and lines cut short, skipped. OpenCFD's
// force.dat too: the whole force, then the same two parts.
struct ForceValue {
    double time = 0;
    std::array<double, 3> pressure{}, friction{};
};
std::vector<ForceValue> forceValues(const QByteArray &text);

// How far from the walls the first cells' centres are, in the units a
// turbulent wall flow is measured in (y+): OpenFOAM's yPlus function's
// yPlus.dat, the last time's line for each wall patch; or, `overTime`, what
// each wall saw at any of the times written after 0: the least, the most, and
// the mean of the averages.
struct WallDistance {
    QString patch;
    double least = 0, most = 0, average = 0;
};
std::vector<WallDistance> wallDistances(const QByteArray &text, bool overTime = false);
// What that says of the result, in words, and whether it is a warning. From
// 30 to 300 the wall function stands in for the flow at the wall. To resolve
// it, y+ about 1 (the usual advice) is not enough here: omega rises as 1/y^2
// to the wall, and a developed pipe's friction at Re 1e5 came out 8 % low in
// OpenFOAM at y+ 1. The same model in one dimension: 4 to 9 % low from 0.5
// to 3, 1.4 % at 0.2, and up to 30 % high from 5 to 20
// (examples/pipe-turbulent/wall-spacing.py; 2026-12-23).
constexpr double kResolvedTo = 0.2, kWallLawFrom = 30, kWallLawTo = 300;
struct WallWords {
    QString text;
    bool warning = false;
};
// How many times larger omega is anywhere inside the flow than on its walls
// and inlets, which are what it comes from. Past kRanAway the turbulence model
// has blown up in some cells: OpenFOAM goes on without a word, its residuals
// taken relative to those, near nothing, and never solves the turbulence again
// (a square cylinder, omega 1e20, 2026-12-24). 0 where the field has none.
constexpr double kRanAway = 100;
double omegaOverItsSources(const FieldFile &omega, const QStringList &walls, const QStringList &inlets);

WallWords wallWords(const std::vector<WallDistance> &walls);

// How far a steady solve has come, from foamRun's log: the iterations
// begun, the latest iteration's first initial residuals (the largest of
// the velocity's components, and the pressure's: what SIMPLE's control
// compares), and whether OpenFOAM said it converged, and in how many.
struct FlowProgress {
    int iterations = 0;
    double velocity = 1, pressure = 1;
    double turbulence = 0;  // the larger of k's and omega's; 0 where there are none
    bool converged = false;
    int convergedAt = 0;
    bool pressureSeen = false;  // this iteration's first pressure read
    // Over time: the time reached, s, and the largest Courant number yet.
    double time = 0, courant = 0;
    int unsettled = 0;  // steps left before their passes had settled
};

// Whether a turbulent flow that ran out of iterations has settled all the
// same: its residuals, the turbulence's too, within ten times what was asked, and what it was solved
// for (the pressure drop, the forces) moved by no more than kSettledMove of
// itself over the last tenth of the iterations (`moved`, the most of them).
// Residuals of a turbulent flow may hover just over their mark for good.
constexpr double kSettledMove = 1e-3;
bool settled(const FlowProgress &p, const FlowCase &c, double moved);

// The set-up of the steady flow that a flow over time may start from: its
// first moment's inlets, held.
gf::core::Setup firstMoment(gf::core::Setup setup);
// A case's field file `file` with the inside of a solved one, `solved`: its
// boundary's conditions stay its own. Empty if either has no internalField.
QString startingFrom(const QString &file, const QString &solved);
// Why a solver ended by a signal, from the stack in its log: the numbers grew
// without end, or OpenFOAM itself crashed. Empty for neither. Every log names
// sigFpe at its top, where the trap for it is set; only the stack tells.
QString signalWords(const QString &log, bool flow);
// How many values a field file's inside lists; 0 when it is one value throughout
// or there is none.
qsizetype listedInside(const QString &field);
// A field file with every value in it, inside and on the boundary, times `factor`.
QString timesFactor(const QString &field, double factor);
// What each field goes with when every speed is multiplied: U and phi, the
// eddies' rate and viscosity once, the pressure and their energy squared.
int powerOfSpeed(const QString &field);

// `p` brought on by `lines`, whole lines of the log in order.
void followFlow(FlowProgress &p, const QString &lines);

} // namespace gf::openfoam
