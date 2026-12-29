#pragma once

// The one next step, in the status bar: what the window is doing, or
// what the user does next. Pure, so each state is tested without a window.

#include <QString>

namespace gf::gui {

struct WindowState {
    bool studyOpen = false;
    QString geometry;         // the geometry file's name
    bool meshing = false;
    QString meshProblem;      // why the mesh could not be made
    QString meshHeld;         // the study's own mesher, not allowed to run yet
    bool meshStopped = false; // the user stopped the meshing
    QString changedGroup;     // a group whose faces the geometry no longer has
    bool meshed = false;
    bool canSolve = false;    // the study has a solve step
    // Set-up still to do before a solve (each said in turn):
    int freecadGroups = 0;    // groups in a FreeCAD group file the study lacks
    bool hasMaterial = true;  // a material assigned
    QString unlaid;           // "Wood lies in Plank": stiffer one way, and which way not said
    bool hasSupport = true;   // a support, from the start or in a step
    bool hasLoad = true;      // a load in a step
    bool flow = false;        // a flow (study spec 4.10): these instead of a support and a load
    bool electric = false;          // its one step is an electric field
    bool current = false;           // or an electric current
    bool magnetic = false;          // and the magnetic field it makes
    bool sound = false;             // or an acoustic resonance
    bool piezo = false;             // or of piezoelectric ceramic
    bool rings = false;             // what it rings at
    bool hasCeramic = false, allPoled = false;
    int potentials = 0;             // how many groups are held at one
    bool potentialsDiffer = false;  // at two or more, or a current given beside one
    bool hasInlet = true, hasOutlet = true;
    bool fluid = false;       // the mesh is the fluid in or around a part
    bool heat = false;        // a heat or thermal stress step (study spec 4.11)
    bool shaken = false;      // a frequency response
    bool impact = false;   // parts that hit each other
    bool hasContact = false;
    bool needsSupport = true; // not in a heat step: temperatures need nothing held
    QString toolkit;          // the solve toolkit's name
    bool running = false;
    bool steps = false;       // running, by gf-study: its steps, a refinement, a check
    QString elsewhere;        // another study being worked on, which Run waits for
    bool resultsOld = false;  // the study has changed since the run solved
    int run = 0;              // the run running, or the last
    QString progress;         // "step 1, increment 7"
    int percent = 0;
    // Unrecorded: results shown whose run has no record (run.json), so it
    // cannot be traced (tenet 10).
    // Predicted: a trained model's results shown, not solved.
    bool predictionSolved = false;  // the same values solved too
    // QuickLook: the study solved on a coarse mesh, beside it.
    enum class Outcome { None, Solved, Unrecorded, Predicted, QuickLook, Cancelled, Failed } outcome = Outcome::None;
};

QString nextStep(const WindowState &s);

} // namespace gf::gui
