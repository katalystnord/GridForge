#pragma once

// A part's values place by place, read from a file of voxels (.vti) or cells
// (.vtu) (study spec 4.3, "Place by place"): its density, and which way its
// material's X or Y points, any of them alone. Whatever made the file: a scan,
// a model of how the part was made, a few lines of Python. Each element takes
// the mean of what the file has at points spread through it, as Bonemat does
// (Taddei et al. 2004), so that a finer file is averaged and not picked from.
// The mean of a direction is that of the line it lies on: a direction here has
// no front and back, and neighbors in a file often point opposite ways.

#include "core/ResultsSeries.h"

#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <optional>
#include <vector>

namespace gf::core {

struct Setup;

struct Mapped {
    QString file;      // in the study
    QString length;    // "mm", "m" or "um": what the file's lengths are in; it does not say
    QStringList x, y;  // its names for the directions of the material's X and Y: one of three numbers, or three of one; none: not taken
    QString density, densityUnit;  // its name for the density, and "kg/m^3", "g/cm^3" or "t/mm^3"
    QStringList notes;             // in a job: what reading it said, by the part
};

// The names the values have on a job's mesh, one to an element.
extern const char *const kMappedX;        // 3 numbers, of length 1
extern const char *const kMappedY;        // 3, of length 1 and square to it
extern const char *const kMappedDensity;  // in the study's units

// How many metres; 0 for a unit not known. How many kg/m^3, the same.
double metresIn(const QString &lengthUnit);
double kilogramsPerCubicMetreIn(const QString &densityUnit);

// What is in such a file, to choose from.
struct MappedFile {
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
MappedFile lookAtMapped(const QString &path, QString *error);

// The line most of some directions lie along, from the sum of each times itself; how much of them it has, 0 to 1.
std::array<double, 3> mainLine(const double sum[3][3], double *share);

struct MappedValues {
    std::vector<std::array<double, 3>> x, y;  // empty: not asked for; NaN: the file has none there
    std::vector<double> density;              // in the file's unit; the same
    QStringList notes;
};
// The values of these elements of the mesh, whose lengths are `lengthInFile` of the
// file's each. On a fault (no file, no such array, elements outside it), none and *error.
MappedValues readMapped(const QString &path, const Mapped &from, vtkUnstructuredGrid *mesh, const std::vector<vtkIdType> &elements,
                        double lengthInFile, QString *error);

// The grid with every part's values from its file on its elements (NaN where none is), the
// files read from the study's folder; what there is to say, by group. On a fault, null and *error.
vtkSmartPointer<vtkUnstructuredGrid> withMapped(const ResultsSeries &mesh, const Setup &setup, const QString &studyDir,
                                                std::map<QString, QStringList> *notes, QString *error);

} // namespace gf::core
