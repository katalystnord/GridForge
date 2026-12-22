# Electromagnetics and acoustics: Elmer, GetDP or openCFS

**2026-12-23, a desk comparison. No solver was run and nothing is
decided:** ROADMAP Phase 7 still says Elmer, slimmed down (David,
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

## Not checked

- None of the solvers was run: no accuracy, speed or ease of use is
  claimed for any.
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
