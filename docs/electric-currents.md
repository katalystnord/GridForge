# Electric currents, by openCFS

David's go on 2026-12-27: current first, then sound, magnetic fields and
piezoelectric parts. This is the steady current through what conducts: the
resistance, the voltage drop, where the current crowds, and the heat it makes.
The format is study spec 4.17; the electric field is its twin
([electric-fields.md](electric-fields.md)) and shares its code.

## How others do it

- COMSOL's [Electric Currents](https://doc.comsol.com/6.3/doc/com.comsol.help.acdc/acdc_ug_electric_fields.07.048.html)
  has every face insulated unless told otherwise. Its
  [Terminal](https://www.comsol.com/support/learning-center/article/manually-implementing-a-boundary-terminal-condition-143492)
  is one potential over the faces picked, settled by the current given.
- Ansys Mechanical's
  [Electric analysis](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/wb_sim/ds_static_elec_analysis_type.html)
  takes voltages and currents, and hands the heat made to a thermal analysis.

So here: a potential or a current on groups of faces, every other face
insulated, and the heat made kept as a field.

## How it is solved

openCFS holds faces at a potential; a current given over faces is spread evenly
in it, which a real contact does not do. So a group given its current is solved
1 V above the rest, and potential, current and heat are scaled to the current
asked for. The equations are linear: nothing is lost by it. The notes and the
case's comments say so.

The current into each group is what its nodes' equations are out of balance by.
Two checks run in every solve, and warn past 1 %: that the currents cancel, and
that openCFS's own power is ours.

## What it is held to

| case | by hand | GridForge |
|---|---|---|
| two metals in a row, 1e6 and 4e6 S/m, 50 A (the numbers from the exact potential, no solve) | 0.125 mohm, 0.3125 W | the same, to 1e-6 |
| a quarter ring of copper, 100 A (examples/copper-busbar) | 4.79879 uohm | -0.0005 % |
| the heat it makes | 47.9879 mW | +0.0006 % |
| its largest current density, at the inside of the bend | 1.82048 A/mm2 | +0.35 % |

## Not yet

- The heat made handed to CalculiX, for a busbar that warms up.
- A conductivity that changes with the temperature.
- Several groups given a current at once.
- The resistance of a contact between two parts.
- Currents that change over time.
