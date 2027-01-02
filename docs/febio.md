# Soft and wet materials, by FEBio

David made FEBio a core toolkit on 2027-01-01: biological materials are what GridForge is for, and FEBio is made for
them. It is MIT, and runs as a separate program behind the toolkit door (`gf-febio`). FEBio's fast solver is Intel's closed
library; ours is built with MUMPS instead, from our public copy of it, and gives the same answers in 545 of the 550 tests of
FEBio's own that were compared, the other five listed there
([what was compared](https://github.com/katalystnord/FEBio/tree/gridforge-dev/gridforge)).

## What it solves here

Static steps, one after another: forces, pressures, moments, gravity and displacements, on solids with a stiffness alike in
all directions, in small or large deformations; films (15-node prisms) as well as tetrahedra. And what CalculiX does not:

- **a material that swells in water** (study spec 4.3, "Swelling"). The water settles first, unloaded, and the steps follow;
- **a neo-Hookean solid** (study spec 4.3, "Law").

In the window: Study, Solve With, FEBio; and a material's menu, Swelling in Water.

Refused by name: contact, bolts, spin, elastic supports, plastic and foam materials, a stiffness by direction, shrinkage,
values from a file, a support or a displacement that begins after the first step, and lines written by hand. Buckling,
heat and vibration are CalculiX's.

## How others do it

FEBio has the swelling as a material of its own, "Donnan equilibrium", which cannot stand alone and is put in a "solid
mixture" with an elastic one; it gives the state once the water has come to rest, not the way there
([its manual](https://febiosoftware.github.io/febio-feature-manual/features/solid_material_donnan_equilibrium)). Here it
is one property of one material, and GridForge writes the mixture. In Abaqus it has been done by way of its heat
equations ([an account](https://link.springer.com/doi/10.1186/1475-925X-1-8)).

## What it is held to

A block of 10 x 20 x 30 mm, E = 0.5 MPa and Poisson's ratio 0.2, a fixed charge of 200 mol/m3, 80 % water, a bath of
300 mol/m3 at 20 degrees Celsius (`examples/swelling-gel`; its README has the equations):

| | by hand | FEBio |
|---|---|---|
| swollen freely, the far corner | 0.9812135, 1.9624269, 2.9436404 mm | the same |
| the same, neo-Hookean | 1.1647402, 2.3294804, 3.4942206 mm | the same |
| its four sides held: it rises | 4.6250514 mm | the same |
| and pushes on them by | 0.0864913 MPa | the same |
| pressed by 0.02 MPa while wet | 0.6784568, 2.0977191, 3.1465787 mm | the same |
| dry, pulled to 11 mm | 0.0602818 MPa | the same |

The same to the digits given: within 3e-7 mm and 2e-9 MPa, and the supports' forces within 2e-4 N.

Against CalculiX 2.24 on the same meshes of a dry block (2027-01-01):

- bent, twisted, pulled, loaded through a point, by its own weight, and in two steps: displacements, stresses and the supports'
  forces agree to within 0.02 %;
- pressed to 0.944 of its length: 0.5630837 mm by hand, the same by FEBio, 0.563014 by CalculiX (0.012 % off);
- torn sideways at an edge where two supports disagree, by a tenth of its thickness: up to 1 % of the movement apart. The
  tetrahedra are then bent so hard that it matters how many points they are looked at in, 8 in FEBio and 4 in CalculiX:
  FEBio with 4 moved by as much. At a hundredth of that movement the two are within 0.01 %.

## How fast

Whole runs, in seconds, the best of three (two for the second): 8 threads on an AMD Ryzen 9 5900X that was also busy with other work, 2027-01-02. Intel's
is its MKL 2025.3 in an FEBio built for this timing alone; nothing of it is in GridForge or in our copy of FEBio.

| model | equations | Intel's PARDISO | MUMPS as Ubuntu builds it | ours: MUMPS with OpenMP and METIS |
|---|---|---|---|---|
| a block, pulled | 45,000 | 0.89 | 2.23 | 0.96 |
| a larger one | 201,720 | 7.24 | 13.25 | 7.84 |
| FEBio's test bi13 | 76,430 | 7.17 | 8.61 | 6.59 |
| sh66 | 272,262 | 4.42 | 6.13 | 4.46 |
| fl37 | 76,430 | 4.83 | 6.00 | 3.97 |
| ri08 | 15,876 | 2.90 | 4.47 | 1.98 |

So nothing is lost without Intel's library, on this processor; on one of Intel's own it has not been tried. Ubuntu's build has no
threads of its own, only those of the matrix library under it. Ours needs the OpenBLAS that uses OpenMP
(`libopenblas0-openmp`, which the package asks for): beside Ubuntu's usual one the first block took 5.5 s.

## Worth knowing

- **Films.** FEBio looks at each 15-node prism in 21 points, CalculiX in 9, and is the stiffer on a coarse mesh. A clamped film
  of 20 x 20 x 0.05 mm under pressure sags 0.0295 mm (CalculiX, triangles of 0.5 mm). With triangles of 1 mm FEBio gives
  0.0285 and CalculiX 0.0291; with 2 mm, 0.0190 and 0.0259. So a film by FEBio wants the finer mesh. FEBio's own kind with 8
  points cannot be had from its file; made to be had, it gave stresses at the nodes without meaning, and is not used.
- **Reactions.** FEBio keeps none for a node held by its "zero displacement"; ours are held by a displacement of 0 instead.
- **Node stresses** are means over the elements that meet there, as CalculiX's are.
