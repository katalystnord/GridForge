#!/usr/bin/env python3
"""The hot tube against the textbook, from ccx's own job.frd.

    python3 check.py STUDY/steps/solve/runs/1/work/job.frd
"""
import math
import sys

A, B, L = 20.0, 40.0, 10.0           # mm
HOT, COLD = 393.15, 293.15           # K
E, NU, ALPHA, K = 210000.0, 0.3, 1.2e-5, 50.0


def blocks(path):
    """The nodes, then each result block by its name: {node: [values]}."""
    nodes, found, now, name = {}, {}, None, None
    with open(path) as f:
        for line in f:
            if line.startswith("    2C"):
                now = nodes
            elif line.startswith(" -4"):
                name = line.split()[1]
                now = found[name] = {}
            elif line.startswith(" -3"):
                now = None
            elif line.startswith(" -1") and now is not None:
                rest = line[13:].rstrip("\n")
                now[int(line[3:13])] = [float(rest[i:i + 12]) for i in range(0, len(rest), 12)]
    return nodes, found


def temperature(r):
    return COLD + (HOT - COLD) * math.log(B / r) / math.log(B / A)


def hoop(r):
    lo = math.log(B / A)
    return (ALPHA * E * (HOT - COLD) / (2 * (1 - NU) * lo)
            * (1 - math.log(B / r) - A**2 / (B**2 - A**2) * (1 + B**2 / r**2) * lo))


nodes, found = blocks(sys.argv[1])
off = 0.0
at = {A: [], B: []}
worst = 0.0
for n, (x, y, z) in nodes.items():
    r = math.hypot(x, y)
    off = max(off, abs(found["NDTEMP"][n][0] - temperature(r)))
    sxx, syy, szz, sxy = found["STRESS"][n][:4]
    c, s = x / r, y / r
    got = sxx * s * s + syy * c * c - 2 * sxy * s * c
    worst = max(worst, abs(got - hoop(r)))
    for radius in at:
        if abs(r - radius) < 1e-3:
            at[radius].append(got)
heat = 2 * math.pi * K * L * (HOT - COLD) / math.log(B / A) / 4
inside = sum(v[0] for n, v in found["RFL"].items() if abs(math.hypot(*nodes[n][:2]) - A) < 1e-3)
print(f"temperature: at most {off:.3g} K off anywhere")
print(f"heat through the quarter: {inside:.1f} mW, by hand {heat:.1f}")
for radius, name in ((A, "inside"), (B, "outside")):
    v = at[radius]
    print(f"hoop stress {name}: {sum(v) / len(v):.2f} MPa (nodes {min(v):.2f} to {max(v):.2f}), "
          f"by hand {hoop(radius):.2f}")
print(f"hoop stress: at most {worst:.3g} MPa off anywhere")
ok = off < 0.05 and abs(inside / heat - 1) < 1e-3 and all(
    abs(sum(v) / len(v) / hoop(radius) - 1) < 0.02 for radius, v in at.items())
print("agrees" if ok else "DOES NOT AGREE")
sys.exit(0 if ok else 1)
