# column-dimming: a glowing column that cools by radiation alone

`column.step`, 10 x 10 x 200 mm, of a made-up material that conducts so well
(1e6 W/(m K)) that it is of one temperature throughout; 1000 K at first, its top
(Face6) radiating, emissivity 0.8, to 1 K, which is nothing beside it. One heat
step over 4000 s, by steps of 20 s (study spec 4.11).

## By hand

rho c V dT/dt = -0.8 sigma A T^4, so 1/T^3 = 1/1000^3 + 3 x 0.8 sigma A t / (rho c V).

| after | by hand | ccx 2.23 |
|---|---|---|
| 1000 s | 944.08 K | 944.19 |
| 2000 s | 898.88 | 899.05 |
| 3000 s | 861.26 | 861.46 |
| 4000 s | 829.24 | 829.46 |

What is left over is the time step's: five times as long, five times as much.

Written whole by GridForge (`gf-study deck dimming.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24. Temperatures in kelvin.
