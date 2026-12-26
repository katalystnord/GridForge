SetFactory("OpenCASCADE");
W=0.1; Box(1)={0,0,0,1,W,W}; Box(2)={1,0,0,0.5,W,W}; BooleanFragments{ Volume{1}; Delete; }{ Volume{2}; Delete; }
Physical Volume("water")={1}; Physical Volume("solid")={2};
e=1e-4;
a()=Surface In BoundingBox{1-e,-e,-e,1+e,W+e,W+e}; Physical Surface("wet")=a();
b()=Surface In BoundingBox{1.5-e,-e,-e,1.5+e,W+e,W+e}; Physical Surface("driven")=b();
c()=Surface In BoundingBox{1-e,-e,-e,1.5+e,e,W+e}; c()+=Surface In BoundingBox{1-e,W-e,-e,1.5+e,W+e,W+e}; Physical Surface("sidey")=c();
d()=Surface In BoundingBox{1-e,-e,-e,1.5+e,W+e,e}; d()+=Surface In BoundingBox{1-e,-e,W-e,1.5+e,W+e,W+e}; Physical Surface("sidez")=d();
p()=Point In BoundingBox{-e,-e,-e,e,e,e}; Physical Point("corner")=p();
Printf("%g %g %g %g %g",#a(),#b(),#c(),#d(),#p());
Mesh.MeshSizeMax = h; Mesh.MeshSizeMin = h; Mesh.ElementOrder = 2; Mesh.MshFileVersion = 2.2;
