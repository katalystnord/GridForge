# Pictures, graphs and animations out of GridForge

A proposal (2026-12-26), after David asked for it: what others do, what a try-out on our
own results showed, and in what order to build. Steps 1 to 4 are built; the rest is not.

## Where GridForge stood

It showed a result well enough to work with, but gave nothing to show anyone else: it
could not save a picture, play its moments, or save a film. Two things were weaker than they looked:

- The colors were spread over each moment's own smallest and largest value. Stepping through a
  shock, red meant another stress at every step.
- "Rescale to data range" therefore did nothing: the range was always that already.

## What others do

- **One range over a whole animation.** [Ansys](https://ansyshelp.ansys.com/public/Views/Secured/corp/v261/en/wb_sim/ds_anim_options.html)
  does it by default, with a range per frame as the option.
  [Abaqus](https://abaqus-docs.mit.edu/2017/English/SIMACAECAERefMap/simacae-t-conminmaxframe.htm)
  offers first and last frame, the current one, each, or all of them. In ParaView it is
  [asked for by a button](https://gitlab.kitware.com/paraview/paraview/issues/14523).
- **Limits one sets, and what lies beyond them shown.** Abaqus
  [adds intervals at the legend's ends](https://abaqus-docs.mit.edu/2017/English/SIMACAECAERefMap/simacae-c-conconceptlimits.htm)
  for values outside the limits.
- **A picture's size is not the window's.** [ParaView](https://docs.paraview.org/en/latest/UsersGuide/savingResults.html)
  asks for resolution, a transparent background and another palette;
  [COMSOL](https://doc.comsol.com/6.4/doc/com.comsol.help.comsol/comsol_ref_results.37.223.html)
  has presets for the web, print and presentations. Ansys's exports are
  [captures of the screen](https://www.padtinc.com/2021/01/06/ansys-mechanical-outputting-results-3-video/),
  a weakness not to copy.
- **Films as numbered pictures or a movie.** ParaView writes either; Ansys writes AVI, MP4, WMV
  and GIF; [SimSolid](https://altair.com/blog/articles/How-to-export-Altair-SimSolid-animations) MP4.

## What the try-out showed

A bearing bracket solved by CalculiX, drawn by a small VTK program, not by GridForge:

1. **The range matters most.** One sharp corner reaches 263 MPa, while 99.9 % of the points are
   under 140. Over the full range the part is blue with one red dot. From 0 to 100 MPa, with
   what is above marked and said ("over 100, up to 263"), the load's path can be read.
2. **Color bands read more plainly than a smooth scale** when values are to be told from a picture.
3. **Soft shadows and smooth shading help a little.** They need multisampling off in VTK (the
   depth copy fails otherwise): draw at twice the size and scale down.
4. **Viridis and inferno hide the part's shape** where values are low, which is most of a part.
   Cool to warm stays the default; the others are a choice.
5. **White paper needs a white background**, dark text and the title in the picture.

6. **A flat flow is another matter**: the cylinder's swirls in viridis, unlit, make the best
   film of the four tried. No shape is there to hide.
7. **The legend needs its own room.** A long part ran under it until the view was moved aside.
   Pictures and films now move a part clear of it, unless it is cut by the view's edge.
8. **Films are small**: 75 pictures of the shocked beam make 160 KB of MP4, 460 KB of GIF. How
   smooth they are is set by how many moments the solve kept: 8 for the shot plate is too few.

## Proposal, in order

1. **The color range.** (Built.) Over all moments (the default when there are several), this moment, or
   set by hand. Values beyond it in their own color, with the true extreme written at the legend.
   Bands as a choice. The rescale button then does what it says.
2. **Save Picture.** (Built.) Any size, background as shown, white or transparent; legend and caption
   scaled with it. The study, run, solver and its version, the range and the deformation go
   into the PNG's text, so a picture can be traced (tenet 10).
3. **Play** (built), beside the step buttons, at one range and one deformation scale.
4. **Save Animation.** (Built.) Numbered pictures always. MP4 and GIF by running ffmpeg where it is
   installed, never linked. Three kinds: a solve's moments; one shape swung to and fro in a loop
   that closes, which says in the picture that it is no solve over time; and a turn around the part.
5. **Graphs** (built): over time, over frequency, measured against predicted, a parameter study's
   and a plastic curve, from a right-click on the graph or Results, Save Graph: SVG, PDF or PNG.
   [ParaView](https://docs.paraview.org/en/latest/UsersGuide/savingResults.html) saves its charts so.
   Always on white paper of one size, 640 by 400 (about 17 by 11 cm), however low or dark the panel
   is; the time the view shows and the case chosen are marked on the screen only. ParaView's SVG
   [lost the curve on a logarithmic axis](https://gitlab.kitware.com/paraview/paraview/-/issues/21779):
   test_graph holds ours.
6. **`gf-study picture STUDY`** (built): in Save Picture, "Keep with the study, to be drawn again"
   keeps how a picture was made: the view, field, time point, colors, shape's scale, slice and size.
   The one command then draws every picture kept, each from its step's latest run, into the study's
   `pictures/` (or `-o DIR`). [ParaView](https://docs.paraview.org/en/latest/UsersGuide/savingResults.html)
   keeps a view as a state file and draws it in batch.
   - They are kept in `pictures.json`, beside `study.json` and not in it, so that keeping one puts no
     run out of date. The same name again takes the old one's place.
   - The last moment stays the last, however many the next solve gives; any other is by its number.
   - A picture whose field or moment is gone is said and the others drawn; the command then ends with
     an error. A step out of date is said too: its pictures show its last run.
   - GridForge itself draws them (`GridForge --pictures`), with no window, and dot for dot as the
     window does: the walkthrough compares the two. With no display it needs `xvfb`.
   - What it does not keep: the pictures' pixels. Those in `pictures/` are written over.

The first is a mending as much as a feature, and everything after it depends on it.

## Color maps

Asked for by David, 2026-12-30: each physical property in colors of its own, so that a temperature is
told from a stress at a glance. [COMSOL](https://doc.comsol.com/6.3/doc/com.comsol.help.comsol/comsol_ref_results.37.016.html)
gives heat a thermal camera's scale and
[structural mechanics](https://doc.comsol.com/6.0/doc/com.comsol.help.comsol/comsol_ref_results.33.015.html) another;
ParaView [keeps a map for each result's name](https://discourse.paraview.org/t/different-colormaps-for-different-components/1562).

| Property | Starts in | Above, below its range |
|---|---|---|
| Stress, strain, displacement, force, potential, and any field not known | blue to red | yellow, green |
| Temperature, heat flux, heat made | dark red to pale yellow | light blue, dark blue |
| Speed | viridis | red, pink |
| Current density, electric field | pale to violet | yellow, green |
| Magnetic flux density | pale to teal | yellow, red |
| Pressure, sound pressure, heat into the part | blue to red, neutral at zero | yellow, green |

- The button beside Color by shows the map as a strip; its menu has them all, the usual one named.
  The choice is the property's, kept for it in every study. Choosing the usual one again keeps nothing.
- Neutral at zero: the legend's ends stay the data's own, and both sides are spread alike, so that a
  color as strong is a value as large. Only where the range holds zero and the map has a middle.
- No map starts near black (point 4 above): viridis begins a fifth of the way up.
- A kept picture says its map. One kept before there was a choice is drawn blue to red, as it was.
