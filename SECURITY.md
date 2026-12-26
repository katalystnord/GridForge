# Security

## Telling us

If you find a fault that could harm the people who use GridForge, please
do not describe it in public first. Tell us privately on GitHub: the
repository's Security tab,
[Report a vulnerability](https://github.com/katalystnord/GridForge/security/advisories/new).
Say what you did, what happened, and the version (`gf-study --version`).
If that does not work, open
[an issue](https://github.com/katalystnord/GridForge/issues) that says only
that you have found one, and we will arrange where to send the rest.

The latest release is the one that is mended.

## What GridForge does with somebody else's study

A study is data, and opening one runs nothing of its own. Two things in it
are programs, and GridForge asks before it runs either:

- a **toolkit** in the study's `toolkits` folder;
- a **Gmsh script** that draws the part in a parameter study or for a
  trained model.

Allow one only if you trust who made it: it can do anything you can do on
your computer. It is allowed by what it holds, so a changed one is asked
about again.

A plastic curve or a material given as a file is read from where the study
says, which can be outside its folder. CalculiX, Gmsh and OpenFOAM read
the files GridForge writes for them; look at a study's own
deck lines (`raw` in a step) before you solve it, as they go into
CalculiX's deck unchanged and can have it read another file.
