#include "gui/NextStep.h"

namespace gf::gui {

QString nextStep(const WindowState &s)
{
    using O = WindowState::Outcome;
    // Said where Run is next, but waits.
    auto ready = [&](const QString &words) {
        return s.elsewhere.isEmpty()
                   ? words
                   : QStringLiteral("Ready to run, once %1 is done: it is being worked on now.").arg(s.elsewhere);
    };
    if (!s.studyOpen)
        return QStringLiteral("Open a study: File, Open Study, or make one from a part's geometry: File, New Study from Geometry.");
    if (s.meshing)
        return QStringLiteral("Meshing %1 ... the window stays yours meanwhile; Stop ends it.").arg(s.geometry);
    if (s.meshStopped)
        return QStringLiteral("Meshing stopped. Change the mesh's size in Properties, or File, Reload to mesh again.");
    if (!s.meshHeld.isEmpty())
        return QStringLiteral("This study brings its own mesher, %1. Press Run (F5) to allow it, if you trust who made "
                              "the study.")
            .arg(s.meshHeld);
    if (!s.meshProblem.isEmpty())
        return QStringLiteral("The mesh could not be made: %1. Fix the geometry or the recipe, then File, Reload.")
            .arg(s.meshProblem);
    if (!s.changedGroup.isEmpty() && !s.running)
        return QStringLiteral("Group %1's faces have changed with the geometry: select it in the Study tree to keep "
                              "them as they are now, or pick them again.")
            .arg(s.changedGroup);
    if (s.running && s.steps)
        return QStringLiteral("At work on the study: %1. Stop ends it and keeps what was made.")
            .arg(s.progress.isEmpty() ? QStringLiteral("starting") : s.progress);
    if (s.running)
        return QStringLiteral("Solving with %1, run %2: %3 (%4%). Stop cancels and keeps its files.")
            .arg(s.toolkit)
            .arg(s.run)
            .arg(s.progress.isEmpty() ? QStringLiteral("starting") : s.progress)
            .arg(s.percent);
    if (s.outcome == O::Solved && s.resultsOld)
        return ready(QStringLiteral("The study has changed since run %1 was solved: its results are the old ones. "
                                    "Press Run (F5) to solve it as it is now.")
                         .arg(s.run));
    if (s.outcome == O::Solved)
        return QStringLiteral("Run %1 solved. Step through the increments in Results, or Open in ParaView.").arg(s.run);
    if (s.outcome == O::Unrecorded)
        return QStringLiteral("Results of run %1 are shown, but the run has no record, so it cannot be traced. "
                              "Press Run (F5) to solve again.")
            .arg(s.run);
    if (s.outcome == O::Predicted)
        return s.predictionSolved
                   ? QStringLiteral("This is a prediction, not a solve. The same values are solved too: Open the Solved "
                                    "One, in the Prediction dock.")
                   : QStringLiteral("This is a prediction, not a solve. Solve This One, in the Prediction dock, checks it.");
    if (s.outcome == O::QuickLook)
        return QStringLiteral("This is a quick look, on elements twice as large: the shape is close, a peak in the stress may "
                              "read low. Press Run (F5) for the study's own solve.");
    if (s.outcome == O::Cancelled)
        return QStringLiteral("Run %1 cancelled; its files are kept. Press Run (F5) to solve again.").arg(s.run);
    if (s.outcome == O::Failed)
        return QStringLiteral("Run %1 failed: see the Job tab for %2's own words.").arg(s.run).arg(s.toolkit);
    if (s.meshed && s.canSolve) {
        // What a solve still needs, one step at a time.
        if (s.freecadGroups > 0)
            return QStringLiteral("Mesh ready. Add the %1 named in FreeCAD: Study, Add Groups From FreeCAD.")
                .arg(s.freecadGroups == 1 ? QStringLiteral("group") : QStringLiteral("%1 groups").arg(s.freecadGroups));
        if (s.fluid && !s.flow && !s.sound)
            return QStringLiteral("The fluid is meshed. Give the study its flow: Study, Add Step, Flow.");
        if (s.flow && !s.hasMaterial)
            return QStringLiteral(
                "Give the fluid a material, with its density and viscosity: Study, Add Material.");
        if (s.flow && !s.hasInlet)
            return QStringLiteral("Where the fluid comes in: click the inlet's faces, then choose Inlet in Properties.");
        if (s.flow && !s.hasOutlet)
            return QStringLiteral("Where the fluid leaves: click the outlet's faces, then choose Outlet in Properties.");
        if (s.flow)
            return ready(QStringLiteral("Mesh ready. Press Run (F5) to solve the flow with %1.").arg(s.toolkit));
        if (s.sound && !s.hasMaterial)
            return QStringLiteral("Say what fills the space, with its speed of sound: Study, Add Material. Air at 20 \u00b0C has 343 m/s.");
        if (s.sound)
            return ready(QStringLiteral("Mesh ready. Faces open to the air: click them, then Open in Properties. Press Run (F5) to find "
                                        "what it rings at with %1.").arg(s.toolkit));
        if (s.piezo && !s.hasCeramic)
            return QStringLiteral("Choose the ceramic: Study, Add Material, under Piezoelectric ceramics. A metal it is bonded to is added the same way.");
        if (s.piezo && !s.allPoled)
            return QStringLiteral("Say which way the ceramic is poled: click the face its poling points out of, then Out of this face in Properties.");
        if (s.piezo && s.potentials == 0)
            return QStringLiteral("Give the ceramic its electrodes: click a face, then its voltage in Properties, 0 V for ground. Right-click a part to hide it and reach a face behind it.");
        if (s.piezo && !s.rings && !s.hasSupport)
            return QStringLiteral("Hold the part: click the faces it is held by, then choose a support in Properties.");
        if (s.piezo && !s.rings && !s.potentialsDiffer && !s.hasLoad)
            return QStringLiteral("Say what drives it: another electrode at another voltage, or faces pressed by a force or a pressure.");
        if (s.piezo)
            return ready((s.rings ? QStringLiteral("Mesh ready. Press Run (F5) to find what it rings at with %1.")
                                  : QStringLiteral("Mesh ready. Press Run (F5) to solve with %1.")).arg(s.toolkit));
        if (s.magnetic && !s.hasMaterial)
            return QStringLiteral("Say what each solid is, the air too, with its relative permeability, and the conductor's electrical conductivity: Study, Add Material.");
        if (s.current && !s.hasMaterial)
            return QStringLiteral("Say what the conductor is made of, with its electrical conductivity: Study, Add Material.");
        if (s.current && s.potentials == 0)
            return QStringLiteral("Say where the current leaves: click those faces, then hold them at 0 V in Properties.");
        if (s.current && !s.potentialsDiffer)
            return QStringLiteral("Say what drives the current: click the faces it enters by, then give its amperes or their volts in Properties.");
        if (s.magnetic)
            return ready(QStringLiteral("Mesh ready. Press Run (F5) to solve the magnetic field with %1.").arg(s.toolkit));
        if (s.current)
            return ready(QStringLiteral("Mesh ready. Press Run (F5) to solve the current with %1.").arg(s.toolkit));
        if (s.electric && !s.hasMaterial)
            return QStringLiteral("Say what fills the space between the conductors, by its relative permittivity: Study, Add Material.");
        if (s.electric && s.potentials == 0)
            return QStringLiteral("Hold a conductor at a potential: click its faces, then give the volts in Properties.");
        if (s.electric && !s.potentialsDiffer)
            return QStringLiteral("Hold the other conductor at another potential, 0 V for ground: click its faces, then give the volts in Properties.");
        if (s.electric)
            return ready(QStringLiteral("Mesh ready. Press Run (F5) to solve the electric field with %1.").arg(s.toolkit));
        if (!s.hasMaterial)
            return QStringLiteral("Give the part a material: Study, Add Material.");
        if (!s.unlaid.isEmpty())
            return QStringLiteral("Say which way %1: click a face its grain points out of, then Along in Properties.").arg(s.unlaid);
        if (s.impact && !s.hasLoad)
            return QStringLiteral("Say what moves: select the impact step, then a part and its velocity in Properties.");
        if (s.impact && !s.hasContact)
            return QStringLiteral("Say what meets: name the faces that hit each other as groups, then Study, Add Contact; or let a face land on an elastic support.");
        if (s.impact)
            return ready(QStringLiteral("Mesh ready. Press Run (F5) to solve with %1.").arg(s.toolkit));
        const bool free = s.needsSupport && !s.hasSupport;
        if (free && !(s.shaken && s.hasLoad))
            return QStringLiteral("Hold the part: click the faces it is held by, then choose a support in Properties.")
                   + (s.shaken ? QStringLiteral(" Or leave it free, and give it a force or a pressure.") : QString());
        if (s.heat && !s.hasLoad)
            return QStringLiteral("Set its temperature: click the faces that are hot, cold or cooled, then choose "
                                  "Temperature, Film or Radiation in Properties.");
        if (!s.hasLoad && s.shaken)
            return QStringLiteral("Shake it: click the faces it is shaken by, then choose Force or Pressure in Properties; or select its step, to shake what it stands on.");
        if (!s.hasLoad)
            return QStringLiteral(
                "Load it: click the faces it is loaded on, then choose Move, Force or Pressure in Properties.");
        if (free)
            return ready(QStringLiteral("Mesh ready. Nothing holds the part, so it swings free. Press Run (F5) to solve with %1, or hold it by a support.").arg(s.toolkit));
        return ready(QStringLiteral("Mesh ready. Press Run (F5) to solve with %1.").arg(s.toolkit));
    }
    if (s.meshed)
        return QStringLiteral("Mesh ready. The study has no solve step to run.");
    return QStringLiteral("Open a study: File, Open Study, or make one from a part's geometry: File, New Study from Geometry.");
}

} // namespace gf::gui
