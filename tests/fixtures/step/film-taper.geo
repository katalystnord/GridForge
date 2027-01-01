// A sheet 20 x 8, 0.05 thick at x = 0 and 0.1 at x = 20: no film, to be said.
SetFactory("OpenCASCADE");
Point(1) = {0, 0, 0}; Point(2) = {20, 0, 0}; Point(3) = {20, 0, 0.1}; Point(4) = {0, 0, 0.05};
Line(1) = {1, 2}; Line(2) = {2, 3}; Line(3) = {3, 4}; Line(4) = {4, 1};
Curve Loop(1) = {1, 2, 3, 4};
Plane Surface(1) = {1};
Extrude {0, 8, 0} { Surface{1}; }
