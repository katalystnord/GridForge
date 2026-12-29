#pragma once

// A solve's stress along the material's own X, Y and Z (study spec 4.3), where a step asks for it
// ("stress in material axes"); and the values a part took place by place, put beside the results.

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QString>

namespace gf::calculix {

extern const char *const kMaterialStressName;  // "STRESS in the material's axes (derived)": XX, YY, ZZ, XY, YZ, XZ

// Puts what files say of the job's mesh (core/Mapped) on the results' elements, by "element id".
void addMappedValues(gf::core::ResultsSeries &results, const gf::core::ResultsSeries &mesh);

// STRESS turned to the axes of the material at each node, where a step asks for it. ccx gives a node one stress,
// averaged of the elements that meet there, so none (NaN) is given where those have axes that differ: between
// parts, and where a file turns them by more than 10 degrees. What there is to say of that; empty: nothing.
QString addMaterialStress(gf::core::ResultsSeries &results, const gf::core::Setup &setup);

} // namespace gf::calculix
