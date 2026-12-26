#pragma once

// A hyperfoam's terms (study spec 4.3) fitted to a measured compression test: engineering
// strain and stress of a block pressed one way, its sides free. As Abaqus does it
// (theory guide 4.6.2): the least squares of the error relative to the stress, so that the soft
// start counts as much as the stiff end; one Poisson's ratio for every term, 0 unless
// known, as a pressed foam hardly widens. No term is given a mu below 0, so that the foam
// stiffens or holds in every direction, whatever is done to it (docs/foams.md).

#include "core/Setup.h"

#include <QString>

#include <array>
#include <optional>
#include <vector>

namespace gf::core {

// The engineering stress at one stretch (0.7: pressed by 30 %), the sides free; every term
// with the first's Poisson's ratio.
double foamStress(const std::vector<FoamTerm> &terms, double stretch);

struct FoamFit {
    std::vector<FoamTerm> terms;
    double mean = 0, worst = 0;  // the error relative to the measured stress; the mean a root mean square
    double worstAt = 0;          // the strain it is worst at
    double least = 1, most = 1;  // the stretches the curve spans
};

// Rows of strain and stress, compression both above 0 or both below; with any strain below
// 0, one above is a pull. `terms` 1 to 3, or 0: as few as do. None, with *error, for
// rows that are no such curve.
std::optional<FoamFit> fitFoam(const std::vector<std::array<double, 2>> &rows, double poisson, int terms, QString *error);

// "2 terms, within 1.3 % in the mean, 4.1 % at the worst (at 5 % strain), pressed by up to 60 %".
QString foamFitWords(const FoamFit &fit);

} // namespace gf::core
