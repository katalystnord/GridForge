#pragma once

// The fluid inside a part, for a flow through it: a pipe's water. Not on
// gf_mesh's public face: OpenCASCADE's shapes stay within the library.

#include <QString>

#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS_Shape.hxx>

#include <vector>

namespace gf::mesh {

// The space bounded by the part's faces reached from face `wet` (one the
// fluid touches) without crossing the `openings`, each opening closed by a
// flat cap. An opening is a flat face with a hole in it, given as that
// face: the ring at a pipe's end. Of its holes only those the fluid
// reaches are capped, so a flange's bolt holes stay as they are.
//
// One solid. Its faces: the wetted ones, in the part's order, then the
// caps, in the order of `openings` and of each one's holes. The caps share
// the part's own edges; nothing is cut or approximated. Null, with *why,
// if the fluid would get out, or the space cannot be told.
//
// `faces` numbers the part's faces, from 1. Lengths are the geometry's.
TopoDS_Shape fluidInside(const TopoDS_Shape &part, const TopTools_IndexedMapOfShape &faces, int wet,
                         const std::vector<int> &openings, const QString &file, QString *why);

} // namespace gf::mesh
