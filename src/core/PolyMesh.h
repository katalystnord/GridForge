#pragma once

// A polyhedral mesh as a finite-volume solver takes it (OpenFOAM's
// polyMesh: points, faces, owner, neighbour, boundary; the OpenFOAM user
// guide's "Mesh description"), as plain data: cells are made of faces,
// not of points.
//
//   points     the vertices
//   faces      each a loop of point indices; its normal, by the right-hand
//              rule, points out of its owner (for an internal face, into
//              its neighbour)
//   owner      per face, the cell it belongs to; for an internal face the
//              lower-numbered of the two
//   neighbour  per internal face, the other cell
//   patches    the boundary faces, after the internal ones, in runs: each
//              patch a name, its first face and its number of faces
//
// Internal faces come first, ordered by owner and then by neighbour (the
// "upper triangular" order OpenFOAM asks for); then each patch's faces.

#include <QString>
#include <QStringList>

#include <array>
#include <vector>

namespace gf::core {

struct PolyPatch {
    QString name;
    int start = 0, size = 0;
    QString type = "patch";  // OpenFOAM's patch type: "patch", or "symmetry" where a set-up says so
};

struct PolyMesh {
    std::vector<std::array<double, 3>> points;
    std::vector<std::vector<int>> faces;
    std::vector<int> owner, neighbour;
    std::vector<PolyPatch> patches;
    int cells = 0;
    // A dual of a mesh's nodes: cell k is node k's; the cells past the
    // nodes, where a node has several (mesh/Dual, dualWithLayers), each
    // with the node it belongs to. Empty otherwise.
    std::vector<int> extraCellNodes;
    QStringList provenance;

    int nodes() const { return cells - int(extraCellNodes.size()); }
    int nodeOfCell(int cell) const { return cell < nodes() ? cell : extraCellNodes[size_t(cell - nodes())]; }

    int internalFaces() const { return int(neighbour.size()); }
};

} // namespace gf::core
