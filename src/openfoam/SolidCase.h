#pragma once

// A study's set-up (study spec, section 4) as OpenFOAM®'s solid solver
// takes it: the solidDisplacement solver module of the OpenFOAM
// Foundation's OpenFOAM (written against version 14, its tutorial
// solidDisplacement/plateHole and its source, applications/modules/
// solidDisplacement), small-strain linear elasticity solved for the
// displacement D by finite volumes. The files are text, for a case whose
// mesh (constant/polyMesh) has a patch for each geometry face, "Face<n>",
// as mesh/Dual and mesh/cellsAsPolyMesh make it.
//
// What it takes: one static step; one linear elastic material (Young's
// modulus and Poisson's ratio; its density, if given, changes nothing in
// a steady solve); supports fixed, by symmetry, or held in all three
// directions; loads as a total force on a group of faces (spread as an
// even traction over the group's area), a pressure, or a displacement in
// all three directions. Every face neither held nor loaded is free.
// Anything else is refused by name, before anything is written: OpenFOAM
// would otherwise solve something other than what the study says.
//
// Units: the case is in SI, as OpenFOAM reads it: lengths in metres,
// stresses in pascals; a study in mm-N-s has its moduli and pressures
// (N/mm2, MPa) times 1e6 and its lengths times 1e-3. Forces are newtons
// in both.

#include "core/PolyMesh.h"
#include "core/Setup.h"

#include <QString>
#include <QStringList>

#include <map>
#include <set>

namespace gf::openfoam {

struct SolidCase {
    // Each file of the case but its mesh, by its path in the case
    // ("0/D", "constant/physicalProperties", "system/controlDict", ...).
    std::map<QString, QString> files;
    // The patches that must be of a type other than "patch" (symmetry).
    std::map<QString, QString> patchTypes;
    // The patches held or moved (fixed, by symmetry, given a movement):
    // where the solution has reactions.
    std::set<QString> held;
    // What each group was given, in words, for the job's log.
    QStringList said;
};

// The case for `setup` on `mesh` (its points in the study's lengths),
// solved until the displacement's initial residual is under `tolerance`.
// An empty case (no files), with *error, if the set-up asks for what this
// solver does not do here.
SolidCase solidCase(const gf::core::Setup &setup, const gf::core::PolyMesh &mesh, double tolerance, QString *error);

} // namespace gf::openfoam
