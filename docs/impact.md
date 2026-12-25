# Parts that hit each other

2026-12-25, on the branch for after 1.0. The step is `impact` (study spec 4.15), the
example `examples/colliding-bars`.

## How others do it (looked at 2026-12-25)

- **Abaqus** holds its impacts to a bar flown into a rigid wall
  ([its benchmark](https://ceae-server.colorado.edu/v2016/books/bmk/ch01s03ach34.html)):
  the answer is exact, so the same was taken here. Its
  [general dynamic step](https://docs.software.vt.edu/abaqusv2025/English/SIMACAEANLRefMap/simaanl-c-dynamic.htm)
  is implicit, and damps a little by itself where there is contact.
- **CalculiX** has both, `*DYNAMIC` and `*DYNAMIC, EXPLICIT`.

## Which of CalculiX's two

A steel bar at 1 m/s against a held block, ccx 2.23. The implicit steps stopped at the first
touch in every one of some twenty tries: steps given or its own, contacts a hundred times
apart in stiffness, more and less damping, both kinds of contact. With steps of its own
it halves them without end by its rules for impacts; with given ones it says it diverges,
though the forces balance. The explicit ones go through, in a second.

They are many and small, set by the smallest element and the contact's stiffness (0.08
millionths of a second in a steel beam of elements some 4 mm across), so the step is for short events: the time to
solve grows with how long it is followed.

## What GridForge does

- Add Step offers **Impact**: which part moves and how fast, how long to follow it, which
  times to keep. The faces that meet are a contact pair.
- **The contact's stiffness is worked out** where none is given: Young's modulus of the
  softer side over the side of an element there. On a beam meshed by GridForge a tenth of
  that gave 2 % less force; ten times as much overshot it by a fifth and took twice the time.
  The 50 times Young's modulus proposed for other steps is taken off a contact when the
  step becomes an impact.
- **One ccx step to each time kept.** ccx passes over `*TIME POINTS` in explicit steps and
  wrote every one, 1 GB for two small beams. The motion goes on over the steps as in one:
  the same to 0.15 mm/s of 1000.
- It tells the force in each contact, how fast each part goes on, the largest movement and
  stress, over time; the results open where the parts press hardest.
- **It weighs the energy.** Nothing but a load adds any, so motion and strain together are at
  most what the moving parts began with; more than 5 % over is said, and not to be trusted.
  ccx's own energy in strain is wrong in explicit steps (243 mJ left in two beams that 126 mJ
  went into), so GridForge works it out from the stress. What is missing at the end, where a
  part has dented, went into that and into friction, and is said so.
- It says when the parts never met, still press at the end, or touched at fewer than ten of
  the times kept.

## Held to the answer by hand

Two steel bars 10 x 10 x 100 mm, one at 1 m/s into the other
(`ccx_flies_one_bar_into_another_as_by_hand`). A wave runs along each from where they
meet, at c = sqrt(E / density) = 5172 m/s. The force is density x c x speed x area / 2, they
touch until the waves are back, and the second bar goes on with all of the speed:

| | by hand | solved |
|---|---|---|
| the force, in the mean | 2030 N | 1975 N |
| touching | 38.7 us | 38 to 42 us (times kept 2 us apart) |
| the first bar after | 0 | 10 mm/s |
| the second bar after | 1000 mm/s | 990 mm/s |
| the energy at the end | 39.25 mJ | 39.17 mJ |

The force swings about that mean, 2225 N at the most: the sides of a square bar take time to
follow its front, which the theory of thin bars leaves out.

The same bars, by hand and solved, once (2026-12-25):

| | by hand | solved |
|---|---|---|
| the second held at its far end: the first comes back at | 1000 mm/s | 985 mm/s |
| sliding across at 1000 mm/s, friction 0.02: the second is dragged to | 20 mm/s | 19.9 mm/s |
| the same, friction 0.05 | 50 mm/s | 49.4 mm/s |
| falling at 1e8 mm/s2 for 50 us | 5000 mm/s | 5000 mm/s |
| pushed by a force that grows to 100 N in that time | 31.8 mm/s | 31.7 mm/s |

### Where they dent for good

The same bars of a steel that yields at 250 MPa and hardens by a tenth of its stiffness, at
20 m/s (`ccx_dents_two_bars_as_by_hand`). Each takes half of it: up to 6.2 m/s it springs
back, and the rest runs on as a slower wave, at sqrt(tangent stiffness / density) = 1636 m/s:

| | by hand | solved |
|---|---|---|
| the force while the waves run out | 29930 N | 29920 N |

A bar of 200 mm into a held block at 10 and at 20 m/s, tried in ccx by itself the same day, came
within 1 % in the mean.

The curve is used as it was measured, slowly. Many metals, mild steel above all, yield later
when struck fast; ccx has the Johnson-Cook law for that (`*RATE DEPENDENT`), GridForge does not write
it yet. For such a metal the dents are then told too large and the forces too small, and
the results say so.

## What it does not do yet

- How metals harden when struck fast.
- Tied and mortar contact, bolts and elastic supports in an impact.
- Long events: a part that falls is to be started just before it lands, at the speed it has
  then.
- The force is told at the times kept only; what is between them is not seen.
