// The water of a straight round pipe: radius 5 mm (a 10 mm bore), 600 mm
// long along z from the origin: 60 diameters, for a turbulent flow to settle.
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 0, 0, 600, 5};
