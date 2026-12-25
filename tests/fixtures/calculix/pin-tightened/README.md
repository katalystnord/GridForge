# pin-tightened: one pin tightened to a force

`tests/fixtures/studies/two-pins`, its upright pin alone tightened to 12000 N, on a coarser
mesh (largest element 5 mm, quadratic). For how the window offers a bolt, runs it and tells
its force; the answers by hand are held by `test_bolts --solved`.

By hand: 12000 / (pi 4^2) = 238.7 MPa along it, drawn in by 0.0455 mm.

Written whole by GridForge (`gf-study run`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-25.
