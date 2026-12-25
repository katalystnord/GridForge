// A quarter of a disk, 200 mm across and 4 mm thick, with a hole of 40 mm.
// gmsh -0 disk.geo
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0,  0, 0, 4,  100, Pi/2};
Cylinder(2) = {0, 0, -1,  0, 0, 6,  20};
BooleanDifference(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
Save "disk.step";
