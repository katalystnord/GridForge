#pragma once

// The polyhedral dual of a tetrahedral mesh, for a finite-volume solver
// (OpenFOAM): each node of the tetrahedra becomes a cell, each edge a face
// between two cells. Measured in the meshing study (docs/survey/meshing.md,
// 5.2): the dual of a tetrahedral mesh has a fifth of the cells and better
// orthogonality. OpenFOAM's own polyDualMesh does this from a polyMesh;
// this one works from GridForge's mesh, so it keeps the geometry's faces
// and edges by the mesh's Face<n> sets, not by an angle.
//
// The dual's points:
//   the centre of each tetrahedron;
//   the centre of each triangle on the outside;
//   the middle of each outside edge where two geometry faces meet (a
//   feature edge), and each node on such an edge.
// Its faces:
//   for each edge of the tetrahedra, the loop of the centres of the
//   tetrahedra around it, closed on the outside (for an edge on the
//   outside) by the two outside triangles' centres, and the edge's middle
//   if it is a feature edge; between the cells of its two nodes;
//   for each node on the outside, on each geometry face around it, the
//   fan of the outside triangles' centres, closed (where the face ends at
//   feature edges) by those edges' middles and the node itself: a
//   boundary face of the node's cell, in the patch of that geometry face.
//
// So every geometry face is a patch ("Face<n>", numbered as the mesh's
// sets), its edges and corners kept sharp, and on flat faces the patches
// tile the faces exactly.

#include "core/PolyMesh.h"
#include "core/ResultsSeries.h"

#include <QString>

namespace gf::mesh {

// The dual of the mesh's linear tetrahedra. An empty mesh, with *error,
// if it cannot: cells other than linear tetrahedra, an outside triangle
// on no geometry face or on several that its neighbours do not settle, an
// edge on the outside of other than two outside triangles.
gf::core::PolyMesh dualMesh(const gf::core::ResultsSeries &mesh, QString *error);

// The polyhedral dual of the tetrahedra of a mesh with wall layers
// (mesh/Layers), and the layers made node-centred too: under each wall
// node a column of polygonal prisms, one per layer, its cross-section the
// node's own (its wall triangles' centres and edges' middles, at each
// layer's level), so that each column meets the node's polyhedron above in
// one face, on one axis. (Triangle prisms below node-centred polyhedra met
// them askew: the duct's worst face then 91.5 degrees from square, against
// 61.6 this way, measured 2026-11-28.) The wall under a column is a face
// for each geometry face it spans; where the wall meets a face without
// layers, the columns' sides there are that face's. An empty mesh, with
// *error, if it cannot (cells other than linear tetrahedra and the
// layers' prisms).
gf::core::PolyMesh dualWithLayers(const gf::core::ResultsSeries &layered, QString *error);

// A mesh's own cells as a polyhedral mesh (each cell a cell, each face
// between two a face): linear tetrahedra, wedges and hexahedra, as wall
// layers or Gmsh make them. Each outside face in the patch of its
// geometry face ("Face<n>"), as for the dual. An empty mesh, with
// *error, for quadratic or other cells, or an outside not settled.
gf::core::PolyMesh cellsAsPolyMesh(const gf::core::ResultsSeries &mesh, QString *error);

// How sound a polyhedral mesh is, measured as a finite-volume solver
// checks one (OpenFOAM's checkMesh: closed cells, positive volumes, face
// order, non-orthogonality).
struct PolyQuality {
    int cells = 0, faces = 0, internalFaces = 0;
    double volume = 0;                // the cells' total
    double smallestCell = 0;          // the smallest cell's volume
    int notClosed = 0;                // cells whose faces' area vectors do not sum to nothing
    int openEdges = 0;                // cells with an edge of their faces not used twice, once each way
    int notPositive = 0;              // cells of no or negative volume
    int outOfOrder = 0;               // internal faces not in upper-triangular order, or owner >= neighbour
    double maxNonOrthogonality = 0;   // degrees: between a face's normal and the line between its cells' centres
    double averageNonOrthogonality = 0;
    std::vector<double> patchArea;    // per patch, the sum of its faces' areas
    bool sound() const
    {
        return notClosed == 0 && openEdges == 0 && notPositive == 0 && outOfOrder == 0 && maxNonOrthogonality < 90;
    }
};
PolyQuality measure(const gf::core::PolyMesh &mesh);

} // namespace gf::mesh
