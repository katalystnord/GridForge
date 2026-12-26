#pragma once

// The quality of a mesh, for people and for agents: what a solver will
// refuse (inverted or folded elements) and how good the shapes are.
// Solver-neutral and mesher-neutral: it measures a VTK grid, so a mesh from
// Gmsh is measured the same way as GridForge's own.
//
// Version 1 measures tetrahedra (linear and quadratic) and, since
// 2026-12-11, wedges, wall layers (1.1) and hexahedra (1.2); other cells
// are counted and said to be not measured.
//
// Measures, for each tetrahedron (its corners):
//   mean ratio      12 (3V)^(2/3) / (sum of the squared edge lengths):
//                   1 for the regular tetrahedron, 0 for a flat one;
//   dihedral angle  the smallest angle between two of its faces, in
//                   degrees: 70.53 for the regular tetrahedron;
//   inverted        its corners turn the wrong way (VTK's order: corners
//                   0 1 2 counter-clockwise seen from corner 3), or it
//                   has no volume;
//   folded          (quadratic) its Jacobian is not positive at a corner,
//                   a middle node or its centre: a middle node pushed so
//                   far that the element turns inside out somewhere.

#include <QJsonObject>
#include <QStringList>

#include <vtkUnstructuredGrid.h>

#include <vector>

namespace gf::mesh {

struct Quality {
    long long tetrahedra = 0;           // linear and quadratic
    long long notMeasured = 0;          // cells of other types, not checked at all
    // Hexahedra (added 2026-12-11, version 1.2), linear and quadratic, by
    // their eight corners: the scaled Jacobian, the least over the corners
    // of the determinant of the corner's three edges each of unit length
    // (1: square corners; sin t where two edges meet at t; 0 or less:
    // turned there), and the edge ratio, the longest edge over the
    // shortest, its largest.
    long long hexahedra = 0;
    double minScaledJacobian = 0, maxEdgeRatio = 0;
    // Wedges (added 2026-12-11, for wall layers), linear and quadratic, by
    // their corners: the largest angle between a side edge and the base's
    // normal, in degrees (0 for a right prism), and the flattest one's
    // base mean edge over its sides' mean length.
    long long wedges = 0;
    double maxLean = 0, maxFlatness = 0;
    // Wall layers (a grid with mesh/Layers' cell data "layer"): each
    // layer's height over the height of the one below it, its least and
    // most; and the largest ratio between the "layer thickness ratio" of
    // two nodes of one wall triangle (1 where nothing was thinned).
    bool layered = false;
    double minGrowth = 0, maxGrowth = 0, maxStep = 0;
    long long inverted = 0;
    long long folded = 0;               // quadratic only
    double minMeanRatio = 0, averageMeanRatio = 0;
    long long meanRatioBelow01 = 0, meanRatioBelow03 = 0;
    double minDihedral = 0;             // degrees
    std::vector<double> meanRatio;      // per cell; -1 for cells not measured
    std::vector<vtkIdType> worst;       // up to 5 cells, worst mean ratio first

    // No element a solver would refuse, among those measured.
    bool solverReady() const { return inverted == 0 && folded == 0; }
};

Quality measure(vtkUnstructuredGrid *grid);

// The mesh is one a solver takes, and yet some elements are so flat (mean
// ratio under 0.1) that the answer beside them is poor: how many, in words.
// Empty: none.
QString flatWords(const Quality &quality);

// For agents: the report as JSON ("format": "gridforge-mesh-quality").
// Cells are named by their "element id" where the grid has one.
QJsonObject toJson(const Quality &quality, vtkUnstructuredGrid *grid);

// A mesh's elements in words, by kind: "229 tetrahedra", "48 hexahedra",
// "12 hexahedra and 4 wedges" (tetrahedra, hexahedra, wedges, then any
// other cells), linear and quadratic alike.
QString elementsInWords(vtkUnstructuredGrid *grid);

// For people: a few lines, the verdict first.
QStringList summary(const Quality &quality);

} // namespace gf::mesh
