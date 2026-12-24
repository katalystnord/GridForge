// Two cylinders end to end along x, meant to be one shaft: 0.0001 mm of air
// between them, as a rounded coordinate leaves.
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 22.5, 0, 0, 9};
Cylinder(2) = {22.5001, 0, 0, 17.5, 0, 0, 12};
