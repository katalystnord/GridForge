// A tube bored off its middle: radius 20 outside, 15 inside, the bore 4 off
// the middle, 30 long. Its wall is 1 thick on one side and 9 on the other.
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 0, 0, 30, 20};
Cylinder(2) = {4, 0, -1, 0, 0, 32, 15};
BooleanDifference(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
