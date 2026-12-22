# The flow quick look: one slice and arrows (ROADMAP, Release 1.0, item 6)

Started 2026-12-22, after David's "focus on building software". The
ROADMAP's words: "Arrows and one slice through the fluid, the legend and
caption saying what they show. Everything deeper goes to ParaView as
files."

## How others do it (field check, 2026-12-22)

Every tool looked at shows a flow's inside the same way: a plane cut
through the fluid, colored by a field (speed by default), and the velocity
as arrows on that plane.

- **SimScale**: a Cutting plane from the Filters ribbon, colored by
  Velocity Magnitude, with a Vectors option: their color (a solid color
  "so they are more easily distinguished"), scale factor and grid
  spacing; vectors 3D by default, "Project vectors onto plane" for 2D;
  clamping of the longest and shortest.
  (simscale.com/knowledge-base/how-to-add-vectors,
  simscale.com/docs/tutorials/post-processing-fluid-flow-simulations)
- **Autodesk CFD**: a cutting surface showing velocity, vectors on it.
  (help.autodesk.com, SimCFD, "Create a Cutting Surface showing velocity",
  "Velocity Results: Vectors")
- **ParaView** (where CfdOF sends its results): Slice, then Glyph with
  arrows oriented and scaled by the velocity (docs.paraview.org,
  Tutorials, "Targeted: Computational Fluid Dynamics"); Slice starts
  through the data's center.
- **DesignBuilder CFD**: velocity vectors as arrows whose length is the
  speed, on a slice. (designbuilder.co.uk, Displaying Results)
- **FreeCAD**: CfdOF post-processes in ParaView; FreeCAD's FEM workbench
  has its own Glyph filter on a result pipeline (wiki.freecad.org,
  FEM_PostFilterGlyph).

## What GridForge does (the common ground)

1. **One slice**, offered when the results have a velocity: through the
   middle of the fluid, across x, y or z (x first, as ParaView's), moved
   along its axis by a slider. Colored by the field chosen in Color by,
   with the same legend; the caption says where it is ("slice across x
   at x = 3.2 mm").
2. **The part's surface faint** while the slice shows, so the inside is
   seen (the slice inside a pipe is otherwise hidden by its wall); its
   outline drawn.
3. **Arrows on the slice**, on an even grid over it (SimScale's grid
   spacing; a mesh's own nodes would bunch where the mesh is fine), each
   as long as its speed, the longest one grid step; one solid color so
   they read over the colors. The caption says the scale ("arrows:
   velocity, the longest 0.012 m/s").
4. Not now (each waits for a case that needs it): arrows projected onto
   the plane, clamping, several slices, streamlines. ParaView has them
   all, and the results open there with one button.

## Status

| # | Step | Status |
|---|------|--------|
| 1 | Slice, colored, its legend and caption | Done 2026-12-22 |
| 2 | Faint surface and outline while sliced | Done 2026-12-22 |
| 3 | Arrows on the slice | Done 2026-12-22 |

Built as: Slice (ParaView's pqSlice icon) and Arrows (pqGlyph) in the
Results row, with the axis ("across x", y, z) and a slider for where
along it; offered only when the results hold a velocity. The slice and
the arrows are made on the worker with the time point
(gui/ResultsFile: vtkCutter, then a grid probed with vtkProbeFilter and
drawn by vtkGlyph3D), drawn by gui/ResultsView. Tested on a flow known
by hand, velocity (0, 0, y) (tests/shear_flow.h): test_results_file,
test_results_view and the walkthrough's flow case. Looked at on the
pipe's own results (examples/pipe-flow, OpenFOAM 14): across x, the fast
core and the still walls of Hagen-Poiseuille's profile, the longest arrow
19.99 mm/s; its "x = 4.686e-11 mm" (the middle of a pipe on its axis) now
said as 0.
