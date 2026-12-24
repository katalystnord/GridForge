// A ball of 10 mm inside a hollow sphere of 20 mm inside, whole: a cavity cannot be cut
// at a plane of symmetry. gmsh -0 ball.geo -o ball.step writes ball.step.
SetFactory("OpenCASCADE");
Sphere(1) = {0, 0, 0, 10};
Sphere(2) = {0, 0, 0, 26};
Sphere(3) = {0, 0, 0, 20};
BooleanDifference(4) = { Volume{2}; Delete; }{ Volume{3}; Delete; };
