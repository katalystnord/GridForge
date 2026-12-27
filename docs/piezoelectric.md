# Piezoelectric ceramic, by openCFS

David's go on 2026-12-27, the last of four after current, sound and magnetic fields. How far
a part moves under a voltage, what it gives when pressed, and what it rings at, alone
or bonded to metal. The format is study spec 4.20.

## The ceramics

A poled ceramic takes ten numbers, not two. GridForge has them for PZT-4, PZT-5A, PZT-5H
and PZT-8, from Morgan's
[TP-226](https://www.ultrasonic-resonators.org/misc/references/articles/Berlincourt__'Properties_of_Morgan_Electro_Ceramic_Ceramics'_(Morgan_Technical_Publication_TP-226).pdf)
(Berlincourt, Krueger and Near), whose authors say they vary from batch to batch. Its second table,
stiffness and stress for a field, was held against the first: they agree within 7 %, most
within 1 %.

One value is not taken as printed: PZT-8's d31, -37e-12 m/V there. Its own k31, e31 and
clamped permittivity ask for -97e-12, and [another
source](https://pmc.ncbi.nlm.nih.gov/articles/PMC9185444/table/sensors-22-04041-t001) has -90.
Every result with PZT-8 says so.

## Which way it is poled

[COMSOL](https://doc.comsol.com/6.4/doc/com.comsol.help.models.sme.shear_bender/shear_bender.html)
turns a coordinate system. Here a direction is given, by numbers or from a face's normal as
a force's is (David, 2026-12-27), and the stiffness, coupling and permittivity are
turned to it before openCFS sees them. Rings poled outwards from their middle are not taken yet.

In the window: Study, Add Step, Piezoelectric; Add Material lists the ceramics first; then a face
of the ceramic is clicked, and Out of this face poles it, an arrow drawn through the part. The same
face, or another, is made an electrode in the same place.

## A face between two parts

An electrode is often where ceramic meets metal. A right-click on a part hides it (Space hides the
picked one, as FreeCAD's; Ansys has [F9](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/wb_sim/ds_shortcut_keys.html)
for it), and the face behind is clicked as any other. Hidden parts stay in the study; the status bar
names them, and View, Show All Solids brings them back.

## Joined or unconnected

The same bar rings 4.6 % higher with an electrode left unconnected than with both
joined. So each electrode is held at a potential or unconnected, and that is always said.

## Held to answers known by hand (PZT-4, openCFS 26.12)

| case | off by |
|---|---|
| two blocks poled towards each other, 1000 V between them: movement and charge | under 1e-6 |
| a bar 20 x 1 x 1 mm along its length, electrodes joined: 82311 Hz | -0.03 % |
| the same, one unconnected: 86119 Hz | -0.03 % |
| a layer on steel bending, 200 V, by Timoshenko's two-layer beam | -1.5 % |

The beam's answer leaves out the clamped end and the ceramic being held across its width.
Each resonance's frequency is found a second time from its shape, and each charge on the outside is held
against openCFS's own.

## Speed

openCFS's own direct solver took over 100 s on an unconnected electrode at 7400 nodes, and
did not end; SuperLU takes 21, and is used. It orders the matrix as if it had no
symmetry, so a large part is slow: 43000 nodes took 50 s. Telling it of the symmetry in our build of openCFS
is worth trying.

## Not yet

Swinging under a voltage that comes and goes (a frequency response), damping, elastic
supports, a ceramic of one's own numbers, and what changes with a strong field.
