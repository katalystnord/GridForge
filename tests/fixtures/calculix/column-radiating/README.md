# column-radiating: all the heat made in it, radiated from its top

`column.step`, 10 x 10 x 200 mm, 50 W/(m K), 1 mW/mm3 made throughout; its top
(Face6) radiates, emissivity 0.8, to 293.15 K; all else insulated. One steady
heat step (study spec 4.11).

## By hand

200 mW/mm2 leave the top: 0.8 sigma (T^4 - 293.15^4) = 200, sigma 5.670374419e-11
mW/(mm2 K4), so the top is at 1449.65 K, and at z the column is hotter by
(200^2 - z^2) / (2 x 50): 400 K at its base. ccx 2.23's is within 0.0061 K.

From 293.15 K ccx gives up and leaves 5883 K; the deck starts its search at 1450.

Written whole by GridForge (`gf-study deck radiating.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24. Temperatures in kelvin.
