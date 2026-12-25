# Natural frequencies

ROADMAP, Release 1.0, item 8. Done 2026-12-22.

## How others do it (looked at 2026-12-22)

- **CalculiX**: `*FREQUENCY` and a number: that many modes, lowest first;
  optionally between two frequencies.
- **FreeCAD FEM** (1.1, its code read: `solver_calculix.py`,
  `write_step_equation.py`): the solver's analysis type "frequency",
  `EigenmodesCount` 10 (1 to 100), with a low and a high limit; large
  displacements refused with it.
- **SimScale**: a "Frequency analysis" type; the first N modes or a range
  of frequencies; a table of modes and frequencies, and each shape.
- **Ansys Mechanical**: a "Modal" system; 6 modes to start with; a table
  of frequencies, a shape made for each mode chosen.

## What GridForge does

- Add Step offers **Natural frequencies**; 10 modes to start with, as
  FreeCAD. It is the last step and takes no load, so no load is asked for
  (the status bar, the checklist).
- A material without a density is refused by name before ccx runs, and the
  material window lists the density as needed.
- Each mode is a time point named "mode 1, 209.2576 Hz"; the Job dock lists
  them all, a line each. The first that bends the part is shown first: a
  part held nowhere has up to six before it near 0 Hz.
- A mode's size is arbitrary (ccx's follows the part's mass), so it is
  drawn at about a tenth of the part, smaller as well as larger.

The rules rest on what ccx 2.23 did, listed in
`tests/fixtures/calculix/column-frequency/README.md`.

## Left out for now

- A range of frequencies, and the effective mass of each mode.
- A preload (a stretched string rings higher). ccx takes one: the column
  pressed first went from 209.26 to 197.64 Hz.
- Plastic materials, hyperfoams and contact: refused, not checked yet.
- The legend gives a mode's displacement in mm, as it does for buckling,
  though its size is arbitrary; the caption says so, the legend does not.
