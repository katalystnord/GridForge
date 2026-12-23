# Flow through a bent tube, solved by OpenFOAM®

Water through a tube bent through half a turn: a 10 mm bore, a wall 2 mm
thick, its middle on a circle of radius 80 mm. Unlike the straight pipes
beside it, what is given is the part, the hollow tube (`tube.step`, from
`tube.geo` by Gmsh). The mesh step's `inside` finds the water in it: from
face 2, the bore, closed at the rings at its ends, faces 3 and 4. The
water's own faces are then the bore (1), the inlet (2) and the outlet (3).

It comes in at 20 mm/s: a Reynolds number of 199, laminar.

    GF_FOAMRUN=/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun \
        ../../build-ninja/src/gf-study run .

## The published answer

In a bend the water at the middle is thrown outward and returns along the
walls, two swirls that raise the friction. C. M. White's correlation
(Streamline flow through curved pipes, Proc. R. Soc. A 123, 1929), as the
`fluids` library documents it, gives how much, by the Dean number
De = Re sqrt(d / D), d the bore and D the bend's diameter:

    f / f_straight = 1 / (1 - (1 - (11.6 / De)^0.45)^(1 / 0.45))

for De from 11.6 to 2000 and d / D up to 0.066. Here d / D = 0.0625 and
De = 49.8, so 1.244 times Hagen-Poiseuille's gradient for a straight pipe,
6.419e-9 MPa per mm: 7.987e-9. The comparison is made over 100 to 170
degrees of the bend, along its middle, where the flow has settled.

## What it gave (2026-12-23)

OpenFOAM 14 (build 14-a4867fc914c1), on this machine:

| mesh | cells | against a straight pipe | against White |
|---|---|---|---|
| 1 mm | 16081 | 1.131 | -9.1 % |
| 0.8 mm | 26142 | 1.149 | -7.7 % |
| 0.6 mm (this study) | 92740 | 1.248 | +0.3 % |
| 0.5 mm | 114502 | 1.249 | +0.4 % |

The coarse meshes are the lesson: they converge as neatly, and a straight
pipe is right within 0.3 % at 1 mm, but the swirls are weak and a coarse
mesh damps them. (On the 0.8 mm mesh, central differencing gave 1.243, and
first order upwind 2.76.) `gf-study converge` is how to find out for a part
with no published answer.

The test `openfoam_solves_the_bent_tube_to_whites_friction` runs this study
and holds it to 2 %.

`Water.FCMat` is FreeCAD's own card
(`src/Mod/Material/Resources/Materials/Fluid/Water.FCMat`), by Qingfeng
Xia, LGPL-2.1-or-later, copied unchanged.
