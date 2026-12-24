# column-heat-table: a conductivity that falls with temperature

`column.step`, 200 mm tall, its base (Face5) held at 1000 K and its top (Face6)
at 300 K; conductivity 60 W/(m K) at 300 K, falling evenly to 25 at 1000 K. One
steady heat step (study specs 4.3 and 4.11).

## By hand

k dT/dz is the same all along, so with r = T - 300 and z from the base:
60 r - 0.025 r^2 = 29750 (1 - z / 200). Half way up it is 580.8 K, not 650. ccx
2.23's is within 0.12 K of it everywhere.

Written whole by GridForge (`gf-study deck heat.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24.
