#pragma once

// A parameter study (docs/parameter-studies.md): one study solved many
// times, some of its values changed from case to case, every case kept.
// The plan is a file of its own:
//
//   {"format": "gridforge-parameter-study", "version": "1.0",
//    "study": "../my-study",
//    "parameters": [
//      {"name": "force", "item": "load:0:0", "field": "y", "values": [1000, 2000]},
//      {"name": "radius", "geometry": "part", "script": "plate.geo",
//       "constant": "r", "from": 1.5, "to": 4}],
//    "cases": "all"}
//
// A parameter is a value the window's Properties edit (core/StudyEdit's
// keys and names, in their units), or a dimension of the Gmsh script or the
// FreeCAD file that draws the study's geometry (core/DrawnPart). Its values are listed, or evenly spaced
// ("from", "to", "steps"), or, for sampled cases, a range.
// "cases": "all", every combination; "listed", the first values together,
// then the second, ...; or {"sample": 100, "seed": 1}, a Latin hypercube:
// each parameter's range cut in as many equal parts as there are cases,
// one case in each. The same plan gives the same cases on every computer.

#include "core/Setup.h"

#include "core/Study.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <map>
#include <vector>

namespace gf::core {

struct SweepParameter {
    QString name;
    QString item, field;                  // a value of the study
    QString geometry, script, constant;   // or a script's constant, for the input step `geometry`
    std::vector<double> values;           // none for a sampled range
    double from = 0, to = 0;
};

struct Sweep {
    enum class Cases { All, Listed, Sample } cases = Cases::All;
    QString study;  // as the plan says it, from the plan's folder
    std::vector<SweepParameter> parameters;
    int sample = 0;
    quint64 seed = 1;
    bool nearest = true;  // "start": a steady flow begun from its nearest solved case; "still": each from still fluid
};

// Which case each steady flow is begun from, by its number from 0 (-1: from
// still fluid), and an order to begin them in. Settled by the values alone, so
// a study gives the same however many run at once: the case nearest the
// middle first, then always the one furthest from those before, each from the
// nearest among the first 1, 2, 4, ... of them. As STAR-CCM+'s Design Reuse,
// by the distance in the inputs, each over its range.
struct SweepStarts {
    std::vector<int> from;
    std::vector<int> order;
};
SweepStarts sweepStarts(const std::vector<std::vector<double>> &cases);

// The speeds of one flow over another's: one number where every inlet's went
// by the same, else 1.
double speedRatio(const Setup &to, const Setup &from);

// The plan read and checked; *error, by name, if anything is not as above.
Sweep readSweep(const QJsonObject &plan, QString *error);

// The Gmsh scripts a plan's file draws its parts with, whole paths, each
// once; *error if it cannot be read.
QStringList planScripts(const QString &planPath, QString *error);

// Every case's values, one for each parameter, in the plan's order; with
// "all" the last parameter changes fastest.
std::vector<std::vector<double>> sweepCases(const Sweep &sweep);

// study.json with a case's values set (a script's constants are not in
// it). Empty, and *error, if the study does not take one of them.
QJsonObject caseStudy(const QJsonObject &study, const Sweep &sweep, const std::vector<double> &values, QString *error);

// The plan as its file holds it: readSweep of it gives the same again.
QJsonObject sweepJson(const Sweep &sweep);

// What of a study may vary: every number of its parts that is known now,
// typed or its material card's, under the names a plan uses.
struct Variable {
    QString item, field;
    QString title, label, unit;  // "Force: End", "y", "N"
    double value = 0;            // now
    bool fromCard = false;       // a material card's; none is typed in the study
};
std::vector<Variable> studyVariables(const Study &study);

// A Gmsh script's constants that can be set from outside, with their
// defaults: those of its DefineConstant[ ]s, comments apart. Any other
// would keep the script's own value, unsaid.
struct ScriptConstant {
    QString name;
    double value = 0;
    bool number = false;  // its default is a plain number (else 0 here)
    QString unit;         // "mm", "deg": a FreeCAD file's; a script does not say
};
std::vector<ScriptConstant> scriptConstants(const QString &script);

// Values as typed: "1000, 2000, 3000", or "1000 to 3000 in 5"; for sampled
// cases a range, "1000 to 3000". Into the parameter; false and *error if
// they are not that.
bool readValues(const QString &typed, bool sampled, SweepParameter *into, QString *error);

// Where the window keeps a study's parameter study: "<study>-sweep" beside
// it, with the plan in it (plan.json).
QString sweepFolder(const QString &studyFolder);

// What gf-study sweep left in a folder (sweep.json): a line a case.
struct SweepTable {
    struct Case {
        int number = 0;
        QString folder;               // the case's study
        std::vector<double> values;   // one for each of `parameters`
        QString state, why;           // "solved", "failed", "not run"
        std::map<QString, double> gave;  // by `quantities`
    };
    std::vector<Case> cases;     // none: nothing there
    QStringList parameters;      // "force (N)"
    QStringList quantities;      // "largest displacement (mm)", as met
    QJsonObject plan;
    QString fingerprint;         // of the study it was made from
};
SweepTable readSweepTable(const QString &folder);

// A quantity against one of the parameters, to draw: the solved cases in
// lines along which only that parameter changes, each named by the others'
// values ("2500 N", or "2500 N, 0.3") and in the parameter's order. Sampled cases are
// one cloud of points, not joined.
struct SweepSeries {
    struct Point {
        double x = 0, y = 0;
        int number = 0;  // its case
    };
    QString name;
    std::vector<Point> points;
    bool joined = false;
};
std::vector<SweepSeries> sweepSeries(const SweepTable &table, int parameter, const QString &quantity);

// A number in full for a table: 200000, not 2e+05, and as many digits as
// give the same number back.
QString tableNumber(double v);

// A line of a table of comma-separated values: a field with a comma, a
// quote or a line's end in it quoted (RFC 4180).
QString csvLine(const QStringList &fields);

} // namespace gf::core
