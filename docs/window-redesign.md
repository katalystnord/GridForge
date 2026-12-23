# The window's redesign (started 2026-12-12)

David, 2026-12-12: "I think we need to do some serious surgery to our
UI", after comparing GridForge with Range FEA and the commercial
programs ([survey](survey/gui-commercial.md)). The skeleton stays
(ParaView's: tree left, properties under it, view in the centre,
messages at the bottom), as nearly every good program has it; what
changes is inside it. David reviews the result when it is done; the
ember highlight may be softened (his note).

Each step is one commit: a failing walkthrough or unit test first, then
the change, the full suite, the sanitizer, then push and CI. Status is
kept here so the work can be picked up where it stopped.

| # | Step | Status |
|---|------|--------|
| 1 | The view gets most of the window: the left docks run the full height, the bottom docks sit under the view only and start low | Done: the view from 34 % of the window to 46 % |
| 2 | A softer selection: a light ember tint with dark text in the tree and lists; full ember kept for the banner and the tab underline | Done: the tree, lists and chosen buttons in the tint (249, 220, 205), the chosen buttons with an ember border |
| 3 | The legend: a short title, the unit on its own line, round ticks, and a line saying what is shown (averaged at nodes, the range) | Done: gui/Legend; the true extremes at the ends, round values between, and how the values were made from results.json's provenance |
| 4 | The deformed shape over the undeformed outline, the scale written in the view || Done: the outline drawn once the shape has moved a two-hundredth of the model's size; the scale in the caption (step 5). To do: refit the camera so an exaggerated shape does not run under the legend |
| 5 | The view says what it shows: run, solver, step, increment, deformation, in a corner (tenet 9) || Done: top left, e.g. "solve-ccx, run 1, solved by CalculiX Version 2.23" over the increment and scale |
| 6 | Result controls only on the Results tab | Done, with step 1: the step chooser and result controls moved into the row over the view. Since 2026-12-23 the step chooser only on the Model tab, whose supports and loads it picks |
| 7 | The tree as a checklist: a mark on each set-up item, done, missing or a problem || Done for the set-up: Geometry, Materials, Supports and Steps marked done (green) or missing (amber, why in the tooltip) by a badge on the icon; a Supports row says when nothing holds the part. Mesh, jobs and runs keep their words for now |
| 8 | The two meshes told apart in the tree (the quadratic one showed the linear one's counts) || Done: with more than one, each row named by its step ("Mesh: mesh-quadratic"); only the made mesh's row gets its counts |
| 9 | Selecting a support, load or group lights its faces in the view || Mostly there already: supports and loads lit their faces through their form (the unlit face seen was on the plate's hidden side). Now one rule for every item, core::facesOf, which also lights a contact's two sides |
| 10 | Results drawn lit and shaded, the mesh faint over them || Done: the elements' own edges (through their corners) faint over the colours |
| 11 | Help lines under properties wrap rather than being cut off || Not a defect: the line was at the bottom edge of the scrolled Properties dock; with the taller docks (step 1) it shows whole |

For David to decide (he asked on 2026-12-12 to revisit the icons and how
tools are presented, looking at Range FEA and the Windows CalculiX GUIs;
the icons were settled as ParaView's on 2026-11-17, so nothing changes
here without his word):

- **Our own icon set, drawn the way Range draws its.** Range generates
  every icon from one script (src/fea/pixmaps/generate_icons.js): a
  24-pixel grid, 1.5 stroke, round ends, light tinted fills, a colour per
  meaning (geometry, set-up, results, create, remove, warning), small
  corner badges for variants, light and dark sets written together. Its
  files are GPL-3.0, so the method, not the files. Generic glyphs could
  come from Tabler (MIT, the same 24-grid line style, the widest CAD
  coverage of the open sets: axes, cube, ruler, crosshair); the FEA ones
  (mesh, support, load, legend, probe, clip) drawn by us. KDE Breeze
  (LGPL-3.0-or-later) is the other fit; Remix's new licence is not.
- **The view's own tool row**, under or over it as Range has (axis
  views, screenshot, clipping, highlight selection), so the top
  toolbars carry the workflow only.
- **Split buttons** (one button, a small arrow for its family): the axis
  views, Stop and Kill, Create and Edit for result objects.
- **PrePoMax's results strip** (Windows CalculiX users know it): the
  increment buttons beside the deformation scale and colour-by. Ours are
  now apart (increments in the top row, the rest over the view).

Later, not tonight: a check before solving with its problems listed
(Fusion, Range), probes and a read-out under the mouse, a result
settings panel with the colour range typed (Range, SimScale), a dark
theme for the whole window.
