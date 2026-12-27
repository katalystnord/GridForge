// A round wire in a tube of iron, air between them and around, a slice 10 mm
// long, in mm: radii 5, 10, 15 and 20.
SetFactory("OpenCASCADE");
Cylinder(1) = {0,0,0, 0,0,10, 5};
Cylinder(2) = {0,0,0, 0,0,10, 10};
Cylinder(3) = {0,0,0, 0,0,10, 15};
Cylinder(4) = {0,0,0, 0,0,10, 20};
BooleanFragments{ Volume{4}; Delete; }{ Volume{1,2,3}; Delete; }
