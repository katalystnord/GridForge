SetFactory("OpenCASCADE");
Geometry.OCCTargetUnit = "MM";
Box(1) = {0, 0, 0, 2200, 410, 10};
Cylinder(2) = {200, 200, -5, 0, 0, 20, 50};
BooleanDifference(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
