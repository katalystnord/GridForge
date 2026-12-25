// Two pins, one upright and one along (1, 1, 1), and a plate with a hole.
// gmsh -0 pins.geo
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0,   0, 0, 40,  4};
Cylinder(2) = {30, 0, 0,  20, 20, 20,  3};
Box(3) = {-30, -10, 0,  20, 20, 5};
Cylinder(4) = {-20, 0, -1,  0, 0, 8,  5};
BooleanDifference(5) = { Volume{3}; Delete; }{ Volume{4}; Delete; };
Save "pins.step";
