# The Windows installer: the plan

DRAFT, 2026-12-20. David's order (2026-12-14): the homework, the material
window, then the Windows installer with CalculiX inside, unsigned. The
homework and the material window are done; this is next.

**Answered (David, 2026-12-20): A for ccx, our recipe built on Windows;
and B for the installer, the NSIS .exe (first the .msi, changed the
same day: "It is better with .exe").**

## Where it stands (checked 2026-12-20)

- GridForge builds on Windows and its whole suite passes there: the
  ports workflow (.github/workflows/ports.yml) builds it with MSVC
  against conda-forge's Qt 6, VTK 9.5.2, OpenCASCADE 7.9.2, TBB and
  yaml-cpp (.github/ports/environment.yml), with our Netgen fork built
  by tools/build-netgen.sh, on every push to main. Green since
  2026-12-14.
- Nothing packs it yet: release.yml makes the AppImage and the .deb only.
- On Linux, GridForge ships its own ccx: CalculiX 2.24 (2.23 in 1.0) built from the
  released source (pinned by SHA-256) with SPOOLES 2.2 and the system's
  ARPACK, LAPACK and BLAS, by one recipe (tools/ccx-make.sh), unpatched in
  1.0 and with the repairs in tools/ccx-patches since,
  and single-threaded, checked against FreeCAD's ccx 2.23 on the bent
  dogbone to the last digit printed.

## Question 1: where Windows's ccx comes from

| | What | Where it stands in the field |
|---|---|---|
| A | **Our recipe, built on Windows**: tools/ccx-make.sh under MSYS2's MinGW gcc and gfortran, with MSYS2's ARPACK and OpenBLAS; the same source as Linux, its MinGW runtime DLLs beside ccx.exe | Not checked which programs build ccx this way; MSYS2 itself packages ccx 2.23 this way (mingw-w64-calculix-ccx, ucrt64 and clang64) |
| B | **conda-forge's ccx 2.23** (calculix 2.23, win-64 build 8, 2026-09-28) from the environment the Windows build already uses | What FreeCAD does: its Windows bundle copies ccx.exe out of its conda-forge environment (package/bundle/windows/create_bundle.sh) |

What differs. A is the program the tests and examples were solved with
on Linux, so a study gives the same numbers on both. B is less to build
and keep, and the same source would serve macOS (conda-forge has osx-64
and osx-arm64 builds), but it is not the same program: conda-forge
builds ccx threaded (Makefile_MT) and with its own patches (18 in the
current 2.24 recipe: crash and fuzzing fixes, and two its notes say
"change results for valid models", in fluid networks). conda-forge has
had 2.24 since 2026-11-23; GridForge moved to it everywhere on 2026-12-25
(David), after 1.0.

Recommendation: **A**, so every platform solves with the same ccx, the
one the suite checks (tenets 9 and 10); B would be the right way if
Linux moved to it as well, and that is a choice of its own.

## Question 2: what the installer is

| | What | Where it stands in the field |
|---|---|---|
| A | **An .msi** (CMake's CPack, WiX generator) and a .zip beside it | ParaView 6.2.1: .msi and .zip |
| B | **An NSIS .exe** (CPack's NSIS generator) and a .zip beside it | FreeCAD: NSIS .exe and a .7z |

Both are made by CPack from the same install rules the .deb and the
AppImage use; both ship unsigned (David, 2026-12-14); how Windows
warns about an unsigned one of either kind is not checked here.
Recommendation: **A, the .msi**, as ParaView's (the window is built to
be recognized by ParaView's users), and the kind Windows's Group Policy
installs for an organization.

## Steps (once answered)

1. ccx for Windows, by the answer to question 1, in CI, its version
   checked ("Version 2.23") and the bent dogbone solved to the same
   tip deflection and reaction as on Linux. Built instead: the ports
   workflow's "ccx on Windows" job runs tools/build-ccx.sh in MSYS2's
   UCRT64 shell, puts its MSYS2 DLLs beside ccx.exe, and with nothing
   of MSYS2 on PATH solves all 40 committed fixture decks, compared
   value by value with the .frd ccx 2.23 wrote for them
   (tools/ccx-check-fixtures.py): a wider check than the dogbone alone.
   On Linux our ccx gives every fixture's results to the last digit
   printed (2026-12-20). **Done, 2026-12-20** (green from 66f35a0):
   on Windows 37 of the 40 decks give every value to the last digit
   printed, and the other three agree to within 6e-6: the buckling
   factors (10813.513 against 10813.537), the mixes of a repeated
   buckling mode, and box-foam's error estimate, which is zero written
   as rounding noise around 1e-13. What it took, as found:
   - ccx_2.23.c and ccx_2.23step.c open with a Windows-only call
     outside any function, which gcc 15 refuses; it is taken out on
     Windows, as MSYS2's own package does (ccx_mingw.patch). On Linux
     the source stays as released.
   - ARPACK linked from MSYS2's static library, so its BLAS is the
     reference BLAS, as on Linux: MSYS2's ARPACK DLL calls OpenBLAS.
     The 2e-6 left in the buckling factors comes from MinGW's math
     library and compiler, within the accuracy ccx's eigenvalue solver
     stops at.
   - The column decks ask for 3 buckling modes, and the third is one of
     a pair (asked for 4, ccx gives 95786.14 and 95791.25): its shape is
     any mix of the two, so the check compares its factor and not its
     shape.
   ccx.exe (16.8 MB, ARPACK inside) needs seven MSYS2 DLLs beside it:
   libblas, liblapack, libgfortran-5, libgcc_s_seh-1, libgomp-1 (since
   ccx 2.24), libquadmath-0 and libwinpthread-1.
2. The install tree: GridForge, gf-study, the CalculiX toolkit's
   adapter and manifest, the materials and icons, Qt's plugins
   (windeployqt), the DLLs of VTK, OpenCASCADE, TBB, yaml-cpp and
   Netgen, the MSVC runtime, and ccx with its own DLLs; the licenses
   and NOTICE beside them, ccx's source offered as on Linux
   (GPL-2.0-only). **Done, 2026-12-20** (green from eca64eb; the
   licenses from the commit after it). Built instead of windeployqt:
   CMake's own install rules, with GF_INSTALL_RUNTIME (Windows only).
   They follow each program's imports through GF_RUNTIME_DIRS and put
   every DLL in bin (140 on the ports runner: VTK, OpenCASCADE, Qt,
   Netgen, TBB and the small libraries they use), Qt's Windows platform
   and SVG plugins beside them, and the MSVC runtime from Visual Studio.
   The adapters, in lib/gridforge/toolkits, find the DLLs in bin
   because GridForge and gf-study put their own folder first on PATH
   before starting one. Licenses (David, 2026-12-20): NOTICE lists
   every third-party part once, with its copyright line, its license
   and its files on Windows, and each license text is kept once, in
   licenses/ (installed to share/doc/gridforge/licenses). The last
   install rule, tools/check-notice.py, fails if a DLL in the
   install is named by no part in NOTICE. (A first version copied each
   conda package's license folder, as ParaView's superbuild does; David
   chose the one list instead, as FreeCAD keeps one table and Android
   one NOTICE.) The tree is 257 MB.
   tools/windows/smoke-test.ps1 runs it on the ports runner with nothing
   on PATH but Windows's own folders: --version, the box solved by the
   ccx it carries (CalculiX 2.23), the window open and kept open for
   20 s, the licenses and plugins in place.
3. The installer (the NSIS .exe) and the .zip, by CPack, in
   release.yml on a version tag, kept as the run's artifacts (publishing stays David's).
   **Done, 2026-12-21** (green from 36a5c22): GridForge-0.1.0-Windows-x86_64.exe, 62 MB, and the .zip, 91 MB, 340 files. Looked
   at first: FreeCAD writes its own NSIS script
   (package/WindowsInstaller) and its release takes makensis from
   conda-forge; ParaView's superbuild sets CPack's NSIS variables
   (projects/win32/paraview.bundle.cmake) and its CI packages on every
   run (.gitlab/ci/ctest_package.cmake). So: CPack's NSIS generator
   with ParaView's settings (Program Files, a Start menu entry for the
   window, the license page from LICENSE, an earlier copy of the same
   version uninstalled first; FreeCAD's /SOLID lzma), and NSIS 3.12
   from conda-forge, pinned, in the environment the build already
   uses. The ports workflow makes both on every run, so each push
   checks them, and release.yml calls it on a version tag; its
   artifact gridforge-windows-packages holds
   GridForge-0.1.0-Windows-x86_64.exe and .zip. Since 2026-12-21:
   GridForge's icon (made from
   packaging/gridforge.svg by tools/make-icons.py) on the installer,
   the uninstaller, GridForge.exe and its entry in installed programs;
   and the choice FreeCAD's installer gives, all users or the user
   alone (NSIS's MultiUser.nsh, in our copy of CPack's template,
   cmake/nsis/NSIS.template.in; /AllUsers or /CurrentUser when
   silent). For the user alone it needs no administrator rights and
   goes to %LOCALAPPDATA%\Programs, listed under HKCU. Our copy follows
   CMake 4.5.2's template (its header names that template's sha256);
   tools/check-nsis-template.py warns in CI, without failing, when the
   CMake there carries another, so CMake's fixes to it are brought in.
4. A smoke test on the Windows runner: install silently into a
   temporary folder, run gf-study on the box example, compare with
   Linux's results, uninstall. Since 2026-12-21 both ways, all users and the
   user alone, each with its entry and Start menu shortcut checked and
   gone after uninstalling; and the icon checked on the installer and on
   GridForge.exe. **Done, 2026-12-21** (green from 36a5c22):
   tools/windows/installer-test.ps1 checks that the .zip holds the
   tree's files, installs the .exe silently, runs smoke-test.ps1 on
   the installed copy (the box solved by the ccx it carries, the
   window, the licenses), uninstalls it and checks that no file and
   no entry in Windows's installed programs is left. The installer is
   32-bit, as NSIS's are, so its entry is under WOW6432Node; Windows's
   list shows it all the same.

## The .exe (for step 3)

CPack's NSIS generator makes it, as FreeCAD's installer is NSIS too.
NSIS is not on GitHub's Windows runner image (its readme, checked
2026-12-20), so step 3 takes a pinned NSIS from conda-forge, as
FreeCAD's release does. With the .msi
went the question of which WiX would build it (WiX 3.14 out of
service since 2025-02-06; WiX 6 and later under the Open Source
Maintenance Fee): it does not arise.

macOS follows the same steps after (a disk image, ROADMAP release 1.0
item 10).

## OpenFOAM® on Windows: fetched, not carried (2026-12-23)

David agreed, 2026-12-23: GridForge's installer carries CalculiX and not
OpenFOAM. When a study needs OpenFOAM and it is not there, and from Run,
Install OpenFOAM, the window offers to download OpenCFD's own installer
(206 MB) and opens it, as FreeCAD's CfdOF does. Only the file our Windows CI
solves a flow with is opened (its sha256, in toolkits/openfoam/toolkit.json).
It is opened as administrator, which it does not ask for itself and needs to
install Microsoft MPI. So GridForge passes on neither OpenFOAM nor
Microsoft MPI.

Seen on Linux: the download, whole and with that sha256; the window's offer
and its refusal of another file, by the tests. **Not yet seen on Windows: the
administrator's question and the installer opening.**

The Mac: no installer of OpenCFD's was found. OpenFOAM.app
(github.com/gerlero/openfoam-app, GPL-3.0; Apple Silicon, macOS 15) is the
candidate, not tried; it keeps OpenFOAM in a disk image, which our adapter
does not look in. It waits for the Mac work.
