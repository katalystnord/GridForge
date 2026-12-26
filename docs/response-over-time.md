# A part knocked, shaken or let go: its response over time

2026-12-25, on the branch for after 1.0. The step is `response over time` (study spec
4.13), the example `examples/shocked-beam`.

## How others do it (looked at 2026-12-25)

- **Abaqus**, [transient modal dynamics](https://ceae-server.colorado.edu/v2016/books/usb/pt03ch06s03at12.html):
  the modes first, then each followed through time; exact when the loads run straight
  from one step to the next, so the steps are to fit the loads' tables. From rest unless
  told otherwise, no damping unless given; the base moved by an acceleration.
- **Ansys**, [guidelines for the step size](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/wb_sim/ds_guidelines_int_time.html):
  twenty steps to a swing where every step is integrated anew. By modes or in full.
- **COMSOL**, [a circuit board's shock](https://doc.comsol.com/6.4/doc/com.comsol.help.models.sme.motherboard_shock_response/motherboard_shock_response.html):
  half a sine of acceleration, and the reminder that the largest movement may come well
  after the shock is over.
- **CalculiX** has both: `*DYNAMIC`, every step solved anew, and `*MODAL DYNAMIC`.

By modes was taken. On a coarse mesh of the beam below (1720 nodes, a sudden 10 N at its
end, 20 ms in 209 steps) ccx's `*DYNAMIC` took some 30 s and `*MODAL DYNAMIC` 0.3 s, their
largest movements within 0.4 % of each other.

## What GridForge does

- Add Step offers **Response over time**. It is the study's one step: how long, the
  longest time step, which times to keep, the damping (0 is allowed: it swings on) and how
  many modes (20). It starts at 0.1 s and 2 % of critical, and says so.
- Its loads are a force, a pressure or gravity, each all there at once and for good, or
  by a table of shares over time, which may repeat.
- **Shake what it stands on**, in the step's Properties, adds the acceleration of the
  base; the movement is then told against the base. (The same button, Add gravity, is
  now there for a static, a buckling and a thermal stress step: gravity could only be
  given in the file before.)
- The time step is made shorter where need be, so that a whole number of them fits
  between the times kept: ccx runs past the end otherwise.
- The first time shown is the one the part has moved furthest at.

### What ccx does with loads that meet

Two loads with tables of their own on faces that share an edge, or on the same face:
ccx 2.23 stops ("it is not allowed to define two concentrated loads/fluxes with different
amplitudes in one step"). Two gravities along the same direction it takes, and is wrong
without a word: both by the last one's table. GridForge writes their sum there instead,
by a table of its own (`SUM1`, ...). Held in a test to the one load they add up to.

### What it says of its results

- When the times kept are fewer than ten to the part's slowest swing: the largest may
  fall between them.
- When the part has moved furthest at the very end: it may go further after.

### What holds the part

With `reaction` among the output, as Add Step sets it, how much each support holds at each time, as for [a frequency
response](frequency-response.md#what-holds-the-part) and with the same warning: the modes leave a part
of the push out. To find how much, GridForge weighs the balance of forces over the whole time by a curve that begins
and ends smoothly at 0; the mass's part then needs only how far it is out, not its acceleration, which ccx
does not give.

## Held to the answer by hand

A steel beam 200 x 10 x 16 mm, fixed at one end, its base given half a sine of 15 g over
11 ms, followed for 30 ms, damping 0.02 (`ccx_follows_a_shocked_beam_as_by_hand`), against
Euler-Bernoulli's first four modes, each followed in steps of a millionth of a second:

| | by hand | solved |
|---|---|---|
| the end's largest movement | 0.1495 mm | 0.1486 mm |
| the largest stress at the root | 15.20 MPa | 15.40 MPa |
| the most the root holds | 38.5 N | 36.9 N, and told: 1.6 N left out |
| furthest apart at any time kept, movement | | 0.0013 mm |
| furthest apart at any time kept, stress | | 0.22 MPa |

The same 15 g held still would move the end 0.132 mm.

## Left out for now

- A start that is not at rest: a speed at impact, a load let go. (Loads that stand before and
  during it are its preload: see [a part already loaded](frequency-response.md#a-part-already-loaded).)
- Parts that come together or part while they swing: contact and bolts stay as the loads before it
  leave them ([bolted, or in contact](frequency-response.md#bolted-or-in-contact)). What hits is an
  [impact](impact.md). Plastic materials and large movements want one too.
- A part held nowhere, supports that move: refused, not checked yet.
