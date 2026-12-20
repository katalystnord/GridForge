#!/usr/bin/env python3
# collect-licenses.py -- every DLL in GridForge's Windows install tree, with
# the license of the package it came from (docs/windows-installer.md,
# step 2).
#
#   python tools/windows/collect-licenses.py INSTALLED CONDA_PREFIX
#
# Each DLL under INSTALLED/bin is looked up in CONDA_PREFIX's conda-meta
# (which package installed it), and that package's license files, from
# its unpacked copy's info/licenses, go into
# INSTALLED/share/doc/third-party/<package>/. Netgen's two DLLs are our
# fork's build (third_party/netgen/LICENSE). The MSVC runtime, put there by
# CMake from Visual Studio, is named as such. INSTALLED/share/doc/
# third-party/README.txt lists each package, its version, its license as
# conda-forge states it, and its DLLs. Fails when a DLL's package, or a
# package's license files, are not found: nothing ships unaccounted for.
#
# A package's unpacked copy is where conda-meta says, or else found by its
# name-version-build in the package cache under MAMBA_ROOT_PREFIX (or
# CONDA_PKGS_DIRS): an environment restored from a CI cache has no unpacked
# copies, and the ports workflow fetches them again first (micromamba
# create --download-only from the environment's explicit list).
#
# ccx's own DLLs, beside it in the CalculiX toolkit's folder, are MSYS2's:
# tools/build-ccx.sh carries their licenses (share/doc/ccx/licenses).

import glob
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.normpath(os.path.join(HERE, "..", ".."))
NETGEN = {"ngcore.dll", "nglib.dll"}
# A package whose build carries no license files, to the package of the
# same recipe and version that does: libfreetype6 2.15.0 h4182333_0 has
# none, freetype 2.15.0 has FreeType's (FTL, GPL-2.0), as libfreetype6's
# later builds do too (checked 2026-12-20).
SIBLING = {"libfreetype6": "freetype"}
MSVC = ("vcruntime140", "msvcp140", "concrt140", "vcomp140")


def main():
    if len(sys.argv) != 3:
        print("usage: collect-licenses.py INSTALLED CONDA_PREFIX", file=sys.stderr)
        return 2
    tree, prefix = sys.argv[1], sys.argv[2]
    owners = {}
    installed = {}
    for path in glob.glob(os.path.join(prefix, "conda-meta", "*.json")):
        with open(path, encoding="utf-8") as f:
            meta = json.load(f)
        installed[meta["name"]] = meta
        for name in meta.get("files", []):
            if name.lower().endswith(".dll"):
                owners.setdefault(os.path.basename(name).lower(), meta)

    cached = {}
    roots = [os.path.join(os.environ["MAMBA_ROOT_PREFIX"], "pkgs")] if os.environ.get("MAMBA_ROOT_PREFIX") else []
    roots += [d for d in os.environ.get("CONDA_PKGS_DIRS", "").split(os.pathsep) if d]
    for root in roots:
        for found in glob.glob(os.path.join(root, "**", "info", "licenses"), recursive=True):
            cached.setdefault(os.path.basename(os.path.dirname(os.path.dirname(found))), found)

    out = os.path.join(tree, "share", "doc", "third-party")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    packages, ours, msvc, missing = {}, [], [], []
    for dll in sorted(glob.glob(os.path.join(tree, "bin", "**", "*.dll"), recursive=True)):
        base = os.path.basename(dll).lower()
        if base in NETGEN:
            ours.append(base)
        elif base in owners:
            meta = owners[base]
            packages.setdefault(meta["name"], (meta, []))[1].append(os.path.relpath(dll, tree).replace("\\", "/"))
        elif base.startswith(MSVC):
            msvc.append(base)
        else:
            missing.append(base)
    if missing:
        print("collect-licenses.py: no package found for: " + ", ".join(missing), file=sys.stderr)
        return 1

    lines = ["The DLLs in this folder's program, and where each came from.",
             "Each package's license files are in the folder of its name here.",
             ""]
    def licenses_of(meta):
        found = os.path.join(meta.get("extracted_package_dir", ""), "info", "licenses")
        if meta.get("extracted_package_dir") and os.path.isdir(found):
            return found
        return cached.get(f"{meta['name']}-{meta['version']}-{meta['build']}", "")

    unlicensed = []
    for name in sorted(packages):
        meta, dlls = packages[name]
        found, note = licenses_of(meta), ""
        sibling = installed.get(SIBLING.get(name, ""))
        if not found and sibling and sibling["version"] == meta["version"]:
            found = licenses_of(sibling)
            note = f", its license files from {sibling['name']} {sibling['version']}, of the same recipe"
        if not found:
            unlicensed.append(name)
            continue
        shutil.copytree(found, os.path.join(out, name))
        lines.append(f"{name} {meta.get('version', '?')} (conda-forge), {meta.get('license', 'license not stated')}{note}:")
        lines += ["  " + d for d in dlls]
    if unlicensed:
        print("collect-licenses.py: no license files found for: " + ", ".join(unlicensed), file=sys.stderr)
        return 1
    if ours:
        os.makedirs(os.path.join(out, "netgen"))
        shutil.copy(os.path.join(SOURCE, "third_party", "netgen", "LICENSE"), os.path.join(out, "netgen"))
        lines.append("netgen (GridForge's fork, https://github.com/katalystnord/netgen), LGPL-2.1:")
        lines += ["  bin/" + d for d in ours]
    if msvc:
        lines.append("The Microsoft Visual C++ runtime, from Visual Studio, as Microsoft lets programs built with it redistribute it:")
        lines += ["  bin/" + d for d in msvc]
    with open(os.path.join(out, "README.txt"), "w", encoding="utf-8", newline="\r\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{sum(len(d) for _, d in packages.values()) + len(ours) + len(msvc)} DLLs: "
          f"{len(packages)} conda-forge packages, Netgen, and the MSVC runtime ({len(msvc)})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
