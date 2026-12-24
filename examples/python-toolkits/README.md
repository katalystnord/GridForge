# A solver and a post-processing of your own, in Python

A box of steel, 10 x 20 x 30 mm, pulled along x by 126 kN. It is solved by a
finite-element solver of 200 lines and then given a safety factor against
yielding, both written in Python and brought by the study itself; a mesher
stands ready beside them:

| Toolkit | Stage | What it shows |
|---|---|---|
| [`small-solver`](toolkits/small-solver/run.py) | solve | the mesh, its groups, the loads and supports read; progress and a residual said as it goes; results written |
| [`even-box`](toolkits/even-box/run.py) | mesh | a geometry's faces told apart and named in the mesh; what it cannot mesh refused. Used when the study's mesh step says `"by": "even-box"` in place of `"gridforge"` |
| [`safety-factor`](toolkits/safety-factor/run.py) | derive | a solve's results read, a field added, written again |

They need a Python with VTK (9.5 or later) and numpy. GridForge uses
`python3` on PATH, or the one `GF_PYTHON` names. On Ubuntu 26.04:

    sudo apt install python3-vtk9 python3-numpy

Elsewhere:

    python3 -m venv my-python
    my-python/bin/python -m pip install vtk numpy
    export GF_PYTHON=$PWD/my-python/bin/python

A study's own toolkit is a program, so GridForge asks before it runs one.
Without the window, `trust` allows it:

    gf-study trust .
    gf-study run .

## The hand answer

The pull over the area is 126,000 / (20 x 30) = 210 MPa, the same everywhere.
The far face moves by 210 / 210,000 x 10 = 0.01 mm, the sides come in by 0.3
of that strain, and against a yield stress of 355 MPa the safety factor is
355 / 210 = 1.690.

## What it gave (2026-12-24)

210 MPa at every node to one part in a million, the displacements within
1e-9 mm, the held faces giving back 126 kN, and a safety factor of 1.690
everywhere. The test `python_toolkits_solve_the_box_to_the_hand_answer` holds
it to that. A box in even tension is what these elements can represent
exactly; a peak at a hole needs a fine mesh with them, and is CalculiX's work.

## Your own

A folder in the study's `toolkits/`, or in `~/.local/share/GridForge/toolkits`
for every study, with a `toolkit.json` and a script:

```python
from gridforge import toolkit

def work(job):
    results = job.results()
    limit = job.value("yield stress")
    ...
    job.write_results(results.mesh, points, solver="Mine 1.0")

toolkit.main(work)
```

The `gridforge` module comes with GridForge; nothing is installed for it.
[docs/python-toolkits.md](../../docs/python-toolkits.md) says what it holds.
