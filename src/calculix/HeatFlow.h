#pragma once

// The heat through each face held at a temperature (study spec 4.11): what
// must be put in, or taken out, to hold it there. The sum of ccx's RFL
// over the group's nodes, less the heat its loads put in at those nodes:
// ccx's RFL is what flows on into the part from a node, whoever gave it.
// (A ball held all over, 2000 mW made in it: RFL alone says 1558 mW out.)

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QString>

#include <vector>

namespace gf::calculix {

struct HeldHeat {
    QString group;
    double temperature = 0;  // held at, in kelvin
    double flow = 0;         // into the part, mW (mm-N-s) or W (m-N-s)
    int shared = 0;          // nodes counted with a group before it, not here
};

// One per temperature load of the step, in its order, at the last time
// point. A node two of them hold is counted once, with the first, so that
// the flows add up to the whole. Empty when the step is not one of heat's
// or its results hold no RFL (not asked for as an output). `mesh` is the
// one the deck was written from, its groups' sets with it.
std::vector<HeldHeat> heatThroughHeld(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                      const gf::core::ResultsSeries &mesh);

// "Base, held at 120 °C: 2000 mW into the part".
QString heldHeatWords(const HeldHeat &held, gf::core::Units units);

} // namespace gf::calculix
