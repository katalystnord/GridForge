#pragma once

// Values by direction (study spec 4.3), for a material that somebody has given
// them: nine, by FreeCAD's names (its OrthotropicLinearElastic model), along
// the material's own X, Y and Z; and how those are turned in a part, where the
// study says so. Nothing here is asked of a material without them.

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

// How a material's own X, Y and Z are turned in a part: as the model's x, y and z
// where nobody says. Y is made square to X; or, with a `center`, it points straight
// out from the line through that point along X, as in a tube wound about its axis.
struct Orientation {
    std::array<double, 3> x{1, 0, 0}, y{0, 1, 0};
    std::optional<std::array<double, 3>> center;
};
// X, Y and Z at a point, each of length 1; none on that line itself.
std::optional<std::array<std::array<double, 3>, 3>> orientationAxes(const Orientation &o, const std::array<double, 3> &at);
// "X along x, Y along y" or "X along z, Y out from the line through 0, 0, 0".
QString orientationWords(const Orientation &o);

// A direction as it is typed: an axis ("x", "-y") or three numbers, not all 0; and any three numbers.
std::optional<std::array<double, 3>> parseWay(const QString &text);
std::optional<std::array<double, 3>> parseThree(const QString &text);
// The same, to be typed again.
QString wayText(const std::array<double, 3> &way);

// `now` (none: nobody has said) with its X, or its Y, along `way`. The other, where it is not said or
// now points the same way, goes along the model's axis most square to it. One about a line keeps the
// line as its X turns, and is straight once its Y is said.
Orientation turnedX(const std::optional<Orientation> &now, const std::array<double, 3> &way);
Orientation turnedY(const std::optional<Orientation> &now, const std::array<double, 3> &way);

// The output a step asks for the stress along the material's own axes by.
extern const char *const kStressInMaterialAxes;  // "stress in material axes"
// And for a film's stress at both sides of each layer, each layer's its own.
extern const char *const kStressByLayer;  // "stress by layer"

// The model's axis most square to `v`; of two as square, the first.
std::array<double, 3> mostSquare(const std::array<double, 3> &v);

} // namespace gf::core
