// A formed surface 8 wide, in no solid: 10 flat, a quarter turn of radius
// 1.05, 10 flat. As the middle of a film 0.1 thick it is film-bend's:
// 8 (20 + 1.05 pi/2) = 173.19469 mm2.
SetFactory("OpenCASCADE");
Point(1) = {0, 0, 0}; Point(2) = {10, 0, 0}; Point(3) = {10, 0, 1.05};
Point(4) = {11.05, 0, 1.05}; Point(5) = {11.05, 0, 11.05};
Line(1) = {1, 2}; Circle(2) = {2, 3, 4}; Line(3) = {4, 5};
Extrude {0, 8, 0} { Curve{1, 2, 3}; }
