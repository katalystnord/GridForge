// A beam 200 mm long, 10 mm thick (y) and 16 mm wide (z), its one end at x = 0.
// gmsh -0 beam.geo -o beam.step writes beam.step.
SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0, 200, 10, 16};
