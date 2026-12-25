// A square blade, 10 mm by 10 mm, out from x = 50 to x = 250.
// gmsh -0 blade.geo
SetFactory("OpenCASCADE");
Box(1) = {50, -5, -5,  200, 10, 10};
Save "blade.step";
