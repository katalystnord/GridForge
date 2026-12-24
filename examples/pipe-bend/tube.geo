// A tube bent through half a turn: a 10 mm bore, its wall 2 mm thick, its
// middle on a circle of radius 80 mm. The part itself, not its water.
SetFactory("OpenCASCADE");
Disk(1) = {80, 0, 0, 7, 7};
Disk(2) = {80, 0, 0, 5, 5};
BooleanDifference(3) = { Surface{1}; Delete; }{ Surface{2}; Delete; };
out[] = Extrude { {0, 1, 0}, {0, 0, 0}, Pi } { Surface{3}; };
