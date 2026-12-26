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
when struck fast. For such a metal the dents are then told too large and the forces too small,
and the results say so.

### Metals struck fast: Johnson and Cook's law

In place of a curve a material may have Johnson-Cook's five values, typed in its Properties
in an impact study: it yields at (A + B strain^n) (1 + C ln(rate / reference rate)). ccx has
the law (`*PLASTIC, HARDENING=JOHNSON COOK` and `*RATE DEPENDENT`). A cube of A 250, B 500 MPa,
n 0.5, C 0.02, pulled to 4.7 % at a steady rate (ccx 2.23, 2026-12-25):

| strains per second | by the law | solved |
|---|---|---|
| 1 000 | 407.7 MPa | 407.4 MPa |
| 10 000 | 424.1 MPa | 423.7 MPa |
| 100 000 | 440.5 MPa | 440.1 MPa |

(The two fast ones with a ten-thousandth of steel's density, so that waves in the cube
do not hide the law.)

The same constants go into
[Abaqus](https://ceae-server.colorado.edu/v2016/books/usb/pt05ch23s02abm23.html) and
[Radioss](https://help.altair.com/hwsolvers/rad/topics/solvers/rad/mat_law2_plas_johns_starter_r.htm).
Slower than the reference rate they differ: Radioss leaves the rate out, ccx goes on
with 1 + C (rate / reference rate - 1), so it yields lower by up to the share C (read in
its `umat_johnson_cook.f`). Give the reference rate the constants were measured with.

The two bars again, with their straight hardening given by the law and C 0, are a test
(`ccx_dents_two_bars_by_johnson_cook_as_by_hand`). The law also has a softening by heat; what a metal warms
by yielding is not followed, so that part is left out, and very large dents are told too small.
A slow step refuses the law: it takes the measured curve.

In the deck such a material is named with a number first (`JC1_Steel`): ccx tells them apart by
their first 9 letters alone, and would give "Structural steel B" the values of "Structural steel A"
without a word (its [issue 364](https://github.com/Dhondtguido/CalculiX/issues/364)).

### Where it tears

2026-12-26. A material that yields may also tear, by Johnson and Cook's second law, its values typed in
its Properties. In an impact an element that has used up what the law lets it stretch is
taken out; the window no longer draws it, the notes say how much of the part is gone, and
the table when. In a slow step nothing is taken out (ccx cannot go on once a piece hangs
loose), but the results tell how near to tearing each place comes, and say so where it would.

How others do it (looked at 2026-12-25): Radioss takes the element out once the law is used up;
Abaqus counts that as where tearing begins, and may spend some energy before the element
goes. They differ in the sign of D3: the 1985 paper and
[Radioss](https://help.altair.com/hwsolvers/rad/topics/solvers/rad/fail_johnson_starter_r.htm) print it
below 0 for most metals, ccx and
[Abaqus](https://ceae-server.colorado.edu/v2016/books/usb/pt05ch24s02abm42.html) take it the other way round. GridForge takes the paper's, and turns it in the deck.

Two bars drawn out slowly by a hundredth, D1 0.05, D2 0.4, D3 -1.5
(`ccx_tells_how_near_a_pulled_bar_is_to_tearing_as_by_hand`): pulled one way, a third for the
triaxiality, it tears at a plastic strain of 0.05 + 0.4 exp(-0.5) = 0.2926 by hand; from the share
told used up, 0.2926.

A hard steel shot 1.5 mm across at 900 m/s through 2 mm of a steel that tears early
(`examples/shot-plate`, ccx 2.24 with the repairs, 2026-12-26): it goes on at 475 m/s, 122 of the
plate's 347 elements gone. That is no measured case, only a check that it goes through and that the energy
never grows.

An element that is crushed without tearing makes ccx's steps in time ever smaller: a tougher plate
under the same shot was not halfway in ten minutes. Slower blows, and a coarser mesh where it is crushed, help.

**What tears depends on the mesh.** An element goes whole, and a finer mesh stretches further where it
tears, so it tears sooner. Constants are fitted for a size of element; solve on a finer mesh before
trusting the size of a hole or the speed left. The results say so.

It needs the CalculiX that GridForge ships: the released 2.23 gives the law to another part, and
the released 2.24 may stop in the middle ([what was wrong](upstream/ccx-torn-contact.md)). GridForge
refuses to run it on one without the repairs.

Every face of a part that tears is in the contact, inner ones too. With its outer faces alone, a
block that crushed a short column tore the first layer and then went on through the rest
unhindered.

### Parts joined to each other

A tied contact joins two parts in an impact too, a head on its handle. ccx takes no tied
contact pair in explicit steps ("only linear pressure-overclosure is allowed"), so the deck
writes `*TIE`: each node of the dependent face joined to the face it lies on, or within a tenth
of an element's side. It needs no stiffness or stick slope. Nodes ccx could not join are counted
in the notes. Checked by the two bars glued end to end, one at 1000 mm/s: by hand the speed
goes over to the other bar in 2 L / c, 38.7 us, and back in as long again
(`ccx_passes_a_blow_through_glued_bars_as_by_hand`). Give every part of a joined body its velocity.

### Landing on something that gives

An elastic support works in an impact, and one that only pushes is a floor: the part lands on
it, is pushed back, and leaves. No contact pair is needed then. The face is on its floor as the step starts.
A bar at 1000 mm/s on a floor of 194 MPa per mm (ccx 2.23, 2026-12-25) is back at 999.9 mm/s, after the half
period by hand; on floors up to ten thousand times stiffer ccx's own steps in time stayed steady. A test holds one of 800 MPa per
mm to the hand calculation (`ccx_lands_a_bar_on_a_springy_floor_as_by_hand`).

## What it does not do yet

- How a metal warms, and softens, as it yields; so D5 of the tearing law is not taken.
- Two parts that both tear hitting each other; loads, ties and elastic supports on a part that tears.
- Mortar contact and bolts in an impact.
- The force in an elastic support during an impact.
- The force through tied faces: ccx tells none.
- Tied faces that go round a sharp edge: ccx may join nodes that lie past the edge (its
  [issue 360](https://github.com/Dhondtguido/CalculiX/issues/360)). Give one flat or smoothly
  curved face to a pair.
- Long events: a part that falls is to be started just before it lands, at the speed it has
  then.
- The force is told at the times kept only; what is between them is not seen.
