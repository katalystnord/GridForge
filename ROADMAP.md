# Roadmap (DRAFT, 2026-11-14, for David's review)

From the survey ([docs/survey/](docs/survey/README.md)). Sizes are
relative (S, M, L), not dates. Each phase ends with its exit criteria met
and verified by driving the real thing.

The order puts first what is useful on its own: the CalculiX results
hand-off serves everyone who runs ccx today (from FreeCAD, PrePoMax or by
hand) before there is any window.

**Code review, 2026-11-28:** the whole program reviewed; its findings,
ranked and ticked as they are fixed, in
[docs/review/2026-11-28.md](docs/review/2026-11-28.md). The wrong-answer
findings come before new work.

## Phase 0: Foundations (S) - started 2026-11-14

- Repository, CMake skeleton (`gf_core` headless, `gf_gui`, `GridForge`,
  `gf-study`), test regime, hook, CI. Done in the skeleton commit.
- CLAUDE.md with tenets (settled by David, 2026-11-17).
- Written specs, reviewed by David before code: toolkits (v1, drafted
  2026-11-14, approved 2026-12-24), the study file (v1) and
  the results hand-off (v1: what a VTKHDF/.pvd from us holds; approved 2026-12-25,
  docs/specs/results-v1.md).
- The name: GridForge (David, 2026-11-15); trademark check done
  2026-11-16, clear in the EU, Sweden and WIPO.
- Exit: CI green; tenets settled; specs approved.

Toolkits (David, 2026-11-14): CalculiX and OpenFOAM® are selectable
toolkits behind one door (`docs/specs/toolkits-v1.md`), and Python
follows through the same door. The manifests and the offer
logic are in Phase 0; each phase below adds to the door what it needs.

## Phase 1: CalculiX results to ParaView (M)

- `.frd` reader, ASCII and binary, own C++ (cgx manual chapter 11 as the
  specification; FreeCAD's LGPL reader as a reference). Done 2026-11-16:
  long ASCII and ccx's binary, several increments; he8, he20, te4, te10,
  pe6 and pe15, and tr3, tr6, qu4, qu8, be2, be3 (shells and beams with
  OUTPUT=2D, plane elements always) mapped to ParaView cells, each proven
  by a fixture. Without OUTPUT=2D ccx writes shells and beams as expanded
  solids on nodes of its own, so the deck's node sets are lost (said).
- Writer: VTKHDF time series with named sets as blocks; `.vtu` + `.pvd`
  fallback. Derived von Mises and principal stresses, said as derived.
  Done 2026-11-16: one `.vtkhdf` (every time point; Model, NodeSets,
  ElementSets), the `.vtu` + `.pvd` fallback, the provenance in every file.
  The named sets come from the deck (`InpSets`: the `.frd` has none).
- `gf-study convert job.frd` on the command line. Done 2026-11-16
  (`--deck`, `--pvd`).
- Fixtures: `.frd` files written by a released ccx from small committed
  `.inp` decks, each with an independently known answer (a bar in
  tension, a cantilever); one binary, one with several increments.
  Done 2026-11-16: bar-tension, bar-sets, bar-increments, bar-binary,
  cantilever-te10, cube-* (4), shell-* (5), plane-cps4, beam-* (2).
- Exit: ParaView 6.x opens our output with every variable and set; the
  same numbers as cgx shows for the fixtures.
  Status 2026-11-16: ParaView 6.2.0 opens the `.vtkhdf` with every time
  point, variable and set. Open: ParaView 6.2 (VTK 9.7.1) drops field
  data on the blocks of a VTKHDF collection, so the provenance is in the
  file but not shown there (it is in the `.vtu` fallback). The numbers match cgx 2.21's at every node of the sixteen result
  fixtures, raw and derived (test the_numbers_match_what_cgx_shows; cgx's
  values committed beside each fixture). Not filing the VTK issue and not
  offering the reader upstream, for now (David, 2026-11-17).

## Phase 2: Study model, deck writer, running ccx (M)

- The study file (spec from Phase 0); `.inp` writer: nodes, elements,
  sets, surfaces, materials (`.FCMat` elastic part, TenSense's `*PLASTIC`
  by `*INCLUDE`), sections, steps, supports, loads; raw-keyword
  passthrough per step.
  Started 2026-11-17: nodes, elements (C3D4, C3D10) and sets, from
  GridForge's own mesh (`calculix/InpWriter`); the set-up read from
  study.json (`core/Setup`) and the job's deck written from it
  (`calculix/DeckWriter`, `gf-study deck`): materials with values given
  in the study, sections, fixed, displacement and symmetry supports,
  static steps with displacement loads, NLGEOM automatic with a plastic
  material, raw lines. Solved by ccx 2.23 to the hand answer (fixture
  box-setup). FreeCAD material cards (.FCMat, both elastic models, units
  converted, each value's source in the deck). Forces, pressure
  and gravity, each solved by ccx to its hand answer (fixtures
  box-pressure, box-force, box-gravity). Replacing steps (2026-11-27):
  ccx's OP=NEW on every card, the start's supports written again
  (fixture box-replace).
- Started 2026-11-17: the job folder (`core/Job`), `gf-calculix` (the
  CalculiX toolkit's adapter: deck, ccx as its own process, progress as
  JSON lines from .sta and .cvg, results to VTKHDF with results.json) and
  `gf-study solve`. **The phase's exit reached by hand:** the plastic
  dogbone from a study file to ParaView with no hand edits
  (examples/dogbone-plastic, ccx 2.23). Fields stored in single
  precision (199 MB to 133 MB on the dogbone); sets keep their fields
  (David, 2026-11-17). Cancel: Ctrl+C in gf-study, SIGTERM to the
  toolkit, ccx stopped (in FreeCAD's Flatpak too), its files kept.
- The job folder and the progress protocol (toolkits spec, sections 4
  and 5); `gf-calculix`, the CalculiX toolkit's adapter, as their first
  user. ccx as a watched child process: log, `.sta`/`.cvg` increments,
  cancel. Done 2026-11-17 (the bullet above); the `.sta` and `.cvg`
  parsers (`JobProgress`, 2026-11-16) with cutbacks and a line ccx is
  still writing (fixture cantilever-cutbacks).
- Meshing, first in Phase 2 (David, 2026-11-17): GridForge's own mesh
  core, `gf_mesh`, around a linked Netgen built from our fork
  (github.com/katalystnord/netgen: master tracks NGSolve, gridforge-dev
  carries ours); Gmsh and the other meshers as toolkits. The study:
  [docs/survey/meshing.md](docs/survey/meshing.md).
  Started 2026-11-17: STEP in, linear or quadratic tetrahedra out, the
  same mesh every run, each solid and face as a set, to ParaView
  (`gf-study mesh part.step --size H [--order 2]`). Touching solids
  joined (one contact face, shared nodes), overlapping ones refused by
  name. The quality report (any VTK grid, Gmsh's too): inverted and
  folded elements, mean ratio, dihedral angles, the worst elements by
  id; a verdict on the terminal, `<mesh>.quality.json` for agents, and
  each cell's mean ratio for ParaView. Hexahedra measured too since
  2026-12-11 (version 1.2): the scaled Jacobian at their corners and
  their edge ratio, held to hand answers (a cube 1 and 1, a box sheared
  45 degrees sin 45, a 1 x 1 x 4 box an edge ratio of 4). The study's benchmark kept as a test
  (the five models, against OpenCASCADE and a committed baseline).
  The mesh part of the CalculiX deck (`gf-study mesh --inp`: nodes,
  C3D4 and C3D10, the sets), solved by ccx 2.23 to the hand answer at
  every node (fixture box-gfmesh). Then, for OpenFOAM, in the study's
  order: the polyhedral dual, wall layers with coverage, an octree hex
  core.
  The polyhedral dual (2026-11-28, mesh/Dual): a cell for each node of
  linear tetrahedra (gf_mesh's or Gmsh's), a face for each edge, a patch
  for each geometry face, its edges and corners kept by GridForge's own
  face numbers, not an angle; checked as a finite-volume solver checks a
  mesh (closed cells, positive volumes, face order, non-orthogonality).
  Since 2026-12-11, every check OpenFOAM's checkMesh makes by default,
  by its own definitions and limits (read in OpenFOAM-dev's
  src/meshCheck): a closed boundary, faces of some area, face pyramids
  not inside out, skewness at most 4, aspect ratio at most 1000, and
  faces over 70 degrees counted as it warns of them; face centres
  weighted as its face::areaAndCentre weights them. The box with a hole
  at 3: skewness 1.36, aspect ratio 5.9; the dogbone: 1.21 and 6.6.
  Checked against checkMesh itself since 2026-12-11 (OpenFOAM 14, the
  Foundation's package for Ubuntu 26.04): the box's four kinds of case
  (tetrahedra, the dual, wall layers, a core of cubes) and the plate with
  a hole's say "Mesh OK." with the same non-orthogonality, skewness and
  aspect ratio as GridForge's, a test for each where OpenFOAM is
  installed. Found by it: checkMesh's average non-orthogonality is the
  angle of the faces' mean cosine, not the mean of their angles
  (16.1 against 14.4 on the plate); GridForge's now is too.
  The box's 229 tetrahedra give 96 cells filling its 6000 mm3 exactly,
  each patch tiling its face; on the box with a hole, each flat patch
  equals its triangles to 15 digits. Written as an OpenFOAM case's mesh
  (openfoam/PolyMeshWriter, `gf-study mesh --dual`; in metres since
  2026-12-11, as the user guide's 4.1.1.1 says OpenFOAM reads points,
  where it had been the mesh's millimetres), read back by VTK's
  own OpenFOAM reader with the same cells and volume, and opened in
  ParaView 6.1. The dogbone: 24184 tetrahedra, 5849 cells, non-
  orthogonality 46.4 degrees at most, 11.4 on average (then the mean of
  the angles). Found: ParaView's
  Cell Size filter gives these star-shaped cells more volume than their
  faces enclose (9405 against 8702 mm3; VTK says it splits such cells
  approximately); the faces' own volume is what a solver uses. Not yet:
  quality control beyond
  polyDualMesh's (merging small faces, flattening warped ones).
  Wall layers (2026-11-28, mesh/Layers): prisms on chosen walls of linear
  tetrahedra. Each wall node moves in by the layers' thickness from every
  wall it is on, sliding along faces without layers (an inlet) so the
  layers end flat in them; the nodes inside follow by a harmonic spread.
  Where the wall opposite is near, each side takes four tenths of the
  room; where a tetrahedron behind would turn over, the thickness is cut
  until none does; layers are thinned, never dropped, and the report
  says per face how far it got and why not further. By hand: the box's
  four long sides (prisms 1687.504 mm3, each first-layer node 0.5 mm from
  each wall), a block with a slanted end (the layers end in its plane),
  a 1.5 mm plate (0.6 of 0.8 asked each side, said). On the meshing
  study's duct with its settings (5 layers from 0.1 mm, growth 1.2, core
  1.6 mm): 98.7 % of the walls' area at the full thickness, thinned only
  where the rod meets the pipe (snappyHexMesh: 82 % of the thickness;
  Gmsh failed there); 112584 cells, sound, non-orthogonality 63.5 at most.
  The mesh's own cells written as a case too (`gf-study mesh --layers
  FACES --first-layer T --case`). In a study and the window since
  2026-12-11: a mesh step's `layers` (study spec 2.1), set in Properties,
  said face by face in Messages and the run's mesh.log; the layered box
  solved by ccx 2.23 to the hand answer (C3D4 and C3D6 together, 210.000
  MPa at every node). Their own quality since 2026-12-11 (mesh/Quality):
  each wedge's lean from its base's normal and its flatness, the growth
  made from layer to layer, and the step in thickness between
  neighbouring wall nodes (the box: growth 1.2 exactly, no step, 45
  degrees of lean where two walls meet; the thin plate's thinned layers:
  a step of 1.56). In a study with the polyhedral dual (2026-12-11): a
  mesh step's `"finiteVolume": "dual"` (or `"cells"`) writes the case in
  its run folder, every file of it in the run's record.
  A core of cubes (2026-11-28, Recipe::hexCore, `gf-study mesh --hex-core
  H --case`): the cubes of a grid inside each solid, a cube clear of its
  surface (and of the faces between solids: each solid's shell is filled
  against its own core, two joined boxes 27 cubes each, 2026-12-11); Netgen fills the shell between them and the surface, given the
  core's squares as two triangles each, so the shell meets every cube
  face to face (a cube with a split face is a polyhedron to a
  finite-volume solver; to CalculiX it is no element, and the deck writer
  is not given such a mesh). By hand: the box at 2.5 mm, the 120 cubes
  not touching its surface, the whole filling 6000 mm3, each face its
  patch. The dogbone at 1 mm: 3600 cubes of 36260 cells, its volume the
  tetrahedra's alone, non-orthogonality 60 at most (half a cube clear
  gave 82; the tetrahedra alone 48). The core's outside kept a manifold
  (no two cubes meeting at an edge or a corner only), and Netgen's way of
  turning triangles read from the whole surface's signed volume: a probe
  past one triangle misread the ball and the benchmark's pipe, and the
  shell was then not filled. With wall layers (`--hex-core H --layers
  ...`): the cubes held still, a cube and the layers' thickness clear; the
  duct with the benchmark's layers: 98.7 % of its walls at the full
  thickness, 5975 cubes, sound. Found: on curved parts the shell around
  the core's staircase was poorer than tetrahedra alone (the duct's
  core: non-orthogonality 79 at most against 55; 80 with layers), and
  varied from size to size, up to 405 faces over 70 degrees. Two Netgen
  bugs under it, fixed in our fork (2026-12-09, docs/survey/netgen-review.md
  item 15): after a recovery the volume optimisation skipped every
  element away from the cavity, and the advancing front set new points
  down nearly on the front. Measured again: the core at 1.6, 75.6 at
  most (2 faces over 70); with layers 72.9 (1); at 2, 67.1 and 68.9
  (none). What remains is the staircase's: the shell's faces average 24.5
  degrees from square against the tetrahedra's 15.5 alone. The shell is as
  good as tetrahedra alone when the cubes are twice the size asked (the
  duct at 1: 15.6 on average, 65.2 at most; cubes of 1: 21.1 and 73.5).
  An octree tried and set aside (2026-12-09, local branch
  octree-core-experiment): cubes doubling inward, a gap of tetrahedra
  between sizes. Sound, but more cells, not fewer (the ball at 0.5:
  75975 against 42646 in one level), because the shell holds 90 to 95 %
  of the cells (the ball's 40373 of 42646, the dogbone's 32368 of 35968):
  a shell about 3 elements thick holds some 25 A / h^2 tetrahedra, the
  cubes V / (2h)^3, and for a block of side L the cubes outnumber the
  shell only past L = 1200 h. Polyhedral transitions instead of gaps
  could save at most the cubes' share. Fewer cells and a better shell
  both lie in the shell itself: cubes carried to the surface and fitted
  to it (as cfMesh does), or prisms there; to be decided. Not yet: more
  than one solid.
  A mesh sized by a solve's error (2026-12-10, mesh/ResultsSizes,
  `gf-study mesh|deck|solve --size-from RESULTS --target-error PERCENT`;
  the step output `stress error`, ccx's ERR). What ccx estimates, read in
  its source (2.23, errorestimator.f): the spread of the worst principal
  stress over one element's integration points, relative to it, times 30
  for C3D10. So it falls as h whatever the order; it is 0 for linear
  tetrahedra (one point each; refused, saying to solve at order 2); and,
  relative, it stays near 30 % wherever the stress passes through nought.
  On the box with a hole pulled (quadratic, h 3), sizing by ccx's number
  as it is asked 211382 elements in one pass, 34 times the first mesh,
  mostly at the hole's crown. So it is weighed by the node's von Mises
  stress over the part's largest (the error relative to the part's
  highest stress; derived, and said): three passes of 29346, 56450 and
  93106 elements, the peak von Mises 296.8, 299.0, 297.8 (the first mesh
  286.5): settled after one pass, while the estimate's largest still fell
  only from 12.8 to 10.9 %. One pass a step; the loop is
  `gf-study refine` (2026-12-11, core/Refine): passes added to the study
  as steps until no node is over, the peak settles, or the most passes
  are made. A plate with a hole (examples/plate-hole-refine): 307.8,
  322.2, 323.8 MPa against Heywood's 323, in 31 s. Making it took a
  bound on the size field: outside the mesh, each node's size held only
  as far as that node's own size; before, the nearest node's size filled
  Netgen's whole size tree around the part, asked 7 million times and
  no mesh in ten minutes. In the window too (2026-12-11): Run, Refine by
  Error, the target asked, the passes' lines in the Job dock, the study
  read again after. In a study (2026-12-10): a mesh step's input
  `"sizeFrom": "<solve>.results"`, run by `gf-study run` and by the
  window after its first solve, through the run records of study spec
  2.2 (core/StudyRun: every step in steps/<id>/runs/<n> with its
  fingerprint; only steps out of date run). Since 2026-12-10 steps on
  separate branches run at the same time (`--jobs`), every run keeps its
  log, a solve's results repeat byte for byte (HDF5's object times
  cleared) so CalculiX is declared repeatable and `--again` holds a
  repeatable step to its last run's bytes, and `derive` steps run
  through the toolkit door, by a study's own toolkits too.
  The dual with wall layers (2026-11-28, mesh/Dual's dualWithLayers,
  `gf-study mesh --layers ... --dual`): polyhedra inside, and the layers
  node-centred too: under each wall node a column of polygonal prisms,
  its cross-section the node's own, meeting the node's polyhedron above in
  one face. (Triangle prisms under the polyhedra, tried first, met them
  askew: the duct's worst face 91.5 degrees from square, not sound.) The
  box: 96 polyhedra and 168 column cells, 6000 mm3 exactly, read back by
  VTK's reader, non-orthogonality 41.8 at most. The duct with the
  benchmark's layers: 41785 cells (the tetrahedra and prisms were
  112584), sound, non-orthogonality 61.6 at most and 6.8 on average.
  Cells are now also checked closed by their edges (each used twice, once
  each way), which found a middle missing from the prisms' sides that
  the area check could not see.
  Started 2026-11-17: the `.msh` 4.1 reader (ASCII and binary, every
  element type a ccx deck takes) and its hand-off to ParaView with the
  physical groups as sets (`gf-study convert mesh.msh`), against boxes
  meshed by Gmsh 4.14.0 (fixtures/gmsh). Its meshes into a CalculiX deck
  (2026-11-28, `gf-study convert mesh.msh --inp`): hexahedra, wedges and
  tetrahedra of both orders, put from VTK's node order into ccx's, the
  physical groups as sets, each kind solved by ccx 2.23 to the box's hand
  answer (fixtures box-gmsh-*). Gmsh run as a mesher (2026-11-28): the
  Gmsh toolkit (toolkits/gmsh, adapter gf-gmsh), a mesh stage behind the
  toolkit door. GridForge hands it the geometry as gf_mesh would mesh it
  (part.brep) with every face, edge and solid measured in gf_mesh's
  numbering (geometry.json); Gmsh measures the same shape, each of its
  entities is found among GridForge's by those measures (alike ones by the
  solids or faces they bound), and the mesh comes back named as gf_mesh's,
  so a study's groups hold whoever meshes. Tetrahedra of any solid,
  hexahedra of blocks; one thread, the same mesh every time. A study's
  mesh step by Gmsh (Mesher and Elements in its Properties;
  `gf-study ... --mesher gmsh [--elements hexahedra]`). Solved by ccx
  2.23 to the box's hand answers: tension on Gmsh's tetrahedra, pressure
  and force on its 20-node hexahedra (fixtures box-gmsh-tet-tension,
  box-gmsh-hex-pressure, box-gmsh-hex-force); loads and contact surfaces
  on hexahedra and wedges' faces (ccx's own face tables), an 8-node
  face's force shares from its shape functions (-1/12 at a corner). The
  quality report checks hexahedra and wedges for turning inside out or
  folding. Wedges' faces solved by ccx since 2026-12-11 (wall layers:
  the box-layers study pulled on its end, whose edge rows are wedges'
  faces, 210.000 MPa at every node in ccx 2.23). Gmsh is given every size
  the study asks: faces, a group of solids and regions of space
  (2026-12-11). Not yet: Gmsh's own refinement options beyond these, a
  mesh file brought in with its own groups.
- Exit: a plastic dogbone from a study file to ParaView with no hand edits,
  checked against a known answer.
  Reached 2026-11-17: the dogbone (examples/dogbone-plastic) from a
  study file to ParaView with no hand edits; the known answer on the
  plastic box (fixture box-plastic): uniaxial everywhere, the stretch
  applied, TenSense's curve honoured at every node, and within 0.2 % of
  Simo's model by hand (0.11 % of it not yet explained, its README).

## Phase 3: The window, release 0.1 (L)

Layout: proposal A of docs/survey/gui-layouts.md, ParaView's layout with
one study tree (David, 2026-11-17), with ParaView's icons
(docs/survey/kitware-icons.md, section 6).

Started 2026-11-17: the window's frame. A study folder (study.json)
opened from File or the command line; the Study tree (core::studyOutline)
with FreeCAD's FEM icons and ParaView's; Properties (read-only for now)
and Information; Messages, Job, Steps and Deck docks; ParaView's camera
toolbar; units in the status bar; the mesh made on another thread and
shown as ParaView's "Surface With Edges", its quality in the tree. A
walkthrough test on a private X server. Running a solve from the window:
Run (F5) and Stop, the Job dock filled as the toolkit reports, progress
in the status bar, each run in its own folder (steps/<id>/runs/<n>), the
tree saying solved, cancelled or failed; gf-study solve and the window
share one runner (core::JobRunner). Results in the window: after a run,
or on opening a study with runs, the latest run in the Results tab,
coloured by plastic strain or von Mises stress (vectors as magnitudes)
with ParaView's Cool to Warm and a legend; the increment buttons step
through it; Open in ParaView hands the file over (paraview on PATH, else
its Flatpak). The identity layer (David, 2026-11-17): the next step
said (in a banner first, in the status bar since 2026-12-25), ember
selections, a graphite view. Editing in
Properties (core/StudyEdit): the mesh's size and order, loads and
displacement supports, material values given in the study; Apply (lit in
ember) writes study.json after the same checks as reading it, Reset
undoes; the mesh is kept unless its recipe or geometry changed (a
group changed only makes its sets again). Picking faces (2026-11-17): a
click on the mesh picks a geometry face (gf_mesh's outer surface knows
each triangle's face), Ctrl+click adds or takes out, the picked faces lit
in ember; named in Properties, Make group writes them to study.json. A
group selected in the tree lights its faces. The Deck dock (2026-11-17):
the deck the toolkit wrote, announced on the protocol as a file with the
role "deck" (toolkits spec, section 5), shown read-only, also for a failed
run and on reopening. The deformed shape (2026-11-17): the results drawn
with the displacements times a factor, true scale first, Auto rounding it
so the largest displacement is a tenth of the model; the factor said
beside the increment ("true scale", "deformed ×200"). The Steps dock
(2026-11-17): a row per support or load, a column per step, each value
set there or kept from an earlier step (said, in grey); a click selects
what set it, to edit in Properties. The face under the mouse is tinted
pale ember and named in the status bar (FreeCAD's preselection). A group
is renamed in Properties wherever the study uses it (supports, loads, the
material assignment), and deleted only when nothing uses it. Supports and
loads set up in the window (2026-11-18, from the precedents in
docs/survey/loads-and-supports.md): picked faces, then Fixed, Per
direction or Symmetry, or Move, Force or Pressure; a direction from the
model (a face's normal, X, Y or Z, a picked straight edge) or by
components, Flip for any; one size, its meaning said. The study keeps
where a direction came from (study spec 4.6). Each is drawn on the model
for the step chosen: cones per held direction, arrows in true
directions, coloured by kind, the selected one in ember.

- Model tree (geometry, mesh, materials, steps, results), the next
  step in the status bar, the generated deck shown.
- Geometry in: `.brep` + the group file from a FreeCAD macro we ship
  (`docs/specs/groups-v1.md`; built 2026-11-18: File, New Study from
  Geometry, and Study, Add Groups From FreeCAD);
  STEP with picking faces; per-face fingerprints: each group made in
  the window keeps its faces' kind, area and centre (study spec 4.2), and
  a face the geometry no longer has is said before a solve, with the
  choice to keep the faces as they are now.
- Run monitor that never blocks; quick look (deformed shape, contours);
  "Open in ParaView" by handing over the file.
- Exit: walkthrough test from a FreeCAD export to a ParaView file using
  only on-screen guidance (written 2026-11-18: the next step leads through
  groups, material, support and load to Run; the study the window made
  then solved by the real ccx 2.23, its reaction balancing the load); AppImage (built 2026-11-18, ccx 2.23 inside:
  `tools/appimage/`); .deb packages for Ubuntu 26.04 (gridforge and
  gridforge-calculix, built 2026-11-18: `tools/deb/`); release 0.1.

## Phase 4: Nonlinear breadth (M)

- Several steps, contact pairs, large deformation, increment control;
  geometry swap keeping assignments.
  Geometry swap (2026-11-27): Study, Replace Geometry (the old file kept);
  each group's faces checked on the new one by their signatures, and a
  face exactly one new face matches offered to follow to its new number
  (study spec 4.2), so the materials, supports and loads that name the
  group keep it. Not yet: faces that changed (a face cut by a new hole)
  are still picked again by hand.
  Started 2026-11-27: steps added from the window (Study, Add Step), each
  step's increments, whether it replaces what came before and its large
  displacements (automatic, off or on) set in Properties; replacing steps
  written to ccx (fixture box-replace); a step renamed, moved earlier or
  later, or deleted with its own loads and supports, from its Properties.
  The Study tree has its own menu (2026-12-27): what belongs to the item, Rename
  (F2, in place; materials, groups and steps) and Delete (the Delete key), a material
  taken off its solids too. A study or a part's geometry dropped on the window is opened.
  A material is saved to the user's cards for other studies (docs/material-window.md).
  Contact pairs (2026-11-27): ccx's face-to-face penalty contact between
  two groups of faces, with a stiffness and friction if any (study spec
  4.9); the mesher keeps touching solids apart for it (a face each, nodes
  of their own), by itself when the set-up has contact; added, edited and
  removed from the window (Study, Add Contact). Solved to the hand answer
  (fixture box-contact: two blocks and a contact spring in series), the
  contact pressure and gap in the results too (CPRESS, COPEN), coloured
  by in the window. Tied contact (fixture box-tied: the blocks pulled
  apart through it, +210 MPa as by hand), Tied in Add Contact and
  Properties. Mortar contact, hard without a stiffness (fixture
  box-mortar: -220.5 MPa, the blocks meeting exactly), Method in Add
  Contact. Not yet: node-to-surface contact, friction with mortar, a
  contact that changes in a later step.
  Heat across a contact (2026-12-25, after 1.0): a conductance on the pair,
  held to a rod in a sleeve by hand (docs/heat.md).

## Phase 5: Measured against predicted (M)

- A SurView strain field and TenSense's force curve, imported as files,
  beside the CalculiX prediction; difference fields out to ParaView.
- Started 2026-11-18: `gf-study compare` (core/TestCurve) reads
  TenSense's analysed curve (.vtp) and sets a solve's force on a group
  against a virtual extensometer's strain beside it, in words and a CSV.
  First case: CRM 661 from NPL's TENSTAND, predicted from TenSense's
  analysis within 1.2 % from yield to the maximum force
  (examples/crm661-tension; a calibration check, not yet a validation).
  A second TENSTAND test (file 01) predicted from file 06's analysis:
  within 0.69 %. In the window: Study, Compare with a Test, the curves
  plotted in their own dock, the comparison kept in the run's folder.
  The comparison kept in study.json as a step of its own, run again with
  every solve (2026-11-19). Next: a test of another shape predicted;
  SurView's strain fields: built 2026-12-28 (core/FieldCompare, study spec
  2.5), as SurView's docs/specs/field-export-v1.md, section 6, has it: the
  photograph laid on the part by named landmarks, the prediction taken at the
  measured points and its strain fitted as the camera's was. Tried on
  photographs made from a solve (docs/measured-fields.md). Still to do: two
  cameras (`specimen_mm`), and a test of a real part.

## Theme: materials that vary by direction and place (David, 2026-12-29)

For any material: what a user can define, and nothing GridForge expects.
Built 2026-12-29, in the window too: a stiffness by direction, from a card
or typed; how it is turned in a part; a density and directions place by
place from a file; stiffness by a table against density
([docs/materials-by-direction-and-place.md](docs/materials-by-direction-and-place.md)).
Possible next: a marked volume meshed; the inside of a part compared with a
solve's; a small cube's stiffness made a material card; flow through pores.
Work for one kind of material alone would be a toolkit, if it comes at all.

## Theme: thin films (David, 2027-01-01)

Plastic films with stress in all directions and unlike skins and cores; in
time, tape on a wet cardboard box. Notes, checks and what is still to come:
[docs/films.md](docs/films.md).

- [x] A film is known as one and meshed with 15-node prisms, by layers
- [x] Shrinkage: stress frozen into a layer, and curl
- [x] CAD surfaces with a thickness
- [x] Stress in all directions by layer, and what pulls and shears the layers apart
- [x] Wrinkles
- [x] The window: a film and its layers in the mesh's Properties
- [ ] The energy it takes to peel a layer off from its rim
- [ ] A film on a thick part

## Theme: foams and cellular materials (David, 2026-11-18)

Foams and how to model them, across material classes (polymers, metals,
ceramics, bone, foamed cellulose networks), as a line of work of its own,
resting on Phase 5: a foam model is only as good as the tests it is
fitted to. Steps seen so far:

- Compression of a foam block with ccx's `*HYPERFOAM` (in ccx 2.23,
  checked in its source), held to the block's own hand answer. Foams that
  crush for good (no "crushable foam" model in ccx) need another model
  or solver.
  Done 2026-11-27: a hyperfoam of 1 to 3 terms in the study (spec 4.3),
  written to the deck, carried through the job, shown and edited in
  Properties; the box crushed to a stretch of 0.7 matches the hand answer
  at every node (fixture box-foam). Found: ccx 2.23's N=1 has no
  stiffness and stops without a message; one term is written as N=2
  with a zero second term. Added from the window too: Study, Add
  Material, Model Hyperfoam. Fitted to a measured compression test
  2026-12-26, after 1.0 ([docs/foams.md](docs/foams.md)).
- Buckling, for compression of slender parts and struts.
  Started 2026-11-27: a buckling step (study spec 4.5, ccx's *BUCKLE):
  its factors and mode shapes, the column of fixture column-buckle to
  Euler's load (0.17 % at 5 mm), its second mode to Timoshenko's with
  shear (0.012 %), the shapes to 1 - cos. What ccx does with loads and
  supports around a buckling step checked first. In the window: Add Step
  of kind Buckling, its modes in Properties; the results named by mode
  and factor ("buckling mode 1, factor 10813.54"; results.json's "time
  point names"), the first mode shown first and drawn so it shows. A
  preload (ccx's PERTURBATION): the loads before a buckling step taken
  as its preload, the column's factors 5000 less after 5000 N (fixture
  column-preload; ccx's own 1.2e-4 to 3.1e-4 below that not explained
  yet).
- A foam's own structure from a 3D scan (micro-CT) to a mesh of a small
  cube of it, for what the walls and fibres do: meshing that geometry is
  GridForge's core. To plan with David first.

## Phase 6: OpenFOAM® back end (L)

- Case writers for both lines (Foundation v13/v14, OpenCFD v25xx/v26xx),
  meshing with snappyHexMesh or cfMesh as processes, results opened in
  ParaView through `case.foam`. Tested versions stated.
- Started 2026-12-12, with solids: OpenFOAM 14 (the Foundation's package
  for Ubuntu 26.04) installed here, its checkMesh passing GridForge's four
  kinds of case with the same measures. The OpenFOAM toolkit solves a
  structural.static set-up by finite volumes with OpenFOAM's solid solver
  (solidDisplacement) on the mesh's polyhedral dual (openfoam/SolidCase,
  FieldFile, DualResults; the adapter `gf-openfoam`; the package
  gridforge-openfoam). One static step, one
  linear elastic material, supports fixed, by symmetry or held along a
  flat face's normal, loads as a force, a pressure or a displacement;
  the rest refused by name. The solution comes back as node values on
  the mesh itself, with its sets, so it is shown and compared as a
  CalculiX one: each cell's value carried to its node by its least-
  squares gradient. The box in tension to the hand answer at every node
  (2.3e-6 mm, 0.014 MPa; fixture openfoam/box-tension, written by
  OpenFOAM 14); the plate with a hole beside CalculiX
  (examples/plate-hole-two-solvers): the same largest displacement to six
  digits, the peak at the hole 5.7 % over (341.0 against 322.7 MPa),
  closing as the cells get smaller (333.3 at half the size; the cells'
  own centres 312.3, then 317.6, from below). Same bytes when solved
  again. Reactions at the held nodes, as CalculiX gives them (each held
  face's stress times its area; on a symmetry face as OpenFOAM's
  symmetry condition takes it): the box's 126000 N to 5e-8, the plate's
  2500 N balanced on its symmetry face to 1e-5. Not yet: a peak as close
  as CalculiX's for the cells (another solver, such as solids4foam, or a
  better reconstruction), several materials, partial supports off the
  axes, fluids.
- The fluid around a part (2026-12-13), the first step towards flow:
  the mesher given a box (`gf-study mesh --around x0,y0,z0,x1,y1,z1`,
  the recipe's `around`) meshes the space inside it with the part's
  solids taken out, as one solid. Built face by face, not by a boolean
  cut, so each of the part's faces stays the very face it was and keeps
  its number; the box's sides follow in the order x0, x1, y0, y1, z0, z1.
  The box around the box fixture: 60000 - 6000 mm3 to 1e-12, every face
  where it was; the ball: the fluid within 0.5 % of 64000 - 4188.79, no
  node inside it; two parts apart both taken out. Refused by name: a box
  that does not hold the part with room on every side, a box inside out,
  touching solids (the face between them would have no fluid on either
  side). OpenFOAM 14's checkMesh passes the fluid with wall layers on
  the part, as the mesh's own cells. Found: the polyhedral dual failed
  there (face pyramids turned inside out), with wall layers and, round a
  part with sharp edges, without them too: a node's one cell wrapped the
  edge, its centre in the part. Since 2026-12-23 a node on an edge where
  the fluid turns over 210 degrees has a cell for each of its tetrahedra
  (OpenFOAM's polyDualMesh does so with -concaveMultiCells), and its
  column of layers one on each side. Round the box fixture OpenFOAM 14's
  checkMesh says "Mesh OK" with layers and without, and the flow solves:
  its drag 9.71e-6 then 9.61e-6 N at 2 and 1.3 mm without layers, 1.034e-5
  then 1.007e-5 with (not held to a published value). Layers that would
  end at such an edge are refused by name: they drew the face beyond it
  out into a fin round the part, which checkMesh passed.
  The fluid inside a part, 2026-12-23 (a mesh step's "inside", study spec
  2.1; gf-study mesh --inside, --openings): from a face the fluid touches,
  each opening closed by a flat cap, as SimScale's flow volume is picked;
  a leak is refused with the faces it may be at. A hollow pipe gives the
  very mesh and pressure drop of examples/pipe-flow, whose water is drawn.
  In the window the same day: a face the fluid touches picked first, then
  those around the openings, and Fluid inside; the part again from the
  mesh's Properties.
  A part that reaches its box, 2026-12-23 (a car on the road, half a model
  on a symmetry plane): cut out of it, its faces' numbers and records kept,
  a face left dry passed over by the layers and the forces. Half the
  sphere example, its box from y = 0: twice its drag is Cd 1.0933, as the
  whole sphere's, 0.15 % over Schiller and Naumann. A block on the ground
  with layers: OpenFOAM 14's checkMesh says "Mesh OK". A part that only
  just touches (a wheel on one line) is refused by name: Netgen never came
  to an end on a ball resting on one point.

- **maxSize is a size aimed for, not the largest edge (found 2026-12-27):** the study spec says
  "the largest element edge", and Netgen goes past it: a box's longest edges were 1.8 to 2.3
  times it, a long pipe's 1.7 to 3.4 times, and there 40 and 20 mm gave nearly the same mesh.
  To settle: the spec's words, or a mesh held to them.
- **Open fault (2026-12-27):** gf-openfoam died once of a damaged heap
  ("malloc(): unsorted double linked list corrupted") as it read the 120 times kept of
  examples/square-cylinder, on python-toolkits. Not seen again: 16 replays of
  the same files (one of them under AddressSanitizer), a replay with the log given back slowly and
  two full solves, all three under it too, were clean. Next time: its core (`ulimit -c
  unlimited` before the suite; Ubuntu keeps it in /var/lib/apport/coredump).
  A second one-off, 2026-12-28: OpenFOAM's own foamRun ended by a memory fault at
  iteration 510 of a healthy turbulent pipe (from still fluid); the same case run three
  times more converged each time in 734. A third the same night, in openCFS
  (examples/piezo-strip; passed when run again), and its core says more: SuperLU's list
  was whole in memory, 8033 where it read, while the processor's register held -1519378320
  from that very place, the other threads idle. That points at the computer
  (processor or memory), not at the three programs: test it before more is looked for
  in the code.

## Release 1.0: minimal and complete (David, 2026-12-13)

GridForge 1.0 is one trustworthy path from a geometry file to a result
that can be defended, for the two everyday jobs: the strength of a part
(CalculiX) and the flow through or around it (OpenFOAM®), on Linux and
Windows. macOS does not hold it up (David, 2026-12-24). Nothing beyond that until both paths are solid.

**The rule against ballooning.** Work goes in only if it completes one
of the two paths end to end, from geometry to a result checked against a
known answer. Work that only makes one step broader waits.

What 1.0 holds, and where each part stands:

1. Geometry in: STEP and FreeCAD's files, faces and solids named into
   groups. Done.
2. GridForge's own mesher, Netgen extended: tetrahedra for CalculiX,
   polyhedra and wall layers for OpenFOAM. The fluid region is the last
   piece flow needs (started 2026-12-13, Phase 6).
3. Structure with CalculiX: static strength, contact, plasticity, foams
   buckling, natural frequencies, and heat with the thermal stress it
   causes ([docs/heat.md](docs/heat.md)) are in.
4. Flow with OpenFOAM: steady flow of a liquid or slow gas, inside a
   pipe or around a body, set up as inlets, outlets and walls. A live
   plot of the residuals and of one quantity that matters (a pressure
   drop, a force), and the result saying whether the solve converged. On
   Linux and Windows.
5. A quick look: colours on the part and its deformed shape (done); for
   flow, arrows and one slice. Everything deeper goes to ParaView as
   files.
6. How far to trust it: solver and version, what was derived, and a mesh
   convergence check, for structure and, since 2026-12-23, for flow (the
   pressure drop and the force on each group of walls: `gf-study converge
   STUDY -o DIR`), from the window too (Run, Check Against the Mesh).
7. A study that runs again: the study folder and gf-study. Done.
8. Packages: Linux and Windows, with CalculiX inside.
9. Worked examples, each checked against a known answer: five, all
   structural, now. Flow needs two: pipe flow and flow around a body.

In priority order:

1. **The fluid region, finished (M).** In a study's mesh step and the
   window; the fluid inside a part (a pipe's water, its open ends capped
   as inlet and outlet), the common case for internal flow; the
   polyhedral dual with wall layers where the fluid turns round a
   part's edges (the mesh's own cells already pass checkMesh, so this
   does not block what follows).
2. **The flow set-up (M).** A study kind for steady incompressible flow:
   the fluid (density, viscosity), inlet (a velocity), outlet (a
   pressure), wall, symmetry; laminar first, one turbulence model
   (k-omega SST) after. In the study spec, the window's Properties and
   the tree's checklist ("no outlet", as it says "nothing holds the
   part"). Pressure said in its true units: OpenFOAM's incompressible
   solvers write it divided by the density.
3. **The flow solve (M).** The OpenFOAM toolkit writes and runs the case
   for both lines (the Foundation's foamRun with its fluid module,
   OpenCFD's simpleFoam), follows its log as the CalculiX toolkit follows
   ccx's, and plots the residuals and the chosen quantity in the Job
   panel; the result says whether it converged, by what measure. The
   window never freezes while it runs.
4. **Pipe flow, the first flow example (S).** Laminar flow in a round
   pipe: the pressure drop and the velocity profile known exactly
   (Hagen-Poiseuille). The whole path checked against it, the mesh
   convergence check included.
   Where 1 to 4 stand (2026-12-13): the flow path runs end to end on
   Linux with the OpenFOAM Foundation's OpenFOAM 14, from the window or
   `gf-study run`. Done: `around` in a study's mesh step (checked,
   converted from metres, in the spec); a fluid's card (FreeCAD's Fluid
   model: density, kinematic viscosity); the `flow` step (inlets at a
   speed, outlets at a pressure, symmetry planes, every other face a
   wall), in the spec, the tree, its checklist and the banner, set from
   Properties (the flow form) and made from Add Step, which turns the
   study's mesh straight-edged and its solve to OpenFOAM; the toolkit's
   fluid.incompressible.steady (incompressibleFluid, laminar, SIMPLE to
   its residual control), its residuals said as it runs, a run out of
   iterations kept and said not converged; velocity, speed and pressure
   (in the study's units) at the nodes, the pressure drop, flows in and
   out and the convergence in results.json; `examples/pipe-flow`, within
   0.3 % of Hagen-Poiseuille at 1, 0.7 and 0.5 mm, its test holding the
   0.7 mm mesh to 1 %; `around` set in the mesh's Properties, the box's
   corners. Still open: the dual with wall layers round a part's edges (with 7, flow around a
   body). OpenCFD's line (simpleFoam, v2512) solves the same flows since
   2026-12-23, laminar and turbulent within 0.3 % of the Foundation's, its
   official Linux build here; its Windows build is found where its
   installer puts it and tried in CI (tools/windows/openfoam-test.ps1); it
   needs Microsoft MPI even on one processor. A
   flow through a hollow part is checked too since 2026-12-23
   (`examples/pipe-bend`, a bent tube within 0.3 % of White's friction).
   A turbulence model is in since 2026-12-23: k-omega SST with Spalding's
   wall law, `examples/pipe-turbulent` within 3 % of Prandtl's law at Re
   1e5, each run's y+ said and judged. Left there: resolving the flow at
   the wall, where y+ 1 comes out 8 % low (omega's cells closest to it; the
   cause and a remedy that holds only up to y+ 1 are in that example's
   README, 2026-12-24). The
   residuals are drawn in the Job panel as they come (2026-12-22: each
   on a log scale against the iteration, its target dashed, as
   foamMonitor -l, Fluent and FreeCAD's CfdOF draw them), CalculiX's
   force residual too.
5. **Windows and macOS in CI (M), started early.** GridForge built and
   its headless tests run on GitHub's Windows and macOS runners (see
   that section). Problems found late in a port compound, so this runs
   beside the flow work rather than after it.
6. **The flow quick look (S).** Arrows and one slice through the fluid,
   the legend and caption saying what they show. Done 2026-12-22
   (docs/flow-quick-look.md, with how SimScale, Autodesk CFD, ParaView
   and DesignBuilder show it).
7. **Flow around a body, the second flow example (M).** A sphere or a
   cylinder at a low Reynolds number, its drag against a published
   correlation; with wall layers and a refinement region for the wake.
   Done 2026-12-22: `examples/sphere-flow`, a sphere at
   Re 100, Cd 1.093 against 1.092 (Schiller and Naumann), a refinement
   region on its wake; the force on each named group of walls in the log
   and results.json. Wall layers too since 2026-12-23 (the toolkit solves
   on their dual, a cell a node): Cd 1.102 at 1 mm, 1.0 % over; round
   sharp edges too, the cells parted there.
8. **Natural frequencies (S).** ccx's *FREQUENCY: the modes and their
   frequencies, a cantilever against the beam formula. Done 2026-12-22
   (docs/natural-frequencies.md, with how FreeCAD, SimScale and Ansys do
   it): 209.26 Hz against 208.88 by hand.
9. **Heat and thermal stress (M).** ccx's *HEAT TRANSFER and coupled
   temperature-displacement: temperatures, films, the stress from
   expansion; a bar heated end to end against the hand answer.
   Steady heat and thermal stress solve from the window 2026-12-23
   (docs/heat.md): 40 degrees C at a cooled column's top, as by hand; a
   clamped bar 100 degrees hotter at -252 MPa, as by hand; the heat
   through each held face said; a worked example (examples/tube-heat).
   A heat source, as a power or per volume, from the window too.
10. **The Windows installer (M).** With CalculiX inside. Done 2026-12-21
    (docs/windows-installer.md). The Mac one is not part of 1.0.
    Unsigned (David, 2026-12-14): no Apple notarisation, no Windows
    certificate; the README says how to open them past the warning.

What waits until after 1.0, however tempting: the other toolkits
(preCICE, SU2, openCFS); Python as a toolkit (gf-study
covers scripting until then); coupled flow and structure; optimisation;
microstructure and homogenisation; flows that change
over time, several fluids, heat in flows; remote runs; GridForge's own
icon set and a dark theme. Measured against predicted (Phase 5) keeps
what it has and does not grow before both paths are done.

**Brought forward (David, 2026-12-23): parameter studies, then one small
model, before 1.0**, with Windows finished alongside. Parameter studies
([docs/parameter-studies.md](docs/parameter-studies.md)): `gf-study
sweep` and the window's Run, Parameter Study solve a study over a range of
values and keep every case (built 2026-12-23). The small model: the plate with a hole
(docs/survey/surrogates.md, section 5), built 2026-12-23: Run, Predict. The rest of what follows stays
after 1.0.

**After 1.0: AI surrogates inside GridForge (David, 2026-12-13).** This
reverses the 2026-12-12 decision to keep them out: surrogates come in,
after 1.0, starting with CalculiX. Trained in the optional Python toolkit
from studies GridForge has solved and traced; run without Python (an
exported model on ONNX Runtime in a small C++ toolkit, or a reduced model
in plain C++); every result labelled a prediction everywhere, with its
error on held-out CalculiX solves said beside it. First candidate:
NVIDIA PhysicsNeMo (Apache-2.0; MeshGraphNet reads a tetrahedral mesh as
it is, Transolver; a deforming-plate example). Next: neuraloperator (MIT;
GINO, more for flow fields). DeepXDE (LGPL-2.1, physics-informed
networks) the weakest fit: a PINN solves one problem by optimisation, not
many fast. For OpenFOAM the same framework first: PhysicsNeMo
also holds Transolver, GeoTransolver and DoMINO, with external-aerodynamics
and vortex-shedding examples. Transolver's own repository (thuml, MIT,
the ICML 2024 code with airfoil and car examples, no releases) is taken
through PhysicsNeMo rather than on its own; neuraloperator's GINO next.
SmartSim and SmartRedis (HPE, BSD-2-Clause; last releases 2024-09) are
not models but a database through which a running solver and a learning
program exchange data in memory (OpenFOAM's data committee keeps an
openfoam-smartsim module): left out, since GridForge hands data on as kept
files (tenets 6 and 10); looked at again only if training while a solver
runs becomes a goal. The survey's smaller first step, a reduced model with a
Gaussian process on the plate with a hole (docs/survey/surrogates.md,
section 5), stands as the way in. Parameter studies come first: they
make the training data. To start on before GridForge's own data
(docs/survey/surrogates.md, section 7): SFEM (MIT; 3D tetrahedral meshes
and their stresses) for CalculiX, downforce-airfoils (CC-BY-4.0; OpenFOAM's
simpleFoam with k-omega SST, 2D) for OpenFOAM. Tried on GridForge's own
solves 2026-12-24 (section 8): for one part with dimensions PhysicsNeMo's
Transolver equals the Gaussian process and no more; over many parts it is
useful for the kinds it learnt, a third off for one it did not, with no
sign that warns of it. A larger study on 2026-12-26 (section 9): a coarse CalculiX
solve beats the network on every kind of part, and a flow started from its
nearest solved neighbor needs about half the iterations, without AI.
Recommended first, for David to decide.
The coarse solve is built (2026-12-28): Run, Quick Look, and `gf-study look`
([docs/quick-look.md](docs/quick-look.md)). So is the flow begun from its nearest
solved neighbor, in parameter studies ([docs/parameter-studies.md](docs/parameter-studies.md)).

## Phase 7: More toolkits (M each)

- Undecided (David, 2027-01-01: the system's package manager may do this
  better): a Toolkits window, every toolkit in a row, with what it does, its license,
  its version, and whether it is ready, missing or turned off. Turning one
  off is a setting of GridForge's and removes nothing. On Ubuntu a toolkit is
  a .deb package, fetched, checked and handed to the system's own installer
  (David, 2027-01-01); on Windows an installer. Nothing in it is tied to
  .deb: a toolkit names one package per system, so that RPM fits in later. The user's own toolkits stay in
  `~/.local/share/GridForge/toolkits`.
- RPM packages for Fedora, later and very likely (David, 2027-01-01: engineers
  use it).
- The AppImage goes (David, 2027-01-01), from the next release on: its step
  in release.yml, tools/appimage, README, NOTICE and the web page. 1.0's stays
  on its release page, and the texts about 1.0 stand until then.
- Python: a reference toolkit and a small job-folder library, for a
  user's own solver or post-processing.
  Started 2026-12-24, for after 1.0: the `gridforge.toolkit` module, a small
  solver and a safety factor in Python (examples/python-toolkits, held to the
  hand answer), a toolkit's manifest naming the Python found and its own
  script ([docs/python-toolkits.md](docs/python-toolkits.md)). Then studies
  run from a script (`gridforge.study`), a mesher of the user's own, and a
  model trained on any parameter study, of a part or a flow, its dimensions
  varied too, from a Gmsh script or a FreeCAD file, from the window as well
  ([docs/parameter-studies.md](docs/parameter-studies.md)).
- CalculiX, further: heat and thermal stress over time (2026-12-24, for after
  1.0; [docs/heat.md](docs/heat.md)). A part shaken over a range of
  frequencies (2026-12-25, the same; a beam within 0.5 % of the answer by hand;
  [docs/frequency-response.md](docs/frequency-response.md)). A part knocked or given a
  shock, followed over time (the same day; within 1 % of the answer by hand;
  [docs/response-over-time.md](docs/response-over-time.md)). Bolts tightened to a force
  (the same day; [docs/bolts.md](docs/bolts.md)). Moments, and
  forces through a point off the faces, and parts spinning at a steady speed (the
  same day; study spec 4.6). Natural frequencies of a part already loaded or
  spinning (the same day; [docs/natural-frequencies.md](docs/natural-frequencies.md)). Faces
  resting on something that gives (the same day;
  [docs/elastic-supports.md](docs/elastic-supports.md)). Parts that hit each other (the
  same day; [docs/impact.md](docs/impact.md)). Shaken parts, further
  (2026-12-26): damping by two measurements, hung free, already moving at the start,
  on mounts, what the supports carry, the acceleration in g, and shaken at
  random by a spectrum.
- OpenFOAM, further: flows over time, laminar and turbulent (2026-12-24, for
  after 1.0; [docs/flow-over-time.md](docs/flow-over-time.md)).
- openCFS (David, 2026-12-26, in place of Elmer) for electric fields,
  magnetic fields and sound; MIT, run as a separate program, built from its
  source without Intel's libraries and without its GPL part
  (tools/build-opencfs.sh). Tried against Elmer on cases known by hand
  first ([docs/survey/em-acoustics-solvers.md](docs/survey/em-acoustics-solvers.md)).
  Electric fields built 2026-12-26, for after 1.0, without a form in the
  window yet ([docs/electric-fields.md](docs/electric-fields.md)); then
  sound, sound with structure, magnetic fields, each held to a known answer.
  Electric currents ([docs/electric-currents.md](docs/electric-currents.md)) and what a
  space rings at ([docs/sound.md](docs/sound.md)) built 2026-12-27, both with their
  forms in the window. So is the magnetic field a steady current makes
  ([docs/magnetic-fields.md](docs/magnetic-fields.md)); still open there: a coil closed
  on itself, permanent magnets, iron that saturates, the force on a part. Piezoelectric ceramic
  ([docs/piezoelectric.md](docs/piezoelectric.md)): the format, the solve and four ceramics built
  2026-12-27, with its form in the window: poled out of a face clicked, and a part hidden to reach a face
  between two.
  Elmer stays in reserve for antennas and waveguides, which openCFS does not
  do. Heat needs neither: ccx has it.
- FEBio (David, 2027-01-01), a core toolkit, for soft and biological materials; MIT, run as a separate program,
  built from our public copy with MUMPS in place of Intel's library (tools/build-febio.sh). Built 2027-01-01: static
  steps, large deformations, gels that swell in water, and its choice in the window ([docs/febio.md](docs/febio.md)). Open
  there: water that moves over time, tissues with fibers, contact, and Windows.
- OpenCourant (David, 2027-01-01) for crashes, drops and parts that crush or tear: the
  community's continuation of OpenRadioss, which Siemens took down on 2026-10-01. AGPL-3.0,
  so a separate program, run and never linked. Our copies, to be worked on where it needs it:
  [the solver](https://github.com/katalystnord/OpenCourant) and
  [its converters](https://github.com/katalystnord/OpenCourant-Tools). Its usual build takes
  in two closed Altair libraries, for reading input and for H3D results, licensed "solely in
  connection with OpenRadioss software": GridForge's build is to do without both, with
  the open reader in its source. First the two bars of [docs/impact.md](docs/impact.md),
  held to the answer by hand and to ccx, which keeps the short, small hits.
  Tried the same day, built with the open reader and without Python (branch `gridforge-dev`): 76 of
  its own 78 tests pass, and the bars push with 2038 N (by hand 2030, ccx 1975), touch for 38 us
  (38.7), and the second goes on at 982 mm/s (1000, ccx 990). Its solid element 17 blew up
  on them, in OpenCourant's own release too; 1, 14 and 24 solve. H3D is
  looked for only while it runs, and was not needed.

- [FEBio](https://febio.org/) (David, 2027-01-01: a core offering, as biological materials are
  what GridForge is aimed at). MIT; run as a separate program like the others. Soft, wet, swelling
  materials, water moving through them, growth, damage, prestrain, a sticky contact. Without Intel's
  closed library it falls back to a slow solver, so an open fast one comes first.
- Looked at 2027-01-01, named by David for films, glue and wet board; none tried yet:
  - [code_aster](https://code-aster.org/en) (GPL-3.0; on conda-forge for Linux and Windows):
    glue elements that let go, of 15-node prisms as our films are, and drying with its shrinkage.
  - [FEniCSx](https://fenicsproject.org/) (LGPL-3.0; conda-forge, Windows too): for equations of
    one's own, through the Python toolkit.
  - [MOOSE](https://mooseframework.inl.gov/) (LGPL-2.1): glue and swelling too, but not on Windows itself.
  - [FreeFEM](https://freefem.org/): for later, for people who need to write definitions of their
    own (David, 2027-01-01), in its own short language where FEniCSx takes Python. Tetrahedra only
    in 3D, by its forum, so not for films.

AI surrogates come in after 1.0 (David, 2026-12-13; see "After 1.0" in
the Release 1.0 section); the survey is in docs/survey/surrogates.md.

## Windows and macOS (David, 2026-12-12: target platforms)

macOS is parked and no release waits for it (David, 2026-12-24).

GridForge is to run on Windows and macOS as well as Linux. The code is
mostly portable already (processes, files and paths go through Qt).
Known Linux-only pieces: the PATH separator in gf-study and the window
(":" where Windows needs ";"), the hard link for a derive job's inputs
(`::link`, where std::filesystem has a portable one), the build scripts
for Netgen and ccx (bash and make), and the tests' shell scripts and
private X server. First step: those made portable, and CI jobs on
GitHub's Windows and macOS runners that build GridForge and run its
headless tests. Begun 2026-12-13 (the ports workflow, from conda-forge's
Qt, VTK and OpenCASCADE). Still to make: a run's Stop on Windows, which
has no SIGTERM from one process to another (the toolkits spec's cancel
is SIGTERM; there, a Stop can only kill). Then packages: an installer for Windows, a disk image
with the app for macOS, both unsigned (David, 2026-12-14). On Linux, other distributions'
packages (Flatpak, RPM) wait.

## Later

Physics panels from data files (the toolkits' parameter schemas), remote and container runs, parameter
studies.

## Needs from David

| When | Need |
|---|---|
| Phase 0 | Tenets settled 2026-11-17. Approve the three specs (toolkits approved 2026-12-24; study file approved 2026-11-17: the study as a graph of steps, and its set-up; results hand-off approved 2026-12-25: docs/specs/results-v1.md). Lives at github.com/katalystnord/GridForge, public (2026-11-17). |
| Phase 1 | Whether the test suite may use FreeCAD's Flatpak ccx (as TenSense's FreeCAD test does) or a system ccx (`calculix-ccx` 2.21 in Ubuntu; needs installing). |
| Phase 3 | Decided 2026-11-18 (David): the AppImage bundles ccx 2.23, built from its released source (`tools/build-ccx.sh`), its source on the release page; Gmsh no longer applies (Netgen is linked). Built: `tools/appimage/`. |
