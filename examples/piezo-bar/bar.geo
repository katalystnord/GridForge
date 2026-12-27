// A bar of ceramic, 20 x 1 x 1 mm: made into bar.step by
//   gmsh -0 -o bar.step bar.geo
SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0, 20, 1, 1};
