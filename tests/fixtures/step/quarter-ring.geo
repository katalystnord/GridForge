// A quarter of a thick ring about z: radii 10 and 20 mm, 4 mm high, its cut
// faces on x = 0 and y = 0. 300 pi mm3.
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 0, 0, 4, 20, Pi/2};
Cylinder(2) = {0, 0, 0, 0, 0, 4, 10, Pi/2};
BooleanDifference(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
