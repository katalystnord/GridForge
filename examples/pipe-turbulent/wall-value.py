#!/usr/bin/env python3
# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""What omega in the cells at the wall does to OpenFOAM's friction in a pipe.

A thin wedge of the settled flow in this example's pipe, one cell long, its
two ends joined, driven to the mean speed; k-omega SST with the schemes and
wall functions GridForge writes. omegaWallFunction holds the wall cell at
6 nu / (beta1 y^2). Each column multiplies that by a factor (through beta1);
each number is the friction against Prandtl's law for smooth pipes. Needs
numpy and OpenFOAM 14; about a minute.

    python3 wall-value.py /opt/openfoam14 EMPTY_FOLDER
"""
import concurrent.futures
import importlib.util
import math
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("wall_spacing", os.path.join(HERE, "wall-spacing.py"))
ws = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ws)
R, NU = ws.R, ws.NU

SCHEMES = """ddtSchemes { default steadyState; }
gradSchemes { default Gauss linear; grad(U) leastSquares; limited cellLimited leastSquares 1; }
divSchemes { default none; div(phi,U) bounded Gauss linearUpwind limited;
  div(phi,k) bounded Gauss limitedLinear 1; div(phi,omega) bounded Gauss limitedLinear 1;
  div((nuEff*dev2(T(grad(U))))) Gauss linear; }
laplacianSchemes { default Gauss linear corrected; }
interpolationSchemes { default linear; }
snGradSchemes { default corrected; }
wallDist { method meshWave; }
"""
SOLUTION = """solvers {
  p { solver PCG; preconditioner DIC; tolerance 1e-08; relTol 0.05; }
  "(U|k|omega)" { solver smoothSolver; smoother symGaussSeidel; tolerance 1e-09; relTol 0.001; } }
SIMPLE { nNonOrthogonalCorrectors 1; consistent yes; residualControl {} pRefCell 0; pRefValue 0; }
relaxationFactors { equations { U 0.7; ".*" 0.5; } }
"""


def write(folder, name, text, kind="dictionary"):
    path = os.path.join(folder, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(f"FoamFile {{ version 2.0; format ascii; class {kind}; object {os.path.basename(name)}; }}\n{text}")


def solve(foam, folder, yplus, growth, speed, factor):
    """The friction against Prandtl's law, in %, and whether it had settled."""
    law = ws.prandtl(speed * 2 * R / NU)
    ut = speed * math.sqrt(law / 8)
    faces = ws.mesh(2 * yplus * NU / ut, growth)
    sizes = " ".join(f"({(b - a) / R:.10g} 1 1)" for a, b in reversed(list(zip(faces, faces[1:]))))
    x, y, long = R * math.cos(math.radians(2.5)), R * math.sin(math.radians(2.5)), 1e-3
    write(folder, "system/blockMeshDict", f"""
vertices ((0 0 0) ({x} {-y} 0) ({x} {y} 0) (0 0 {long}) ({x} {-y} {long}) ({x} {y} {long}));
blocks (hex (0 1 2 0 3 4 5 3) ({len(faces) - 1} 1 1) simpleGrading (({sizes}) 1 1));
edges ();
boundary (
  wall {{ type wall; faces ((1 2 5 4)); }}
  front {{ type wedge; faces ((0 1 4 3)); }}  back {{ type wedge; faces ((0 3 5 2)); }}
  in {{ type cyclic; neighbourPatch out; faces ((0 2 1 0)); }}
  out {{ type cyclic; neighbourPatch in; faces ((3 4 5 3)); }}
  axis {{ type empty; faces ((0 3 3 0)); }} );
""")
    write(folder, "system/fvSchemes", SCHEMES)
    write(folder, "system/fvSolution", SOLUTION)
    write(folder, "system/controlDict", "solver incompressibleFluid; startFrom startTime; startTime 0; stopAt endTime;"
                                        " endTime 6000; deltaT 1; writeControl timeStep; writeInterval 6000;\n")
    write(folder, "system/fvConstraints",
          f"drive {{ type meanVelocityForce; cellZone all; Ubar (0 0 {speed}); relaxation 0.5; }}\n")
    write(folder, "constant/momentumTransport", "simulationType RAS; RAS { model kOmegaSST; turbulence on; }\n")
    write(folder, "constant/physicalProperties", f"viscosityModel constant; nu {NU};\n")
    k = 2 * ut * ut
    omega = k / (20 * NU)
    for name, kind, units, inside, wall in (
            ("U", "volVectorField", "0 1 -1", f"(0 0 {speed})", "type noSlip;"),
            ("p", "volScalarField", "0 2 -2", 0, "type zeroGradient;"),
            ("k", "volScalarField", "0 2 -2", k, f"type kqRWallFunction; value uniform {k};"),
            ("omega", "volScalarField", "0 0 -1", omega,
             f"type omegaWallFunction; beta1 {0.075 / factor}; value uniform {omega};"),
            ("nut", "volScalarField", "0 2 -1", 0, "type nutUSpaldingWallFunction; value uniform 0;")):
        write(folder, "0/" + name, f"""dimensions [{units} 0 0 0 0];
internalField uniform {inside};
boundaryField {{ wall {{ {wall} }} front {{ type wedge; }} back {{ type wedge; }}
  in {{ type cyclic; }} out {{ type cyclic; }} axis {{ type empty; }} }}
""", kind)
    script = ('source "$0/etc/bashrc" ParaView_TYPE=none > /dev/null 2>&1; '
              'blockMesh -case "$1" > "$1/mesh.log" 2>&1 && foamRun -case "$1" > "$1/run.log" 2>&1')
    if subprocess.run(["bash", "-c", script, foam, folder]).returncode != 0:
        return "failed"
    with open(os.path.join(folder, "run.log")) as f:
        drive = [float(v) for v in re.findall(r"pressure gradient = ([-\d.e+]+)", f.read())]
    settled = abs(drive[-1] / drive[-500] - 1) < 1e-3
    return f"{100 * (drive[-1] * 4 * R / speed**2 / law - 1):+.1f}" + ("" if settled else "*")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    foam, out = sys.argv[1], os.path.abspath(sys.argv[2])
    os.makedirs(out, exist_ok=True)
    if os.listdir(out):
        sys.exit(f"{out} is not empty")
    factors = (1, 0.6, 0.5, 0.4)
    cases = [(10.05, g, y) for g in (1.1, 1.2, 1.3) for y in (0.2, 0.5, 1, 2, 3, 5)] + [(10.05, 1.2, 34)]
    cases += [(v, 1.2, y) for v in (1.005, 50.25) for y in (0.5, 1, 2, 3)]
    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        runs = {(c, f): pool.submit(solve, foam, os.path.join(out, "Re%.0f-growth%g-y%g-factor%g" % (c[0] * 2 * R / NU, c[1], c[2], f)),
                                    c[2], c[1], c[0], f) for c in cases for f in factors}
        print("     Re growth   y+ " + "".join(f"{'x ' + str(f):>9}" for f in factors))
        for c in cases:
            print(f"{c[0] * 2 * R / NU:7.0f} {c[1]:6.2f} {c[2]:4g} " + "".join(f"{runs[c, f].result():>9}" for f in factors), flush=True)
    print("friction against Prandtl's law, %; * still moving")
