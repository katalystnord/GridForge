#!/usr/bin/env python3
# check-notice.py -- every DLL in GridForge's Windows install is named by a
# part in NOTICE ("Windows:" lines), so no library ships unaccounted for.
#
#   python tools/windows/check-notice.py INSTALLED [NOTICE]
#
# NOTICE lists each third-party part once, with its copyright line and
# license; the license texts are kept once each, in licenses/ (David,
# 2026-12-20). Fails, naming them, if any DLL matches no part. A part
# whose files are not in the install is said, not failed: the list covers
# Linux and Windows both.

import fnmatch
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def patterns(notice):
    found = []
    with open(notice, encoding="utf-8") as f:
        for line in f:
            m = re.search(r"Windows:\s*(.*)$", line)
            if m:
                found += [w for w in m.group(1).split() if w.lower().endswith((".dll", ".exe"))]
    return found


def main():
    if len(sys.argv) not in (2, 3):
        print("usage: check-notice.py INSTALLED [NOTICE]", file=sys.stderr)
        return 2
    tree = sys.argv[1]
    notice = sys.argv[2] if len(sys.argv) == 3 else os.path.join(HERE, "..", "..", "NOTICE")
    named = patterns(notice)
    dlls = [os.path.join(root, f) for root, _, files in os.walk(tree) for f in files if f.lower().endswith(".dll")]
    unnamed = [d for d in dlls if not any(fnmatch.fnmatch(os.path.basename(d).lower(), p.lower()) for p in named)]
    unused = [p for p in named if p.lower().endswith(".dll")
              and not any(fnmatch.fnmatch(os.path.basename(d).lower(), p.lower()) for d in dlls)]
    for p in unused:
        print(f"check-notice.py: NOTICE names {p}, not in this install")
    if unnamed:
        print("check-notice.py: these DLLs are in no part of NOTICE: "
              + ", ".join(sorted(os.path.relpath(d, tree).replace("\\", "/") for d in unnamed)), file=sys.stderr)
        return 1
    print(f"check-notice.py: all {len(dlls)} DLLs are named in NOTICE")
    return 0


if __name__ == "__main__":
    sys.exit(main())
