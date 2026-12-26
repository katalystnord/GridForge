# Electromagnetics and acoustics: Elmer, GetDP or openCFS

**2026-12-23, a desk comparison; on 2026-12-26 openCFS and Elmer were run
("The trial", below), and David chose openCFS the same evening ("yes, go ahead
with openCFS!").** Until then ROADMAP Phase 7 said Elmer, slimmed down (David,
2026-12-13). David asked on 2026-12-22 for other options to be looked at,
hesitant about Elmer "because it is so big and covers everything". This is
for after 1.0. Heat and thermal stress need none of the three: CalculiX
does both.

Read for it: each project's own site and manuals, and, as text, the files
inside two downloaded releases (GetDP 3.5.0 and openCFS 2026W for Linux:
openCFS's input schema and its libraries' licenses, GetDP's credits and
templates). What could not be read is said at the end.

## Side by side

| | Elmer 26.2 | GetDP 3.5.0 | openCFS 2026W |
|---|---|---|---|
| License | "GPL v2" and "LGPL v2.1" (README); the solver library is LGPL, many modules GPL | GPL, version 2 or later | MIT |
| Size | 147 solver modules; one can build a chosen list | 11 MB archive; Ubuntu's package 4.5 MB installed | 231 MB archive |
| A problem is given as | text (`.sif`) naming ready-made solvers | text (`.pro`) holding the equations themselves, in weak form; templates for some | XML naming ready-made physics |
| Electrostatics | yes | yes, a template | yes |
| Magnetostatics, eddy currents | yes, 2D and 3D | yes; templates for 3D magnetostatics and 2D magnetodynamics, the rest written by hand | yes, 3D by edge elements |
| Full-wave (antennas, waveguides) | yes (`VectorHelmholtz`, `EMWaveSolver`) | yes, by hand (a waveguide tutorial) | not found; its magnetic module goes up to the Darwin approximation |
| Acoustics | yes (`HelmholtzSolve`, `Acoustics`, `WaveSolver`) | example models only | yes, its own module |
| Sound and structure coupled | not checked | not found | yes (listed: vibroacoustics, piezo-acoustics) |
| Mesh read | its own format (GridForge would write it) | Gmsh's `.msh` | Gmsh, `.unv`, Ansys `.cdb`, CGNS, HDF5 and others |
| Results | VTU, read by ParaView | Gmsh's `.pos`, tables; VTK not found | HDF5 (`.cfs`); ParaView has a reader for it |
| Ready builds | Windows, an Ubuntu PPA; no Mac build listed | Linux, Windows, Mac (Intel; ARM as a development snapshot) | Linux, Windows; the Mac link is from 2021 |
| Last release | 26.2.1, April 2026 | 3.5.0, May 2022; the manual on the site says 4.0.0, November 2026 | 2026W, September 2026 |

## What it means for GridForge

**Elmer's size is less of a problem than it looks.** Its build takes a
list of the modules wanted (`INCLUDE_ELMER_MODULES`), and by default
leaves out its GUI, the ice-sheet part and most outside libraries. MPI is
required by default. The modules for these two subjects are fewer than
ten. It covers the most of what we named, and full-wave
electromagnetics ready-made only it has.

**openCFS fits the way GridForge works best.** Its physics are ready-made
and described by an XML schema that ships with it, so what GridForge
writes can be checked before the solver starts. MIT is the easiest license
of the three to ship, and of the 19 license files in its archive none is
the GPL or the LGPL (CGNS's says it replaced the LGPL). It is the only one listing sound and structure coupled. Against
it: no current Mac build, no full-wave electromagnetics found, and
documentation that by its own words "currently only covers a small sub-set
of the functionality".

**GetDP is the smallest, but moves work to us.** The user of GetDP writes
the equations. GridForge would have to write and defend them for each kind
of problem, beyond the four or five subjects its templates cover. It suits
someone who wants to state their own equations more than it suits a
workbench of vetted set-ups.

## Recommendation (for David)

Keep the decision open, and let one small trial settle it, after 1.0:
**openCFS against slimmed-down Elmer**, on two cases with answers known by
hand: a capacitor (its capacitance) and a closed air-filled box (its
acoustic frequencies). If openCFS matches both, it is the better fit for
acoustics and low-frequency electromagnetics; Elmer stays for full-wave,
if that is ever wanted. GetDP is not recommended as a shipped toolkit; the
toolkit door is open to anyone who wants to add it.

## The trial (2026-12-26)

David asked for it first of what comes after 1.0. openCFS 2026W as its makers
build it, and Elmer 26.2 (revision a19504a) built with six modules (29 MB
installed), each in a container without a network, on the same Gmsh meshes
of quadratic tetrahedra (`tools/em-trial/cases`).

**A capacitor**, one ball inside another, radii 10 and 20 mm, an eighth of it
meshed. By hand 4 pi eps0 / (1/a - 1/b) = 2.225300 pF.

| largest element | openCFS | Elmer |
|---|---|---|
| 5 mm | +0.0301 %, 0.3 s | +0.0300 %, 0.6 s |
| 2.5 mm | +0.0151 %, 0.4 s | +0.0151 %, 0.7 s |
| 1.25 mm | +0.0013 %, 1.2 s | +0.0013 %, 3.2 s |

**A closed box of air**, 1 x 0.7 x 0.45 m, sound at 343 m/s. By hand
c/2 sqrt((l/Lx)^2 + (m/Ly)^2 + (n/Lz)^2); the first eleven, 171.5 to 512.7 Hz,
the one furthest off:

| largest element | openCFS | Elmer |
|---|---|---|
| 0.2 m | 0.71 %, 0.3 s | 0.76 %, 0.5 s |
| 0.1 m | 0.087 %, 0.5 s | 1.32 %, 0.7 s: two left out |
| 0.05 m | 0.0054 %, 3.8 s | 0.0057 %, 9.8 s |

On the middle mesh Elmer left out 513.20 and 514.84 Hz, gave 519.52 as the
twelfth, and said all twelve had converged. Asked for 14 it finds them. The
two programs were not given the same shift, so this is no proof that openCFS
never does it. An adapter to either should ask for more than it shows.

Both are right, so accuracy does not choose. What does:

- openCFS reads Gmsh's mesh and its groups by name. Elmer's converter makes
  its own mesh files, and with one option it numbers the groups anew: a plate
  lost its voltage that way, without an error.
- openCFS's ready build holds Intel's oneMKL, and none of the license texts in
  its archive is Intel's. GridForge would build it itself, with OpenBLAS, which
  its build offers. Not tried. Its build files name Apple's Accelerate too, so
  a Mac build may be possible. Not tried.
- The ready program is 260 MB (45 MB compressed) against Elmer's 29 MB.
- Times are one run each, both allowed four threads, three runs at a time:
  a rough guide.

**Recommendation: openCFS**, if our own build of it, without Intel's library,
gives these same numbers. It does (below). Elmer stays for full-wave
electromagnetics.

## Our own build, and two more cases (2026-12-26, evening)

openCFS at commit 440fc49, built with OpenBLAS in place of Intel's library:
36 MB stripped, against 260 MB. On the capacitor and the box it gives the
ready-made one's numbers, every printed frequency the same.

| case, by our build | by hand | off |
|---|---|---|
| the energy of the magnetic field round a wire in a tube, 1 mm mesh | known in closed form | -0.0034 % |
| sound with structure, driven at a set of frequencies | known in closed form | -0.0425 % at worst, at 2000 Hz |

The natural frequencies of sound with structure need the FEAST library. The
ready-made openCFS found all six asked for, +0.0114 % at worst. Our own build
with FEAST found the first four, missed the fifth (2502.9 Hz) and gave the sixth
unsettled, as 3028.08 for 3030.59 Hz, its own table saying so. To be looked
into before that kind is offered.

**What may be passed on.** openCFS calls a build distributable or not, by the
licenses of its parts. Only SuiteSparse (CHOLMOD and UMFPACK, GPL) makes ours
not so. SuperLU (BSD) solves the same systems to the same numbers, in 4.3 s where
UMFPACK takes 2.2 on the finest box, so SuiteSparse is left out
(tools/build-opencfs.sh, which refuses a build not called distributable).

openCFS's own charge on a conductor's faces was 1.6 % off on the capacitor's
coarse mesh; worked out from its potential it is 0.05 % off, so GridForge does that.

## Not checked

- GetDP was not run.
- GetDP's code site refused automated reading, so its change log and
  test suite were not seen, nor what 4.0.0 changes.
- openCFS's element types and its test suite were not read, nor whether
  its Linux build needs anything the archive does not hold.
- Elmer's vibro-acoustics, the size of a slimmed-down build, and its
  license module by module.

## Sources

- Elmer: github.com/ElmerCSC/elmerfem (README, CMakeLists.txt, releases),
  the ElmerSolver and Elmer Models manuals of 2026-01-20
  (nic.funet.fi/pub/sci/physics/elmer/doc); the count of modules and the
  library's license from our own survey (ROADMAP Phase 7, landscape.md).
- GetDP: getdp.info, its reference manual (read in part), onelab.info; the
  3.5.0 archive's `CREDITS.txt` and `templates/`.
- openCFS: opencfs.org, opencfs.gitlab.io/userdocu, gitlab.com/openCFS/cfs;
  the 2026W archive's `share/xml` (CFS_FileFormats, CFS_PDEmagedge,
  CFS_PDEacoustic) and `license/`.
