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
//
// A node on an edge where the space inside turns over 210 degrees (a part's
// own edge, seen from the fluid round it) would have a cell that wraps the
// edge, its centre in the part. It gets one for each of its tetrahedra
// instead, the part of each nearest the node (as OpenFOAM's polyDualMesh
// makes with -concaveMultiCells). The first is numbered as the node; the
// others come after every node's, PolyMesh::extraCellNodes saying whose.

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
// layers, the columns' sides there are that face's. Cell k is node k's, as
// in the plain dual: a column's cell the node's at its outer level (the
// first layer's, the wall node's). Round a sharp edge of a part (the space
// beside it turning over 210 degrees) one cell would wrap the edge, its
// centre in the part, so the column is parted there, a cell for each wall
// triangle; so is one whose cell's centre lies outside it for the wall's
// bend alone;
// the further cells come after the nodes', with PolyMesh::extraCellNodes
// saying whose they are (OpenFOAM's polyDualMesh parts such cells with
// -concaveMultiCells). An empty mesh, with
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
// checks one: the checks OpenFOAM's checkMesh makes by default, with its
// definitions and limits (OpenFOAM-dev, src/meshCheck, read 2026-12-11):
// a closed boundary and closed cells, no face without area, no cell
// without volume, no face pyramid turned inside out, non-orthogonality
// under 90 degrees (over 70 "severe", said but not failed), skewness at
// most 4, aspect ratio at most 1000; and, as it checks the topology,
// faces in upper-triangular order.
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
    int severeNonOrthogonal = 0;      // internal faces over 70 degrees (checkMesh warns of them)
    double boundaryOpenness = 0;      // the boundary faces' area vectors summed, over their magnitudes (at most 1e-6)
    int noArea = 0;                   // faces of no area
    int wrongPyramids = 0;            // face pyramids from a cell's centre of negative volume (an inside-out face)
    std::vector<int> wrongCells;      // the cell of each
    double maxSkewness = 0;           // checkMesh's: the face centre's distance from where the centres' line crosses it,
    int skewFaces = 0;                //   over the face's reach that way; faces over 4
    double maxAspectRatio = 0;        // checkMesh's: the larger of its faces' projected areas' spread and their
    int highAspectCells = 0;          //   total against a cube's of the volume; cells over 1000
    std::vector<double> patchArea;    // per patch, the sum of its faces' areas
    bool sound() const
    {
        return notClosed == 0 && openEdges == 0 && notPositive == 0 && outOfOrder == 0 && maxNonOrthogonality < 90
               && boundaryOpenness <= 1e-6 && noArea == 0 && wrongPyramids == 0 && skewFaces == 0
               && highAspectCells == 0;
    }
};
// toMetres: the mesh's lengths as the solver reads them, for the one
// limit that is not relative (a face pyramid's volume, below minus
// machine epsilon in cubic metres).
PolyQuality measure(const gf::core::PolyMesh &mesh, double toMetres = 1);
// What fails, in words, one line a check; empty when sound.
QStringList unsound(const PolyQuality &q);
// The measures, in words, for a mesh's provenance.
QString soundness(const PolyQuality &q);

} // namespace gf::mesh
