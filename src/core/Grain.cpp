#include "core/Grain.h"

#include "core/Setup.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace gf::core {

namespace {

using Vec = std::array<double, 3>;

double dot(const Vec &a, const Vec &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// `v` without its part along the unit vector `n`, of length 1; none left if it lies along it.
std::optional<Vec> squareTo(const Vec &n, const Vec &v)
{
    const double d = dot(v, n), size = std::sqrt(dot(v, v));
    const Vec left{v[0] - d * n[0], v[1] - d * n[1], v[2] - d * n[2]};
    const double length = std::sqrt(dot(left, left));
    if (!(length > 1e-9 * size))
        return std::nullopt;
    return Vec{left[0] / length, left[1] / length, left[2] / length};
}

QString way(const Vec &v)
{
    int only = -1, given = 0;
    for (int k = 0; k < 3; ++k)
        if (v[size_t(k)] != 0)
            only = k, ++given;
    if (given == 1)
        return QString(v[size_t(only)] < 0 ? "-" : "") + QChar('x' + only);
    return QString("(%1, %2, %3)").arg(v[0]).arg(v[1]).arg(v[2]);
}

} // namespace

const QStringList &valuesByDirection()
{
    static const QStringList names{"YoungsModulusX", "YoungsModulusY", "YoungsModulusZ", "PoissonRatioXY", "PoissonRatioXZ",
                                   "PoissonRatioYZ", "ShearModulusXY", "ShearModulusXZ", "ShearModulusYZ"};
    return names;
}

bool byDirection(const Material &material)
{
    for (const QString &name : valuesByDirection())
        if (material.values.count(name))
            return true;
    return false;
}

std::optional<NineValues> nineValues(const Material &material, QString *why)
{
    auto fail = [&](const QString &text) {
        if (why)
            *why = text;
        return std::nullopt;
    };
    double v[9];
    QStringList lacking;
    for (int k = 0; k < 9; ++k) {
        const auto it = material.values.find(valuesByDirection()[k]);
        if (it == material.values.end())
            lacking << valuesByDirection()[k];
        else
            v[k] = it->second;
    }
    if (!lacking.isEmpty())
        return fail(QString("its stiffness goes by direction, and that takes nine values; it lacks %1").arg(lacking.join(", ")));
    for (int k : {0, 1, 2, 6, 7, 8})
        if (!(v[k] > 0) || !std::isfinite(v[k]))
            return fail(QString("%1 is %2; it is above 0").arg(valuesByDirection()[k]).arg(v[k]));
    // Each ratio against the two moduli it joins: past the root of theirs, it
    // is most often the other ratio of the pair (YX for XY).
    const int pairs[3][2] = {{0, 1}, {0, 2}, {1, 2}};
    for (int k = 0; k < 3; ++k) {
        const double nu = v[3 + k], most = std::sqrt(v[pairs[k][0]] / v[pairs[k][1]]);
        if (!(std::abs(nu) < most)) {
            const QString a(QChar('X' + pairs[k][0])), b(QChar('X' + pairs[k][1]));
            return fail(QString("PoissonRatio%1%2 is %3, and with these moduli no material has one of %4 or more. It is how much it narrows along "
                                "%2 when pulled along %1; pulled along %2 it is the other one, %2%1")
                            .arg(a, b).arg(nu).arg(most, 0, 'g', 4));
        }
    }
    const double left = 1 - v[3] * v[3] * v[1] / v[0] - v[4] * v[4] * v[2] / v[0] - v[5] * v[5] * v[2] / v[1]
                        - 2 * v[3] * v[5] * v[4] * v[2] / v[0];
    if (!(left > 0))
        return fail("its three Poisson's ratios are too large together: no material has them, one that did would push back less than nothing when pressed from all sides");
    return NineValues{v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8]};
}

NineValues aboutALine(const NineValues &v)
{
    // Out (Y), round (Z), along (X). A ratio read the other way round goes by
    // the moduli: nYX / EY = nXY / EX.
    NineValues out;
    out.ex = v.ey, out.ey = v.ez, out.ez = v.ex;
    out.nxy = v.nyz, out.nxz = v.nxy * v.ey / v.ex, out.nyz = v.nxz * v.ez / v.ex;
    out.gxy = v.gyz, out.gxz = v.gxy, out.gyz = v.gxz;
    return out;
}

std::optional<std::array<Vec, 3>> grainAxes(const Grain &grain, const Vec &at)
{
    const double length = std::sqrt(dot(grain.along, grain.along));
    if (!(length > 0))
        return std::nullopt;
    const Vec x{grain.along[0] / length, grain.along[1] / length, grain.along[2] / length};
    const Vec out = grain.center ? Vec{at[0] - (*grain.center)[0], at[1] - (*grain.center)[1], at[2] - (*grain.center)[2]} : grain.across;
    const std::optional<Vec> y = squareTo(x, out);
    if (!y)
        return std::nullopt;
    const Vec &b = *y;
    return std::array<Vec, 3>{x, b, Vec{x[1] * b[2] - x[2] * b[1], x[2] * b[0] - x[0] * b[2], x[0] * b[1] - x[1] * b[0]}};
}

QString grainWords(const Grain &grain)
{
    return "along " + way(grain.along)
           + (grain.center ? QString(", round the pith through %1, %2, %3").arg((*grain.center)[0]).arg((*grain.center)[1]).arg((*grain.center)[2])
                           : ", across " + way(grain.across));
}

std::optional<Vec> parseThree(const QString &text)
{
    const QStringList parts = text.trimmed().split(QRegularExpression("[\\s,;()]+"), Qt::SkipEmptyParts);
    Vec out{};
    if (parts.size() != 3)
        return std::nullopt;
    for (int k = 0; k < 3; ++k) {
        bool ok = false;
        out[size_t(k)] = parts[k].toDouble(&ok);
        if (!ok || !std::isfinite(out[size_t(k)]))
            return std::nullopt;
    }
    return out;
}

std::optional<Vec> parseWay(const QString &text)
{
    const QString t = text.trimmed().toLower();
    const QString axis = t.startsWith('-') || t.startsWith('+') ? t.mid(1).trimmed() : t;
    if (axis == "x" || axis == "y" || axis == "z") {
        Vec out{};
        out[size_t(axis[0].unicode() - 'x')] = t.startsWith('-') ? -1 : 1;
        return out;
    }
    const auto three = parseThree(text);
    return three && dot(*three, *three) > 0 ? three : std::nullopt;
}

QString wayText(const Vec &v)
{
    const double most = std::max({std::abs(v[0]), std::abs(v[1]), std::abs(v[2])});
    if (std::count(v.begin(), v.end(), 0.0) == 2 && most > 0)
        return way(v);
    return QString("%1, %2, %3").arg(v[0], 0, 'g', 10).arg(v[1], 0, 'g', 10).arg(v[2], 0, 'g', 10);
}

namespace {

// The part's axis most square to `v`; of two as square, the first.
Vec mostSquare(const Vec &v)
{
    size_t least = 0;
    for (size_t k = 1; k < 3; ++k)
        if (std::abs(v[k]) < std::abs(v[least]) - 1e-9)
            least = k;
    Vec out{};
    out[least] = 1;
    return out;
}

} // namespace

Grain laidAlong(const std::optional<Grain> &now, const Vec &way)
{
    Grain g = now.value_or(Grain{});
    g.along = way;
    if (!g.center && (!now || !grainAxes(g, {})))
        g.across = mostSquare(way);
    return g;
}

Grain laidAcross(const std::optional<Grain> &now, const Vec &way)
{
    Grain g = now.value_or(Grain{});
    g.across = way;
    g.center.reset();
    if (!now || !grainAxes(g, {}))
        g.along = mostSquare(way);
    return g;
}

} // namespace gf::core
