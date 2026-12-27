# Magnetic fields

DRAFT, 2026-12-27. Steady currents and the magnetic field round them, by openCFS.

## How it is solved

Two steps in one openCFS run: the electric current through the conductor
(study spec 4.17), then the magnetic field that current makes in everything,
air as well. Edge elements of order 2; order 1 gave the same field as order 0.
The second step's equations go to conjugate gradients with an incomplete
factorization: 3 s where openCFS's own direct solver took 50 and SuperLU 82, on
23015 elements (that count takes in the surface's), the energies the same to ten digits.

## Held to known answers

| case | by hand | openCFS |
|---|---|---|
| 100 A through a wire of radius 5 mm in a tube of air of 20 mm, 2.5 mm mesh: the field's energy | 16.363 µJ | -0.02 % |
| the same, 1.5 mm mesh | 16.363 µJ | -0.005 % |
| the same wire inside a tube of iron, 1000 times as magnetic as air (examples/wire-in-iron-tube), solved by GridForge at sizes 3, 2 and 1.5 mm: the energy of it all | 4.0670 mJ | -0.002, -0.004 and -0.001 % |
| its resistance | 2.1367 µohm | +0.01 % |

## The field at a point

openCFS gives one value to an element, good at the element's center: half of them
within 0.1 %. Averaged at the nodes they were up to 16 % off inside the wire at size
2 mm. So a second-order polynomial is fitted through the centers round each node and
read off there (patch recovery, after Zienkiewicz and Zhu), each region by itself, as
[Guo and Yang](https://arxiv.org/pdf/1607.05898) do where materials meet. At the same size:

| nodes | typically off | worst |
|---|---|---|
| inside the wire | 0.08 % | 0.5 % |
| inside the iron | 0.26 % | 1.7 % |
| in the air between | 1.3 % | 4.7 % |
| on the wire's surface | 3.6 % (1.7 % at 1.5 mm) | 7.3 % |

The strongest in each material is taken on its own side: 2.001 T in the iron, 2 T by
hand. The field kept at a node between materials is the mean of both sides.

## openCFS's own setting leaks beside iron

A steady field's equations have no one answer until a small term is added; openCFS
adds a conductivity of 1e-6 times 1/permeability by itself (`penaltyFactor`), and its
schema advises leaving that alone. In the air beside iron it let part of the field
leak away, more on a finer mesh: 0.22, 0.25 and 0.62 % of the energy at sizes 3, 2
and 1.5 mm. With openCFS's direct solver the loss was the same, and with air in the
iron's place it was gone. GridForge writes 1e-9; at 1e-11, and at a permeability of
10000, the answers stayed the same to 0.002 %.

Where the iterations did not settle, openCFS still ended as if all were well, once
with an energy 1e15 times too high. The adapter reads its `solutionIsOkay` and refuses.

## How far out the air must reach

The outside of the mesh lets no field through, as with COMSOL's Magnetic Insulation and Ansys Maxwell's
default, so air that ends too near squeezes the field. A ring of round wire, mean
radius 50 mm, solved as half of it in half a ball of air, against the formula for
a thin ring (0.16538 µH), itself an approximation:

| the air reaches | inductance |
|---|---|
| 2 times the ring's radius | -7.8 % |
| 3 times | -2.4 % |
| 6 times | -0.5 % |

COMSOL's advice is to [grow the air until the answer settles](https://www.comsol.com/blogs/how-to-choose-between-boundary-conditions-for-coil-modeling/);
[Ansys's](https://innovationspace.ansys.com/forum/forums/topic/changing-the-boundary-region-paddings-in-maxwell-changes-the-results) the same, by trying several sizes.

## Not tried yet

- A coil that closes on itself inside the air, with no ends on the outside.
- Permanent magnets, and iron that saturates.
- The force on a part.
