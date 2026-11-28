# What Gmsh measured

`twoboxes-apart`: the two boxes of `tests/fixtures/step/twoboxes.step`,
kept apart for contact. `geometry.json` is GridForge's
(`gf-study geometry twoboxes.step -o DIR --apart`); `measure.log` is what
Gmsh 4.14.0 printed measuring the same `part.brep` with GridForge's script
(src/gmsh/GmshJob.cpp, measureScript), taken from the job folder of
`gf-study mesh twoboxes.step --size 5 --apart --mesher gmsh` on
2026-11-28.

By hand (twoboxes.geo): two 10 mm cubes side by side along x, so the two
faces at x = 10, one of each box, are alike in area (100 mm2) and centre
(10, 5, 5); Gmsh's surfaces 2 and 7. Only the solid each bounds tells
them apart. test_gmsh_job holds the matching to that.
