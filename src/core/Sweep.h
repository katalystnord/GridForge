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
// keys and names, in their units), or a constant of a Gmsh script that
// draws the study's geometry. Its values are listed, or evenly spaced
// ("from", "to", "steps"), or, for sampled cases, a range.
// "cases": "all", every combination; "listed", the first values together,
// then the second, ...; or {"sample": 100, "seed": 1}, a Latin hypercube:
// each parameter's range cut in as many equal parts as there are cases,
// one case in each. The same plan gives the same cases on every computer.

#include <QJsonObject>
#include <QString>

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
};

// The plan read and checked; *error, by name, if anything is not as above.
Sweep readSweep(const QJsonObject &plan, QString *error);

// Every case's values, one for each parameter, in the plan's order; with
// "all" the last parameter changes fastest.
std::vector<std::vector<double>> sweepCases(const Sweep &sweep);

// study.json with a case's values set (a script's constants are not in
// it). Empty, and *error, if the study does not take one of them.
QJsonObject caseStudy(const QJsonObject &study, const Sweep &sweep, const std::vector<double> &values, QString *error);

// A number in full for a table: 200000, not 2e+05, and as many digits as
// give the same number back.
QString tableNumber(double v);

// A line of a table of comma-separated values: a field with a comma, a
// quote or a line's end in it quoted (RFC 4180).
QString csvLine(const QStringList &fields);

} // namespace gf::core
