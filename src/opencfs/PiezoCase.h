#pragma once

// A piezoelectric step (study spec 4.20) as openCFS solves it: how solids move and
// the potential in the ceramic ones, each with the other (its mechanic and
// electrostatic, joined by piezoDirect). Every solid moves; only ceramic has a
// potential. Still, under voltages, forces and pressures; or its resonances.
//
// The stress, the charges and each resonance's own frequency are worked out here
// from the movement and the potential, by the elements' own shapes.

#include "core/Ceramic.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QString>

#include <array>
#include <optional>
#include <vector>

#include <vtkType.h>

namespace gf::opencfs {

// What fills some of the solids: a material, and for a ceramic the way it is poled.
struct PiezoPart {
    QString material;
    bool ceramic = false;
    gf::core::PoledCeramic is;  // a metal's: its stiffness, and no coupling
    double density = 0;         // kg/m3; 0 where not given and not needed
};

struct PiezoElectrode {
    QString group;
    double volts = 0;
    bool unconnected = false;
    bool outside = true;  // of the mesh; or between two solids
    std::vector<vtkIdType> nodes;
};

struct PiezoCase {
    QString mesh, input, materials;  // job.msh, job.xml, mat.xml
    std::vector<PiezoPart> parts;    // "r1" ...
    std::vector<int> partOf;         // each cell's, from 0
    std::vector<vtkIdType> charged;  // the points with a potential: the ceramic's
    std::vector<PiezoElectrode> electrodes;
    bool resonances = false;
    int free = 0;      // ways the parts can move with nothing bent: a resonance at 0 Hz each
    double shift = 0;  // Hz, where the search starts
    bool ok() const { return !input.isEmpty(); }
};

PiezoCase piezoCase(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error);

// What openCFS gave: still, or for one resonance.
struct PiezoState {
    std::vector<double> moved;      // m, three to a point
    std::vector<double> potential;  // V, one to each of PiezoCase::charged
    double frequency = 0;           // Hz
};

struct PiezoAnswers {
    struct Largest {
        QString material;
        double stress = 0;  // von Mises, Pa
        std::array<double, 3> at{};
    };
    std::vector<double> volts, charges;  // V, C: each electrode's; still only
    double moved = 0;                    // m, the furthest
    std::array<double, 3> movedAt{};
    std::vector<Largest> largest;        // still only
    std::optional<double> capacitance;   // F, between two potentials, with no load
    struct Resonance {
        double frequency = 0;
        double checked = 0;  // from the shape itself: what bends over what moves
    };
    std::vector<Resonance> resonances;
};

// "DISP" in the study's lengths, "potential" and, still, "STRESS" in its stress. A
// resonance's shape has its furthest movement made 1; those at 0 Hz are left out.
gf::core::ResultsSeries piezoResults(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const PiezoCase &made,
                                     const std::vector<PiezoState> &states, PiezoAnswers *answers, QString *error);

} // namespace gf::opencfs
