// A quarter of a plate 20 wide (x), 100 long (y), 5 thick (z) with a 5 mm
// hole through its centre: x 0..10, y 0..50, z 0..2.5, the hole's quarter
// at the origin.
SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0, 10, 50, 2.5};
Cylinder(2) = {0, 0, -1, 0, 0, 4.5, 2.5};
BooleanDifference{ Volume{1}; Delete; }{ Volume{2}; Delete; }
