# A stud tightened through a sleeve, for test_bolts

A stud of 5 mm radius in a sleeve of 8 to 15 mm, both 60 mm long and joined at each end to
a plate a hundred times stiffer. Tightened to 10000 N, then the plates pulled apart with
8000 N. By hand, with A the stud's section (78.54 mm2) and B the sleeve's (505.8 mm2):

- drawn in by F L / E (1/A + 1/B) = 0.0420 mm;
- the pull shared by stiffness, so the stud then carries 10000 + 8000 A / (A + B) = 11075 N.

`sleeve.step` is made from `sleeve.geo` by Gmsh.
