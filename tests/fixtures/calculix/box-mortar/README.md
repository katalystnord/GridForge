# box-mortar: two blocks pushed through hard contact

box-contact's two blocks (`twoboxes.step` meshed apart, steel, E 210000
MPa, nu 0.3, the same symmetry planes, the far end pushed -0.021 mm),
the contact between Face2 and Face7 by **mortar** with no stiffness
(study spec 4.9: ccx's TYPE=MORTAR without a *SURFACE BEHAVIOR, which
the manual gives as true hard contact).

## By hand

Hard: neither block goes into the other, so there is no spring between
them, only the two lengths of steel in series:

    s = -0.021 E / (10 + 10) = -220.5 MPa

| what | by hand | ccx 2.23 |
|---|---|---|
| sxx, every node | -220.5 MPa | -220.498 (extrapolated to the nodes) |
| ux at x = 10, both blocks | s / E 10 = -0.0105 mm | -0.0105 |
| reaction on Pressed (100 mm2) | -22050 N | -22050.0 |
| CPRESS on Face2's 21 nodes | 220.5 MPa | 220.5 |
| COPEN there | 0 | -1.8e-32 |

Against box-contact's penalty spring (K = E per mm, -210 MPa), the
difference is that spring's 0.001 mm.

Written whole by GridForge (`gf-study deck push.json
../../step/twoboxes.step --size 5 --order 2`: box-contact's mesh),
solved by ccx 2.23 (GridForge's own build) on 2026-11-28 in one
increment of two iterations. Its warnings: the default increments of a
step contact makes nonlinear, and "no elastic constants were assigned
to material CONTACT1": ccx keeps a surface interaction among its
materials, and this one has nothing but its name. ccx also wrote four
empty files for mortar contact (contact.fbd, intpoints.out,
slavintmortar.out, slavtan.fbd), not kept.

Checked the other way (tests/CMakeLists.txt): solved with a linear
behavior of K = 210000 under the same mortar, sxx came out -210 and the
reaction -21000: red.
