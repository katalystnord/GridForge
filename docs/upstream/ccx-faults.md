# CalculiX's known faults, held against what GridForge writes

Reviewed 2027-01-02: the 176 open issues and the proposals of
[CalculiX's repository](https://github.com/Dhondtguido/CalculiX), its
[forum](https://calculix.discourse.group), and what Debian, FreeBSD, MSYS2 and conda-forge
carry, each against the cards `DeckWriter.cpp` writes. Nothing of this has been sent to
CalculiX; that waits for wider trials.

## What reached GridForge

| fault | what GridForge does |
|---|---|
| Buckling under less than the load: the first factor missed (issue 74) | `buckling.patch`; with a ccx that has no repairs, said with the results |
| A buckling step leaves contact out: factors of about 1 whatever the load | refused when the deck is written |
| A pulled part gets a huge factor below zero, another at every load | told as no answer |
| Friction lost from increment to increment in a deck's first step ([forum](https://calculix.discourse.group/t/200)) | an empty step ahead, 1e-9 of the first one's length, in the deck only |
| Two Johnson-Cook metals with names that begin alike (364) | `johnson-cook-names.patch` |
| Damping by modes in two steps (308) | `damping-table.patch`; seen under valgrind, one write past the table without it and none with it |
| SPOOLES in threads, wrong now and then ([Debian 1155316](https://bugs.debian.org/cgi-bin/bugreport.cgi?bug=1155316)) | ours has one thread; any other ccx is started with `CCX_NPROC_EQUATION_SOLVER=1`, unless it is set already |

Refused already: buckling after heat or with plastic metal (296, 285), a hyperfoam's
modes (263), an impact with stiffness by direction. Sound as written here: springs beside a
moved face (313), a tied face that overhangs (360).

## The buckling repair, tried

Loads from 1/1000 to 1000 times what the part carries, eight of them, ccx 2.24:

| part | by formula | repaired, at every load | as released, at 30 times the load |
|---|---|---|---|
| column 10 x 10 x 200 mm | 10,794.9 N (Euler) | 10,812.9 | 257,840 |
| the same beside one 8 % stronger | 10,794.9 | 10,812.9, then 11,703.9 | 257,840 |
| the same, 6000 N on it before | 4,794.9 | 4,811.2 | 89,709.5 |
| plate 100 x 100 x 2 mm, held round its edges | 60,736 | 59,566 | 1,730,490 |
| strip on edge, tipping over | 84.3 | 86.5 | 2,302 |
| thin tube, radius 50, wall 1 mm | 798,579 | 767,549 to 767,567 | not run |

A column not held, or with 15,000 N on it before: refused, with why. As released, it was
given factors near 1 times whatever the load was. That refusal rests on rounding where a part
moves freely, and one case in thirty, of parts in contact, slipped through.

Of the tube's factors above the first, which lie within 1 % of each other, some are skipped
at loads far from its own.

## The empty step, tried

Two blocks touching, 0.001 mm apart or 0.001 mm into each other, pressed by a force or moved,
in one increment and in ten, with large displacements and without: the pressing force is
the same with it as without, and the friction right where it was not. In 50 increments, by hand
12 N: 3.84 without, 11.99 with it.
