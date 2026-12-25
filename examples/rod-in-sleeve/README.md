# A hollow rod in a sleeve, and the heat between them, solved by CalculiX

A steel rod of 10 mm radius with a 5 mm bore sits in a sleeve of 15 mm, 10 mm long.
The bore is held at 400 K, the sleeve's outside at 300 K. Where they touch, 3 mW pass
per mm^2 and per degree, as between stainless steel faces pressed together: a contact
with a `conductance`.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

By hand, three resistances in a row, each per 10 mm of length L:

    ln(10/5) / (2 pi k L)  +  1 / (2 pi 10 L h)  +  ln(15/10) / (2 pi k L)

| | by hand | solved |
|---|---|---|
| heat in at the bore | 113609 mW | 113587 mW |
| heat across the contact | 113609 mW | 113643 mW |
| between the two faces | 60.27 K | 60.29 K |

Without the contact's resistance it would be 285960 mW. Why the pair is tied in the
deck, whatever it is for the forces: [docs/heat.md](../../docs/heat.md). The part is
`rod.step`, made from `rod.geo` by Gmsh.
