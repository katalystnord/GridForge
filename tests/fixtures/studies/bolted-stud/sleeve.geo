// A stud through a sleeve, both joined to a stiff plate at each end.
// gmsh -0 sleeve.geo
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 10,  0, 0, 60,  5};
Cylinder(2) = {0, 0, 10,  0, 0, 60,  15};
Cylinder(3) = {0, 0, 10,  0, 0, 60,  8};
BooleanDifference(4) = { Volume{2}; Delete; }{ Volume{3}; Delete; };
Cylinder(5) = {0, 0, 0,   0, 0, 10,  15};
Cylinder(6) = {0, 0, 70,  0, 0, 10,  15};
Save "sleeve.step";
