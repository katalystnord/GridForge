# A quick look at strength (built 2026-12-28)

Run, Quick Look solves the study on elements twice as large and shows the
result, to find out soon whether the loads and supports do what was meant. The
same from a terminal: `gf-study look STUDY`.

- **It is a real solve**, by CalculiX, of the whole set-up: contact, bolts,
  plasticity and all.
- **The study is not touched.** The quick look is a study of its own, in
  `STUDY-look` beside it, and can be opened like any other.
- **It always says what it is**: in the view, in saved pictures, in the
  status bar and the Study tree, in `results.json` (`"quick look"`) and first
  in the results file's provenance, which ParaView shows too.
- **It is for strength and vibration**: static, thermal stress, natural
  frequencies, buckling, a part shaken, and response over time. Not impact, heat
  alone, flow, or openCFS's fields: how far off a coarse mesh is there has not
  been measured.

## What is made coarse

Every size of the mesh step (the largest element, the refined groups and the
regions) is doubled, and one element fewer is asked for through a thin wall.
The elements are always curved (order 2): straight ones this large were 55 to
57 % off (docs/survey/surrogates.md, section 9). A comparison, a later solve or
the passes of a refinement are left out.

## How others do it

SOLIDWORKS Simulation has a "draft quality" mesh of straight-edged elements,
[recommended for quick evaluation](https://help.solidworks.com/2024/english/SolidWorks/cworks/c_meshing_options.htm)
and not for curved parts or bending; one reseller measured its
[stress about 15 % low](https://www.cati.com/?p=126276). Ansys Discovery has
two modes, and teaches
[checking Explore's answers against Refine's](https://innovationspace.ansys.com/courses/courses/conjugate-heat-transfer/lessons/validation-in-refine-mode-lesson-5/).
Two things are taken from them: one press, and a clear line between the quick
answer and the one to rely on. The straight elements are not.

## Measured

The worked examples, each solved both ways on this computer, 2026-12-28,
four at a time with three threads each, the quick look about two to six times sooner:

| example | quick look | own solve | displacement | highest von Mises |
|---|---|---|---|---|
| dogbone-bend | 2.9 s | 10.1 s | -0.1 % | -0.6 % |
| bolted-joint | 3.9 s | 18.4 s | +0.3 % | -8.5 % |
| tube-heat | 1.0 s | 3.6 s | +0.0 % | -0.2 % |
| spinning-disk | 1.1 s | 7.2 s | -0.0 % | +0.6 % |
| shaken-beam | 4.7 s | 12.9 s | -0.1 % | +0.1 % |
| shocked-beam | 5.6 s | 14.9 s | -0.2 % | -0.4 % |
| spinning-blade | 1.9 s | 3.2 s | natural frequencies +0.1 to +0.2 % | |

plate-hole-two-solvers' CalculiX solve reads 1.0 % high at the hole. Two more,
only their meshes made coarse by hand: elastic-bed 6.2 % low at its peak,
plate-hole-refine 2.8 %. The 221 parts of the survey, coarse the
same way, were 0.4 % (known kinds) and
1.9 % (forks) off in high stress, and 0.3 % and 1.3 % in displacement, by the median
part. Buckling is offered and has not been measured.

**So: the shape and how much it moves can be believed; a peak in the stress may
read low, here by up to 9 %.** The study's own solve is the yardstick, not the
truth: Check Against the Mesh says how far that one can be trusted.

Three times as large was tried, and gained almost nothing in time. Not much
helped: the plastic dogbone was still solving after four minutes, coarse, as it
was at its own size.
