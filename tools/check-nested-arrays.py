#!/usr/bin/env python3
"""Refuse a JSON list of one list written in braces.

QJsonArray{QJsonArray{0.5}} is [[0.5]] under GCC, but [0.5] under Microsoft's
compiler and clang, which take it as a copy. Nothing warns, and the suite here
passes: only the Windows build shows it (2026-12-13 and again 2026-12-24).
Append instead: QJsonArray() << QJsonArray{0.5}.

Usage: check-nested-arrays.py [FOLDER]; exits 1 where one is found.
"""
import os
import re
import sys

START = re.compile(r"QJsonArray\s*\(?\s*\{\s*QJsonArray\s*([{(])")


def alone(text, at):
    """Whether the list opened at `at` is all its outer braces hold."""
    depth = 0
    for i in range(at, len(text)):
        depth += (text[i] in "{(") - (text[i] in "})")
        if depth == 0:
            return bool(re.match(r"\s*,?\s*\}", text[i + 1:]))
    return False


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    found = seen = 0
    for top in ("src", "tests"):
        for folder, _, files in os.walk(os.path.join(root, top)):
            for name in sorted(files):
                if not name.endswith((".cpp", ".h")):
                    continue
                seen += 1
                path = os.path.join(folder, name)
                with open(path, encoding="utf-8") as f:
                    text = re.sub(r"//[^\n]*", "", f.read())  # a comment may name it
                for m in START.finditer(text):
                    if alone(text, m.start(1)):
                        found += 1
                        print(f"{path}:{text.count(chr(10), 0, m.start()) + 1}: a list of one list in braces: "
                              "append it, QJsonArray() << QJsonArray{...}")
    if not seen:
        print(f"no source files under {root}")
    return 1 if found or not seen else 0


sys.exit(main())
