#!/usr/bin/env python3
# What GridForge's repairs to CalculiX mend (tools/ccx-patches), each on a small
# deck whose answer is known beforehand, solved by the ccx given:
#
#   python3 test_ccx_repairs.py CCX OUT
#   python3 test_ccx_repairs.py --rubbing GF_STUDY FIXTURES OUT
#
# The second: two blocks that rub, solved in 1, 10 and 50 increments through gf-study
# by the ccx GF_CCX names; the friction by hand.
#
# A released ccx 2.24 fails every one of them (see tests/CMakeLists.txt).
import glob
import json
import math
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

E, NU = 210000.0, 0.3
STEEL = f"*MATERIAL,NAME=M\n*ELASTIC\n{E},{NU}\n*DENSITY\n7.85e-9\n*SOLID SECTION,ELSET=E,MATERIAL=M\n"
EULER = math.pi**2 * E * 10**4 / 12 / (4 * 200**2)  # a column 10 x 10 x 200 mm, held at its foot


def box(nx, ny, nz, lx, ly, lz, first=0, x0=0.0, name="E"):
    """Bricks (C3D8I); its deck's text, the nodes of its foot and of its top."""
    def node(i, j, k):
        return first + 1 + i + (nx + 1) * (j + (ny + 1) * k)
    t = "*NODE,NSET=ALL\n"
    for k in range(nz + 1):
        for j in range(ny + 1):
            for i in range(nx + 1):
                t += f"{node(i, j, k)},{x0 + lx * i / nx!r},{ly * j / ny!r},{lz * k / nz!r}\n"
    t += f"*ELEMENT,TYPE=C3D8I,ELSET={name}\n"
    e = first
    for k in range(nz):
        for j in range(ny):
            for i in range(nx):
                e += 1
                ids = [e] + [node(i + a, j + b, k + c) for c in (0, 1) for a, b in ((0, 0), (1, 0), (1, 1), (0, 1))]
                t += ",".join(map(str, ids)) + "\n"
    def level(k):
        return [node(i, j, k) for j in range(ny + 1) for i in range(nx + 1)]
    return t, level(0), level(nz)


body, foot, top = box(2, 2, 20, 10.0, 10.0, 200.0)
COLUMN = body + STEEL + "*BOUNDARY\n" + "".join(f"{n},1,3\n" for n in foot)
NOT_HELD = body + STEEL + f"*BOUNDARY\n{foot[0]},3,3\n"


def force(newtons, op=""):
    return f"*CLOAD{op}\n" + "".join(f"{n},3,{-newtons / len(top)!r}\n" for n in top)


def buckling(newtons, kind="", op=""):
    return f"*STEP{kind}\n*BUCKLE\n3\n{force(newtons, op)}*END STEP\n"


def static(newtons):
    return f"*STEP\n*STATIC\n{force(newtons)}*END STEP\n"


FREQUENCY = "*STEP,PERTURBATION\n*FREQUENCY\n1\n*END STEP\n"


def struck(name1, name2):
    """Two cubes drawn 2 %, of Johnson-Cook metals that yield at 200 and 800 MPa."""
    a, _, ta = box(1, 1, 1, 1.0, 1.0, 1.0, name="A")
    b, _, tb = box(1, 1, 1, 1.0, 1.0, 1.0, first=100, x0=5.0, name="B")
    t = a + b
    for name, yields in ((name1, 200), (name2, 800)):
        t += (f"*MATERIAL,NAME={name}\n*ELASTIC\n200000,0.3\n*DENSITY\n7.85e-9\n*PLASTIC,HARDENING=JOHNSON COOK\n"
              f"{yields},0,1,1,1.e10,1.e9\n*RATE DEPENDENT,TYPE=JOHNSON COOK\n0,1\n")
    t += f"*SOLID SECTION,ELSET=A,MATERIAL={name1}\n*SOLID SECTION,ELSET=B,MATERIAL={name2}\n*BOUNDARY\n"
    for n in (0, 100):
        t += f"{n + 1},1,3\n{n + 2},2,3\n{n + 3},3,3\n{n + 4},3,3\n{n + 3},1,1\n"
    t += "*STEP,NLGEOM\n*STATIC\n0.05,1\n*BOUNDARY\n" + "".join(f"{n},3,3,0.02\n" for n in ta + tb)
    return t + "*EL PRINT,ELSET=B\nS\n*END STEP\n"


LOADS = [EULER * r for r in (1e-3, 0.9, 1.1, 3, 30, 1000)]
decks = {f"buckling-{k}": COLUMN + buckling(f) for k, f in enumerate(LOADS)}
decks["pressed-first"] = COLUMN + static(6000) + buckling(50000, ",PERTURBATION", ",OP=NEW")
decks["pressed-past-it"] = COLUMN + static(15000) + buckling(100, ",PERTURBATION", ",OP=NEW")
decks["not-held"] = NOT_HELD + buckling(20000)
decks["rings"] = COLUMN + static(1000) + FREQUENCY
decks["rings-after-buckling"] = COLUMN + static(1000) + buckling(9000, op=",OP=NEW") + FREQUENCY
decks["names-apart"] = struck("STEEL_A", "IRON_B")
decks["names-alike"] = struck("STEEL_PLATE_A", "STEEL_PLATE_B")


def solve(name):
    d = os.path.join(out, name)
    os.makedirs(d, exist_ok=True)
    dat = os.path.join(d, "a.dat")
    if os.path.exists(dat):
        os.remove(dat)
    with open(os.path.join(d, "a.inp"), "w") as f:
        f.write(decks[name])
    with open(os.path.join(d, "a.log"), "w") as log:
        ended = subprocess.run([ccx, "-i", "a"], cwd=d, stdout=log, stderr=subprocess.STDOUT, timeout=300,
                               env=dict(os.environ, OMP_NUM_THREADS="1")).returncode
    text = open(dat).read() if os.path.exists(dat) else ""
    return name, (ended, text, open(os.path.join(d, "a.log"), errors="replace").read())


failures = 0


def check(what, good):
    global failures
    print(f"{'ok  ' if good else 'FAIL'} {what}")
    failures += not good


def factors(name):
    return [float(x) for x in re.findall(r"^\s+\d+\s+(-?\d\.\d+E[+-]\d+)\s*$", solved[name][1], re.M)]


def hertz(name):
    rows = re.findall(r"^\s+1\s+\S+\s+\S+\s+(\d\.\d+E[+-]\d+)\s+\S+\s*$", solved[name][1], re.M)
    return float(rows[-1]) if rows else 0.0


def drawn(name):
    rows = re.findall(r"^\s+101\s+1\s+\S+\s+\S+\s+(\S+)", solved[name][1], re.M)
    return float(rows[-1]) if rows else 0.0


def friction(frd):
    """What the first block's side y = 0, held still, gives against the rubbing, last in the .frd."""
    at, force, block, elements = {}, {}, "", []
    for line in open(frd):
        if line.startswith("    2C"):
            block = "nodes"
        elif line.startswith("    3C"):
            block = "elements"
        elif block == "elements" and line.startswith(" -1"):
            elements.append([])
        elif block == "elements" and line.startswith(" -2"):
            elements[-1] += [int(line[k:k + 10]) for k in range(3, len(line.rstrip()), 10)]
        elif line.startswith(" -4"):
            block = line.split()[1]
            if block == "FORC":
                force = {}
        elif line.startswith(" -1") and block in ("nodes", "FORC"):
            (at if block == "nodes" else force)[int(line[3:13])] = [float(line[13 + 12 * k:25 + 12 * k]) for k in range(3)]
        elif line.startswith(" -3"):
            block = ""
    # The blocks have nodes at the same places where they meet: told apart by their elements.
    first = {n for e in elements if all(at[n][0] < 10.0001 for n in e) for n in e}
    return sum(force[n][1] for n in first if n in force and abs(at[n][1]) < 1e-6)


def rubbing(study, fixtures, folder):
    """Two 10 mm blocks pressed together with 21000 N while one slides 0.24 mm along y. The contact gives
    210 MPa per mm of slip over its 100 mm2: 210 x 100 x 0.24 = 5040 N, less 3 to 5 % by which the
    steel itself gives way and the edges slide early. It would slide at 0.3 x 21000 = 6300 N: near enough for the fault to show."""
    with open(os.path.join(fixtures, "calculix", "box-contact", "push.json")) as f:
        whole = json.load(f)
    setup = whole["setup"]
    setup["groups"]["Side"] = {"faces": [3]}
    setup["groups"]["Other side"] = {"faces": [9]}
    setup["materials"]["Steel"]["values"]["PoissonRatio"] = 0
    setup["contact"][0].update({"friction": 0.3, "stick slope": 210})
    push = setup["steps"][0]
    push["loads"].append({"group": "Other side", "displacement": {"y": 0.24}})

    def one(increments):
        d = os.path.join(folder, str(increments))
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
        mine = json.loads(json.dumps(whole))
        mine["setup"]["steps"][0]["increments"] = {"initial": 1 / increments, "max": 1 / increments, "period": 1}
        with open(os.path.join(d, "study.json"), "w") as f:
            json.dump(mine, f)
        with open(os.path.join(d, "said"), "w") as said:
            ended = subprocess.run([study, "solve", os.path.join(d, "study.json"), os.path.join(fixtures, "step", "twoboxes.step"),
                                    "--size", "5", "--order", "2", "-o", os.path.join(d, "out")],
                                   stdout=said, stderr=subprocess.STDOUT, timeout=500).returncode
        frd = glob.glob(os.path.join(d, "out", "**", "*.frd"), recursive=True)
        return increments, ended, friction(frd[0]) if ended == 0 and frd else 0.0

    with ThreadPoolExecutor(3) as pool:
        for increments, ended, force in pool.map(one, (1, 10, 50)):
            check(f"in {increments} increment(s) the rubbing gives {abs(force):.2f} N, by hand 5040", ended == 0 and abs(abs(force) / 5040 - 1) < 0.07)
    print(f"{failures} failed")
    sys.exit(1 if failures else 0)


if len(sys.argv) == 5 and sys.argv[1] == "--rubbing":
    rubbing(*(os.path.abspath(a) for a in sys.argv[2:]))
if len(sys.argv) != 3:
    sys.exit("usage: test_ccx_repairs.py CCX OUT")
ccx, out = (os.path.abspath(a) for a in sys.argv[1:])
with ThreadPoolExecutor(4) as pool:
    solved = dict(pool.map(solve, decks))

for k, load in enumerate(LOADS):
    f = factors(f"buckling-{k}")
    first = f[0] * load if f else 0
    check(f"a column under {load / EULER:g} times its buckling load buckles at {first:.1f} N, by Euler {EULER:.1f}",
          abs(first / EULER - 1) < 0.01)
f = factors("pressed-first")
first = f[0] * 50000 if f else 0
check(f"pressed with 6000 N before, it carries {first:.1f} N more, by Euler {EULER - 6000:.1f}",
      abs(first / (EULER - 6000) - 1) < 0.02)
for name, what in (("pressed-past-it", "pressed past its buckling load before the step"), ("not-held", "not held")):
    ended, _, log = solved[name]
    check(f"a column {what} gets no factor, and is told why",
          ended != 0 and not factors(name) and "not positive definite" in log)
a, b = hertz("rings"), hertz("rings-after-buckling")
check(f"it rings at {a:.4f} Hz, and after a buckling step at {b:.4f}", a > 0 and abs(b / a - 1) < 1e-6)
a, b = drawn("names-apart"), drawn("names-alike")
check(f"the second metal yields at 800 MPa: {a:.1f}, and {b:.1f} where the two names begin alike",
      abs(a / 800 - 1) < 0.02 and abs(b / 800 - 1) < 0.02)
print(f"{failures} failed")
sys.exit(1 if failures else 0)
