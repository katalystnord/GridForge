// A strip of ceramic on one of steel, each 1 mm thick, 2 mm wide and 20 mm long: made into strip.step by
//   gmsh -0 -o strip.step strip.geo
SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0, 20, 2, 1};
Box(2) = {0, 0, -1, 20, 2, 1};
BooleanFragments{ Volume{1}; Delete; }{ Volume{2}; Delete; }
