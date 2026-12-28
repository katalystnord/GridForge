# field: what a camera measured

`surview-tension.vtu` was written by SurView's own engine and writer
(2026-12-28, its working tree over `abdda1f`), called without its window, from
its synthetic pair `examples/synthetic/tension_00.tif` and `tension_03.tif`
(ours, generated): a stretch of 2 % along x and 0.66 % less along y. Points 15
px apart, a strain fit over 45 px (so points lie exactly on the radius, which
counts none of them), two landmarks, a typed force of 1000 N.

What it holds the reader and the strain fit to (test_field_compare): the
strains in it are SurView's, and GridForge's fit of the same movements gives
them again, 3078 values, to 2e-6 (1.6e-7 found).

The format: SurView's `docs/specs/field-export-v1.md`, sections 2 to 5.
