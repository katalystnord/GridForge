#!/usr/bin/env python3
# ccx-check-fixtures.py -- solve every committed CalculiX fixture deck
# (tests/fixtures/calculix/*/*.inp) with the ccx given, and compare what it
# writes with the committed .frd, which a released ccx 2.23 wrote.
#
#   python3 tools/ccx-check-fixtures.py CCX [TOLERANCE]
#
# Every value of every results block is compared against the largest value
# of its block: |ours - committed| <= TOLERANCE x that largest value
# (default 1e-4; the .frd prints six digits). A block whose committed
# values are all below 1e-9 is a zero field written as rounding noise
# (box-foam's ERROR, of a uniform compression): ours must be below 1e-9
# too. For ERROR, ccx's own estimate of how far off its stresses are, zero is
# below 1e-6: box-contact's and box-tied's are 3e-8, of a uniform stress, and
# an Apple Silicon Mac rounds them otherwise in the fourth digit (2026-12-26).
# Each results block's step value (time, or a buckling factor or
# frequency) is compared as a number, to TOLERANCE of itself. The mesh
# blocks and the rest of the headers must match as text, the date, time,
# host and compile time aside.
#
# Modes of one repeated eigenvalue (column-buckle's first two: the square
# column bends the same about either axis) are any mix of each other, and
# a rounding difference mixes them differently: there each of ours must
# lie in the span of the committed ones, and each committed one in the
# span of ours, to TOLERANCE of its length.
#
# The one shape not compared: the column decks' third mode (CUT_PAIRS).
# It is one of the pair of second bending modes, about x and about y; the
# decks ask for 3 modes, so its partner is not computed (asked for 4,
# ccx gives 95786.14 and 95791.25, checked 2026-12-20) and its shape is
# any mix of the two. Its factor is still compared.
#
# Not to the last digit everywhere, on purpose: on Windows (MinGW's math
# library and compiler) the buckling factors move in the 6th digit, within
# the accuracy ccx's eigenvalue solver stops at; on Linux, ours matches
# every committed value to the last digit printed (2026-12-20). Each deck is solved in a copy of its folder; the
# fixtures are not touched. Says the largest difference found per deck, and
# fails if any deck fails, or if no deck was compared.
#
# Built for step 1 of docs/windows-installer.md: the ccx built on Windows
# solves the same decks to the same numbers as the ccx the fixtures were
# solved with.

import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FIXTURES = os.path.join(HERE, "..", "tests", "fixtures", "calculix")
VARYING = ("    1UDATE", "    1UTIME", "    1UHOST", "    1UCOMPILETIME", "    1UDIR")
ZERO = 1e-9
ZERO_OF = {"ERROR": 1e-6}
REPEATED = 1e-3  # eigenvalues this close, relatively, are one repeated value
# Results blocks (counted from 1) that are one mode of a pair whose partner
# the deck does not ask for (see above): their factor is compared, not
# their shape.
CUT_PAIRS = {"column-buckle/buckle": {4}, "column-preload/preload": {5}}


def repeated(names, steps):
    """Each block index whose block is one of several of one repeated
    eigenvalue, to the indices of all of them."""
    groups = {}
    for i, (name, s) in enumerate(zip(names, steps)):
        if s == 0:
            continue
        same = [j for j, (m, r) in enumerate(zip(names, steps))
                if m == name and r != 0 and abs(r - s) <= REPEATED * abs(s)]
        if len(same) > 1:
            groups[i] = same
    return groups


def outside_span(vector, basis):
    """How much of vector lies outside the span of basis, relative to its length."""
    ortho = []
    for b in basis:
        w = list(b)
        for q in ortho:
            d = sum(x * y for x, y in zip(w, q))
            w = [x - d * y for x, y in zip(w, q)]
        n = sum(x * x for x in w) ** 0.5
        if n > 0:
            ortho.append([x / n for x in w])
    r = list(vector)
    for q in ortho:
        d = sum(x * y for x, y in zip(r, q))
        r = [x - d * y for x, y in zip(r, q)]
    length = sum(x * x for x in vector) ** 0.5 or 1.0
    return sum(x * x for x in r) ** 0.5 / length


def is_text(path):
    with open(path, "rb") as f:
        head = f.read(4096)
    return b"\0" not in head


def read_frd(path):
    """Text lines (mesh, headers), results blocks [(name, [values])] and
    each results block's step value."""
    texts, blocks, steps = [], [], []
    in_results = False
    with open(path, encoding="latin-1") as f:  # text mode: "\r\n" on Windows
        for raw in f:
            line = raw.rstrip("\n").rstrip("\r")
            if line.startswith(VARYING):
                continue
            if line.startswith("  100C"):
                steps.append(float(line[12:24]))
                line = line[:12] + "#" + line[24:]
            if line.startswith(" -4"):
                in_results = True
                blocks.append((line[3:].split()[0], []))
                continue
            if line.startswith(" -3"):
                in_results = False
                continue
            if in_results and line.startswith(" -1"):
                body = line[13:]
                values = blocks[-1][1]
                for i in range(0, len(body), 12):
                    field = body[i:i + 12].strip()
                    if field:
                        values.append(float(field))
                continue
            if in_results:
                continue  # " -5" component names: their text is compared below
            texts.append(line.rstrip())
    return texts, blocks, steps


def compare(ours, theirs, tolerance, cut=frozenset()):
    """None when they agree, else why not; and the largest relative difference."""
    t_ours, b_ours, s_ours = read_frd(ours)
    t_theirs, b_theirs, s_theirs = read_frd(theirs)
    if t_ours != t_theirs:
        for i, (a, b) in enumerate(zip(t_ours, t_theirs)):
            if a != b:
                return f"text differs at line {i + 1}: {a!r} != {b!r}", 0.0
        return f"text differs in length: {len(t_ours)} != {len(t_theirs)} lines", 0.0
    if [b[0] for b in b_ours] != [b[0] for b in b_theirs]:
        return "results blocks differ: %s != %s" % ([b[0] for b in b_ours], [b[0] for b in b_theirs]), 0.0
    worst, where = 0.0, ""
    for n, (x, y) in enumerate(zip(s_ours, s_theirs)):
        if abs(x - y) / (abs(y) or 1.0) > worst:
            worst = abs(x - y) / (abs(y) or 1.0)
            where = f"the step value of block {n + 1}: {x!r} != {y!r}"
    mixed = repeated([b[0] for b in b_theirs], s_theirs)
    for n, ((name, a), (_, b)) in enumerate(zip(b_ours, b_theirs)):
        if len(a) != len(b):
            return f"block {name}: {len(a)} values != {len(b)}", 0.0
        if n + 1 in cut:
            continue
        if n in mixed:
            group = mixed[n]
            off = max(outside_span(a, [b_theirs[k][1] for k in group]),
                      outside_span(b, [b_ours[k][1] for k in group]))
            if off > worst:
                worst = off
                where = f"block {n + 1} ({name}), a mode of a repeated eigenvalue, outside the span of its pair"
            continue
        scale = max((abs(v) for v in b), default=0.0)
        zero = ZERO_OF.get(name, ZERO)
        if scale < zero:
            if any(abs(v) >= zero for v in a):
                return f"block {n + 1} ({name}) is zero, below {zero}, but not ours", 0.0
            continue
        for i, (x, y) in enumerate(zip(a, b)):
            if abs(x - y) / scale > worst:
                worst = abs(x - y) / scale
                where = f"block {n + 1} ({name}, largest {scale:.5e}), value {i + 1}: {x:.5e} != {y:.5e}"
    if worst > tolerance:
        return f"values differ by {worst:.2e} (relative), most at {where}", worst
    return None, worst


def main():
    if len(sys.argv) not in (2, 3):
        print(__doc__ if __doc__ else "usage: ccx-check-fixtures.py CCX [TOLERANCE]", file=sys.stderr)
        return 2
    ccx = os.path.abspath(sys.argv[1])
    tolerance = float(sys.argv[2]) if len(sys.argv) == 3 else 1e-4
    failed, compared = [], 0
    for name in sorted(os.listdir(FIXTURES)):
        folder = os.path.join(FIXTURES, name)
        if not os.path.isdir(folder):
            continue
        for deck in sorted(os.listdir(folder)):
            if not deck.endswith(".inp"):
                continue
            job = deck[:-4]
            committed = os.path.join(folder, job + ".frd")
            with open(os.path.join(folder, deck), encoding="latin-1") as f:
                if not any(line.upper().startswith("*STEP") for line in f):
                    continue  # an included part, or a deck ccx refuses
            if not os.path.exists(committed) or not is_text(committed):
                continue
            with tempfile.TemporaryDirectory() as work:
                copy = os.path.join(work, name)
                shutil.copytree(folder, copy)
                os.remove(os.path.join(copy, job + ".frd"))
                run = subprocess.run([ccx, "-i", job], cwd=copy, capture_output=True,
                                     text=True, errors="replace")
                ours = os.path.join(copy, job + ".frd")
                if not os.path.exists(ours):
                    print(f"FAIL {name}/{job}: no .frd written (exit {run.returncode})")
                    print(run.stdout[-2000:])
                    failed.append(name)
                    continue
                why, worst = compare(ours, committed, tolerance, CUT_PAIRS.get(f"{name}/{job}", frozenset()))
            compared += 1
            if why:
                print(f"FAIL {name}/{job}: {why}")
                failed.append(name)
            else:
                print(f"ok   {name}/{job}: largest difference {worst:.1e} of its block's largest value")
    print(f"{compared} decks compared, {len(failed)} failed")
    return 1 if failed or compared == 0 else 0


if __name__ == "__main__":
    sys.exit(main())
