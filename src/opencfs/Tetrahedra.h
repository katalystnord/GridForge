#pragma once

// What every openCFS case here shares: the mesh of tetrahedra, linear or
// quadratic, written as Gmsh's format 2.2 for it; the values at its nodes read
// back from the HDF5 file it writes; and the elements' own shape functions,
// with which what openCFS gives is checked or taken further.

#include "core/ResultsSeries.h"

#include <QByteArray>
#include <QString>

#include <array>
#include <map>
#include <utility>
#include <vector>

#include <vtkType.h>

class vtkUnstructuredGrid;

namespace gf::opencfs {

using V = std::array<double, 3>;

// VTK's middle nodes 4 to 9 of a quadratic tetrahedron lie between these corners.
inline constexpr std::array<std::array<int, 2>, 6> kMiddles{{{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}}};

QString digits(double x);  // so that it reads back the same
V pointOf(vtkUnstructuredGrid *grid, vtkIdType p);
QString place(const V &x);
// What the study calls something, for an XML comment, where two hyphens may
// not stand together.
QString said(const QString &name);
const gf::core::NamedSet *cellSet(const gf::core::ResultsSeries &mesh, const QString &name);

// The gradients of a tetrahedron's shape functions, in space, and the size
// of what a unit of the parent element's volume is there, at the parent's
// point `at`; 4 nodes or VTK's 10.
struct Shapes {
    std::array<double, 10> value{};
    std::array<V, 10> gradient{};
    double size = 0;
};
Shapes shapesAt(const std::vector<V> &x, const V &at);
// Four points, exact for what goes with the square of the place: a straight
// element's energy. Each a quarter of the parent's sixth.
std::array<V, 4> gauss();
V parentOf(size_t node);
struct Weighed {
    V at;
    double weight;  // of the parent's volume, a sixth
};
// The parent tetrahedron as a cube folded onto it, four points along each
// side: exact to the sixth power, and a quadratic element's pressure squared
// is the fourth.
std::vector<Weighed> fine();

// VTK's type of the first cell that is no tetrahedron; 0 if all are.
int otherThanTetrahedra(vtkUnstructuredGrid *grid);
using Middles = std::map<std::pair<vtkIdType, vtkIdType>, vtkIdType>;  // an edge's middle node
Middles middlesOf(vtkUnstructuredGrid *grid);
// A side's corners, and its middle nodes after them where it has them.
std::vector<vtkIdType> sideNodes(const std::vector<vtkIdType> &corners, const Middles &middles);
// For each node the one that stands for its piece of the mesh, the same for
// all that are joined; -1 for a node in no element.
std::vector<vtkIdType> piecesOf(vtkUnstructuredGrid *grid);

// A value for each cell, known at its center, taken to the nodes: what a
// second-order polynomial through the centers round a node is there (patch
// recovery, after Zienkiewicz and Zhu), a first-order one where the cells are too
// few. Only cells of one `kind` go into one: where kinds meet the field may
// jump, and a node there has a value for each. `kind` counts from 0.
struct AtNodes {
    std::vector<std::vector<std::pair<int, V>>> of;  // each node's, by kind
    V mean(size_t node) const;                       // of its kinds, each as much
};
AtNodes toNodes(vtkUnstructuredGrid *grid, const std::vector<V> &centers, const std::vector<int> &kind);

// The mesh in meters: each cell in its region, "r1" ... "r<regions>"; the
// sides in the groups "e1" ... "e<groups>", `sideOf` counted from 0.
QString gmshText(vtkUnstructuredGrid *grid, const std::vector<int> &regionOf, int regions,
                 const std::vector<std::vector<vtkIdType>> &sides, const std::vector<size_t> &sideOf, size_t groups,
                 double toMeters);

// `result` at each of the mesh's points at a step, counted from 1, from
// openCFS's HDF5 file; a file whose nodes lie elsewhere than `mesh`'s is
// refused. Empty, with *error, on a fault.
std::vector<double> readNodes(const QString &path, const gf::core::ResultsSeries &mesh, double toMeters,
                              const QByteArray &result, int step, QString *error);
// The same where only some of the mesh has it: at `points`, by their numbers in it.
std::vector<double> readNodesAt(const QString &path, const gf::core::ResultsSeries &mesh, double toMeters,
                                const QByteArray &result, int step, const std::vector<vtkIdType> &points, QString *error,
                                size_t width = 1);  // numbers to a point: 3 for a vector
// A vector `result` for each of the mesh's cells, from its analysis `multiStep`, counted from 1.
std::vector<V> readCells(const QString &path, const gf::core::ResultsSeries &mesh, const QByteArray &result, int multiStep,
                         QString *error);
// What each of its steps stands at: a mode's frequency, Hz.
std::vector<double> readStepValues(const QString &path, const QByteArray &result, QString *error);

} // namespace gf::opencfs
