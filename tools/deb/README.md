# The .deb packages

    tools/deb/make-deb.sh          # into dist/deb/

Builds, from the commit checked out, a Debian source package and six
binary packages for Ubuntu 26.04 and newer (packaging/debian):

| package | holds |
|---|---|
| `gridforge` | the window and `gf-study`; GridForge's Netgen, privately in `/usr/lib/gridforge` |
| `gridforge-calculix` | the CalculiX toolkit: its manifest, adapter and ccx 2.24 in `/usr/lib/gridforge/toolkits/calculix` |
| `gridforge-gmsh` | the Gmsh toolkit: its manifest and adapter in `/usr/lib/gridforge/toolkits/gmsh`; Gmsh itself from the archive (`gmsh`, 4.14.0 in 26.04) |
| `gridforge-openfoam` | the OpenFOAM® toolkit: its manifest and adapter (`gf-openfoam`) in `/usr/lib/gridforge/toolkits/openfoam`, solving by OpenFOAM®'s solid solver; OpenFOAM itself from the OpenFOAM Foundation's packages (`openfoam14`), not the archive |
| `gridforge-febio` | the FEBio toolkit: its manifest and adapter (`gf-febio`) in `/usr/lib/gridforge/toolkits/febio`; and FEBio 4.13 itself, `febio4`, with MUMPS and MMG built in |
| `gridforge-opencfs` | the openCFS toolkit: its manifest and adapter (`gf-opencfs`) in `/usr/lib/gridforge/toolkits/opencfs`; and openCFS 26.12 itself, `cfs`, with its schemas in `xml` |

`gridforge` recommends `gridforge-calculix` and suggests `gridforge-gmsh`, `gridforge-openfoam`, `gridforge-opencfs` and `gridforge-febio`
(toolkits are optional, tenet 11). Everything else (Qt, VTK, OpenCASCADE, yaml-cpp, ARPACK,
LAPACK) comes from the archive. The source package carries Netgen, ccx,
SPOOLES, openCFS, FEBio, MMG and MUMPS as component tarballs, so it holds the source of the ccx it
ships.

    sudo apt install ./dist/deb/gridforge_1.1.0-1~dev1_amd64.deb ./dist/deb/gridforge-calculix_1.1.0-1~dev1_amd64.deb

Not yet "the Debian way" (David, 2026-11-18): Netgen and ccx are carried,
not taken from the archive, because the archive's versions are older
than GridForge's. `packaging/debian/README.source` says what has to be
true to change that, and that it is a change to `debian/control` and
`debian/rules` only.

First built 2026-11-18: lintian with no errors and five warnings (no
manual pages yet; an initial upload closes no bug, which matters only for
an archive upload; ccx built without debug symbols). Unpacked, its
`gf-study` solved the box with its ccx 2.23, and its window ran.

## A release

Beside the packages on the release page, also:

- `ccx_2.24.src.tar.bz2` and `spooles.2.2.tgz`, exactly as
  `tools/build-ccx.sh` fetched them (`build-ccx/downloads/`; their SHA-256
  are in the script): the source of the ccx the packages carry, which ccx's
  license (GPL-2.0, section 3(a)) asks to accompany it;
- `tools/build-ccx.sh` and `tools/ccx-make.sh`, which say how that source
  was built;
- `ccx_2.24-gridforge-repairs.tar.gz`, `tools/ccx-patches/`: what is
  changed in it (section 2(a) asks that it is said).

There is no AppImage after 1.0 (David, 2027-01-01): each solver is a .deb of its
own, which an AppImage could not use. 1.0's stays on its release page.
