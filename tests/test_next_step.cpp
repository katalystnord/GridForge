// The status bar's next step for each state of the window.

#include "gui/CurvePlot.h"
#include "gui/NextStep.h"
#include "gui/Tone.h"

#include <cstdio>

using namespace gf::gui;

int main()
{
    int failures = 0;
    auto check = [&](const WindowState &s, const char *expected) {
        const QString got = nextStep(s);
        if (got != expected) {
            std::printf("FAIL\n  got:      %s\n  expected: %s\n", qPrintable(got), expected);
            ++failures;
        }
    };
    WindowState s;
    check(s, "Open a study: File, Open Study, or make one from a part's geometry: File, New Study from Geometry.");
    s.studyOpen = true;
    s.geometry = "dogbone.step";
    s.meshing = true;
    check(s, "Meshing dogbone.step ... the window stays yours meanwhile; Stop ends it.");
    s.meshing = false;
    s.meshStopped = true;
    check(s, "Meshing stopped. Change the mesh's size in Properties, or File, Reload to mesh again.");
    s.meshStopped = false;
    s.meshProblem = "dogbone.step holds no solid to mesh";
    check(s, "The mesh could not be made: dogbone.step holds no solid to mesh. Fix the geometry or the recipe, then "
             "File, Reload.");
    s.meshProblem.clear();
    s.meshed = true;
    s.canSolve = true;
    s.toolkit = "CalculiX";
    // A study not set up yet: each next step said in turn, from the window
    // alone (the release walkthrough, ROADMAP Phase 3).
    s.hasMaterial = s.hasSupport = s.hasLoad = false;
    s.freecadGroups = 3;
    check(s, "Mesh ready. Add the 3 groups named in FreeCAD: Study, Add Groups From FreeCAD.");
    s.freecadGroups = 0;
    check(s, "Give the part a material: Study, Add Material.");
    s.hasMaterial = true;
    check(s, "Hold the part: click the faces it is held by, then choose a support in Properties.");
    s.hasSupport = true;
    check(s, "Load it: click the faces it is loaded on, then choose Move, Force or Pressure in Properties.");
    s.shaken = true;
    check(s, "Shake it: click the faces it is shaken by, then choose Force or Pressure in Properties; or select its step, to shake what it stands on.");
    // Nothing holds it: asked for first, and then said, not refused.
    s.hasSupport = false;
    check(s, "Hold the part: click the faces it is held by, then choose a support in Properties. Or leave it free, and give it a force or a pressure.");
    s.hasLoad = true;
    check(s, "Mesh ready. Nothing holds the part, so it swings free. Press Run (F5) to solve with CalculiX, or hold it by a support.");
    s.hasSupport = true, s.hasLoad = false;
    s.shaken = false;
    s.hasLoad = true;
    check(s, "Mesh ready. Press Run (F5) to solve with CalculiX.");
    // A flow (study spec 4.10, added 2026-12-13): its fluid, where it comes
    // in and where it leaves; no support or load asked.
    {
        WindowState f = s;
        f.flow = true;
        f.toolkit = "OpenFOAM";
        f.hasMaterial = f.hasInlet = f.hasOutlet = false;
        f.hasSupport = f.hasLoad = false;
        check(f, "Give the fluid a material, with its density and viscosity: Study, Add Material.");
        f.hasMaterial = true;
        check(f, "Where the fluid comes in: click the inlet's faces, then choose Inlet in Properties.");
        f.hasInlet = true;
        check(f, "Where the fluid leaves: click the outlet's faces, then choose Outlet in Properties.");
        f.hasOutlet = true;
        check(f, "Mesh ready. Press Run (F5) to solve the flow with OpenFOAM.");
    }
    // The fluid in or around a part meshed, the study still a part's.
    {
        WindowState f = s;
        f.fluid = true;
        f.hasMaterial = false;
        check(f, "The fluid is meshed. Give the study its flow: Study, Add Step, Flow.");
        f.flow = true;
        check(f, "Give the fluid a material, with its density and viscosity: Study, Add Material.");
    }
    // An electric field (study spec 4.16): what fills it, then two potentials.
    {
        WindowState e = s;
        e.electric = true;
        e.toolkit = "openCFS";
        e.hasMaterial = e.hasSupport = e.hasLoad = false;
        check(e, "Say what fills the space between the conductors, by its relative permittivity: Study, Add Material.");
        e.hasMaterial = true;
        check(e, "Hold a conductor at a potential: click its faces, then give the volts in Properties.");
        e.potentials = 1;
        check(e, "Hold the other conductor at another potential, 0 V for ground: click its faces, then give the volts in Properties.");
        e.potentials = 2, e.potentialsDiffer = true;
        check(e, "Mesh ready. Press Run (F5) to solve the electric field with openCFS.");
    }
    // An acoustic resonance (4.18): what fills it is all it needs, in the
    // fluid inside a part as well.
    {
        WindowState a = s;
        a.sound = a.fluid = true;
        a.toolkit = "openCFS";
        a.hasMaterial = false;
        check(a, "Say what fills the space, with its speed of sound: Study, Add Material. Air at 20 \u00b0C has 343 m/s.");
        a.hasMaterial = true;
        check(a, "Mesh ready. Faces open to the air: click them, then Open in Properties. Press Run (F5) to find what it rings at with openCFS.");
    }
    // An electric current (4.17): what it is made of, where it leaves, what drives it.
    {
        WindowState e = s;
        e.current = true;
        e.toolkit = "openCFS";
        e.hasMaterial = e.hasSupport = e.hasLoad = false;
        check(e, "Say what the conductor is made of, with its electrical conductivity: Study, Add Material.");
        e.hasMaterial = true;
        check(e, "Say where the current leaves: click those faces, then hold them at 0 V in Properties.");
        e.potentials = 1;
        check(e, "Say what drives the current: click the faces it enters by, then give its amperes or their volts in Properties.");
        e.potentialsDiffer = true;
        check(e, "Mesh ready. Press Run (F5) to solve the current with openCFS.");
    }
    // A magnetic field (4.19): a current's, the air a material as well.
    {
        WindowState e = s;
        e.current = e.magnetic = true;
        e.toolkit = "openCFS";
        e.hasMaterial = e.hasSupport = e.hasLoad = false;
        check(e, "Say what each solid is, the air too, with its relative permeability, and the conductor's electrical conductivity: Study, Add Material.");
        e.hasMaterial = true;
        check(e, "Say where the current leaves: click those faces, then hold them at 0 V in Properties.");
        e.potentials = 1;
        e.potentialsDiffer = true;
        check(e, "Mesh ready. Press Run (F5) to solve the magnetic field with openCFS.");
    }
    // Heat (study spec 4.11): nothing need be held for the temperatures
    // alone; for the stress they cause, the part is.
    {
        WindowState h = s;
        h.heat = true;
        h.needsSupport = h.hasSupport = h.hasLoad = false;
        check(h, "Set its temperature: click the faces that are hot, cold or cooled, then choose Temperature, Film or Radiation in "
                 "Properties.");
        h.needsSupport = true;
        check(h, "Hold the part: click the faces it is held by, then choose a support in Properties.");
        h.needsSupport = false;
        h.hasLoad = true;
        check(h, "Mesh ready. Press Run (F5) to solve with CalculiX.");
    }
    // A group signed on faces the geometry no longer has (study spec 4.2):
    // said before a solve is tried, even after one.
    s.changedGroup = "Top";
    check(s, "Group Top's faces have changed with the geometry: select it in the Study tree to keep them as they are "
             "now, or pick them again.");
    s.outcome = WindowState::Outcome::Solved;
    s.run = 1;
    check(s, "Group Top's faces have changed with the geometry: select it in the Study tree to keep them as they are "
             "now, or pick them again.");
    s.outcome = WindowState::Outcome::None;
    s.changedGroup.clear();
    s.running = true;
    s.run = 2;
    check(s, "Solving with CalculiX, run 2: starting (0%). Stop cancels and keeps its files.");
    s.progress = "step 1, increment 7";
    s.percent = 42;
    check(s, "Solving with CalculiX, run 2: step 1, increment 7 (42%). Stop cancels and keeps its files.");
    s.running = false;
    s.outcome = WindowState::Outcome::Solved;
    check(s, "Run 2 solved. Step through the increments in Results, or Open in ParaView.");
    // Results shown with no run record (made before GridForge kept them,
    // or copied without it): not called solved, as the tree's Runs says
    // "not run yet" for them (David, 2026-12-14; tenet 10).
    s.outcome = WindowState::Outcome::Predicted;
    if (!nextStep(s).startsWith("This is a prediction, not a solve.")) {
        std::printf("  FAIL a prediction is not said to be one: %s\n", qPrintable(nextStep(s)));
        return 1;
    }
    s.outcome = WindowState::Outcome::Unrecorded;
    check(s, "Results of run 2 are shown, but the run has no record, so it cannot be traced. Press Run (F5) to "
             "solve again.");
    s.outcome = WindowState::Outcome::Cancelled;
    check(s, "Run 2 cancelled; its files are kept. Press Run (F5) to solve again.");
    s.outcome = WindowState::Outcome::Failed;
    check(s, "Run 2 failed: see the Job tab for CalculiX's own words.");
    s.outcome = WindowState::Outcome::None;
    s.canSolve = false;
    check(s, "Mesh ready. The study has no solve step to run.");
    // The tone of each kind of line a toolkit writes.
    using gf::core::ProtocolLine;
    using gf::core::readProtocolLine;
    auto tone = [&](const char *line, Tone expected) {
        if (toneOf(readProtocolLine(line)) != expected) {
            std::printf("FAIL tone of %s\n", line);
            ++failures;
        }
    };
    tone(R"({"type": "progress", "fraction": 0.42, "text": "step 1, increment 7"})", Tone::Normal);
    tone(R"({"type": "progress", "fraction": 1, "text": "step 1, increment 29"})", Tone::Done);
    tone(R"({"type": "metric", "name": "force residual", "value": 0.1})", Tone::Detail);
    tone(R"({"type": "log", "level": "info", "text": "ccx started"})", Tone::Detail);
    tone(R"({"type": "log", "level": "warning", "text": "PE below 0"})", Tone::Warning);
    tone(R"({"type": "log", "level": "error", "text": "*ERROR reading *NODE"})", Tone::Problem);
    tone(" *ERROR reading *MATERIAL. Card image:", Tone::Problem);
    tone(" *WARNING in contact: overclosure", Tone::Warning);
    tone(" Using up to 1 cpu(s) for spooles.", Tone::Detail);
    // Problems and warnings are told apart from the ember accent and each other.
    if (toneColour(Tone::Problem) == toneColour(Tone::Warning) || toneColour(Tone::Warning) == QColor(226, 92, 29)
        || toneColour(Tone::Normal).isValid()) {
        std::printf("FAIL tone colours\n");
        ++failures;
    }
    // Review 2026-12-23: results older than the study are not called solved;
    // another study's work is named, not taken for this one's run 0.
    {
        WindowState o;
        o.studyOpen = o.meshed = o.canSolve = o.hasMaterial = o.hasSupport = o.hasLoad = true;
        o.geometry = "dogbone.step";
        o.toolkit = "CalculiX";
        o.elsewhere = "bracket";
        check(o, "Ready to run, once bracket is done: it is being worked on now.");
        o.elsewhere.clear();
        o.outcome = WindowState::Outcome::Solved;
        o.run = 1;
        o.resultsOld = true;
        check(o, "The study has changed since run 1 was solved: its results are the old ones. Press Run (F5) to solve "
                 "it as it is now.");
        o.running = o.steps = true;
        check(o, "At work on the study: starting. Stop ends it and keeps what was made.");
        o.progress = "mesh: made";
        check(o, "At work on the study: mesh: made. Stop ends it and keeps what was made.");
    }
    // The measured-against-predicted plot's ticks: 1, 2 or 5 times a power
    // of ten, covering the range from 0.
    using gf::gui::niceTicks;
    auto ticks = [&](double lo, double hi, std::vector<double> expected) {
        if (niceTicks(lo, hi) != expected) {
            std::printf("FAIL ticks %g to %g:", lo, hi);
            for (double t : niceTicks(lo, hi))
                std::printf(" %g", t);
            std::printf("\n");
            ++failures;
        }
    };
    ticks(0, 60.0, {0, 20, 40, 60});
    ticks(0, 31.5, {0, 10, 20, 30, 40});
    ticks(0, 3.9, {0, 1, 2, 3, 4});
    ticks(0, 0.05, {0, 0.01, 0.02, 0.03, 0.04, 0.05});
    ticks(0, 0, {0, 0.2, 0.4, 0.6, 0.8, 1});
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
