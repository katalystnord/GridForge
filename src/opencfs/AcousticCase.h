#pragma once

// An acoustic resonance step (study spec 4.18) as openCFS solves it: the
// frequencies the air (or water) in a closed or partly open space rings at,
// and the shape of its pressure at each,
//   div (grad p / density) + (2 pi f)^2 p / (density c^2) = 0,
// the walls rigid, the pressure 0 at an opening. openCFS (MIT) is run as its
// own program, never linked (ElectricCase.h).
//
// A space with no opening also "rings" at 0 Hz, its pressure the same
// everywhere: one such for every piece of the mesh without one. They are
// asked for besides, and left out.
//
// Units: the case is in SI. The speed of sound is in m/s in every study.

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace gf::opencfs {

struct AcousticCase {
    QString mesh;       // job.msh
    QString input;      // job.xml
    QString materials;  // mat.xml
    int regions = 0;
    std::vector<double> speed, density;  // each cell's: m/s, and kg/m3 or 1 where one fluid fills it all
    int closed = 0;                      // pieces with no opening: resonances at 0 Hz to leave out
    double shift = 0;                    // Hz: the resonances nearest above it are looked for
    // Up to where the coarsest element still follows a wave, Hz: five to its
    // length for quadratic elements, ten for linear.
    double resolved = 0;
    bool ok() const { return !input.isEmpty(); }
};
AcousticCase acousticCase(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error);

struct Resonance {
    double frequency = 0;  // Hz, openCFS's
    double checked = 0;    // Hz, from its shape: the two energies held against each other
};

// One time point for each resonance, the lowest first, its time the frequency:
// "sound pressure", its largest made 1, since a shape has no size of its own.
gf::core::ResultsSeries acousticResults(const gf::core::ResultsSeries &mesh, const AcousticCase &made, int modes,
                                        const std::vector<double> &frequencies,
                                        const std::vector<std::vector<double>> &pressures, double toMeters,
                                        std::vector<Resonance> *found, QString *error);

} // namespace gf::opencfs
