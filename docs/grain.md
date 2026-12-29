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

## In the window

A material's Properties have "Stiffer one way...", which gives it nine values, all alike to begin with; type in the
data sheet's. Then click a face the grain runs out of and choose Along, out of this face; another, and Across. A round
face offers its axis for the growth rings to go round. Any other angle is typed in the material's Properties. Arrows in the
view show how it lies: dark along, light across.

## In the results

Three fields beside the von Mises stress, which says little of wood: `stress along the grain`, `largest pull
across the grain` and `shear along the grain`. Where plies that lie different ways are joined, CalculiX gives one
averaged stress for both, so the three are left out there, and the run says so.

## From a scan

A CT scan shows where the grain runs round a knot and how dense the wood is. A file with these, as voxels (`.vti`) or cells
(`.vtu`), can be named in the study (its specification, section 4.3, "From a scan"); any program that writes such files will do. Each element
then has its own grain and its own density, and its stiffness goes with the density by a power you give.

In the window, the material's Properties have "Scan of ...'s inside..." for each part made of it. GridForge reads the file, says how
large it is beside the model and what values it holds, and asks what its lengths and its density are in, as the file does
not say. The file is copied into the study. The results carry each element's grain and density.

Each element takes the mean of the scan inside it. That matters: a scan is speckled, and where the stiffness goes with the
square of the density, a mean is softer than a pick of single voxels. On the beam below, whose published model has a density in
each element 38 % from its neighbor's, reading it back through voxels of 2.5 mm made it bend 7 % less stiffly.

Where, of the elements that meet at a node, one has its grain more than 10 degrees off their middle one, the stresses along and across it are
left out there, as CalculiX averages them.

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

The three stresses along and across the grain were also held against a published model of a real beam, solved
elsewhere by CalculiX with a grain for every element
([Huber and others, reclaimed timber, 2025](https://zenodo.org/records/17682667), CC BY 4.0, board 1): at the 6439 nodes where
its grain is well defined, the formulas give its own stress along the grain within 0.1 % of that stress's root mean
square, and the pull and shear across within 6 %.

### A real beam, element by element

Board 1 of the same dataset, a reclaimed spruce beam two metres long, 88 933 elements, solved by its authors with CalculiX
and by GridForge from their mesh. Their files give averages at the nodes; each element's own grain and density were
worked back from those (98 of 100 directions came out of length 1 within 0.03 %, which nothing in the sum asked for). Their law is not in the files
and was found from their stresses: the stiffness goes with the square of the density, 10700 MPa along the grain at 390 kg/m3, held
from about 800.

| GridForge beside the authors' result | off by |
|---|---|
| the bent shape, the ends moved as theirs | 0.016 % |
| the stress, the same (rms) | 1.4 % |
| the bent shape, held at one end and turned at the other by 1 Nm | 0.65 %, its size 0.01 % |

This checks that GridForge gives each element what the scan says and solves it as others do. It does not check the
law, nor the beam against its test. Two small blocks with answers by hand are in the tests: one of a density that rises evenly (within 0.4 % at
5 mm elements and 0.12 % at 2.5 mm) and one of slanted grain whose arrows point back and forth.

## Not there yet

- A limit to hold the stresses along and across the grain against.
- Seeing the scan in the window before the solve.
- Finding the grain in a plain CT scan, which holds densities alone: the file has to have its directions already.
