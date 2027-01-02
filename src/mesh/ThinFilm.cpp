#include "mesh/FilmPrisms.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepBndLib.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRepLProp_SLProps.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepOffset_MakeSimpleOffset.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <Poly_Triangulation.hxx>
#include <ShapeAnalysis_Surface.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListIteratorOfListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <gp_Lin.hxx>

#include <vtkCellType.h>
#include <vtkNew.h>
#include <vtkPoints.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <optional>
#include <random>

namespace gf::mesh {
namespace {

constexpr double kOneThickness = 0.01;  // how even a film's thickness is, of itself
constexpr double kSmooth = 0.9998;      // two faces of a side meet within a degree
constexpr double kWide = 4;             // as the mesher's thin walls: at least this times as wide as thick

QString number(double x) { return QString::number(x, 'g', 6); }

// A face with its surface, to ask the way out of the solid at a point near it.
class Side {
public:
    explicit Side(const TopoDS_Face &face)
        : surface_(new ShapeAnalysis_Surface(BRep_Tool::Surface(face))),
          reversed_(face.Orientation() == TopAbs_REVERSED)
    {
    }
    gp_Pnt nearest(const gp_Pnt &p) const { return surface_->Value(surface_->ValueOfUV(p, 1e-9)); }
    // Nothing where the surface has no one normal (a ball's pole).
    std::optional<gp_Dir> outward(const gp_Pnt &p) const
    {
        const gp_Pnt2d uv = surface_->ValueOfUV(p, 1e-9);
        gp_Pnt at;
        gp_Vec u, v;
        surface_->Surface()->D1(uv.X(), uv.Y(), at, u, v);
        const gp_Vec n = u.Crossed(v);
        if (!(n.Magnitude() > 1e-9 * u.Magnitude() * v.Magnitude()) || n.Magnitude() < 1e-14)
            return {};
        return reversed_ ? gp_Dir(n.Reversed()) : gp_Dir(n);
    }

private:
    Handle(ShapeAnalysis_Surface) surface_;
    bool reversed_;
};

double areaOf(const TopoDS_Shape &face)
{
    GProp_GProps p;
    BRepGProp::SurfaceProperties(face, p);
    return std::abs(p.Mass());
}

// Points along an edge, its ends among them.
std::vector<gp_Pnt> along(const TopoDS_Edge &edge)
{
    BRepAdaptor_Curve curve(edge);
    std::vector<gp_Pnt> out;
    const double a = curve.FirstParameter(), b = curve.LastParameter();
    for (int k = 0; k <= 8; ++k)
        out.push_back(curve.Value(a + (b - a) * k / 8));
    return out;
}

// What a face looks at through the solid: for most of its area one face,
// turned the other way, at one distance or from `least` to `most`.
struct Across {
    int face = 0;
    double least = 0, most = 0;
};
Across across(const TopTools_IndexedMapOfShape &faces, int f, IntCurvesFace_ShapeIntersector &cast)
{
    const TopoDS_Face face = TopoDS::Face(faces(f));
    TopLoc_Location where;
    const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, where);
    if (tri.IsNull())
        return {};
    const Side side(face);
    struct Seen {
        double area = 0, least = INFINITY, most = 0;
    };
    std::map<int, Seen> seen;
    double looked = 0;
    for (int t = 1; t <= tri->NbTriangles(); ++t) {
        int a, b, c;
        tri->Triangle(t).Get(a, b, c);
        const gp_Pnt pa = tri->Node(a).Transformed(where), pb = tri->Node(b).Transformed(where),
                     pc = tri->Node(c).Transformed(where);
        const double area = gp_Vec(pa, pb).Crossed(gp_Vec(pa, pc)).Magnitude() / 2;
        const gp_Pnt at = side.nearest(gp_Pnt((pa.XYZ() + pb.XYZ() + pc.XYZ()) / 3));
        const auto out = side.outward(at);
        if (!out)
            continue;
        looked += area;
        cast.Perform(gp_Lin(at, out->Reversed()), -1e30, 1e30);
        double first = INFINITY;
        int met = 0;
        for (int k = 1; cast.IsDone() && k <= cast.NbPnt(); ++k) {
            const double d = cast.WParameter(k);
            const int g = faces.FindIndex(cast.Face(k));
            if (d > 1e-6 && d < first)
                first = d, met = g;
        }
        if (!met || met == f)
            continue;
        const auto there = Side(TopoDS::Face(faces(met))).outward(at.Translated(gp_Vec(*out) * -first));
        if (!there || there->Dot(*out) > -0.9)
            continue;
        Seen &s = seen[met];
        s.area += area;
        s.least = std::min(s.least, first);
        s.most = std::max(s.most, first);
    }
    for (const auto &[g, s] : seen)
        if (s.area > 0.9 * looked)
            return {g, s.least, s.most};
    return {};
}

} // namespace

FilmShape filmOf(const TopoDS_Shape &shape, int from)
{
    FilmShape out;
    auto no = [&](const QString &why) {
        out = FilmShape{};
        out.why = why;
        return out;
    };
    TopTools_IndexedMapOfShape faces, edges;
    TopExp::MapShapes(shape, TopAbs_FACE, faces);
    TopExp::MapShapes(shape, TopAbs_EDGE, edges);
    TopTools_IndexedDataMapOfShapeListOfShape facesAt;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, facesAt);
    if (from < 0 || from > faces.Extent())
        return no(QString("its layers start at face %1, and it has faces 1 to %2").arg(from).arg(faces.Extent()));
    Bnd_Box box;
    BRepBndLib::Add(shape, box);
    BRepMesh_IncrementalMesh coarse(shape, 0.01 * std::sqrt(box.SquareExtent()), false, 0.5, false);
    IntCurvesFace_ShapeIntersector cast;
    cast.Load(shape, 1e-7);

    // The thickness: the least two faces look at each other across.
    std::vector<Across> looks(size_t(faces.Extent()) + 1);
    std::vector<double> area(looks.size(), 0);
    double thin = INFINITY;
    for (int f = 1; f <= faces.Extent(); ++f) {
        area[size_t(f)] = areaOf(faces(f));
        looks[size_t(f)] = across(faces, f, cast);
        if (looks[size_t(f)].face)
            thin = std::min(thin, looks[size_t(f)].least);
    }
    if (!std::isfinite(thin))
        return no("no two of its faces lie across from each other");
    // The sides: every face that looks at its like at that distance.
    std::set<int> sides;
    for (int f = 1; f <= faces.Extent(); ++f) {
        const Across &a = looks[size_t(f)];
        if (!a.face || a.least > thin * (1 + 2 * kOneThickness) || looks[size_t(a.face)].face != f)
            continue;
        if (std::sqrt(area[size_t(f)]) < kWide * a.most)
            return no(QString("it is %1 thick and about %2 wide at face %3; a film is at least %4 times as wide")
                          .arg(number(a.most), number(std::sqrt(area[size_t(f)]))).arg(f).arg(kWide));
        if (a.most > a.least * (1 + kOneThickness))
            return no(QString("its thickness goes from %1 to %2 at face %3; a film has one thickness")
                          .arg(number(a.least), number(a.most)).arg(f));
        sides.insert(f);
    }
    if (sides.empty())
        return no("its faces do not lie across from each other in pairs");
    double wide = 0, sum = 0;
    for (int f : sides) {
        sum += area[size_t(f)] * (looks[size_t(f)].least + looks[size_t(f)].most) / 2;
        wide += area[size_t(f)];
    }
    out.thickness = number(sum / wide).toDouble();  // as a drawing has it, not in its last bits

    // Each side, what hangs together by its edges.
    std::map<int, int> part;
    int parts = 0;
    for (int f : sides) {
        if (part.count(f))
            continue;
        std::vector<int> next{f};
        part[f] = parts;
        while (!next.empty()) {
            const int g = next.back();
            next.pop_back();
            for (TopExp_Explorer e(faces(g), TopAbs_EDGE); e.More(); e.Next())
                for (TopTools_ListIteratorOfListOfShape n(facesAt.FindFromKey(e.Current())); n.More(); n.Next())
                    if (const int h = faces.FindIndex(n.Value()); sides.count(h) && !part.count(h)) {
                        part[h] = parts;
                        next.push_back(h);
                    }
        }
        ++parts;
    }
    if (parts != 2)
        return no(QString("the faces across from each other make %1 %2; a film has two sides")
                      .arg(parts).arg(parts == 1 ? "surface" : "surfaces"));
    if (from > 0 && !sides.count(from))
        return no(QString("its layers start at face %1, which is on its rim, not on a side").arg(from));
    const int first = part.at(from > 0 ? from : *sides.begin());
    for (int f : sides)
        if (part.at(f) == first) {
            const int g = looks[size_t(f)].face;
            if (part.at(g) == first)
                return no(QString("faces %1 and %2 are across from each other and on one side").arg(f).arg(g));
            out.side.push_back(f);
            out.other.push_back(g);
        }

    // The side itself smooth: across a sharp fold no one thickness holds.
    for (int f : out.side)
        for (TopExp_Explorer e(faces(f), TopAbs_EDGE); e.More(); e.Next()) {
            const TopoDS_Edge edge = TopoDS::Edge(e.Current());
            if (BRep_Tool::Degenerated(edge))
                continue;
            for (TopTools_ListIteratorOfListOfShape n(facesAt.FindFromKey(edge)); n.More(); n.Next()) {
                const int h = faces.FindIndex(n.Value());
                if (h <= f || !sides.count(h))
                    continue;
                const Side here(TopoDS::Face(faces(f))), there(TopoDS::Face(faces(h)));
                for (const gp_Pnt &p : along(edge)) {
                    const auto a = here.outward(p), b = there.outward(p);
                    if (a && b && a->Dot(*b) < kSmooth)
                        return no(QString("it is folded sharp between faces %1 and %2; round the fold, or its thickness "
                                          "there is not one")
                                      .arg(f).arg(h));
                }
            }
        }

    // Every edge of the side has its like on the other, and where the side
    // ends a rim goes straight across.
    std::set<int> otherEdges, rim;
    for (int g : out.other)
        for (TopExp_Explorer e(faces(g), TopAbs_EDGE); e.More(); e.Next())
            otherEdges.insert(edges.FindIndex(e.Current()));
    std::set<int> done;
    for (int f : out.side)
        for (TopExp_Explorer e(faces(f), TopAbs_EDGE); e.More(); e.Next()) {
            const TopoDS_Edge edge = TopoDS::Edge(e.Current());
            const int number = edges.FindIndex(edge);
            if (BRep_Tool::Degenerated(edge) || !done.insert(number).second)
                continue;
            const bool seam = BRep_Tool::IsClosed(edge, TopoDS::Face(faces(f)));
            const Side here(TopoDS::Face(faces(f)));
            std::vector<int> beside;
            for (TopTools_ListIteratorOfListOfShape n(facesAt.FindFromKey(edge)); n.More(); n.Next())
                if (const int h = faces.FindIndex(n.Value()); h != f)
                    beside.push_back(h);
            const std::vector<gp_Pnt> points = along(edge);
            int like = 0;
            double off = INFINITY;
            for (int g : otherEdges) {
                const TopoDS_Edge other = TopoDS::Edge(edges(g));
                if (BRep_Tool::Degenerated(other))
                    continue;
                double most = 0;
                for (const gp_Pnt &p : points) {
                    const auto n = here.outward(p);
                    if (!n)
                        continue;
                    BRepExtrema_DistShapeShape d(
                        BRepBuilderAPI_MakeVertex(p.Translated(gp_Vec(*n) * -out.thickness)).Vertex(), other);
                    most = std::max(most, d.IsDone() ? d.Value() : INFINITY);
                    if (most >= off)
                        break;
                }
                if (most < off)
                    off = most, like = g;
            }
            if (off > 2 * kOneThickness * out.thickness) {
                if (!seam)
                    return no(QString("an edge of face %1 has none straight across from it (the nearest is %2 off); "
                                      "a film's rim goes straight from side to side")
                                  .arg(f).arg(::gf::mesh::number(off)));
                like = 0;
            }
            out.edges.push_back({number, like});
            for (int h : beside)
                if (!sides.count(h)) {
                    bool reaches = false;
                    for (TopExp_Explorer r(faces(h), TopAbs_EDGE); r.More(); r.Next())
                        reaches = reaches || edges.FindIndex(r.Current()) == like;
                    if (!reaches)
                        return no(QString("its rim at face %1 does not go from the one side to the other").arg(h));
                    rim.insert(h);
                }
        }
    out.rim.assign(rim.begin(), rim.end());
    if (size_t(faces.Extent()) != sides.size() + rim.size())
        return no(QString("%1 of its %2 faces are neither on its two sides nor on its rim")
                      .arg(size_t(faces.Extent()) - sides.size() - rim.size()).arg(faces.Extent()));
    return out;
}

TopoDS_Shape filmOfSurface(const TopoDS_Shape &given, double thickness, const QString &where, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return TopoDS_Shape();
    };
    if (where != "middle" && where != "front" && where != "back")
        return fail(QString("the surface lies \"%1\" in the film; that is \"middle\", \"front\" or \"back\"").arg(where));
    if (TopExp_Explorer(given, TopAbs_SOLID).More())
        return fail(QString("it is a solid, which has its thickness already; %1 is given for a surface alone").arg(number(thickness)));
    std::vector<TopoDS_Shape> faces;  // in the file's order
    TopTools_IndexedMapOfShape map;
    TopExp::MapShapes(given, TopAbs_FACE, map);
    for (int f = 1; f <= map.Extent(); ++f)
        faces.push_back(map(f));
    if (faces.empty())
        return fail("it has no face");
    // One shell of them; files often hold each face by itself.
    TopoDS_Shape sheet = faces.front();
    if (faces.size() > 1) {
        Bnd_Box box;
        BRepBndLib::Add(given, box);
        BRepBuilderAPI_Sewing sewing(std::max(1e-6, 1e-7 * std::sqrt(box.SquareExtent())));
        for (const TopoDS_Shape &f : faces)
            sewing.Add(f);
        sewing.Perform();
        sheet = sewing.SewedShape();
        for (TopoDS_Shape &f : faces)
            f = sewing.Modified(f);
        int shells = 0;
        for (TopExp_Explorer e(sheet, TopAbs_SHELL); e.More(); e.Next())
            ++shells;
        TopTools_IndexedMapOfShape now;
        TopExp::MapShapes(sheet, TopAbs_FACE, now);
        if (shells != 1 || now.Extent() != int(faces.size()))
            return fail(QString("its %1 faces do not make one surface; those of a film meet edge to edge").arg(faces.size()));
    } else {
        TopoDS_Shell shell;
        BRep_Builder builder;
        builder.MakeShell(shell);
        builder.Add(shell, sheet);
        sheet = shell;
    }
    // Where two faces meet at an angle no one thickness holds.
    TopTools_IndexedDataMapOfShapeListOfShape facesAt;
    TopExp::MapShapesAndAncestors(sheet, TopAbs_EDGE, TopAbs_FACE, facesAt);
    for (int e = 1; e <= facesAt.Extent(); ++e) {
        const TopoDS_Edge edge = TopoDS::Edge(facesAt.FindKey(e));
        if (facesAt(e).Extent() > 2)
            return fail("more than two of its faces meet at one edge; a film is one surface");
        if (facesAt(e).Extent() != 2 || BRep_Tool::Degenerated(edge))
            continue;
        const Side a(TopoDS::Face(facesAt(e).First())), b(TopoDS::Face(facesAt(e).Last()));
        for (const gp_Pnt &p : along(edge)) {
            const auto na = a.outward(p), nb = b.outward(p);
            if (na && nb && std::abs(na->Dot(*nb)) < kSmooth)
                return fail("it is folded sharp where two of its faces meet; round the fold, or its thickness there is not one");
        }
    }
    auto moved = [&](const TopoDS_Shape &from, double by, bool solid, std::vector<TopoDS_Shape> &onto) {
        BRepOffset_MakeSimpleOffset offset(from, by);
        offset.SetBuildSolidFlag(solid);
        offset.Perform();
        if (!offset.IsDone() || offset.GetResultShape().IsNull())
            return TopoDS_Shape();
        for (TopoDS_Shape &f : onto)
            f = offset.Generated(f);
        return offset.GetResultShape();
    };
    const QString tight = QString("it cannot be made %1 thick all over; is it bent to a radius smaller than that?").arg(number(thickness));
    if (where == "middle") {
        sheet = moved(sheet, -thickness / 2, false, faces);
        if (sheet.IsNull() || std::any_of(faces.begin(), faces.end(), [](const TopoDS_Shape &f) { return f.IsNull(); }))
            return fail(tight);
    }
    std::vector<TopoDS_Shape> across = faces;
    const TopoDS_Shape thick = moved(sheet, where == "back" ? -thickness : thickness, true, across);
    if (thick.IsNull() || std::any_of(across.begin(), across.end(), [](const TopoDS_Shape &f) { return f.IsNull(); }))
        return fail(tight);
    // The same solid with its faces in the order promised.
    TopTools_IndexedMapOfShape all, ordered;
    TopExp::MapShapes(thick, TopAbs_FACE, all);
    for (const auto *some : {&faces, &across})
        for (const TopoDS_Shape &f : *some) {
            if (!all.Contains(f))
                return fail("lost track of a face of it while making it thick");
            ordered.Add(all(all.FindIndex(f)));
        }
    for (int f = 1; f <= all.Extent(); ++f)
        ordered.Add(all(f));
    BRep_Builder builder;
    TopoDS_Shell shell;
    builder.MakeShell(shell);
    for (int f = 1; f <= ordered.Extent(); ++f)
        builder.Add(shell, ordered(f));
    shell.Closed(true);
    TopoDS_Solid solid;
    builder.MakeSolid(solid);
    builder.Add(solid, shell);
    return solid;
}

double curvedSize(const TopoDS_Shape &shape, int face, double thickness)
{
    TopTools_IndexedMapOfShape faces;
    TopExp::MapShapes(shape, TopAbs_FACE, faces);
    const TopoDS_Face f = TopoDS::Face(faces(face));
    BRepAdaptor_Surface surface(f);
    if (surface.GetType() == GeomAbs_Plane)
        return INFINITY;
    double most = 0;
    TopLoc_Location where;
    const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(f, where);  // filmOf's
    for (int k = 1; !tri.IsNull() && tri->HasUVNodes() && k <= tri->NbTriangles(); ++k) {
        int a, b, c;
        tri->Triangle(k).Get(a, b, c);
        const gp_XY uv = (tri->UVNode(a).XY() + tri->UVNode(b).XY() + tri->UVNode(c).XY()) / 3;
        BRepLProp_SLProps at(surface, uv.X(), uv.Y(), 2, 1e-9);
        if (at.IsCurvatureDefined())
            most = std::max({most, std::abs(at.MaxCurvature()), std::abs(at.MinCurvature())});
    }
    // To nine figures, as the walls' thickness: the same on every machine.
    return most > 0 ? QString::number(std::sqrt(thickness / most), 'g', 9).toDouble() : INFINITY;
}

FilmLevels filmLevels(const std::vector<FilmLayer> &given, double thickness, double finer, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return FilmLevels{};
    };
    std::vector<FilmLayer> layers = given.empty() ? std::vector<FilmLayer>{FilmLayer{}} : given;
    double said = 0;
    int open = 0;
    for (size_t k = 0; k < layers.size(); ++k) {
        if (!(layers[k].thickness >= 0) || layers[k].elements < 1)
            return fail(QString("film layer %1: %2 thick, %3 elements; a thickness above 0 and 1 element or more")
                            .arg(k + 1).arg(number(layers[k].thickness)).arg(layers[k].elements));
        said += layers[k].thickness;
        open += layers[k].thickness == 0;
    }
    if (open > 1)
        return fail(QString("%1 of the film's layers have no thickness given; one at most, which takes the rest").arg(open));
    if (open ? said >= thickness * (1 - 1e-3) : std::abs(said - thickness) > 1e-3 * thickness)
        return fail(QString("the film's layers are %1 thick together, and the film is %2").arg(number(said), number(thickness)));
    // Shares of what was said, so that a thousandth's difference is spread.
    const double whole = open ? thickness : said;
    FilmLevels out;
    out.at.push_back(0);
    double from = 0;
    for (size_t k = 0; k < layers.size(); ++k) {
        const double share = (layers[k].thickness > 0 ? layers[k].thickness : thickness - said) / whole;
        const int n = int(std::ceil(layers[k].elements * finer - 1e-9));
        for (int i = 1; i <= n; ++i) {
            out.at.push_back(k + 1 == layers.size() && i == n ? 1 : from + share * i / n);
            out.layerOf.push_back(int(k));
        }
        from += share;
    }
    if (error)
        error->clear();
    return out;
}

std::vector<double> unevenness(const std::vector<std::array<double, 3>> &at, double uneven, double shortest, double longest)
{
    std::mt19937 dice(1);  // its numbers are the same on every platform; what the library makes of them is not
    auto thrown = [&] { return double(dice()) / 4294967296.0; };
    std::vector<double> up(at.size(), 0);
    const int waves = 48;
    for (int w = 0; w < waves; ++w) {
        const double length = shortest * std::pow(std::max(longest / shortest, 1.0), double(w) / (waves - 1));
        const double z = 2 * thrown() - 1, turn = 2 * std::numbers::pi * thrown(), from = 2 * std::numbers::pi * thrown(), r = std::sqrt(1 - z * z);
        const double way[3] = {r * std::cos(turn), r * std::sin(turn), z};
        for (size_t k = 0; k < at.size(); ++k)
            up[k] += std::cos(2 * std::numbers::pi / length * (way[0] * at[k][0] + way[1] * at[k][1] + way[2] * at[k][2]) + from);
    }
    double most = 0;
    for (double v : up)
        most = std::max(most, std::abs(v));
    for (double &v : up)
        v *= most > 0 ? uneven / most : 0;
    return up;
}

QString meshFilm(const TopoDS_Shape &whole, const netgen::OCCGeometry &numbers, const FilmShape &film,
                 const FilmLevels &levels, double uneven, const std::map<int, double> &sizes, netgen::MeshingParameters parameters,
                 FilmMesh &out)
{
    TopTools_IndexedMapOfShape faces, edges;
    TopExp::MapShapes(whole, TopAbs_FACE, faces);
    TopExp::MapShapes(whole, TopAbs_EDGE, edges);
    TopTools_IndexedDataMapOfShapeListOfShape facesAt;
    TopExp::MapShapesAndAncestors(whole, TopAbs_EDGE, TopAbs_FACE, facesAt);
    auto faceNumber = [&](int f) { return numbers.fmap.FindIndex(faces(f)); };

    // The side alone, for Netgen.
    BRep_Builder builder;
    TopoDS_Compound sheet;
    builder.MakeCompound(sheet);
    struct Pair {
        Side here, there;
        int face, other;  // the geometry's numbers
    };
    std::vector<Pair> pairs;
    std::map<int, double> least = sizes;
    for (size_t k = 0; k < film.side.size(); ++k) {
        const int f = film.side[k], g = film.other[k];
        builder.Add(sheet, faces(f));
        pairs.push_back({Side(TopoDS::Face(faces(f))), Side(TopoDS::Face(faces(g))), faceNumber(f), faceNumber(g)});
        double h = INFINITY;  // asked on either side
        for (int s : {f, g})
            if (const auto at = sizes.find(s); at != sizes.end())
                h = std::min(h, at->second);
        if (std::isfinite(h))
            netgen::OCCGeometry::GetProperties(faces(f)).maxh = h;
    }
    for (const auto &[edge, like] : film.edges)
        for (TopTools_ListIteratorOfListOfShape n(facesAt.FindFromKey(edges(edge))); n.More(); n.Next()) {
            const int r = faces.FindIndex(n.Value());
            if (const auto at = sizes.find(r);
                at != sizes.end() && std::find(film.rim.begin(), film.rim.end(), r) != film.rim.end())
                netgen::OCCGeometry::GetProperties(edges(edge)).maxh = at->second;
        }
    auto geometry = std::make_shared<netgen::OCCGeometry>(sheet);
    auto mesh = std::make_shared<netgen::Mesh>();
    mesh->SetGeometry(geometry);
    parameters.perfstepsend = netgen::MESHCONST_OPTSURFACE;
    bool failed = geometry->GenerateMesh(mesh, parameters) != 0;
    for (int i = 0; i < geometry->facemeshstatus.Size(); ++i)
        failed = failed || geometry->facemeshstatus[i] == -1;
    if (failed || mesh->GetNSE() == 0)
        return "Netgen could not cover the film's side";
    geometry->GetRefinement().MakeSecondOrder(*mesh);

    // Netgen's face of the sheet -> which pair.
    std::vector<int> pairOf(size_t(geometry->fmap.Extent()) + 1, -1);
    for (size_t k = 0; k < film.side.size(); ++k)
        if (const int n = geometry->fmap.FindIndex(faces(film.side[k])); n >= 1)
            pairOf[size_t(n)] = int(k);

    // The triangles and, for each node, its place on the two sides.
    struct Column {
        bool corner = false;
        int pair = -1;
        gp_Pnt from, to;
        gp_Vec around{0, 0, 0};  // the triangles' own, where the surface has no normal
        std::vector<vtkIdType> node;  // at each half level; -1: none
    };
    std::map<netgen::PointIndex, Column> columns;
    struct Triangle {
        std::array<netgen::PointIndex, 6> at;  // corners, then the middles of 01, 12, 20
        int pair;
    };
    std::vector<Triangle> triangles;
    auto place = [&](netgen::PointIndex p) {
        const auto &x = (*mesh)[p];
        return gp_Pnt(x(0), x(1), x(2));
    };
    for (netgen::SurfaceElementIndex si : mesh->SurfaceElements().Range()) {
        const auto el = (*mesh)[si];
        if (el.GetNP() != 6)
            return QString("Netgen made a %1-node surface element on the film").arg(el.GetNP());
        const int walked = mesh->GetFaceDescriptor(el.GetIndex()).SurfNr();
        const int pair = walked >= 1 && walked < int(pairOf.size()) ? pairOf[size_t(walked)] : -1;
        if (pair < 0)
            return "lost track of a face of the film while covering it";
        // Netgen's middles are those across from each corner.
        Triangle t{{el[0], el[1], el[2], el[5], el[3], el[4]}, pair};
        const gp_Pnt a = place(t.at[0]), b = place(t.at[1]), c = place(t.at[2]);
        gp_Vec n = gp_Vec(a, b).Crossed(gp_Vec(a, c));
        gp_Vec outward(0, 0, 0);
        for (int k = 0; k < 3; ++k)
            if (const auto o = pairs[size_t(pair)].here.outward(place(t.at[size_t(k)])))
                outward += gp_Vec(*o);
        if (n.Dot(outward) > 0) {
            // The prisms stand on this side and go into the film.
            std::swap(t.at[1], t.at[2]);
            std::swap(t.at[3], t.at[5]);
            n.Reverse();
        }
        triangles.push_back(t);
        for (int k = 0; k < 6; ++k) {
            Column &column = columns[t.at[size_t(k)]];
            column.corner = column.corner || k < 3;
            column.pair = column.pair < 0 ? pair : std::min(column.pair, pair);
            column.around += n;
        }
    }
    out.triangles = triangles.size();
    const int layers = int(levels.layerOf.size());
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    for (auto &[pi, column] : columns) {
        const Pair &pair = pairs[size_t(column.pair)];
        column.from = place(pi);
        const auto outward = pair.here.outward(column.from);
        const gp_Vec into = outward ? gp_Vec(*outward).Reversed() : column.around.Normalized();
        // Then onto the other side itself.
        column.to = pair.there.nearest(column.from.Translated(into * film.thickness));
        if (column.to.Distance(column.from.Translated(into * film.thickness)) > 0.05 * film.thickness)
            return QString("the film's other side is not across from its point %1, %2, %3")
                .arg(number(column.from.X()), number(column.from.Y()), number(column.from.Z()));
        column.node.assign(size_t(2 * layers + 1), -1);
    }
    if (uneven > 0) {
        std::vector<std::array<double, 3>> at;
        Bnd_Box box;
        for (const auto &[pi, column] : columns) {
            at.push_back({column.from.X(), column.from.Y(), column.from.Z()});
            box.Add(column.from);
        }
        const std::vector<double> up = unevenness(at, uneven * film.thickness, 4 * parameters.maxh, std::sqrt(box.SquareExtent()));
        size_t k = 0;
        for (auto &[pi, column] : columns) {
            const gp_Vec by = gp_Vec(column.to, column.from) * (up[k++] / film.thickness);
            column.from.Translate(by), column.to.Translate(by);
        }
    }
    // Level by level, so that the two sides' nodes are the first and last.
    for (int h = 0; h <= 2 * layers; ++h)
        for (auto &[pi, column] : columns) {
            if (h % 2 && !column.corner)
                continue;
            const double s = h % 2 ? (levels.at[size_t(h / 2)] + levels.at[size_t(h / 2 + 1)]) / 2 : levels.at[size_t(h / 2)];
            const gp_XYZ x = s == 1 ? column.to.XYZ() : column.from.XYZ() * (1 - s) + column.to.XYZ() * s;
            column.node[size_t(h)] = points->InsertNextPoint(x.X(), x.Y(), x.Z());
        }
    out.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    out.grid->SetPoints(points);
    out.faceNodes.assign(size_t(numbers.fmap.Extent()), {});
    out.layerCells.assign(size_t(levels.layerOf.back() + 1), {});
    auto node = [&](netgen::PointIndex p, int h) { return columns.at(p).node[size_t(h)]; };
    for (int l = 0; l < layers; ++l)
        for (const Triangle &t : triangles) {
            vtkIdType ids[15];
            for (size_t k = 0; k < 3; ++k) {
                ids[k] = node(t.at[k], 2 * l);
                ids[3 + k] = node(t.at[k], 2 * l + 2);
                ids[6 + k] = node(t.at[3 + k], 2 * l);
                ids[9 + k] = node(t.at[3 + k], 2 * l + 2);
                ids[12 + k] = node(t.at[k], 2 * l + 1);
            }
            out.layerCells[size_t(levels.layerOf[size_t(l)])].push_back(out.grid->InsertNextCell(VTK_QUADRATIC_WEDGE, 15, ids));
        }
    for (const Triangle &t : triangles)
        for (const auto &[face, h] : {std::pair{pairs[size_t(t.pair)].face, 0}, {pairs[size_t(t.pair)].other, 2 * layers}}) {
            for (netgen::PointIndex p : t.at)
                out.faceNodes[size_t(face - 1)].insert(node(p, h));
            out.sideFace[gf::core::sideKey({node(t.at[0], h), node(t.at[1], h), node(t.at[2], h)})] = face;
        }

    // The side's edges: their likes on the other side, and the rim's sides
    // standing on them.
    std::map<int, std::pair<int, int>> edgeOf;  // the sheet's edge -> the film's two
    for (const auto &[edge, like] : film.edges)
        edgeOf[geometry->emap.FindIndex(edges(edge))] = {edge, like};
    auto add = [&](int edge, vtkIdType a, vtkIdType b) {
        if (edge >= 1)
            out.segments.insert({edge, std::min(a, b), std::max(a, b)});
    };
    std::set<netgen::PointIndex> ends;
    for (const netgen::Segment &seg : mesh->LineSegments()) {
        const auto at = edgeOf.find(mesh->GetEdgeDescriptor(seg).EdgeNr());
        if (at == edgeOf.end() || seg.GetNP() != 3 || !columns.count(seg[0]) || !columns.count(seg[1]) || !columns.count(seg[2]))
            continue;
        const auto [edge, like] = at->second;
        for (const auto &[which, h] : {std::pair{edge, 0}, {like, 2 * layers}}) {
            if (!which)
                continue;
            const int is = numbers.emap.FindIndex(edges(which));
            add(is, node(seg[0], h), node(seg[2], h));
            add(is, node(seg[2], h), node(seg[1], h));
        }
        for (TopTools_ListIteratorOfListOfShape n(facesAt.FindFromKey(edges(edge))); n.More(); n.Next()) {
            const int r = faces.FindIndex(n.Value());
            if (std::find(film.rim.begin(), film.rim.end(), r) == film.rim.end())
                continue;
            const int face = faceNumber(r);
            for (int p = 0; p < 3; ++p)
                for (const vtkIdType id : columns.at(seg[p]).node)
                    if (id >= 0)
                        out.faceNodes[size_t(face - 1)].insert(id);
            for (int l = 0; l < layers; ++l)
                out.sideFace[gf::core::sideKey({node(seg[0], 2 * l), node(seg[1], 2 * l), node(seg[1], 2 * l + 2),
                                                node(seg[0], 2 * l + 2)})] = face;
        }
        ends.insert(seg[0]);
        ends.insert(seg[1]);
    }
    // The edges through the thickness, each on the column at its end.
    std::set<int> known;
    for (const auto &[edge, like] : film.edges)
        known.insert({edge, like});
    for (int e = 1; e <= edges.Extent(); ++e) {
        const TopoDS_Edge edge = TopoDS::Edge(edges(e));
        if (known.count(e) || BRep_Tool::Degenerated(edge))
            continue;
        const gp_Pnt a = BRep_Tool::Pnt(TopExp::FirstVertex(edge)), b = BRep_Tool::Pnt(TopExp::LastVertex(edge));
        for (netgen::PointIndex p : ends) {
            const Column &column = columns.at(p);
            const double close = 0.05 * film.thickness;  // not "near", a word of Windows' own headers
            if ((column.from.Distance(a) < close && column.to.Distance(b) < close)
                || (column.from.Distance(b) < close && column.to.Distance(a) < close))
                for (int h = 0; h < 2 * layers; ++h)
                    add(numbers.emap.FindIndex(edge), column.node[size_t(h)], column.node[size_t(h + 1)]);
        }
    }
    return {};
}

} // namespace gf::mesh
