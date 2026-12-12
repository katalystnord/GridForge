# GUI: how commercial FEA and CFD programs look (2026-12-12)

Written for the window's redesign, after David compared GridForge with
Range FEA and asked what the commercial programs do. It adds to
[gui-layouts.md](gui-layouts.md), which covered PrePoMax, FreeCAD FEM,
Abaqus/CAE, ANSYS Mechanical, Mecway, SALOME, ElmerGUI, CMB and ParaView.

Facts below come from each vendor's own documentation and product pages
(sources at the end). Where a vendor's pages could not be reached, that
is said. Screenshots of Range FEA, Ansys Fluent's web interface,
SimScale, Simcenter Inspire, Onshape, COMSOL and SOLIDWORKS were looked
at directly; the rest is from the documentation's text. Lines marked
*Judgement* are ours.

## 1. The answer

Good programs agree on the skeleton, and it is the one GridForge already
has: a tree on the left, the selection's settings beside or under it, the
view taking the rest, messages in a tab at the bottom. COMSOL, Inspire,
SOLIDWORKS, STAR-CCM+, SimScale and Range FEA all work this way. So the
redesign does not need a new layout. What separates the good programs
from ours is inside that layout:

1. **The view gets most of the window.** Fluent's web interface floats
   everything over the view; the others keep side panels narrow and
   the message area small.
2. **The tree is a checklist in workflow order.** SimScale marks every
   set-up item: green tick when done, red circle when something required
   is missing. Onshape shows grey, yellow, a progress bar, then a green
   check when converged. COMSOL's manual: "from top to bottom, the model
   tree defines an orderly sequence of operations."
3. **A check before solving.** Fusion's Pre-check, Inspire's model check,
   MSC Apex's Analysis Readiness panel, Range's list of errors and
   warnings before the solver starts.
4. **Stale work is flagged.** Fusion marks the mesh and results "no
   longer current" when the design changes.
5. **The legend is a control.** Bounds are typed or dragged, and the true
   minimum and maximum stay visible (Fusion, Onshape, SimScale). Units on
   the legend, a reset to the data's range, a number format, a colour
   for values out of range or above yield (SOLIDWORKS).
6. **Deformation has a stated default** and is drawn over the undeformed
   outline: Fusion's "Adjusted" scale is 0.5 times the bounding-box
   diagonal over the largest displacement; Onshape's is 15 % of the
   diagonal. SOLIDWORKS writes the scale in the view ("Deformation
   scale: 1").
7. **The view says what it shows.** SOLIDWORKS's "plot details" print
   model, study, plot type and deformation scale in the corner. Range
   prints "Smoothed. Element range: 0 to 67.35" under its legend, and its
   manual says smoothing "lowers peak values".
8. **Values on demand.** Probes with callouts in the view (SOLIDWORKS),
   hover read-out (Onshape), a point inspector and min/max/average
   statistics (SimScale).
9. **Lit, shaded parts with the mesh faint on top** (Range's bracket,
   Inspire, Onshape). Ours is flat colour.

Nobody shows in the results view how far a result can be trusted beyond
that. Onshape's converged check and Range's smoothing note come closest;
convergence otherwise lives in separate plots. Tenet 9 is where GridForge
can lead.

## 2. Program by program

**COMSOL Multiphysics 6.4.** Ribbon on Windows; menus and toolbars on
macOS and Linux. Model Builder tree, Settings and Graphics side by side.
Messages, Progress and Log as tabs at the bottom; the Log keeps
convergence, time and memory from earlier runs. Ribbon tabs run in
workflow order: Definitions, Geometry, Materials, Physics, Mesh, Study,
Results. Legend: show min and max, 1 to 15 digits, positions. Min/Max
markers are their own plot node. Settings show beside the tree, never in
modal dialogs.

**SOLIDWORKS Simulation 2025.** Study tree under the part tree; one tab
per study under the view. Folders: parts and materials, Connections,
Fixtures, External Loads, Mesh, then Results. An optional Simulation
Advisor walks the stages. Chart Options: min/max annotation, plot
details, automatic or defined range with colours above and below it,
number format, colour maps. Probe with callouts. *Judgement:* its
PropertyManagers replace the tree while you edit, so the model's
structure goes out of sight.

**Autodesk Fusion Simulation.** Setup and Results tabs; the Setup
toolbar runs in workflow order (Study, Simplify, Materials, Constraints,
Loads, Contacts, Solve with Pre-check and Mesh), and the help says "work
your way along the toolbar". Safety factor is the first result shown.
Legend range sliders with the actual extremes always shown. Deformation:
Undeformed, Actual, Adjusted, and Adjusted 0.5x, 2x, 5x. *Judgement:* two
results viewers with different legend controls is confusing.

**Simcenter Inspire** (formerly Altair Inspire; altair.com now redirects
to Siemens). Ribbon grouped by task, Model Browser and Property Editor on
the left, view controls in the view, a unit-system selector in the
status bar. Text prompts under each tool. Analysis Explorer: run and
load-case choice, displacement, safety factor, percent of yield, von
Mises; a slider that also masks values above or below a threshold; a
compare-runs table.

**Simcenter Femap 2512 and Simcenter 3D.** Panes and menus: Model Info
tree, Entity Editor, a sortable Data Table beside the view, Messages, a
PostProcessing Toolbox; Simcenter 3D has separate simulation and
post-processing navigators. Femap 2512 adds "traceability" that keeps
run data together. *Judgement:* pane-heavy and dated; the Data Table is
the idea worth keeping.

**Ansys Discovery 2025 R2.** Ribbon, physics and model trees on the
left, shortcut controls inside the view, a stage navigator (Explore,
Refine). Results stream into the view as it solves; failed mesh regions
are shown in red. Develop3D calls the interface "configured a little
differently to other systems".

**Onshape Simulation.** No mesh step: meshing is automatic with five
adaptive passes. Status: grey ready, yellow warning with a fix in its
tooltip, a progress bar, a green check when converged. Viridis by
default; the default maximum comes from a statistical analysis and sits
under the true peak so a singularity does not wash out the colours, and
an asterisk marks bounds the user changed. Deformation 15 % of the
diagonal over an undeformed wireframe. The help states plainly where it
is weak (aspect ratio over 100:1, thin sheet metal).

**MSC Apex** (now Cadence). The pages returned 403; from search
snippets only: an Analysis Readiness panel with model diagnostics and a
Study Manager. Not checked further.

**Ansys Fluent 2025.** Desktop: a ribbon in workflow order, an Outline
tree ordered "to follow the typical setup workflow", task pages beside
it, a console under the graphics. Web interface: the tree, settings,
console and residual plot float over a full-window view; a Setup,
Solution, Results navigator at the bottom; progress in the status bar;
the colour map edited by double-clicking it in the view. *Judgement:*
four places to set one thing in the desktop version.

**Simcenter STAR-CCM+ 2506/2510.** The current manual needs a Siemens
login; from older manual text and a Siemens reseller (Volupe): Explorer
tree, Properties under it, scenes and plots as tabs, Output window at
the bottom right. A residual plot that cannot be deleted, monitors from
reports, and the reseller's warning that residuals alone do not prove
convergence. G2 reviewers call it "quite messy" (quoted in search
results; G2 refused a direct fetch).

**SimScale** (browser). Tree on the left with status per node, settings
saved as you move on, a central view with an orientation cube and a
scale bar, job status with run time. Legend: click the minimum or
maximum to type a limit, limits kept across time steps and sessions,
"scale to full range", a units menu, 20 divisions by default. Inspect
point, statistics, and side-by-side comparison of two runs with cameras
synced.

**HELYX 4.6 and CastNet** (OpenFOAM GUIs). Little public documentation
of the window. CastNet assigns conditions to CAD faces, has templates
for OpenFOAM and CalculiX, a separate RunGui for jobs, and hands results
to ParaView: the closest analogue to GridForge we found. **simFlow**:
27 panels in strict workflow order with no status marks; post-processing
handed to ParaView.

**Range FEA** (open source, GPL-3.0, Qt 6). Model tree with visibility
boxes and counts; Problem, conditions and Material as tabs on the right;
a set-up check with errors and warnings before solving; the solver as a
background process, results loaded when it ends; a Results panel with
Min/Max in units, Fine adjust, Reset to data, a colour map, a histogram,
and a deformation scale. GPL-3.0: ideas only, no code into GridForge.

## 3. Our window against this (captured 2026-12-12)

The two-solver plate study, opened in GridForge on a private display:

- The view has about a third of the window; the full-width bottom panel
  is mostly empty (the Job tab is blank after a run; Measured against
  Predicted holds one line of text).
- Selecting a support seemed not to light up its faces; checked later
  (2026-12-13), it does, through its form: the face in that capture was
  on the plate's hidden side.
- Both meshes in the tree read "Mesh, 32934 tetrahedra, 7064 nodes";
  the quadratic one has 49929 nodes. A defect.
- The tree says "face 3", "solid 1" where a count or a colour would help,
  and has no status marks.
- Result controls (Step, Colour by, Deform, increments) are always in the
  toolbar, also while setting up.
- The help line under a support's properties is cut off.
- The legend has no unit and odd tick values (9.639, 87.90, 166.2); the
  part is flat-coloured and, seen from straight above, looks flat.

## 4. Sources

COMSOL: doc.comsol.com/6.4/doc/com.comsol.help.comsol/comsol_ref_environment.18.02.html,
IntroductionToCOMSOLMultiphysics.pdf, comsol_ref_results.37.120.html,
comsol_ref_results.37.021.html, comsol_ref_results.37.152.html.
SOLIDWORKS: help.solidworks.com/2025/English/SolidWorks/cworks/
c_Simulation_Study_Tree_Interface.htm, c_simulation_advisor.htm,
IDH_HELP_PLOT_CHARTOPT.htm, HIDD_HELP_PM_PROBE.htm; GoEngineer blog on
legend options.
Fusion: help.autodesk.com/cloudhelp/ENU/Fusion-Simulate/files/
SIM-SETUP-TAB.htm, SIM-STATIC-STRESS-RESULTS-CONCEPT.htm,
SIM-LEGEND-MINMAX-TASK.htm, SIM-VIZ-DEFORMATION-SCALE.htm.
Inspire: help.altair.com/inspire/en_us/topics/shared/unity_basics/
workspace_inspire_r.htm, topics/inspire/structure/
analysis_explorer_options_r.htm, analysis_inspire_run_t.htm.
Femap: blogs.sw.siemens.com/simcenter/whats-new-in-simcenter-femap-2512/.
Simcenter 3D: help.mayahtt.com/kb/topics/introducing_cae_analysis_sst.html.
Discovery: ansys.synopsys.com/blog/whats-new-ansys-discovery-2025-r2;
develop3d.com/reviews/review-ansys-discovery-2021/.
Onshape: cad.onshape.com/help/Content/Assembly/simulation.htm.
Fluent: ansyshelp.ansys.com/public/views/secured/corp/v252/en/flu_ug/
flu_ug_sec_gui_components.html; .../v242/en/flu_ug/flu_ug_sec_web_gui.html.
STAR-CCM+: volupe.com/blog-volupe/residuals-in-simcenter-star-ccm/.
SimScale: simscale.com/docs/platform/; simscale.com/docs/post-processing/
new-integrated-post-processor/; simscale.com/knowledge-base/
how-to-check-convergence-of-a-cfd-simulation/.
simFlow: help.sim-flow.com/documentation/panels. CastNet:
dhcae-tools.com/CastNet.html. HELYX: engys.com/products/helyx.
Range FEA: github.com/Range-Software/range-fea (src/fea/help/general/en/).
