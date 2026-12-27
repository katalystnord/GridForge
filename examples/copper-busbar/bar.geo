// A quarter ring of copper, 10 to 30 mm from its axis and 5 mm thick: a
// busbar's bend. gmsh -0 bar.geo -o bar.step -format step
SetFactory("OpenCASCADE");
Point(1) = {0, 0, 0};
Point(2) = {-10, 0, 0};
Point(3) = {-30, 0, 0};
Point(4) = {0, -30, 0};
Point(5) = {0, -10, 0};
Line(1) = {2, 3};
Circle(2) = {3, 1, 4};
Line(3) = {4, 5};
Circle(4) = {5, 1, 2};
Curve Loop(1) = {1, 2, 3, 4};
Plane Surface(1) = {1};
Extrude {0, 0, 5} { Surface{1}; }
