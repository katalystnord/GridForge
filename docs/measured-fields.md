# A camera's field beside a solve

Photographs of a speckled surface, taken as it is loaded, give its movements
and strains at thousands of places (digital image correlation; SurView does
this). GridForge sets a solve beside them, point for point: Study, Compare with
a Test, with SurView's exported `.vtu`, or `gf-study compare`. How it is kept in
a study is in [the study file's specification](specs/study-v1.md), 2.5.

## Why not simply lay one over the other

A camera does not see a point; it sees a small patch, and its strain is fitted
over a larger one. A model has no such limit, so beside a hole its strain is
higher than any camera could have measured, and a straight overlay reads that as
an error in the model. Work by Sandia, MatchID and the University of
Southampton found the same, and that the model has to pass through the
measurement's own filter first
([Lava, Jones and others, 2020](https://eprints.soton.ac.uk/438957/)).
GridForge fits the prediction's strain by the measurement's own rule, over the
same points.

What it leaves out: the movement itself is taken at each point, not averaged
over the camera's patch.

## Tried on a known answer

No real part yet. Photographs were made from a solve, so the right answer is
that the two agree:

1. A plate 20 mm wide and 5 mm thick with a 5 mm hole, an eighth of it solved
   by CalculiX at 200 kN (elastic, so the strains are large enough to see).
2. Speckle drawn on the whole plate's face and moved as the solve says, blob by
   blob, with camera noise, at 0.04 mm to a pixel; then the whole picture
   turned by 0.3 degrees and shifted, as grips do.
3. The two pictures measured by SurView's engine, knowing nothing of the solve.
4. Its file compared with the solve, by three landmarks and the plate mirrored
   in two symmetry faces.

![The photograph, the measured strain, the predicted strain, and their difference](measured-fields/trial.webp)

| | |
|---|---|
| points compared | 9860 |
| movements apart, rms | 0.0002 mm (0.005 pixel), of at most 0.20 mm |
| the grips' turn found | 0.300 degrees |
| strain along the pull apart, rms | 0.013 % |
| the largest measured strain, and the prediction there | 1.03 % and 1.01 % |
| the model's own strain at the hole's edge | 1.37 % |

The last line is the reason for the fit: laid straight over the photograph,
the model would have seemed a third too high at the hole.
