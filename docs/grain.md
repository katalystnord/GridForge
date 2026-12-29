# Wood, plywood, composites: a stiffness by direction

Built 2026-12-29. Wood is ten to twenty times stiffer along its grain than across it; carbon fiber and
printed parts are uneven too. GridForge takes such a material by nine values and is told which way it lies in
each part. The rules are in [the study's specification](specs/study-v1.md), section 4.3, "By direction".

## What it takes

- **Nine values**, in place of one Young's modulus and one Poisson's ratio: a modulus along each of the material's
  own X, Y and Z, three ratios and three shear moduli. They are typed in the study, or come from a FreeCAD
  material card (its OrthotropicLinearElastic model, by the same names).
- **Which way it lies**, for each part. For wood, X is along the grain, Y goes across the growth rings and Z along
  them. A plank has one direction `along` and one `across`; a log has the grain `along` and a point on its pith, and
  its rings go round that.

The same card may lie several ways in one part file: each ply of a plywood is a solid of its own.

## What it refuses, and why

- **Ratios no material can have.** Every pair of directions has two ratios, XY and YX, far apart in wood
  (0.37 and 0.03), and data sheets name them both ways round. One read the wrong way is the usual mistake; where the
  numbers show it, GridForge says so instead of solving.
- **A part whose directions are not said.** CalculiX would take it as lying along x, y and z without a word.
- **Not checked yet:** thermal stress, an impact, a plastic curve. OpenFOAM's solid solver takes one stiffness
  all ways round and refuses by name.

## How it was checked

Against answers worked out by hand, on numbers that all differ so that none can stand in another's place
([the cases](../tests/fixtures/calculix/box-grain/README.md)):

| case | by hand | CalculiX |
|---|---|---|
| a block pulled across its grain | 0.0111111 strain | the same, to six digits |
| the grain turned 30 degrees: it shears though nothing shears it | -0.00238123 | the same, to six digits |
| a ring of wood round its pith, pressed from within | opens by 0.035995 mm | 0.03597 to 0.03602 mm |
| a column buckled across its grain, toward its weak shear | 25.478 N | 25.506 N |

## Not there yet

- Stresses along and across the grain in the results: they are along x, y and z for now. The von Mises stress says
  little of wood, which breaks at very different stresses along and across.
- A grain that turns or a density that varies through the part, as a scan would show it.
