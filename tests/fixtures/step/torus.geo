// A slender ring: a torus of radius 10 around the z axis, its tube 1.2
// in radius: 2 pi^2 R r^2 = 284.245 mm3. Netgen's quadratic mesh of it
// folded an element at every size tried (2026-12-09).
SetFactory("OpenCASCADE");
Torus(1) = {0, 0, 0, 10, 1.2};
