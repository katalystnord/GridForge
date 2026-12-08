#pragma once

// A JSON number read as one of the program's whole numbers (an int):
// nullopt when it is not a number, has a fraction, or lies outside least
// to most. A double out of int's range cast to int is undefined, so no
// whole number from a file is cast unchecked (review 2026-11-28).

#include <QJsonValue>

#include <climits>
#include <cmath>
#include <optional>

namespace gf::core {

inline std::optional<int> wholeNumber(const QJsonValue &v, int least = INT_MIN, int most = INT_MAX)
{
    if (!v.isDouble())
        return std::nullopt;
    const double d = v.toDouble();
    if (!(d >= least && d <= most) || d != std::floor(d))
        return std::nullopt;
    return static_cast<int>(d);
}

} // namespace gf::core
