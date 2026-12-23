#pragma once

// Temperatures: kelvin in every file (study.json, the deck, the results),
// degrees Celsius for people (docs/heat.md). Rounded at 1e-9 so that
// 120 degrees C is 393.15 K and comes back as 120, not 119.99999999999994.

#include <cmath>

namespace gf::core {

inline constexpr double kZeroCelsius = 273.15;     // K
inline constexpr double kRoomTemperature = 293.15; // K, 20 degrees C

inline double roundedTemperature(double t) { return std::round(t * 1e9) / 1e9; }
inline double toCelsius(double kelvin) { return roundedTemperature(kelvin - kZeroCelsius); }
inline double toKelvin(double celsius) { return roundedTemperature(celsius + kZeroCelsius); }

} // namespace gf::core
