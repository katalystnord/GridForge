"""The .FCStd files here: freecadcmd make-dimensions.py (FreeCAD 26.3). README.md says what is in them."""
import os
import FreeCAD, Part, Sketcher

here = os.path.dirname(os.path.abspath(__file__))
V = FreeCAD.Vector

# The box of ../step/box.step, 10 x 20 x 30, its length a VarSet's.
doc = FreeCAD.newDocument("box")
sizes = doc.addObject("App::VarSet", "VarSet")
sizes.addProperty("App::PropertyLength", "length", "Base", "")
sizes.length = 10
box = doc.addObject("Part::Box", "Box")
box.Width, box.Height = 20, 30
box.setExpression("Length", "VarSet.length")
doc.recompute()
doc.saveAs(os.path.join(here, "box.FCStd"))

# A plate drawn in a sketch, extruded, a hole through it: a dimension of each
# kind, and one of each that follows from others.
doc = FreeCAD.newDocument("plate")
sheet = doc.addObject("Spreadsheet::Sheet", "Spreadsheet")
sheet.set("A1", "the hole's radius")
sheet.set("B1", "=2 mm")
sheet.setAlias("B1", "radius")
sheet.set("B2", "=radius * 2")
sheet.setAlias("B2", "diameter")
sheet.set("B3", "=5 mm")
sizes = doc.addObject("App::VarSet", "VarSet")
sizes.addProperty("App::PropertyLength", "thickness", "Base", "")
sizes.thickness = 3
sizes.addProperty("App::PropertyLength", "twice", "Base", "")
sizes.setExpression("twice", "thickness * 2")
sizes.addProperty("App::PropertyInteger", "holes", "Base", "")
sizes.holes = 1
sizes.addProperty("App::PropertyString", "note", "Base", "")
sketch = doc.addObject("Sketcher::SketchObject", "Sketch")
corners = [V(0, 0), V(40, 0), V(40, 20), V(0, 20)]
sketch.addGeometry([Part.LineSegment(corners[i], corners[(i + 1) % 4]) for i in range(4)])
C = Sketcher.Constraint
sketch.addConstraint([C("Coincident", i, 2, (i + 1) % 4, 1) for i in range(4)]
                     + [C("Horizontal", 0), C("Horizontal", 2), C("Vertical", 1), C("Vertical", 3),
                        C("Coincident", 0, 1, -1, 1), C("DistanceX", 0, 1, 0, 2, 40.0), C("DistanceY", 1, 1, 1, 2, 20.0)])
sketch.renameConstraint(9, "width")
sketch.renameConstraint(10, "depth")
sketch.setExpression("Constraints.depth", "Constraints.width / 2")
plate = doc.addObject("Part::Extrusion", "Extrude")
plate.Base, plate.DirMode, plate.Dir, plate.Solid = sketch, "Custom", V(0, 0, 1), True
plate.setExpression("LengthFwd", "VarSet.thickness")
hole = doc.addObject("Part::Cylinder", "Cylinder")
hole.Placement.Base = V(10, 10, -1)
hole.Height = 100
hole.setExpression("Radius", "Spreadsheet.radius")
cut = doc.addObject("Part::Cut", "Cut")
cut.Base, cut.Tool = plate, hole
doc.recompute()
print("faulty:", [o.Name for o in doc.Objects if not o.isValid()], "volume", cut.Shape.Volume)
doc.saveAs(os.path.join(here, "plate.FCStd"))
