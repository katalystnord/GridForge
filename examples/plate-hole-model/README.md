# A small model of the plate with a hole, trained on CalculiX's solves

It gives the displacement and stress of a plate 20 mm wide with a hole
through its middle, for any hole radius from 1.5 to 3.5 mm and thickness
from 3 to 8 mm, any force and any Young's modulus (Poisson's ratio 0.3),
without a solve. What it gives is a **prediction**, not a result.

**Trained on**: 120 CalculiX 2.23 solves GridForge made for it
(`train.json`, a parameter study: docs/parameter-studies.md), nothing from
outside. 24 of them, every fifth, were held out: the model never saw them.

## How far it can be trusted (2026-12-23)

| against CalculiX | cases | displacement | von Mises, whole field | peak von Mises |
|---|---|---|---|---|
| held out, inside the range | 24 | 0.002 % (worst 0.003) | 0.33 % (worst 0.50) | **0.41 % (worst -0.94)** |
| outside the range | 6 | 0.11 % (worst 0.47) | 1.2 % (worst 3.0) | **1.5 % (worst -4.2)** |

- The errors are against CalculiX on this mesh, 0.3 mm at the hole. They
  say nothing of the mesh's own error, and a peak scatters by about half a
  percent with where the nodes fall; the model cannot do better than that.
- It says how sure it is: its peak was within two of its own standard
  deviations in 24 of the 24 held out. **Outside the range it is not to be
  believed on that**: a 5 mm hole's peak was 4.2 % low where it said 0.74 %.
  So whoever runs it must say when a plate is outside the range.
- Only this plate: another width, shape, support or load is another model.

## How it works

Every solved plate is brought onto one mesh (`fields.py`: the hole's edge
to the hole's edge). Known physics is given, not learnt: the stress goes as
the force over the width and thickness, the displacement as that over
Young's modulus. What is left is the sum of a few shapes (4 for the stress,
8 for the displacement), and a Gaussian process says how much of each a
radius and thickness take. How many shapes was chosen on the 96 training
cases alone. After MMGP
([Casenave et al., NeurIPS 2023](https://arxiv.org/abs/2305.12871)).

The first try, without the thickness given, was as good inside the range
(peak 0.35 %) and 21 to 25 % wrong for a plate 10 mm thick. It was changed
for that, so the outside cases are a demonstration, not a blind test.

## Made again

    gf-study run study
    gf-study sweep train.json -o DIR/train --jobs 8      (120 solves)
    gf-study sweep outside.json -o DIR/outside --jobs 6  (6)
    train.py study/steps/solve/runs/1/results/results.vtkhdf \
        DIR/train DIR/outside -o DIR/model

`train.py` needs Python with NumPy, scikit-learn and VTK; about a minute.
It measures the model so far; writing it out for GridForge to run without
Python comes next.
