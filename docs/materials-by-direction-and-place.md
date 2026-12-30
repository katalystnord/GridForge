# Materials that vary by direction and by place

Built 2026-12-29. Most materials are taken as the same in all directions and the same throughout, and then nothing here
concerns you: GridForge does not ask. For a material that is not, you can define how. The rules are in
[the study's specification](specs/study-v1.md), section 4.3.

## Values by direction

A material may have nine values in place of one Young's modulus and one Poisson's ratio: a modulus along each of its own X, Y
and Z, three ratios and three shear moduli. They come from a FreeCAD material card (its OrthotropicLinearElastic model, by the same
names) or are typed in the study. To type them, right-click the material in the Study tree and choose Values by Direction: it
gets nine, all alike, to be changed from there.

How the material is turned in a part belongs to the part. Until you say, its X, Y and Z are the model's, and the part's
Properties, the deck and the run's messages say so. To turn it, click a face and choose X, or Y, out of this face; a round face offers
its axis, for a material wound about it. Or type the directions in the part's Properties. Arrows in the view show what you said:
dark along X, light along Y. Parts of one material may be turned differently.

## Values place by place

A part may take its density, its material's directions, or both from a file. Right-click the group of solids in the Study tree
and choose Values from a File. GridForge shows how large the file is beside the model and what it holds, asks what its lengths and its
density are in, as the file does not say, and copies it into the study.

Any program can make such a file. It needs:

- to be a VTK file of voxels (`.vti`) or cells (`.vtu`), lying where the part does;
- for a density, an array of one number;
- for a direction, an array of three numbers, or three arrays of one whose names end in X, Y and Z.

A few lines of Python with VTK or PyVista will do. Each element takes the mean of the file inside it, so a finer file is averaged
and not picked from. In a direction, forward and back are the same.

To see what each element takes, choose Show its Values in the part's Properties, before any solve. The part is colored by its density, and
by each value its material's table gives for that density. A direction is drawn as sticks, colored by how far each lies off the middle
one. Cut the part across x, y or z to see inside. It is read just as the solve reads it, so a file that lies elsewhere, is turned, or is in
another unit shows here, or is refused here, and not after the solve.

## Stiffness against density

A density changes only the weight, unless the material has a table that says how its stiffness goes with it. Where a part takes its
density from a file, its material's Properties offer one: rows of a density and a value, straight between them and held beyond both ends.

## Stresses in the material's own axes

In a study with such a material, stresses are still along the model's x, y and z. Right-click a step and choose Stress in the Material's Axes to have them along each
material's own X, Y and Z as well. CalculiX gives one averaged stress at a node, so they are left out where parts turned differently meet,
and where a file turns the directions by more than 10 degrees between the elements at a node; the run says where.

## What it refuses, and why

- **What contradicts itself.** Every pair of directions has two ratios, XY and YX, and data sheets name them both ways round.
  Where the numbers show that one was read the wrong way, GridForge says so instead of solving.
- **What would do nothing.** Values from a file, or a turn, given to a group that has its material by another group's name: the solve names
  that group.
- **Not checked yet:** thermal stress, an impact, a plastic curve beside values by direction; heat with values place by place.
  OpenFOAM's solid solver takes neither, and says so.

## How it was checked

Against answers worked out by hand, on numbers that all differ so that none can stand in another's place
([the cases](../tests/fixtures/calculix/box-by-direction/README.md)):

| case | by hand | CalculiX |
|---|---|---|
| a block pulled along its Y | 0.0111111 strain | the same, to six digits |
| its X turned 30 degrees: it shears though nothing shears it | -0.00238123 | the same, to six digits |
| a ring whose Y points out from its axis, pressed from within | opens by 0.035995 mm | 0.03597 to 0.03602 mm |
| a column buckled toward its weak shear | 25.478 N | 25.506 N |

In the tests too: a block whose density rises evenly from end to end, its stiffness by a table (0.2 % from the answer by hand
at 5 mm elements and 0.06 % at 2.5 mm), and one whose directions come from a file, its arrows pointing back and forth.

### A real part, element by element

A published set of real beams, measured by CT and solved by its authors with CalculiX, has a direction and a density in every element
([Huber and others, reclaimed timber, 2025](https://zenodo.org/records/17682667), CC BY 4.0). Its board 1, 88 933 elements,
was solved by GridForge from their mesh. Their files give averages at the nodes; each element's own values were worked back from
those, and their stiffness against density was found from their stresses, as the files do not give it.

Off from the authors' result, with the stiffness by a table of density:

| | a row every 10 kg/m³ | a row every 50 kg/m³ |
|---|---|---|
| the bent shape, the ends moved as theirs | 0.018 % | 0.014 % |
| the stress, the same (rms) | 1.4 % | 1.4 % |
| the bent shape, held at one end and turned at the other by 1 Nm | 0.65 % | 0.76 % |
| how far it bends, the same | 0.04 % less | 0.4 % less |

The stiffness found goes as the square of the density, and a table is straight between its rows, so it lies a little above such a
curve: with rows far apart the beam is slightly too stiff. Run on 2026-12-30. The comparison checks that
GridForge gives each element what the file says and solves it as others do, not that the beam behaves so.

## Not there yet

- A limit to hold the stresses in the material's axes against.
