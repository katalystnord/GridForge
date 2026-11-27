// box.step with a hole: a 4 mm round hole through it along z, at x 5,
// y 10. Faces 1 (x = 0), 2 (x = 10), 3 (y = 0) and 4 (y = 20) of the box
// are the same faces here, though OpenCASCADE numbers them 1, 6, 2 and 4;
// its top and bottom (z = 0, 30) are pierced: 200 - 4 pi mm2 each now.
SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0, 10, 20, 30};
Cylinder(2) = {5, 10, -1, 0, 0, 32, 2};
BooleanDifference{ Volume{1}; Delete; }{ Volume{2}; Delete; }
