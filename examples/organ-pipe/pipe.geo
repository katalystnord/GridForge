// The air in an organ pipe, 1 m long and 80 mm across, its axis along x.
// gmsh -0 pipe.geo -o pipe.step -format step
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 1000, 0, 0, 40};
