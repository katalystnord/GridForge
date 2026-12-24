# The macOS disk image: the plan

**Parked, and not part of 1.0 (David, 2026-12-24).**

DRAFT, 2026-12-20. The macOS half of ROADMAP release 1.0 item 10, after
the Windows installer (docs/windows-installer.md), by the same steps.
Unsigned, as David decided for both (2026-12-14): no Apple Developer ID,
no notarization.

## Where it stands (checked 2026-12-20)

- The ports workflow builds GridForge on macos-15 (Apple Silicon) from
  conda-forge's Qt, VTK and OpenCASCADE and runs the whole suite: green.
- Nothing is installed or packaged on macOS yet, and our ccx recipe
  (tools/build-ccx.sh, tools/ccx-make.sh) knows Linux and MSYS2 only.

How the two programs GridForge sits between do it, looked at first:

- **FreeCAD** (package/bundle/osx/create_bundle.sh): copies its whole
  conda (pixi) environment into FreeCAD.app/Contents/Resources, deletes
  what it does not need, fixes the libraries' paths with its own
  fix_macos_lib_paths.py, signs everything ad hoc (`codesign --sign -`)
  when not signing for real, and makes the .dmg with dmgbuild. Its ccx
  is conda-forge's, copied from that environment's bin. FreeCAD 26.3
  ships three disk images: Apple Silicon for macOS 11 and for macOS 15,
  and Intel for macOS 10.
- **ParaView** (superbuild, projects/apple/paraview.bundle.cmake): its
  superbuild_apple_create_app follows the program's imports, copies
  each library into the app and points them at each other by rpath;
  CPack's DragNDrop generator makes the .dmg (CMakeLists.txt,
  superbuild_add_packaging), with its own background and Finder layout.
  ParaView 6.2 ships Apple Silicon (macOS 11) and Intel (macOS 10.15),
  each also as an `.unsigned.dmg`.

What "unsigned" means on a Mac, from Apple's own pages:

- On Apple Silicon every program must carry a signature to run at all,
  but an ad-hoc one, made with no Apple account, is enough (macOS 11
  release notes, 63733266). The linker signs ad hoc by itself; changing
  a library's paths after linking breaks that signature, so every file
  is signed ad hoc again after, as FreeCAD does. This is not a choice:
  without it the app does not start.
- A downloaded app that is not notarized is stopped by Gatekeeper the
  first time. Since macOS 15 the user can no longer Control-click it
  open: they go to System Settings, Privacy & Security, and press Open
  Anyway (Apple developer news, 2024-08-06). The README's download
  section says so in one line.

## Question 1: where macOS's ccx comes from

- **A. Our recipe**, as David chose for Windows (2026-12-20): the same
  ccx 2.23 source, built by tools/build-ccx.sh with conda-forge's
  gfortran (16.2 for Apple Silicon) in the environment the build already
  uses, with the reference BLAS and LAPACK, checked against the 40
  committed fixture decks (tools/ccx-check-fixtures.py) as on Windows.
  Same source and recipe on all three platforms.
- **B. conda-forge's calculix package**, as FreeCAD carries it: 2.23
  (build 8, 2026-09-28) or 2.24 (2026-11-22) for Apple Silicon and Intel.
  Less to build; it links conda-forge's BLAS (OpenBLAS unless pinned)
  and LLVM's OpenMP, so its results would be checked against the
  fixtures just the same, and it is built by a recipe we do not keep.

Recommended: A, for the reason David gave for Windows: one recipe, so
one ccx, everywhere. **David chose A (2026-12-22), then B the same
day.** A built as far as the link on the macos-15 runner (GNU make from
conda-forge, as SPOOLES's inner makes need; conda-forge's gcc as the C
compiler; pthread and libm from libSystem), but its job then waited in
vain for an Apple silicon runner five times running ("not acquired",
capacity), and David switched: "one more attempt, then we switch".

What B is, read from conda-forge's recipe (calculix-feedstock): 2.23
build 8 comes from recipe commit 48e18e0 (2026-09-28); it patches the
released source (crashes on malformed input, and for 2.24 two fixes
that change fluid-network results), builds the multithreaded makefile,
and takes SPOOLES and LLVM's OpenMP from conda-forge. So the Mac's ccx is
not built from the same source as Linux's and Windows's: the 40 fixture
decks are its check, as for A, and the source offered for it is
conda-forge's recipe with its patches beside ccx_2.23.src.tar.bz2
(NOTICE). The pieces of A stay on the ports branch (674af80).

## Question 2: which Macs

- **Apple Silicon only** (arm64, macos-15 runner): one build, one image.
- **Apple Silicon and Intel**, as FreeCAD and ParaView both ship:
  GitHub has Intel runners (macos-15-intel, macos-26-intel; runner-images
  README, 2026-12-20). The same scripts run on both; it doubles the
  macOS CI time (about an hour a run).

Recommended: both, as the two programs GridForge sits between do. Built
Apple Silicon first; Intel joined the matrix on 2026-12-22, when GitHub had
no Apple silicon runner for the conda-forge ccx three times running.
**David chose both (2026-12-22)**, Apple Silicon first.

## Steps

1. ccx for macOS, by the answer to question 1, solving the 40 fixture
   decks to ccx 2.23's results, as on Windows. Since 2026-12-22:
   conda-forge's (calculix=2.23=*_8, netlib BLAS and LAPACK) in the
   macOS job's own environment, taken with its libraries by
   tools/macos/ccx-from-conda.sh, checked against the fixtures with the
   environment moved away, carried in the app (its libraries in
   Frameworks); the smoke test solves the box with it. To do: the
   release page carries conda-forge's recipe and patches beside the
   source.
2. GridForge.app: the programs in Contents/MacOS; every library they
   load in Contents/Frameworks, found by rpath; Qt's cocoa and SVG
   plugins in Contents/PlugIns; the CalculiX toolkit with ccx; NOTICE,
   LICENSE and licenses/ in Contents/Resources. By CMake's own install
   rules, as on Windows (GF_INSTALL_RUNTIME's runtime dependency set),
   which is the walk ParaView's superbuild_apple_create_app makes, then
   every file signed ad hoc. NOTICE gains "macOS:" file patterns, and
   check-notice.py fails on a library no part names. smoke-test as on
   Windows: --version, the box solved by the ccx it carries, the window.
3. The .dmg by CPack's DragNDrop generator (ParaView's), with a link to
   Applications beside the app; FreeCAD's dmgbuild is the other way.
   Made on every ports run, kept by release.yml on a version tag.
   **Green on Apple silicon, 2026-12-21 (aa4ecd3)**: 90 MB. No
   license agreement on mounting (CPack's default since CMake 3.23):
   LICENSE and NOTICE are in the app. Since 2026-12-21 its window as
   ParaView's: a background (resources/macos/dmg-background.svg, made a
   1x and 2x TIFF by tools/make-icons.py) and the app and Applications
   placed by Finder (resources/macos/dmg-setup.scpt, ParaView's script);
   the app carries GridForge's icon (Resources/GridForge.icns).
4. A test as a user gets it: the .dmg mounted (hdiutil), the app copied
   out, run, the box solved, the window opened. Written as
   tools/macos/dmg-test.sh: mounted, GridForge.app and the Applications
   link in it, the app copied out with ditto, smoke-test.sh on the copy
   (the box meshed until ccx is in it). **Green, 2026-12-21.**

   **Green on Apple silicon, 2026-12-21 (aa4ecd3)**: 155 Mach-O files
   load only the app's own libraries and macOS's, signed ad hoc; NOTICE
   names all 272 dylibs; --version, the box meshed, the window. The
   install prefix is GridForge.app/Contents: GridForge and gf-study in
   MacOS, so the ../lib and ../share they already look in stay inside
   the app (licenses and NOTICE in share/doc/gridforge, as on Linux and
   Windows, not Resources). On macOS CMake finds a program's libraries
   only through its own rpaths (CMake's file(GET_RUNTIME_DEPENDENCIES),
   Apple platforms), so the install copies them through the build's
   rpaths, and tools/macos/fix-bundle.py then removes those, adds one to
   Frameworks, fails if any load is not found in the app, and signs
   every file and the app ad hoc. qt.conf in Resources sends Qt to
   PlugIns. NOTICE's "macOS:" lines are written from the Windows ones;
   the first run says which dylibs they miss. tools/macos/smoke-test.sh
   moves conda-forge's lib aside, then: --version, the box meshed with
   Netgen, the window open for 20 s, the plugins and licenses in place,
   the signature verified.

   **On an Intel Mac, 2026-12-23**: nothing is signed by the linker
   there, so the app's main program is signed last, with the app
   (codesign refuses it while another program in the app is unsigned).

Step 2 does not wait for the answers: GridForge.app without ccx on
Apple Silicon first, ccx added by question 1, Intel by question 2.
