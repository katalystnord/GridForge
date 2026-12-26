SetFactory("OpenCASCADE");
a=0.005; R=0.015; L=0.01;
Cylinder(1) = {0,0,0, 0,0,L, R, Pi/2};
Cylinder(2) = {0,0,0, 0,0,L, a, Pi/2};
v() = BooleanFragments{ Volume{1}; Delete; }{ Volume{2}; Delete; };
e=1e-5;
w() = Volume In BoundingBox{-e,-e,-e, a+e,a+e,L+e};
all() = Volume{:}; g() = all(); g() -= w();
Physical Volume("wire") = w(); Physical Volume("gap") = g();
z0() = Surface In BoundingBox{-e,-e,-e, R+e,R+e,e}; z1() = Surface In BoundingBox{-e,-e,L-e, R+e,R+e,L+e};
s() = Surface{:}; o() = {};
For i In {0:#s()-1}
  c() = CenterOfMass Surface{s(i)};
  r = Sqrt(c(0)^2+c(1)^2);
  If (r > 0.0125 && Fabs(c(2)-L/2) < e) o() += s(i);
  EndIf
EndFor
Physical Surface("ends") = {z0(), z1()}; Physical Surface("tube") = o();
Printf("wire %g gap %g ends %g tube %g", #w(), #g(), #z0()+#z1(), #o());
Mesh.MeshSizeMax = h; Mesh.MeshSizeMin = h/2; Mesh.ElementOrder = 2; Mesh.MshFileVersion = 2.2;
