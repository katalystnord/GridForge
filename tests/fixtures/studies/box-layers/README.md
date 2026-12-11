# box-layers

A mesh step with wall layers (study spec 2.1, "layers"): box-sized's box
(`box.step`, 10 x 20 x 30 mm, x by y by z) and set-up, its four faces
along x (faces 3 to 6, y = 0, y = 20, z = 0, z = 30: the group `Walls`)
given three layers of prisms, 0.5 mm on the wall and growing by 1.2
(1.82 mm in all), on linear tetrahedra of at most 5 mm, as
test_wall_layers's box; and its finite-volume case, the polyhedral dual
with the layers' prisms kept (`"finiteVolume": "dual"`, added
2026-12-11), which must fill the box's 6000 mm3 exactly, written in
metres. Then a solve, by CalculiX: the box pulled in x by
126000 N on its end of 20 x 30 mm (face 2, x = 10) under symmetry, so
210 MPa of uniform tension, whatever the elements (box-gfmesh's hand
answer).

Solved by ccx 2.23 (FreeCAD's Flatpak) on 2026-12-11 through `gf-study
run`: 229 C3D4 and 216 C3D6, 264 nodes; sxx 210.000 MPa at every node,
syy and szz below 3e-12. The CLI test runs it with the stand-in ccx.
