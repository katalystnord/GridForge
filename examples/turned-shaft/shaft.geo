// A round shaft, 20 mm across and 100 mm long. gmsh -0 shaft.geo
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0,  100, 0, 0,  10};
Save "shaft.step";
