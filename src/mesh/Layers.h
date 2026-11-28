#pragma once

// Wall layers: thin prisms on chosen walls of a tetrahedral mesh, for the
// flow beside a wall (a finite-volume solver's boundary layer). The
// meshing study found this the largest gap in open meshers
// (docs/survey/meshing.md, 5.2 and 6): Gmsh failed on the duct, snappyHexMesh
// reached 82 % of the thickness without saying where, cfMesh said nothing.
// GridForge's says, face by face, how far it got and why not further.
//
// How: each wall node is moved into the solid, and the layers are put in
// the room left behind, between the wall and the moved nodes.
//   - Where it moves: so that it ends the layers' thickness from every
//     wall face it is on (a corner between two walls moves along both),
//     and, where a wall meets a face without layers (an inlet), along that
//     face, so the layers end in it.
//   - What moves with it: the nodes inside, by a harmonic spread of the
//     walls' moves, nodes on faces without layers sliding in them.
//   - Where it cannot: where the wall opposite is close, each side takes
//     at most four tenths of the room, leaving a fifth between; where a
//     tetrahedron behind the wall would turn over, the thickness there is
//     cut until none does. Each cut is kept, with its reason, for the
//     report.
// The layers' thicknesses grow from the wall by a ratio; every prism
// layer follows its node's move, so where the thickness is cut all layers
// are thinner, never fewer.
//
// The mesh handed back: the tetrahedra (their wall nodes moved) and the
// prisms (VTK wedges, element ids after the tetrahedra's), node ids after
// the mesh's own; each Face<n> node set holding its new nodes (the layers'
// sides on a face without layers); Solid<k> holding its prisms; cell data
// "layer" (0 for a tetrahedron, 1 for a prism on the wall, up to the
// number of layers); point data "layer thickness ratio" on the wall nodes
// (made over asked; 1 where nothing was cut).

#include "core/ResultsSeries.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace gf::mesh {

struct LayerRecipe {
    std::vector<int> walls;      // the geometry faces (Face<n>, from 1) that get layers
    int layers = 3;
    double firstThickness = 0;   // the layer on the wall
    double growth = 1.2;         // each layer's thickness over the one before
    double total() const;        // the layers' thickness together
};

struct LayerFace {
    int face = 0;
    int triangles = 0;            // its wall triangles
    double asked = 0;             // the thickness asked
    double least = 0, most = 0;   // made, at its thinnest and thickest node
    double fullArea = 0, area = 0;  // the area whose nodes all got the full thickness; all of it
};

struct LayerReport {
    std::vector<LayerFace> faces;
    QStringList reasons;  // where and why the layers were thinned, the worst first
    int prisms = 0;
    double coverage() const;  // the share of the walls' area that got the full thickness
};

// Adds the layers to a mesh of linear tetrahedra. An empty mesh, with
// *error, if it cannot: other cells, a recipe without walls, layers or a
// thickness, a wall face the mesh does not have.
gf::core::ResultsSeries addLayers(const gf::core::ResultsSeries &mesh, const LayerRecipe &recipe, LayerReport *report,
                                  QString *error);

// The report for people: a line for each wall face, then the reasons.
QStringList summary(const LayerReport &report);

} // namespace gf::mesh
