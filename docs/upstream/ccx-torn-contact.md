# CalculiX: memory overwritten when a contact face's element is taken out

A draft for CalculiX's issue list, 2026-12-26. Not filed: that is David's to decide.

**Version**: 2.24 as released (gfortran, SPOOLES). **Seen with**: `*DYNAMIC, EXPLICIT`, `*CONTACT PAIR,
TYPE=SURFACE TO SURFACE` and `*DAMAGE INITIATION, CRITERION=JOHNSON COOK`.

A block pressed fast onto a short column whose steel tears: as elements go, ccx stops with
"realloc(): invalid next size" or a segmentation fault. The same deck with a limit that is
never reached runs through.

**Why.** `slavintpoints.f` writes a face's first contact point into `islavsurf(2,l)` and, at its end,
the next face's into `islavsurf(2,l+1)`. For a face whose element is gone (`ipkon(nelems).lt.0`) it
prints a warning and returns before that last line. For a face in the middle the next one mends it; for
the last face of the last tie `islavsurf(2,l+1)` keeps the value of an earlier increment. In the
next increment `interpolatestatemain.c` takes the difference as that face's number of old points, and
`interpolateinface.f` reads and writes past `pslavsurfold` and `xstateini`. valgrind shows it at
`interpolateinface.f:92`.

**Repair**, one line before the `return` (`tools/ccx-patches/torn-contact.patch`):

```fortran
        islavsurf(2,l+1)=nintpoint
```

With it the same decks run through, and valgrind finds no invalid read or write.

**And a wish.** For the contact to go on behind the elements that tore, the slave surface must hold
the part's inner faces too. Each then costs a search in every increment, though a face between two
elements that are both there cannot be touched: in a plate of 347 elements that was most
of the time. `precontact.c` in the same patch gives such a face no points until its neighbor is gone.
