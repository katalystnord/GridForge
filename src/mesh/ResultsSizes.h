#pragma once

// Element sizes from a solve's stress error, for the next mesh (a mesh
// step's sizeFrom, study spec 2.1): ccx's estimate (*EL FILE ERR, the
// ERROR block's one component, "STR(%)") and a size wanted at each node,
// so that a mesh made to those sizes brings the error under a target.
//
// What ccx estimates (2.23, errorestimator.f): over each element, the
// spread of the worst principal stress at its integration points relative
// to its largest there, times 30 for C3D10; at a node, the largest over its
// elements. For a smooth field that falls as h, whatever the elements'
// order. Linear tetrahedra (C3D4, one point) are always 0. Relative to the
// stress where it is, it stays near 30 % wherever that stress passes
// through nought, however fine the mesh; so the error used here is ccx's
// times the node's von Mises stress over the part's largest: the error
// relative to the part's highest stress (derived by GridForge, and said).
//
// A node's size now is the mean length of its element edges (a middle
// node's, its own edge's). The size wanted is that times target / error.
// Never larger than now (the next mesh is made finer where it must be, not
// coarser), and never under a quarter of now in one pass.

#include <QString>

#include <vtkSmartPointer.h>

#include <array>
#include <vector>

class vtkStaticCellLocator;
class vtkStaticPointLocator;
class vtkUnstructuredGrid;

namespace gf::mesh {

// The sizes wanted at each of the mesh's points, given the error there
// (percent, one per point) and the target (percent).
std::vector<double> wantedSizes(vtkUnstructuredGrid *mesh, const std::vector<double> &error, double target);

struct ErrorSizes {
    // The solved mesh in the geometry's millimetres, its points' wanted
    // sizes as the point array "size wanted"; and found by locators.
    vtkSmartPointer<vtkUnstructuredGrid> grid;
    vtkSmartPointer<vtkStaticCellLocator> cells;
    vtkSmartPointer<vtkStaticPointLocator> points;
    int nodes = 0;  // 0 when it could not be read
    int over = 0;   // the nodes whose error is over the target
    double largestError = 0, smallestSize = 0;
};

// From a results file as GridForge writes it (core::writeVtkHdf, the
// mesh in the study's lengths): the error at each node, weighed as above
// at each time point, the largest over them; lengths times toGeometry
// (1000 from metres). largestError is the weighed one.
ErrorSizes errorSizes(const QString &path, double target, double toGeometry, QString *error);

// The size wanted at p (millimetres): inside the mesh, interpolated as
// its element does; outside it (a curved face met a little differently
// by the new mesh), the nearest node's.
double sizeAt(const ErrorSizes &sizes, const std::array<double, 3> &p);

} // namespace gf::mesh
