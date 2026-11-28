# box-metres: box-force's study in m-N-s

box-force's set-up (`force.json`) with `"units": "m-N-s"` and Young's
modulus in pascals (2.1e11): the same 10 x 20 x 30 mm box, pulled by
126000 N on its 0.02 x 0.03 m face. GridForge wrote the whole job:

    gf-study deck tests/fixtures/calculix/box-metres/force.json \
        tests/fixtures/step/box.step --size 0.005 --order 2

The part is read in millimetres and meshed in millimetres at 5 mm (box-
setup's very mesh: 229 C3D10, 508 nodes), then brought to metres
(core/StudyLengths), as the mesh's provenance line in `mesh.inp` says.
ccx 2.23 (build-ccx) solved it on 2026-11-28 with no warning.

Hand answer, box-force's in SI: 126000 N / 6e-4 m2 = 2.1e8 Pa in x
(209998000 at the nodes, extrapolated, as box-force's 209.998 MPa);
strain 0.001, so ux = 0.001 x metres, 1e-5 m at the pulled end; the
reaction on Back -126000 N.

Before 2026-11-28 the mesh stayed in millimetres under the deck's
"lengths m": the same deck then solved to 209.998 Pa, 10^6 too small
(the face read as 600 m2).
