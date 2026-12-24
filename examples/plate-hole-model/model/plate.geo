// A quarter of a plate 20 wide (x), 100 long (y), with a round hole of
// radius r through its centre, half its thickness t: x 0..10, y 0..50,
// z 0..t/2, the hole's quarter at the origin.
SetFactory("OpenCASCADE");
DefineConstant[ r = 2.5, t = 5 ];
Box(1) = {0, 0, 0, 10, 50, t/2};
Cylinder(2) = {0, 0, -1, 0, 0, t/2 + 2, r};
BooleanDifference{ Volume{1}; Delete; }{ Volume{2}; Delete; }
