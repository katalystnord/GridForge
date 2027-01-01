# The results hand-off, version 1

**Status: version 1, approved by David, 2026-12-25** (written that day from what
GridForge writes; nothing here is a plan). The third of the three contracts, beside
[study-v1.md](study-v1.md) and [toolkits-v1.md](toolkits-v1.md).

What ParaView, a script or another program may rely on in a results folder that a
GridForge solve, derive or prediction leaves. The names keep their meaning
through every 1.x: names may be added, none taken away.

```
results/
  results.vtkhdf    the fields, for ParaView (section 5)
  results.json      what they are, who made them, how far they can be trusted
  *.csv             a table, where the step has one; results.json names it
```

## 1. results.vtkhdf

VTK's own [VTKHDF format](https://docs.vtk.org/en/latest/vtk_file_formats/vtkhdf_file_format/vtkhdf_specifications.html),
a partitioned dataset collection over time. Its assembly:

| place | what is there |
|---|---|
| `Results/Model` | the whole part |
| `Results/NodeSets/<name>` | a node set: a vertex at each of its nodes |
| `Results/ElementSets/<name>` | an element set: its elements |

Every block has the model's point and cell fields, its values at that time, and field data:

| field data | what it says |
|---|---|
| `provenance` | lines, section 3 |
| `time` | the time point's own time |
| `time point` | its name where the time does not say what it is ("mode 1, 209.3 Hz"), else empty |
| `set name` | the set's own name, or names |

- **Find a set by its `set name`,** not by its place: VTK drops letters beyond ASCII and
  brackets from the name in the assembly. Sets of the same members share one block, found at
  each of their names, and `set name` lists them all. An element set of every element is the
  block Model.
- **Times** are the file's own where they increase. Where they do not (two buckling modes of
  one factor), the points are numbered 1 to N instead, and a provenance line says so; `time`
  has the time itself.
- Fields are in single precision; coordinates and ids are not reduced.
- The same results give the same bytes.

## 2. The fields

At the nodes. A field keeps its solver's name; what GridForge worked out is marked
`(derived)`. A trained model's fields bear the names of those it was trained on: only
`"trust": "surrogate"` and the first line of the provenance ("PREDICTION, not solved") tell
them apart.

| by | field | what it is |
|---|---|---|
| CalculiX | `DISP`, `STRESS`, `FORC`, `PE`, `NDTEMP`, `FLUX`, `RFL`, ... | as ccx's .frd names them, components named |
| CalculiX | `CPRESS`, `COPEN` | contact's pressure and opening, each on its own |
| OpenFOAM | `displacement`, `stress`, `reaction` | a strength step |
| OpenFOAM | `velocity`, `speed`, `pressure` | a flow |
| openCFS | `potential` | an electric field or current, V (study spec 4.16, 4.17) |
| GridForge | `electric field`, `field strength` | from openCFS's potential, V per the study's length: at a node, the mean of its elements by their volumes |
| openCFS | `sound pressure` | an acoustic resonance (4.18): its shape, the largest made 1 by GridForge |
| GridForge | `current density`, `heat made` | the same way, A per the study's length squared and mW/mm3 or W/m3 |
| GridForge | `von Mises stress (derived)`, `principal stresses (derived)` | from the stress at the node |
| GridForge | `share of the limit (derived)` | the largest share of a limit reached there, 1 at the limit, where a material has some (study spec 4.3, Limits). NaN where materials meet or are turned differently |
| GridForge | `STRESS in the material's axes (derived)` | XX, YY, ZZ, XY, YZ, XZ along the material's own X, Y and Z, where a step asks for it (`stress in material axes`, study spec 4.3). NaN at a node shared by parts whose materials are turned differently, where ccx has averaged the two, and where a file turns the axes of one of a node's elements more than 10 degrees off their middle |
| GridForge | `STRESS in the film, first side (derived)` and `..., far side (derived)`, on elements | X, Y, THROUGH, XY, Y-THROUGH, X-THROUGH in the film's own axes, at the side its layers begin at and at the other, where a step asks for it (`stress by layer`, study spec 4.5); above 0 THROUGH pulls the layers apart; NaN through the film where neither of its sides is free |
| ccx | `DUCT` | how much of what the tearing law lets a metal stretch is used up: 1 and it tears (study spec 4.3) |
| GridForge | `mapped X`, `mapped Y`, `mapped density`, on elements | the values a part took place by place (study spec 4.3), as it was solved: two directions of length 1, and the density in the study's units; NaN where there is none |
| GridForge | `torn (derived)`, on elements | 1 where the element has torn away by then, else 0 (study spec 4.15); the window leaves those out, in ParaView a Threshold at 0 does. An element gone before the first time kept is not in the file |
| GridForge | `... in the cycle (derived)`, `displacement furthest out (derived)` | a shaken part's cycle (study spec 4.12) |

A node ccx gave no value of a field has NaN there, and so has
every node at a time point whose step was not asked for a field that
another was; a `stored:` line of the provenance says at which. `node id` and `element id` carry the mesh's own
numbers.

## 3. Units, and the provenance

VTK keeps no units, so the file says them in its provenance. One line of every block's reads:

```
units: mm-N-s (lengths in mm, forces in N, times in s, stresses and pressures in MPa, temperatures in K, heat flows in mW)
```

or `units: m-N-s (... m, N, s, Pa, K, W)`. **Temperatures are in kelvin** in the file; the
window shows them in °C. A file with no such line was made before 2026-12-25, or by a toolkit
that did not say.

The other lines begin with what they tell: `solver:`, `source:`, `converted by:`,
`derived by GridForge:`, `sets:`, `note:`, `toolkit:`, `stored:`. They are for people to
read; a program reads results.json.

## 4. results.json

| field | meaning |
|---|---|
| `format`, `version` | `"gridforge-results"`, `"1.0"` |
| `trust` | `"solved"`, `"derived"` or `"surrogate"` (a prediction, not solved) |
| `solver` | the solver and its version, or the model |
| `units` | `"mm-N-s"` or `"m-N-s"`, the study's |
| `files` | the result files, from the job's folder |
| `time points` | their times, one each |
| `time point names` | what each is, where a time does not say |
| `provenance`, `notes` | the file's lines; what the user should know |
| `toolkit`, `toolkit_version`, `deck` | from GridForge's own toolkits: which, and the solver's input |
| `show` | the field shown first, if it is said |
| `quick look` | there only for a quick look (added 2026-12-28; [quick-look.md](../quick-look.md)): how the study was made coarse. `trust` is `"solved"` all the same, and the first line of the provenance says QUICK LOOK |

By the kind of step also `"heat"` (study spec 4.11), `"flow"` (4.10), `"electric"` (4.16), `"current"` (4.17), `"magnetic"` (4.19), `"piezoelectric"` (4.20), `"response"` (4.12,
4.13), `"modes"` (4.5: each `mode`, its `frequency` in Hz and its `share of mass` by `x`, `y`, `z`, 0 to 1; an acoustic resonance's, 4.18, and a piezoelectric one's, 4.20, have no share of mass), `"bolts"` (4.14), `"film"` (4.5, stress by layer: for each of its `layers` the least and the most along X and Y at its two sides, and for each of its `borders` how hard the layers are pulled apart and sheared), `"elastic supports"` (4.6), and of a trained model `"prediction"`: what it was asked, whether that lies inside
what it was trained over, and the error measured on cases kept from it.

## 5. Read with

ParaView 6.0.1 opens these files, every set found and the values the same, checked
2026-12-25. GridForge reads them back itself after writing, and refuses to leave a file that
lacks the model or a set.

```python
# In pvpython, or any Python with VTK 9.5
from vtkmodules.vtkIOHDF import vtkHDFReader
r = vtkHDFReader(); r.SetFileName("results/results.vtkhdf"); r.Update()
model = r.GetOutputDataObject(0).GetPartition(0, 0)
said = model.GetFieldData().GetAbstractArray("provenance")
print([said.GetValue(i) for i in range(said.GetNumberOfValues())])
```

## 6. Not promised

The order of the blocks after Model, the size of the chunks, the words of notes, and files
beside these in the run's folder. `gf-study convert --pvd` writes a .pvd with .vtu files for
older readers; it has no sets.
