#pragma once

// A measured field set beside a solve's (SurView's docs/specs/field-export-v1.md,
// section 6, "field-export" below): the movement and strain a camera saw on a
// part's surface, and the same as the solve predicts them there. The two are
// made alike before they are compared: the prediction is taken at the measured
// points, carried into the photograph's frame, freed of the movement of the
// grips, and its strain fitted as the measurement's was, over the same
// neighbors. A model laid straight over a measurement is sharper than any
// camera, and its peaks would read as errors (Lava, Jones et al. 2020).
//
// The file is known by what it declares, never by who wrote it.

#include <QString>
#include <QStringList>

#include <vtkSmartPointer.h>
#include <vtkUnstructuredGrid.h>

#include <array>
#include <limits>
#include <optional>
#include <vector>

namespace gf::core {

using Place = std::array<double, 3>;
using Pixel = std::array<double, 2>;

struct Landmark {
    QString name;
    Place at{};  // on the photograph (px, z 0) or on the part
};

struct MeasuredField {
    vtkSmartPointer<vtkUnstructuredGrid> grid;  // as the file has it
    QString name;                               // the file's
    std::vector<Pixel> at, moved;               // px, x right and y down; moved: NaN where not solved
    std::vector<bool> solved;
    std::vector<double> zncc;                   // empty: the file has none
    std::vector<double> error;                  // px, one standard deviation; NaN or empty: not known
    std::vector<Place> strain;                  // exx, eyy, exy (tensor); empty: none in the file
    // How the strain was fitted; no radius: not said.
    std::optional<double> radius;
    int fewest = 0;
    double floor = -1;                          // of zncc
    bool greenLagrange = false;
    QString fit;                                // "plane", another's, or empty
    std::vector<Landmark> landmarks;
    std::optional<double> mmPerPixel, force, referenceForce;
    int frame = 0;                              // 0: not said
    QString forceSource;
};

// On a fault, an empty field and *error.
MeasuredField readMeasuredField(const QString &path, QString *error);

// Where the photograph lies on the part: a place on the part is
// origin + scale * (x * right + y * down).
struct Placement {
    Place origin{}, right{}, down{};
    double scale = 0;     // the part's lengths to a pixel
    double off = 0;       // how far the marks are off their points, rms, the part's lengths
    int marks = 0;
    Place on(const Pixel &p) const;
};

// The photograph laid on a face looking along `outward` toward the camera, by
// marks known in both (two or more, by name): a turn, a scale and a shift,
// least squares. On a fault (too few, all in one place), scale 0 and *error.
Placement placePhotograph(const std::vector<Landmark> &onPhotograph, const std::vector<Landmark> &onPart,
                          const Place &outward, QString *error);

// Strain fitted to movements as SurView fits it (field-export, section 2): a
// plane through the points strictly nearer than `radius`, or the `fewest`
// nearest where fewer are, of those only `usable` ones; NaN where fewer than
// `fewest` are left, or the point itself is not usable.
std::vector<Place> fitStrain(const std::vector<Pixel> &at, const std::vector<Pixel> &moved, const std::vector<bool> &usable,
                             double radius, int fewest, bool greenLagrange);

// The turn and shift that bring one set of movements nearest another, least
// squares; the movements after it. Points NaN in either count for nothing.
struct RigidFit {
    double turn = 0;  // radians, from x toward y
    Pixel shift{};    // of the points' middle, px
    std::vector<Pixel> moved;
};
RigidFit rigidOnto(const std::vector<Pixel> &at, const std::vector<Pixel> &moved, const std::vector<Pixel> &target);

struct FieldQuestion {
    QString face;                  // the group of faces the camera saw
    std::vector<Landmark> marks;   // the landmarks' points on the part, by name
    QString forceOn;               // the group the test's force acts on; empty: the time is given
    int modelShare = 1;            // the model is 1/N of the test piece by symmetry
    std::optional<double> time;    // of the solve, where the frame has no force
    double mmPerLength = 1;        // the study's length in mm (m: 1000)
    QStringList mirrors;           // groups of flat faces the part is mirrored in (a quarter by symmetry: two)
};

struct FieldComparison {
    // How one quantity agrees, over the points compared.
    struct Agreement {
        QString name;              // "movement", "strain along x", ...
        double rms = 0;            // of the difference; mm, or 1
        double largest = 0;        // measured, by size
        double there = 0;          // predicted where that is
        int points = 0;
    };
    vtkSmartPointer<vtkUnstructuredGrid> grid;  // the measured points, with measured, predicted and difference
    Placement placement;
    double time = 0, turn = 0;
    std::vector<Agreement> agreements;
    int compared = 0, unsolved = 0, outside = 0;
    double within = std::numeric_limits<double>::quiet_NaN();  // the share within twice the measurement's own error
    QStringList notes;       // what could not be done as asked, and why
    QStringList provenance;
    QString words;
};

// On a fault, no grid and *error.
FieldComparison compareField(const MeasuredField &measured, const QString &resultsPath, const FieldQuestion &question, QString *error);

// Written as .vtu for ParaView, its provenance in it. Empty, or what went wrong.
QString writeFieldComparison(const FieldComparison &comparison, const QString &path);

struct Study;
struct StudyStep;

// A study's compare step on a measured field (study spec 2.5): what is wrong
// with its parameters, from "parameters." on, or empty; and what it asks.
QString fieldComparisonFault(const Study &study, const StudyStep &step);
FieldQuestion fieldQuestion(const Study &study, const StudyStep &step);

} // namespace gf::core
