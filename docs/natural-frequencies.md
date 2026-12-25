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
- **Keep those from / up to** (`"from"`, `"to"`, Hz; 2026-12-25): only the modes in that range,
  each by its number from the lowest up. Ansys has it as "Limit Search to Range", and there too
  the number of modes is [the most it finds](https://ansyshelp.ansys.com/public/views/secured/corp/v252/en/wb_sim/ds_options_modal.html).
  ccx 2.23 finds the lowest modes asked for and then leaves out those outside the range, so 2 modes
  from 1000 Hz up gave none at all on the column. GridForge has it find them all and picks
  itself: the log says where the modes end if that is short of the range, and to ask for more;
  with none in the range all those found are kept, and that is said.
- How much of the part's mass each mode moves along x, y and z (its effective mass, ccx's), beside
  it in the Job dock and in results.json's `"modes"`; and all of them together (2026-12-25). It
  says which modes a shaking along one direction wakes, and whether enough were asked for: Ansys'
  users [look for about 90 %](https://innovationspace.ansys.com/forum/forums/topic/how-many-modes-to-extract/)
  in each direction that matters. A cantilever's first three come to 61.3, 18.8 and 6.5 % by
  beam theory; the column of `column-frequency` has 61.5, 19.0 and 6.6 %. ccx's whole leaves out what the held
  nodes carry, half a percent there.
- A mode's size is arbitrary (ccx's follows the part's mass), so it is
  drawn at about a tenth of the part, smaller as well as larger.

The rules rest on what ccx 2.23 did, listed in
`tests/fixtures/calculix/column-frequency/README.md`.

## A part already loaded (2026-12-25, on the branch for after 1.0)

A part pulled or spun rings higher, one pressed lower. The step's **Preload** set to yes
(`"preload": true`, as a buckling step has it) keeps the stress of the loads before it:
ccx's `*STEP, PERTURBATION`. Ansys calls it a
[prestressed modal analysis](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/ans_str/Hlp_G_STR3_OtherModal.html),
for "a spinning turbine blade" among others; so does
[Creo](https://support.ptc.com/help/creo/creo_plus/usascii/simulate/simulate/create_pre_modal_an.html).
It is off to start with, as for buckling.

A blade 10 x 10 x 200 mm, its root 50 mm from the axis (`examples/spinning-blade`), against
the beam's equation solved by Ritz's method:

| | by hand | solved |
|---|---|---|
| standing still | 208.9 Hz | 209.0 and 209.1 Hz |
| at 6000 rpm, in the plane it turns in | 222.4 Hz | 222.6 Hz |
| at 6000 rpm, across it | 243.8 Hz | 244.0 Hz |

The two differ because the pull outward turns with a blade that moves in the plane: their
squares differ by the turns a second squared, 10000, and solved by 9976. Large displacements
in the step before change these by a thousandth of a hertz. What the turning does sideways to a
moving part (Coriolis) is not in it, nor what a standing onlooker would hear.

Loads beyond what the part carries without buckling leave its lowest modes with no
frequency. ccx gives them as 0 Hz; the run's notes say what it means.

### Bolted and pressed together (2026-12-25)

Parts in contact, and parts held by tightened bolts, ring as one only with the loads that hold
them: the step needs its Preload, and one added in the window has it from the start. Without it
ccx leaves the parts apart, tied contacts too: the pressed bars below rang at 835 Hz, each a bar
of its own. What touches at the end of the loads stays touching, and what is open stays open,
however much a mode would change it. Parts without friction slide along each other in the modes.

| | by hand | solved |
|---|---|---|
| a round bar held at both ends, tightened to 30 kN: how much higher it rings | 1.1349 times | 1.1346 times |
| two square bars pressed end to end by 10.5 kN: the first | 1267 Hz | 1274 Hz |
| the same: its twist | 7366 Hz | 7385 Hz |

One whole bar pressed the same rings at 1273.7 and 7384.8 Hz: the contact takes nothing away. (By
hand: beams with shear between clamped ends, by Ritz's method, and the torsion of a square.)

## Left out for now

- With a preload: supports given in the frequency step itself.
- Plastic materials and hyperfoams: refused, not checked yet. Mortar contact stops ccx 2.23.
- The legend gives a mode's displacement in mm, as it does for buckling,
  though its size is arbitrary; the caption says so, the legend does not.
