#pragma once

// A polyhedral mesh written as an OpenFOAM® case's mesh: a case folder
// holding constant/polyMesh (points, faces, owner, neighbour, boundary,
// each an ASCII file with its FoamFile header, written from the OpenFOAM
// user guide's "Mesh description" and "File format" sections), and the
// least the case needs to be read: system/controlDict, and an empty
// <name>.foam for ParaView to open.
//
// Every patch is written as its type, "patch" unless a set-up says more
// (openfoam/SolidCase: "symmetry"). Numbers are written so that they read
// back as the same doubles.

#include "core/PolyMesh.h"

#include <QString>

namespace gf::openfoam {

// The shortest text that reads back as the same double.
QString foamNumber(double x);

// A file's header (the user guide's "File format": a FoamFile
// dictionary), after a line saying which GridForge wrote it.
QString foamHeader(const QString &cls, const QString &location, const QString &object, const QString &note = {});

// The case folder `folder` written (made if need be), its ParaView file
// named `name`.foam; false, with *error, if it cannot be. OpenFOAM reads
// points in metres (user guide 4.1.1.1): each of the mesh's points is
// written times `toMetres` (0.001 for a mesh in millimetres), and the
// points file's note says so.
bool writeCase(const gf::core::PolyMesh &mesh, const QString &folder, const QString &name, double toMetres,
               QString *error);

} // namespace gf::openfoam
