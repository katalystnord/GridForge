#pragma once

// Materials stiffer one way than another: wood, plywood, fiber composites,
// printed parts (study spec 4.3, "By direction"). Nine values by FreeCAD's
// names (its OrthotropicLinearElastic model) along the material's own X, Y
// and Z; and, for each part made of one, which way those lie in it. For wood
// X is along the grain, Y across the growth rings and Z along them.

#include <QString>
#include <QStringList>

#include <array>
#include <optional>

namespace gf::core {

struct Material;

// YoungsModulusX, Y, Z, PoissonRatioXY, XZ, YZ, ShearModulusXY, XZ, YZ.
const QStringList &valuesByDirection();
// Whether a material's stiffness goes by direction: any of the nine given.
bool byDirection(const Material &material);

// Its nine numbers, as the study's units have them. The Poisson's ratio XY is
// how much it narrows along Y for its stretch along X, pulled along X.
struct NineValues {
    double ex = 0, ey = 0, ez = 0;
    double nxy = 0, nxz = 0, nyz = 0;
    double gxy = 0, gxz = 0, gyz = 0;
};
// None, and why, where one is missing or no material can have them: one that
// gave energy back when strained (Abaqus's stability conditions, the same).
std::optional<NineValues> nineValues(const Material &material, QString *why);
// The same material said with Y, Z and X as its first, second and third axis:
// what a solver's axes about a line ask (out from it, round it, along it).
NineValues aboutALine(const NineValues &v);

// Which way a part's material lies. X is `along`. Y is `across`, made square to
// it; or, with a `center`, straight out from the line through it along X: a log
// round its pith.
struct Grain {
    std::array<double, 3> along{1, 0, 0}, across{0, 1, 0};
    std::optional<std::array<double, 3>> center;
};
// X, Y and Z at a point, each of length 1; none on the pith itself.
std::optional<std::array<std::array<double, 3>, 3>> grainAxes(const Grain &grain, const std::array<double, 3> &at);
// "along x, across y" or "along z, round the pith through 0, 0, 0".
QString grainWords(const Grain &grain);

// A direction as it is typed: an axis ("x", "-y") or three numbers, not all 0; and any three numbers.
std::optional<std::array<double, 3>> parseWay(const QString &text);
std::optional<std::array<double, 3>> parseThree(const QString &text);
// The same, to be typed again.
QString wayText(const std::array<double, 3> &way);

// `now` (none yet: a material just given) with its X, or its Y, laid along `way`. What is not said
// yet, or now lies the same way, is laid along the part's axis most square to it; one that lies
// round a pith keeps it as its X turns, and lies straight once its Y is said.
Grain laidAlong(const std::optional<Grain> &now, const std::array<double, 3> &way);
Grain laidAcross(const std::optional<Grain> &now, const std::array<double, 3> &way);

} // namespace gf::core
