SetFactory("OpenCASCADE");
Box(1) = {0,0,0, 1, 0.7, 0.45};
Physical Volume("air", 1) = {1};
Mesh.MeshSizeMax = h; Mesh.MeshSizeMin = h; Mesh.ElementOrder = 2; Mesh.MshFileVersion = 2.2;
