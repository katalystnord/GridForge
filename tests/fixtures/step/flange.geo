// A pipe 40 long, 8 outside radius, on a flange of radius 20, 5 thick, with
// four bolt holes; its bore of radius 5 to z = 25, then 3. Made into
// flange.step by: gmsh flange.geo -0 -o flange.step
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 0, 0, 40, 8};
Cylinder(2) = {0, 0, 0, 0, 0, 5, 20};
BooleanUnion(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
Cylinder(4) = {0, 0, 0, 0, 0, 25, 5};
Cylinder(5) = {0, 0, 0, 0, 0, 40, 3};
Cylinder(6) = {14, 0, 0, 0, 0, 5, 1.5};
Cylinder(7) = {-14, 0, 0, 0, 0, 5, 1.5};
Cylinder(8) = {0, 14, 0, 0, 0, 5, 1.5};
Cylinder(9) = {0, -14, 0, 0, 0, 5, 1.5};
BooleanDifference{ Volume{3}; Delete; }{ Volume{4:9}; Delete; }
