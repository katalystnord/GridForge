#pragma once

// What a scan says of a part's inside (study spec 4.3, "From a scan"): the way its
// grain runs and its density, varying from place to place, read from a file of
// voxels (.vti) or cells (.vtu) and given to each element of the mesh. Each
// element takes the mean of what the file has at points spread through it, as
// Bonemat does for bone (Taddei et al. 2004), so that a finer scan is
// averaged and not picked from. The mean of a direction is that of the line
// it lies on: grain has no front and back, and neighbors in a file often
// point opposite ways.

#include "core/ResultsSeries.h"

#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <optional>
#include <vector>

namespace gf::core {

struct Setup;

struct Scan {
    QString file;      // in the study
    QString length;    // "mm", "m" or "um": what the file's lengths are in; it does not say
    QString along, across;  // its arrays of directions, both or neither
    QString density, densityUnit;  // its array, and "kg/m^3", "g/cm^3" or "t/mm^3"
    QStringList notes;             // in a job: what reading it said, by the part
};

// The names the values have on a job's mesh, one to an element.
extern const char *const kScanAlong;    // 3 numbers, of length 1
extern const char *const kScanAcross;   // 3, of length 1 and square to it
extern const char *const kScanDensity;  // in the study's units

// How many metres; 0 for a unit not known. How many kg/m^3, the same.
double metresIn(const QString &lengthUnit);
double kilogramsPerCubicMetreIn(const QString &densityUnit);

// What is in a scan's file, to choose from.
struct ScanFile {
    struct Array {
        QString name;
        int parts = 1;               // numbers to a place: 1 a density, 3 a direction
        double least = 0, most = 0;  // of 1: its values, those that are numbers
    };
    std::vector<Array> arrays;
    std::array<double, 3> size{};  // from end to end, in the file's own lengths
    long long places = 0;          // voxels or cells
};
// On a fault, one without arrays and *error.
ScanFile lookAtScan(const QString &path, QString *error);

struct ScanValues {
    std::vector<std::array<double, 3>> along, across;  // empty: the scan has none
    std::vector<double> density;                       // in the file's unit
    QStringList notes;
};
// The values of these elements of the mesh, whose lengths are `lengthInFile` of the
// file's each. On a fault (no file, no such array, elements outside it), none and *error.
ScanValues readScan(const QString &path, const Scan &scan, vtkUnstructuredGrid *mesh, const std::vector<vtkIdType> &elements,
                    double lengthInFile, QString *error);

// The grid with the values of every scan of the set-up on its elements (NaN where none
// is), its files read from the study's folder; what there is to say, by group. On a
// fault, null and *error.
vtkSmartPointer<vtkUnstructuredGrid> withScans(const ResultsSeries &mesh, const Setup &setup, const QString &studyDir,
                                               std::map<QString, QStringList> *notes, QString *error);

} // namespace gf::core
