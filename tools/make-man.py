#!/usr/bin/env python3
"""gf-study's man page, made from what gf-study --help says.

Usage: tools/make-man.py GF-STUDY [--check]

Writes packaging/man/gf-study.1, or with --check says whether it is what
would be written. Written by hand the page fell behind: at 1.0's review it
lacked six commands (2026-12-26). As help2man does, made for our layout.
"""
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PAGE = ROOT / "packaging/man/gf-study.1"

ENDING = r""".SH ENVIRONMENT
.TP
.B GF_CCX
The ccx to solve with; else the one beside the CalculiX toolkit's
adapter, else ccx on PATH.
.TP
.B GF_FOAMRUN
OpenFOAM's foamRun to solve flows with; else the one installed in the
usual place.
.TP
.B GF_GMSH
The gmsh to mesh with; else gmsh on PATH.
.TP
.B GF_MESH_TRACE
When set, a fingerprint after each of the mesher's stages, on standard
error.
.SH SEE ALSO
.BR GridForge (1)
"""


def roff(text):
    text = text.replace("\\", "\\e").replace("-", "\\-")
    return "\\&" + text if text[:1] in ".'" else text


def page(said, version):
    lines = said.splitlines()
    commands, options, about, part = [], [], [], ""
    for line in lines:
        if line in ("Commands:", "Options:", "Arguments:"):
            part = line
        elif part == "Commands:" and line.startswith("  "):
            commands.append(re.split(r" {2,}", line.strip(), maxsplit=1))
        elif part == "Commands:" and line:
            about.append(line)
        elif part == "Options:" and line.startswith("  -"):
            options.append((re.split(r" {2,}", line.strip(), maxsplit=1) + [""])[:2])
        elif part == "Options:" and line.startswith("   "):
            options[-1][1] = (options[-1][1] + " " + line.strip()).strip()
    out = ['.TH GF\\-STUDY 1 "" "GridForge %s" "User Commands"' % version, ".SH NAME",
           "gf\\-study \\- GridForge, the meshing and simulation workbench, without a window", ".SH SYNOPSIS",
           ".B gf\\-study", ".I command file", ".RI [ options ]", ".SH DESCRIPTION",
           "The same work as the GridForge window, from the command line."]
    for line in about:
        out += [".PP", roff(line)]
    out.append(".SH COMMANDS")
    for name, what in commands:
        out += [".TP", ".B " + roff(name).replace('"', '\\(dq'), roff(what)]
    out.append(".SH OPTIONS")
    for name, what in options:
        out += [".TP", ".B " + roff(name), roff(what)]
    return "\n".join(out) + "\n" + ENDING


def main():
    said = subprocess.run([sys.argv[1], "--help"], capture_output=True, text=True, check=True).stdout
    version = re.search(r"^project\(GridForge VERSION ([0-9.]+)", (ROOT / "CMakeLists.txt").read_text(), re.M).group(1)
    made = page(said, version)
    if "--check" not in sys.argv:
        PAGE.write_text(made)
        return 0
    if PAGE.read_text() != made:
        print("packaging/man/gf-study.1 is not what gf-study --help says: run tools/make-man.py GF-STUDY")
        return 1
    if '"GridForge %s"' % version not in (ROOT / "packaging/man/GridForge.1").read_text():
        print("packaging/man/GridForge.1 is not of version " + version)
        return 1
    print("the man pages say what gf-study --help says, version " + version)
    return 0


sys.exit(main())
