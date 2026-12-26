SetFactory("OpenCASCADE");
Sphere(1) = {0,0,0, 0.02, 0, Pi/2, Pi/2};
Sphere(2) = {0,0,0, 0.01, 0, Pi/2, Pi/2};
BooleanDifference(3) = { Volume{1}; Delete; }{ Volume{2}; Delete; };
in() = {}; out() = {};
s() = Boundary{ Volume{3}; };
For i In {0:#s()-1}
  c() = CenterOfMass Surface{Abs(s(i))};
  If (c(0) > 0.0055 && c(1) > 0.0055 && c(2) > 0.0055) out() += Abs(s(i));
  ElseIf (c(0) > 0.001 && c(1) > 0.001 && c(2) > 0.001) in() += Abs(s(i));
  EndIf
EndFor
Printf("in %g out %g", #in(), #out());
Physical Volume("gap", 1) = {3};
Physical Surface("inner", 2) = in();
Physical Surface("outer", 3) = out();
Mesh.MeshSizeMax = h; Mesh.MeshSizeMin = h/2; Mesh.ElementOrder = 2; Mesh.MshFileVersion = 2.2;
