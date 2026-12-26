# Elastic supports: faces resting on something that gives

2026-12-25, on the branch for after 1.0. A rubber pad, soil, a soft bearing: the faces are not
held still, they are pushed back by as much as they move. In the window: click the faces, then
**Support, Elastic**, and a stiffness; in the study, `"elastic": {"stiffness": 11.2}`
([study spec 4.6](specs/study-v1.md)).

## What the stiffness is

The pressure that moves the faces by one length: MPa per mm, which is N/mm^3. Ansys gives its
[Elastic Support](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/wb_sim/ds_Elastic_Support.html)
the same way, as "the pressure required to produce a unit normal deflection of the foundation".

- A thin pad that can bulge at its sides has about its Young's modulus over its thickness: 5 MPa
  and 10 mm thick, 0.5 MPa/mm. One that cannot bulge is much stiffer.
- It acts **across the faces**, and a flat face on it slides freely, unless **Along**
  (`"stiffness along"`) is given too: the shear that slides the faces by one length, the same
  every way along them. A pad stuck to both has its shear modulus over its thickness.
  [SOLIDWORKS](https://help.solidworks.com/2017/English/SolidWorks/cworks/r_Connector_-_Elastic_Support.htm)
  asks for the same two, normal and shear;
  [Abaqus's foundation](https://docs.software.vt.edu/abaqusv2024/English/SIMACAEMODRefMap/simamod-c-foundation.htm)
  acts across the faces alone. With both, a support on round faces can hold a part by itself.
- It **pulls as it pushes**, as if stuck to the faces, unless it is set to push only.
- It is there from the start, in every step: ccx has its springs in the model, not in a step.

## Pushing only

**Acts: Pushes only** (`"pushes only": true`) lets the faces lift off: a machine on its feet, a
beam lying on the ground. The solver then goes through each step again and again until it has
found where. Ansys has a
[Compression Only Support](https://ansyshelp.ansys.com/public/Views/Secured/corp/v252/en/wb_sim/ds_Pinned_Cylinder.html)
for this, against something rigid, solved again and again for the same reason: which part of the
face is pressed is not known beforehand. The log says how much of the faces has lifted off.

GridForge turns large displacements on for it by itself: without them ccx 2.23 lets every
spring pull and says nothing. Turning them off is refused, and so are buckling, natural
frequencies, heat and responses with such a support: not checked yet.

It cannot keep the faces from sliding as well: the springs along them would hold on where they
have lifted off. Contact with friction is for that.

## What it carries

ccx's reactions are the held faces' alone, so GridForge finds it from how far the faces have
moved: the force each support gives the part at the end of each step, in the job's log and in
results.json's `"elastic supports"`. The bed above gives back the 500 N pressed on it. A support
that pulls more than a hundredth of what it pushes is told of in the run's notes, with the share
of its faces: 41 % of that bed, towards the beam's ends.

In a shaken step it is a column against the frequency or over time, with what the damping passes on
besides ([on mounts](frequency-response.md#on-mounts)).

## How it is written

A spring at each point the faces' loads are summed at (three, with springs along the faces), tied to the face's nodes by an equation:
exact on curved faces, and the same for every kind of element. PrePoMax puts its springs at the
faces' own nodes, and
[needs negative ones](https://prepomax.discourse.group/t/surface-spring-can-not-reproduce-a-case-previuosly-succeed/1237)
at some elements' corners.

## Checked against hand calculations

| | by hand | solved |
|---|---|---|
| a 400 mm beam on a bed, 1000 N at its middle (`examples/elastic-bed`): its middle goes down | 0.0907 mm | 0.0902 to 0.0911 mm through its width |
| the same: its ends lift | 0.00426 mm | 0.00426 mm |
| the beam pressed evenly by 5 MPa: its underside | 0.446429 mm | 0.446429 mm |
| a rigid block pressed off its middle, on a bed that only pushes: its edge goes down | 0.6667 mm | 0.6669 mm |
| the same: how much of it lifts off | 25 % | 25.0 % |
| a stiff round bar in a sleeve of springs, pushed along itself by 1000 N: it slides | 0.31831 mm | 0.31832 mm |
| the same, turned by 10 N m instead: its skin moves round | 0.63662 mm | 0.63674 to 0.63675 mm |
| the beam bouncing on soft springs | 179.633 Hz | 179.632 Hz |
| a thick tube, 100 MPa inside, springs all round it (Lame): its outside moves | 0.0080853 mm | 0.0080848 to 0.0080857 mm |
| the pressed beam 100 K warmer: its top | 0.434667 mm | 0.434667 mm |

A bolted joint with springs on one edge (contact, two steps) was solved too, without a hand answer.

## Left out for now

- An elastic support in OpenFOAM's solid solver, which refuses it by name.
