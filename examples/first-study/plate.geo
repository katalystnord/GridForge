// A plate 100 long (x), 20 wide (y) and 5 thick (z) with a 5 mm hole
// through its middle: the part of docs/first-study.md.
SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0, 100, 20, 5};
Cylinder(2) = {50, 10, -1, 0, 0, 7, 2.5};
BooleanDifference{ Volume{1}; Delete; }{ Volume{2}; Delete; }
