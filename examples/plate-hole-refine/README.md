# A plate with a hole, meshed by its own error until its peak settles

A plate 20 mm wide, 100 mm long and 5 mm thick with a round hole 5 mm
across through its centre, pulled along its length by 10 kN: a quarter
of it by symmetry, half its thickness (`platehole.geo`, through Gmsh
4.14's OpenCASCADE into `platehole.step`). Elastic steel (E = 210 GPa,
Poisson's ratio 0.3); symmetry on x = 0 (face 1), y = 0 (face 7) and
z = 0 (face 4); 2500 N in y on the end (face 3), a quarter of the
force. `study.json` meshes it at 3 mm, quadratic, solves it, and asks
the output `stress error` (ccx's estimate) that refinement sizes by.

    GF_CCX=../../build-ccx/install/bin/ccx \
        ../../build-ninja/src/gf-study refine . --target-error 5

`gf-study refine` runs the study, reads the last solve's peak von Mises
stress and stress error, and while nodes are over the target and the
peak still moves, adds a pass to `study.json`: a mesh step sized by
that solve's error (`refine-1`, input `sizeFrom`) and a solve on it
(`refine-1-solve`), then runs the study again. It stops when every
node's error is under the target, when the peak has settled (moved
less than `--settle`, 1 % by default), or after `--passes` passes (3).
Each pass is an ordinary step of the study, run and kept as any other:
`gf-study status .` and the window's Runs show them.

## The hand answer

The net section beside the hole is (20 - 5) x 5 = 75 mm2, so its
mean stress is 10000 / 75 = 133.3 MPa. Heywood's stress concentration
factor for a hole in a strip under tension, on the net section,
Kt = 2 + (1 - d/W)^3 = 2 + 0.75^3 = 2.422 (R. B. Heywood's empirical
formula, as Peterson's handbook quotes it; its stated accuracy not
checked here): a peak at the hole's crown of 2.422 x 133.3 = 323 MPa.

## What it gave (2026-12-11, ccx 2.23, 31 s on this machine)

| pass | step | nodes | peak von Mises | nodes over 5 % | largest error |
|---|---|---|---|---|---|
| | solve | 23259 | 307.81 MPa | 155 | 11 % |
| 1 | refine-1-solve | 30632 | 322.17 MPa | 220 | 9.63 % |
| 2 | refine-2-solve | 32425 | 323.78 MPa | 175 | 8.71 % |

It stopped after the second pass: "the peak settled: 323.78 MPa, 0.5 %
from the pass before". 0.2 % from the hand answer. The estimate's
largest still exceeds 5 % at a handful of nodes on the hole's edge: ccx's
estimate falls only as h, slower than the stress itself converges
(ROADMAP, "A mesh sized by a solve's error"), which is why the settled
peak, not the estimate, is what ends the passes.
