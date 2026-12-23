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
(`1000, 2000` or `1000 to 3000 in 5`); Dimensions... offers those a Gmsh
script lets be set. The number of cases is said before anything runs. The
cases are listed as they are solved, and one quantity is drawn against one
value, a line for each of the others. Open Case opens that case's own
study, with the way back. The plan is kept in `<study>-sweep/plan.json`,
the cases beside it, and they are said to be old once the study is changed.

## The plan

    gf-study parameters STUDY            what may vary, as a plan names it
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
  `gf-study parameters` lists them, in the study's units), or a
  **dimension of the part**: a constant of a Gmsh script that draws the
  geometry of the input step named by `geometry`. The script declares it
  with `DefineConstant[ r = 2.5 ];`, or Gmsh would not take it from
  outside; a script that does not is refused.
- Its values: `values`, or `from`, `to` and `steps` (how many, evenly).
- `cases`: `"all"`, every combination (the default); `"listed"`, the first
  values together, then the second; or `{"sample": 100, "seed": 1}`, a
  Latin hypercube over each `from` and `to`: each range cut in as many
  parts as there are cases, one case in each. The same seed gives the same
  cases on every computer. At most 10000 cases.

## What it leaves

```
DIR/
  table.csv      a line a case: its values, its state, what it gave
  sweep.json     the same, with the plan, the study's fingerprint and
                 the program that ran it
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

## Next

1. The small model of the plate with a hole: trained and measured
   ([examples/plate-hole-model](../examples/plate-hole-model/README.md)) and
   run without Python by `gf-study predict`; in the window next, beside the
   cases it was trained on.
2. A dimension from a FreeCAD file, as well as from a Gmsh script.
