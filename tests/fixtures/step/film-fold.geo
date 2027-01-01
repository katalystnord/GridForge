// A film 0.1 thick folded sharp, square corners and no radius: not one
// thickness all over, to be refused and said.
SetFactory("OpenCASCADE");
Point(1) = {0, 0, 0}; Point(2) = {10, 0, 0}; Point(3) = {10, 0, 10};
Point(4) = {9.9, 0, 10}; Point(5) = {9.9, 0, 0.1}; Point(6) = {0, 0, 0.1};
Line(1) = {1, 2}; Line(2) = {2, 3}; Line(3) = {3, 4}; Line(4) = {4, 5}; Line(5) = {5, 6}; Line(6) = {6, 1};
Curve Loop(1) = {1, 2, 3, 4, 5, 6};
Plane Surface(1) = {1};
Extrude {0, 8, 0} { Surface{1}; }
