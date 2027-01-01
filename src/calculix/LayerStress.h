#pragma once

// A film's stress layer by layer (study spec 4.5, "stress by layer"): at both sides of every 15-node prism, from that
// prism's own points alone. ccx gives a node one stress, averaged over all that meets there, so between a skin and a
// core it is neither's. Along the film and across it the axes are the film's own, and turn with it as it bends.

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <array>
#include <vector>

namespace gf::calculix {

// On the prisms, at the side a film's layers begin at and at the far one: X, Y, THROUGH, XY, Y-THROUGH, X-THROUGH.
// X is the material's own X laid in the film (the model's x where nobody turned it), THROUGH away from the first side.
// Pulled apart through the film is above 0. What goes through the film, the shears and the pull, is what balances how
// the stress along it changes from place to place and how it is bent, as laminate theory has it: a thin prism's own
// scatters by many times what there is. None (NaN) where neither side of the film is left free to begin from.
extern const char *const kFilmStressFirst;  // "STRESS in the film, first side (derived)"
extern const char *const kFilmStressFar;    // "STRESS in the film, far side (derived)"

// What ccx printed by *EL PRINT, S: a block for each time, each element's stress at its points (xx, yy, zz, xy, xz, yz).
struct PointStresses {
    double time = 0;
    std::vector<std::pair<long long, std::vector<std::array<double, 6>>>> elements;
};
std::vector<PointStresses> pointStresses(const QByteArray &dat);

// Six numbers at the two sides, in the middle of a prism's triangle, from its nine points (ccx's gauss3d8: three in
// the plane at each of three heights): by the curve through the three heights.
std::array<std::array<double, 6>, 2> prismSides(const std::vector<std::array<double, 6>> &nine);

// When each step of a deck ends, and whether it counts large displacements (NLGEOM). Where it does not, the film is
// taken as it was made: what its own bending would press it together by is not in such a solve.
std::vector<std::pair<double, bool>> largeSteps(const QByteArray &deck);

// Puts both on the results where a step asks for them. What there is to say, for each layer and each border between two
// layers, in words and in `report`; empty, with *why, where it cannot be told.
QStringList addLayerStress(gf::core::ResultsSeries &results, const gf::core::Setup &setup, const QByteArray &dat, const QByteArray &deck, QJsonObject *report, QString *why);

} // namespace gf::calculix
