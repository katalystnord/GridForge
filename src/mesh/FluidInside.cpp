#include "mesh/FluidInside.h"

#include <QStringList>

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepGProp.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListIteratorOfListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Wire.hxx>

#include <algorithm>
#include <set>

namespace gf::mesh {

namespace {

bool isFlat(const TopoDS_Shape &face)
{
    return BRepAdaptor_Surface(TopoDS::Face(face)).GetType() == GeomAbs_Plane;
}

// The wires of a face that are holes in it.
std::vector<TopoDS_Wire> holesOf(const TopoDS_Face &face)
{
    std::vector<TopoDS_Wire> out;
    const TopoDS_Wire outer = BRepTools::OuterWire(face);
    for (TopoDS_Iterator w(face); w.More(); w.Next())
        if (w.Value().ShapeType() == TopAbs_WIRE && !w.Value().IsSame(outer))
            out.push_back(TopoDS::Wire(w.Value()));
    return out;
}

QString listed(const std::vector<int> &numbers)
{
    QStringList out;
    for (int n : numbers)
        out << QString::number(n);
    const QString last = out.takeLast();
    return out.isEmpty() ? last : out.join(", ") + " and " + last;
}

} // namespace

TopoDS_Shape fluidInside(const TopoDS_Shape &part, const TopTools_IndexedMapOfShape &faces, int wet,
                         const std::vector<int> &openings, const QString &file, QString *why)
{
    auto fail = [&](const QString &said) {
        *why = QString("the fluid inside %1: %2").arg(file, said);
        return TopoDS_Shape();
    };
    const int count = faces.Extent();
    std::vector<int> asked = openings;
    asked.push_back(wet);
    for (int f : asked)
        if (f < 1 || f > count)
            return fail(QString("there is no face %1; the part has faces 1 to %2").arg(f).arg(count));
    const std::set<int> stops(openings.begin(), openings.end());
    if (stops.count(wet))
        return fail(QString("face %1 is given both as wetted and as an opening").arg(wet));
    for (int f : stops) {
        if (!isFlat(faces(f)))
            return fail(QString("the opening at face %1 is not flat; an opening is given by the flat face around it").arg(f));
    }

    // From the wetted face over every shared edge, the openings not crossed.
    TopTools_IndexedDataMapOfShapeListOfShape at;
    TopExp::MapShapesAndAncestors(part, TopAbs_EDGE, TopAbs_FACE, at);
    std::set<int> reached{wet};
    std::vector<int> next{wet};
    while (!next.empty()) {
        const int f = next.back();
        next.pop_back();
        for (TopExp_Explorer e(faces(f), TopAbs_EDGE); e.More(); e.Next())
            for (TopTools_ListIteratorOfListOfShape n(at.FindFromKey(e.Current())); n.More(); n.Next()) {
                const int g = faces.FindIndex(n.Value());
                if (!stops.count(g) && reached.insert(g).second)
                    next.push_back(g);
            }
    }
    TopTools_IndexedMapOfShape wetEdges;
    for (int f : reached)
        TopExp::MapShapes(faces(f), TopAbs_EDGE, wetEdges);

    // Where it got out: flat faces with a hole, reached and not given.
    auto leak = [&] {
        std::vector<int> rings;
        for (int f : reached)
            if (isFlat(faces(f)) && !holesOf(TopoDS::Face(faces(f))).empty())
                rings.push_back(f);
        return fail(QString("it would get out of the part%1")
                        .arg(rings.empty() ? QString("; every opening needs the flat face around it given")
                                           : QString("; is an opening not given, at %1 %2?")
                                                 .arg(rings.size() == 1 ? "face" : "one of faces", listed(rings))));
    };

    BRep_Builder builder;
    TopoDS_Shell shell;
    builder.MakeShell(shell);
    for (int f : reached)
        builder.Add(shell, faces(f).Reversed());  // the fluid is on the other side
    std::set<int> done;
    for (int f : openings) {
        if (!done.insert(f).second)
            continue;
        // As it lies on its own surface, so that a hole's wire, turned
        // round, is the border of the cap that fills it.
        const TopoDS_Face face = TopoDS::Face(faces(f).Oriented(TopAbs_FORWARD));
        auto wetted = [&](const TopoDS_Shape &wire) {
            int in = 0, all = 0;
            for (TopExp_Explorer e(wire, TopAbs_EDGE); e.More(); e.Next(), ++all)
                in += wetEdges.Contains(e.Current()) ? 1 : 0;
            return in == 0 ? 0 : in == all ? 2 : 1;
        };
        if (wetted(BRepTools::OuterWire(face)) != 0) {
            const std::vector<TopoDS_Wire> holes = holesOf(face);
            if (holes.empty())
                return fail(QString("face %1 has no hole in it; an opening is given by the flat face around it").arg(f));
            return leak();
        }
        int caps = 0;
        for (const TopoDS_Wire &hole : holesOf(face)) {
            const int touches = wetted(hole);
            if (touches == 1)
                return fail(QString("the opening at face %1 is bounded by more than one face; give the others too, "
                                    "or close it in the geometry").arg(f));
            if (touches == 0)
                continue;
            TopoDS_Face cap = TopoDS::Face(face.EmptyCopied());
            builder.Add(cap, hole.Reversed());
            builder.Add(shell, cap.Oriented(faces(f).Orientation()));
            ++caps;
        }
        if (caps == 0)
            return fail(QString("face %1 has no opening onto the space at face %2").arg(f).arg(wet));
    }
    shell.Closed(BRep_Tool::IsClosed(shell));
    TopoDS_Solid fluid;
    builder.MakeSolid(fluid);
    builder.Add(fluid, shell);
    // Turned inside out, it is the part's outside that was reached.
    GProp_GProps props;
    BRepGProp::VolumeProperties(fluid, props);
    if (!(props.Mass() > 0))
        return leak();
    // Something loose in it (a ball in a valve) would be taken for fluid.
    BRepClass3d_SolidClassifier inside(fluid);
    for (TopExp_Explorer s(part, TopAbs_SHELL); s.More(); s.Next()) {
        TopExp_Explorer f(s.Current(), TopAbs_FACE);
        if (!f.More())
            continue;
        const int number = faces.FindIndex(f.Current());
        if (reached.count(number) || stops.count(number))
            continue;
        // Along every edge, not one corner: a rod's ends may lie in the
        // openings' own planes, or beyond them.
        for (TopExp_Explorer e(s.Current(), TopAbs_EDGE); e.More(); e.Next()) {
            const TopoDS_Edge edge = TopoDS::Edge(e.Current());
            if (BRep_Tool::Degenerated(edge))
                continue;
            const BRepAdaptor_Curve curve(edge);
            const double from = curve.FirstParameter(), to = curve.LastParameter();
            for (int k = 0; k <= 16; ++k) {
                inside.Perform(curve.Value(from + (to - from) * k / 16), 1e-7);
                if (inside.State() == TopAbs_IN)
                    return fail(QString("something lies loose in it, with face %1; that is not done yet").arg(number));
            }
        }
    }
    return fluid;
}

} // namespace gf::mesh
