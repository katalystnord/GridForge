# Bolts tightened to a force

2026-12-25, on the branch for after 1.0. The load is `bolt` (study spec 4.14), the example
`examples/bolted-joint`.

## How others do it (looked at 2026-12-25)

- **Ansys Mechanical**, [Bolt Pretension](https://ansyshelp.ansys.com/public/views/secured/corp/v252/en/wb_sim/ds_Pretension.html):
  the user names the bolt's cylindrical face, and the program cuts through the elements
  itself. In each step a load, a length or Lock. The mesh is to be at least two elements
  long along the bolt; the face must be the bolt's and not the hole's.
- **Abaqus**, [assembly loads](https://ceae-server.colorado.edu/v2016/books/usb/pt07ch34s05aus129.html):
  a section across the bolt and a node of its own that carries the force or the length.
- **CalculiX**, [`*PRE-TENSION SECTION`](https://web.mit.edu/calculix_v2.7/CalculiX/ccx_2.7/doc/ccx/node233.html):
  the same, on a surface of element faces. No element may meet the surface by an edge or a
  corner alone.

## Why the mesh is cut by GridForge and not by ccx

ccx doubles the nodes of the surface and moves the elements *that have a face in it* to the
doubles. In a mesh of tetrahedra others meet it by an edge or a corner; they stay on the old
nodes and hold the bolt together across the cut. The manual says so, and ccx 2.23 gives no
warning. A bar of 5 mm radius, held at both ends and tightened to 10 kN:

| | stress along the bar |
|---|---|
| by hand | 127.3 MPa |
| GridForge's cut | 127.3 to 127.5 MPa |
| `*PRE-TENSION SECTION` on the same mesh | 5 to 7 MPa away from the cut, -391 to 572 at it |

So the shank's elements are sorted into two sides of its middle, every one beyond it is moved
to the doubled nodes, and each pair of nodes is tied by three equations: they move together
but for one length along the bolt, the same for all of them. That length is a node's of its
own: the force acts on it in the first step, and it is held in the later ones
(`*BOUNDARY, FIXED`). The cut need not be flat for this.

## What GridForge does

- Choose the round face of a shank and **Bolt** in Properties; give the force. Several shanks
  in one group are a bolt each, tightened to the whole force each. Bolts may point any way.
- Bolts are tightened in the first step, together. The steps after it hold each at the
  length it then has, and its force follows what they do. That is the default Ansys leaves to
  the user as Lock.
- The job's log and results.json's `"bolts"` tell what each pulls with at the end of each step
  and how far it was drawn in.
- Said: loads given in the step that tightens (the force cannot follow them); a bolt that ends
  up pushing; a shank cut at a plane of symmetry (the force is that part's, a quarter of the
  whole bolt's in a quarter model).
- Refused, with the reason: a face that is flat, a cone or a hole's; a shank joined to something
  halfway along, or with too few elements; a support, a given movement or a contact's dependent
  side there; bolts in a study with buckling or heat steps, or with a frequency step without its preload.

## Held to answers by hand (`ccx_tightens_bolts_as_by_hand`)

| | by hand | solved |
|---|---|---|
| a stud through a sleeve, tightened to 10 kN: drawn in | 0.0420 mm | 0.0416 mm |
| its stress | 127.3 MPa | 127.3 to 127.4 MPa |
| then pulled at with 8 kN: the stud's force | 11075 N | 11066 N |
| a pin along (1, 1, 1), tightened to 12 kN: its stress | 424.4 MPa | 424.4 to 424.5 MPa |
| two plates in contact, tightened to 5 kN, pulled apart with 8 kN: the bolt's force | 8000 N | 8000 N |

## Left out for now

- Tightening one after the other, and to a length or an angle instead of a force.
- Threads: join the bolt to its nut or hole, or tie them by a contact.
- Large turning of a bolt: the ties keep the direction it had.
- Bolts in buckling and thermal stress steps.
