# GridForge - Context File

Meshing and simulation workbench (named so by David, 2026-11-18), between
FreeCAD and ParaView: CalculiX first, OpenFOAM® later. Katalyst Nord. Licence LGPL-2.1-or-later.

**Named GridForge on 2026-11-15** (David; the working name was
FluidStress). Code uses the `gf` prefix. The survey (`docs/survey/`) keeps
the working name it was written under. Trademark check done
2026-11-16: clear in the EU, Sweden and WIPO (`docs/survey/names.md`).

The survey that shaped it: [docs/survey/](docs/survey/README.md). The
plan: [ROADMAP.md](ROADMAP.md) (DRAFT). Earlier notes:
[gridforge-notes.md](gridforge-notes.md).

# THE TENETS (settled by David, 2026-11-17)

1. **Geometry and materials in, solved and trustworthy results out.**
   Set-up, solve and hand-off; everything else only augments them.
2. **There are no robust open-source GUI tools that fill the space
   between geometry (FreeCAD) and visualisation (ParaView).** We want a
   vetted, packaged solution that reliably meshes a geometry, sets up its
   materials, loads and conditions, solves it, and shows how it responds.
3. **GridForge's domain is the mesher pipeline, the model, the readers and
   the writers**, written from the formats' specifications. If viable and
   vetted open-source solutions exist, we can include and build on them.
4. **We incorporate vetted good solutions** from wherever they come.
5. **We hold no allegiance to any solver or upstream at the code level**:
   licensing and attribution only.
6. **All interoperability with other tools in the modelling chain happens
   at the file level**, never at the model or code level. What is inside
   GridForge is one program, and its parts work together freely.
7. **The GUI is also the product.** A UX defect is a defect. The window
   never freezes while a solver runs.
8. **We break with inherited approaches** whenever that is required.
9. **We say how far results can be trusted**: what was derived, what was
   converted, which solver and version produced it.
10. **GridForge's goal is that all processing and data is reproducible
    and traceable.** The same study and recipe give the same mesh and the
    same deck. Every input, generated
    file, solver output and conversion is kept, named and traced to what
    made it, and nothing is lost silently.
11. **GridForge is built to be modular and open**, including optional
    tools such as solvers, meshers and other tools as toolkits. Each
    toolkit is treated as a separate, optional program, but can be used
    and collectively orchestrated from within GridForge, for example
    through Python.

## Settled decisions

- **Position (David, 2026-11-13):** between FreeCAD and ParaView. No CAD
  modelling (geometry arrives as files), no full post-processing (results
  leave as files). Mesh, set-up, run, quick look, measured against
  predicted.
- **CalculiX first, OpenFOAM® later**; heat stays with CalculiX;
  openCFS for electric and magnetic fields and sound (David, 2026-12-26, in
  place of Elmer; ROADMAP Phase 7), Elmer in reserve for antennas and
  waveguides, which openCFS does not do.
- **Toolkits (David, 2026-11-14):** CalculiX and OpenFOAM® are toolkits the
  user selects, and more follow (Python first). Every toolkit, the shipped
  ones included, is a separate program behind one door: a `toolkit.json`
  manifest and a job folder (`docs/specs/toolkits-v1.md`, version 1 approved by David, 2026-12-24). Every
  toolkit is optional and installable (David, 2026-11-16). AI surrogates
  come into GridForge after 1.0 (David, 2026-12-13, reversing 2026-12-12),
  save one small model of the plate with a hole, brought forward with
  parameter studies on 2026-12-23 (docs/parameter-studies.md);
  PhysicsNeMo first; trained in the Python toolkit, run without Python;
  their results labelled as predictions everywhere.
- **Python (David, 2026-11-17):** GridForge runs without Python. Python
  is an optional, installable toolkit; when installed it has full access
  to GridForge, so GridForge can serve as one large Python tool in a
  modelling toolchain (as FreeCAD and ParaView can, but without setting
  paths by hand). It works the other way too: from inside GridForge,
  Python reaches out to other tools and libraries. How it is wired (an importable module, a console in
  the window, the local API) is decided when it is built.
- **The window (David, 2026-11-17):** ParaView's layout with one study
  tree (docs/survey/gui-layouts.md, proposal A), ParaView's icons and
  conventions borrowed heavily (docs/survey/kitware-icons.md). Its look,
  icons and conventions are copied; GridForge is built on VTK and Qt
  itself and does not link ParaView's Qt components. It must be easily
  recognised by today's FreeCAD and ParaView users. Mouse navigation is
  the user's choice, ParaView's (the default) or FreeCAD's (CAD), switched
  from the status bar as FreeCAD does. GridForge's own identity on top
  (David, 2026-11-17), so it is told from ParaView at a glance: the
  ember orange (226, 92, 29) for the
  accent (selections, a line under every selected tab, Apply, drawn
  by gui/Style, a proxy over Fusion), a dark graphite gradient in the view.
  The logo (David, 2027-01-01): a ball of triangles in many colors, cold to hot, flat and without
  a background, to sit with Kitware's (packaging/gridforge.svg; icons by tools/make-icons.py).
  The one next step is said in the status bar, in plain text (David,
  2026-12-25: the orange banner over the view went; looking like ParaView
  is no problem, tomviz does); what must not be missed is in Messages too.
  Messages and Job lines coloured by meaning (gui/Tone): problem red,
  warning amber, done green, detail grey; "Problem:" in words too.
- **Independent kit**: TenSense and SurView hand files across; no code is
  shared or linked with them.
- **Release 1.0 (David, 2026-12-13):** minimal and complete: one
  trustworthy path from geometry to a defended result for strength
  (CalculiX) and for flow (OpenFOAM®), on Linux and Windows. macOS does not hold it up
  (David, 2026-12-24). Work
  goes in only if it completes one of the two paths end to end; the rest
  waits (ROADMAP, Release 1.0).
- **Platforms (David, 2026-12-12):** Linux, Windows and macOS are the
  target platforms. On Linux, the Ubuntu .deb packages; the AppImage
  is dropped after 1.0 (David, 2027-01-01: toolkits are installed as .deb
  packages, which it could not use); other distributions' packages (Flatpak,
  RPM) wait. The
  Windows and macOS installers ship unsigned (David, 2026-12-14): no
  Apple notarisation, no Windows certificate. macOS is parked (David,
  2026-12-24): no release waits for it, CI builds it only when asked, and
  it is not brought up as open work.
- **Stack:** C++20, Qt 6 (LGPL modules only: never Qt Charts, Graphs,
  Quick 3D or Data Visualization), VTK, CMake.
  Kept over newer toolkits such as egui (David, 2026-11-16): engineering
  software lives in decades, so the stack must too. The look is earned by
  design (Fusion, palette, spacing, our icon style), not by the toolkit.
- **`gf_core` is headless**: Qt Core and VTK's data model only; a
  configure-time guard and the `core_is_headless` test enforce it.
- **GPL tools are run, never linked**: ccx and cgx (GPL-2.0 only), Gmsh
  (GPL-2.0-or-later), OpenFOAM (GPL-3.0-or-later).
- **Naming the solvers we use (David, 2026-12-12)**: OpenFOAM® and
  CalculiX alike. We run their real programs, ship under their licences,
  and say plainly that the solving is theirs, so the toolkits that run
  them are named for them (`gf-calculix`, `gridforge-calculix`;
  `gf-openfoam`, `gridforge-openfoam`). What we never do is make a name
  of our own that sounds like theirs (no "...Foam" coinages, no
  look-alikes). For OpenFOAM: "OpenFOAM®" at first mention, OpenCFD's
  Disclaimer and Acknowledgement wherever the product is described
  (README, the package's description).
- **Attribution** in README and NOTICE, never the About dialog
  (`katalystnord/policy-on-attribution.md`). Datasets follow
  `katalystnord/policy-on-training-and-extraction.md`.
- **Upstream contributions**: follow each project's AI policy. FreeCAD's
  turns away clearly AI-generated pull requests: changes to FreeCAD are
  David's, or issues.

## How this project is run

TenSense's and SurView's regime, carried over.

```bash
tools/run-tests.sh                              # the one command
git config core.hooksPath tools/git-hooks       # once per clone
```

1. **A failing test first**, named for the case, not the function.
2. **Then the code**, written so it can be covered: pure functions over
   values, apart from widgets, threads, files and processes.
3. **Then the full suite. Then commit.**

- A green test proves nothing until it has been seen to fail without the
  fix; record the negative check in `tests/CMakeLists.txt`.
- Fixtures are committed, never generated by the code under test, each
  with an independently known answer. Solver output used as a fixture is
  written by a released solver and kept with the deck that made it.
- Walkthrough tests never open a window on the desktop (they put
  themselves on a private X server, as TenSense's do).
- **No em-dashes, ever**: `tools/check-no-em-dashes.sh`, in the hook and
  first in CI.
- **Every platform (Linux, Windows, macOS), from the first line**: each
  rule is a fault the Windows port found (2026-12-14). Close a file
  before it is replaced, or before another process may replace it
  (Windows refuses; core/FileWrite's replaceFile writes study files).
  Read another program's output in text mode ("\r\n"). Never ask a
  program to stop by a signal: core/ProcessTree's askToStop; every child
  started with endsWithThisProcess. Tests start compiled stand-ins, never
  shell scripts, and look for processes by their id, never pgrep. Join
  paths and lists with Qt's separators (QDir, QDir::listSeparator).
- **Before merging into main**, the sanitized suite (`tools/sanitize.sh`,
  on a private X server): check's sanitized job runs on main only.

## Layout

```
src/core/   gf_core   the solver-neutral model and the toolkit door, headless
toolkits/   the shipped toolkits' manifests (calculix, openfoam, opencfs, ...)
src/gui/    gf_gui    the window; GridForge
src/mesh/   gf_mesh   GridForge's mesher, headless; Netgen fills the volume
src/calculix/adapter/  gf-calculix, the CalculiX toolkit's adapter
src/opencfs/adapter/  gf-opencfs, the openCFS toolkit's adapter
src/cli/    gf-study  the same work without a window
examples/   worked studies, run end to end (inputs only; results are made)
resources/icons/  ParaView's and FreeCAD's icons, copied at pinned commits (READMEs there)
third_party/netgen    our Netgen fork (submodule, gridforge-dev), built by
                      tools/build-netgen.sh into build-netgen/install
tests/      one executable per subject; fixtures/ committed data
docs/survey/  the 2026-11-14 survey and its research notes
docs/specs/   file contracts: study file, toolkits, groups, results hand-off
tools/      run-tests.sh, sanitize.sh, check-no-em-dashes.sh, git-hooks/
```

Back ends (`src/calculix/`, `src/gmsh/`, later `src/openfoam/`) arrive with their first
function, not before: no empty targets.
