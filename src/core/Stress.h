#pragma once

// Quantities derived from a symmetric stress (or strain) tensor. Anything
// computed here is GridForge's, not the solver's, and is labelled
// "(derived)" wherever it is written (tenet 9).

#include <array>

class vtkDataArray;
class vtkUnstructuredGrid;

namespace gf::core {

// Components in the solver's order: xx, yy, zz, xy, yz, zx.
struct SymmetricTensor {
    double xx = 0, yy = 0, zz = 0, xy = 0, yz = 0, zx = 0;
};

// sqrt(((s1 - s2)^2 + (s2 - s3)^2 + (s3 - s1)^2) / 2), from the components.
double vonMises(const SymmetricTensor &s);

// The three principal values, largest first.
std::array<double, 3> principalValues(const SymmetricTensor &s);

// The names the derived quantities are written under.
extern const char *const kVonMisesName;   // "von Mises stress (derived)"
extern const char *const kPrincipalName;  // "principal stresses (derived)", S1 S2 S3

// Of a part shaken at one frequency (study spec 4.12), what its cycle reaches:
extern const char *const kCycleVonMisesName;      // "largest von Mises stress in the cycle (derived)"
extern const char *const kCycleDisplacementName;  // "largest displacement in the cycle (derived)"
extern const char *const kRandomVonMisesName;      // "von Mises stress, 1 sigma (derived)": shaken at random
extern const char *const kRandomDisplacementName;  // "displacement, 1 sigma (derived)"
extern const char *const kRandomAccelerationName;  // "acceleration, 1 sigma, g (derived)"
extern const char *const kCycleShapeName;         // "displacement furthest out (derived)": all of it at that moment

// Adds both, as point data, to a grid whose point data `stress` holds six
// components in the order above (a CalculiX or an OpenFOAM solve's).
void addDerivedStresses(vtkUnstructuredGrid *grid, vtkDataArray *stress);

} // namespace gf::core
