# beam-knocked: a cantilever knocked at its tip

`examples/shocked-beam`'s part, 200 x 10 x 16 mm, steel, fixed at x = 0, its tip pushed
by a force that rises to 10 N in 2 ms and is gone at 4 ms, followed for 10 ms; damping 0.02
of critical, on a coarse mesh (largest element 20 mm, quadratic, one through the wall),
6 modes, a time kept each millisecond (study spec 4.13). For how the window reads and
draws it; the answers by hand are held on the finer mesh, by `test_response_over_time
--beam`.

10 N standing still move the tip 0.095 mm; the slowest swing takes 4.8 ms.

Written whole by GridForge (`gf-study run`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-25.
