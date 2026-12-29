#pragma once

// What a solve's stress is along and across the grain of a material stiffer one way than another
// (study spec 4.3): wood gives way at a small fraction of its strength along the grain when pulled
// or sheared across it, which von Mises's one number cannot tell.

#include "core/ResultsSeries.h"
#include "core/Setup.h"

namespace gf::calculix {

extern const char *const kAlongGrainName;   // "stress along the grain (derived)": below 0 pressed
extern const char *const kAcrossGrainName;  // "largest pull across the grain (derived)": the largest there is, of every way square to it
extern const char *const kShearGrainName;   // "shear along the grain (derived)": of the planes along the grain, the whole of it

// Puts what scans say of the job's mesh (core/Scan) on the results' elements, by "element id".
void addScanValues(gf::core::ResultsSeries &results, const gf::core::ResultsSeries &mesh);

// Adds them at every time point that has STRESS at every node (not the two parts of a cycle), from the results' own
// element sets (addSets): NaN at a node of no such material, and at one shared with a solid that lies
// another way or is of another material, whose stress ccx has averaged with it; and where a scan's grain turns by more
// than 10 degrees between a node's elements. What to say of
// those; empty where there are none, or nothing was added.
QString addGrainStresses(gf::core::ResultsSeries &results, const gf::core::Setup &setup);

} // namespace gf::calculix
