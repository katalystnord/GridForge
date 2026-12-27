# Sound, by openCFS: what a space rings at

David's go on 2026-12-27: current first, then sound, starting with the resonances
of a closed space. This is the first piece of sound: the frequencies the air in a
room, a duct, a tank or a pipe rings at, and where it is loud at each. The format
is study spec 4.18.

## How others do it

- [COMSOL](https://doc.comsol.com/6.3/doc/com.comsol.help.comsol/comsol_ref_acoustics.27.07.html)
  and [Ansys](https://innovationspace.ansys.com/knowledge/?p=162084) take every
  wall as rigid unless told otherwise.
- COMSOL asks for [five second-order elements to a wavelength, or
  more](https://www.comsol.com/support/knowledgebase/1118).

So here: rigid walls, some faces open if picked, and a warning when the mesh is
coarser than that for the highest resonance found, a tenth of a wavelength for
first-order elements.

## How it is solved

openCFS looks for the resonances nearest a frequency far below the lowest a box of
the part's size has. A closed space also has one at 0 Hz, its pressure rising
everywhere at once: one more is asked for in each closed space, and left out.

Each frequency is found a second time from its shape alone, the energy in the
air's motion held against that in its pressure (Rayleigh's quotient); more than
1 % apart is warned of.

An opening has no sound pressure. A real one carries the air just outside along,
and rings a little lower, as a pipe longer by about
[0.61 of its radius](https://link.aps.org/doi/10.1103/PhysRev.73.383), or
[0.82 where it ends in a wall](https://bura.brunel.ac.uk/bitstream/2438/7146/2/Fulltext.pdf).
To count that in, make the part that much longer.

## What it is held to

| case | by hand | GridForge |
|---|---|---|
| a box's shapes, 20 x 10 x 10 mm (the numbers from the exact pressure, no solve) | 8575 Hz | +0.1 %, on 5 mm elements |
| a pipe 1 m long, closed at one end (examples/organ-pipe): the six lowest | 85.75 Hz and its odd multiples | within 0.0006 % |
| the same, closed at both | 171.5 Hz and its multiples | within 0.0006 % |

Tried with openCFS alone before any of this was written: a box of air, its nine
lowest within 0.04 %, and a cube, whose resonances come in threes, all three found.

## Not yet

- Walls that take up sound, and openings that send it out.
- A loudness over a range of frequencies, from something that vibrates.
- Sound with structure: a panel that moves with the air.
