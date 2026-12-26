// The gap between two spheres about one middle, 10 and 20 mm in radius: an
// eighth of it, cut at three planes of symmetry. Made into gap.step by
//   gmsh gap.geo -0 -o gap.step
SetFactory("OpenCASCADE");
Sphere(1) = {0, 0, 0, 20, 0, Pi/2, Pi/2};
Sphere(2) = {0, 0, 0, 10, 0, Pi/2, Pi/2};
BooleanDifference{ Volume{1}; Delete; }{ Volume{2}; Delete; }
