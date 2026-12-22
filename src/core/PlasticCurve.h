#pragma once

// A material's plastic curve (docs/material-window.md, the plastic
// curve): true yield stress against true plastic strain, the first row at
// the onset of yield (zero plastic strain), isotropic hardening, as every
// program surveyed takes it (ANSYS's multilinear isotropic hardening,
// Abaqus's and ccx's *PLASTIC, PrePoMax, Mecway, FreeCAD's nonlinear
// material) and as TenSense writes it. Stress first, then strain, in
// ccx's, Abaqus's and PrePoMax's order.
//
// Kept in the study as a ccx *PLASTIC block (study spec 4.3), its comment
// lines saying where it came from; the window shows it as a table.

#include "core/Setup.h"

#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace gf::core {

struct PlasticPoint {
    double stress = 0;  // true yield stress, in the study's units (MPa for mm-N-s, Pa for m-N-s)
    double strain = 0;  // true plastic strain
    bool operator==(const PlasticPoint &) const = default;
};

struct PlasticCurve {
    std::vector<PlasticPoint> points;
    // The block's comment lines, without their "** ": where the curve came
    // from and what was done to it, in order.
    QStringList notes;
};

// Reads a *PLASTIC block (TenSense's <name>-plastic.inp, or one cut from
// a ccx or Abaqus deck), or plain rows of stress and plastic strain
// separated by commas, semicolons, tabs or spaces, a first row of words
// taken as headings. Comment lines ("**" in a block, "#" in rows) become
// notes. Refused, with *error: a temperature column, hardening other than
// isotropic, another keyword, a row that is not two numbers, no rows.
std::optional<PlasticCurve> readPlasticText(const QString &text, QString *error);

// The stress unit a curve's notes state ("Units: MPa ..." as TenSense
// writes), "MPa" or "Pa", or empty when none is stated.
QString statedStressUnit(const PlasticCurve &curve);

// The curve in the study's units: a curve stated in MPa read into an
// m-N-s study is multiplied by 1e6 (and the other way), and a note says
// so. A curve with no stated unit is taken as the study's.
PlasticCurve inStudyUnits(PlasticCurve curve, Units units);

// What is wrong with the rows, as every program surveyed checks them:
// problems stop the curve being used (none; a first plastic strain not 0;
// a plastic strain not above the one before; a stress not above 0);
// warnings do not (a stress below the one before: softening, which ccx
// takes, ANSYS does not).
struct PlasticCheck {
    QStringList problems;
    QStringList warnings;
};
PlasticCheck checkPlasticCurve(const std::vector<PlasticPoint> &points);

// A number as the block and the window write it: the shortest that reads
// back as the same number ("0.6", not "0.59999999999999998").
QString plasticNumber(double v);

// The *PLASTIC block, its notes first as "** " lines; numbers written so
// that they read back the same.
QString writePlasticBlock(const PlasticCurve &curve);

} // namespace gf::core
