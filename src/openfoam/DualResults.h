#pragma once

// OpenFOAM®'s fields on the polyhedral dual (mesh/Dual: a cell for each
// node of the tetrahedra, numbered as the nodes) given back as node
// values on the tetrahedral mesh it was made from, with its sets, so that
// a finite-volume solve is read, shown and compared as a CalculiX one is.
//
// A cell's value is at the cell's centre, not at its node: under uniform
// strain the box's displacement was 0.00157 mm off at the nodes taken so
// (2026-12-12). Each node's value is its cell's carried from the centre to
// the node by the cell's least-squares gradient (weights 1/|d|^2, as
// OpenFOAM's leastSquares) from its neighbours' centres and values: exact
// for a field linear in space, and on the outside it reaches the surface,
// where a cell's centre lies a quarter of an element inside.

#include "core/PolyMesh.h"
#include "core/ResultsSeries.h"
#include "openfoam/FieldFile.h"

#include <QString>

#include <array>
#include <vector>

namespace gf::openfoam {

// A field's node values, `components` each: `field` on `dual`'s cells,
// carried to `nodes` (node i of cell i), as above. Empty, with
// *error, if the field does not fit the dual (its cell count).
std::vector<double> nodeValues(const gf::core::PolyMesh &dual, const std::vector<std::array<double, 3>> &nodes,
                               const FieldFile &field, QString *error);

// The results: one time point, the mesh's grid with "displacement"
// (D times `toLength`, the study's length per metre) and "stress" (sigma
// over `toPascals`, the pascals per stress of the study's units), its
// components as CalculiX's (xx, yy, zz, xy, yz, zx), with von Mises and
// the principal stresses derived as for a CalculiX solve; the mesh's
// sets. An empty series, with *error, on a fault.
gf::core::ResultsSeries dualResults(const gf::core::ResultsSeries &mesh, const gf::core::PolyMesh &dual,
                                    const FieldFile &displacement, const FieldFile &stress, double toLength,
                                    double toPascals, QString *error);

} // namespace gf::openfoam
