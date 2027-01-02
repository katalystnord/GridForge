# GridForge's repairs to CalculiX

GridForge ships CalculiX 2.24 with these small repairs, put in by `tools/ccx-make.sh`
before it is built. `ccx -v` answers "This is Version 2.24, with GridForge's repairs", so every
run says which ccx solved it. The patches are under CalculiX's own licence, GPL-2.0-only, and each changed place
says who changed it and when. The released source and these files go out together.

| patch | what was wrong | what it does |
|---|---|---|
| `contact-modes.patch` | parts in contact, or bolted, shaken by their modes gave wrong answers without a word: the frequency step wrote its matrices with the contact springs in them, and the shaking step read the mode shapes from the wrong place | `arpack.c` writes the matrices without the springs' entries, as the steps that read them expect ([the finding](../../docs/upstream/ccx-contact-modes.md)) |
| `wave-speed.patch` | an impact with a Johnson-Cook metal ran for minutes at the start of every step once the metal had yielded: the search for the fastest direction followed the rounding between directions that are all alike | `anisomaxwavspd.f` counts a direction as faster only by more than a billionth |
| `torn-contact.patch` | an impact in which elements tear away could stop in the middle, or go on from overwritten numbers: the last face of a contact, its element gone, kept its old number of contact points. And inner faces, which a contact needs so that it goes on behind what tore, were searched though nothing can touch them | `slavintpoints.f` gives a face whose element is gone no points; `precontact.c` none to a face between two elements that are both there ([the finding](../../docs/upstream/ccx-torn-contact.md)) |
| `struck-metal.patch` | an impact with a Johnson-Cook metal whose yield follows the rate could stop at the start of a step with "plasticity algorithm did not converge" | `umat_johnson_cook.f` lets its search go back to the last increment known to be too small, not below ([the finding](../../docs/upstream/ccx-struck-metal.md)) |
| `spooles/hash-overflow.patch` | a part of several hundred thousand nodes could crash ccx at the very end of the solve, after minutes of work: SPOOLES 2.2, which solves its equations, multiplied two whole numbers past what an `int` holds once the matrix fell into more than 46,341 pieces | `I2Ohash/src/util.c` multiplies them as `long long`, in three places. Parts of 410,000 and 549,242 nodes that crashed are solved; where nothing overflowed the number is the same. Known before us: [the CalculiX forum](https://calculix.discourse.group/t/correction-to-spooles-2-2-for-large-input-decks/1047); CalculiX's [own page](http://www.dhondt.de/) offers a correction, and Debian and FreeBSD carry it. Ours stays beside it: theirs multiplies as `long int`, which on Windows is no wider than an `int`. SPOOLES is in the public domain |
| `says-so.patch` | | `ccx -v`, and the first line of every run, say that this ccx carries repairs |

A ccx without them runs too (`GF_CCX`); GridForge then refuses what it would get wrong.
When CalculiX has a repair of its own, ours goes.
