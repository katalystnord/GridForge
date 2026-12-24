// A shaft with a shoulder of 0.1 mm, as a bearing's seat: radius 10.5 mm
// for 33 mm, then 10.6 for 35. pi (10.5^2 33 + 10.6^2 35) = 23784.53 mm3.
SetFactory("OpenCASCADE");
Cylinder(1) = {0, 0, 0, 33, 0, 0, 10.5};
Cylinder(2) = {33, 0, 0, 35, 0, 0, 10.6};
BooleanUnion{ Volume{1}; Delete; }{ Volume{2}; Delete; }
