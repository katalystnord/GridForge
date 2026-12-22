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

| on the sphere | wall layers | Cd | pressure + friction | against 1.0917 |
|---|---|---|---|---|
| 1.5 mm (this study) | none | 1.0933 | 0.556 + 0.537 | +0.15 % |
| 1 mm, wake 2 mm | none | 1.0922 | 0.518 + 0.574 | +0.05 % |
| 0.75 mm, wake 2 mm | none | 1.0982 | 0.520 + 0.578 | +0.6 % |
| 1.5 mm | 4 from 0.2 mm | 1.1255 | 0.557 + 0.569 | +3.1 % |
| 1 mm, wake 2 mm | 4 from 0.133 mm | 1.1023 | 0.528 + 0.574 | +1.0 % |
| 0.75 mm, wake 2 mm | 4 from 0.1 mm | 1.1034 | 0.528 + 0.575 | +1.1 % |

Look at the parts, not the total alone. At 1.5 mm without layers the
pressure's part is too large and the friction's too small, and the two
errors nearly cancel: 0.15 % is partly luck. The layers put the friction
right already at 1.5 mm; the pressure needs the finer surface. The fine
meshes end between 1.098 and 1.103, 0.6 to 1.1 % over the correlation,
which is itself a fit through scattered measurements. The tests hold this
study, and the 1 mm mesh with layers, to 2 %.

The job's log says the force ("the force on Sphere: ..."), and
`results/results.json` has it under `"flow"`, `"forces"`.
