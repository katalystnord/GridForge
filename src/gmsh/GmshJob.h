#pragma once

// Gmsh as a mesher of GridForge's (the Gmsh toolkit, toolkits spec
// section 4, mesh stage): what the adapter gf-gmsh hands Gmsh and makes of
// what Gmsh gives back. Gmsh is run as a program, never linked
// (GPL-2.0-or-later); everything here is text in and text out.
//
// The job's geometry is GridForge's (gf::mesh::writeMesherGeometry):
// part.brep, the shape as gf_mesh would mesh it, and geometry.json, its
// faces, edges and solids in gf_mesh's numbering. Gmsh numbers them its
// own way, so it is run twice:
//
//   1. measureScript: Gmsh reads part.brep and prints each volume's,
//      surface's and curve's measures (OpenCASCADE's, as GridForge's are)
//      and which surfaces bound each volume and which curves each surface.
//   2. match: each of Gmsh's entities is found among GridForge's by its
//      measures, to rounding (a millionth, as study spec 4.2 matches a
//      face); where two are alike (two solids kept apart, where they
//      touch), by the solids or faces they bound. Anything not found, or
//      found twice, is refused by name: a mesh is never named by a guess.
//   3. meshScript: Gmsh meshes it, every physical group named as
//      GridForge numbers it (Solid<k>, Face<n>, Edge<n>), each face's
//      asked size given as a size field.
//   4. namedMesh: the mesh as gf_mesh hands one on: the sets, and the
//      geometry's faces, edges and solids as field data, so the window
//      picks and draws a Gmsh mesh as it does gf_mesh's.

#include "core/ResultsSeries.h"
#include "gmsh/MshReader.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <vector>

namespace gf::gmsh {

// The first run's .geo: part.brep (`brep`, as the script names it, relative
// to where Gmsh runs) read and measured, the measures printed as lines
// beginning "gridforge ".
QString measureScript(const QString &brep);

// What Gmsh printed of the geometry.
struct MeasuredEntity {
    int tag = 0;
    double size = 0;  // volume, area or length
    std::array<double, 3> centre{0, 0, 0};
    std::vector<int> bounds;  // a volume's surfaces, a surface's curves
};
struct Measured {
    std::vector<MeasuredEntity> volumes, surfaces, curves;
};
// Reads the "gridforge " lines of Gmsh's output; *error if they are not
// all there (Gmsh stopped part way) or not as written.
Measured parseMeasured(const QString &output, QString *error);

// GridForge's numbers (from 1) by Gmsh's tags.
struct Matching {
    std::map<int, int> solidOfVolume, faceOfSurface, edgeOfCurve;
};
// Each of Gmsh's volumes, surfaces and curves found among geometry.json's
// solids, faces and edges. Refused, with *error naming it: an entity of
// Gmsh's found nowhere, or alike two of GridForge's that its owners do not
// tell apart; a solid or face of GridForge's that Gmsh does not have. An
// edge Gmsh does not have is let be when it has no length (a cone's tip, a
// ball's pole: Gmsh keeps no such curve).
Matching match(const Measured &measured, const QJsonObject &geometry, QString *error);

// The second run's .geo: the mesh step's parameters (study.json's
// "maxSize", "order", "finer", and "elements": "tetrahedra", the default,
// or "hexahedra", Gmsh's transfinite meshing of blocks; a parameter not
// known is refused by name) and the geometry's asked sizes, the groups named
// as GridForge numbers them. Every setting the mesh depends on is given,
// not left to Gmsh's defaults, and said in `settings` for the provenance.
QString meshScript(const QString &brep, const Matching &matching, const QJsonObject &geometry,
                   const QJsonObject &parameters, QString *settings, QString *error);

// The mesh Gmsh made of meshScript, as gf_mesh hands one on: Solid<k>
// (element and node sets) and Face<n> (node sets) from the physical
// groups; the edges as the field data "edge segments", "edge ends" and
// "edge straight"; the faces' "face kind", "face area", "face centre",
// "face thickness"; the solids' "solid volume", "solid centre"; and the
// provenance. *error if the mesh is not one meshScript asked for.
gf::core::ResultsSeries namedMesh(const MshFile &msh, const QJsonObject &geometry, const QStringList &provenance,
                                  QString *error);

// Empty if the mesh is of the elements the job's parameters asked for
// ("elements": tetrahedra, the default, or hexahedra; "order": 1, the
// default, or 2), else what Gmsh made instead, in words: a setting from
// outside the job (a .gmshrc) can change them.
QString elementsAsAsked(const gf::core::ResultsSeries &mesh, const QJsonObject &parameters);

} // namespace gf::gmsh
