# box-tied: two blocks tied together, pulled apart

box-contact's two blocks (`twoboxes.step` meshed apart, steel, E 210000
MPa, nu 0.3, the same symmetry planes), the contact between Face2 and
Face7 **tied** (study spec 4.9: ccx's PRESSURE-OVERCLOSURE=TIED, K =
210000 MPa/mm, stick slope 210000), the far end (Pulled, x = 20) moved
+0.021 mm: pulled, where box-contact pushed.

## By hand

The same series as box-contact, in tension: the tie holds the faces
together as a spring of K per unit area whichever way they are loaded.

    s = 0.021 / (10/210000 + 10/210000 + 1/210000) = +210 MPa

| what | by hand | ccx 2.23 |
|---|---|---|
| sxx, every node | +210 MPa | 209.998 (extrapolated to the nodes) |
| opening s / K | 0.001 mm | |
| ux at x = 10, first block / second | 0.010 / 0.011 mm | 0.010 / 0.011 |
| reaction on Pulled (100 mm2) | +21000 N | 21000.0 |
| CPRESS on Face2's 21 nodes | -210 MPa (a pull) | -210 |
| COPEN there (positive: opened) | +0.001 mm | 0.001 |

Both blocks contract alike sideways (the same material, the same
stress), so the tie carries no shear and the stick slope does not enter.

Written whole by GridForge (`gf-study deck pull.json
../../step/twoboxes.step --size 5 --order 2`: the same mesh as
box-contact's), solved by ccx 2.23 (GridForge's own build) on 2026-11-27
in one increment of two iterations, its only warning the default
increments of a step contact makes nonlinear.

## Why the deck has a *FRICTION card

Without one, ccx 2.23 stops: "*ERROR in springforc_f2f: for contact with
pressure-overclosure=tied a stick slope using the *FRICTION card is
mandatory" (tried 2026-11-27). Its reader refuses a friction coefficient
of 0 or below (frictions.f), and the manual says the coefficient is
irrelevant for tied faces; the deck writes 1, and says so.

Checked the other way (tests/CMakeLists.txt): solved untied (LINEAR) the
blocks came apart: sxx 0, the reaction 0: red.
