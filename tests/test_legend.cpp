// The colour legend's words and numbers (gui/Legend), for each field the
// window offers, in both of the study's unit systems.

#include "gui/ColorMap.h"
#include "gui/Legend.h"

#include <cmath>
#include <cstdio>

using namespace gf::gui;
using gf::core::Units;

int failures = 0;

void same(const QString &got, const QString &expected, const char *what)
{
    if (got != expected) {
        std::printf("FAIL %s\n  got:      %s\n  expected: %s\n", what, qPrintable(got), qPrintable(expected));
        ++failures;
    }
}

void title(const QString &field, Units u, const char *name, const char *unit)
{
    const LegendTitle t = legendTitle(field, u);
    same(t.name, name, qPrintable(field + " name"));
    same(t.unit, unit, qPrintable(field + " unit"));
}

void labels(double lo, double hi, std::vector<double> expected)
{
    const std::vector<double> got = legendLabels(lo, hi);
    bool ok = got.size() == expected.size();
    for (size_t i = 0; ok && i < got.size(); ++i)
        ok = std::abs(got[i] - expected[i]) <= 1e-9 * std::max(1.0, std::abs(expected[i]));
    if (!ok) {
        std::printf("FAIL labels %g to %g\n  got:     ", lo, hi);
        for (double v : got)
            std::printf(" %g", v);
        std::printf("\n  expected:");
        for (double v : expected)
            std::printf(" %g", v);
        std::printf("\n");
        ++failures;
    }
}

int main()
{
    const Units mm = Units::MillimetreNewtonSecond, m = Units::MetreNewtonSecond;
    // CalculiX's fields, and what GridForge derives from them.
    title("von Mises stress (derived)", mm, "von Mises stress", "MPa");
    title("von Mises stress (derived)", m, "von Mises stress", "Pa");
    title("DISP (magnitude)", mm, "Displacement", "mm");
    title("DISP (magnitude)", m, "Displacement", "m");
    title("PE", mm, "Equivalent plastic strain", "");
    title("CPRESS", mm, "Contact pressure", "MPa");
    title("NDTEMP", mm, "Temperature", "\u00b0C");
    title("FLUX (magnitude)", mm, "Heat flux", "mW/mm^2");
    title("FLUX (magnitude)", m, "Heat flux", "W/m^2");
    title("COPEN", m, "Contact opening", "m");
    title("FORC (magnitude)", mm, "Force", "N");
    // The OpenFOAM toolkit's; a flow's (added 2026-12-13).
    title("speed", mm, "Speed", "mm/s");
    title("speed", m, "Speed", "m/s");
    title("velocity (magnitude)", mm, "Speed", "mm/s");
    title("pressure", mm, "Pressure", "MPa");
    title("pressure", m, "Pressure", "Pa");
    title("displacement (magnitude)", mm, "Displacement", "mm");
    title("reaction (magnitude)", m, "Reaction force", "N");
    // Not known: named as it is, no unit guessed.
    title("NT", mm, "NT", "");
    title("SXX", mm, "SXX", "");

    // The plate's von Mises range: its extremes, and round values between.
    labels(9.639, 322.7, {9.639, 50, 100, 150, 200, 250, 300, 322.7});
    // A round value too near an end is left out (300 by 302.1).
    labels(0.18, 302.1, {0.18, 50, 100, 150, 200, 250, 302.1});
    // Small numbers, and a range across zero.
    labels(0, 0.02461, {0, 0.005, 0.01, 0.015, 0.02, 0.02461});
    labels(-3.2, 7.9, {-3.2, -2, 0, 2, 4, 6, 7.9});
    // A solver's rounding where the part is held is 0; a small value that is not is said.
    if (legendLabels(5.916e-10, 0.02461).front() != 0 || legendLabels(-4, 1e-9).back() != 0 || legendLabels(1e-4, 0.02461).front() != 1e-4) {
        std::printf("FAIL an end that is rounding is written as 0, and no other\n");
        ++failures;
    }
    // One value: no range to label between.
    labels(5, 5, {5});

    // How the values were made, from the provenance.
    const QStringList ccx{"solver: CalculiX Version 2.23", "source: job.frd",
                          "derived by GridForge: von Mises stress (derived), principal stresses (derived), from STRESS"};
    same(legendNote("von Mises stress (derived)", ccx).join(" | "),
         "At the nodes, extrapolated by the solver | Derived by GridForge from STRESS", "ccx von Mises");
    same(legendNote("DISP (magnitude)", ccx).join(" | "), "At the nodes", "ccx displacement");
    const QStringList foam{"solver: OpenFOAM-14", "note: solved by finite volumes on the mesh's polyhedral dual: a node's "
                                                  "value is its cell's, carried from the cell's centre to the node by "
                                                  "the cell's least-squares gradient (derived)"};
    same(legendNote("von Mises stress (derived)", foam).join(" | "),
         "At the nodes, carried from the cell centres | Derived by GridForge", "OpenFOAM von Mises");
    same(legendNote("PE", {}).join(" | "), "", "no provenance");
    // The notes as one line of the caption, named for their field (David,
    // 2026-12-14: with the other notes, top left, not under the bar).
    same(legendNoteLine("von Mises stress", {"At the nodes, extrapolated by the solver", "Derived by GridForge from STRESS"}),
         "von Mises stress: at the nodes, extrapolated by the solver; derived by GridForge from STRESS",
         "the notes' line");
    same(legendNoteLine("Displacement", {"At the nodes"}), "Displacement: at the nodes", "one note");
    same(legendNoteLine("PE", {}), "", "no notes, no line");

    // The caption in the view's corner: which step, run and solver made
    // what is shown (step 5, tenet 9).
    same(resultsSource("/s/plate/steps/solve-ccx/runs/1/results/results.vtkhdf", "CalculiX Version 2.23"),
         "solve-ccx, run 1, solved by CalculiX Version 2.23", "caption, a study's run");
    same(resultsSource("/s/plate/steps/solve/runs/12/results/results.vtkhdf", ""), "solve, run 12",
         "caption, no solver said");
    same(resultsSource("/s/crm661/job/results/results.vtkhdf", "CalculiX Version 2.23"),
         "Solved by CalculiX Version 2.23", "caption, a job folder");
    same(resultsSource("/elsewhere/results.vtkhdf", ""), "", "caption, nothing known");
    // A derive step solved nothing: seen in the window, 2026-12-24.
    same(resultsSource("/s/box/steps/safety/runs/1/results/results.vtkhdf", "Safety factor 1.0.0", "derived"),
         "safety, run 1, derived by Safety factor 1.0.0", "caption, a derive step");

    // The colors a property starts with, by what it measures; a field not
    // known gets the default, whatever its name says.
    for (const auto &[field, map] : {std::pair{"NDTEMP", "heat"}, {"FLUX (magnitude)", "heat"}, {"speed", "viridis"},
                                     {"velocity (magnitude)", "viridis"}, {"current density (magnitude)", "violet"},
                                     {"flux density", "teal"}, {"von Mises stress (derived)", "cool to warm"},
                                     {"DISP (magnitude)", "cool to warm"}, {"pressure", "cool to warm"}, {"my temperature", "cool to warm"}})
        same(usualColorMap(field), map, field);
    same(signedField("pressure") && signedField("sound pressure") && !signedField("NDTEMP") && !signedField("CPRESS") ? "yes" : "no", "yes", "signed");

    if (failures == 0)
        std::printf("all legend cases pass\n");
    return failures == 0 ? 0 : 1;
}
