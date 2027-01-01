# STEP fixtures for gf_mesh

Geometry for the Netgen mesher's tests. Each has an answer known without
any mesher.

| file | what | known answer |
|---|---|---|
| `box.step` | a 10 x 20 x 30 mm box at the origin, one solid | 6000 mm3; 2200 mm2; six faces |
| `twoboxes.step` | two 10 mm cubes side by side, x 0 to 10 and 10 to 20, two solids touching at x = 10 | 1000 mm3 each |
| `overlapping.step` | two 10 mm cubes, x 0 to 10 and 5 to 15, two solids that overlap by half | a fault: 500 mm3 would belong to both |
| `tworoots.step` | two 10 mm cubes apart, x 0 to 10 and 20 to 30, each its own root in the file | 1000 mm3 each, two solids |
| `plate.step` | a plate 20 x 10 x 1.5 mm at the origin | 300 mm3; top and bottom 1.5 mm apart, the sides 10 and 20 mm from the side opposite |
| `ball.step` | a ball of radius 10 mm at the origin: one face, a seam and two poles | 4188.790 mm3; its surface closes |
| `openbox.brep` | a 10 mm cube without its top face (z = 10), its open shell made a solid | a fault: four edges at z = 10 border one face each |
| `boxhole.step` | `box.step` with a 4 mm round hole through it along z, at x 5, y 10 | 6000 - 120 pi mm3; the box's faces x = 0, x = 10, y = 0, y = 20 unchanged but numbered 1, 6, 2, 4; z = 0 and z = 30 pierced (200 - 4 pi mm2) |
| `column.step` | a column 10 x 10 mm square, 200 mm tall, standing on the origin (base face 5 at z = 0, top face 6 at z = 200) | 20000 mm3; I = 833.33 mm4 about either axis |
| `quarter-ring.step` | a quarter of a ring about z, radii 10 and 20 mm, 4 mm high (faces 1: outside, 2: z = 4, 3: x = 0, 4: z = 0, 5: y = 0, 6: the bore) | 300 pi mm3; pressed from within, Lame's stresses, or Lekhnitskii's where its stiffness goes by direction |
| `pipe.step` | a round pipe's water, radius 5 mm, 200 mm long along z from the origin: its wall face 1, outlet face 2 at z = 200, inlet face 3 at z = 0 | 5000 pi = 15707.96 mm3; laminar flow by Hagen-Poiseuille: dp = 8 mu L U / R^2, centre speed 2U |
| `flange.step` | a pipe along z, 40 mm long, radius 8 outside, on a flange of radius 20 and 5 mm thick with four bolt holes of radius 1.5; its bore of radius 5 to z = 25, then 3 (faces: 12 the wide bore, 11 the step at z = 25, 9 the narrow bore, 10 the flange's underside, 3 the ring at z = 40, 5 to 8 the bolt holes) | the space in its bore, pi (25 x 25 + 9 x 15) = 2387.61 mm3 |
| `slanted.step` | a block y 0 to 20, z 0 to 30, x from 0 to the slanted plane x = 10 + y / 2 (faces 1: y = 0, 2: the slant, 3: y = 20, 4: x = 0, 5: z = 0, 6: z = 30) | 9000 mm3; the slant 30 x 500^0.5 = 670.82 mm2, at other than a right angle to y = 0 and y = 20 |
| `torus.step` | a ring around the z axis, radius 10, its tube 1.2 in radius | 2 pi^2 R r^2 = 284.245 mm3; Netgen folded a quadratic element of it at every size tried |
| `shell.step` | a thin spherical shell at the origin, radius 10 outside, 9.6 inside | 4/3 pi (10^3 - 9.6^3) = 482.81 mm3; at size 5 with no elements through the wall, its two spheres' triangles cross and Netgen cannot fill it |
| `shoulder.step` | a shaft along x, radius 10.5 for 33 mm, then 10.6 for 35: a shoulder of 0.1 mm | pi (10.5^2 33 + 10.6^2 35) = 23784.53 mm3; Netgen alone could not cover the ring at sizes 8, 6 and 4 |
| `eccentric-tube.step` | a tube 30 long, radius 20 outside, its bore of radius 15 set 4 off the middle along x: the wall 1 thick at x = 20, 9 at x = -20 | 30 pi (20^2 - 15^2) = 16493.36 mm3 |
| `rod.step` | a rod along z, radius 1, 300 long | 300 pi = 942.48 mm3; its walls' size points were once 4.3 million |
| `loose-face-one.step`, `loose-face-two.step` | `box.step`, and two such boxes that touch at x = 10, each with a 5 x 5 face beside them that is in no solid | the face is no part of the mesh |
| `sliver.step` | a 70 x 28 x 20 block with a rib 3.4 wide standing 0.0001 mm proud of it | no mesh is expected: the two sides, 70 x 0.0001, are a flaw to be said |
| `nearly.step` | two cylinders end to end along x, radius 9 for 22.5 mm and 12 for 17.5, 0.0001 mm between them | two solids that do not touch, to be said |
| `dome.step` | a cylinder of radius 9.671, 29.706 mm long, with a half ball of the same radius on its end | pi 9.671^2 29.706 + 2/3 pi 9.671^3 = 10622.85 mm3; at 10 mm, quadratic, one folded element could not be mended by itself |
| `dogbone.step` | the benchmark's dogbone: 150 x 20 x 4 mm, narrow part 60 x 10, R30 transitions | 8699.688877463912 mm3, OpenCASCADE's volume of the solid (`tools/mesh-bench/models/models.json`) |
| `round-bar.step` | a cylinder along x, 200 mm long, radius 5 | pi x 25 x 200 mm3 |
| `pressed-bars.step` | two bars of 10 x 10 x 100 mm end to end along x, two solids | 10000 mm3 each |
| `film.step` | a flat film 20 x 20 x 0.05 mm at the origin (faces 5: z = 0, 6: z = 0.05) | 20 mm3 |
| `film-sheet.step` | a quarter of a sheet 250 x 100 x 0.05 mm, from its middle (faces 1: x = 0, 2: x = 125, 3: y = 0) | 312.5 mm3 |
| `film-hole.step` | the same with a round hole of radius 2 in its middle | 0.05 (400 - 4 pi) = 19.371681 mm3 |
| `film-roll.step` | a film closed into a tube along z, 20 long, radius 5 inside, 0.05 thick | 20 pi (5.05^2 - 5^2) = 31.573006 mm3 |
| `film-bend.step` | a formed film 0.1 thick, 8 wide: 10 flat, a quarter turn of radius 1 inside, 10 flat | 8 (2 + pi/4 (1.1^2 - 1)) = 17.319469 mm3 |
| `film-fold.step` | the same kind folded sharp, square corners | no film, to be said |
| `film-taper.step` | a sheet 20 x 8, 0.05 thick at one end and 0.1 at the other | no film, to be said |
| `surface.step` | a face 20 x 20 mm at z = 0, in no solid, looking up | 0.05 thick: 20 mm3 |
| `surface-bend.step` | three faces, each by itself in the file and in no solid: 10 flat, a quarter turn of radius 1.05, 10 flat, 8 wide | 0.1 thick about its middle it is `film-bend.step`'s film |

`box.step`, `film*.step`, `surface*.step`, `twoboxes.step`, `overlapping.step`, `plate.step`, `ball.step`, `column.step`, `boxhole.step`, `slanted.step`, `torus.step`, `shell.step`, `pipe.step`, `flange.step`, `shoulder.step`, `eccentric-tube.step`, `rod.step`, `loose-face-one.step`, `loose-face-two.step`, `sliver.step`, `nearly.step`, `round-bar.step`, `pressed-bars.step` and `dome.step` come from the `.geo` files through Gmsh
4.14's OpenCASCADE 7.9 (`make.sh`); `dogbone.step` from
`tools/mesh-bench/models.py`; `tworoots.step` from `tworoots.cpp`, OpenCASCADE 7.9's
STEP writer given one body at a time (`make.sh`); `openbox.brep` from
`openbox.cpp`, OpenCASCADE 7.9's own .brep writer (its STEP reader drops a
solid whose shell is open); `turnedbox.brep` is `../freecad/box.brep` with
the orientation in its last line, +1, made -1: the box inside out, -6000 mm3.
