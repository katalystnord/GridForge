# Two small scans of the block box.step (10 x 20 x 30 mm)

Written 2026-12-29 by a few lines of Python, not by GridForge.

- `gradient.vti`: a density at the points, 0.3 g/cm3 at z = 0 rising evenly to 0.6 at z = 30; lengths in mm.
  A material of E = 10000 MPa at 0.4 g/cm3, stiff by the square of the density, with no Poisson's ratio, pulled
  along z by 10 MPa: it grows by 10 / 10000 times the integral of (0.4 / density)^2, 0.16 (1 / 0.3 - 1 / 0.6) / 0.01
  = 26.6667 mm, so by 0.0266667 mm. The same all through at 0.4, it would by 0.03.
- `slant.vti`: the grain in cells of 5 mm, everywhere 30 degrees from x toward y, but pointing forward in one cell and back
  in the next, and of many lengths; `rings` square to it but for 0.3 of the grain mixed in; lengths in m. The block is
  then ../calculix/box-slant-grain's, whose strains are known by hand.
