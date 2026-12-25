SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0,  100, 10, 10};
Box(2) = {100.01, 0, 0,  100, 10, 10};
Save "bars.step";
