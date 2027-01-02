# The study file, version 1

**Status: approved by David, 2026-11-17 ("that all looks sensible"):
the graph (section 2) and the set-up (section 4). Section 5's questions
are settled by the draft's own answers, listed there; David may still
overrule any.**

## 1. What a study is

A study is a folder. `study.json` describes it; every file it uses or
makes lives inside it, so the folder alone is the whole study, and it can
be zipped, versioned and handed on (tenet 10). The file has that one name:
another is refused (2026-12-26).

```
my-study/
  study.json       the graph and the set-up
  inputs/          files brought in: geometry, material cards, measurements
  steps/<id>/      each step's own folder: its outputs, its run record,
                   and, for a toolkit, its job folder (toolkits-v1, section 4)
```

## 2. The study is a graph of steps

David, 2026-11-17: a study is a graph, not a fixed sequence. The
everyday editor stays a tree with a properties panel; the graph is the
model underneath, what Python and agents build and run, and later a
read-mostly node view shows it.

### 2.1 Steps and links

- A **step** does one thing: brings a file in (`input`), meshes, sets up,
  solves, derives. It is done either by GridForge itself (`"by":
  "gridforge"`, as `gf_mesh` meshes) or by a toolkit (`"by": {"toolkit":
  "calculix"}`), through the toolkit door.
- A step has named **inputs** and named **outputs**. An output is a file
  (or a folder) in the step's own folder.
- A **link** joins one step's output to another step's input, written on
  the input as `"step.output"`. Links carry files, never objects (tenet 6).
- The graph has **no cycles**. An input may take several outputs (a
  comparison takes two solves).
- Each step keeps its **parameters**: the mesh recipe, the solver's
  settings. Two steps of the same kind may differ only in parameters
  (one geometry, two meshes, two solves to compare).

```json
{
  "format": "gridforge-study",
  "version": "1.0",
  "steps": [
    {"id": "part", "kind": "input", "file": "inputs/dogbone.step"},
    {"id": "mesh", "kind": "mesh", "by": "gridforge",
     "inputs": {"geometry": "part.file"},
     "parameters": {"maxSize": 2, "order": 2}},
    {"id": "solve", "kind": "solve", "by": {"toolkit": "calculix"},
     "inputs": {"mesh": "mesh.mesh"},
     "parameters": {"kind": "structural.static"}},
    {"id": "surrogate", "kind": "solve", "by": {"toolkit": "dogbone-ann"},
     "inputs": {"mesh": "mesh.mesh"}},
    {"id": "compare", "kind": "derive", "by": {"toolkit": "python"},
     "inputs": {"results": ["solve.results", "surrogate.results"]}}
  ]
}
```

`"version"` is read: this program reads 1.x and refuses any other, or
none, by name (2026-12-08), as a toolkit's manifest is read.

(The set-up the solve needs, its materials, steps, loads and supports by
set name, is section 4; how it reaches the step is part of that.)

A GridForge mesh step's parameters (added 2026-11-18):

| parameter | meaning | default |
|---|---|---|
| `maxSize` | the largest element edge, in the study's lengths (4.1); above 0 | none: required |
| `order` | 1, straight edges; 2, a middle node on every edge, on the geometry | 1 |
| `throughWall` | elements through a thin wall, a whole number; 0 leaves walls to Netgen alone | 2 |
| `refine` | groups meshed finer: `{"<group>": size}`, each the largest element on that group's faces (and the solid under them), grading out to the rest; above 0. A group of solids: the whole of each solid at that size, inside as on its faces (added 2026-12-10). A face or solid in two such groups takes the smaller (added 2026-11-18) | none |
| `regions` | regions of space meshed finer, whatever faces are in them: a list of `{"box": [x0, y0, z0, x1, y1, z1], "size": s}` (its corners, each first below its second) and `{"ball": [x, y, z, r], "size": s}` (its centre and radius above 0), in the study's lengths; inside, elements of size `s`, grading out to the rest. Where regions overlap, the smaller size. Gmsh is given them as Box and Ball fields (added 2026-12-09; Gmsh since 2026-12-11) | none |
| `around` | the fluid around the part, for a flow: `[x0, y0, z0, x1, y1, z1]`, a box's corners in the study's lengths, each first below its second. What is meshed is the space inside the box with the part's solids taken out, as one solid; the part's faces keep their numbers (and so their groups), the box's six sides follow in the order x0, x1, y0, y1, z0, z1. A part that reaches a side of the box, or through it, is cut there (a car on the road, half a model on its plane of symmetry); a face left with no fluid on it keeps its number, with no nodes, and wall layers and forces pass over it (since 2026-12-23). Refused: a part that touches a side on a point or a line only (move the side a little into it), that lies outside the box, fills it or splits the fluid; solids of the part that touch; `apart`; GridForge's mesher only (added 2026-12-13) | none: the part itself |
| `inside` | the fluid inside the part, for a flow through it: `{"wet": f, "openings": [g, ...]}`, a face the fluid touches and the flat faces around its openings (the rings at a pipe's ends), by their numbers in the part. What is meshed is the space reached from `f`, each opening closed by a flat cap, as one solid with face numbers of its own (which the groups then use): the wetted faces in the part's order, then the caps in the order of `openings`. Only holes the fluid reaches are capped, not a flange's bolt holes. Refused: an opening not given (the fluid would get out), one that is not flat or lies between two faces, a body loose in the fluid, solids that touch, `apart`, `around`; GridForge's mesher only (added 2026-12-23) | none: the part itself |
| `finer` | every size the recipe makes (the largest element, the thin walls', `refine`'s, `regions`') divided by it; 1 or more. A mesh convergence check meshes the same recipe at 1, r and r² (added 2026-11-18) | 1 |
| `targetError` | with the input `sizeFrom` (below): the stress error, in percent of the part's highest stress, to bring each node under; above 0 (added 2026-12-10) | none |
| `layers` | wall layers, prisms on chosen walls after meshing: `{"on": ["<group of faces>", ...], "firstThickness": t, "count": 3, "growth": 1.2}`, the layer on the wall `t` thick (in the study's lengths, above 0), each further layer `growth` times the one before; on straight-edged tetrahedra only, so `order` 1. With `hexCore`, the core leaves them their room (added 2026-12-11) | none |
| `film` | the part is a thin film, meshed as one (mesh/ThinFilm): `{"from": "<group of faces>", "layers": [{"thickness": t, "elements": 1}, ...]}`. One side is covered with triangles of `maxSize`, and each is carried straight through the thickness as 15-node prisms, `elements` (1) of them through each layer. The layers begin at the side `from` is on (without it, the side with the lowest face number); together they make up the film's thickness, and one may leave out its own and take the rest. A geometry that is a surface alone, in no solid, is given its `"thickness"`, and `"surface"` says where it lies in the film: `"middle"` (the default), or the film all to its `"front"`, the way its first face looks, or `"back"`; its faces keep their numbers, 1 to N, the ones across from them are N + 1 to 2N, the rim follows. `"uneven": 0.2` puts its middle off flat by up to that share of its thickness, in waves of every length and the same each time: a film that is to wrinkle or buckle needs it, for a perfectly flat one stays flat in a solve (none when left out). Each layer is a solid of its own, `Solid1` the first, for groups to name, and so has its own material, direction and results. Refused, with why, where the part is no film: one solid with two smooth sides one thickness apart (within 1 %), at least four times as wide as thick, and a rim straight across. `order` is 2; not with `layers`, `hexCore`, `around`, `inside`, `finiteVolume`, `sizeFrom` or contact; `throughWall` has no say. With `finer`, the elements through each layer are multiplied by it and rounded up; GridForge's mesher only (added 2027-01-01) | none |
| `finiteVolume` | a finite-volume case beside the mesh: `"dual"`, the polyhedral dual (a polyhedron for each node of linear tetrahedra; with `layers`, their prisms kept as columns) or `"cells"`, the mesh's own linear cells (a core of cubes, `hexCore`, included); `order` 1. Below (added 2026-12-11) | none |
| `apart` | touching solids kept apart, each meshed as it is (a face each where two touch, nodes of its own), for contact (4.9); absent: joined, unless the set-up has contact (added 2026-11-27) | joined |

**A mesh sized by a solve's error** (added 2026-12-10): a mesh step's
input `sizeFrom` links one solve's results (`"sizeFrom":
"solve.results"`), and its `targetError` says how far to go. ccx's
estimate at each node (the output `stress error`, 4.5) is weighed by the
node's von Mises stress over the part's largest, so that it is the error
relative to the part's highest stress; each node's size becomes its mean
edge times `targetError` over that, no larger than it was and no smaller
than a quarter in one pass; and the mesh's provenance names the results
by their hash. One pass a step: a second remeshing is a further mesh
step, and when the peak has settled is what a convergence check says.

**A mesh convergence check** (`gf-study converge STUDY -o DIR`, added
2026-12-23): the study copied three times into DIR, a new folder outside it
or an earlier check's own (one that holds something else is refused, and one
the study lies in, 2026-12-26),
each copy's mesh steps `finer` by the ratio (`--ratio`, 1.5) and their
wall layers' `firstThickness` divided by it, and each run. The last
solve's values are compared: a flow's pressure drop and the size of the
force on each group of walls; a part's largest displacement and von Mises
stress. The verdict (Richardson extrapolation and the grid convergence
index, Celik et al. 2008) is said and kept in DIR/convergence.json, a
turbulent flow's y+ at its walls with each mesh. A flow
that ran out of iterations is refused: what it lacks would be taken for
the mesh's. The study itself is not touched.
A heat step is compared by how far apart its temperatures are and by the
heat through each held face. A value whose moves are both under 0.5 % with no
steady trend is said to scatter, not to grow (2026-12-23). Meshes whose
element sizes differ by less than 1.1 give no verdict: it says that it cannot
tell (2026-12-24). From the window,
Run, Check Against the Mesh, kept in `<study>-mesh-check` beside the study,
with a fingerprint of the study it was made from: once the study or a file
it names is changed, the verdict is shown as made before.

`gf-study refine` makes the passes (added 2026-12-11): it runs the
study, and while nodes are over the target and the last solve's peak
von Mises stress still moves, adds a mesh step `refine-<k>` (by the
solved mesh's `by`, its parameters and `targetError`, input `sizeFrom`
the last solve's results) and a solve `refine-<k>-solve` (the last
solve's copy on that mesh) to study.json, and runs it again. It stops
when no node is over, when the peak moved less than `--settle` percent
(1) from the pass before, or after `--passes` passes (3), and says
which; the passes are ordinary steps, kept and run as any other. The
window's Run, Refine by Error runs it, asking the target, and reads the
study again when it ends.
Refused, before anything runs: a link to anything but a solve; no
`targetError`, or one without `sizeFrom`; a mesher other than
GridForge's; a set-up whose steps ask no `stress error`; a solve meshed
as linear tetrahedra (ccx estimates none for them, 0 everywhere).
Linear hexahedra and quadratic elements are estimated. `gf-study run`
runs it (2.2), meshing from the solve's latest results, and so does the
window's Run after the first solve; `gf-study mesh --size-from` does the
same work by hand.

**Wall layers** (added 2026-12-11): the mesh step's tetrahedra, by
either mesher, are given the layers its `layers` asks (mesh/Layers: each
wall node moved in by the layers' thickness, the prisms put in the room
left). Each wall is said face by face, how thick it was made against what
was asked and why not thicker, in the mesh's provenance and its run's
`mesh.log`, in `gf-study run`'s lines and in the window's Messages
(amber where a wall did not get its full thickness). Refused, by name,
before meshing: a group that is not one, or not of faces; no
`firstThickness`; a count that is not a whole number from 1; a growth
not above 0; an `order` of 2; `elements` other than tetrahedra. Set from
the window's Properties on the mesh: Wall layers on (one of the study's
groups of faces), Wall layers, First layer, Layer growth.

**A finite-volume case** (added 2026-12-11): with `finiteVolume`, the
mesh step's run also writes, beside `mesh.vtu`, the case's mesh in
`case/` (`constant/polyMesh`, `system/controlDict` and `case.foam` for
ParaView), its points in metres as OpenFOAM reads them (its user guide,
4.1.1.1). It is checked as OpenFOAM's checkMesh checks a mesh by
default (closed cells and boundary, areas, volumes, face pyramids, face
order, non-orthogonality under 90 degrees, skewness at most 4, aspect
ratio at most 1000; since 2026-12-11; the average non-orthogonality,
as checkMesh's, the angle of the faces' mean cosine), and the step fails if it is not
sound, saying each check that failed; the mesh's provenance,
`gf-study run`'s lines and the window's Messages say what it is, its
cells, faces and patches, the volume it fills, its non-orthogonality,
skewness and aspect ratio. Every file of it
is an output of the run, named by its path (`"case/constant/polyMesh/
points"`), hashed in the record and checked by `gf-study check`.
Refused, before meshing: another value; an `order` of 2; the dual of
`elements` other than tetrahedra, or of a core of cubes (both are for
`"cells"`). Set from the window's Properties on the mesh: Finite-volume
case (none, polyhedral dual, own cells).

**Who meshes** (added 2026-11-28): `"by": "gridforge"`, GridForge's own
mesher (gf_mesh, Netgen), or `"by": {"toolkit": "gmsh"}`, the Gmsh
toolkit, with the same parameters and one more, `elements`:
`"tetrahedra"` (the default) or `"hexahedra"` (Gmsh's transfinite
meshing: every solid a block of six four-sided faces, each edge cut into
as many equal pieces as the largest element needs; Gmsh refuses other
shapes by name). GridForge's mesher makes tetrahedra and refuses
`"hexahedra"`. Either way the mesh's sets and face numbers are
GridForge's (toolkits spec, section 4), so the set-up does not change
with the mesher; thin walls and `refine` are given to Gmsh as sizes on
their faces, a group of solids in `refine` as a size on the solid's
volumes, faces included, and `regions` as Box and Ball fields, each
divided by `finer` (added 2026-12-11; refused before). Gmsh's hexahedra
are cut evenly at the largest element, so a face, solid or region asking
smaller is refused for them, by name. Gmsh runs on one thread, so the same job gives the same
mesh (2.3; checked 2026-11-28).

A thin wall is a face at least four times as wide (the root of its area)
as the wall behind it is thick, measured from the face along its inward
normal to the face opposite. Such a face, and the solid behind it, is
meshed at its thickness over `throughWall` + 1: at half the thickness, a
tetrahedron still spans the wall (measured on a 1.5 mm plate). A face
larger than 20000 squares of that size, whose wall is thicker than 1.25 times
its thinnest spot over most of its area, is made fine piece by piece instead,
each by its own thickness (added 2026-12-26: the outside of an engine block is
one face, thin only beside the bolt holes). The mesh's provenance names every face made finer, with its
thinnest spot.

A curved edge running close to another edge of the same face (the ring of a
shaft's shoulder) is cut into pieces short enough that none reaches the edge
beside it: at most sqrt(2 R g) for a radius R and a gap g, 1.4 mm for a
shoulder of 0.1 mm on a 21 mm shaft (added 2026-12-24; such a face could not
be meshed before at the usual sizes). The triangles across the gap are long and
thin, as with a
[proximity gap factor](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/wb_msh/msh_Num_Cells_Gap_SF.html)
under 1 in Ansys, or a
[resolution of narrow regions](https://doc.comsol.com/6.3/doc/com.comsol.help.comsol/comsol_ref_mesh.24.86.html)
under 1 in COMSOL; elements as small as the gap would be millions. The
provenance says how many faces, how narrow and what size.

### 2.2 Out of date, and running again

After a step runs, its **run record** (`steps/<id>/runs/<n>/run.json`) keeps a
fingerprint of what it was made from:

- the hash of every input file;
- its parameters;
- who did it: GridForge's version and build, or the toolkit's id and
  version, and the version of the program it ran (ccx 2.23, Netgen and
  its commit);
- the hash of every output, the time it took, and its log.

A step is **out of date** when its fingerprint now would differ from the
recorded one: an input changed, a parameter changed, or the program did.
Every step downstream of an out-of-date step is out of date too.

Running a study runs only the out-of-date steps, in the graph's order;
steps on separate branches may run at the same time. A step that has
never run is out of date.

**Built** (2026-12-10: core/StudyRun, `gf-study run STUDY`). Steps run
one after another in the file's order, which is the graph's (every link
names an earlier step). A step's output is a file in its run folder: a
mesh step's `mesh`, `mesh.vtu`; a solve's `results`,
`results/results.vtkhdf`, the run folder being the toolkit's job folder;
a comparison's `comparison`, `compare.csv`, in the folder numbered as
the solve's run (2.5). The record, `run.json`:

```json
{"format": "gridforge-run", "version": "1.0", "step": "finer", "run": 1,
 "fingerprint": {
   "inputs": {"geometry": [{"link": "part.file", "sha256": "..."}],
              "sizeFrom": [{"link": "solve.results", "sha256": "..."}]},
   "parameters": {"maxSize": 5, "order": 2, "targetError": 5},
   "by": "gridforge",
   "who": {"program": "GridForge", "version": "0.0.1", "build": "..."}},
 "outputs": {"mesh": {"file": "mesh.vtu", "sha256": "..."}},
 "seconds": 0.98, "finished": "2026-12-10T19:34:18Z"}
```

A mesh step's parameters are kept as its mesher takes them (a refined
group's faces, the sizes in the geometry's millimetres); a solve's
fingerprint adds the set-up as written and the hash of each material
card and plastic table it reads. A toolkit is named by its id, its
manifest's version and the version of each program it runs, asked as
its manifest says (toolkits spec 3: ccx's `-v`); a program not found
here is taken as it was when run, and said so ("ccx is not found here,
so its version (2.23 when run) is not checked"), so a study is up to
date where its solver is not installed. GridForge's own mesher is named
with its engine, Netgen's version and commit. A link names the output of its step's latest run
with a record; a run folder without one (stopped, or failed) is kept and
passed over. A step made again with the same bytes leaves the steps
after it up to date. Files are known by their size and time as 5.4
says, in `steps/hashes.json`; `gf-study check STUDY` is the full check,
every file kept and every run's outputs hashed again, naming what
changed unseen.

`gf-study run` starts each step as soon as every step it takes from is
done, so steps on separate branches run at the same time, as many at
once as `--jobs` says (2 by default; a mesh in a mesh worker process of
its own, a solve or a derive through its toolkit, a comparison in
place). Every line it says begins with the step's id. A step that fails
stops only the steps that take from it, which are said not run, and why.
Each run keeps its log in its folder, named in its record (`"log"`): a
mesh's is the mesher's own account, `mesh.log` (its provenance, every
stage and choice); any other step's is `log.txt`, what was said for it.
A run that failed keeps its folder and `log.txt`, without a record. The
record also says whether the step is `"repeatable"` (2.3).

`gf-study status STUDY` says each step's state without running anything
(added 2026-12-11): "up to date (run 2)"; "out of date since run 1:
maxSize 3, now 2.5", each difference from the run's fingerprint in words
(an input that is other bytes, a parameter changed, given or taken away,
the set-up, a file read, who makes it: "made by GridForge 0.0.1 (build),
now 0.1.0 (build)", "ccx 2.23, now 2.24"); "not run yet"; or "runs after
mesh", when a step it takes from will run first. The window shows the
same under Runs in its tree, asked of `gf-study status` in a process of
its own whenever a study opens or a run ends. Since GridForge's build is
part of who made a mesh, a new build puts the mesh steps out of date, and
says so.

A `derive` step runs through the toolkit door (toolkits spec 4): its
inputs are put in a job folder, its kind is the step's parameter
`"kind"` (else the stage's first), and its output `results` is the file
its toolkit names. Toolkits are found as section 3 of the toolkits spec
says: shipped, the user's (`~/.local/share/GridForge/toolkits`), and the
study's own `toolkits/` folder.

The window keeps the same records: it meshes a study's first mesh step
in that step's run folder and records it, and reads the mesh of the
latest run instead when the step is up to date; Run solves the first
solve step and records it when its mesh is that run's; and when the
study has a mesh or solve step after its first solve, the window then
runs `gf-study run` on it in a process of its own, its lines in the Job
dock, Stop ending it as it ends a solve, and shows the last solve's
results. Since the window and `gf-study` fingerprint alike, the steps
the window made are up to date for `gf-study run`. Run Again, on a step
under Runs (or its menu there), runs `gf-study run --again <step>` the
same way (added 2026-12-11).

### 2.3 Repeatable, and saying when not

Each step says whether it is **repeatable**: the same fingerprint gives
the same outputs, byte for byte. `gf_mesh` is (tested); Gmsh on more than
one thread is not (the meshing study, section 5). When a repeatable
step is run again with an unchanged fingerprint and its outputs differ,
that is reported as a fault, not passed over. A step that is not
repeatable is shown as such wherever its outputs are used (tenet 9).

Built (2026-12-10): `gf-study run STUDY --again STEP,...` runs steps that
are up to date again. A repeatable step's new outputs are compared with
its last run's; the same bytes are said ("run 2 made the same bytes as
run 1 from the same fingerprint (repeatable, checked)"), a difference is
said as a fault and the run ends with exit code 1. Either way the record
keeps the check (`"repeated": {"run": 1, "same": true}`). A run that did
not repeat is kept but never linked: the run before it stays the step's,
so the steps after it are left as they were. A step taking
from a run that does not say it repeats says so ("takes solve.results
from run 3 of solve, which does not repeat itself byte for byte").
CalculiX's solve is repeatable: ccx 2.23 writes the same numbers, and its
results file now is the same bytes too. HDF5 keeps a time in each
object's header, which VTK's writer leaves on, and GridForge clears them
after writing (core/Hdf5's clearObjectTimes; measured: two solves of one
deck a second apart, 744 bytes apart before, none after).

### 2.4 Who edits the graph

- **The window**: the tree and properties panel make and change steps;
  the user rarely sees links, because the usual chain (geometry, mesh,
  set-up, solve) is made for them.
- **Python and agents**, through the program's API (toolkits-v1,
  section 7): add, change, link and run steps; read run records.
- **A node view**, later, once there are several toolkits: the graph
  drawn, what is out of date, and what a run would redo. Mostly for
  reading; not the main way to work (David, 2026-11-17).
  Candidate to draw it (David, 2026-11-17): QtNodes,
  github.com/paceholder/nodeeditor: BSD-3-Clause, Qt 6 by default (Qt
  Widgets, no QML), active (last push 2026-11-14), no tagged releases.
  To be measured against our needs when the view is built.

### 2.5 Comparing with a test (kind `compare`, added 2026-11-19)

A test's measured curve, set beside what a solve predicts for it (David,
2026-11-19: kept in the study, so it is run again with every solve).
The curve is brought into `inputs/` as an `input` step; the comparison
is a step of its own, done by GridForge:

```json
{"id": "test", "kind": "input", "file": "inputs/06.vtp"},
{"id": "compare", "kind": "compare", "by": "gridforge",
 "inputs": {"results": "solve.results", "measured": "test.file"},
 "parameters": {"forceOn": "Pulled end",
                "gauge": [[5, -1, 1], [55, -1, 1]],
                "modelShare": 4}}
```

| | meaning |
|---|---|
| `inputs.results` | one solve step's results |
| `inputs.measured` | one input step whose file is MatterSense's analyzed curve (`.vtp`, its exports spec, section 3) |
| `forceOn` | the group of faces the test's force acts on: the predicted force is the sum of its nodes' reactions along the gauge |
| `gauge` | the extensometer's two points in the part as it was made, `[x, y, z]` each, in the study's lengths: the predicted strain is the change of their distance, the points moved with the part |
| `modelShare` | the model is 1/N of the test piece by symmetry; its force is taken N times. Default 1 |
| `strainZero` | (added 2026-12-28) where on the test's own strains the test begins, 1 (not %): the strain its elastic line has at no force, TenSense's `strain_origin`. The measured strains are counted from it. GridForge writes it when it brings a curve in with TenSense's results beside it (`results.json`, or the curve's name with `.json`), if both give the same results. Without it the strains are taken as they were read, and the comparison says so |

Each run of the solve it takes is compared, and the comparison kept as
`steps/<id>/runs/<n>/compare.csv`, n the solve's run: where each curve
came from, then strain, predicted and measured force and their
difference at each predicted point inside the measured strains. Its
output, for later steps, is `comparison`. Read and checked as the rest
of the study: the links' kinds, the group (of faces), the two points,
the share; each fault said with where.

#### A field a camera measured (added 2026-12-28)

`inputs.measured` may also be a `.vtu`: the movements and strains measured on
a face from photographs, in the format of SurView's
`docs/specs/field-export-v1.md` (any program's file that declares
`format_version` 1 and `coordinates` `reference_px_y_down`; two cameras, one
carried around, and volumes are refused by name). The parameters are then:

```json
{"id": "compare", "kind": "compare", "by": "gridforge",
 "inputs": {"results": "solve.results", "measured": "photograph.file"},
 "parameters": {"seenOn": "Front",
                "landmarks": {"Hole": [0, 0, 2.5], "Right end": [0, 10, 2.5]},
                "forceOn": "End",
                "modelShare": 8,
                "mirrors": ["X0", "Y0"]}}
```

| | meaning |
|---|---|
| `seenOn` | the group of faces the camera saw, from outside the part |
| `landmarks` | two or more of the file's landmarks, by name (case and spaces apart), each with its point on the part, in the study's lengths. They place the photograph: a turn, a scale and a shift, by least squares. Refused when they fit worse than a tenth of the distance between them |
| `forceOn`, `modelShare` | as above: the prediction is taken when the solve's force there is the frame's, less where it was at the reference photograph's |
| `time` | the solve's time instead, for a frame whose force is not known |
| `mirrors` | flat groups the model is mirrored in, for a part modeled by symmetry and photographed whole |

The two are made alike before they are compared: the prediction is taken at
each measured point and carried into the photograph's axes; the turn and shift
that bring it nearest the measured are taken out, since a testing machine's
grips move and a model's supports do not; and its strain is fitted as the
measurement's was, a plane over the same radius and the same neighbors. The
model's own strain is sharper than any camera sees, and would read as an error
at every peak. Whether the fit is the file's own is checked, by fitting the
file's movements again and comparing with the strains it holds.

The output is `compare.vtu`, on the measured points: measured, predicted and
difference of the movement (mm) and of each strain, the difference over the
measurement's own error, and, in its field data, how it was made.

## 3. Not in version 1

- **Variants** (a parameter study): built 2026-12-23 beside the study
  rather than in its graph, as a plan of its own and a whole study for
  each case ([parameter studies](../parameter-studies.md)).
- **Loops** (optimisation, mesh refinement until converged): outside the
  graph; a script or a toolkit that runs the study repeatedly, adding
  steps as it goes, so that every pass is kept as steps of the graph.
  The first: `gf-study refine` (2.1, a mesh sized by a solve's error).

## 4. The set-up

What a solve step needs besides its mesh: units, named groups of the
geometry, materials, analysis steps, supports and loads. It lives in
`study.json` under `"setup"`, shared by every solve step that uses it
(two solvers of one set-up are compared like for like).

The first worked example is the fixture `box-gfmesh`: its hand-written
`tension.inp` is exactly what the set-up below must produce (4.8), and
will be the test of it.

```json
"setup": {
  "units": "mm-N-s",
  "groups": {
    "Steel part": {"solids": [1]},
    "Back":   {"faces": [1]},
    "Side":   {"faces": [3]},
    "Bottom": {"faces": [5]},
    "Pulled": {"faces": [2]}
  },
  "materials": {
    "Steel": {"card": "inputs/Steel-Generic.FCMat"}
  },
  "assign": {"Steel part": "Steel"},
  "supports": [
    {"group": "Back",   "symmetry": true},
    {"group": "Side",   "symmetry": true},
    {"group": "Bottom", "symmetry": true}
  ],
  "steps": [
    {"name": "Pull", "kind": "static",
     "loads": [{"group": "Pulled", "displacement": {"x": 0.01}}],
     "output": ["displacement", "reaction", "stress", "strain"]}
  ]
}
```

`"quick look"` (added 2026-12-28), words saying how the study was made
coarse, is there only in the copy `gf-study look` makes and solves
([quick-look.md](../quick-look.md)); its results carry them on.

### 4.1 Units

One consistent system per study, named, never mixed: `"mm-N-s"`
(lengths in mm, forces in N, stresses in MPa, density in t/mm3, the
CalculiX and FreeCAD FEM habit) or `"m-N-s"` (SI). Every number in the
set-up is in the study's units. A value that arrives with its own unit
(a material card's `"200000 MPa"`, `"7900 kg/m^3"`) is converted on
reading, and the conversion is kept in the run record. The solver gets
plain numbers (ccx has no units).

The geometry is such a value: it is read in millimetres (a STEP as
OpenCASCADE converts it, a `.brep` as FreeCAD writes it). The meshers
work in the geometry's millimetres, so a part meshes the same in either
system: a mesh step's sizes (`maxSize`, `refine`'s, and `regions`' places and sizes) are given to them in
millimetres, and the mesh, its points and the lengths it carries (faces'
areas and centres, solids' volumes and centres), comes back in the
study's lengths, its provenance saying so (core/StudyLengths; changed
2026-11-28: the mesh had stayed in millimetres, so an m-N-s study's deck
held millimetres under "lengths m", a force's stress 10^6 too small).

### 4.2 Named groups

A group names faces or solids of the geometry, by their numbers as
`gf_mesh` gives them (OpenCASCADE's order, after joining; see
`src/mesh/Mesher.h`). A group of faces becomes a node set in the mesh
(and, for a pressure, a surface: 4.6); a group of solids an element set
and a node set. Group names are what the user sees and what the deck
uses; a name a solver cannot take (ccx: a space or a comma) is written
with underscores in the deck, and the deck's comments say so.

A group's faces on the outside of the mesh (for a pressure, a force
spread over them, or a contact surface) are the element sides the mesh
says lie on its faces (added 2026-12-08): each mesher records which
geometry face each outside side is on (Netgen's surface elements; the
Gmsh toolkit's `Face<n>` surfaces; carried over by wall layers), kept
with the mesh as the field data "side faces" (`src/core/SideFaces.h`). A
side the mesh does not say is taken by its nodes, all on the group's
faces, which also takes a side with every corner on the group's edges
(an end cap's at the rim of a curved face); the deck says when it did.

Names are told apart as a solver tells them (added 2026-11-28, from the
code review): by letters, digits, `-` and `.`, not by case, every other
mark taken as `_` (ccx upper-cases every name). Two groups one name that
way ("Pulled grip" and "pulled_grip"), or two materials ("Steel" and
"steel"), are refused: ccx would read the two sets as one, or give the
second material the first one's values, without a word. So are names the
mesh's and the deck's own already have: a group named as the mesh's sets
(`Face<n>`, `Solid<n>`, `NALL`, `EALL`), a material named as a contact
pair's interaction (`Contact<n>`).

When the geometry file changes, face numbers may change with it. Each
group also keeps each face's signature when it was made (its kind:
plane, cylinder, ...; its area; its centre). On a new geometry a face
that still matches its signature keeps its place; one that does not is
**said, never guessed**: the group is marked out of date and the window
asks. (Matching faces across CAD changes in general is a known hard
problem; version 1 only notices.)

The signatures are kept in the group, by face number (added 2026-11-18,
David approving the shape):

```json
"Pushed grip": {"faces": [6],
                "signatures": {"6": {"kind": "plane", "area": 80, "centre": [150, 0, 2]}}}
```

- `kind` is OpenCASCADE's kind of surface, in words: `plane`, `cylinder`,
  `cone`, `sphere`, `torus`, `Bezier surface`, `B-spline surface`,
  `surface of revolution`, `surface of extrusion`, `offset surface` or
  `other`.
- `area` and `centre` (the centre of the face's area) are measured on the
  geometry, not the mesh, in the study's lengths (4.1).
- A face still matches when its kind is the same, its area within a
  millionth of what it was, and its centre within a millionth of the root
  of that area: a STEP written again rounds its numbers, and a changed
  face moves further than that.
- `"signatures"` is optional. The window writes it for every group it
  makes; a group written by hand without it is not checked. A signature
  for a face the group does not hold is refused.
- A group whose faces no longer match is refused when a deck is written,
  saying what the face was and what it is now. The window says so before
  a solve is tried, and offers to keep the faces as they are now, which
  signs them again.
- **The same face, numbered anew** (added 2026-11-27): when exactly one
  face of the new geometry matches a face's signature (kind, area and
  centre, as above), it is that face under another number, which is a
  finding, not a guess. The window says so and offers to follow the group
  there (the group's faces renumbered, each keeping its signature); it
  never moves a group unasked, and when every changed face of a group is
  found so it does not offer "keep them as they are now", which would put
  the group on whatever face has the old number. A face that none or
  several faces match (two blocks meshed apart have two at their contact)
  is said as before. Study, Replace Geometry brings in the new file
  (copied into `inputs/`, the old one kept, never written over).

### 4.3 Materials

A material is a FreeCAD 1.x material card (`.FCMat`, YAML), copied into
`inputs/` so the study stays whole. Read, by their model UUIDs:

| FreeCAD model | UUID | read |
|---|---|---|
| IsotropicLinearElastic | f6f9e48c-b116-4e82-ad7f-3659a9219c50 | YoungsModulus, PoissonRatio |
| LinearElastic | 7b561d1d-fb9b-44f6-9da9-56a4f74d7536 | YoungsModulus, PoissonRatio |
| OrthotropicLinearElastic (added 2026-12-29) | b19ccc6b-a431-418e-91c2-0ac8c649d146 | YoungsModulusX, Y, Z, PoissonRatioXY, XZ, YZ, ShearModulusXY, XZ, YZ (By direction, below) |
| Density | 454661e5-265b-4320-8e6f-fcf6223ac3af | Density |
| Fluid (added 2026-12-13) | 1ae66d8c-1ba1-4211-ad12-b9917573b202 | Density, KinematicViscosity (m^2/s, cm^2/s or mm^2/s), for a flow (4.10) |
| Thermal (added 2026-12-22) | 9959d007-a970-4ea7-bae4-3eb1b8b883c7 | ThermalConductivity (W/m/K), ThermalExpansionCoefficient (1/K, m/m/K, mm/mm/K, um/m/K), SpecificHeat (J/kg/K, kJ/kg/K); shown, for heat to come. One not understood is said and left out, the card kept |
| Electromagnetic (added 2026-12-26) | b2eb5f48-74b3-4193-9fbb-948674f427f3 | RelativePermittivity, 1 or above, for an electric field (4.16); one below is said and left out. ElectricalConductivity, in S/m, for an electric current (4.17). RelativePermeability, above 0, for a magnetic field (4.19) |

(FreeCAD 1.1's own cards use the first; TenSense writes the second.
Both checked in FreeCAD 1.1.4's model files.)

Plastic behaviour comes from TenSense: its `<name>-plastic.inp`, a
`*PLASTIC` block of true stress against true plastic strain, in MPa for
mm, N, s (TenSense's exports spec, section 1), named in the material:

```json
"Measured steel": {"card": "inputs/S355.FCMat", "plastic": "inputs/S355-plastic.inp"}
```

It is passed to the deck by `*INCLUDE`; its comment lines say where it
came from. A block whose comment lines state other units than the
study's ("Units: MPa" in an m-N-s study) goes into the job converted,
with a line saying so; otherwise as it is. One that is not a plastic
curve stops the job by name. The window writes the same block (added 2026-12-22,
docs/material-window.md, the plastic curve): the material's table, typed,
pasted or read from a file, kept as `inputs/<name>-plastic.inp` (another
curve there before stays, the new one numbered beside it), true stress
in the study's units against true plastic strain, isotropic hardening,
its comment lines saying where it came from (TenSense's kept, then
GridForge's: the file read and its SHA-256, typed, or changed by hand,
and the units). A value the analysis needs and the card lacks is
refused by name: a TenSense card holds no Poisson's ratio (a tensile test
does not measure it), so the study asks for one, and records that it was
entered by hand, not measured.
**A card that inherits** (`"parents"`, added 2026-12-24): FreeCAD's cards
may take values from another card. The cards it takes values from are
copied into `inputs/` beside it and named, the nearest first; what the
card does not give is read from them, and the deck says from which. A
parent that gives no value a solver reads (FreeCAD's colors) is not
taken along:

```json
"My-S235": {"card": "inputs/My-S235.FCMat", "parents": ["inputs/Steel-S235JR.FCMat"]}
```

**A link to the library card** (added 2026-12-20, David choosing to
keep one): a card chosen in the material window names, in `"library"`,
the card it was copied from, as `<library>:<card>`, the library by its
id (`gridforge` for GridForge's own cards, `user` for the user's) and
the card by its place in it:

```json
"Steel-Generic": {"card": "inputs/Steel-Generic.FCMat",
                  "library": "gridforge:Standard/Metal/Steel/Steel-Generic.FCMat"}
```

The study's copy is what is solved; the link only lets GridForge say
whether the copy still matches the library's card, differs from it, or
the card is not on this computer. Refused: a link without a `"card"`,
and one not of the form `<library>:<card>`.

Values entered in the study (`"values"`) are YoungsModulus,
PoissonRatio, Density, KinematicViscosity, ThermalConductivity,
ThermalExpansionCoefficient and SpecificHeat, each a number; another key is
refused by name (2026-12-08), as a misspelt one would otherwise leave the
card's value in its place.

**By temperature** (added 2026-12-24): YoungsModulus, ThermalConductivity,
ThermalExpansionCoefficient and SpecificHeat may each be a table, rows of a
temperature in kelvin and the value there, rising; straight between them and
held beyond both ends:

```json
"Steel": {"values": {"ThermalConductivity": [[300, 60], [1000, 25]]}}
```

An expansion by a table is the mean from 20 degrees C (293.15 K) to each
temperature, as data sheets give it, whatever temperature the part starts at
(`*EXPANSION, ZERO=293.15`). A step that has no temperatures takes each table's
value at 293.15 K, and the deck says so.

**By direction** (added 2026-12-29, reworked the same day): a material may be given nine values, by FreeCAD's
names, in `"values"` or from its card, in place of YoungsModulus and PoissonRatio. One without them is the same
in all directions, and nothing in this section concerns it.

```json
"materials": {"Laminate": {"values": {
    "YoungsModulusX": 11000, "YoungsModulusY": 900, "YoungsModulusZ": 500,
    "PoissonRatioXY": 0.37, "PoissonRatioXZ": 0.47, "PoissonRatioYZ": 0.43,
    "ShearModulusXY": 700, "ShearModulusXZ": 650, "ShearModulusYZ": 35}}},
"assign": {"Plate": "Laminate", "Tube": "Laminate"},
"orientations": {"Plate": {"X": {"x": 1, "y": 1}, "Y": {"z": 1}},
                 "Tube": {"X": {"z": 1}, "center": {"x": 0, "y": 0, "z": 0}}}
```

X, Y and Z are the material's own. PoissonRatioXY is how much it narrows along Y when pulled along X.

`"orientations"` says how those are turned in a group of solids: which way `X` points in the model, and `Y`, made square to
it; or, with a `center` in place of `Y`, Y points straight out from the line through that point along X, as in a
wound tube. All of it is optional. A group that is not named there has the model's x, y and z; `X` or `Y` alone puts the
other along the model's axis most square to it. The deck, the job's log and the results say it where the model's were taken
because nobody said. One material may be turned differently in each group.

Refused, as contradicting themselves: some of the nine without the rest; one beside YoungsModulus or PoissonRatio
in `"values"`; a modulus not above 0; ratios no material can have (each below the root of its two moduli's ratio, and
the three together such that it pushes back when pressed from all sides), which most often are a ratio read the other
way round, YX for XY; a plastic curve, a hyperfoam or Johnson-Cook beside them; `X` and `Y` the same way. A card that
gives both kinds is taken by direction; values typed in the study go before a card's of the other kind.

Solved by CalculiX (`*ELASTIC, TYPE=ENGINEERING CONSTANTS` and `*ORIENTATION`) in static, buckling and frequency steps
and those made of modes. Not checked yet and refused: thermal stress and an impact. Stresses and strains are along the
model's x, y and z, as for any other material; a step whose `output` has `stress in material axes` also gives the stress
along the material's own (results-v1).

**Limits** (added 2026-12-30): how much a material takes, in the study's units of stress, each if you like. Without them
nothing in this section concerns a study.

```json
"Laminate": {"values": {}, "limits": {"X": {"tension": 80, "compression": 40}, "Y": {"tension": 3}, "XY": 6}}
```

X, Y and Z are the material's own (`"orientations"`, above, turns them); XY, XZ and YZ are shear, the same either way.
A compression is given without a sign. After a static or thermal stress step, each stress in the material's axes is held
against its own limit, the maximum stress criterion: the results have the largest share at each point
(results-v1), and say for each part how near it comes, to which limit and where, and which limits are not given and so
not looked at. A limit on the compression is never guessed from the tension's. No value is given at points where two
materials meet, for CalculiX gives one averaged stress for both. Limits change nothing in the solve. Other steps and
solvers hold nothing against them, and say so.

**Shrinkage** (added 2027-01-01): how much shorter a material would be were it free, as parts of its length along its own
X, Y and Z (`"orientations"` turns them; with a `center`, Y is out from the line and Z round it). Optional, as is each of the three.

```json
"Skin": {"values": {"YoungsModulus": 4000, "PoissonRatio": 0.35}, "shrinkage": {"X": 0.01, "Y": 0.004}}
```

A plastic film frozen while stretched, a skin that set before its core, a layer that dried: what holds such a layer back,
the other layers or the supports, is stress in the part before any load, and a film with unlike sides curls. Below 0 it swells.
The first step brings it in, straight from none to all of it, together with that step's loads; a first step with no loads shows
what it does alone. Large displacements are then on unless the step says otherwise. Solved by CalculiX as a thermal expansion
over one degree, in static steps; refused in others, and where a file gives the part's values place by place.

**Swelling** (added 2027-01-01): how a gel or a tissue takes up water. Charges fixed in its solid draw salt water in from
the bath around it, until the solid's own stress holds against it (Donnan's equilibrium). Optional.

```json
"Gel": {"values": {"YoungsModulus": 0.5, "PoissonRatio": 0.2},
        "swelling": {"fixed charge": 200, "water": 0.8, "bath": 300, "temperature": 310.15}}
```

`fixed charge` is per volume of the water in it and `bath` all the ions around it, both signs together, in mol/m3 (the same
as mmol per liter) in either unit system; `water` is the water's share of the volume; all of them before it swells.
`temperature` is in kelvin, 293.15 when left out. The water settles first, over a time of its own before the first step, so
the results show it swollen and unloaded (time 1); the steps follow. The stress given is the whole one, the solid's less the
water's pressure. Solved by FEBio, in static steps ([docs/febio.md](../febio.md)); not beside `shrinkage`.

**Law** (added 2027-01-01): `"law": "neo-Hookean"` for a solid that answers large strains as rubber and soft tissue do,
by the same Young's modulus and Poisson's ratio. Left out, stress and strain stay on a straight line (St. Venant-Kirchhoff),
which softens where it is pressed hard. Where strains are small the two agree. Solved by FEBio.

**Place by place** (added 2026-12-29, reworked the same day): `"mapped"` gives a group of solids a file of values that
differ through it: a density, directions, or both. Any program may have made it.

```json
"mapped": {"Plate": {"file": "inputs/plate.vti", "length": "mm",
                     "density": "rho", "density unit": "kg/m^3",
                     "X": "direction", "Y": ["Dir2 X", "Dir2 Y", "Dir2 Z"]}}
```

`file` is a VTK file of voxels (`.vti`) or of cells (`.vtu`), and lies where the part does. `length` is what its lengths
are in (mm, m or um), which such a file does not say. `density` names its array for the density, with the unit (kg/m^3,
g/cm^3 or t/mm^3). `X` and `Y` name those for the directions of the material's own X and Y: one array of three numbers,
or three of one. Any of the three may be given alone; an axis the file does not give is the group's own (`"orientations"`,
or the model's), made square to the one it does. An array may be of the cells or of the points.

Each element of the mesh takes the mean of what the file has at points spread evenly through it, more of them the
finer the file is. The mean of a direction is of the line it lies on, whichever way along it an arrow points. A place without
a value (NaN, a direction of no length) counts for nothing; an element with no value at all takes the material's own density or
the group's own axes, and the run says how many did. Elements that lie outside the file stop the job. The values go
into the job on its mesh, as `mapped X`, `mapped Y` and `mapped density` (toolkits-v1), and come back beside the results.

`"orientations"` and `"mapped"` name the group the material is given to (`"assign"`). For another group of the same solids they would do
nothing, so the solve is refused and the right group named (2026-12-30).

What a file gives and the material does not go by is said and not refused: directions change nothing for a material
that is the same in all of them, and a density changes only the weight, unless the material has a table against it.

Solved by CalculiX in static, buckling and frequency steps and those made of modes: the directions by
`*DISTRIBUTION`, one to an element; the density in groups 1 % wide, each a material. Refused elsewhere, by name.

**By density** (added 2026-12-29): `"by density"` gives a value of the stiffness by a table against density, both in the
study's units:

```json
"materials": {"Foam": {"values": {"YoungsModulus": 900, "PoissonRatio": 0.3, "Density": 3.5e-10},
                       "by density": {"YoungsModulus": [[3e-10, 700], [4e-10, 1200], [6e-10, 2600]]}}}
```

Two rows or more, the densities rising; straight between the rows, and held beyond both ends. YoungsModulus and
PoissonRatio, or any of the nine; a value without a table is the material's own at every density. It is used where a
file gives the density place by place; elsewhere the material's own values are taken, and the run says so. FreeCAD's cards have
nothing for this, so it is in the study beside the card. Refused beside a plastic curve, a hyperfoam, Johnson-Cook, a tearing
law or a ceramic.

**Foams** (added 2026-11-27, David choosing the shape): a hyperfoam is
given by its terms, 1 to 3, in the study's units, with no elastic values
and no plastic block (a density may be given, from the study or a card):

```json
"Foam": {"hyperfoam": [{"mu": 0.164, "alpha": 8.88, "nu": 0.1}]}
```

Each term adds 2 mu / alpha^2 (l1^alpha + l2^alpha + l3^alpha - 3 +
(J^(-alpha beta) - 1) / beta), beta = nu / (1 - 2 nu), to the strain
energy: ccx's `*HYPERFOAM`, as Abaqus's. Read and refused by name: not 1
to 3 terms, a term without mu, alpha or nu, alpha 0 (it divides), nu not
above -1 and below 0.5, the mu adding up to 0 or less (their sum is the
foam's initial shear modulus), and a Young's modulus, Poisson's ratio or
plastic block beside the terms. A step with a foam has large
displacements; one turning them off is refused, as ccx turns them on
regardless.

**Fitted to a test** (added 2026-12-26): terms fitted to a measured curve say so, `"fitted to": {"file":
"inputs/foam.csv", "how": "2 terms, within 1.2 % in the mean, ...", "pressed by": 0.6, "pulled by": 0}`,
beside `"hyperfoam"`: the curve as it was measured, kept in the study, how well the terms follow it, and how
far the test went, as parts of 1. A solve that goes further says so in its notes. The deck says both. A
term changed afterwards takes it away. The terms themselves are what is solved with. See
[docs/foams.md](../foams.md).

ccx 2.23's `*HYPERFOAM, N=1` has no stiffness (its foam stress is
computed only for N=2 and N=3), so one term is written to ccx as N=2
with a second term of mu 0, and the deck says so
(`tests/fixtures/calculix/box-foam/README.md`).

**Johnson-Cook** (added 2026-12-25), for a metal struck fast, in place of `plastic` and only
in an impact step (4.15): `"johnson cook": {"A": 792, "B": 510, "n": 0.26, "C": 0.014,
"reference rate": 1}`, A and B in the study's stress, the rate per second (1 if absent). It yields at
(A + B strain^n) (1 + C ln(rate / reference rate)); slower than the reference rate, ccx
takes 1 + C (rate / reference rate - 1) for the second factor. A and n above 0, B and C 0 or above.

**Tearing** (added 2026-12-26), beside `plastic` or `johnson cook`, by Johnson and Cook's second law (1985):
`"tearing": {"D1": 0.05, "D2": 3.44, "D3": -2.12, "D4": 0.002, "reference rate": 1}`. Each bit of
plastic strain uses up its share of (D1 + D2 exp(D3 triaxiality)) (1 + D4 ln(rate / reference rate)),
the triaxiality being the mean stress over the von Mises stress (1/3 in a pulled bar), and
at a whole one the metal tears. D1 and D2 are needed; D3 and D4 are 0 if absent, the reference
rate `johnson cook`'s, or 1. **D3 is as the 1985 paper prints it, below 0 for most metals**; ccx's and Abaqus' decks
carry it with the other sign, and the deck writer turns it. Refused: another key (D5, by temperature,
too: no warming is followed), D4 below 0, and a law by which a pulled bar tears at a strain of 0 or less.
In an impact step (4.15) elements that tear are taken out; a static step tells how near to
tearing it comes and takes nothing out; other steps leave the law out.

### 4.4 Assigning materials

`"assign"` gives each group of solids its material. Every solid has
exactly one; an unassigned solid, or one assigned twice, is refused,
naming it. Version 1 has solid sections only (no shells or beams).

### 4.5 Analysis steps

An ordered list, one CalculiX `*STEP` each. Version 1:

| field | meaning |
|---|---|
| `name` | for people and for the results |
| `kind` | `static`; `heat` and `thermal stress` (added 2026-12-23): 4.11; `buckle` (added 2026-11-27): linear buckling, below; `flow` (added 2026-12-13): steady flow, 4.10; `frequency` (added 2026-12-22): natural frequencies, below; `frequency response` (added 2026-12-25): 4.12; `response over time` (added 2026-12-25): 4.13 |
| `modes` | a buckling step's number of buckling factors and mode shapes, a whole number, 1 or more; 1 if absent. A frequency step's number of lowest frequencies and mode shapes; 10 if absent. A frequency response's: 4.12; a response over time's: 4.13 |
| `preload` | a buckling or a frequency step's: true takes the loads of the steps before it as a preload (ccx's `*STEP, PERTURBATION`), a buckling step's factors then on top of them; not on the first step; absent: false (added 2026-11-27) |
| `nonlinear geometry` | large displacements (`NLGEOM`); off by default, on when a plastic material is used |
| `increments` | `initial`, `period`, `min`, `max`, times; absent: the solver's defaults |
| `loads`, `supports` | added in this step (4.6) |
| `output` | `displacement`, `reaction`, `stress`, `strain`, `plastic strain`, `stress by layer` (a film's, on both sides of each of its layers and between them: below; added 2027-01-01), `stress in material axes` (GridForge's, from ccx's stress: By direction, 4.3; added 2026-12-29), `stress error` (ccx's estimate of the stress error at each node, in percent; added 2026-12-10). a mesh step can be sized by it (2.1). Linear tetrahedra give none: ccx estimates 0 for them, `contact` (the gap and pressure at the dependent side's nodes, 4.9; only with contact) |
| `raw` | keyword lines given by hand, written into this step unchanged and marked in the deck as such (the roadmap's passthrough) |

A word that this specification does not have is refused, in a step and
everywhere else in the set-up and in a mesh step's parameters (added
2026-12-26: `support` for `supports` left the part without supports), and so
is a value of another kind, as a force given as a number. So is a list
(`loads`, `supports`, ...) written without its brackets: such a load was
dropped without a word before 2026-12-23.

What a step changes **stays** for the following steps, as in CalculiX,
unless the step says `"replace": true` (ccx's `OP=NEW`). A force on
another group that shares nodes with an earlier step's adds to it there
(ccx alone would replace it, so the deck writes the sum); a force on the
same group given again replaces the earlier one.
A replacing step ends what earlier steps set (their loads and their
supports); the supports from the start hold in every step, replacing or
not. In ccx 2.23 `*BOUNDARY, OP=NEW` drops the start's supports too, and
OP=NEW is read only on a step's first card of each kind, so a replacing
step is written with `*BOUNDARY`, `*CLOAD` and `*DLOAD`, each with
`OP=NEW` and empty if need be, and the start's supports again
(`tests/fixtures/calculix/box-replace`).

**Stress by layer** (`"output": [..., "stress by layer"]`, added 2027-01-01), for a part meshed as a film (the mesh step's
`film`). CalculiX gives a node one stress, averaged over what meets there, so between a skin and a core it is neither's.
Asked for this, a static or thermal stress step gives the stress at both sides of every prism, each layer's its own, in the
film's own axes: X and Y along it (the material's own, laid in the film), THROUGH across it, turning with the film as it
bends. Along the film it is CalculiX's, from the points inside each prism. Through it, the two shears and the pull that would
part the layers are what balances the stress along the film, as laminate theory has it, begun from a side with no load or
support on it; they are not given where neither side is free. Within about a thickness of a free rim unlike layers pull at each other harder than
that theory knows. The notes say the most and the least of each layer, and what the border between two layers carries.

A **buckling** step (`"kind": "buckle"`, ccx's `*BUCKLE`) finds the
factors its own loads are multiplied by to buckle, lowest first, and the
shape of each mode. What was checked in ccx 2.23 (the column of
`fixtures/calculix/column-buckle`): the supports hold in it as in any
step; the loads of the steps before it are neither scaled nor a preload
(a 1000 N static step before it left the factor for its own 1 N as it
was); after it, ccx keeps its loads and drops the earlier ones, which is
not what "what a step changes stays" would say, so a buckling step is
the last step. It needs a load (refused when the deck is written, so the
step can be added first and loaded after); it takes no increments, no large
displacements and no `replace`; its materials are elastic (a plastic
material or a hyperfoam is refused: not checked yet), and nothing is in
contact (refused: ccx leaves contact out of it, and the factors mean
nothing). Its results are
the static solution under its load, then each mode, its time the
buckling factor (the .frd's ICTYPE 4). With `"preload": true` the loads
before it stand in it as a preload, and its factors are what its own
load may be multiplied by on top of them
(`fixtures/calculix/column-preload`: 5000 N first, the factors 5000 less).
A factor below zero is no answer, and is told as none: not for these loads,
nor for them turned round.

A **frequency** step (`"kind": "frequency"`, ccx's `*FREQUENCY`) finds the
lowest frequencies the part rings at by itself, in Hz, and the shape of
each mode. What was checked in ccx 2.23 (`fixtures/calculix/column-frequency`):
the supports hold in it, its own and those before it; a load, in the step
or before it, leaves every frequency as it was without a preload, so the step takes none; a
support that moves a face counts as one that holds it. It is the last
step; it takes no increments, no large displacements and no `replace`.
With `"preload": true` (added 2026-12-25; not on the first step) the stress
of the loads before it stays in it (ccx's `*STEP, PERTURBATION`), and a spin's pull
turns with the part; its supports are then all given before it. Every material needs a
density. With `"from"` and `"to"` (Hz, either alone too; added 2026-12-25) only the modes in that range
are kept, out of the `modes` lowest, by the numbers they have among those; with none in it, all.
A plastic material and a hyperfoam are refused: not checked yet.
Contact and tightened bolts need its preload, for without it ccx leaves the
parts apart; mortar contact is refused, for ccx 2.23 stops at it. Its results are the modes, each one's time its frequency
(the .frd's ICTYPE 2). A mode's size is arbitrary, and so is any stress
asked of it. A part held nowhere has up to six modes near 0 Hz first, its
free movements.

### 4.6 Supports and loads

Supports, at the start (outside any step) or in a step:

| support | means | ccx |
|---|---|---|
| `"fixed": true` | no movement in x, y, z | `*BOUNDARY`, dofs 1 to 3 |
| `"displacement": {"x": 0.01}` | given movement of the named directions; the others free | `*BOUNDARY`, each dof given |
| `"symmetry": true` | no movement across the face | `*BOUNDARY` on the dof normal to it; version 1 takes faces normal to x, y or z, and refuses others by name |
| `"elastic": {"stiffness": 11.2}` | the faces rest on something that gives: the pressure (MPa) that moves them by one length (mm), across themselves; with `"stiffness along"` also the shear (MPa) that slides them by one, without it they slide freely; pushing and pulling alike, or with `"pushes only": true` the faces may lift off (large displacements are then on); from the start alone (added 2026-12-25) | a `SPRING1` at each point the faces' loads are summed at, tied to the faces by `*EQUATION` |

Loads, in a step:

| load | means | ccx |
|---|---|---|
| `"force": {"x": 1000}` | a total force on the group, spread over its faces by area | `*CLOAD` at the nodes, each node's share from the faces' element areas (with quadratic elements' midside weights), summing exactly to the total |
| `"force": {"z": -500}, "at": {"x": 130, "y": 80, "z": 0}` | the force acting through a point, on the faces or off them: they take the force and the moment it makes about their middle (added 2026-12-25). Directions not given are 0 | the same, with the moment's share added |
| `"moment": {"x": 100000}` | a moment (N mm in mm-N-s, N m in m-N-s) turning the faces about the middle of their area, by the right hand (added 2026-12-25) | `*CLOAD`: a load on the faces that grows with the distance from the axis, a x (r - c), each node's share by its shape functions |
| `"pressure": 5` | normal pressure on the group's faces, positive inward | `*DLOAD`, `Pn` on the element faces of a `*SURFACE` made from the group |
| `"gravity": {"z": -9810}` | an acceleration on solids (mm/s2 in mm-N-s) | `*DLOAD`, `GRAV`; needs density |
| `"spin": {"rpm": 3000, "axis": {"z": 1}, "at": {"x": 0, "y": 0, "z": 0}}` | solids (without a group, every one) turning at a steady speed about the axis through `at`, seen turning with them: the pull outward, none of speeding up (added 2026-12-25). One spin a solid; a later step's takes the place of the group's earlier one. Not in buckling, frequency or response steps | `*DLOAD`, `CENTRIF` with the speed's square in rad/s; needs density. An earlier step's about another axis is set to 0, as ccx would add the two |
| `"bolt": {"force": 10000}` | each round shank of the faces tightened to a force (N), in the first step (4.14, added 2026-12-25) | `*EQUATION` across a cut of the mesh, `*CLOAD`, then `*BOUNDARY, FIXED` |

A displacement given in a step is a load in the user's words and a
`*BOUNDARY` in ccx's; the deck follows ccx, the set-up the user.

results.json's `"elastic supports"`, one each: `group`, `stiffness`, `stiffness along` where it has one, and `steps`: for each static
or thermal stress step, `step`, the `force` it gives the part at its end (N, by `x`, `y`, `z`),
`largest pressure`, `largest pull`, `share pulled` (of its area, 0 to 1), and for one that only
pushes `share lifted off`. See
[docs/elastic-supports.md](../elastic-supports.md).

A moment, and a force through a point, leave the faces free to change shape
(Abaqus' distributing coupling, Ansys' "deformable"; the other way, a rigid
face, is not offered). The load is the one a round shaft in torsion and a
section in bending have inside them, so it does not disturb the part near
the faces. Its nodes' forces keep their directions: with large displacements
they do not turn with the faces. A step's new force on a group replaces the
group's force, a new moment its moment; each stands without the other.

**Where a direction came from** (added 2026-11-18, David). A displacement
or a force may say how the user gave its direction in the window, so the
window can show the same choice again and people can read it:

| `"direction"` | means |
|---|---|
| `"+x"`, `"-x"`, ..., `"-z"` | along an axis |
| `"outward normal of face 6"`, `"inward normal of face 6"` | the face's normal when the load was made, out of the solid or into it |
| `"along edge 14"`, `"against edge 14"` | the edge's line when the load was made, from its first vertex to its last, or the other way |
| absent | given by components |

```json
{"group": "Pulled grip", "displacement": {"z": 2}, "direction": "+z"}
```

The numbers stay the record; the solver never reads `"direction"`. A
direction taken from the geometry does not follow the geometry when it
changes (ANSYS's help says the same of its own; see
`docs/survey/loads-and-supports.md`): it is measured once, and the
numbers keep it. One along an axis is checked against the numbers when
the study is read (`"+z"` with a force in x, or with a negative z, is
refused); a face's or an edge's needs the geometry, and is measured where
the window makes it. When the numbers are edited, the direction is kept
while it still holds (the same line, turned round if the numbers were),
and taken out otherwise. A movement along a direction off x, y and z needs
a local system, which version 1 does not write: the window says so and
asks for components.

### 4.7 What reaches the solve step

The solve step's job folder (toolkits-v1, section 4) gets the mesh
(`mesh/mesh.vtu`, its sets by group name) and `job.json` with the set-up
resolved: units, plain numbers, materials with their values, sets named.
The CalculiX toolkit's adapter writes the deck from it: the mesh part by
`*INCLUDE` (`calculix/InpWriter`, written), then materials, sections,
supports and steps.

**By finite volumes** (added 2026-12-12): a solve step `"by": {"toolkit":
"openfoam"}` gets the same job folder; its adapter (`gf-openfoam`) makes the
mesh's polyhedral dual (linear tetrahedra only) and solves the set-up
with OpenFOAM®'s solid solver (`solidDisplacement`), and gives the
solution back as node values on the job's mesh, with its sets: each
cell's value carried to its node by the cell's least-squares gradient,
said in the results' provenance, and the reactions at the held nodes
("reaction", N, as CalculiX's). It takes one static step, one linear
elastic material, supports fixed, by symmetry or moved along a flat
face's normal (one direction, the face square to it), and loads as a
force (an even traction over the group's area), a pressure or a
displacement in all three directions or along such a normal; anything
else is refused by name before OpenFOAM runs.

### 4.8 The first test

The set-up above, with the box and Steel-Generic's values replaced by
`E = 210000`, `nu = 0.3`, must give a deck that ccx solves as
`fixtures/calculix/box-gfmesh/tension.inp` did: the same displacements,
stresses and the 126000 N reaction. (Not the same text: the hand deck
names faces by number; the written one by group.)

### 4.9 Contact (added 2026-11-27)

Two groups of faces that may touch, under `"contact"`: a list of pairs,
each written as ccx's face-to-face penalty contact (`*CONTACT PAIR,
TYPE=SURFACE TO SURFACE`).

```json
"contact": [
  {"between": ["Left contact", "Right contact"], "stiffness": 210000,
   "friction": 0.2, "stick slope": 1000}
]
```

| field | meaning |
|---|---|
| `between` | two groups of faces, the dependent (ccx's slave) first; for face to face ccx says the order does not matter |
| `stiffness` | the contact pressure per length the faces have gone into each other (MPa/mm in mm-N-s): ccx's linear pressure-overclosure, truly bilinear for face to face (no pressure while apart). ccx advises 5 to 50 times Young's modulus; stiffer is nearer hard contact and harder to solve. Required, above 0 |
| `friction` | the friction coefficient, above 0; absent: frictionless (no `*FRICTION`) |
| `stick slope` | the shear stress per length of slip while sticking, above 0, only with friction or tied; absent: half the first material's Young's modulus, ccx 2.23's own, written into the deck since 2.24 takes none (https://github.com/Dhondtguido/CalculiX/issues/359) |
| `method` | `face to face` (absent: ccx's face-to-face penalty contact, `TYPE=SURFACE TO SURFACE`) or `mortar` (`TYPE=MORTAR`): with no `stiffness`, hard, none going into the other (no `*SURFACE BEHAVIOR`, as the manual has it); with one, linear as face to face. Mortar takes no `friction` (not checked yet) and is not `tied` (ccx ties face to face only). Every pair of a set-up has the same method: ccx takes one kind of contact in a deck (added 2026-11-27) |
| `tied` | true: the faces held together, pulled as well as pushed (ccx's `PRESSURE-OVERCLOSURE=TIED`, face to face only): needs `stick slope`, takes no `friction`; absent: false (added 2026-11-27) |
| `conductance` | (added 2026-12-25) the heat passed per area and per degree between the faces (mW/(mm^2 K) in mm-N-s, W/(m^2 K) in m-N-s), above 0: ccx's `*GAP CONDUCTANCE`. Every pair of a set-up with a heat or a thermal stress step needs it (4.11); no other step uses it. With only a heat step `stiffness` may be left out, and with an impact step (4.15) |

Tied, ccx 2.23 stops without a stick slope ("a stick slope using the
*FRICTION card is mandatory") and refuses a friction coefficient of 0
(frictions.f), while the manual says the coefficient means nothing to
tied faces: the deck writes `*FRICTION` with 1 and the stick slope, and
says why (`fixtures/calculix/box-tied`: the blocks tied and pulled apart
give +210 MPa; untied, they come apart and carry nothing).

Each group becomes a `*SURFACE` of its element faces on the outside of
the mesh. Where two solids touch, the mesh joins them by default and the
face between them is inside: so with contact in the set-up the mesh keeps
touching solids **apart** (a face each, nodes of its own), unless the
mesh step says `"apart": false`, and then the deck is refused for that
group, saying so. A mesh made with `"apart": true` beforehand numbers the
faces as contact will need them, which is how groups for contact are
picked in the window.

The step output `contact` asks ccx for the contact results (`*CONTACT
FILE`, `CDIS, CSTR`): at the dependent side's nodes, the gap (COPEN,
negative where the faces have gone into each other), the slip, the
pressure (CPRESS) and the shear. A contact pair added from the window
asks every step for them; the last one taken out takes them out again.

Hard mortar contact is checked by `fixtures/calculix/box-mortar`: the
same blocks pushed through it give -0.021 E / 20 = -220.5 MPa, no spring
between them. ccx then warns that no elastic constants were given for
the interaction, which it keeps among its materials; the deck says so.

Checked by `fixtures/calculix/box-contact`: two 10 mm blocks of steel in
series with a contact between them, pushed 0.021 mm, give -210 MPa and
an overclosure of 0.001 mm, by hand.

### 4.10 Flow (added 2026-12-13)

A step of kind `flow` is the incompressible flow, steady unless it says
`over time` (below), of a fluid
through the meshed solid, which is the fluid itself: a pipe's water given
as a solid, or the fluid around a part (a mesh step's `around`, 2.1).
Laminar, or turbulent by one model, k-omega SST (added 2026-12-23).

The fluid is a material (4.3) with a `Density` and a `KinematicViscosity`
(FreeCAD's names, its Fluid model), from its card or given in the study
in the study's units (4.1): mm-N-s takes t/mm3 and mm2/s, m-N-s kg/m3
and m2/s. It is assigned to the fluid's solid as any material is (4.4).

| field | meaning |
|---|---|
| `inlets` | `[{"group": "<faces>", "speed": v}]`: the fluid comes in through these faces at a uniform speed `v` along each face's inward normal, in the study's lengths per second, above 0. Or `{"group": "<faces>", "total pressure": p}` (added 2026-12-24): it comes from still fluid at `p`, in the study's pressure, and the solve says how much; the pressure on the faces is `p` less half the density times the speed squared. Laminar flows only: a turbulent one's inlet needs its speed. With a speed, `"profile": "fully developed"` (added 2026-12-24) makes it the mean of what a long straight pipe or duct of the inlet's shape gives, 0 at the walls beside it; absent or `"uniform"`: the same over all of it. Worked out on the inlet's own faces (openfoam/InletProfile); for laminar flows, and an inlet some wall meets |
| `outlets` | `[{"group": "<faces>", "pressure": p}]`: the fluid leaves through these faces, held at the static pressure `p` (the study's pressure, absent: 0); the velocity there free (zero gradient) |
| `symmetry` | `[{"group": "<faces>"}]`: planes of symmetry, the flow sliding along them |
| `iterations` | the most iterations of the solver; absent: 2000 |
| `turbulence` | `"k-omega SST"`: the mean flow, its turbulence by Menter's model (OpenFOAM's kOmegaSST); absent: laminar |
| `start` | a steady flow begun from another's answer on the same mesh (added 2026-12-28), as `gf-study sweep` writes it: `folder`, in the study's, with the fields `U`, `p`, `phi` and a turbulent flow's `k`, `omega`, `nut`; `from`, whose flow it is; `scale`, what its speeds are multiplied by; `sha256`, of the fields. A solve is refused where the files are not those. Absent: from still fluid |

**Over time** (added 2026-12-24). `"over time": {"duration": 10, "time
step": 0.05}` makes it a flow over time, laminar or turbulent (added
2026-12-24), without `iterations`:

| field | meaning |
|---|---|
| `duration` | how long, s |
| `starts from` | `"rest"`, or `"steady flow"`: the steady flow of its first moment, solved first with the inlets as they are then; absent: rest |
| `time step` | the longest step in time, s; it is shortened until a whole number of steps reaches every time kept |
| `largest Courant number` | the steps are cut so that the fluid crosses about this many cells in one at most; absent: the time step as given |
| `keep every` | the seconds between the times kept in the results; a whole number of them makes the duration, or the study is refused; absent: 20 times, or every step where there are fewer |

Its solve step asks for the kind `fluid.incompressible.transient`; a kind and
a step that do not agree are refused. The results hold a time point for each
time kept. Under `"flow"` in results.json are the values at the end, without
`converged` and `iterations`, and `"over time"`: the `duration` reached, the
`steps`, what it `started from` (and whether that steady flow converged; one
that did not is said as a warning), the `largest Courant number` there was, `in and out apart at most`
(what came in less what went out, over the largest flow), and the `table`,
`results/over-time.csv`: the pressure drop, the flow in and out and each force
at every step. Solved by backward differences in time, second order, each
step gone over until it settles (`steps not settled` counts those that did not
in 20 passes); the first step is a tenth of the rest. A pipe started from rest
is within about 1 % of Szymanski's series (docs/flow-over-time.md).

An inlet of a flow over time may vary (added 2026-12-24): beside its `speed`
or `total pressure`, `"over time": [[0, 0], [0.5, 1]]` is the share of that
value there is at each time in seconds, from 0 on, straight between them and
held after the last; with `"repeats": true` the whole is gone through again and
again, and is to end as it begins. A speed's share is never below 0. A table
measured in the study's units is given with a value of 1. On a steady flow it
is refused, and making a flow steady takes it out. A pipe under a pulsing
pressure is held to Womersley's exact flow (docs/flow-over-time.md).

What ends up repeating itself, as behind a cylinder that sheds its swirls, is
listed under `"repeats"`: its `quantity` and `unit`, the `frequency` in 1/s,
its `least`, `most` and `mean` over time, and the number of `periods` they are
taken from. Those are counted back from the end while each agrees with the last
to 1 % in length and to 3 % of the swing in height; fewer than three, and
nothing is said. What varies beside it without repeating alike, as the drag of a
turbulent wake, is listed under `"averages"` (added 2026-12-24): its `least`,
`most` and `mean` over the `periods` of another quantity, `"periods of"`; for a
force, the one that swings most on the same wall.

An inlet of a turbulent flow may also say what turbulence comes in with
the fluid; on a laminar step either is refused:

| field | meaning |
|---|---|
| `turbulence intensity` | I, the size of the swirls over the speed, above 0 and at most 1; absent: 0.05 (5 %) |
| `viscosity ratio` | the eddy viscosity over the fluid's own, above 0; absent: 10 |

From them k = 1.5 (U I)^2 and omega = k / (ratio nu). The walls take
Spalding's law, which stands in for the flow closest to the wall. It is
made for a first cell whose centre is at y+ 30 to 300. Where the inlet
varies over time, k goes with its share squared and omega with its share:
the swirls that come in keep their size (never under what a hundredth of
the speed brings). The solve says each
run's y+ (over time, what the walls saw at all the times kept), and warns where the mesh does not fit: over 300; and from 0.2 to
30, where the friction came out up to 10 % low (under 5) or 30 % high (over
it) in a straight pipe. y+ 1, the usual advice for resolving the wall, is
among them (`examples/pipe-turbulent`, with the measurements).

Every face that is neither an inlet, an outlet nor a symmetry plane is a
wall: the fluid does not slip on it (velocity 0). A face takes one of
these at most. A flow step is solved with at least one inlet and one outlet (it may be
written before them, as a buckling step before its load), and
takes no supports or loads, in it or from the start, and no contact; it
is the only step of its set-up. CalculiX refuses a flow; the solve step
asks OpenFOAM's toolkit for the kind `fluid.incompressible.steady`.

What the solve gives back, at the mesh's nodes: `velocity` (the study's
lengths per second; 0 on the walls, as their condition says), `speed`
(its size) and `pressure` (the static pressure in the study's pressure
units: OpenFOAM's incompressible solvers work with the pressure over the
density, which GridForge multiplies back by the fluid's density and
says so). In results.json, under `"flow"`: the pressure drop from the
inlets to the outlets (each the area-weighted average over all their
faces, OpenFOAM's own), the inlet and outlet pressures, the flow in and
out (the study's volume per second), whether it converged and in how
many iterations, and how much the drop moved over the last tenth of
them; `"driven by pressure"`, whether an inlet was given its total pressure;
and `"forces"` (added 2026-12-22), the force of the fluid on each
group whose faces are all walls, in newtons along x, y and z, with the
pressure's and the friction's parts and how much it moved likewise
(OpenFOAM's `forces`, at the fluid's density). A turbulent flow's also
has `"turbulence"`, the model, and `"y+"`, for each wall patch the least,
the most and the average.

Converged means: OpenFOAM's SIMPLE loop stopped on its residual control
(the initial residuals of the pressure under 1e-5 and of each velocity
component under 1e-6; a turbulent flow's velocity under 1e-3, and k and omega
under 1e-4) before `iterations` ran out. A turbulent flow that ran out of them
has settled all the same, and is said to have, when after 100 iterations or
more each of these is within ten times its limit (k and omega too since
2026-12-26) and the pressure drop and the forces moved by 0.1 % or less over
the last tenth of them. Any other solve that runs out
of iterations is kept and shown, said to be not converged, in its log,
its notes and results.json.

How it is solved (openfoam/FlowCase): OpenFOAM's incompressibleFluid
module, steady (SIMPLE, consistent), on the mesh's polyhedral dual; an
inlet's speed as flowRateInletVelocity's meanVelocity, the pressure free
there; an outlet's pressure fixed, the velocity free; walls noSlip.
Convection by linearUpwind, its gradient by least squares (on the dual's
cells Gauss's gradient put the pipe's pressure gradient 1.4 % over
Hagen-Poiseuille; least squares 0.3 % under: `examples/pipe-flow`).

The first test (`examples/pipe-flow`): water at 10 mm/s in a 10 mm
bore, Re 99.5; where the flow is developed, its pressure gradient within
0.3 % of Hagen-Poiseuille's and its centre speed within 0.5 % of 2U, at
1, 0.7 and 0.5 mm. The second (`examples/sphere-flow`, added 2026-12-22):
water past a sphere at Re 100, its drag within 2 % of Schiller and
Naumann's correlation, with wall layers and without.

### 4.11 Heat and thermal stress (added 2026-12-23)

Two step kinds, each the only step of its set-up:

- `"heat"`: the temperatures, steady (ccx's `*HEAT TRANSFER, STEADY STATE`)
  or over time (below).
  It takes heat's loads only; supports from the start are left out.
- `"thermal stress"`: those temperatures, then the stress their expansion
  causes (`*UNCOUPLED TEMPERATURE-DISPLACEMENT, STEADY STATE`). It takes
  the loads and supports of 4.6 too.

**Over time** (added 2026-12-24): `"over time": {"duration": 600, "time step":
5, "keep every": 60}`, in seconds, as a flow's (4.10): how long, the longest
step, and the time between the results kept, a whole number of them (absent:
twenty, or as many as there are steps). The part begins at its start
temperature throughout, or, with `"starts from": "steady heat"` (absent: `"start
temperature"`), at the steady state of its loads' first moment, solved first as a
step of its own and not kept; and every load is on from the first moment. Without
STEADY STATE, ccx's steps are backward differences; the first is a tenth of
the longest, and the times kept are met exactly (`*TIME POINTS`). Every
material in use needs `Density` and `SpecificHeat` too. No face has to be held
at a temperature: heat put in is enough. The stress is worked out at each step
from its temperatures, at rest: no inertia. `results/over-time.csv` has a row
to each time kept: `hottest K`, `coldest K`, `average K` (over the volume),
`heat in at GROUP mW` for each held face, and, where there are any, `largest
displacement mm` and `largest von Mises stress MPa`. In results.json under
`"heat"`, `"over time"`: `"duration"`, `"started from"`, `"steps"`, `"table"` and `"extremes"`,
the least and the most of each among the times kept, when, and `"at the end"`;
`"held"` is then the last moment's. A largest value between two times kept is
not seen: keep more of them where it matters. ccx's heat in at a held face
leaves out what warms the face's own nodes in the first instant. If a part
gets colder, or hotter, than anything that could make it so, by over a
hundredth of the span, a note says the mesh is too coarse for the change.

**Loads that change over time** (added 2026-12-24): in a step over time, each
value of heat's loads may be a table instead of a number, `[[0, 293.15], [60,
393.15]]`: a time in seconds and the value itself then, straight between them and
held after the last. That is `"temperature"`, `"heat flux"`, `"heat source"` or
its `"power"`, and a film's `"coefficient"`, which may be 0 for a while, and
`"temperature"`, either or both, and radiation's `"temperature"`. `"repeats": true` beside it goes through the
whole again and again; it is then to end as it begins. Written as `*AMPLITUDE`
of the values on a load of 1. A value that rises and falls back within one time
step is refused, for ccx could step over it. Forces and supports stay as they
are throughout. Made steady again in the window, a table becomes its largest
value.

**Temperatures are in kelvin in every file** and in degrees Celsius in the
window. `"start temperature"`, of the step, is the
part's before, where it is free of thermal stress; 293.15 if absent.

| load | means | ccx |
|---|---|---|
| `"temperature": 393.15` | the group's faces held at it; a face in one such load only | `*BOUNDARY`, degree of freedom 11 |
| `"heat flux": 5` | heat into the group's faces, per area (mW/mm2 or W/m2); negative: out | `*DFLUX`, `Sn` |
| `"film": {"coefficient": 1, "temperature": 293.15}` | a fluid moving past the faces: the coefficient times the difference to its temperature (mW/(mm2 K), 1 of them 1000 W/(m2 K); or W/(m2 K)) | `*FILM`, `Fn` |
| `"radiation": {"emissivity": 0.8, "temperature": 293.15}` | (added 2026-12-24) heat radiated between the faces and what is around them, all of it at one temperature: emissivity (above 0, up to 1) times the Stefan-Boltzmann constant times the difference of the fourth powers. A face may have a film too | `*RADIATE`, `Rn`, and `*PHYSICAL CONSTANTS` |
| `"radiation": {"emissivity": 0.8, "cavity": "Oven"}` | (added 2026-12-25) heat radiated between the faces and all others whose radiation names the same cavity, by what they see of each other. Without `"temperature"` the cavity is closed: its faces see only each other. With it the cavity is open, and what they see past each other is at that one temperature, which may not be a table. All faces of a cavity are given alike in this. It has to be whole, not cut at a plane of symmetry | `*RADIATE, CAVITY`, `RnCR`, and `*VIEWFACTOR, READ`: ccx's own view factors, fitted (docs/heat.md) |
| `"heat source": 0.1` | heat made in the group's solids, or in every solid without a group, per volume (mW/mm3 or W/m3) | `*DFLUX`, `BF` |
| `"heat source": {"power": 5000}` | the same, given as the heat they make in all (mW or W); spread evenly over their volume in the mesh, which the deck's comments say | `*DFLUX`, `BF` |

A face with none of these is insulated. Every material in use needs
`ThermalConductivity`; for a thermal stress step `ThermalExpansionCoefficient`
too (*EXPANSION, ZERO at the start temperature). Outputs: `temperature` (NT),
`heat flux` (HFL), `heat flow` (RFL: the heat each held node gives the part).
In results.json, under `"heat"`: `"held"`, each face held at a temperature with
the heat it gives the part (below 0: takes), in `"unit"` (mW or W): ccx's
RFL over the face's nodes, less the heat that sources, fluxes, films
and radiation put in at those nodes. A node two of them share is counted with the first. The Job log says the same.

What each group gives or takes in its cavity is in results.json's `"cavities"`, beside the held faces, unless a node of it is
held at a temperature; a held face that is in a cavity counts what it radiates there.

Refused by name: no temperature, film or radiation in a steady step (a closed cavity sets no level either; ccx
2.23 climbs to 6e11 degrees and stops); a contact pair without a conductance; a plastic material or a
hyperfoam, large displacements, not checked yet; a cavity closed in one group and
open in another; more than 15000 element faces in cavities.

**Across a contact** (added 2026-12-25): a pair (4.9) passes heat by its
`conductance`. A heat step writes every pair tied, whatever else it says, as
ccx passes none where faces free to part are not into each other; a thermal
stress step refuses a pair that is not tied. results.json's `"contacts"`: `from`
and `to`, `heat` between them, the mean `difference K`, `across` (how much of the
dependent faces has the others across from it, 0 to 1) and the `widest gap`.
A heat step takes no `contact` output.

A steady heat step with radiation and nothing held starts its search at the
one temperature at which the part would balance, not at `"start temperature"`,
which has no part in a steady answer; the deck says so.

Checked by hand: `fixtures/calculix/column-heat`, `column-thermal-stress`,
`column-warming`, `column-warming-stress`, `column-ramped`,
`column-pulsed`, `column-cooling`, `column-settled`, `column-radiating`,
`column-dimming`, `column-heat-table` and `column-stress-table`.

### 4.12 Frequency response (added 2026-12-25)

A step of kind `"frequency response"`: how far the part swings, and its stress, when
its loads come and go as a sine at each frequency of a range (ccx's `*FREQUENCY,
STORAGE=YES`, then `*STEADY STATE DYNAMICS` with `*MODAL DAMPING`). The last step of its
set-up; static steps may come before it, and it then has `"preload": true` and is about the part
as their loads leave it, its results the swing alone.

| field | meaning |
|---|---|
| `from`, `to` | the range, Hz, both above 0, `to` the higher |
| `damping` | of every mode, as a share of critical, above 0 and below 1; or `{"mass": 20, "stiffness": 1e-5}`, 1/s and s (added 2026-12-26): a mode at w (2 pi times its frequency) is then damped by mass / (2 w) + stiffness w / 2 of critical. Needed |
| `damping by mode` | rows of a mode, counted from 1, and its own damping in place of that: `[[3, 0.05]]` |
| `modes` | how many of the lowest modes it is made of; 20 if absent |
| `points` | the frequencies from one natural frequency to the next, both counted, closing up towards each; 3 to 1000; 10 if absent |
| `loads` | `force`, `moment`, `pressure`, `gravity` or `"unbalance": {"x": 5}` (a mass off an axis, going round with the frequency about it by the right hand: the mass times how far off it is, g mm in either unit system, pulling at the group's faces; about x it starts at y, about y at z, about z at x), each the most it reaches, in step with each other but for `"lags by": 90` (degrees) beside one: how far it comes behind a load without it. `"over frequency": [[20, 1], [500, 0.2]]` beside one but an unbalance: its share at each frequency, Hz, rising, straight between and held beyond both ends. `gravity` is the acceleration of what the part stands on, the movement then told against that. `"random": [[20, 0.01], [80, 0.04]]` beside gravity (added 2026-12-26): what it stands on shaken at random along it, as Hz, rising, and g2/Hz, above 0; straight between on scales of tens, nothing outside, within `from` and `to`. The step's only load, on every solid, without `lags by` or `over frequency`; gravity's direction counts then, and its size only for the single frequencies' results |
| `supports` | hold still; one that moves is refused |
| `output` | `displacement`, `stress`, `reaction` (added 2026-12-26: a column `force in Root N` for each group held, the most in the cycle) |

No `increments`, `nonlinear geometry` or `replace`. Every material needs a density.
`damping by mode` is refused beside a damping by mass and stiffness, which says it for every mode.
Contact and bolts need the static step before it, stay as it leaves them, and need a ccx with
GridForge's repairs (`ccx -v` says so); the adapter refuses another. Refused: mortar contact, plastic
materials, hyperfoams. A part held by nothing is taken (added 2026-12-26), but not with gravity, a preload or
a damping by mass.

Each frequency is a time point, its time the frequency in Hz. ccx's two halves of the
cycle (`DISP`, `DISPI`, `STRESS`, `STRESSI`: at `DISP cos - DISPI sin`) are kept, and
GridForge adds `largest displacement in the cycle (derived)`, `largest von Mises stress in
the cycle (derived)` and `displacement furthest out (derived)`, the shape at the moment
the point that moves most is furthest out. `results/over-frequency.csv`: a row a
frequency, `frequency Hz`, `largest displacement mm`, `largest von Mises stress MPa` (m and
Pa in m-N-s), a `force in GROUP N` for each support with `reaction` asked for,
`force passed on with damping N` where one is elastic, and `largest acceleration g` (the last three added 2026-12-26). results.json's `"response"`: `from`, `to`, `damping` (and `damping by mode` where given), `natural frequencies` (Hz,
all found), `peaks` (`quantity`, `unit`, `most`, and the frequency it is `at`) and `table`.
A note is made when the modes do not reach one and a half times `to`.

With `random`, one more time point follows the frequencies, named `random, 1 sigma`, with
`displacement, 1 sigma (derived)`, `von Mises stress, 1 sigma (derived)` (Segalman's) and
`acceleration, 1 sigma, g (derived)`: root mean squares at each node. The largest of each are
results.json's `"response"`'s `"random, 1 sigma"`, with the floor's own as `floor g`.

### 4.13 Response over time (added 2026-12-25)

A step of kind `"response over time"`: how the part swings from rest, and its stress, when
its loads come and go as their tables say (ccx's `*FREQUENCY, STORAGE=YES`, then `*MODAL
DYNAMIC` with `*MODAL DAMPING`). The last step of its
set-up; static steps may come before it, and it then has `"preload": true` and is about the part
as their loads leave it, its results the swing alone. Linear: small movements, and
contact as it was.

| field | meaning |
|---|---|
| `over time` | `duration`, `time step` (the longest) and `keep every`, in seconds, as 4.10's; needed. The steps are made shorter where need be, a whole number of them between the times kept |
| `damping` | of every mode, as a share of critical, from 0 to below 1, or by `mass` and `stiffness` as 4.12's; needed |
| `damping by mode` | rows of a mode, counted from 1, and its own damping in place of that: `[[3, 0.05]]` |
| `modes` | how many of the lowest modes it is made of; 20 if absent |
| `loads` | `force`, `pressure` or `gravity` (the acceleration of what the part stands on, the movement then told against that) |
| `supports` | hold still; one that moves is refused |
| `output` | `displacement`, `stress`, `reaction` (added 2026-12-26: a column `force in Root N` for each group held, how much at each time) |

`"moving": [{"group": "Beam", "velocity": {"y": 500}}]`, as 4.15's (added 2026-12-26): solids that already
move as the step starts, in lengths per second; with it no load is needed.

A load may have `"over time": [[0, 0], [0.005, 1], [0.01, 0]]`: the share of it at each
time in seconds, the first at 0, straight between them and held after the last; below 0
is the other way. `"repeats": true` goes through it again and again. Without, all of it
acts at once and stays. A table that turns and is back within one time step is refused.
In any other kind of step a load's `over time` is refused.

No `increments`, `nonlinear geometry` or `replace`. Every material needs a density.
Contact and bolts need the static step before it, stay as it leaves them, and need a ccx with
GridForge's repairs (`ccx -v` says so); the adapter refuses another. Refused: mortar contact, plastic
materials, hyperfoams. A part held by nothing is taken (added 2026-12-26), but not with gravity, a preload or
a damping by mass.

Where loads with different tables meet at a node or on a face, the deck has one table of
their sum. `results/over-time.csv`: a row a time kept, `time s`, `largest displacement mm`,
`largest von Mises stress MPa` (m and Pa in m-N-s). results.json's `"response"`: `over time`
(`duration`, the `time step` taken, `keep every`), `damping` (and `damping by mode` where given), `natural frequencies` (Hz, all
found), `peaks` (`quantity`, `unit`, `most`, and the time it is `at`) and `table`. A note is
made when fewer than ten times are kept to the slowest swing, and when the part has moved
furthest at the end.

### 4.14 Bolts (added 2026-12-25)

`{"group": "Shanks", "bolt": {"force": 10000}}` among the first step's loads, a static one:
each cylinder of the group's faces is a bolt's shank, tightened to the force (N, above 0).
Faces of one cylinder, as two halves, are one bolt; two along one axis that do not
overlap are two. The steps after the first hold each bolt at the length it was then drawn in to, a
step with `replace` too; every step of the set-up is static, or a frequency step, a
frequency response or a response over time with its `preload` (added 2026-12-25). The solver's mesh is cut across
each shank, halfway along, so its results have more nodes there than the mesh step's.

Refused: a face that is no cylinder, or a hole's; a shank that something is joined to
halfway along, or with fewer than two elements along it; a support or a given movement of its
nodes there, save a plane of symmetry from the start; a contact's dependent side there.

results.json's `"bolts"`, one each: `name`, `group`, `at` (the middle of its cut), `tightened
to`, and `steps`: for each, `step`, `force` at its end (N, positive pulling) and `drawn in`
(a length). See [docs/bolts.md](../bolts.md).

### 4.15 Impact (added 2026-12-25)

A step of kind `"impact"`: parts that hit each other, some already moving as it starts,
followed through their contacts (ccx's `*DYNAMIC, EXPLICIT`, large movements on). The only
step of its set-up.

| field | meaning |
|---|---|
| `over time` | `duration` and `keep every`, in seconds; the duration needed, forty times kept if not said, a thousand at the most. No `time step`: the solver finds it |
| `moving` | what moves as it starts: `[{"group": "Hammer", "velocity": {"x": 1000}}]`, a group of solids each and its velocity in lengths per second. A solid is in one of them at the most; the others stand still |
| `loads` | `force`, `moment`, `pressure`, `gravity`, each with an `over time` as 4.13's or there from the first moment |
| `output` | `displacement`, `stress`, `strain`, `contact`, `velocity` (always given) |

It needs something moving or a load, and a contact pair (4.9), whose `stiffness` may be left
out: it is then Young's modulus of the softer side over the side of an element on the
dependent faces, said in the deck. Friction is taken. A tied pair is written as `*TIE`, joined node by node
within a tenth of an element's side, and needs neither `stiffness` nor `stick slope`. An elastic support is taken, and stands in for a contact pair: a part may land on it alone. Mortar contact,
supports that move, bolts and hyperfoams are refused: not
checked. A plastic material dents for good, by its curve as measured; a metal's yielding later
when it is struck fast is in Johnson-Cook's law (4.3) alone. Every material needs a density. A material that tears (4.3) loses elements: its faces are to be
the dependent side of a contact, whose surface is then every face of all the part's elements, and a contact
between two such parts, tied faces, loads and elastic supports on one are refused: not checked. No `increments`, `nonlinear geometry`, `replace`
or `supports` of its own.

The deck has one ccx step to each time kept: ccx 2.23 passes over `*TIME POINTS` in explicit
steps. `results/over-time.csv`, a row a time kept: `time s`, `force between A and B N` for
each pair, `speed of G mm/s` for each group given a material (of all of it, by its volume),
`largest displacement mm`, `largest plastic strain %` (with a plastic material), `largest von
Mises stress MPa`, `torn from G %` (of its volume, for each part that may tear), `energy in strain mJ` (what would spring back), `energy in motion mJ` (m, Pa and J in m-N-s). results.json's `"impact"`: `contacts` (`between`, `most`
and `most at`, `from` and `to` the times kept at which they press, `times touching`, `impulse`), `parts` (`group`,
`velocity at the end`), `torn` (for each part that may tear `group`, `share %` and `elements` at the end, and `from`, the first time kept at which some
are gone), `peaks`, `table`, and without loads `energy` (`at the start`, `most`,
`at the end`, and `dents`: true where some went into plastic strain). See [docs/impact.md](../impact.md).

### 4.16 Electric field (added 2026-12-26)

A step of kind `electric field` is the static field between conductors held at
given potentials, in what fills the solids: empty space, air, an insulator. The
conductors themselves are not meshed; their surfaces are. The step is its set-up's
only one, and takes no supports, contact or loads.

```json
{"name": "Charged", "kind": "electric field",
 "potentials": [{"group": "Inner sphere", "potential": 1000}, {"group": "Outer sphere", "potential": 0}]}
```

| field | meaning |
|---|---|
| `potentials` | groups of faces and the potential each is held at, in volts whatever the study's units; at least two different ones. A face has one. Faces at different potentials may not touch (a short circuit), and lie on the outside of the mesh |

Every other face has no charge on it: the field runs along it, as at a plane of symmetry.
Each solid's material (4.3) needs a `RelativePermittivity`, 1 or above, from its card
(FreeCAD's Electromagnetic model, `b2eb5f48-74b3-4193-9fbb-948674f427f3`) or given in the
study. A card's below 1, less than empty space's, is said and left out. Every part of the mesh must be joined to
something held. Tetrahedra only.

Its solve step asks for the kind `electric.static`; openCFS solves it. The results hold
`potential` in V, `electric field` in V per the study's length, and `field strength`, its size.
results.json's `"electric"`: `energy J`; `held`, for each group its `potential V` and
`charge C`; `capacitance F`, twice the energy over the volts squared, where two different
potentials are held; and `largest`, for each material the strongest field in any one
element, `field V/m`, and where. All are of the part modeled: an eighth of a sphere has an
eighth of its capacitance. See [docs/electric-fields.md](../electric-fields.md).

### 4.17 Electric current (added 2026-12-27)

A step of kind `electric current` is the steady current through what conducts. It is the
electric field step's twin (4.16), and what holds there holds here but for this:

```json
{"name": "Carrying", "kind": "electric current",
 "potentials": [{"group": "Enters", "current": 100}, {"group": "Leaves", "potential": 0}]}
```

| field | meaning |
|---|---|
| `potentials` | groups of faces, each held at a `potential` in volts, or given a `current` in amperes, whatever the study's units: above 0 into the part, below 0 out of it. The faces of a group given its current are at one potential, which settles itself. One group may be given a current, and every other then has the same potential; without one, at least two potentials differ |

Every other face is insulated. Each solid's material needs an `ElectricalConductivity`, above 0,
in S/m in either system of units; a card gives it in S/m, kS/m or MS/m. It is taken as one
number: that a metal conducts less as it warms is not taken into account.

Its solve step asks for the kind `electric.current`; openCFS solves it. The results hold
`potential` in V, `current density` in A per the study's length squared, and `heat made`, in the
units a heat source is given in (4.11): mW/mm3 or W/m3. results.json's `"current"`: `power W`;
`held`, for each group its `potential V` and `current A` into the part; `resistance ohm`, the
volts squared over the power, where two different potentials are held; and `largest`, for each
material the largest `current density A/m2` in any one element, and where. All are of the part
modeled. See [docs/electric-currents.md](../electric-currents.md).

### 4.18 Acoustic resonance (added 2026-12-27)

A step of kind `acoustic resonance` finds the frequencies the air, or another fluid, in a
space rings at by itself, and the shape of its sound pressure at each. The solids are the
space, not what is round it. It is its study's only step:

```json
{"name": "Ringing", "kind": "acoustic resonance", "modes": 6, "openings": [{"group": "Mouth"}]}
```

| field | meaning |
|---|---|
| `modes` | how many of the lowest resonances, a whole number, 1 or more; 10 if absent |
| `openings` | groups of faces open to the air, where the sound pressure is 0. Each face in one group at most; none, a closed space |

Every other face is a rigid wall. Each solid's material needs a `SpeedOfSound`, above 0, in m/s
in either system of units; no FreeCAD card gives one. Where solids are filled with different
fluids each needs its `Density` as well; one fluid alone rings at frequencies its density is
no part of. Supports, loads, contact, `raw` and any other step are refused.

Its solve step asks for the kind `acoustic.modes`; openCFS solves it. Each resonance is a time
point, its time the frequency in Hz and its name `mode 1, 85.75 Hz`, with `sound pressure`, its
largest made 1: a shape has no size of its own. results.json's `"modes"`: each `mode` and its
`frequency`. In a space with no opening the pressure rising everywhere at once, at 0 Hz, is no
resonance and is left out. See [docs/sound.md](../sound.md).

### 4.19 Magnetic field (added 2026-12-27)

A step of kind `magnetic field` is a steady current and the magnetic field it makes in all the
solids, the air around it one of them. Its current is given as an electric current's is (4.17),
in `potentials`:

```json
{"name": "Around", "kind": "magnetic field",
 "potentials": [{"group": "Enters", "current": 100}, {"group": "Leaves", "potential": 0}]}
```

Each solid's material needs a `RelativePermeability`, above 0, a number without a unit: 1 in air
and copper, thousands in iron. A card gives it. It is taken as one number: iron that saturates
is not taken into account. A solid whose material has an `ElectricalConductivity` as well, in S/m,
conducts, and carries the current where it is joined, through others that conduct, to a group of
the potentials; one joined to none carries none. Solids that touch and conduct are one conductor.

The groups are on the outside of the mesh, on what conducts: a coil that closes on itself inside
the air is not taken yet. No field passes through the outside of the mesh, and no current through
the rest of it. The solids are to be in one piece, the air between parts meshed as well.
Supports, loads, contact, `raw` and any other step are refused.

Its solve step asks for the kind `magnetic.static`; openCFS solves it. The results hold
`magnetic flux density` in T, a vector, `flux density`, its size, and `current density` as in 4.17,
0 outside the conductor. results.json's `"magnetic"`: `energy J`; `current A`, what enters;
`inductance H`, twice the energy over the current squared, and `resistance ohm`, where two
different potentials are held; `power W`; `held`, as in 4.17; and `largest`, for each material
the largest `flux density T` at a node, on the material's own side, and where. All are of the
part modeled. See [docs/magnetic-fields.md](../magnetic-fields.md).

### 4.20 Piezoelectric ceramic (added 2026-12-27)

A step of kind `piezoelectric` is how far parts of piezoelectric ceramic, bonded to others or
alone, move under a voltage, and the voltage or the charge they give when pressed. One of kind
`piezoelectric resonance` is what they ring at.

```json
"materials": {"Active": {"ceramic": "PZT-5A"}, "Steel": {"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}},
"steps": [{"name": "Bending", "kind": "piezoelectric",
           "poling": [{"group": "Layer", "along": {"z": 1}, "direction": "outward normal of face 6"}],
           "potentials": [{"group": "Top", "potential": 100}, {"group": "Bond", "potential": 0}],
           "loads": [{"group": "Tip", "force": {"z": -1}}]}]
```

A material's `ceramic` is one of PZT-4, PZT-5A, PZT-5H and PZT-8, and stands alone: every number is
the table's (src/core/Ceramic.h, from Morgan Electro Ceramics' TP-226). Every other solid needs a
`YoungsModulus` and a `PoissonRatio`, and its `Density` for a resonance; it is linear.

| Key | What |
|---|---|
| `poling` | for each group of ceramic solids, `along`: which way it is poled, a length that does not matter; `direction` says where it came from, as a force's does (4.6). Every ceramic solid has one; no other may |
| `potentials` | the electrodes, groups of faces of the ceramic, on the outside or between two solids: `potential` in V, or `"unconnected": true`: joined to nothing, at one potential that is found and with no charge. Every piece of ceramic needs one that is held. In a resonance they are 0 or unconnected; the frequencies differ |
| `loads` | `force`, spread evenly over its faces, or `pressure`; not in a resonance |
| `modes` | a resonance's: how many, 10 if not said |

The set-up's `supports` hold the part, but for `elastic`; a step that is not a resonance needs
enough of them that the part cannot move or turn as a whole. Solids that touch are bonded. Contact,
`raw` and any other step are refused. Only ceramic has a potential: its faces that are no electrode
have no charge.

Its solve step asks for `piezoelectric.static` or `piezoelectric.modes`; openCFS solves it. The
results hold `DISP`, `potential` and `STRESS`; a resonance's shapes `DISP` and `potential`, the
furthest movement made 1. results.json's `"piezoelectric"`: `displacement m`, the largest, and
`displacement at`; `held`, each electrode's `potential V` and `charge C`, and `unconnected`;
`largest`, each material's `von Mises stress Pa` and where; and `capacitance F` between two
potentials where nothing loads it. A resonance's are in `"modes"`. See
[docs/piezoelectric.md](../piezoelectric.md).

## 5. Settled with the approval (2026-11-17)

1. Units: mm-N-s and m-N-s only in version 1 (David, 2026-11-17).
2. A displacement given in a step is shown as a load and written as
   ccx's `*BOUNDARY` (4.6).
3. `"nonlinear geometry"` turns on by itself when a plastic material is
   used, and the deck's comments say it did; a step may turn it off
   (David, 2026-11-17: automatic).
4. Files are hashed (SHA-256) when written; after that, a file whose
   size and time are unchanged is taken as unchanged. A full check
   hashes everything again, on request.
5. A step keeps the outputs of every run, as a history, each run in its
   own folder (`steps/<id>/runs/<n>/`, with its run record), and says
   which is the latest (David, 2026-11-17).
