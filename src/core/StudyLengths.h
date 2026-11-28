#pragma once

// A study's lengths (study spec 4.1: one system per study, never mixed)
// and the geometry's. Geometry is read in millimetres: a STEP as
// OpenCASCADE converts it, a .brep as FreeCAD writes it. The meshers work
// in the geometry's millimetres, so a part meshes the same in either
// system; a study's mesh sizes go to them in millimetres
// (core::meshParameters), and the mesh comes back in the study's lengths
// (toStudyLengths).

#include "core/ResultsSeries.h"
#include "core/Setup.h"

namespace gf::core {

// The study's length per millimetre of geometry: 1 in mm-N-s, 0.001 in
// m-N-s.
double lengthScale(Units units);

// The mesh in the study's lengths: its points, and the lengths its field
// data carries (the edges' ends, the faces' areas, centres and wall
// thicknesses, the solids' volumes and centres), each scaled as its
// dimension asks; the provenance says so. Nothing changes in mm-N-s. The
// points and field data are replaced, never changed in place, so a grid
// that shares them is left as it was.
void toStudyLengths(ResultsSeries &mesh, Units units);

} // namespace gf::core
