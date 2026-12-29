# box-grain, box-slant-grain, ring-grain, column-grain: stiffness by direction, against hand answers

One material in all, numbers of the size of a softwood's, chosen for the test and not measured on any
wood: moduli 11000 along the grain (X), 900 (Y) and 500 MPa (Z); ratios XY 0.37, XZ 0.47, YZ 0.43; shear moduli
XY 700, XZ 650, YZ 35 MPa. All nine differ, so none can stand in another's place unseen. Written whole by GridForge
(`gf-study deck pull.json ../../step/box.step --size 5 --order 2`; the ring `press.json`, `quarter-ring.step`,
`--size 2`), solved by ccx 2.23 (GridForge's own build) on 2026-12-29 with no warning.

## box-grain: the grain upright

The 10 x 20 x 30 mm box pulled along x by 10 MPa on symmetry planes, its grain along z and Y along x (so Z lies
along y). By hand the strains are 10 / 900 = 0.0111111 along x, -0.43 x 10 / 900 = -0.0047778 along y, and
-0.37 x 10 / 11000 = -0.00033636 along z. ccx: the same, 1.1e-8 off at worst.

## box-slant-grain: the grain turned 30 degrees in the plane it is pulled in

The compliance turned by hand (Lekhnitskii, Theory of Elasticity of an Anisotropic Body): 0.00375824 along x,
-0.00063501 along y, -0.00151490 along z, and a shear of -0.00238123 (half the engineering one) though nothing
shears it. A symmetry plane on x or y would stop that, so both ends are pulled and one rests on
springs of 1e-6 MPa/mm, which hold nothing. ccx: the same, 4e-10 off at worst once the small turn of the
whole block is taken out.

## ring-grain: the growth rings about a pith

A quarter of a ring, radii 10 and 20 mm, the grain along its axis z, 1 MPa in the bore, no strain along z.
Lekhnitskii's answer for a ring whose stiffness goes round it: with b_ij = s_ij - s_iz s_jz / s_zz and
k = sqrt(b_rr / b_tt) = 0.744919, the stress out from the axis is A r^(k-1) + B r^(-k-1), that round it k (A r^(k-1) - B r^(-k-1)),
A and B from -1 MPa at the bore and 0 outside. By hand the bore opens by 0.0359945 mm and is pulled round by
1.56868 MPa. ccx on 432 elements: 0.03597 to 0.03602 mm, 1.5515 to 1.5797 MPa. This one also holds the
order the values go in about a line, where ccx's axes are out, round and along: GridForge writes the wood's
as Y, Z, X, its ratios XY and XZ read the other way round.

## column-grain: a column buckled, the grain across it

column-buckle's column (10 x 10 x 200 mm, held at its base) with the grain along x and Y along y, so it bends by EZ = 500 MPa
both ways and shears by YZ (35 MPa) toward y, XZ (650) toward x. Euler: 25.702 N both ways. A beam with its shear taken
in (k = 5/6, 300 pieces, written for this in Python) gives 25.478 toward y and 25.690 toward x; ccx 25.506 and 25.722 on the 5 mm
mesh kept here, 25.485 and 25.711 on one of 3.3 mm.

Solved the same day and not kept: the same column with its grain along it, 559.65 and 560.07 N against the beam's 559.61 and
560.02 (Euler 565.45); and the first frequencies of both, 197.76 and 197.90 Hz against 197.64 and 197.78, 42.235 and
42.587 against 42.200 and 42.530.
