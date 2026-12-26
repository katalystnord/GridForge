#pragma once

// What the colour legend says (docs/window-redesign.md, step 3), as the
// commercial programs and Range FEA say it: a short title, the unit on a
// line of its own, the true extremes at the ends with round values
// between, and a note on how the values were made (tenet 9). No widgets:
// tested without a display.

#include "core/Setup.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace gf::gui {

struct LegendTitle {
    QString name;  // "von Mises stress"
    QString unit;  // "MPa"; empty where the field has none or it is not known
};

// The field as the window offers it (ResultsFile::fields) in plain words
// with its unit in the study's units. A field not known is named as it is,
// without a unit, rather than guessed.
LegendTitle legendTitle(const QString &field, gf::core::Units units);

// The values written beside the bar: the field's smallest and largest
// first and last, as they are (0 where under a millionth of the range), and round values between them, none so near
// an end that the two would be written over each other.
std::vector<double> legendLabels(double lo, double hi);

// Under the bar: how the values were made, from the results' provenance
// (results.json beside the file), and "derived" where GridForge made the
// field from the solver's.
QStringList legendNote(const QString &field, const QStringList &provenance);
// The notes as one line, named for their field: "von Mises stress: at the
// nodes, ...; derived by GridForge from STRESS"; none, no line.
QString legendNoteLine(const QString &name, const QStringList &note);

// The caption's first line: the step and run whose results are shown
// (from the file's place in the study, steps/<step>/runs/<n>/results), and
// the solver that made them (results.json's "solver"; "derived by" if its
// "trust" says a derive step's toolkit did); empty if neither is
// known.
QString resultsSource(const QString &resultsFile, const QString &solver, const QString &trust = {});

} // namespace gf::gui
