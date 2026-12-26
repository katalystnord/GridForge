# The .deb packages

    tools/deb/make-deb.sh          # into dist/deb/

Builds, from the commit checked out, a Debian source package and three
binary packages for Ubuntu 26.04 and newer (packaging/debian):

| package | holds |
|---|---|
| `gridforge` | the window and `gf-study`; GridForge's Netgen, privately in `/usr/lib/gridforge` |
| `gridforge-calculix` | the CalculiX toolkit: its manifest, adapter and ccx 2.24 in `/usr/lib/gridforge/toolkits/calculix` |
| `gridforge-gmsh` | the Gmsh toolkit: its manifest and adapter in `/usr/lib/gridforge/toolkits/gmsh`; Gmsh itself from the archive (`gmsh`, 4.14.0 in 26.04) |
| `gridforge-openfoam` | the OpenFOAM® toolkit: its manifest and adapter (`gf-openfoam`) in `/usr/lib/gridforge/toolkits/openfoam`, solving by OpenFOAM®'s solid solver; OpenFOAM itself from the OpenFOAM Foundation's packages (`openfoam14`), not the archive |
| `gridforge-opencfs` | the openCFS toolkit: its manifest and adapter (`gf-opencfs`) in `/usr/lib/gridforge/toolkits/opencfs`; openCFS itself from opencfs.org or `tools/build-opencfs.sh` |

`gridforge` recommends `gridforge-calculix` and suggests `gridforge-gmsh`, `gridforge-openfoam` and `gridforge-opencfs`
(toolkits are optional, tenet 11). Everything else (Qt, VTK, OpenCASCADE, yaml-cpp, ARPACK,
LAPACK) comes from the archive. The source package carries Netgen, ccx
and SPOOLES as component tarballs, so it holds the source of the ccx it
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
