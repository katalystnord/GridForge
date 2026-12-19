#pragma once

// Searching the material library (docs/material-window.md, step 2): a pure
// function over the cards readLibrary gives. How the window takes the
// query in (a search box; fields or sliders for ranges) is the window's;
// this is what a query means.
//
// Words: every word must be found, in any case, in the card's name, its
// file's name, its group or its standard numbers (StandardCode,
// MaterialNumber); spaces, hyphens and underscores do not count, so
// "en10025" finds "EN 10025". Ranges: a value between its bounds, the
// bounds included, in the units the library was read in; a card without
// the value, or that cannot be used, is in no range.

#include "core/MaterialLibrary.h"

#include <QString>

#include <limits>
#include <vector>

namespace gf::core {

struct ValueRange {
    QString key;  // "YoungsModulus", "PoissonRatio", "Density", "KinematicViscosity"
    double min = -std::numeric_limits<double>::infinity();
    double max = std::numeric_limits<double>::infinity();
};

struct MaterialQuery {
    QString words;
    std::vector<ValueRange> ranges;
};

bool matches(const LibraryCard &card, const MaterialQuery &query);

// The indices of the cards that match, in the library's order.
std::vector<size_t> searchLibrary(const std::vector<LibraryCard> &cards, const MaterialQuery &query);

} // namespace gf::core
