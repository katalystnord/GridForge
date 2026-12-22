# sphere-flow: the drag of a sphere in a stream

Water flows at 5.025 mm/s past a sphere of 20 mm, Re = U D / nu = 100: a
steady flow with a ring-shaped eddy behind the sphere. Its drag is known
from experiment, as Schiller and Naumann's correlation (1933):

    Cd = 24 / Re (1 + 0.15 Re^0.687) = 1.0917
    F  = Cd rho U^2 / 2 pi D^2 / 4   = 4.322e-6 N

Run it with `gf-study run examples/sphere-flow` (a copy of it), or open the
folder in GridForge and choose Run. It needs OpenFOAM® 14.

- `ball.step`: the sphere. The mesh step's `around` makes the fluid: a box
  from 5 diameters before it to 15 behind, 12 across.
- The mesh: 1.5 mm on the sphere, 3 mm in a region holding its wake, 24 mm
  far away: 73069 tetrahedra, 13312 nodes.
- The box's sides are planes of symmetry, so that they do not hold the
  water still. The sphere covers 0.5 % of the box's cross-section.
- Water: `Water.FCMat`, FreeCAD's own card.

## Results (OpenFOAM 14, 2026-12-22)

| on the sphere | cells | Cd | against 1.0917 |
|---|---|---|---|
| 1.5 mm | 13312 | 1.0933 | +0.15 % |
| 1 mm, wake 2 mm | 22541 | 1.0922 | +0.05 % |

About half of the drag is friction (49 % and 53 %), the rest pressure. The
correlation itself is a fit through scattered measurements, so agreement
this close is partly luck; the test holds the example to 2 %.

The job's log says the force ("the force on Sphere: ..."), and
`results/results.json` has it under `"flow"`, `"forces"`.
