// A quarter of a thick-walled tube, 20 mm inside radius, 40 mm outside,
// 10 mm of its length. Made into tube.step by: gmsh tube.geo -0 -o tube.step
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 0, 0, 10, 40, Pi/2};
Cylinder(2) = {0, 0, 0, 0, 0, 10, 20, Pi/2};
BooleanDifference{ Volume{1}; Delete; }{ Volume{2}; Delete; }
