SetFactory("OpenCASCADE");
Geometry.OCCTargetUnit = "MM";
Box(1) = {0, 0, 0, 1000, 560, 10};
Box(2) = {200, 260, -5, 40, 40, 20};
BooleanDifference(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
