# Heat and thermal stress

ROADMAP, Release 1.0, item 9. Plan, 2026-12-22. Built so far: the thermal
values read from material cards; the two steps, their loads and the deck
(study spec 4.11), held to hand answers; and the window: Heat and Thermal
stress in Add Step, Temperature, Heat flux and Film on picked faces, the
results in degrees Celsius; the heat through each held face, in the Job
log and results.json; and a worked example (examples/tube-heat: a thick
tube, hot inside, its hoop stress within 0.1 % of the formula); and a
heat source from the window: pick a face of the solid, Heat source, and
give the heat it makes in all or per volume, as FreeCAD's Body Heat Source
takes a total power too.

## The heat through a held face (corrected 2026-12-23)

ccx's RFL at a held node leaves out the heat a source, a flux or a film
puts in at that same node. GridForge summed RFL alone and so said too
little wherever one of them met a held face. Now it adds that heat back,
summed at ccx's own Gauss points. Against hand answers, ccx 2.23:

| case | by hand | RFL alone | said now |
|---|---|---|---|
| a ball, 2000 mW made in it, held all over | 2000 mW out | 1558 | 2000 |
| the column, 0.1 mW/mm3, its base held | 2000 out | 1995 | 2000 |
| the column, 0.25 mW/mm2 in at its sides | 2000 out | not looked at | 2000 |
| the column as a cooling fin, 0.01 mW/(mm2 K) on its sides | 4229.0 in | not looked at | 4228.8 |

## How others do it (looked at 2026-12-22)

- **FreeCAD FEM** (1.1, its code read: `write_step_equation.py`,
  `write_femelement_material.py`, `write_constraint_temperature.py`): one
  analysis type "thermomech", of three kinds: coupled (the first in the
  list), uncoupled, pure heat transfer; steady state on to start with.
  Constraints: a temperature, a heat flux, an initial temperature. The
  material's conductivity, specific heat, expansion and its reference
  temperature (0 K if the card has none). The deck is in kelvin.
- **PrePoMax** (3.0.0 manual): three step kinds: heat transfer, uncoupled
  and coupled temperature-displacement, each steady or transient. Loads:
  concentrated, surface and body flux, convective film (sink temperature
  and film coefficient), radiation (to a sink, or inside a cavity). Its
  unit systems are in degrees Celsius.
- **SimScale**: its pages could not be read today; not relied on here.

## What ccx 2.23 does (tried on the 10 x 10 x 200 mm column)

Conductivity 50 W/(m K), expansion 1.2e-5 /K, E 210000 MPa.

| case | by hand | ccx |
|---|---|---|
| ends held at 20 and 120: the temperature along it | a straight line | within 0.0005 |
| the heat flux | 25 mW/mm2 | 25 |
| the heat in at the hot end | 2500 mW | 2500 |
| free, 100 hotter throughout: its growth, its stress | 0.24 mm, 0 | 0.24 mm, 3e-11 MPa |
| base at 120, a film of 1000 W/(m2 K) to 20 on top: the top | 40 | 40 |
| base at 120, 5 mW/mm2 in at the top: the top | 140 | 140 |
| base at 120, 0.1 mW/mm3 throughout: the top | 160 | 160 |

- Held at both ends in the same straight-line temperature, its stress is
  -111 to -141 MPa around the -126 of the simple formula, which takes the
  stress as even across it; why was not looked into. The release's check
  should be a bar uniformly hot between its ends, where the formula is
  exact.
- Coupled and uncoupled gave the same answers here.
- Nothing holding the temperature (a flux alone): ccx reached 6e11 degrees
  and stopped, "too many cutbacks". To be refused by GridForge first.
- No conductivity: ccx stops. To be refused by name, as a density is.

## Proposed for 1.0

- Steady only. Transient later.
- On faces: a temperature, a heat flux, a film (coefficient and the
  temperature around it). In a solid: heat per volume.
- Material: conductivity, and expansion for the stress; from FreeCAD's
  cards (their Thermal model) as the elastic values are.
- One temperature for the whole part before it is heated, where it is free
  of thermal stress: 20 degrees C to start with, always shown.
- Results: temperature, heat flux, the heat through each held face, and
  the displacement and stress the expansion causes.

Left out: transient heat, temperature-dependent values, and radiation. Two
users report cavity radiation in ccx off from their hand answers
(calculix.discourse.group 1241, prepomax.discourse.group 1979); not checked.

## Chosen on the recommendation, for David to confirm (2026-12-23)

1. **Kelvin in the files, degrees Celsius in the window.** The first
   recommendation was Celsius everywhere; David asked why not the SI unit.
   FreeCAD's decks and COMSOL's SI system are in kelvin, and radiation,
   when it comes, needs absolute temperatures.
2. **Two kinds**, "heat" and "thermal stress" (study spec 4.11). The coupled
   form matters only where the deformation changes the heat's path, and can
   come later.
