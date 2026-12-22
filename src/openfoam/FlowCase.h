#pragma once

// A study's flow step (study spec 4.10) as OpenFOAM®'s incompressible
// solver takes it: the incompressibleFluid solver module of the OpenFOAM
// Foundation's OpenFOAM (written against version 14, its tutorial
// incompressibleFluid/pitzDailySteady and its source), steady and
// laminar, SIMPLE (consistent) until the residuals are under control. The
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
    // The force on each named group of walls: OpenFOAM's `forces` function
    // of this name in the case.
    struct WallForce {
        QString group, function;
    };
    std::vector<WallForce> forces;
    // What each group was given, in words, for the job's log.
    QStringList said;
};

// The case for `setup`'s flow step on `mesh` (its points in the study's
// lengths). An empty case (no files), with *error, if the set-up asks
// for what this solver does not do here.
FlowCase flowCase(const gf::core::Setup &setup, const gf::core::PolyMesh &mesh, QString *error);

// A surfaceFieldValue.dat as OpenFOAM writes it: each line's time (the
// iteration, in a steady solve) and value, comments skipped.
std::vector<std::pair<double, double>> surfaceValues(const QByteArray &text);

// A forces.dat as OpenFOAM writes it: each line's time and the force on
// its patches, in newtons, the pressure's part and the friction's (its
// moments not read); comments, and lines cut short, skipped.
struct ForceValue {
    double time = 0;
    std::array<double, 3> pressure{}, friction{};
};
std::vector<ForceValue> forceValues(const QByteArray &text);

// How far a steady solve has come, from foamRun's log: the iterations
// begun, the latest iteration's first initial residuals (the largest of
// the velocity's components, and the pressure's: what SIMPLE's control
// compares), and whether OpenFOAM said it converged, and in how many.
struct FlowProgress {
    int iterations = 0;
    double velocity = 1, pressure = 1;
    bool converged = false;
    int convergedAt = 0;
    bool pressureSeen = false;  // this iteration's first pressure read
};

// `p` brought on by `lines`, whole lines of the log in order.
void followFlow(FlowProgress &p, const QString &lines);

} // namespace gf::openfoam
