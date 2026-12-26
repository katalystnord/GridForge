# Your first study

A steel plate with a hole, held at one end and pulled at the other: how
high is the stress at the hole? Six short steps, and an answer that can be
checked by hand.

You need GridForge with CalculiX ([README, Install](../README.md#install))
and the part, [plate.step](../examples/first-study/plate.step): 100 mm
long, 20 mm wide and 5 mm thick, with a 5 mm hole through its middle. Any
CAD program makes such a file; from FreeCAD, File, Export, as STEP.

The line at the bottom left of the window always says the one next step. If you
lose your place, read it.

## 1. Open the part

File, New Study from Geometry. Choose `plate.step`, then an empty folder
for the study. GridForge keeps everything about this study in that folder.

The part is meshed at once: cut into small pieces the solver can work with.

![The plate, meshed, and the line at the bottom asking for a material](first-study/meshed.png)

Turn the view by dragging with the left button; zoom with the wheel. The
arrow buttons in the toolbar look along each axis, and the first of them,
Reset Camera, brings the whole part back into view.

## 2. Say what it is made of

Study, Add Material. Type `Steel-Generic` in the search field, choose the
card under Steel, and press OK. The plate has one solid, so the steel goes
on all of it.

## 3. Hold one end

Press the toolbar's **+X** button to look at the plate's left end, and
click it. It turns orange. In Properties, at the lower left, press
**Fixed**, then **Apply** (scroll down in Properties if it is out of sight).

![The left end picked, and Fixed chosen in Properties](first-study/held.png)

## 4. Pull the other

Press **-X** to look at the right end, and click it. In Properties press
**Force**, then **Normal** for the direction: straight out of the face.
Type `5000` for the size, in newtons (about the weight of half a tonne),
and press **Apply**.

## 5. Solve it

Press Run (F5). CalculiX solves it in a few seconds; its lines appear in
the Job tab. The picture then shows the von Mises stress, which is what is
compared with the strength of a metal like steel.

![The stress in the plate, highest at the hole's sides](first-study/solved.png)

The stress is even along the plate, about 50 MPa, and rises sharply at two
sides of the hole. The top of the color scale is the highest: about
155 MPa.

## 6. Ask whether to believe it

A mesh too coarse where the stress changes quickly gives too low an
answer. So let GridForge mesh finer where the solve was least sure: Run,
Refine by Error, and keep the 5 % it offers. It meshes and solves twice
more, in about half a minute, and stops when the highest stress no longer
moves:

| Mesh | Highest stress |
|---|---|
| the first | 154.6 MPa |
| refined once | 160.8 MPa |
| refined twice | 162.0 MPa |

![The refined result, 162.0 MPa at the hole](first-study/refined.png)

**By hand.** Beside the hole, 15 mm of the plate's 20 mm width is left, 5 mm
thick: 5000 N / 75 mm² = 66.7 MPa on average. A hole concentrates the
stress; for one a quarter of the plate's width, Heywood's formula gives
2 + (1 - 5/20)³ = 2.42 times the average, which is **161.5 MPa**.
([Where the formula comes from](../examples/plate-hole-refine/README.md).)

The first mesh was 4 % short of that, the last is within 0.3 %. Your own
numbers may differ a little in the last digit.

## Where next

- **See it in ParaView:** Results, Open in ParaView.
- **Try other loads or sizes in one go:** Run, Parameter Study
  ([parameter-studies.md](parameter-studies.md)).
- **Look at a finished study:** each folder in [examples](../examples/)
  has a README with what it shows and how it was checked.

This guide is walked, step by step, by GridForge's own tests
(`the_first_study_goes_as_its_guide_says`).
