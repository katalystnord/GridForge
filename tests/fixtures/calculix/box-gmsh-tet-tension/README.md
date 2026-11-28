# box-gmsh-*: the box meshed by the Gmsh toolkit, solved by ccx

The study set-ups of box-setup (tension), box-pressure and box-force,
solved on meshes the Gmsh toolkit (gf-gmsh, Gmsh 4.14.0) made of
`tests/fixtures/step/box.step`, the groups by GridForge's face numbers:

| folder | made by | mesh |
|---|---|---|
| box-gmsh-tet-tension | `gf-study solve box-setup/tension.json box.step --size 5 --order 2 --mesher gmsh -o JOB` | quadratic tetrahedra |
| box-gmsh-hex-pressure | the same, `box-pressure/pressure.json`, `--elements hexahedra` | 48 C3D20, 349 nodes |
| box-gmsh-hex-force | the same, `box-force/force.json`, `--elements hexahedra` | 48 C3D20, 349 nodes |

Each folder keeps what the run handed on and got back, 2026-11-28:

- `geometry.json`: GridForge's measures of the box (gf_mesh's numbering);
  `job.json`: the mesh stage's parameters;
- `measure.log`: what Gmsh measured of the same shape; `mesh.geo`: the
  script GridForge gave Gmsh; `mesh.msh`: Gmsh's mesh;
- `mesh.inp` and `<job>.inp`: the mesh part and the deck GridForge wrote,
  through the solve's job folder; `<job>.json`: the set-up (a copy of the
  box fixture's);
- `<job>.frd`, `.dat`, `.sta`, `.cvg`, `ccx.log`: ccx 2.23 (built from its
  released source, `tools/build-ccx.sh`) solving the deck here.

## The hand answers

As box-gfmesh's (its README): uniaxial tension of 210 MPa in steel (E =
210000 MPa, nu = 0.3), the box held on its symmetry planes Back (x = 0),
Side (y = 0) and Bottom (z = 0), so at every node

| quantity | by hand |
|---|---|
| ux, uy, uz | 0.001 x, -0.0003 y, -0.0003 z |
| stress | sxx = 210 MPa, every other component 0 |
| reaction | 126000 N: on Pulled for the tension (a displacement), on Back for the pressure and the force |

The field is linear, so a mesh of any element holds it exactly: a wrong
answer is a wrong deck. On the hexahedra, the pressure checks ccx's face
numbers (a face named wrongly takes the pressure on the face opposite:
ux 0.0154 mm off, tried), and the force checks an 8-node face's shares:
on Pulled, 4 x 6 faces of 25 mm2, each carrying 25 / 600 of 126000 N,
-1/12 of that at each corner (-437.5 N at a corner of the face's rim) and
1/3 at each middle.

The test (test_gmsh_to_ccx) also holds GridForge to these files: Gmsh's
measures found where GridForge numbers the box, the script and the decks
as GridForge writes them today from `measure.log` and `mesh.msh`.
