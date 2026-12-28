#pragma once

// Results on their way to ParaView: one unstructured grid per time point,
// and the provenance the files carry (tenet 9: which solver and version,
// what was converted, what was derived). Solver-neutral; a back end fills
// it, the writer writes it.

#include <QString>
#include <QStringList>

#include <vtkSmartPointer.h>
#include <vtkUnstructuredGrid.h>

#include <initializer_list>
#include <string>
#include <set>
#include <vector>

class vtkDataArray;
class vtkPartitionedDataSetCollection;
class vtkPointData;

namespace gf::core {

struct TimePoint {
    double time = 0;
    vtkSmartPointer<vtkUnstructuredGrid> grid;
    // What it is, where its time alone does not say: "mode 1, 209.3 Hz",
    // "buckling mode 1, factor 10813.54". Empty for an increment of a step.
    QString name;
};

// A named part of the model, from the solver's deck: a node set by its
// points, an element set by its cells (indices into every time point's
// grid, which all share one mesh).
struct NamedSet {
    QString name;
    bool nodes = true;
    std::vector<vtkIdType> members;
};

struct ResultsSeries {
    std::vector<TimePoint> points;
    std::vector<NamedSet> sets;
    QStringList provenance;  // "solver: CalculiX Version 2.23", ...; written into every file
    // Fields written in double precision, by name: a flow's pressure, whose
    // fall of a pascal from 20 MPa singles (2 Pa apart there) made the same
    // everywhere (review 2026-12-26).
    std::set<std::string> precise;
};

// Writes <dir>/<base>.pvd and one <dir>/<base>_NNNN.vtu per time point.
// Returns the paths written, or an empty list with *error set.
QStringList writeVtuSeries(const ResultsSeries &series, const QString &dir, const QString &base,
                           QString *error);

// Writes one VTKHDF file holding every time point: the whole model as the
// block Model, each set as a block under NodeSets (vertices at its points)
// or ElementSets (its cells), each with the point data and provenance.
// A set's block is named as VTK allows (letters beyond ASCII and brackets
// dropped, made unique) and carries the set's own name as the string
// "set name" in its field data: find a set by that (setBlock). Sets of the same
// members are one block under each of their names, "set name" then listing them
// all, and an element set of every element is the block Model.
// Fields are stored in single precision (David, 2026-11-17), and the
// provenance says so; ids and coordinates as they are.
// False with *error set if it cannot.
bool writeVtkHdf(const ResultsSeries &series, const QString &path, QString *error);

// A set's block in a results file read back (the collection a reader gives
// for one time point of a file writeVtkHdf wrote), a node set's or an
// element set's: the one whose "set name" is `name`; in a file written
// before blocks carried it, the one whose node name is VTK's of `name`.
// Null if none.
vtkUnstructuredGrid *setBlock(vtkPartitionedDataSetCollection *collection, bool nodes, const QString &name);

// What a results file read back (one time point's collection) lacks of
// the series written: the model with all its points, and each set, found
// by its own name, with all its members. Empty when nothing is missing.
// writeVtkHdf reads back what it wrote and refuses a file that lacks any
// (2026-12-08: HDF5 refused a set's link, and VTK's writer said nothing).
QString missingFrom(vtkPartitionedDataSetCollection *read, const ResultsSeries &series);

// The whole model's block in a results file read back; null if it has none.
vtkUnstructuredGrid *modelBlock(vtkPartitionedDataSetCollection *collection);

// A group's node set as a solver's results have it: by its own name, or as
// the deck writes it (spaces and commas to "_"). Null if none.
vtkUnstructuredGrid *solverSet(vtkPartitionedDataSetCollection *collection, const QString &group);

// The first of these fields that has three components, as solvers name one
// field differently. Null if none.
vtkDataArray *vectorOf(vtkPointData *fields, std::initializer_list<const char *> names);

} // namespace gf::core
