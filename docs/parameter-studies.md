# Parameter studies

One study solved many times, some of its values changed from case to case,
and every case kept. Brought forward from after 1.0 by David on 2026-12-23.
Useful by itself (how does the peak stress follow the hole's radius?), and
the source of the training data for the first small model
([survey/surrogates.md](survey/surrogates.md), section 5).

## How others do it

- **Ansys Workbench**: a table of design points. Only the current point's
  full results are kept unless "Retained" is ticked. A point that fails
  does not stop the rest, and the failures are summed up at the end
  ([Updating Design Points](https://ansyshelp.ansys.com/public/views/secured/corp/v261/en/wb2_help/wb2h_updatingdp.html)).
- **COMSOL**: "Specified combinations" (lists of equal length, the
  default) or "All combinations", with a warning that these grow large
  ([Parametric Sweep](https://doc.comsol.com/6.4/doc/com.comsol.help.comsol/comsol_ref_solver.36.049.html)).
- **SimScale**: a table of values, each its own run, in parallel
  ([how to](https://www.simscale.com/knowledge-base/how-to-run-parametric-studies-in-simscale/)).
- **FreeCAD**: nothing built in that was found; add-ons drive a
  spreadsheet ([freecadparametricfea](https://pypi.org/project/freecadparametricfea),
  [FEMbyGEN](https://reqrefusion.github.io/FreeCAD-Documentation-html/wiki/FEMbyGEN_Workbench.html)).

Taken: the table, both kinds of combination, cases side by side, and a
failure that stops only itself. Different: every case is kept whole
(tenet 10), since a number in a table that cannot be traced to its solve
is not worth much, and a model needs the fields.

## In the window

Run, Parameter Study opens its dock. Add what varies and type the values
(`1000, 2000` or `1000 to 3000 in 5`); Dimensions... offers those of the
Gmsh script or the FreeCAD file that draws the part. The number of cases is said before anything runs. The
cases are listed as they are solved, and one quantity is drawn against one
value, a line for each of the others. Open Case opens that case's own
study, with the way back. The plan is kept in `<study>-sweep/plan.json`,
the cases beside it, and they are said to be old once the study is changed.

## The plan

    gf-study parameters STUDY            what may vary, as a plan names it
    gf-study parameters PART.FCStd       a FreeCAD file's dimensions, or a .geo script's
    gf-study sweep PLAN.json -o DIR      run it (--jobs N: cases at once, 2)

```json
{"format": "gridforge-parameter-study", "version": "1.0",
 "study": "study",
 "parameters": [
   {"name": "radius", "geometry": "part", "script": "plate.geo",
    "constant": "r", "from": 1.5, "to": 3.5, "steps": 5},
   {"name": "force", "item": "load:0:0", "field": "y", "values": [1250, 2500]}],
 "cases": "all"}
```

- `study`: the study's folder, from the plan's. It is never touched.
- A parameter is a **value of the study** (`item` and `field`, as
  `gf-study parameters` lists them, in the study's units): a load, a
  support's movement, a flow's inlet speed or outlet pressure, a material's
  value, typed or its card's (the case then has it typed; the card stays as it
  is). Or it is a
  **dimension of the part**: a constant of a Gmsh script that draws the
  geometry of the input step named by `geometry`. The script declares it
  with `DefineConstant[ r = 2.5 ];`, or Gmsh would not take it from
  outside; a script that does not is refused.
  A Gmsh script can also run any program, so the first time the window
  asks (Trust and Run), and `gf-study sweep` refuses until
  `gf-study trust PLAN.json` allows it: once, until the script changes.
  Files a script reads by itself are not looked at.
- Or a **dimension in a FreeCAD file**, `"script": "plate.FCStd"`, its
  `constant` named as FreeCAD's expressions name it: see below.
- Its values: `values`, or `from`, `to` and `steps` (how many, evenly).
- `cases`: `"all"`, every combination (the default); `"listed"`, the first
  values together, then the second; or `{"sample": 100, "seed": 1}`, a
  Latin hypercube over each `from` and `to`: each range cut in as many
  parts as there are cases, one case in each. The same seed gives the same
  cases on every computer. At most 10000 cases.

## Dimensions from a FreeCAD file

FreeCAD itself draws each case, without its window; GridForge keeps the file
and the STEP file it gave beside the case, with FreeCAD's version. What may be
set is what is typed in the file and has a name there:

| in FreeCAD | `constant` |
|---|---|
| a spreadsheet's cell with an [alias](https://wiki.freecad.org/Spreadsheet%20Workbench) | `Spreadsheet.radius` |
| a property of a [VarSet](https://reqrefusion.github.io/FreeCAD-Documentation-html/wiki/Std_VarSet.html) | `VarSet.thickness` |
| a sketch's named constraint | `Sketch.Constraints.width` |

- Numbers, lengths (mm) and angles (degrees). A value that an expression works
  out from others is not offered: set the others.
- The file shows one part: hide the rest, and save it.
- The study's geometry is the same part, exported from FreeCAD as STEP: its
  faces are known by number, and another program may number them otherwise.
- A case whose values cannot be built fails, with the feature that could not
  be. FreeCAD itself then keeps the shape it had before, so every feature's
  state is looked at, and each value is read back.
- FreeCAD is found as `freecadcmd` on PATH, as the Flatpak or the Snap, or in
  Windows' Program Files; `GF_FREECADCMD` names another. It is started once
  for the whole study: 6 s on the computer this was tried on (FreeCAD 26.3,
  Flatpak, with an add-on of many materials), and a hundredth of a second for
  each part of a small file after that. Should FreeCAD crash, the case it was
  at fails and the next has a new one.

Tried on a box pulled 0.01 mm at 10, 20 and 40 mm of length, by FreeCAD 26.3
and CalculiX: 210.0, 105.0 and 52.5 MPa, as E x 0.01 / length gives (2026-12-24).
Checked on Linux only; the Windows and Snap places are where those packages
put it, not tried.

- `start` (added 2026-12-28), for a steady flow: `"nearest"` (the default)
  begins each case from its nearest solved one; `"still"`, each from still
  fluid. See below.

## Flows begun from their nearest

A steady flow in a study whose cases share one mesh is begun from the solved
flow of the case nearest it, instead of from still fluid. The solver still goes on
until the case is converged as any other: only the way there is shorter.

- **Which from which is settled by the values, before anything runs**, so a study
  gives the same however many cases run at once. The case nearest the middle is
  first; then always the one furthest from those before, each from the nearest of the
  first 1, 2, 4, ... of them, by the distance in the inputs, each over its range.
- Where only the speed differs, the flow is multiplied to fit: the speeds and
  what crosses each face once, the pressure and the eddies' energy squared.
- Each case says whose flow it was begun from: in `sweep.json` (`"begun from"`), in
  its results (`"started from"`, and a note), and in its own `study.json`, where
  the flow step's `"start"` names the fields by their hash. They are kept in the
  case's `start/`.
- A case whose neighbor failed, or whose fields do not fit its mesh, is begun
  from still fluid. So is every case where the part or its mesh varies.
- A case solved already is left as it is, however it was begun.

STAR-CCM+'s Design Reuse does it so, from
[the nearest successful design](https://volupe.com/simcenter-star-ccm/design-reuse-in-simcenter-star-ccm-design-manager/);
Ansys Workbench goes from
[the point updated before](https://ansyshelp.ansys.com/public/views/secured/corp/v261/en/wb2_help/wb2h_updatingdp.html).
Users of the latter tell of
[flows taken for converged at the first iteration](https://innovationspace.ansys.com/forum/forums/topic/initializing-design-points-with-different-solution-files),
so that was measured first, with changes as small as 1 %, not yet multiplied to
fit (2026-12-28; how far off is of the pressure drop and the force on the wall):

| | from still fluid | from the neighbor | off by at most |
|---|---|---|---|
| laminar pipe, 1 to 20 % changed | 128 to 133 iterations | 65 to 118 | 0.0001 % |
| turbulent pipe, 1 to 20 % changed | 734 to 740 | 72 to 543 | 0.04 % |

With the flow multiplied to fit, five speeds of the turbulent pipe (8 to 12 m/s,
two cases at once, the same day): each of the four neighbors took 340 to 432
iterations and 94 to 109 s; from still fluid the three that can be compared took 731 to
739 and 127 to 146 s. The pressure drops were within 0.03 %.

The turbulent flow stops at a coarser mark, so its answers differ by what that
mark leaves: a study of changes that move the answer by less than about 0.1 %
is beyond it, begun either way.

## What it leaves

```
DIR/
  table.csv      a line a case: its values, its state, what it gave
  sweep.json     the same, with the plan, the study's fingerprint and
                 the program that ran it
  table-1.csv    the table that was there before, of another plan or of the
                 study as it was; sweep-1.json beside it
  cases/001/     a whole study with its runs, opened as any other;
                 geometry/ keeps the script that drew its part
```

What each case gave is what the mesh check compares: a part's largest
displacement and von Mises stress; a flow's pressure drop and the forces
on its walls; how far apart a heat step's temperatures are, and the heat
through its held faces. Both files are written again as each case ends.

Run again on the same DIR, cases that are up to date are left, so a sweep
that was stopped goes on where it was. A case is known by its number: values
added to the end of the first parameter leave the cases before them as they
were, others move the numbers, and what has moved is solved again. Every case's study is read and checked before
the first is run.

## What to watch

- **The mesh must do for every case.** The plate meshed at 3 mm gives the
  2.5 mm hole's peak 5 % low and the 1.5 mm hole's 9 % low: a trend that
  is partly the mesh's. Check the smallest feature with `gf-study
  converge` first.
- **Faces are known by number.** A dimension that adds or removes a face
  numbers them otherwise, and a group would be on another face. Such a
  case is failed and says so. As many faces is not proof that they are the
  same ones: a shape that changes more than its size is not for a sweep.

## A model trained on the cases

A parameter study's cases are what a small AI model is trained on. The
first is the plate with a hole
([examples/plate-hole-model](../examples/plate-hole-model/README.md)): it
gives the plate's stresses at another radius and thickness without a solve.

In the window: Run, Predict. The Prediction dock takes up the model kept
for the study, or one in a folder `model` beside it, or one chosen. Type
the values and press Predict; Solve This One solves the same values, in
`<study>-prediction/solved`, and says how far off the prediction was.
Every prediction is kept, in `<study>-prediction/1`, `2`, and so on.
Without a window: `gf-study predict MODEL --set NAME=VALUE -o DIR`.

- A prediction is said to be one wherever it is shown: over the part in
  the view, in the status bar, the dock, the study tree and its files.
- Outside the range it was trained over it answers, says so, and gives no
  give or take. (Ansys SimAI and Altair PhysicsAI show a
  [confidence](https://ansyshelp.ansys.com/public/Views/Secured/SimAI/v000/en/SimAI_ug/SimAI_ug/C_UG_SAI_confidence_score.html)
  or [similarity](https://help.altair.com/hwdesktop/hwx/topics/reference/extensions/physicsai_confidence_score_r.htm)
  score, which is not an error; we give the error measured on solves the
  model had not seen, and the range.)
- It is asked only of the study it was trained on. With another part,
  mesh, support or material (its own inputs apart) it is not asked at all:
  its answer would look right and mean nothing.

### Training one

In the window: Parameter Study, Train a Model, once ten cases or more are
solved. The model is kept in `<study>-sweep/models/1`, `2`, and so on, and the
Prediction dock takes it up and says how far off it was. Without a window:

    gf-study train DIR -o MODEL

on the folder of any parameter study: loads, a flow's speeds and pressures,
material values and the part's dimensions may vary. It needs Python with numpy, VTK and scikit-learn (on Ubuntu 26.04
`sudo apt install python3-vtk9 python3-numpy python3-sklearn`), not a graphics
card. Sample the cases rather than combine them (`"cases": {"sample": 50}`).
Every fifth is held out, and the error measured on those is what the model
says of itself.

Altair's PhysicsAI goes the same way, [train, test on what was held out,
predict](https://help.altair.com/hwdesktop/hwx/topics/tutorials/hwx/physicsai_model_train_c.htm),
the held-out part chosen by the user; here it is always there.

The bent dogbone (`examples/dogbone-bend`), its force, Young's modulus and
Poisson's ratio varied over 50 CalculiX solves: trained in 27 s; on the ten
held out the displacement is 0.034 % off and the peak von Mises stress
0.0002 % (2026-12-24). That is a linear problem, which such a model takes to
easily; contact has not been measured yet. Only the last time point is learnt.

**Past yield it is much less sure.** A part of measured steel, pulled and bent
from elastic to well past yield over 50 solves: on the ten held out the peak
von Mises stress is 3 % off on average and 17 % at worst, where a linear part
gives 0.4 and 0.8 (2026-12-24). Eight of the ten are within 1.2 %. The worst
says why: past yield the solved stress levels off, near 307 MPa there, and a
model that blends solved cases does not know that it does; it gave 361. Solve
what matters.

**A flow** is learnt as its velocity and pressure, and its pressure drop and the
forces on its walls each for itself. The water pipe (`examples/pipe-flow`, on a
2 mm mesh), its speed varied from 4 to 20 mm/s and its viscosity from 0.6 to
1.6 mm2/s over 40 OpenFOAM® solves (18 s): trained in 19 s; on the eight held
out the pressure drop is 0.001 % off (worst 0.002). At twice the speed and
twice the viscosity, the same Reynolds number, it gives 4.0005 times the
pressure drop, where 4 is exact (2026-12-24). The turbulent pipe
(`examples/pipe-turbulent`, k-omega SST with wall layers, 59,000 nodes), its
speed varied from 5 to 15 m/s and the turbulence coming in from 2 to 10 % over
25 solves: trained in 38 s; on the five held out the pressure drop is 0.025 %
off (worst 0.063). That is against the solver, which is itself 2.6 % under
Prandtl's law there. A dimension of a flow may vary too: the laminar pipe's
radius from 4 to 7 mm with its speed, on a coarse mesh (2 mm, three wall
layers), 36 solves: the pressure drop 0.38 % off on the seven held out (worst
0.72). All are pipes, where a flow changes evenly with its
speed; one that separates has not been measured.

**With a dimension** every case has a mesh of its own, so the mesh of the case
nearest the middle is laid over all the others (`gridforge.morph`): an edge's
nodes at the same fraction of the same edge, a face's following its edges and
laid on the same face, the inside following smoothly. The solves' fields are
read off there. This is how reduced-order models of parts that change shape are
made ([MMGP](https://arxiv.org/abs/2305.12871),
[Kabalan et al.](https://arxiv.org/abs/2407.02433)). Refused, with the reason:

- a dimension that adds or removes a face or an edge;
- one that moves the surface along a curve, as an angle does, by more than a
  tenth of a side: a model moves its nodes in straight lines;
- dimensions so far apart that elements turn inside out.

The plate with a hole, trained this way on the 120 solves its own `train.py`
uses: on the 24 held out the peak von Mises stress is 0.35 % off (worst 0.84),
where the formulas written for that plate give 0.41 (worst 0.94) (2026-12-24).
