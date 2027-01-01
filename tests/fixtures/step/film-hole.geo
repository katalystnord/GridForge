// The same film with a round hole of radius 2 in its middle.
// 0.05 (400 - 4 pi) = 19.371681 mm3.
SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0, 20, 20, 0.05};
Cylinder(2) = {10, 10, -1, 0, 0, 2, 2};
BooleanDifference(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
