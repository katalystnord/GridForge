# Writing a toolkit in Python

A toolkit is a program that does one stage of a study: solves it, or derives
something from its results ([specs/toolkits-v1.md](specs/toolkits-v1.md)).
In Python it is a `toolkit.json` and a script. GridForge does not need
Python; a toolkit written in it does. A worked study with one of each:
[examples/python-toolkits](../examples/python-toolkits/README.md).

Added 2026-12-24, after 1.0. This is the first part of Python in GridForge;
driving the program itself from Python comes later (specs, section 7).

## How others do it

- **Dakota** hands a script a parameters file and takes a results file; its
  small [dakota.interfacing](https://snl-dakota.github.io/docs/6.24.0/users/usingdakota/inputfile/interfaces/dakotainterfacing.html)
  module reads the one, writes the other and says when a run failed.
- **Blender** carries its own Python, without pip: add-ons that need more
  packages have to find [a way round](https://devtalk.blender.org/t/can-3rd-party-modules-ex-scipy-be-installed-when-an-add-on-is-installed/9709).

Taken: Dakota's way, a small module over plain files. Different from Blender:
the Python is the user's own, so any package can be had in it.

## The manifest

    "command": ["{python}", "{toolkit}/run.py", "{job}"]

`{python}` is the Python found: the one `GF_PYTHON3` or `GF_PYTHON` names,
else `python3` or `python` on PATH. `{toolkit}/run.py` is a file in the
toolkit's folder. The same manifest works on Linux and Windows. Python's
version is part of what a step is made from, as a solver's is.

## The module: `gridforge.toolkit`

`toolkit.main(work)` reads the job, calls `work(job)`, and ends the program
as GridForge expects, also when it fails or the user stops it.

| | |
|---|---|
| `job.stage`, `job.kind` | what is asked for |
| `job.setup` | a solve's materials, steps, loads and supports ([study spec](specs/study-v1.md), section 4) |
| `job.mesh()` | a solve's mesh: `points`, `cells`, `node_sets`, `element_sets` |
| `job.parameters`, `job.value(name)` | a derive's settings |
| `job.results(input="results")` | a derive's input: `mesh`, `times`, and a time point at a time, `results[-1].fields["STRESS"]` |
| `job.progress(fraction, text)` | how far |
| `job.metric(name, value, at, target)` | a number drawn as it comes, such as a residual |
| `job.log(text)`, `job.warning(text)` | said in Messages |
| `job.run([program, ...])` | another program, in `job.work`, stopped with the toolkit |
| `job.deck(path)` | the input file written for it, shown in the window |
| `job.write_results(mesh, points, solver=...)` | the results, a `TimePoint(time, fields)` each; `show="safety factor"` names the field to show first |
| `raise toolkit.Refused("why")` | the job cannot be done; the reason is shown as it is |

In the window, Run solves and then derives, and the derived results are shown
in the solve's place while they are made from it: pass on the solve's fields
with your own, as `safety-factor` does, and nothing is lost from view. Solve
again, and the new solve is shown until its derive step has run.

Fields are numpy arrays, a value or a row a node. Name the displacement
`DISP` and the window draws the deformed shape.

**Refuse what you do not do.** A load your solver leaves out without a word
gives a wrong answer that looks right. `small-solver` shows how: it names
what it knows, and refuses the rest.

`job.json`, the progress and the stopping need only Python itself. Reading a
mesh or results, and writing them, needs VTK (9.5 or later) and numpy; where
they are missing, the message says how to install them.

A **mesher** gets the geometry and gives a mesh whose faces are named, so that
the study's groups, loads and supports find them whoever meshed it:

| | |
|---|---|
| `job.geometry` | `brep`, the shape's file; `faces`, `edges` and `solids` with their measures, numbered as GridForge numbers them |
| `job.value("maxSize")` | the mesh step's parameters: also `order`, `throughWall` (elements through a wall, always given) and what else the step asks; refuse what you do not do |
| `job.write_mesh(points, cells, faces, mesher=...)` | the mesh; `faces` says which sides lie on which face |

A mesh that leaves out a face or a solid, or has an element inside out, is
refused. `even-box` in the example meshes boxes; a real one would hand `brep` to
its engine and match what it gets back by the measures, never by guessing.

A study's own mesher is not run when the study is opened, only once it is
allowed: Run asks.

## Running studies from Python: `gridforge.study`

The other way round, a script uses GridForge:

```python
from gridforge.study import Study

study = Study("plate").copy("plate-thicker")
for number in study.numbers():
    print(number.item, number.field, number.label, number.value, number.unit)
study["load:0:0", "y"] = 3000
study.run(line=print)
stress = study.results()[-1].fields["von Mises stress (derived)"]
print(stress.max())
```

It is a thin layer over `gf-study`, as Ansys's
[PyMAPDL](https://github.com/ansys/pymapdl) is over MAPDL: the study it runs
is the one the window shows, with the same steps, runs and records. What the
study does not take is refused as in the window, as a `StudyError`.

For a script of your own, name the module's folder: `lib/gridforge/python` in
an installed GridForge, `python` in the source.

    export PYTHONPATH=/path/to/gridforge/python

`gf-study` is found beside it, on PATH, or where `GF_STUDY` names it. For many
runs over a range of values, [a parameter study](parameter-studies.md) keeps
every case and takes up again where it stopped; `gridforge.surrogate` trains a
model on its cases.
