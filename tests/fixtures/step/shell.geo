// A thin spherical shell: radius 10 outside, 9.6 inside, 0.4 thick:
// 4/3 pi (1000 - 884.736) = 482.81 mm3. Meshed at 5 with no elements
// added through the wall, the two spheres' triangles cross each other
// and Netgen's volume meshing fails (2026-12-09).
SetFactory("OpenCASCADE");
Sphere(1) = {0, 0, 0, 10};
Sphere(2) = {0, 0, 0, 9.6};
BooleanDifference{ Volume{1}; Delete; }{ Volume{2}; Delete; }
