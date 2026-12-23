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
- Three plates predicted first and solved after, by the finished model:

  | radius, thickness | predicted peak | CalculiX | apart |
  |---|---|---|---|
  | 2.2 mm, 4.4 mm | 359.3 MPa, give or take 3.8 | 361.1 MPa | -0.5 % |
  | 1.62 mm, 7.3 mm | 205.7 MPa, give or take 2.2 | 206.7 MPa | -0.5 % |
  | 3.1 mm, 3.35 mm | 510.8 MPa, give or take 5.4 | 511.5 MPa | -0.1 % |

  A prediction takes about a second, most of it writing the file; the
  solve some ten. The gain is for parts that take long to solve.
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
    train.py study/steps/mesh/runs/1/mesh.vtu DIR/train DIR/outside -o DIR

`train.py` needs Python with NumPy, scikit-learn and VTK; about a minute
once it has read the solves. It leaves the model in `DIR/model`.

The model in `model/` is this one on a coarser mesh (484 points, 0.24 MB
instead of 9.7), trained on the same solves: its peak is 0.48 % off on the
24 held out (worst 0.95). It is what the tests use.

## Asked

In the window: open `study`, then Run, Predict; the model beside it is taken
up. Solve This One, which needs Gmsh, solves the same plate to check it.
Without a window:

    gf-study predict DIR/model --set radius=2.2 --set thickness=5 \
        --set force=1000 -o OUT

No Python: GridForge reads the model itself (core/ReducedModel). It writes
`OUT/results/results.vtkhdf`, opened like any result, with how sure it is
at every point as a field of its own, and `OUT/results/results.json`; both say that
it is a prediction, what it was trained on, and whether the plate is
outside the range. Outside, no give or take is said: it is not known.
