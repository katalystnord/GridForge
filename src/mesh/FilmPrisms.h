#pragma once

// Inside gf_mesh only (Netgen's and OpenCASCADE's types): a film's side
// covered by Netgen and carried through the thickness. Mesher.cpp asks it.

#include "core/SideFaces.h"
#include "mesh/ThinFilm.h"

#include <meshing.hpp>
#include <occgeom.hpp>

#include <vtkSmartPointer.h>
#include <vtkUnstructuredGrid.h>

#include <array>
#include <map>
#include <set>
#include <vector>

namespace gf::mesh {

struct FilmMesh {
    vtkSmartPointer<vtkUnstructuredGrid> grid;  // points and prisms only
    std::vector<std::set<vtkIdType>> faceNodes; // by the whole geometry's face, from 0
    std::map<gf::core::SideKey, int> sideFace;
    std::set<std::array<vtkIdType, 3>> segments; // the geometry's edge from 1, two points, the smaller first
    std::vector<std::vector<vtkIdType>> layerCells;
    size_t triangles = 0;
};

// Covers film.side of `whole` and makes the prisms. `sizes`: a largest
// element for some faces, as film's numbers; on a rim face it holds along
// the edges it has on the side. Empty, or why it could not.
QString meshFilm(const TopoDS_Shape &whole, const netgen::OCCGeometry &numbers, const FilmShape &film,
                 const FilmLevels &levels, double uneven, const std::map<int, double> &sizes, netgen::MeshingParameters parameters,
                 FilmMesh &out);

} // namespace gf::mesh
