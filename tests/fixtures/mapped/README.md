# Two small files of values for the block box.step (10 x 20 x 30 mm)

Written 2026-12-29 by a few lines of Python, not by GridForge.

- `gradient.vti`: a density at the points, 0.3 g/cm3 at z = 0 rising evenly to 0.6 at z = 30; lengths in mm.
  A material whose Young's modulus goes straight from 8000 MPa at 0.3 to 20000 at 0.6, with no Poisson's ratio, pulled along z
  by 10 MPa: it grows by the integral of 10 / E, 10 x 30 / 12000 x ln(20000 / 8000) = 0.0229073 mm.
- `slant.vti`: a direction, `first`, in cells of 5 mm, everywhere 30 degrees from x toward y, but pointing forward in one cell and
  back in the next, and of many lengths; `other` square to it but for 0.3 of the first mixed in; lengths in m. The block is
  then ../calculix/box-by-direction-turned's, whose strains are known by hand. (Its two names were changed by hand on 2026-12-29.)
