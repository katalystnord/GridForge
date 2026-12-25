// A hollow rod, 5 to 10 mm in radius, in a sleeve of 10 to 15 mm, 10 mm long, touching all
// round. gmsh -0 rod.geo -o rod.step writes rod.step.
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 0, 0, 10, 10};
Cylinder(2) = {0, 0, 0, 0, 0, 10, 5};
BooleanDifference(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
Cylinder(4) = {0, 0, 0, 0, 0, 10, 15};
Cylinder(5) = {0, 0, 0, 0, 0, 10, 10};
BooleanDifference(6) = { Volume{4}; Delete; }{ Volume{5}; Delete; };
