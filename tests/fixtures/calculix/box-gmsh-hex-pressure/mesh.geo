// Written by GridForge: Gmsh's mesh of the geometry, its groups named as
// GridForge numbers the geometry (src/gmsh/GmshJob.h).
SetFactory("OpenCASCADE");
Merge "../geometry/part.brep";
Physical Volume("Solid1") = {1};
Physical Surface("Face1") = {1};
Physical Surface("Face2") = {2};
Physical Surface("Face3") = {3};
Physical Surface("Face4") = {4};
Physical Surface("Face5") = {5};
Physical Surface("Face6") = {6};
Physical Curve("Edge1") = {1};
Physical Curve("Edge2") = {2};
Physical Curve("Edge3") = {3};
Physical Curve("Edge4") = {4};
Physical Curve("Edge5") = {5};
Physical Curve("Edge6") = {6};
Physical Curve("Edge7") = {7};
Physical Curve("Edge8") = {8};
Physical Curve("Edge9") = {9};
Physical Curve("Edge10") = {10};
Physical Curve("Edge11") = {11};
Physical Curve("Edge12") = {12};
l() = Curve{:};
For i In {0:#l()-1}
  length = Mass Curve{l(i)};
  Transfinite Curve{l(i)} = Ceil(length / 5 - 1e-9) + 1;
EndFor
Transfinite Surface{:};
Recombine Surface{:};
Transfinite Volume{:};
Mesh.MeshSizeMax = 5;
Mesh.MeshSizeMin = 0;
Mesh.MeshSizeFactor = 1;
Mesh.MeshSizeFromPoints = 0;
Mesh.MeshSizeFromCurvature = 0;
Mesh.MeshSizeExtendFromBoundary = 1;
Mesh.Algorithm = 6;
Mesh.Algorithm3D = 1;
Mesh.Optimize = 1;
Mesh.OptimizeNetgen = 0;
Mesh.ElementOrder = 2;
Mesh.SecondOrderIncomplete = 1;
Mesh.SecondOrderLinear = 0;
Mesh.HighOrderOptimize = 0;
Mesh.RandomSeed = 1;
General.NumThreads = 1;
Mesh.SaveAll = 0;
