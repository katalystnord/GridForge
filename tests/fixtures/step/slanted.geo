// A block with one end slanted: y from 0 to 20, z from 0 to 30, x from 0
// to the plane x = 10 + y / 2. 30 x (10 x 20 + 20^2 / 4) = 9000 mm3. Its
// slanted end meets the faces y = 0 and y = 20 at other than a right
// angle, so what slides along it must stay in its plane.
SetFactory("OpenCASCADE");
Point(1) = {0, 0, 0};
Point(2) = {10, 0, 0};
Point(3) = {20, 20, 0};
Point(4) = {0, 20, 0};
Line(1) = {1, 2};
Line(2) = {2, 3};
Line(3) = {3, 4};
Line(4) = {4, 1};
Curve Loop(1) = {1, 2, 3, 4};
Plane Surface(1) = {1};
Extrude {0, 0, 30} { Surface{1}; }
