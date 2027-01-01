# Toolkits, version 1

**Status: version 1, approved by David, 2026-12-24** (drafted 2026-11-14).

What version 1 promises: sections 2 to 5, to a toolkit whose manifest says
`"version": "1.0"`. What such a toolkit relies on there keeps its meaning
through every 1.x: names may be added, none taken away or given another
meaning, and a change that would break a toolkit is version 2. A manifest of
another major version is refused, with the reason.

Not promised: what a section marks "not read yet" or "not built yet";
surrogates (section 6) and Python (section 7), which are plans; and
sections 8 to 10, which say where the work stands.

David, 2026-11-14: OpenFOAM® and CalculiX are toolkits the user selects,
and more will follow: Python, and AI models (for example an ANN that
stands in for a finite-element analysis). The design must be open for
them.

## 1. What a toolkit is

A toolkit is anything that does one **stage** of a study:

| Stage | Takes | Gives | Examples |
|---|---|---|---|
| `mesh` | geometry and named face groups | a mesh with named sets | Gmsh, Netgen, snappyHexMesh, cfMesh |
| `solve` | a mesh, materials, steps, loads, supports | result fields over time | CalculiX, OpenFOAM, Elmer, an ANN surrogate, a Python solver |
| `derive` | results (and measurements) | more results | a Python post-processing script, measured against predicted |

A toolkit may offer several stages (OpenFOAM meshes with snappyHexMesh and
solves). David, 2026-11-16: every toolkit is **optional and installable**,
CalculiX, OpenFOAM® and Python included. The program runs without any;
it says which stages have no toolkit yet and how to get one. The study says which toolkit does each stage, and may run the
same study with two solve toolkits to compare them (CalculiX against a
surrogate, or both against a SurView measurement).

## 2. One door for every toolkit

Every toolkit, **the shipped CalculiX and OpenFOAM ones included**, is a
separate program reached through the same door: a **job folder** and a
**command**. There are no in-process plugins.

Why one door:

- **Licences.** ccx, Gmsh and OpenFOAM are GPL; a model runtime or a
  user's script may carry any licence. A process boundary keeps each on
  its own side (tenet 6). In-process plugins would also tie every toolkit
  to our compiler, Qt and VTK versions.
- **Any language.** A toolkit can be C++, Python, a shell script or a
  container. Python is not a special case.
- **Honesty.** The shipped toolkits use the same door as everyone else's,
  so the door is tested by real use and a third party gets nothing less.
- **A failing toolkit cannot take the window down**, and it can always be
  cancelled.

## 3. The manifest: `toolkit.json`

Each toolkit is a folder holding `toolkit.json`:

```json
{
  "format": "gridforge-toolkit",
  "version": "1.0",
  "id": "calculix",
  "name": "CalculiX",
  "toolkit_version": "1.0.0",
  "licence": "GPL-2.0-only (ccx); the adapter LGPL-2.1-or-later",
  "homepage": "http://www.calculix.de/",
  "stages": [
    {
      "stage": "solve",
      "kinds": ["structural.static"],
      "features": ["plasticity", "contact", "large-deformation", "multi-step"],
      "trust": "solved",
      "repeatable": true
    }
  ],
  "command": ["gf-calculix", "{job}"],
  "requires": [{"program": "ccx"}],
  "notices": []
}
```

- **`kinds`**: what the stage can do, from a shared vocabulary
  (`structural.static`, `fluid.incompressible.steady`,
  `thermal.steady`, ...). The list grows with the toolkits; a kind is a
  string, so a new one needs no new code.
- **`features`**: finer abilities within a kind. The study states what it
  needs (a plastic material needs `plasticity`), and the window offers
  only toolkits that can, **saying why** another cannot ("Elmer: no
  plasticity").
- **`trust`**: `solved` (a numerical solution of the equations),
  `surrogate` (a trained model's prediction), `derived` (computed from
  other results). Shown with every result (tenet 9); see section 6.
- **`repeatable`** (added 2026-12-10): `true` when the same job gives
  the same outputs, byte for byte (study spec 2.3); absent, not taken
  to. Gmsh's is (one thread, checked 2026-11-28); CalculiX's solve is
  (ccx 2.23, its results' HDF5 object times cleared, 2026-12-10).
- **`parameters`** (not read yet): a JSON Schema for the stage's own settings,
  for the window to draw its panel from (as ElmerGUI and su2gui do), so that
  a new toolkit needs no new window code.
- **`command`**: the program and its arguments; `{job}` is replaced by the
  job folder's path. Relative to the toolkit's folder unless on PATH.
  The program is named without an extension, as on PATH: on Windows it
  is found with the system's own (`gf-calculix` is `gf-calculix.exe`).
  A toolkit whose program is a script ships it as, say, `run` for Linux
  and macOS and `run.cmd` beside it for Windows, which runs no script
  by its first line.
  Added 2026-12-24, after 1.0: `{python}` as the first word is the Python
  found here (the one `GF_PYTHON3` or `GF_PYTHON` names, else `python3` or
  `python` on PATH), started so that it finds GridForge's own `gridforge`
  module; `{toolkit}/run.py` is a file in the toolkit's folder, and nothing
  outside it. The same manifest then works on every platform
  ([python-toolkits.md](../python-toolkits.md)). GridForge 1.0 says that such
  a toolkit's program is not found.
- **`requires`**: programs the toolkit needs, each `{"program": name}` or
  `{"one_of": [names]}` (OpenFOAM's two lines name their solvers
  differently); checked before running it, and a missing one is named.
  A program may be named by the environment variable `GF_<PROGRAM>`
  (upper case, other characters as `_`: `GF_CCX`), for one not on PATH
  (ccx from FreeCAD's Flatpak, through a wrapper); the adapter uses the
  same variable, read the same way: a value with a `/` is a path to the
  program, a bare name is looked up on PATH (`GF_GMSH=gmsh-4.14`).
  A requirement may say where its installers put the program (added
  2026-12-23): `"places": ["/opt/openfoam*/platforms/*/bin/foamRun"]`,
  whole paths with `/`, `~` the home folder and `*` any part of a name.
  They are looked in, in order, when no program is named or on PATH; of
  several versions the latest is taken, and the adapter is started with
  `GF_<PROGRAM>` naming it.
  A manifest may say where the maker's own installer of it is (added
  2026-12-23): `"install": [{"platform": "windows", "name": ..., "url":
  "https://...", "sha256": ..., "bytes": ..., "note": ...}]`. When the
  program is missing the window offers to download that file and open it,
  only if it is the very file the manifest names. `GF_INSTALL_FROM` names
  a copy elsewhere (`file:///...`, for a computer with no network),
  checked the same. GridForge carries none of it.
  A requirement may say how to ask the program its version (added
  2026-12-10): `"version": {"arguments": ["-v"], "pattern": "Version
  ([0-9][0-9.]*)"}`, run with those arguments and the version read as
  the pattern's first group (ccx 2.23 answers `-v` with "This is
  Version 2.23"). The version is part of what a study's step is made
  from (study spec 2.2): a step run with ccx 2.22 is out of date under
  ccx 2.23. (Later: the found version shown, "ccx 2.21 from /usr/bin".)
- **`notices`**: text that must be shown where the toolkit is described
  (OpenFOAM's: OpenCFD's Disclaimer and Acknowledgement).

Where toolkits are found, in order: shipped with the application; the
user's folder (`~/.local/share/GridForge/toolkits/`; on Windows
`%LOCALAPPDATA%\GridForge\toolkits`); a study's own `toolkits/` folder.
The same id found twice: the later one is used, and that is said at a run,
as is why a `toolkit.json` that cannot be read is left out.
A mesh step's toolkit may be the user's or the study's own too (added
2026-12-24, after 1.0); a study's own is not run on opening the study.

A study's own toolkit is a program that came with the study. None of its
programs is started, not even to ask a version, until the user has allowed
it: the window asks before a run (Trust and Run), `gf-study trust STUDY`
does it from the command line. It is allowed by what its folder holds, so
a copy of the study is not asked about again and a changed toolkit is
(David, 2026-12-24, as VS Code, Blender and Revit ask). The shipped ones
and the user's own folder are not asked about.

A parameter study's Gmsh script is asked about the same way (since
2026-12-26), as Gmsh's language can run any program (`SystemCall`): the
window asks before it runs, `gf-study trust PLAN.json` allows it from the
command line, by what the script and the files it includes hold. A file
that a script opens in another way is not covered.

## 4. The job folder

The application writes, the toolkit reads; the toolkit writes, the
application reads. Nothing else passes between them.

```
job/
  job.json         the stage asked for: kind, units, parameters, and the
                   study's materials, steps, loads and supports, by set name
  geometry/        part.brep and geometry.json          (mesh stage)
  mesh/mesh.vtu    VTK unstructured grid; named sets as   (solve stage)
                   cell and point data arrays
  materials/       <name>.FCMat, and <name>-plastic.inp where measured
  results/         the stage's output (mesh stage: mesh/mesh.vtu)
  work/            the toolkit's own files: its deck, case folder, logs.
                   Kept, never cleaned (tenet 10)
```

A **derive stage** (built 2026-12-10) is handed its step's inputs:
`job.json` holds `"stage": "derive"`, its `"kind"`, the step's
`"parameters"`, and `"inputs"`, each input's name with a list of
`{"link": "solve.results", "file": "inputs/results/1-results.vtkhdf"}`,
the files in `inputs/<name>/`, numbered from 1 in the order the step
names them (a hard link to the output where the file system allows,
else a copy; outputs are never written again). The toolkit writes its
result under `results/` and names it with a `file` line (section 5), and
`results/results.json` with its `trust`.

Where the set-up has `"mapped"` (study spec 4.3), the job's `mesh/mesh.vtu` has the values on its elements:
`mapped X` and `mapped Y` (three numbers each, of length 1, square to each other) and `mapped density` (in the study's units), NaN
where there is none. A toolkit reads those and not the file they came from, which is not in the job. Only static, buckling and
frequency steps and those made of modes are given them; a toolkit that solves such a step and does not take them refuses the job by name.

A **mesh stage** (added 2026-11-28, built for Gmsh) is handed the
geometry as GridForge would mesh it: `geometry/part.brep`, the shape
(touching solids joined unless kept apart, for contact), and
`geometry/geometry.json` (`"format": "gridforge-geometry"`), every face
(kind, area, centre, wall thickness, the solids it bounds, the largest
element the recipe asks there), edge (its ends, whether straight, its
length, the centre of its length, its faces) and solid (volume, centre)
numbered as GridForge numbers them (study spec 4.2). `job.json` holds
`"stage": "mesh"` and the mesh step's `"parameters"`. The toolkit writes
`results/mesh.vtu` (as core/MeshRun's mesh file: every coordinate
exactly, the sets and provenance as field data) and `results/results.json`;
its mesh names its sets as GridForge's own mesher does (`Solid<k>`,
`Face<n>`) and carries the geometry's measures, so a study's groups,
loads and supports mean the same faces whoever meshed it. A toolkit that
numbers the geometry its own way finds its entities among GridForge's by
these measures and refuses what it cannot find, never guessing
(src/gmsh/GmshJob.h).

A solve's results come back as **VTKHDF**, in `results/results.vtkhdf`, with
`results/results.json`: the toolkit and its version, the solver and its
version, `trust`, what was converted or derived, and the time points
(`"time points"`: VTK 9.5's reader reports none for a file of one), and,
where a time alone does not say what a time point is, its name beside it
(`"time point names"`, one per time point, added 2026-11-27: "buckling
mode 1, factor 10813.54"). `"show"` names the field the window colours the
part by at first (added 2026-12-24, after 1.0). Not built yet: a toolkit whose solver writes
ParaView-readable files already (OpenFOAM) pointing at them instead of
copying.

What the maker of the results wants said goes in `"notes"`, and those of
them that the reader must beware of also in `"warnings"` (since
2026-12-26): the window writes the first in gray and the second in amber,
and all in amber where there is no `"warnings"`.

Values are single precision, save a field whose small differences ride on
a large value, as a flow's pressure does on its outlet's: 20 MPa and a
drop of 5 Pa is one number in single precision. The OpenFOAM toolkit
writes `pressure` in double precision.

## 5. While it runs

The toolkit writes **one JSON object per line** to standard output:

```
{"type": "progress", "fraction": 0.42, "text": "step 1, increment 7"}
{"type": "metric", "name": "residual force", "value": 3.1e-5, "at": 0.42}
{"type": "log", "level": "warning", "text": "..."}
{"type": "file", "path": "results/results.vtkhdf"}
{"type": "file", "path": "work/job.inp", "role": "deck"}
```

A `metric` may carry a `target`, the value its solver works down to (a
residual's control, as OpenFOAM's SIMPLE has): the window plots each
metric's values in the Job dock as they come, on a log scale against the
iteration, the target dashed, and the log says it (", to 1e-05"). Added
2026-12-22.

A `file` line without a `role` names the results. With `"role": "deck"`
it names the solver's input deck, said as soon as it is written (before
the solver runs, so a failed solve still shows it); the window shows it
read-only in its Deck dock. `results.json` names it too (`"deck"`), for a
study opened later. Added 2026-11-17.

Anything else on standard output or error is kept as the log. Exit code 0
is success. The application can stop it at any time, and the window never
waits on it. On Linux and macOS it sends SIGTERM, then SIGKILL if the
toolkit has not ended in ten seconds; Windows cannot ask a console program
to stop, so there the toolkit is ended, and all it started with it, and its
files stay as they were. On SIGTERM a toolkit stops
its own solver, keeps its work files, writes no results, says where it
had got to, and exits with 3 (cancelled). A toolkit running its solver
in a sandbox (a Flatpak) makes sure the sandbox stops too.

## 6. Surrogates (AI models): a plan, not promised in version 1

David, 2026-11-16: small ANN models for FEM- and CFD-like calculations
come next after the solvers. A trained network that stands in for a
finite-element or a flow analysis is a
`solve` toolkit with `"trust": "surrogate"`. It must also state, in
`results.json`:

- what it was trained on (the solver and the studies), and where that
  training data came from (house rule: `policy-on-training-and-extraction.md`);
- its **validity domain** (the ranges of geometry, material and load it
  was trained over) and whether this job lies inside it;
- the error it showed against its solver on held-out cases.

The window labels surrogate results as predictions everywhere they
appear, and refuses none: outside the validity domain it says so. A
solved run of the same study can be put beside it in one click. The
model's runtime (ONNX Runtime, PyTorch, ...) lives in the toolkit's
process, never in ours.

Built first, 2026-12-23, and not a toolkit: a small model that is only a
mean, a few shapes and a Gaussian process needs no runtime, so GridForge
reads it itself (core/ReducedModel) and `gf-study predict` runs it, in a
process of its own. It leaves the `results.json` said above.

## 7. Python, full access, optional: a plan, not promised in version 1

David, 2026-11-16: Python is a first-class way to script GridForge, with
full access to the program, but optional and installed as a toolkit.

- **The program serves its whole model through a local API**: open and
  save a study; read and change geometry groups, mesh, materials, steps,
  loads and supports; offer and run toolkits; follow a run; read results;
  and, in the window, select, show and ask. Both `gf-study` and the
  running window serve it, on a local socket only. Everything the window
  can do, the API can do.
- **The Python toolkit** brings a client library for that API and a
  console, and the job-folder library for writing `solve` or `derive`
  toolkits in Python (section 1). Installing it is what makes Python
  appear in the program; without it nothing is missing but Python.
- **Out of process.** Python runs in its own process, so its version,
  its packages and its crashes stay its own, and the window never waits
  on a script. The API is language-neutral; any program can use it.
- **Parameter studies and surrogates** use the same API: a script builds
  variants of a study, runs them through CalculiX or OpenFOAM®, and
  collects the results as a training set (section 6).

David, 2026-11-17: how Python is wired (an importable module, a console
in the window, this API) is decided when it is built; Python works both
ways, into GridForge and out from it to other tools. GridForge runs
without it. (This section's "out of process" is the first candidate, not
settled.)

## 8. What the first toolkits declare

| Toolkit | Stages | Kinds | Notes |
|---|---|---|---|
| CalculiX | solve | structural.static | ccx GPL-2.0-only, run as a process |
| Gmsh | mesh | tetrahedral and hexahedral solid meshes | GPL-2.0-or-later, run as a process; built 2026-11-28 (gf-gmsh): tetrahedra of any solid, hexahedra of blocks (transfinite), linear or quadratic |
| OpenFOAM® | solve | structural.static (2026-12-12), fluid.incompressible.steady (2026-12-13), fluid.incompressible.transient (2026-12-24) | Foundation and OpenCFD lines as two adapters or one with a switch; OpenCFD's notices shown |
| openCFS | solve | electric.static (2026-12-26), electric.current, acoustic.modes, magnetic.static, piezoelectric.static and piezoelectric.modes (2026-12-27) | MIT, run as a process |
| FEBio | solve | structural.static (2027-01-01) | MIT, run as a process; soft and wet materials (docs/febio.md) |

## 9. In code so far (2026-11-14)

`src/core/Toolkit.h`: manifests read and checked (a broken one is refused
with its reason, the others still read), toolkits found in folders in
order (a later one replaces an earlier one of the same id, and says so),
offers for a stage, kind and features (with the reason a toolkit cannot),
whether its programs are there, and the command for a job folder. The
shipped manifests are `toolkits/calculix/`, `toolkits/gmsh/` and
`toolkits/openfoam/`; their adapters are `gf-calculix`, `gf-gmsh` and
`gf-openfoam` (2026-12-12: OpenFOAM®'s solid solver for a structural.static
solve, on the mesh's polyhedral dual; 2026-12-13: its incompressible
solver for a fluid.incompressible.steady one, laminar). Not yet: parameter schemas.

## 10. Open questions for David

1. The API's transport and shape: JSON-RPC over a local socket is the
   first candidate; to be specified before the window (Phase 3).
2. The surrogate: should the application also help make one (run a
   parameter study with CalculiX, collect the training set), or only run
   one made elsewhere?
3. (Settled 2026-12-24: a study's own toolkit is asked about, section 3.)
