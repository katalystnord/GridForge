#include "core/Ceramic.h"

#include <cmath>

namespace gf::core {

const std::vector<Ceramic> &ceramics()
{
    constexpr double u = 1e-12;
    // TP-226 prints PZT-8's d31 as -37. Its own k31 (0.30), e31 and clamped
    // permittivity all ask for 97: with -37, k31 would be 0.12 and e31 above 0.
    static const std::vector<Ceramic> all = {
        {"PZT-4", 12.3 * u, -4.05 * u, -5.31 * u, 15.5 * u, 39.0 * u, -123 * u, 289 * u, 496 * u, 1475, 1300, 7500, 328, {}},
        {"PZT-5A", 16.4 * u, -5.74 * u, -7.22 * u, 18.8 * u, 47.5 * u, -171 * u, 374 * u, 584 * u, 1730, 1700, 7750, 365, {}},
        {"PZT-5H", 16.5 * u, -4.78 * u, -8.45 * u, 20.7 * u, 43.5 * u, -274 * u, 593 * u, 741 * u, 3130, 3400, 7500, 193, {}},
        {"PZT-8", 11.5 * u, -3.7 * u, -4.8 * u, 13.5 * u, 31.9 * u, -97 * u, 225 * u, 330 * u, 1290, 1000, 7600, 300,
         "d31 taken as -97e-12 m/V, not the -37e-12 printed, which the source's other values contradict"}};
    return all;
}

const Ceramic *ceramic(const QString &name)
{
    for (const Ceramic &c : ceramics())
        if (c.name == name)
            return &c;
    return nullptr;
}

std::optional<PoledCeramic> poled(const Ceramic &m, const std::array<double, 3> &along)
{
    const double length = std::hypot(along[0], along[1], along[2]);
    if (!(length > 0) || !std::isfinite(length))
        return std::nullopt;
    const double p[3] = {along[0] / length, along[1] / length, along[2] / length};

    // The compliance turned over, 3 along the poling.
    const double under = m.s33 * (m.s11 + m.s12) - 2 * m.s13 * m.s13;
    const double c33 = (m.s11 + m.s12) / under, c13 = -m.s13 / under, c44 = 1 / m.s44, c66 = 0.5 / (m.s11 - m.s12);
    const double c12 = 0.5 * m.s33 / under - c66;
    const double e31 = m.d31 * 2 * (c12 + c66) + m.d33 * c13, e33 = 2 * m.d31 * c13 + m.d33 * c33, e15 = m.d15 * c44;
    constexpr double empty = 8.8541878188e-12;  // F/m, CODATA 2022
    const double k11 = m.k11 * empty - m.d15 * e15, k33 = m.k33 * empty - 2 * m.d31 * e31 - m.d33 * e33;

    // Written with the poling itself, so no other axes need choosing.
    constexpr int of[6][2] = {{0, 0}, {1, 1}, {2, 2}, {1, 2}, {0, 2}, {0, 1}};
    auto one = [](int a, int b) { return a == b ? 1.0 : 0.0; };
    const double beside = c13 - c12, shear = c44 - c66, rest = c33 - c12 - 2 * c66 - 2 * beside - 4 * shear;
    PoledCeramic out;
    for (int a = 0; a < 6; ++a) {
        const int i = of[a][0], j = of[a][1];
        for (int b = 0; b < 6; ++b) {
            const int k = of[b][0], l = of[b][1];
            out.stiffness[size_t(a)][size_t(b)] =
                c12 * one(i, j) * one(k, l) + c66 * (one(i, k) * one(j, l) + one(i, l) * one(j, k))
                + beside * (one(i, j) * p[k] * p[l] + p[i] * p[j] * one(k, l))
                + shear * (one(i, k) * p[j] * p[l] + one(i, l) * p[j] * p[k] + one(j, k) * p[i] * p[l] + one(j, l) * p[i] * p[k])
                + rest * p[i] * p[j] * p[k] * p[l];
        }
        for (int n = 0; n < 3; ++n)
            out.coupling[size_t(n)][size_t(a)] =
                e31 * p[n] * one(i, j) + e15 * (one(n, i) * p[j] + one(n, j) * p[i]) + (e33 - e31 - 2 * e15) * p[n] * p[i] * p[j];
    }
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            out.permittivity[size_t(i)][size_t(j)] = k11 * one(i, j) + (k33 - k11) * p[i] * p[j];
    return out;
}

} // namespace gf::core
