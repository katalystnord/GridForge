# The AppImage

GridForge as one file that runs on Linux distributions at least as new as
the one it was built on, ccx included (David, 2026-11-18).

    tools/appimage/make-appimage.sh            # into dist/
    tools/appimage/smoke-test.sh dist/GridForge-<version>-x86_64.AppImage

`make-appimage.sh` builds Netgen (`tools/build-netgen.sh`) and ccx 2.24
(`tools/build-ccx.sh`, from its released source at a pinned SHA-256),
and openCFS (`tools/build-opencfs.sh`), then GridForge in Release, and packs them with linuxdeploy and its Qt
plugin (pinned as TenSense's). Inside:

```
usr/bin/GridForge, gf-study
usr/lib/gridforge/toolkits/calculix/  toolkit.json, gf-calculix, ccx
usr/share/doc/gridforge/                LICENSE, NOTICE, README.md
usr/lib/gridforge/toolkits/opencfs/   toolkit.json, gf-opencfs, cfs, xml (its schemas)
usr/share/doc/ccx/                      gpl-2.0.txt, LOGBOOK, README.INSTALL
usr/share/doc/opencfs/                  openCFS's license, and those of its parts
usr/share/doc/<package>/copyright        each library's own, from Ubuntu
usr/lib/                                Qt, VTK, OpenCASCADE, Netgen, ARPACK, ...
```

The adapter finds the ccx beside it; GridForge finds the toolkits
installed beside it before any source tree.

`smoke-test.sh` runs the AppImage as a user would: it says its version,
solves the box study with the ccx it carries (no `GF_CCX`, no ccx on
PATH) and the copper busbar with the openCFS it carries, and carries both's
licenses and GridForge's NOTICE.

## A release

Beside the AppImage on the release page, also:

- `ccx_2.24.src.tar.bz2` and `spooles.2.2.tgz`, exactly as
  `tools/build-ccx.sh` fetched them (`build-ccx/downloads/`; their SHA-256
  are in the script): the source of the ccx it carries, which ccx's
  licence (GPL-2.0, section 3(a)) asks to accompany it;
- `tools/build-ccx.sh` and `tools/ccx-make.sh`, which say how that source
  was built;
- `ccx_2.24-gridforge-repairs.tar.gz`, `tools/ccx-patches/`: what is
  changed in it (section 2(a) asks that it is said);
- `GridForge-<version>-linux-library-sources.tar`, from
  `library-sources.sh`: the source packages of the GPL and LGPL libraries
  the AppImage carries from Ubuntu, in the versions it carries.

First built 2026-11-18: 110 MB, GridForge 0.0.1, on Ubuntu 26.04; its
window opened on a private X server, and the box solved by its ccx.
