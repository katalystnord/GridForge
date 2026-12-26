// A cylinder with a half ball on its end. Found by meshing 600 made parts: at 10 mm,
// quadratic, a folded element is mended only with the ones beside it.
SetFactory("OpenCASCADE");
Cylinder(1) = {0,0,0,0,0,29.706,9.671};
Sphere(2) = {0,0,29.706,9.671};
BooleanUnion{ Volume{1}; Delete; }{ Volume{2}; Delete; }
