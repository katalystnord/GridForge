// A block with a rib across it that stands 0.0001 mm proud: a flaw such as a
// rounded coordinate leaves. The rib's two side faces are 70 x 0.0001 mm.
SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0, 70, 28, 20};
Box(2) = {0, 12, 0, 70, 3.4, 20.0001};
BooleanUnion{ Volume{1}; Delete; }{ Volume{2}; Delete; }
