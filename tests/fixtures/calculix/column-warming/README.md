# column-warming: a column whose base is suddenly hot

`column.step`, 10 x 10 mm square, 200 mm tall, steel (conductivity 50 W/(m K),
density 7.85e-9 t/mm3, specific heat 4.6e8 mJ/(t K), which is 460 J/(kg K)), at
293.15 K throughout; its base (Face5) held at 393.15 K from the first moment,
the rest insulated; one heat step over 2000 s, in steps of at most 20 s, kept
every 500 s (study spec 4.11). The mesh of `../column-frequency`.

## By hand

At x from the base, after t, with b = (2n + 1) pi / 2 / L and a = k / (rho c) =
13.85 mm2/s: the rise is 100 (1 - sum of 4 / ((2n + 1) pi) sin(b x) exp(-b^2 a t)).

| | ccx 2.23 against it |
|---|---|
| every node at every time kept | within 0.42 K |
| the average rise | within 0.25 K |
| the heat in at the base after 2000 s | 919 mW against 905.9 |

The rest is the steps in time: halved, the error halves (docs/heat.md).

Written whole by GridForge (`gf-study deck warming.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24. Temperatures in kelvin.
