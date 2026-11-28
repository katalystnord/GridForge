#pragma once

// A polyhedral mesh written as an OpenFOAM® case's mesh: a case folder
// holding constant/polyMesh (points, faces, owner, neighbour, boundary,
// each an ASCII file with its FoamFile header, written from the OpenFOAM
// user guide's "Mesh description" and "File format" sections), and the
// least the case needs to be read: system/controlDict, and an empty
// <name>.foam for ParaView to open.
//
// Every patch is written as type "patch"; what each is (a wall, an inlet)
// is the set-up's, when a flow set-up exists. Numbers are written so that
// they read back as the same doubles.

#include "core/PolyMesh.h"

#include <QString>

namespace gf::openfoam {

// The case folder `folder` written (made if need be), its ParaView file
// named `name`.foam; false, with *error, if it cannot be.
bool writeCase(const gf::core::PolyMesh &mesh, const QString &folder, const QString &name, QString *error);

} // namespace gf::openfoam
