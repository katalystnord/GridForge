# ball-source: heat made inside a ball

`ball.step`, radius 10 mm, conductivity 50 W/(m K); its surface (Face1)
held at 393.15 K (120 degrees C), 2000 mW made evenly in it, given as a
power (`"heat source": {"power": 2000}`, study spec 4.11).

## By hand

All of it leaves through the surface: 2000 mW out. The middle is
Q r^2 / (6 k) hotter, with Q = 2000 mW over the volume: 0.159 K.

ccx's RFL summed over the surface's nodes is 1558 mW, not 2000: it leaves
out what is made at those nodes themselves. GridForge adds that back
(`calculix/HeatFlow`) and says 2000.000.

Written whole by GridForge (`gf-study deck source.json ../../step/ball.step
--size 3 --order 2`), solved by ccx 2.23 (GridForge's own build) on
2026-12-23. Temperatures in kelvin.
