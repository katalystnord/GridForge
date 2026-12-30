#pragma once

// How near a solve comes to what its materials take along their own X, Y and Z, where the study gives
// limits (study spec 4.3, "Limits"). Each stress against its own limit: the maximum stress criterion.

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QStringList>

namespace gf::calculix {

extern const char *const kLimitShareName;  // "share of the limit (derived)": 1 at a limit, above it over

// The largest share at each node, from the stress in the material's axes (MaterialAxes, called before). None
// (NaN) where that has none, and where materials meet: ccx gives one averaged stress for both. What is said of
// it: for each part the nearest it comes, to which limit and where, and which limits nobody gave.
// *over: those of these lines that say a limit is passed.
QStringList addLimitShares(gf::core::ResultsSeries &results, const gf::core::Setup &setup, QStringList *over = nullptr);

} // namespace gf::calculix
