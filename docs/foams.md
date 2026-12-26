# Foams

2026-12-26, on the branch for after 1.0. The model is Ogden's foam (`hyperfoam`, study spec 4.3), as
ccx and Abaqus have it: it springs back whole, however far it was pressed. A foam that crushes for good, as
rigid polymer or metal foams do, is another model, and ccx has none.

## Its terms from a compression test

Study, Add Material, Model **Hyperfoam**, **Fit to a test...**: a file with a row to each
point, the strain (a part of 1, not percent) and the stress, of a block pressed between plates with
its sides free, both of the engineering kind: over the block's first height and first area. Compression is
above 0 in both columns, or below 0 in both. The terms are filled in, with how well they follow the
curve; the curve is copied into the study.

Without a window: `gf-study fit-foam pressed.csv` prints the terms, and `--study STUDY --name Foam` adds
them to a study as the button does. `--poisson` and `--terms` as below.

## How others do it (looked at 2026-12-26)

Abaqus fits its hyperfoam to test data
([example](https://ceae-server.colorado.edu/v2016/books/bmk/ch03s01ach171.html),
[theory](https://ceae-server.colorado.edu/v2016/books/stm/ch04s06ath124.html)): the
least squares of the error relative to each stress, so that the soft start weighs as much as the
stiff end. It takes one effective Poisson's ratio, 0 where a pressed foam does not widen, and warns where the
terms found would soften. Its example shows, too, what one test cannot tell: fitted to compression
alone, the terms follow compression to 80 %, and shear is not satisfactory.

## What GridForge does

- The same least squares. Poisson's ratio is the first term's nu if it is typed before
  fitting, else 0.
- **As few terms as do**: another only where it takes a fifth off the error, up to three, none
  where the error is under 1 % already.
- **No mu below 0.** The strain energy then only grows, in every direction, so the foam never
  softens in a way the test did not show. A curve that itself gives way, with a peak and a drop, is followed
  only roughly; the error says so, and hyperfoam is the wrong model for it.
- The same curve gives the same terms: the search has no chance in it.

Checked (`a_foam_is_fitted_to_its_compression_test`): the stress of a block at 30 % is the one ccx
solved and the hand answer gave (fixture box-foam); the curve of a foam of two known terms gives back
both within a ten-thousandth; with 5 % of scatter, 5 % is told.

## Past the test

Terms follow the curve they were fitted to, and beyond it they are a guess. So after a solve, GridForge works out
how far each element is pressed and pulled at its most (its principal stretches, from the movement),
and where that is further than the test went by more than a hundredth, a note in the
Job log and the results says how far, when, and in how many elements. The widening that pressing gives by the foam's own Poisson's
ratio is no pull. A foam pressed only, and pulled somewhere in the part, is told of too.

Abaqus' [advice](https://docs.software.vt.edu/abaqusv2024/English/SIMACAEGSARefMap/simagsa-c-matdefinehyper.htm)
is the same from the other end: test over the strains the part will see. Terms typed by hand
name no test, and nothing is told.

## What it does not do yet

- Shear, pull across, or pressure from all sides as further tests in one fit.
- A measured widening: one Poisson's ratio for the whole curve is typed.
