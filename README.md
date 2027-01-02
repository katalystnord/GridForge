# GridForge

**Multiphysics simulation you can inspect, from drawing to result.**
Mesh a part, set it up, solve it, and lay the answer beside your own test.
Strength, heat and vibration are solved by CalculiX, flow by OpenFOAM®,
electric and magnetic fields and sound by openCFS, soft materials by FEBio.
Geometry comes in from FreeCAD as files; results go out to ParaView as
files.

[![GridForge's window with a solved bracket, and windows with other results behind it](https://katalystnord.github.io/GridForge/assets/card.png)](https://katalystnord.github.io/GridForge/)

**See what it does at [katalystnord.github.io/GridForge](https://katalystnord.github.io/GridForge/).**

**New here? [Your first study](docs/first-study.md)** goes from a
part to a stress you can check by hand, in six short steps.

**Version 1.1, for Windows and Linux; on a Mac, 1.0 for now.** A study is meshed, set up, solved
and handed to ParaView, from the window or the command line; every step it
runs is recorded, so it can be traced and run again. What is new in 1.1,
and which results of 1.0 to check, is in
[docs/releases/1.1.0.md](docs/releases/1.1.0.md); what 1.0 was checked against in
[docs/releases/1.0.0.md](docs/releases/1.0.0.md); what comes next in
[ROADMAP.md](ROADMAP.md); what GridForge is for, and why, in
[docs/survey/](docs/survey/README.md).

## Install

From the [release page](https://github.com/katalystnord/GridForge/releases).

**Windows:** `GridForge-1.1.0-Windows-x86_64.exe`, an installer with
CalculiX's ccx 2.24 inside (or the .zip, which needs no installing). It is
not signed: where Windows says it "protected your PC", choose More info,
then Run anyway
([more on that](docs/releases/1.0.0.md#opening-the-windows-installer)).
openCFS and FEBio do not come for Windows yet.

**Linux:** the .deb packages for Ubuntu 26.04: `gridforge`, and a package for
each solver you want. `gridforge-calculix` brings ccx 2.24 for strength,
`gridforge-opencfs` openCFS for electric and magnetic fields and sound,
`gridforge-febio` FEBio for soft and wet materials; `gridforge-openfoam` is the
toolkit for flow, and `gridforge-gmsh` takes Gmsh from the archive:

    sudo apt install ./gridforge_1.1.0-1_amd64.deb ./gridforge-calculix_1.1.0-1_amd64.deb \
        ./gridforge-openfoam_1.1.0-1_amd64.deb

**Mac:** 1.0, for now, from [its own release page](https://github.com/katalystnord/GridForge/releases/tag/v1.0.0): `GridForge-1.0.0-macOS-arm64.dmg` for Apple silicon,
`GridForge-1.0.0-macOS-x86_64.dmg` for Intel, both for macOS 15 or later,
with ccx 2.23 inside. It is not notarized by Apple, so macOS
stops it the first time: in System Settings, Privacy & Security, choose
Open Anyway ([more on that](docs/releases/1.0.0.md#opening-it-on-a-mac)).

Flow needs OpenFOAM, which is installed on its own: on Linux from its
packages, on Windows from OpenCFD's installer. On a Mac GridForge's flow
has not been tried.

## Build

Qt 6, VTK 9, CMake, yaml-cpp and OpenCASCADE's development files (Ubuntu 26.04
packages). Netgen, the meshing engine, is a submodule (our fork,
github.com/katalystnord/netgen) built by the test script at the commit
it pins:

```bash
sudo apt install cmake ninja-build g++ qt6-base-dev libvtk9-qt-dev \
    libocct-foundation-dev libocct-modeling-data-dev \
    libocct-modeling-algorithms-dev libocct-data-exchange-dev libocct-ocaf-dev \
    libocct-visualization-dev libyaml-cpp-dev zlib1g-dev \
    libgl1-mesa-dev qt6-svg-dev qt6-svg-plugins xvfb curl
git submodule update --init
tools/run-tests.sh
```

## Working in the window

    GridForge [STUDY]

A study is a folder with its `study.json` (docs/specs/study-v1.md): the
geometry (a STEP file or a FreeCAD .brep), the mesh, the set-up
(materials, supports, loads, steps) and what runs. File, New Study from Geometry makes
one from a geometry file, and File, New Study from an Example copies one of the
[worked examples](examples/) to a folder of yours. The status bar says the one next step;
faces are picked on the mesh and named as groups; Properties edits the
mesh (its size, order, thin walls, wall layers, a finite-volume case),
materials, supports, loads and steps; Edit, Undo (Ctrl+Z) takes the study's
last change back, whatever made it, and keeps its runs; Run (F5) solves with CalculiX, its
lines in the Job dock, and the window never waits on it. Runs, in the
tree, says each step's state: up to date and from which run, or out of
date and what changed; Run Again runs the step chosen there again, and
Refine by Error meshes the study again by its own stress error until its
peak settles. The
results are shown colored on the part, and Open in ParaView hands them
over.

## A study from the command line

    gf-study run STUDY

runs every step of the study that is out of date, steps on separate
branches at the same time, each in `steps/<id>/runs/<n>/` with its run
record (what it was made from, who made it, its outputs' hashes, its log).
A step whose inputs, parameters and programs are unchanged is not run
again; `--again STEP` runs it anyway and checks that a repeatable step
makes the same bytes. `gf-study check STUDY` hashes every file again.

    gf-study refine STUDY --target-error 5

meshes the study again by its last solve's stress error, a mesh step and
a solve added each pass, until every node is under the target or the
peak settles ([examples/plate-hole-refine](examples/plate-hole-refine/README.md):
within 0.2 % of the hand answer in two passes).

    gf-study sweep PLAN.json -o DIR

solves a study many times, some of its values changed from case to case
(a load, a material, a dimension of the part), keeps every case, and
writes what each gave to a table
([docs/parameter-studies.md](docs/parameter-studies.md)).

ccx is found on PATH, or where `GF_CCX` names it (`tools/ccx-flatpak`
runs FreeCAD's Flatpak ccx). The work done by hand:

    gf-study solve setup.json part.step --size H --order 2 -o JOB

meshes the part, writes the job folder, runs the CalculiX toolkit and
leaves the results for ParaView in `JOB/results/results.vtkhdf`.
`gf-study --help` lists the rest (mesh, deck, convert, converge, compare).

What a test measured can be set beside a solve: MatterSense's curve, or the
movements and strains SurView measured on a face from photographs, compared
point for point ([docs/measured-fields.md](docs/measured-fields.md)).

A material may have a stiffness by direction, and values that differ
from place to place, read from a file
([docs/materials-by-direction-and-place.md](docs/materials-by-direction-and-place.md)).

A linear elastic study can also be solved by finite volumes, with
OpenFOAM®'s solid solver (`solidDisplacement`, the OpenFOAM Foundation's
OpenFOAM 14), on the mesh's polyhedral dual: a solve step with `"by":
{"toolkit": "openfoam"}`, the toolkit's adapter `gf-openfoam`. OpenFOAM is
found as its users set it up (`foamRun` on PATH), where its packages put it
(`/opt/openfoam14`), or where `GF_FOAMRUN` names it. A flow is solved by
that OpenFOAM or by OpenCFD's (`simpleFoam`, v2512; `GF_SIMPLEFOAM`),
which has a build for Windows. Both solvers on one set-up:
[examples/plate-hole-two-solvers](examples/plate-hole-two-solvers/README.md).
Worked examples: [examples/](examples/), as
[examples/dogbone-plastic](examples/dogbone-plastic/README.md).

## How to cite

If you use GridForge in work you publish, please cite it with the version you
used. GitHub's *Cite this repository* button gives the reference, from
[CITATION.cff](CITATION.cff):

> Sandquist, D. (2027). *GridForge* (version 1.1.0) [Computer software].
> Katalyst Nord AB. https://github.com/katalystnord/GridForge

The solving is done by other people's programs, so please cite the one you
used as well, with its version: [CalculiX](https://www.calculix.de/),
OpenFOAM, [openCFS](https://opencfs.org/) or [FEBio](https://febio.org/). Each run's record in the study says which one it was.

## License

LGPL-2.1-or-later. See [LICENSE](LICENSE) and [NOTICE](NOTICE).

CalculiX, Gmsh and OpenFOAM are separate programs under their own
licenses (GPL); GridForge runs them and reads and writes their files,
and does not include their code. The package `gridforge-calculix` carries a
ccx (CalculiX 2.24, GPL-2.0-only) as a separate program beside the CalculiX
toolkit, as the Windows installer does; its source is
offered on each release page beside them. NOTICE lists it, and the libraries it brings
(SPOOLES, ARPACK, LAPACK, BLAS and the GCC runtime).

The numbers of the piezoelectric ceramics PZT-4, PZT-5A, PZT-5H and PZT-8 are those
of D. Berlincourt and H. H. A. Krueger, revised by C. Near, "Properties of Morgan
Electro Ceramic Ceramics", Technical Publication TP-226, Morgan Electro Ceramics.

---

This offering is not approved or endorsed by OpenCFD Limited, producer
and distributor of the OpenFOAM software via www.openfoam.com, and owner
of the OPENFOAM® and OpenCFD® trade marks.

OPENFOAM® is a registered trade mark of OpenCFD Limited, producer and
distributor of the OpenFOAM software via www.openfoam.com.
