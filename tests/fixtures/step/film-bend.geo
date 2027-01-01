// A formed film 0.1 thick and 8 wide: 10 flat, a quarter turn of radius 1
// inside, 10 flat. 8 (2 + pi/4 (1.1^2 - 1)) = 17.319469 mm3.
SetFactory("OpenCASCADE");
Point(1) = {0, 0, 0}; Point(2) = {10, 0, 0}; Point(3) = {10, 0, 1.1};
Point(4) = {11.1, 0, 1.1}; Point(5) = {11.1, 0, 11.1}; Point(6) = {11, 0, 11.1};
Point(7) = {11, 0, 1.1}; Point(8) = {10, 0, 0.1}; Point(9) = {0, 0, 0.1};
Line(1) = {1, 2}; Circle(2) = {2, 3, 4}; Line(3) = {4, 5}; Line(4) = {5, 6};
Line(5) = {6, 7}; Circle(6) = {7, 3, 8}; Line(7) = {8, 9}; Line(8) = {9, 1};
Curve Loop(1) = {1, 2, 3, 4, 5, 6, 7, 8};
Plane Surface(1) = {1};
Extrude {0, 8, 0} { Surface{1}; }
