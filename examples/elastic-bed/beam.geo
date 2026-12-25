// Half of a square steel beam, 10 mm by 10 mm, 400 mm long, cut at its middle.
// gmsh -0 beam.geo
SetFactory("OpenCASCADE");
Box(1) = {0, -5, 0,  200, 10, 10};
Save "beam.step";
