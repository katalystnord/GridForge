// A straight round pipe's water, for laminar pipe flow: radius 5 mm (a
// 10 mm bore), 200 mm long along z from the origin. 5000 pi mm3.
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 0, 0, 200, 5};
