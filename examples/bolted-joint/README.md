# Two plates held by a bolt, solved by CalculiX

Two steel plates, 40 x 40 x 15 mm, with a bolt of 10 mm through a hole of 11 mm, its head
and its nut 18 mm across and in one piece with it. A quarter is modeled, cut at two planes of
symmetry. Everything is held by contact alone: head on plate, plate on plate, plate on nut.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

First the bolt is tightened: 5000 N in this quarter, 20 kN in the whole bolt. Then the upper
plate's edges are pulled up with 2000 N, the lower one's being held.

| the pull | the bolt's force |
|---|---|
| none | 5000 N |
| 2000 N | 4999 N |
| 8000 N | 8000 N |

While the joint stays shut the plates take the pull and the bolt hardly notices, which is what
a bolt is tightened for. Pulled harder than it was tightened, the plates part and the bolt has
the whole pull, as statics says it must. How it is done: [docs/bolts.md](../../docs/bolts.md).
The part is `joint.step`, made from `joint.geo` by Gmsh.
