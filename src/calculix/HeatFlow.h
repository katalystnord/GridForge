#pragma once

// The heat through each face held at a temperature (study spec 4.11): what
// must be put in, or taken out, to hold it there. The sum of ccx's RFL
// over the group's nodes, less the heat its loads put in at those nodes:
// ccx's RFL is what flows on into the part from a node, whoever gave it.
// (A ball held all over, 2000 mW made in it: RFL alone says 1558 mW out.)

#include "calculix/DeckWriter.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/TimeTable.h"

#include <QString>

#include <vector>

namespace gf::calculix {

struct HeldHeat {
    QString group;
    double temperature = 0;  // held at, in kelvin
    double flow = 0;         // into the part, mW (mm-N-s) or W (m-N-s)
    int shared = 0;          // nodes counted with a group before it, not here
    bool inCavity = false;   // it radiates in a cavity too, which is in the flow
};

// One per temperature load of the step, in its order, at one time point, the
// last if none is named. A node two of them hold is counted once, with the first, so that
// the flows add up to the whole. Empty when the step is not one of heat's
// or its results hold no RFL (not asked for as an output). `mesh` is the
// one the deck was written from, its groups' sets with it.
std::vector<HeldHeat> heatThroughHeld(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                      const gf::core::ResultsSeries &mesh, int point = -1);

// The heat a group's faces take from the others of their cavity, into the part:
// ccx's RFL at their nodes less what else is put in there. A group with a node
// held at a temperature is left out: there RFL does not tell the two apart.
struct CavityHeat {
    QString group, cavity;
    double flow = 0;
};
std::vector<CavityHeat> heatFromCavities(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                         const gf::core::ResultsSeries &mesh, int point = -1);
// What each contact pair passes at one time point, the last if none is named;
// empty when the step is not one of heat's, or gives no temperatures.
std::vector<ContactHeat> heatAcrossContacts(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                            const gf::core::ResultsSeries &mesh, int point = -1);
// "Rod to Sleeve: 2000 mW across, 1.2 K between them; 98 % of Rod is across from
// Sleeve, at most 0.02 mm apart".
QString contactHeatWords(const ContactHeat &heat, gf::core::Units units);

// "Ball, in cavity A: 2000 mW to the others".
QString cavityHeatWords(const CavityHeat &heat, gf::core::Units units);

// A step over time, a row to each time kept: the hottest, the coldest and the
// average over the volume, in kelvin; the heat into the part at each held
// face; the largest displacement and von Mises stress, where there are any.
// ccx's heat at a held face leaves out what warms its own nodes in the first
// instant (3.9e4 of 6.0e5 mJ on the column); from then on it is all of it.
gf::core::TimeTable heatOverTime(const gf::core::ResultsSeries &series, const gf::core::Setup &setup,
                                 const gf::core::ResultsSeries &mesh);

// Heat runs from hot to cold, so with none made or taken in the part nothing
// in it gets hotter or colder than what it began at, is held at or is bathed
// in. Quadratic elements overshoot that where they are too large for a step in
// time: said where it is over a hundredth of that span. Empty: it does not.
QString heatBeyondItsBounds(const gf::core::TimeTable &table, const gf::core::Setup &setup);

// What to do when ccx gives up on a step that radiates ("too many cutbacks":
// strong heat from a cold start); empty for anything else.
QString radiationGaveUp(const QString &words, const gf::core::Setup &setup);

// "Base, held at 120 °C: 2000 mW into the part".
QString heldHeatWords(const HeldHeat &held, gf::core::Units units);

} // namespace gf::calculix
