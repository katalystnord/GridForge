#!/usr/bin/env python3
# check-notice.py -- every shared library in GridForge's Windows or macOS
# install is named by a part in NOTICE ("Windows:" lines name DLLs,
# "macOS:" lines dylibs), so no library ships unaccounted for.
#
#   python tools/check-notice.py INSTALLED [NOTICE]
#
# NOTICE lists each third-party part once, with its copyright line and
# license; the license texts are kept once each, in licenses/ (David,
# 2026-12-20). Fails, naming them, if any library matches no part. A part
# whose files are not in the install is said, not failed: the list covers
# every platform.

import fnmatch
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
# Which NOTICE lines name which files
KINDS = {"Windows": (".dll", ".exe"), "macOS": (".dylib",)}


def patterns(notice, platform):
    found = []
    with open(notice, encoding="utf-8") as f:
        for line in f:
            m = re.search(platform + r":\s*(.*)$", line)
            if m:
                found += [w for w in m.group(1).split() if w.lower().endswith(KINDS[platform])]
    return found


def matches(name, pattern):
    return fnmatch.fnmatch(name.lower(), pattern.lower())


def main():
    if len(sys.argv) not in (2, 3):
        print("usage: check-notice.py INSTALLED [NOTICE]", file=sys.stderr)
        return 2
    tree = sys.argv[1]
    notice = sys.argv[2] if len(sys.argv) == 3 else os.path.join(HERE, "..", "NOTICE")
    files = [os.path.join(root, f) for root, _, names in os.walk(tree) for f in names]
    dlls = [f for f in files if f.lower().endswith(".dll")]
    dylibs = [f for f in files if f.lower().endswith(".dylib")]
    platform, ext, libs = ("macOS", ".dylib", dylibs) if dylibs else ("Windows", ".dll", dlls)
    named = patterns(notice, platform)
    unnamed = [d for d in libs if not any(matches(os.path.basename(d), p) for p in named)]
    unused = [p for p in named if p.lower().endswith(ext)
              and not any(matches(os.path.basename(d), p) for d in libs)]
    for p in unused:
        print(f"check-notice.py: NOTICE names {p}, not in this install")
    if unnamed:
        print(f"check-notice.py: these {ext} files are in no part of NOTICE: "
              + ", ".join(sorted(os.path.relpath(d, tree).replace("\\", "/") for d in unnamed)), file=sys.stderr)
        return 1
    print(f"check-notice.py: all {len(libs)} {ext} files are named in NOTICE")
    return 0


if __name__ == "__main__":
    sys.exit(main())
