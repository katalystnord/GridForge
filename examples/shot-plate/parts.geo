SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0,  4, 4, 2};
Cylinder(2) = {2, 2, 2.01,  0, 0, 3,  0.75};
Save "parts.step";
