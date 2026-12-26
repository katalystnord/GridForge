# Electric fields, by openCFS

David chose openCFS for electric fields, magnetic fields and sound on
2026-12-26 (the comparison and the trial:
[survey/em-acoustics-solvers.md](survey/em-acoustics-solvers.md)). This is
the first of them, for after 1.0: the electric field between conductors held
at given potentials, in what fills the space between them. It answers how
much charge a volt moves (the capacitance), how strong the field gets and
where (whether the insulation holds), and how much energy is stored. The
format is study spec 4.16.

## How others do it

- COMSOL holds faces at an Electric Potential or at Ground, needs at least
  one of them grounded, and gets the capacitances between many conductors by
  a sweep over their terminals
  ([the sweep](https://doc.comsol.com/6.4/doc/com.comsol.help.acdc/acdc_ug_modeling.06.31.html),
  [an account of it](https://www.comsol.com/blogs/how-to-calculate-a-capacitance-matrix-in-comsol-multiphysics)).
- FreeCAD, through Elmer, puts an electrostatic potential on faces, takes the
  air around as a meshed solid with a material, and leaves the capacitance in
  the solver's own output
  ([its potential](https://wiki.freecad.org/FEM_ConstraintElectrostaticPotential/en),
  [an example](https://wiki.freecad.org/FEM_Example_Capacitance_Two_Balls/de)).

So here: a potential in volts on groups of faces, 0 V said to be ground; what
fills each solid by its relative permittivity, FreeCAD's own card value;
every other face without a charge. The capacitance, the charges, the energy
and the strongest field are given as results, not left in a log.

## Who works out what

openCFS gives the potential at every node. The field, the energy and the
charges are worked out from it by GridForge on the same elements, and are
marked derived. The charge on a conductor is what its nodes' equations are
out of balance by, as a support's reaction is. openCFS's own charge, summed
over the faces, was 1.6 % off by hand on a coarse mesh of the spherical
capacitor where this was 0.05 % off. openCFS's own energy is held against
ours in every solve, and a warning says so where they differ by over 1 %.

## What it is held to

| case | by hand | GridForge |
|---|---|---|
| two slabs between plates, one of a relative permittivity of 4 (the numbers from the exact potential, no solve) | 80 and 20 V/mm | the same, to 1e-6 |
| a spherical capacitor, 10 and 20 mm (examples/spherical-capacitor, solved by openCFS 26.12, 7228 nodes) | 2.22530 pF | +0.0032 % |
| its field at the inner sphere, the strongest in any one element | 200 V/mm | +2.9 % |

## Not yet

- Conductors that float (no net charge) or are given a charge.
- A potential on a face between two solids (a thin conductor inside).
- The capacitances between three or more conductors, one solve each.
- The space around a part, made by GridForge: today it is a solid of the
  geometry, as in FreeCAD.
- Fields that change over time, conduction, piezoelectricity, and the force
  the field puts on a part.
