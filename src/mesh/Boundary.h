#pragma once

// The outside of a mesh of linear tetrahedra, triangle by triangle, each
// on its geometry face: what the polyhedral dual (mesh/Dual) and the wall
// layers (mesh/Layers) both start from.
//
// A triangle's face is the Face<n> node set holding all three of its
// corners. Where several do (its corners all where two faces meet, as a
// curved edge allows), it takes the face of the neighbour lying most
// nearly as it does; one still not settled is refused, never guessed.

#include "core/ResultsSeries.h"

#include <QString>

#include <array>
#include <map>
#include <utility>
#include <vector>

#include <vtkType.h>

class vtkUnstructuredGrid;

namespace gf::mesh {

struct OutsideTriangle {
    std::array<vtkIdType, 3> corners;  // turned so its normal points out of the mesh
    int face = 0;                      // the geometry face, from 1
};

struct Outside {
    std::vector<OutsideTriangle> triangles;
    // Each outside edge (its nodes, smaller first) and its two triangles.
    std::map<std::pair<vtkIdType, vtkIdType>, std::vector<int>> edges;
};

// Every cell's faces, by VTK's definition of each cell (turned out of
// it), corners only. A cube's square met by two triangles of the cells
// beside it (a core of cubes in a shell of tetrahedra, Recipe::hexCore)
// is given as those two triangles: a polyhedron's two faces, so that it
// is shared with them.
std::vector<std::vector<std::vector<vtkIdType>>> cellFaces(vtkUnstructuredGrid *grid);

// An outside face of any solid cell, as a polygon: its corners only (a
// quadratic cell's middle nodes left out), turned out of the mesh.
struct OutsideFace {
    std::vector<vtkIdType> corners;
    int face = 0;
    vtkIdType cell = 0;  // the cell it is a face of
};
struct OutsideFaces {
    std::vector<OutsideFace> faces;
    std::map<std::pair<vtkIdType, vtkIdType>, std::vector<int>> edges;
};
// The outside of a mesh of any solid cells (VTK's faces of each, turned
// outward), each face on its geometry face as for triangles below.
OutsideFaces outsideFaces(const gf::core::ResultsSeries &mesh, QString *error);

// The outside of the mesh's linear tetrahedra. Empty, with *error, if a
// triangle is on no face, or on several its neighbours do not settle, or
// an outside edge borders other than two outside triangles. The cells
// must be linear tetrahedra (the callers say so first).
Outside outside(const gf::core::ResultsSeries &mesh, QString *error);

} // namespace gf::mesh
