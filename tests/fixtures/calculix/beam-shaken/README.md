# beam-shaken: a cantilever shaken at its tip

`examples/shaken-beam`'s part, 200 x 10 x 16 mm, steel, fixed at x = 0, 10 N across
its tip coming and going at 20 to 1500 Hz, damping 0.02 of critical, on a coarse mesh
(largest element 20 mm, quadratic, one through the wall), 6 modes, 3 points from
one to the next (study spec 4.12). For how the window reads and draws it; the
answers by hand are held on the finer mesh, by `test_frequency_response --beam`.

By hand the first bending is at 208.9 Hz and the tip swings 2.31 mm there.

Written whole by GridForge (`gf-study run`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-25.
