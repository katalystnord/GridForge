#pragma once

// Meshing by a solve's error until its result settles (study spec 3,
// "Loops", 2026-12-11): outside the graph, as the spec places loops; each
// pass adds two ordinary steps to the study, a mesh sized by the last
// solve's stress error (a mesh step's sizeFrom and targetError, 2.1) and
// a solve on it, and runs them as gf-study run does. Every pass stays in
// the study, recorded like any other step.

#include "core/Setup.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <vector>

namespace gf::core {

// The study (study.json's object) with one pass after the solve `solveId`:
// a mesh step "refine-<k>" (k the first number not taken), by the solved
// mesh's mesher, from its geometry, with its parameters and targetError
// `target`, its sizeFrom that solve's results; and a solve step
// "refine-<k>-solve" as the solve is, on the new mesh. Empty, and *error,
// when the solve is not one, or its mesh is not a mesh step.
QJsonObject withRefinePass(const QJsonObject &study, const QString &solveId, double target, QString *meshId,
                           QString *newSolveId, QString *error);

// The study with the output "stress error" asked of each analysis step that
// asks for the stress, which a mesh sized by a solve needs; as it was where
// each does already.
QJsonObject withStressError(QJsonObject study);

// Why a study with this set-up cannot be refined by its stress error, in
// words; empty if it can. A pass reads the last step's stress, so that step
// must give one: not a flow, heat alone, or a mode's shape of no size.
QString whyNotRefined(const Setup &setup);

// What a pass's solve gave.
struct RefinePass {
    QString solve;              // its step
    long long nodes = 0;        // of its mesh
    double peak = 0;            // the largest von Mises stress, at its last time point
    long long over = 0;         // nodes whose error is over the target
    double largestError = 0;    // percent, weighed as ResultsSizes weighs it
};

// Whether to make another pass, and why not, in words. Stops when no node
// is over the target; when the peak moved by `settle` (a fraction) or less
// from the pass before; or when `most` passes have been made (passes
// beyond the first solve).
struct RefineVerdict {
    bool again = false;
    QString why;
};
RefineVerdict refineVerdict(const std::vector<RefinePass> &passes, double target, double settle, int most,
                            const QString &stressUnit);

// The passes in words, a line each: "solve: 508 nodes, peak 210 MPa, 3 nodes
// over 5 % (largest 7.2 %)"; and, with three or more, how the peak
// converges over the last three (core/Convergence).
QStringList refineSummary(const std::vector<RefinePass> &passes, double target, const QString &stressUnit);

} // namespace gf::core
