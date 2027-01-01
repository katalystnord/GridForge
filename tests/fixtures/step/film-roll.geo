// A film closed into a tube along z: radius 5 inside, 0.05 thick, 20 long.
// 20 pi (5.05^2 - 5^2) = 31.573006 mm3.
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 0, 0, 20, 5.05};
Cylinder(2) = {0, 0, 0, 0, 0, 20, 5};
BooleanDifference(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
