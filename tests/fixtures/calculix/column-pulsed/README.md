# column-pulsed: a power that comes and goes

`../column-warming`'s column and step, nothing held: heat made evenly in it by a
table, from 0 up to 5000 mW at 500 s and back to 0 at 1000 s (study spec 4.11).

## By hand

2.5e6 mJ in all over rho c V = 7.85e-9 x 4.6e8 x 20000 = 72220 mJ/K: 34.62 K
hotter from 1000 s on, everywhere alike; half of it at 500 s.

| after | by hand | ccx 2.23 |
|---|---|---|
| 500 s | 17.31 K | 17.97 |
| 1000 s and later | 34.62 K | 34.58 |

Its steps take the power at their end, so a rising one gives a little too much,
and a falling one takes it back.

Written whole by GridForge (`gf-study deck pulsed.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24. Temperatures in kelvin.
