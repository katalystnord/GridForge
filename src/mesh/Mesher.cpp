#include "mesh/Mesher.h"

#include "core/ToolkitTrust.h"
#include "mesh/BoxGrid.h"
#include "mesh/FilmPrisms.h"
#include "mesh/FluidInside.h"
#include "mesh/ResultsSizes.h"
#include "core/Setup.h"
#include "core/SideFaces.h"

#include "core/FaceSignature.h"
#include "core/StudyRun.h"
#include "core/FileWrite.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QJsonArray>

#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkCellType.h>
#include <vtkFieldData.h>
#include <vtkIntArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkStringArray.h>

// Netgen's own headers; OpenCASCADE's come in through occgeom.hpp.
#include <meshing.hpp>
#include <occgeom.hpp>

#include <BOPAlgo_Builder.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepLProp_CLProps.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <Poly_Triangulation.hxx>
#include <BRepGProp.hxx>
#include <BRepLProp_SLProps.hxx>
#include <BRepTools.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <gp_Lin.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Interface_Check.hxx>
#include <Interface_InterfaceModel.hxx>
#include <Interface_ReportEntity.hxx>
#include <Precision.hxx>
#include <STEPControl_Reader.hxx>
#include <Standard_Failure.hxx>
#include <StepGeom_Curve.hxx>
#include <StepGeom_Pcurve.hxx>
#include <StepRepr_DefinitionalRepresentation.hxx>
#include <StepRepr_RepresentationItem.hxx>
#include <TCollection_HAsciiString.hxx>
#include <XSControl_WorkSession.hxx>
#include <Standard_Version.hxx>
#include <GProp_GProps.hxx>
#include <TopTools_ListIteratorOfListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdio>
#include <array>
#include <map>
#include <cstdint>
#include <unordered_map>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>

namespace gf::mesh {

namespace {

// Netgen's tetrahedra turn the other way from VTK's, and number their
// middle nodes 01, 02, 03, 12, 13, 23. In VTK's order (corners 0 1 3 2,
// then edges 01, 13, 30, 02, 12, 32 of Netgen's corners) they are these
// (the same permutation Netgen's own Abaqus writer uses for C3D4, C3D10).
constexpr int tet4[4] = {0, 1, 3, 2};
constexpr int tet10[10] = {0, 1, 3, 2, 4, 8, 6, 5, 7, 9};

QString plural(int n, const char *one, const char *many)
{
    return QString("%1 %2").arg(n).arg(n == 1 ? one : many);
}

// A point by the exact bits of its coordinates, to keep a size field's
// answers by (the size function below).
using PointBits = std::array<std::uint64_t, 3>;
PointBits pointBits(double x, double y, double z)
{
    PointBits b;
    std::memcpy(&b[0], &x, 8);
    std::memcpy(&b[1], &y, 8);
    std::memcpy(&b[2], &z, 8);
    return b;
}
struct PointBitsHash {
    size_t operator()(const PointBits &b) const
    {
        return std::hash<std::uint64_t>()(b[0] * 0x9E3779B97F4A7C15ull ^ (b[1] + 0x632BE59BD9B4E019ull) * 31 ^ b[2]);
    }
};

// Solids that touch are joined, so the face they share is one face, meshed
// once, and both solids' elements use its nodes. OpenCASCADE's general
// fuse does the joining; its history says which joined solid came from
// which solid of the file, and a joined solid from two of them means they
// overlap. Netgen has a GlueGeometry of its own; this one keeps the errors
// and the history.
struct Joined {
    TopoDS_Shape shape;
    TopTools_IndexedMapOfShape solids;  // the joined shape's solids
    std::vector<int> origin;            // for each, the file's solid it came from, from 1
    int sharedFaces = 0;
    QString error;
    // For a fluid cut out of a box its part reaches the sides of: the
    // number of each of the shape's faces (as MapShapes walks them), the
    // part's then the box's six sides; and by number, each face's record as
    // it was whole. Empty: the faces' numbers are the walk's own.
    std::vector<int> faceNumber;
    std::vector<gf::core::FaceSignature> whole;
    QStringList nearly;  // solids a hair apart, said
    int faceCount(int walked) const { return faceNumber.empty() ? walked : int(whole.size()); }
    int numberOf(int walked) const { return faceNumber.empty() ? walked : faceNumber[size_t(walked - 1)]; }
};

// The least distance across a face: between two of its edges that do not
// meet. INFINITY where every two do.
double leastAcross(const TopoDS_Shape &face)
{
    TopTools_IndexedMapOfShape edges;
    TopExp::MapShapes(face, TopAbs_EDGE, edges);
    double least = INFINITY;
    for (int a = 1; a <= edges.Extent(); ++a)
        for (int b = a + 1; b <= edges.Extent(); ++b) {
            const TopoDS_Edge one = TopoDS::Edge(edges(a)), other = TopoDS::Edge(edges(b));
            if (BRep_Tool::Degenerated(one) || BRep_Tool::Degenerated(other))
                continue;
            TopoDS_Vertex shared;
            if (TopExp::CommonVertex(one, other, shared))
                continue;
            BRepExtrema_DistShapeShape across(one, other);
            if (across.IsDone())
                least = std::min(least, across.Value());
        }
    return least;
}

// Whether a face was left without triangles.
bool facesUncovered(const netgen::OCCGeometry &geometry)
{
    for (int i = 0; i < geometry.facemeshstatus.Size(); ++i)
        if (geometry.facemeshstatus[i] == -1)
            return true;
    return false;
}

// Why Netgen failed, when it can be told: faces whose surface meshing
// failed (Netgen keeps a status per face), or faces whose triangles pass
// through each other, so that the volume between cannot be filled
// (Netgen's own check of the surface, run again here). ": ..." to follow
// "Netgen could not mesh X"; empty when neither.
QString whyNetgenFailed(netgen::Mesh &mesh, const netgen::OCCGeometry &geometry, const Joined &joined)
{
    auto list = [](const std::set<int> &faces) {
        QStringList n;
        for (int f : faces)
            n << QString::number(f);
        const QString last = n.takeLast();
        return n.isEmpty() ? last : n.join(", ") + " and " + last;
    };
    std::set<int> unmeshed;
    double across = INFINITY;
    for (int i = 0; i < geometry.facemeshstatus.Size(); ++i)
        if (geometry.facemeshstatus[i] == -1) {
            unmeshed.insert(joined.numberOf(i + 1));
            across = std::min(across, leastAcross(geometry.fmap(i + 1)));
        }
    // So narrow for the part that it is a flaw, not a feature.
    Bnd_Box whole;
    BRepBndLib::Add(geometry.shape, whole);
    const bool sliver = across < 1e-4 * std::sqrt(whole.SquareExtent());
    // A cone's tip: Netgen has no way over a point the surface has no
    // normal at.
    bool tip = false;
    for (int i = 0; i < geometry.facemeshstatus.Size(); ++i)
        if (geometry.facemeshstatus[i] == -1
            && BRepAdaptor_Surface(TopoDS::Face(geometry.fmap(i + 1))).GetType() == GeomAbs_Cone)
            for (TopExp_Explorer e(geometry.fmap(i + 1), TopAbs_EDGE); e.More(); e.Next())
                tip = tip || BRep_Tool::Degenerated(TopoDS::Edge(e.Current()));
    if (!unmeshed.empty())
        return QString(": %1 %2 could not be covered with triangles%3")
            .arg(unmeshed.size() == 1 ? "face" : "faces", list(unmeshed),
                 tip ? QString("; a cone there comes to a point, which Netgen does not mesh; Gmsh's mesher does, or cut "
                               "the point off a little in the geometry")
                 : sliver ? QString("; only %1 across at the narrowest, which is most often a flaw in the drawing, two "
                                    "surfaces meant to be level: make them level there, or the step larger")
                                .arg(QString::number(across, 'g', 3))
                          : QString());
    if (mesh.GetNSE() == 0 || !mesh.CheckOverlappingBoundary())
        return {};
    std::set<int> crossing;
    for (netgen::SurfaceElementIndex si : mesh.SurfaceElements().Range())
        if (mesh[si].Header().flags.badel)
            crossing.insert(joined.numberOf(mesh.GetFaceDescriptor(mesh[si].GetIndex()).SurfNr()));
    if (crossing.empty())
        return {};
    return QString(": the triangles of %1 %2 pass through each other, where the part is thinner than they are "
                   "wide; a smaller size there (refine, regions) or elements through thin walls (throughWall) keeps "
                   "them apart")
        .arg(crossing.size() == 1 ? "face" : "faces", list(crossing));
}

gf::core::FaceSignature signatureOf(const TopoDS_Face &face);

Joined join(const TopoDS_Shape &shape, const QString &file)
{
    Joined joined;
    std::vector<TopoDS_Shape> inputs;
    for (TopExp_Explorer e(shape, TopAbs_SOLID); e.More(); e.Next())
        inputs.push_back(e.Current());
    if (inputs.size() < 2) {
        joined.shape = shape;
        TopExp::MapShapes(shape, TopAbs_SOLID, joined.solids);
        joined.origin.assign(joined.solids.Extent(), 1);
        return joined;
    }
    BOPAlgo_Builder builder;
    for (const TopoDS_Shape &solid : inputs)
        builder.AddArgument(solid);
    builder.Perform();
    if (builder.HasErrors()) {
        joined.error = QString("OpenCASCADE could not join the solids of %1").arg(file);
        return joined;
    }
    joined.shape = builder.Shape();
    TopExp::MapShapes(joined.shape, TopAbs_SOLID, joined.solids);
    joined.origin.assign(joined.solids.Extent(), 0);
    for (size_t i = 0; i < inputs.size(); ++i) {
        std::vector<int> became;
        const TopTools_ListOfShape &modified = builder.Modified(inputs[i]);
        if (modified.IsEmpty())
            became.push_back(joined.solids.FindIndex(inputs[i]));
        for (const TopoDS_Shape &m : modified)
            became.push_back(joined.solids.FindIndex(m));
        for (int index : became) {
            if (index < 1) {
                joined.error = QString("OpenCASCADE lost solid %1 of %2 while joining").arg(i + 1).arg(file);
                return joined;
            }
            int &from = joined.origin[index - 1];
            if (from != 0) {
                joined.error = QString("solids %1 and %2 of %3 overlap; touching solids are "
                                       "joined, overlapping ones are a fault in the geometry")
                                   .arg(from).arg(i + 1).arg(file);
                return joined;
            }
            from = static_cast<int>(i + 1);
        }
    }
    TopTools_IndexedDataMapOfShapeListOfShape owners;
    TopExp::MapShapesAndAncestors(joined.shape, TopAbs_FACE, TopAbs_SOLID, owners);
    for (int f = 1; f <= owners.Extent(); ++f)
        joined.sharedFaces += owners(f).Extent() > 1 ? 1 : 0;
    // Solids a hair apart: meant to touch, most often, and two parts to a
    // solver (13 of a thousand made shafts, 2026-12-24, by a rounded
    // coordinate). OpenCASCADE joins only what touches.
    std::vector<Bnd_Box> boxes(inputs.size());
    Bnd_Box whole;
    for (size_t i = 0; i < inputs.size(); ++i) {
        BRepBndLib::Add(inputs[i], boxes[i]);
        whole.Add(boxes[i]);
    }
    const double hair = 1e-4 * std::sqrt(whole.SquareExtent());
    for (size_t i = 0; i < inputs.size(); ++i)
        for (size_t j = i + 1; j < inputs.size(); ++j) {
            if (boxes[i].Distance(boxes[j]) > hair)
                continue;
            BRepExtrema_DistShapeShape between(inputs[i], inputs[j]);
            if (between.IsDone() && between.Value() > 1e-7 && between.Value() < hair)
                joined.nearly << QString("not joined: solids %1 and %2 are %3 apart and do not touch, so nothing holds "
                                         "them together; if they are meant to, close the gap in the geometry")
                                     .arg(i + 1)
                                     .arg(j + 1)
                                     .arg(QString::number(between.Value(), 'g', 3));
        }
    return joined;
}

} // namespace

QJsonObject mesherWho()
{
    QJsonObject who = gf::core::gridforgeWho();
    who["engine"] = engine();
    return who;
}

QJsonObject stepWho(const gf::core::StudyStep &step, const gf::core::ToolkitSet &toolkits, QString *error,
                    const gf::core::ToolkitStage **stage)
{
    if (stage)
        *stage = nullptr;
    if (step.kind == "mesh" && step.by == "gridforge")
        return mesherWho();
    if (step.kind == "compare")
        return gf::core::gridforgeWho();
    const gf::core::Toolkit *toolkit = toolkits.find(step.by);
    const QString kind = step.parameters["kind"].toString();
    const gf::core::ToolkitStage *offered = nullptr;
    // The stage in the toolkit's own list (offered points into it).
    if (toolkit)
        for (const gf::core::ToolkitStage &st : toolkit->stages)
            if (!offered && st.stage == step.kind && (kind.isEmpty() || st.kinds.contains(kind)))
                offered = &st;
    if (!toolkit || !offered) {
        QStringList found;
        for (const gf::core::Toolkit &t : toolkits.toolkits)
            found << t.id;
        if (error)
            *error = !toolkit ? QString("no toolkit \"%1\" (found: %2)").arg(step.by, found.join(", "))
                              : QString("%1 has no %2 stage%3").arg(toolkit->name, step.kind,
                                                                    kind.isEmpty() ? QString() : " for " + kind);
        return {};
    }
    if (toolkit->held) {
        if (error)
            *error = gf::core::heldWords(*toolkit);
        return {};
    }
    if (stage)
        *stage = offered;
    return gf::core::toolkitWho(*toolkit);
}

QString engine()
{
    return QString("Netgen %1 (github.com/katalystnord/netgen at %2)")
        .arg(GF_NETGEN_VERSION, GF_NETGEN_COMMIT);
}

// A face's kind of surface, in words for study.json: OpenCASCADE's own
// kinds (GeomAbs_SurfaceType), as "plane", "cylinder", ...
static const char *surfaceKind(GeomAbs_SurfaceType t)
{
    switch (t) {
    case GeomAbs_Plane: return "plane";
    case GeomAbs_Cylinder: return "cylinder";
    case GeomAbs_Cone: return "cone";
    case GeomAbs_Sphere: return "sphere";
    case GeomAbs_Torus: return "torus";
    case GeomAbs_BezierSurface: return "Bezier surface";
    case GeomAbs_BSplineSurface: return "B-spline surface";
    case GeomAbs_SurfaceOfRevolution: return "surface of revolution";
    case GeomAbs_SurfaceOfExtrusion: return "surface of extrusion";
    case GeomAbs_OffsetSurface: return "offset surface";
    default: return "other";
    }
}

// The walls of a shape: how thick the wall behind each face is, and, for
// the thin ones, points across the face where the mesh is to be finer.
struct Walls {
    std::vector<double> thickness;  // per face of the map, 0 where no line met another face
    std::vector<std::pair<gp_Pnt, double>> finer;  // a point and its largest element
    std::vector<double> thin;  // the thin faces' thicknesses, for the provenance
    std::vector<int> thinFaces;  // and their numbers in the map
    std::vector<std::pair<int, double>> faceSize;  // each face made finer, and its size
};

// How thick the wall behind each face is: from points across the face, a
// line into the solid along the face's inward normal, to the first other
// face it meets; the shortest such. For a thin wall, the distance to the
// face opposite; for the rim of a wall, its height. The points are the
// centres of a coarse triangulation of the face, so a narrow face (a rim
// around a hole) is sampled as well as a wide one; the triangulation is
// taken off again after, so Netgen's own sizing of curved faces starts
// from the shape as it was.
//
// A face whose wall is thinner than throughWall + 1 largest elements gets
// points across it, no further apart than its thickness over throughWall
// + 1, each asking for that size there. Not over throughWall: a
// tetrahedron of edge t / 2 still spans a wall t thick, and Netgen makes
// it (a plate 1.5 mm thick meshed at 0.75 throughout: 5 interior nodes; at
// 0.5, 1028; measured 2026-11-18). Netgen takes a face's own size only
// along its edges (occgenmesh.cpp, "elements per edge"): in the middle of
// a plate 1.5 mm thick, 5 mm from an edge, the size grew back past the
// thickness, and one tetrahedron spanned it (seen 2026-11-18).
// The squares of its own size a thin wall's face may hold and still be cut
// evenly: twice as many triangles or so. A judgement: seconds, not minutes.
constexpr double kEvenFaceMost = 20000;

static Walls measureWalls(const TopoDS_Shape &shape, const TopTools_IndexedMapOfShape &faces, double maxSize,
                          int throughWall, double finer, const std::map<int, double> &faceSizes)
{
    Walls out;
    out.thickness.assign(faces.Extent(), 0);
    Bnd_Box box;
    BRepBndLib::Add(shape, box);
    const double size = std::sqrt(box.SquareExtent());
    // A power of ten near a millionth of the size, so the grid itself is
    // the same number on every machine.
    const double grid = std::pow(10.0, std::floor(std::log10(1e-6 * size)));
    BRepMesh_IncrementalMesh coarse(shape, 0.01 * size, false, 0.5, false);
    IntCurvesFace_ShapeIntersector cast;
    cast.Load(shape, 1e-7);
    TopTools_IndexedDataMapOfShapeListOfShape facesAt;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, facesAt);
    for (int f = 1; f <= faces.Extent(); ++f) {
        const TopoDS_Face face = TopoDS::Face(faces(f));
        TopLoc_Location where;
        const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, where);
        if (tri.IsNull() || !tri->HasUVNodes())
            continue;
        BRepAdaptor_Surface surface(face);
        double nearest = 0;
        // Faces that share an edge with this one come as near it as one
        // likes there: a wedge, not a wall. What is met on them counts by
        // its middle value over the face, not its least, and only if it is
        // met from most of the face (a blade, two faces edge to edge).
        TopTools_IndexedMapOfShape beside;
        for (TopExp_Explorer e(face, TopAbs_EDGE); e.More(); e.Next())
            for (TopTools_ListIteratorOfListOfShape n(facesAt.FindFromKey(e.Current())); n.More(); n.Next())
                if (!n.Value().IsSame(face))
                    beside.Add(n.Value());
        std::vector<std::pair<double, double>> wedge;  // the distance, and the area it is met from
        double seen = 0;                               // the area looked from
        struct Piece {
            double thickness, area;  // 0: no wall met there
        };
        std::vector<Piece> pieces(size_t(tri->NbTriangles()), Piece{0, 0});
        for (int t = 1; t <= tri->NbTriangles(); ++t) {
            int a, b, c;
            tri->Triangle(t).Get(a, b, c);
            const gp_XY uv = (tri->UVNode(a).XY() + tri->UVNode(b).XY() + tri->UVNode(c).XY()) / 3;
            BRepLProp_SLProps props(surface, uv.X(), uv.Y(), 1, 1e-9);
            if (!props.IsNormalDefined())
                continue;
            gp_Dir inward = props.Normal();
            if (face.Orientation() != TopAbs_REVERSED)
                inward.Reverse();
            // From a hair inside the face, so the face itself is not met.
            const gp_Pnt at = props.Value().Translated(gp_Vec(inward) * 1e-6);
            cast.Perform(gp_Lin(at, inward), 0, 1e30);
            if (!cast.IsDone())
                continue;
            double first = 0;
            bool across = false;
            for (int k = 1; k <= cast.NbPnt(); ++k) {
                const double d = cast.WParameter(k) + 1e-6;
                if (cast.WParameter(k) > 1e-9 && (first == 0 || d < first)) {
                    first = d;
                    across = !beside.Contains(cast.Face(k));
                }
            }
            const gp_Vec ab(tri->Node(a), tri->Node(b)), ac(tri->Node(a), tri->Node(c));
            const double area = ab.Crossed(ac).Magnitude() / 2;
            seen += area;
            if (first > 0 && !across)
                wedge.push_back({first, area});
            else if (first > 0) {
                pieces[size_t(t - 1)] = {first, area};
                if (nearest == 0 || first < nearest)
                    nearest = first;
            }
        }
        std::sort(wedge.begin(), wedge.end());
        double met = 0, below = 0;
        for (const auto &[d, area] : wedge)
            met += area;
        if (met > 0.5 * seen)
            for (const auto &[d, area] : wedge)
                if ((below += area) >= met / 2) {
                    nearest = nearest > 0 ? std::min(nearest, d) : d;
                    break;
                }
        // Rounded to nine figures: the triangulation and the lines cast
        // through it differ in their last bits between processors (GitHub's
        // Xeon against a Ryzen, 2026-11-18, the first stage of the
        // trace to part), and so did the meshes they sized.
        nearest = nearest > 0 ? QString::number(nearest, 'g', 9).toDouble() : 0;
        out.thickness[f - 1] = nearest;
        const double h = nearest / (throughWall + 1) / finer;
        // A wall: at least four times as wide (the root of the face's
        // area) as it is thick. Not a part merely small for the element
        // size (a 10 mm box at 5: its sides are 24 mm wide), nor the
        // narrow side of a plate (20 x 1.5 mm, 10 from the side opposite).
        // Four is a judgement, not a measurement: where plate theory
        // starts to hold, a span of a few thicknesses.
        GProp_GProps area;
        BRepGProp::SurfaceProperties(face, area);
        const bool thin =
            !(throughWall <= 0 || nearest <= 0 || h >= maxSize / finer || 4 * nearest > std::sqrt(area.Mass()));
        // Thin in one place and thick in most, and so large that cut all over for its thinnest
        // spot it would never be done (the outside of FreeCAD's engine block, one face all the
        // way round it and thin beside the bolt holes: no mesh in ten minutes, seen
        // 2026-12-26): each piece has its own thickness. A smaller face is still cut evenly:
        // a hole near an edge is fine all the way round, as its stress wants it.
        const bool uneven = thin && area.Mass() > kEvenFaceMost * h * h && [&] {
            double walled = 0, thick = 0;
            for (const Piece &p : pieces)
                walled += p.area, thick += p.thickness > 1.25 * nearest ? p.area : 0;
            return thick > walled / 2;
        }();
        // A size asked for the face (a group's "refine"), over finer as
        // every other size.
        const auto asked = faceSizes.find(f);
        const double wanted = std::min(thin ? h : INFINITY, asked != faceSizes.end() ? asked->second / finer : INFINITY);
        if (!(wanted < maxSize / finer))
            continue;
        if (thin) {
            out.thin.push_back(nearest);
            out.thinFaces.push_back(f);
        }
        // Uneven, the face as a whole is asked for no more than the caller asks.
        const double whole = uneven ? (asked != faceSizes.end() ? asked->second / finer : INFINITY) : wanted;
        if (whole < maxSize / finer)
            out.faceSize.push_back({f, whole});
        // Each triangle cut into k x k, k from its longest side, the
        // points put on the face's own surface through their parameters.
        // A sliver, as a long pipe's are (its whole length, and a few mm
        // wide), is cut along and across by itself: k x k put 70 million
        // points on a meter of 21 mm pipe, and took 20 GB (review 2026-12-26).
        // Only where k x k is too many: every other mesh stays as it was.
        for (int t = 1; t <= tri->NbTriangles(); ++t) {
            int a, b, c;
            tri->Triangle(t).Get(a, b, c);
            const gp_Pnt pa = tri->Node(a), pb = tri->Node(b), pc = tri->Node(c);
            const double longest = std::max({pa.Distance(pb), pb.Distance(pc), pc.Distance(pa)});
            double here = wanted;
            if (uneven) {
                const double t0 = QString::number(pieces[size_t(t - 1)].thickness, 'g', 9).toDouble();
                here = std::min(thin && t0 > 0 ? t0 / (throughWall + 1) / finer : INFINITY, whole);
                if (!(here < maxSize / finer))
                    continue;
            }
            const int k = std::max(1, static_cast<int>(std::ceil(longest / here)));
            const gp_XY ua = tri->UVNode(a).XY(), ub = tri->UVNode(b).XY(), uc = tri->UVNode(c).XY();
            auto put = [&](const gp_XY &uv) {
                // On a grid of a millionth of the shape's size, for
                // the same reason as the thickness.
                const gp_Pnt p = surface.Value(uv.X(), uv.Y());
                auto snap = [&](double x) { return std::round(x / grid) * grid; };
                out.finer.push_back({gp_Pnt(snap(p.X()), snap(p.Y()), snap(p.Z())), here});
            };
            const double shortest = std::min({pa.Distance(pb), pb.Distance(pc), pc.Distance(pa)});
            if (shortest < longest / 4 && double(k) * k / 2 > kEvenFaceMost) {
                // Rows from the sharp corner to the short side, each cut by
                // its own width.
                gp_XY tip = ua, left = ub, right = uc;
                if (pc.Distance(pa) == shortest)
                    tip = ub, left = uc, right = ua;
                else if (pa.Distance(pb) == shortest)
                    tip = uc, left = ua, right = ub;
                for (int i = 0; i <= k; ++i) {
                    const double s = double(i) / k;
                    const int across = i == 0 ? 0 : std::max(1, int(std::ceil(s * shortest / here)));
                    for (int j = 0; j <= across; ++j)
                        put(tip + ((left - tip) * (1 - double(j) / std::max(1, across)) + (right - tip) * (double(j) / std::max(1, across))) * s);
                }
                continue;
            }
            for (int i = 0; i <= k; ++i)
                for (int j = 0; i + j <= k; ++j)
                    put(ua + (ub - ua) * (double(i) / k) + (uc - ua) * (double(j) / k));
        }
    }
    BRepTools::Clean(shape);
    return out;
}

// Curved edges running close to another edge of the same face, as round the
// narrow ring of a shaft's shoulder. Netgen cuts each edge into straight
// pieces by itself, and a piece as long as the largest element cuts across
// the ring to the edge beside it: such a face could not be covered with
// triangles (a shoulder of 0.1 mm on a 21 mm shaft, at 8, 6 and 4 mm, seen
// 2026-12-24). A chord of length h leaves an arc of radius R by h^2 / 8R; a
// quarter of the way across the gap g is h = sqrt(2 R g). Not the gap itself,
// as Netgen's own "close edges" has it: elements 0.1 mm wide all the way
// round, where 1.4 will do.
struct Narrow {
    std::vector<std::pair<gp_Pnt, double>> finer;  // a point and its largest element
    std::set<int> faces;                           // in the map
    double gap = INFINITY, size = INFINITY;        // the least of each
};

static Narrow measureNarrow(const TopTools_IndexedMapOfShape &faces, double maxSize, double size)
{
    Narrow out;
    const double grid = std::pow(10.0, std::floor(std::log10(1e-6 * size)));  // as measureWalls
    for (int f = 1; f <= faces.Extent(); ++f) {
        TopTools_IndexedMapOfShape edges;
        TopExp::MapShapes(faces(f), TopAbs_EDGE, edges);
        struct Side {
            TopoDS_Edge edge;
            TopoDS_Vertex first, last;
            Bnd_Box box;
        };
        std::vector<Side> sides;
        for (int k = 1; k <= edges.Extent(); ++k) {
            Side s{TopoDS::Edge(edges(k)), {}, {}, {}};
            if (BRep_Tool::Degenerated(s.edge))
                continue;
            TopExp::Vertices(s.edge, s.first, s.last);
            BRepBndLib::Add(s.edge, s.box);
            sides.push_back(s);
        }
        for (const Side &s : sides) {
            BRepAdaptor_Curve curve(s.edge);
            if (curve.GetType() == GeomAbs_Line)
                continue;
            // The size wanted at points along the edge; INFINITY where
            // nothing is near.
            constexpr int Samples = 64;
            const double from = curve.FirstParameter(), to = curve.LastParameter();
            std::vector<double> wanted(Samples + 1, INFINITY);
            bool any = false;
            for (int i = 0; i <= Samples; ++i) {
                BRepLProp_CLProps at(curve, from + (to - from) * i / Samples, 2, 1e-9);
                if (!at.IsTangentDefined() || at.Curvature() * size < 1e-6)
                    continue;
                const double radius = 1 / at.Curvature();
                // Netgen's own size on a curve, half its radius, or the
                // largest: a gap that leaves room for its chords is let be.
                const double usual = std::min(maxSize, radius / 2), clear = usual * usual / (2 * radius);
                double gap = INFINITY;
                for (const Side &o : sides) {
                    // Edges that meet come as near each other as one likes.
                    if (o.edge.IsSame(s.edge) || o.first.IsSame(s.first) || o.first.IsSame(s.last)
                        || o.last.IsSame(s.first) || o.last.IsSame(s.last))
                        continue;
                    Bnd_Box here;
                    here.Add(at.Value());
                    if (o.box.Distance(here) >= std::min(gap, clear))
                        continue;
                    BRepExtrema_DistShapeShape across(BRepBuilderAPI_MakeVertex(at.Value()), o.edge);
                    if (across.IsDone() && across.Value() > 1e-7)
                        gap = std::min(gap, across.Value());
                }
                if (gap >= clear)
                    continue;
                // Nine figures, as a wall's thickness.
                wanted[size_t(i)] = QString::number(std::sqrt(2 * radius * gap), 'g', 9).toDouble();
                out.gap = std::min(out.gap, gap);
                any = true;
            }
            if (!any)
                continue;
            out.faces.insert(f);
            // Points no further apart than the size they ask for, or the
            // size grows back between them.
            const double length = GCPnts_AbscissaPoint::Length(curve);
            for (int i = 0; i < Samples; ++i) {
                const double h = std::min(wanted[size_t(i)], wanted[size_t(i) + 1]);
                if (std::isinf(h))
                    continue;
                out.size = std::min(out.size, h);
                const int pieces = std::max(1, int(std::ceil(length / Samples / h)));
                for (int k = 0; k <= pieces; ++k) {
                    const gp_Pnt p = curve.Value(from + (to - from) * (i + double(k) / pieces) / Samples);
                    auto snap = [&](double x) { return std::round(x / grid) * grid; };
                    out.finer.push_back({gp_Pnt(snap(p.X()), snap(p.Y()), snap(p.Z())), h});
                }
            }
        }
    }
    return out;
}

// Where a shape's surface is open: its edges that border one face only,
// and the faces (numbered in `faces`, from 1) they belong to. A seam (a
// cylinder's, where the face meets itself) and a degenerate edge (a
// cone's tip) border one face and are no gap.
struct Openings {
    int edges = 0;
    std::set<int> faces;
};

static Openings openings(const TopoDS_Shape &shape, const TopTools_IndexedMapOfShape &faces)
{
    Openings open;
    TopTools_IndexedDataMapOfShapeListOfShape owners;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, owners);
    for (int e = 1; e <= owners.Extent(); ++e) {
        const TopoDS_Edge edge = TopoDS::Edge(owners.FindKey(e));
        if (BRep_Tool::Degenerated(edge))
            continue;
        TopTools_IndexedMapOfShape distinct;
        for (const TopoDS_Shape &f : owners(e))
            distinct.Add(f);
        if (distinct.Extent() != 1 || BRep_Tool::IsClosed(edge, TopoDS::Face(distinct(1))))
            continue;
        ++open.edges;
        open.faces.insert(faces.FindIndex(distinct(1)));
    }
    return open;
}

// The geometry at `path`, a STEP (every root of it as one shape) or
// OpenCASCADE's own .brep, as FreeCAD's exportBrep writes it
// (docs/specs/groups-v1.md; no units in it: millimetres, FreeCAD's).
// Netgen's LoadOCC_STEP is not used: it keeps only the first root of a
// STEP, and a file with a root per body lost the rest without a word
// (2026-11-18); it also read names, colours and Netgen's own stored mesh
// sizes, which would have changed the mesh unseen. Null, with *why, if
// the file cannot be read.
//
// OpenCASCADE 7.9.2 takes a damaged file on trust: it follows a STEP
// reference that is not there (a segmentation fault), and what it throws is
// a Standard_Failure, no std::exception. So what its own reader could not
// read is looked at before the shapes are made (brokenStep), the shape
// before it is used (brokenShape), and the exception is caught here and in
// this file's public functions (guarded).
static QString failureWords(const Standard_Failure &f)
{
    const QString said = QString::fromUtf8(f.GetMessageString()).trimmed();
    return QString("OpenCASCADE: %1").arg(said.isEmpty() ? QString::fromUtf8(f.DynamicType()->Name()) : said);
}

// `work`'s result; an OpenCASCADE exception made *error, and a T{}.
template <typename T, typename Work>
static T guarded(const QString &path, QString *error, Work work)
{
    try {
        return work();
    } catch (const Standard_Failure &f) {
        if (error)
            *error = QString("%1 could not be used: %2").arg(QFileInfo(path).fileName(), failureWords(f));
    }
    return T{};
}

// The first entity of the geometry or the shape (StepGeom_, StepShape_)
// that the reader could not read whole, in words; empty when none. Others
// (names, colors, dimensions) are not used, and do not stop a file.
static QString brokenStep(const Handle(Interface_InterfaceModel) &model)
{
    for (int i = 1; !model.IsNull() && i <= model->NbEntities(); ++i) {
        const Handle(Standard_Transient) entity = model->Value(i);
        const Handle(TCollection_HAsciiString) label = model->StringLabel(entity);
        const QString line = label.IsNull() ? QString::number(i) : QString::fromUtf8(label->ToCString());
        if (const Handle(Interface_ReportEntity) report = model->ReportEntity(i);
            !report.IsNull() && report->Check()->NbFails() > 0) {
            const Handle(Standard_Transient) concerned = report->Concerned();
            const QString type = concerned.IsNull() ? QString() : QString::fromUtf8(concerned->DynamicType()->Name());
            if (type.startsWith("StepGeom_") || type.startsWith("StepShape_"))
                return QString("%1 (%2): %3").arg(line, type.section('_', 1), QString::fromUtf8(report->Check()->CFail(1)));
        }
        // A curve on a surface whose curve is something else: not said by the
        // reader, and followed all the same.
        if (const Handle(StepGeom_Pcurve) curve = Handle(StepGeom_Pcurve)::DownCast(entity); !curve.IsNull()) {
            const Handle(StepRepr_DefinitionalRepresentation) at = curve->ReferenceToCurve();
            if (at.IsNull() || at->Items().IsNull() || at->NbItems() < 1
                || Handle(StepGeom_Curve)::DownCast(at->ItemsValue(1)).IsNull())
                return QString("%1 (Pcurve): its curve is not one").arg(line);
        }
    }
    return {};
}

// What in a shape no mesher can use; empty when nothing.
static QString brokenShape(const TopoDS_Shape &shape)
{
    TopTools_IndexedMapOfShape edges;
    TopExp::MapShapes(shape, TopAbs_EDGE, edges);
    for (int e = 1; e <= edges.Extent(); ++e) {
        const TopoDS_Edge edge = TopoDS::Edge(edges(e));
        double from, to;
        if (!BRep_Tool::Degenerated(edge) && BRep_Tool::Curve(edge, from, to).IsNull())
            return QString("edge %1 has no curve").arg(e);
    }
    for (TopExp_Explorer v(shape, TopAbs_VERTEX); v.More(); v.Next()) {
        const gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(v.Current()));
        for (const double x : {p.X(), p.Y(), p.Z()})
            if (!(std::abs(x) < Precision::Infinite() / 10))
                return QString("a corner is at %1, no place a part can be").arg(x);
    }
    return {};
}

static TopoDS_Shape readGeometry(const QString &path, QString *why)
{
    return guarded<TopoDS_Shape>(path, why, [&] {
    const QString file = QFileInfo(path).fileName();
    TopoDS_Shape shape;
    if (QFileInfo(path).suffix().compare("brep", Qt::CaseInsensitive) == 0
        || QFileInfo(path).suffix().compare("brp", Qt::CaseInsensitive) == 0) {
        BRep_Builder builder;
        if (!BRepTools::Read(shape, path.toUtf8().constData(), builder) || shape.IsNull())
            *why = QString("%1 could not be read as BREP").arg(file);
        else if (const QString broken = brokenShape(shape); !broken.isEmpty())
            *why = QString("%1 is damaged: %2").arg(file, broken);
        return shape;
    }
    STEPControl_Reader reader;
    if (reader.ReadFile(path.toUtf8().constData()) != IFSelect_RetDone) {
        *why = QString("%1 could not be read as STEP").arg(file);
        return shape;
    }
    if (const QString broken = brokenStep(reader.WS()->Model()); !broken.isEmpty()) {
        *why = QString("%1 is damaged: %2").arg(file, broken);
        return shape;
    }
    reader.TransferRoots();
    shape = reader.OneShape();
    if (const QString broken = shape.IsNull() ? QString() : brokenShape(shape); !broken.isEmpty())
        *why = QString("%1 is damaged: %2").arg(file, broken);
    return shape;
    });
}

static double suggestedSizeOf(const QString &path, QString *error)
{
    QString why;
    const TopoDS_Shape shape = QFileInfo(path).isFile() ? readGeometry(path, &why) : TopoDS_Shape();
    if (why.isEmpty() && shape.IsNull())
        why = QString("no geometry at %1").arg(path);
    if (!why.isEmpty()) {
        if (error)
            *error = why;
        return 0;
    }
    Bnd_Box box;
    BRepBndLib::Add(shape, box);
    const double raw = std::sqrt(box.SquareExtent()) / 25 * (1 + 1e-9);
    const double power = std::pow(10.0, std::floor(std::log10(raw)));
    const double m = raw / power;
    if (error)
        error->clear();
    return (m >= 5 ? 5 : m >= 2 ? 2 : 1) * power;
}

double suggestedSize(const QString &path, QString *error)
{
    return guarded<double>(path, error, [&] { return suggestedSizeOf(path, error); });
}

Recipe recipeFrom(const QJsonObject &parameters)
{
    Recipe r;
    const QJsonObject layers = parameters["layers"].toObject();
    for (const QJsonValue &w : layers["walls"].toArray())
        r.layers.walls.push_back(w.toInt());
    r.layers.layers = layers["count"].toInt(r.layers.layers);
    r.layers.firstThickness = layers["firstThickness"].toDouble(r.layers.firstThickness);
    r.layers.growth = layers["growth"].toDouble(r.layers.growth);
    r.maxSize = parameters["maxSize"].toDouble();
    if (parameters.contains("film")) {
        const QJsonObject film = parameters["film"].toObject();
        r.film = FilmRecipe{};
        r.film->from = film["from"].toInt();
        r.film->thickness = film["thickness"].toDouble();
        r.film->surface = film["surface"].toString(r.film->surface);
        r.film->uneven = film["uneven"].toDouble();
        for (const QJsonValue &v : film["layers"].toArray())
            r.film->layers.push_back({v.toObject()["thickness"].toDouble(), v.toObject()["elements"].toInt(1)});
        r.order = 2;  // a film's, unless said otherwise
    }
    r.order = parameters["order"].toInt(r.order);
    r.throughWall = parameters["throughWall"].toInt(r.throughWall);
    r.finer = parameters["finer"].toDouble(r.finer);
    r.apart = parameters["apart"].toBool(r.apart);
    r.elements = parameters["elements"].toString(r.elements);
    r.hexCore = parameters["hexCore"].toDouble(r.hexCore);
    r.hexCoreRoom = parameters["hexCoreRoom"].toDouble(r.hexCoreRoom);
    for (const QJsonValue &pair : parameters["faceSizes"].toArray())
        r.faceSizes[pair.toArray().at(0).toInt()] = pair.toArray().at(1).toDouble();
    for (const QJsonValue &pair : parameters["solidSizes"].toArray())
        r.solidSizes[pair.toArray().at(0).toInt()] = pair.toArray().at(1).toDouble();
    r.sizeFrom = parameters["sizeFrom"].toString(r.sizeFrom);
    r.targetError = parameters["targetError"].toDouble(r.targetError);
    r.sizeFromScale = parameters["sizeFromScale"].toDouble(r.sizeFromScale);
    for (const QJsonValue &v : parameters["regions"].toArray()) {
        const QJsonObject o = v.toObject();
        SizeRegion region;
        region.shape = o.contains("ball") ? "ball" : "box";
        for (const QJsonValue &x : o.value(region.shape).toArray())
            region.at.push_back(x.toDouble());
        region.size = o.value("size").toDouble();
        r.regions.push_back(region);
    }
    for (const QJsonValue &x : parameters["around"].toArray())
        r.around.push_back(x.toDouble());
    const QJsonObject inside = parameters["inside"].toObject();
    r.insideWet = inside["wet"].toInt();
    for (const QJsonValue &f : inside["openings"].toArray())
        r.insideOpenings.push_back(f.toInt());
    return r;
}

double sizeAt(const std::vector<SizeRegion> &regions, double finer, double grading, const std::array<double, 3> &p)
{
    double h = std::numeric_limits<double>::infinity();
    for (const SizeRegion &r : regions) {
        double d = 0;
        if (r.shape == "ball" && r.at.size() == 4) {
            d = std::max(0.0, std::hypot(p[0] - r.at[0], p[1] - r.at[1], p[2] - r.at[2]) - r.at[3]);
        } else if (r.shape == "box" && r.at.size() == 6) {
            double d2 = 0;
            for (int k = 0; k < 3; ++k) {
                const double out = std::max({r.at[k] - p[k], 0.0, p[k] - r.at[k + 3]});
                d2 += out * out;
            }
            d = std::sqrt(d2);
        } else {
            continue;
        }
        h = std::min(h, r.size / finer + grading * d);
    }
    return h;
}

QString describe(const SizeRegion &region, double finer)
{
    auto n = [](double x) { return QString::number(x, 'g', 6); };
    const std::vector<double> &a = region.at;
    const QString size = n(region.size / finer);
    if (region.shape == "ball" && a.size() == 4)
        return QString("a ball at (%1, %2, %3) of radius %4 at %5").arg(n(a[0]), n(a[1]), n(a[2]), n(a[3]), size);
    if (region.shape == "box" && a.size() == 6)
        return QString("a box from (%1, %2, %3) to (%4, %5, %6) at %7")
            .arg(n(a[0]), n(a[1]), n(a[2]), n(a[3]), n(a[4]), n(a[5]), size);
    return QString("a %1 of %2 numbers at %3").arg(region.shape).arg(a.size()).arg(size);
}

QJsonObject recipeJson(const Recipe &recipe)
{
    QJsonObject o{{"maxSize", recipe.maxSize}, {"order", recipe.order}, {"throughWall", recipe.throughWall}};
    if (recipe.finer != 1)
        o["finer"] = recipe.finer;
    if (recipe.apart)
        o["apart"] = true;
    if (recipe.elements != "tetrahedra")
        o["elements"] = recipe.elements;
    if (!recipe.faceSizes.empty()) {
        QJsonArray sizes;
        for (const auto &[f, h] : recipe.faceSizes)
            sizes.append(QJsonArray{f, h});
        o["faceSizes"] = sizes;
    }
    if (!recipe.solidSizes.empty()) {
        QJsonArray sizes;
        for (const auto &[s, h] : recipe.solidSizes)
            sizes.append(QJsonArray{s, h});
        o["solidSizes"] = sizes;
    }
    if (!recipe.sizeFrom.isEmpty()) {
        o["sizeFrom"] = recipe.sizeFrom;
        o["targetError"] = recipe.targetError;
        if (recipe.sizeFromScale != 1)
            o["sizeFromScale"] = recipe.sizeFromScale;
    }
    if (!recipe.regions.empty()) {
        QJsonArray regions;
        for (const SizeRegion &region : recipe.regions) {
            QJsonArray at;
            for (double x : region.at)
                at.append(x);
            regions.append(QJsonObject{{region.shape, at}, {"size", region.size}});
        }
        o["regions"] = regions;
    }
    if (recipe.hexCore > 0)
        o["hexCore"] = recipe.hexCore;
    if (recipe.hexCoreRoom > 0)
        o["hexCoreRoom"] = recipe.hexCoreRoom;
    if (recipe.film) {
        QJsonObject film;
        QJsonArray layers;
        for (const FilmLayer &l : recipe.film->layers) {
            QJsonObject one{{"elements", l.elements}};
            if (l.thickness > 0)
                one["thickness"] = l.thickness;
            layers.append(one);
        }
        if (!layers.isEmpty())
            film["layers"] = layers;
        if (recipe.film->from > 0)
            film["from"] = recipe.film->from;
        if (recipe.film->thickness > 0) {
            film["thickness"] = recipe.film->thickness;
            film["surface"] = recipe.film->surface;
        }
        if (recipe.film->uneven > 0)
            film["uneven"] = recipe.film->uneven;
        o["film"] = film;
    }
    if (!recipe.around.empty()) {
        QJsonArray around;
        for (double x : recipe.around)
            around.append(x);
        o["around"] = around;
    }
    if (recipe.insideWet != 0) {
        QJsonArray openings;
        for (int f : recipe.insideOpenings)
            openings.append(f);
        o["inside"] = QJsonObject{{"wet", recipe.insideWet}, {"openings", openings}};
    }
    return o;
}

namespace {

gf::core::FaceSignature signatureOf(const TopoDS_Face &face)
{
    GProp_GProps props;
    BRepGProp::SurfaceProperties(face, props);
    const gp_Pnt c = props.CentreOfMass();
    return {surfaceKind(BRepAdaptor_Surface(face).GetType()), props.Mass(), {c.X(), c.Y(), c.Z()}};
}

// The fluid round a part that reaches the box's sides (a car on the road,
// half a model on its symmetry plane) or through them: the part cut out of
// the box by OpenCASCADE, whose history says what each face became. The
// part's faces keep their numbers, the box's sides follow; one with no
// fluid on it (a block's underside, on the ground) has a number and no
// face. `extent` is the part's, `sides` the box's, x0, x1, y0, y1, z0, z1.
Joined fluidCut(const Joined &part, const TopoDS_Shape &box, const std::array<TopoDS_Shape, 6> &sides,
                const std::vector<double> &around, const double (&lo)[3], const double (&hi)[3], const QString &file)
{
    Joined out;
    auto fail = [&](const QString &why) {
        out.error = QString("the fluid around %1: %2").arg(file, why);
        return out;
    };
    for (int a = 0; a < 3; ++a)
        if (hi[a] <= around[size_t(a)] || lo[a] >= around[size_t(a + 3)])
            return fail(QString("the part does not reach into the box (in %1 it runs from %2 to %3 and the box from "
                                "%4 to %5)").arg(QString("xyz"[a])).arg(lo[a]).arg(hi[a]).arg(around[size_t(a)])
                            .arg(around[size_t(a + 3)]));
    TopTools_ListOfShape from, taken;
    from.Append(box);
    for (int k = 1; k <= part.solids.Extent(); ++k)
        taken.Append(part.solids(k));
    BRepAlgoAPI_Cut cut;
    cut.SetArguments(from);
    cut.SetTools(taken);
    cut.SetNonDestructive(true);  // the part's own faces are measured after
    cut.Build();
    if (!cut.IsDone() || cut.HasErrors())
        return fail("OpenCASCADE could not cut the part out of the box");
    TopExp::MapShapes(cut.Shape(), TopAbs_SOLID, out.solids);
    if (out.solids.Extent() == 0)
        return fail("the part fills the box; there is no fluid");
    // A cavity closed inside the part comes out as a space of its own, on
    // none of the box's sides: no fluid gets there.
    if (out.solids.Extent() > 1) {
        TopTools_IndexedMapOfShape open;
        for (int k = 1; k <= out.solids.Extent(); ++k) {
            Bnd_Box extent;
            BRepBndLib::AddOptimal(out.solids(k), extent, false, false);
            double at[6];
            extent.Get(at[0], at[1], at[2], at[3], at[4], at[5]);
            bool touches = false;
            for (size_t a = 0; a < 6; ++a)
                touches = touches || std::abs(at[a] - around[a]) <= 1e-6 * (around[a % 3 + 3] - around[a % 3]);
            if (touches)
                open.Add(out.solids(k));
        }
        out.solids = open;
    }
    if (out.solids.Extent() > 1)
        return fail(QString("the part splits the fluid in %1; one flow is one space").arg(out.solids.Extent()));
    out.shape = out.solids(1);
    out.solids.Clear();
    TopExp::MapShapes(out.shape, TopAbs_SOLID, out.solids);
    out.origin = {1};

    TopTools_IndexedMapOfShape faces, partFaces;
    TopExp::MapShapes(out.shape, TopAbs_FACE, faces);
    TopExp::MapShapes(part.shape, TopAbs_FACE, partFaces);
    std::vector<TopoDS_Shape> whole;
    for (int f = 1; f <= partFaces.Extent(); ++f)
        whole.push_back(partFaces(f));
    whole.insert(whole.end(), sides.begin(), sides.end());
    out.faceNumber.assign(size_t(faces.Extent()), 0);
    std::vector<double> left(whole.size(), 0);  // of each face's area
    for (size_t w = 0; w < whole.size(); ++w) {
        out.whole.push_back(signatureOf(TopoDS::Face(whole[w])));
        std::vector<int> became{faces.FindIndex(whole[w])};
        for (const TopoDS_Shape &m : cut.Modified(whole[w]))
            became.push_back(faces.FindIndex(m));
        for (int k : became) {
            if (k < 1 || out.faceNumber[size_t(k - 1)] == int(w) + 1)
                continue;
            if (out.faceNumber[size_t(k - 1)] != 0)
                return fail(QString("OpenCASCADE gives one of its faces as both %1 and %2")
                                .arg(out.faceNumber[size_t(k - 1)]).arg(w + 1));
            out.faceNumber[size_t(k - 1)] = int(w) + 1;
            left[w] += signatureOf(TopoDS::Face(faces(k))).area;
        }
    }
    if (std::count(out.faceNumber.begin(), out.faceNumber.end(), 0) > 0)
        return fail("OpenCASCADE does not say which face each of its faces was");
    // Touching a side on a point or a line only (a wheel resting on the
    // road): the fluid would end there in a wedge of no angle.
    for (size_t k = 0; k < 6; ++k) {
        const size_t a = k / 2;
        const double at = around[k % 2 ? a + 3 : a], reach = k % 2 ? hi[a] : lo[a];
        const size_t w = whole.size() - 6 + k;
        if (std::abs(at - reach) <= 1e-6 * (around[a + 3] - around[a])
            && left[w] > out.whole[w].area * (1 - 1e-9))
            return fail(QString("the part only just touches the box's side at %1 = %2, and the fluid there would have "
                                "no thickness; move that side a little into the part, or clear of it")
                            .arg(QString("xyz"[a])).arg(at));
    }
    return out;
}

// The fluid around a part (Recipe::around): one solid, the box's inside
// with each of the part's solids a void in it. Built face by face, not by
// a boolean cut: the part lies wholly inside the box, so nothing is cut,
// and each face stays the very face it was. Its faces are numbered as
// OpenCASCADE walks it, shell by shell: the part's shells first, in the
// part's own order, so its faces keep their numbers; then the box's
// sides, put in the order x0, x1, y0, y1, z0, z1. Null, with *why, if it
// cannot be. A part that reaches the box's sides is cut out: fluidCut.
Joined fluidAround(const Joined &part, const std::vector<double> &around, const QString &file)
{
    Joined out;
    QString *why = &out.error;
    if (around.size() != 6) {
        *why = QString("the box around %1 needs six numbers, x0, y0, z0, x1, y1, z1; it has %2")
                   .arg(file).arg(around.size());
        return out;
    }
    const char *axes[3] = {"x", "y", "z"};
    for (int a = 0; a < 3; ++a)
        if (!(around[size_t(a)] < around[size_t(a + 3)])) {
            *why = QString("the box around %1 runs from %2 to %3 in %4; a box needs %4%5 < %4%6")
                       .arg(file).arg(around[size_t(a)]).arg(around[size_t(a + 3)]).arg(axes[a]).arg(0).arg(1);
            return out;
        }
    if (part.sharedFaces > 0) {
        *why = QString("solids of %1 touch; a fluid around touching solids is not made yet (the face between "
                       "them would have no fluid on either side)")
                   .arg(file);
        return out;
    }
    // The part's own extent, measured on its surfaces (not OpenCASCADE's
    // looser box with its tolerances): clear of the box's sides, or cut.
    Bnd_Box extent;
    BRepBndLib::AddOptimal(part.shape, extent, false, false);
    double lo[3], hi[3];
    extent.Get(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
    bool clear = true;
    for (int a = 0; a < 3; ++a) {
        const double hair = 1e-6 * (around[size_t(a + 3)] - around[size_t(a)]);
        clear = clear && lo[a] > around[size_t(a)] + hair && hi[a] < around[size_t(a + 3)] - hair;
    }
    const TopoDS_Shape box = BRepPrimAPI_MakeBox(gp_Pnt(around[0], around[1], around[2]),
                                                 gp_Pnt(around[3], around[4], around[5]))
                                 .Shape();
    // The box's sides by where they are: side 2a at the low end of axis a,
    // 2a + 1 at the high end.
    std::array<TopoDS_Shape, 6> sides;
    for (TopExp_Explorer e(box, TopAbs_FACE); e.More(); e.Next()) {
        GProp_GProps props;
        BRepGProp::SurfaceProperties(e.Current(), props);
        const gp_Pnt c = props.CentreOfMass();
        const double at[3] = {c.X(), c.Y(), c.Z()};
        for (int a = 0; a < 3; ++a) {
            const double span = around[size_t(a + 3)] - around[size_t(a)];
            if (std::abs(at[a] - around[size_t(a)]) < 1e-9 * span)
                sides[size_t(2 * a)] = e.Current();
            else if (std::abs(at[a] - around[size_t(a + 3)]) < 1e-9 * span)
                sides[size_t(2 * a + 1)] = e.Current();
        }
    }
    // Clear of the box, but with a cavity in it: cut, which tells the
    // cavity's space from the fluid's.
    bool hollow = false;
    for (int k = 1; k <= part.solids.Extent(); ++k) {
        int shells = 0;
        for (TopExp_Explorer e(part.solids(k), TopAbs_SHELL); e.More(); e.Next())
            ++shells;
        hollow = hollow || shells > 1;
    }
    if (!clear || hollow)
        return fluidCut(part, box, sides, around, lo, hi, file);
    BRep_Builder builder;
    TopoDS_Shell outside;
    builder.MakeShell(outside);
    for (const TopoDS_Shape &side : sides)
        builder.Add(outside, side);
    outside.Closed(true);
    TopoDS_Solid fluid;
    builder.MakeSolid(fluid);
    // Each of the part's shells turned inside out: its faces bound the
    // fluid from the other side.
    for (int k = 1; k <= part.solids.Extent(); ++k)
        for (TopExp_Explorer e(part.solids(k), TopAbs_SHELL); e.More(); e.Next())
            builder.Add(fluid, e.Current().Reversed());
    builder.Add(fluid, outside);
    // Its volume the box's less the part's, or it is not the fluid.
    GProp_GProps whole, solid;
    BRepGProp::VolumeProperties(fluid, whole);
    BRepGProp::VolumeProperties(part.shape, solid);
    const double boxVolume = (around[3] - around[0]) * (around[4] - around[1]) * (around[5] - around[2]);
    if (std::abs(whole.Mass() - (boxVolume - solid.Mass())) > 1e-9 * boxVolume) {
        *why = QString("the fluid around %1 came out at %2, not the box's %3 less the part's %4")
                   .arg(file).arg(whole.Mass()).arg(boxVolume).arg(solid.Mass());
        return out;
    }
    out.shape = fluid;
    TopExp::MapShapes(fluid, TopAbs_SOLID, out.solids);
    out.origin = {1};
    return out;
}

} // namespace

namespace {

// The geometry as gf_mesh meshes it: read, its solids joined where they
// touch (unless the recipe keeps them apart), checked closed, its walls
// measured, and numbered as Netgen numbers it. With sizeFaces, the thin
// walls' sizes are given to Netgen (global properties, under the lock).
struct Prepared {
    int fileSolids = 0;
    int loose = 0;  // the file's faces that are in no solid, left out
    int turned = 0;  // the file's solids that were inside out, turned
    Joined joined;
    TopTools_IndexedMapOfShape joinedFaces;
    std::vector<double> thickness, thinFaces;
    Walls walls;
    Narrow narrow;
    std::vector<gf::core::SolidSignature> solidSignatures;
    std::shared_ptr<netgen::OCCGeometry> geometry;
};

// The file's solids alone, where it has faces beside them that are in none
// (a sketch's face, a datum plane), and how many of those there are. Beside
// one solid they were refused as a surface that does not close, beside two
// dropped with no word (review 2026-12-26).
static TopoDS_Shape solidsOnly(const TopoDS_Shape &shape, int *loose)
{
    *loose = 0;
    if (shape.IsNull())
        return shape;
    TopTools_IndexedMapOfShape faces, held;
    TopExp::MapShapes(shape, TopAbs_FACE, faces);
    TopoDS_Compound solids;
    BRep_Builder builder;
    builder.MakeCompound(solids);
    bool any = false;
    for (TopExp_Explorer e(shape, TopAbs_SOLID); e.More(); e.Next()) {
        TopExp::MapShapes(e.Current(), TopAbs_FACE, held);
        builder.Add(solids, e.Current());
        any = true;
    }
    if (!any || held.Extent() == faces.Extent())
        return shape;
    *loose = faces.Extent() - held.Extent();
    return solids;
}

// A solid inside out, its faces looking in, encloses all but itself and has a
// negative volume; some CAD writes one, and it was refused (review
// 2026-12-26). The same faces in the same order, looking out.
static TopoDS_Shape solidsLookingOut(const TopoDS_Shape &shape, int *turned)
{
    *turned = 0;
    if (shape.IsNull())
        return shape;
    TopoDS_Compound solids;
    BRep_Builder builder;
    builder.MakeCompound(solids);
    for (TopExp_Explorer e(shape, TopAbs_SOLID); e.More(); e.Next()) {
        TopoDS_Solid solid = TopoDS::Solid(e.Current());
        GProp_GProps props;
        BRepGProp::VolumeProperties(solid, props);
        if (props.Mass() < 0) {
            TopoDS_Solid other = TopoDS::Solid(solid.Reversed());
            GProp_GProps now;
            BRepGProp::VolumeProperties(other, now);
            if (now.Mass() > 0) {
                solid = other;
                ++*turned;
            }
        }
        builder.Add(solids, solid);
    }
    return *turned > 0 ? TopoDS_Shape(solids) : shape;
}

// The most elements a mesh is begun for. Netgen says nothing of how many it
// is about to make, and a size a hundred times too small filled the memory
// for an hour (review 2026-12-26). A judgement: tens of GB, and no part's
// answer needs them.
constexpr double kMostElements = 50e6;

// About how many tetrahedra the sizes ask for: the volume in ones of the
// largest size, and three for each triangle of the surface, whose sizes may
// be smaller. Against nine real meshes 0.2 to 3 times what came (2026-12-26).
// Empty, or why not to begin.
static QString tooMany(const Joined &joined, const TopTools_IndexedMapOfShape &faces, const Walls &walls,
                       const Recipe &recipe, const QString &file)
{
    const double h = recipe.maxSize / recipe.finer;
    std::map<int, double> own;
    for (const auto &[f, size] : walls.faceSize)
        own[f] = std::min(size, h);
    double triangles = 0, most = 0;
    int mostFace = 0;
    for (int f = 1; f <= faces.Extent(); ++f) {
        GProp_GProps area;
        BRepGProp::SurfaceProperties(faces(f), area);
        const double size = own.count(f) ? own[f] : h, n = area.Mass() / (0.433 * size * size);
        triangles += n;
        if (own.count(f) && n > most)
            most = n, mostFace = f;
    }
    GProp_GProps volume;
    BRepGProp::VolumeProperties(joined.shape, volume);
    const double inside = std::abs(volume.Mass()) / (0.2 * h * h * h), elements = inside + 3 * triangles;
    if (qEnvironmentVariableIsSet("GF_MESH_TRACE"))
        std::fprintf(stderr, "trace: about %.0f elements to come\n", elements);
    if (!(elements > kMostElements))
        return {};
    const QString about = QString("%1 asks for about %2 million elements, more than GridForge begins (%3 million): ")
                              .arg(file, QString::number(elements / 1e6, 'f', 0), QString::number(kMostElements / 1e6, 'f', 0));
    if (3 * most > inside)
        return about + QString("most by face %1, meshed at %2; a larger size for it, or fewer elements through thin "
                               "walls (throughWall)")
                           .arg(joined.numberOf(mostFace))
                           .arg(QString::number(own[mostFace], 'g', 3));
    return about + QString("the largest element, %1, is too small for the part; is it in the part's unit?")
                       .arg(QString::number(h, 'g', 4));
}

QString prepare(const QString &path, const Recipe &recipe, const QString &file, bool sizeFaces, Prepared &prepared)
{
    auto failed = [](const QString &why) { return why; };
    int &fileSolids = prepared.fileSolids;
    Joined &joined = prepared.joined;
    TopTools_IndexedMapOfShape &joinedFaces = prepared.joinedFaces;
    std::vector<double> &thickness = prepared.thickness, &thinFaces = prepared.thinFaces;
    Walls &walls = prepared.walls;
    std::vector<gf::core::SolidSignature> &solidSignatures = prepared.solidSignatures;
    std::shared_ptr<netgen::OCCGeometry> &geometry = prepared.geometry;
    try {
        QString unread;
        TopoDS_Shape whole = readGeometry(path, &unread);
        if (!unread.isEmpty())
            return failed(unread);
        if (recipe.film && recipe.film->thickness > 0) {
            QString why;
            whole = filmOfSurface(whole, recipe.film->thickness, recipe.film->surface, &why);
            if (!why.isEmpty())
                return failed(QString("%1: %2").arg(file, why));
        }
        const TopoDS_Shape shape = solidsLookingOut(solidsOnly(whole, &prepared.loose), &prepared.turned);
        // Each of the file's solids, its volume and centre, in the order
        // the solids are numbered (Solid<n>, as join() takes them).
        for (TopExp_Explorer e(shape, TopAbs_SOLID); e.More(); e.Next()) {
            GProp_GProps props;
            BRepGProp::VolumeProperties(e.Current(), props);
            const gp_Pnt c = props.CentreOfMass();
            solidSignatures.push_back({props.Mass(), {c.X(), c.Y(), c.Z()}});
        }
        TopTools_IndexedMapOfShape fileSolidMap;
        if (!shape.IsNull())
            TopExp::MapShapes(shape, TopAbs_SOLID, fileSolidMap);
        fileSolids = fileSolidMap.Extent();
        if (fileSolids == 0)
            return failed(QString("%1 holds no solid to mesh%2").arg(file, recipe.film ? "; a surface is a film once its thickness is given (film, thickness)" : ""));
        joined = join(shape, file);
        if (!joined.error.isEmpty())
            return failed(joined.error);
        if (recipe.apart) {
            // Joined only to find solids that overlap; meshed as they are.
            joined = Joined{};
            joined.shape = shape;
            TopExp::MapShapes(shape, TopAbs_SOLID, joined.solids);
            for (int k = 1; k <= joined.solids.Extent(); ++k)
                joined.origin.push_back(k);
        }
        if (!recipe.around.empty() || recipe.insideWet != 0) {
            const bool inside = recipe.insideWet != 0;
            if (inside && !recipe.around.empty())
                return failed(QString("the fluid is asked for both inside %1 and around it; one or the other").arg(file));
            if (recipe.apart)
                return failed(QString("the fluid %1 %2 is one solid; solids kept apart are for contact "
                                      "between them").arg(inside ? "inside" : "around", file));
            if (inside && joined.sharedFaces > 0)
                return failed(QString("solids of %1 touch; the fluid inside touching solids is not made yet").arg(file));
            QString why;
            TopTools_IndexedMapOfShape partFaces;
            TopExp::MapShapes(joined.shape, TopAbs_FACE, partFaces);
            Joined fluid;
            if (inside) {
                fluid.shape = fluidInside(joined.shape, partFaces, recipe.insideWet, recipe.insideOpenings, file, &why);
                if (fluid.shape.IsNull())
                    return failed(why);
                TopExp::MapShapes(fluid.shape, TopAbs_SOLID, fluid.solids);
                fluid.origin = {1};
            } else {
                fluid = fluidAround(joined, recipe.around, file);
                if (!fluid.error.isEmpty())
                    return failed(fluid.error);
            }
            joined = fluid;
            fileSolids = 1;
            GProp_GProps props;
            BRepGProp::VolumeProperties(joined.shape, props);
            const gp_Pnt c = props.CentreOfMass();
            solidSignatures = {{props.Mass(), {c.X(), c.Y(), c.Z()}}};
        }
        // Thin walls: a face whose wall is thinner than throughWall
        // largest elements is given its thickness over throughWall as its
        // largest element, through Netgen's own shape properties (as its
        // Python face.maxh), read when the geometry is built and passed on
        // to the face's edges. Under the mutex: the properties are global.
        TopExp::MapShapes(joined.shape, TopAbs_FACE, joinedFaces);
        // A surface that does not close is no solid; Netgen given one ended
        // the program (2026-11-18). Said here, with where it is open.
        if (const Openings open = openings(joined.shape, joinedFaces); open.edges > 0) {
            QStringList named;
            for (int f : open.faces)
                named << QString::number(f);
            const QString last = named.takeLast();
            const QString list = named.isEmpty() ? last : named.join(", ") + " and " + last;
            return failed(QString("the surface of %1 does not close: %2 border%3 one face only, on %4 %5; a solid "
                                "needs a closed surface (a face missing, or two faces that do not meet, in the "
                                "geometry)")
                            .arg(file, plural(open.edges, "edge", "edges"), open.edges == 1 ? "s" : "",
                                 open.faces.size() == 1 ? "face" : "faces", list));
        }
        const int numbered = joined.faceCount(joinedFaces.Extent());
        for (const auto &[f, size] : recipe.faceSizes)
            if (f < 1 || f > numbered)
                return failed(QString("the recipe asks a size for face %1, and %2 has faces 1 to %3")
                                .arg(f).arg(file).arg(numbered));
            else if (!(size > 0))
                return failed(QString("the recipe asks a size of %1 for face %2; a size is above 0").arg(size).arg(f));
        std::map<int, double> walkedSizes;  // by the walk's numbers
        for (int k = 1; k <= joinedFaces.Extent(); ++k)
            if (const auto asked = recipe.faceSizes.find(joined.numberOf(k)); asked != recipe.faceSizes.end())
                walkedSizes[k] = asked->second;
        walls = measureWalls(joined.shape, joinedFaces, recipe.maxSize, recipe.throughWall, recipe.finer, walkedSizes);
        thickness = walls.thickness;
        thinFaces = walls.thin;
        Bnd_Box around;
        BRepBndLib::Add(joined.shape, around);
        prepared.narrow = measureNarrow(joinedFaces, recipe.maxSize, std::sqrt(around.SquareExtent()));
        for (const auto &[p, h] : prepared.narrow.finer)
            walls.finer.push_back({p, h / recipe.finer});
        for (const auto &[s, size] : recipe.solidSizes)
            if (s < 1 || s > fileSolids)
                return failed(QString("the recipe asks a size for solid %1, and %2 has solids 1 to %3")
                                .arg(s).arg(file).arg(fileSolids));
            else if (!(size > 0))
                return failed(QString("the recipe asks a size of %1 for solid %2; a size is above 0").arg(size).arg(s));
        if (const QString why = tooMany(joined, joinedFaces, walls, recipe, file); sizeFaces && !why.isEmpty())
            return failed(why);
        if (sizeFaces) {
            for (const auto &[f, size] : walls.faceSize)
                netgen::OCCGeometry::GetProperties(joinedFaces(f)).maxh = size;
            // A solid's size, on each joined solid it became: Netgen sizes
            // its faces by it, and (our fork) the volume inside too.
            for (int k = 1; k <= joined.solids.Extent(); ++k)
                if (const auto asked = recipe.solidSizes.find(joined.origin[size_t(k - 1)]);
                    asked != recipe.solidSizes.end())
                    netgen::OCCGeometry::GetProperties(joined.solids(k)).maxh = asked->second / recipe.finer;
        }
        geometry = std::make_shared<netgen::OCCGeometry>(joined.shape);
    } catch (const std::exception &e) {
        return QString("Netgen could not read %1: %2").arg(file, e.what());
    }
    return {};
}

// One meshing or preparing at a time: Netgen keeps global state (its
// messages, its current mesh and geometry, its shape properties), whoever
// asks. Found by the window's walkthrough: two at once crashed inside
// Netgen.
std::mutex &netgenLock()
{
    static std::mutex m;
    return m;
}

// The geometry as gf_mesh hands it on with a mesh: each face's kind, area
// and centre (measured on the geometry) and wall thickness, each edge's
// ends and whether it is straight, numbered as Netgen numbers them.
struct Description {
    std::vector<QString> kinds;
    std::vector<double> areas, thickness;
    std::vector<std::array<double, 3>> centres;
    std::vector<std::array<double, 6>> edgeEnds;
    std::vector<bool> edgeStraight;
    // For a mesher that must tell alike faces and edges apart (two solids
    // kept apart, where they touch): the file's solids each face bounds
    // (from 1), and each edge's length, the centre of its length and the
    // faces it bounds.
    std::vector<std::vector<int>> faceSolids, edgeFaces;
    // The largest element the recipe asks on each face (a thin wall, or
    // refine), 0 where it asks none.
    std::vector<double> faceSize;
    std::vector<double> edgeLength;
    std::vector<std::array<double, 3>> edgeCentre;
};

Description describe(const Prepared &p)
{
    Description d;
    const netgen::OCCGeometry &geometry = *p.geometry;
    TopTools_IndexedDataMapOfShapeListOfShape solidsOf, facesOf;
    TopExp::MapShapesAndAncestors(p.joined.shape, TopAbs_FACE, TopAbs_SOLID, solidsOf);
    TopExp::MapShapesAndAncestors(p.joined.shape, TopAbs_EDGE, TopAbs_FACE, facesOf);
    for (int e = 0; e < static_cast<int>(geometry.GetNEdges()); ++e) {
        // Netgen's edge e is the OCC edge map's e + 1 (OCCGeometry builds
        // its edges in that order, and its GetEdge(shape) counts on it).
        // Not through netgen::OCCEdge: Netgen does not export that class's
        // type, and the sanitized build's checks need it (CI, 2026-11-18).
        const TopoDS_Edge shape = TopoDS::Edge(geometry.emap(e + 1));
        // A degenerate edge (a ball's pole, a cone's tip) has no curve to
        // ask: it is its vertex, at both ends. Asked for points, it ended
        // the program (2026-11-18, a ball).
        std::set<int> faces;
        if (const int at = facesOf.FindIndex(shape); at >= 1)
            for (const TopoDS_Shape &f : facesOf(at))
                if (const int n = geometry.fmap.FindIndex(f); n >= 1)
                    faces.insert(n);
        d.edgeFaces.push_back({faces.begin(), faces.end()});
        GProp_GProps line;
        BRepGProp::LinearProperties(shape, line);
        d.edgeLength.push_back(line.Mass());
        const gp_Pnt middle = line.Mass() > 0 ? line.CentreOfMass() : BRep_Tool::Pnt(TopExp::FirstVertex(shape));
        d.edgeCentre.push_back({middle.X(), middle.Y(), middle.Z()});
        if (BRep_Tool::Degenerated(shape)) {
            const gp_Pnt q = BRep_Tool::Pnt(TopExp::FirstVertex(shape));
            d.edgeEnds.push_back({q.X(), q.Y(), q.Z(), q.X(), q.Y(), q.Z()});
            d.edgeStraight.push_back(false);
            continue;
        }
        const netgen::GeometryEdge &edge = geometry.GetEdge(e);
        const netgen::Point<3> first = edge.GetPoint(0), last = edge.GetPoint(1);
        d.edgeEnds.push_back({first(0), first(1), first(2), last(0), last(1), last(2)});
        d.edgeStraight.push_back(BRepAdaptor_Curve(shape).GetType() == GeomAbs_Line);
    }
    // Each face's signature (study spec 4.2): its kind, area and centre,
    // measured on the geometry, so a group can tell when its faces have
    // changed. Face n is the OCC face map's n, as Netgen's SurfNr.
    for (int f = 1; f <= geometry.fmap.Extent(); ++f) {
        const TopoDS_Face face = TopoDS::Face(geometry.fmap(f));
        const gf::core::FaceSignature is = signatureOf(face);
        d.kinds.push_back(is.kind);
        d.areas.push_back(is.area);
        d.centres.push_back(is.centre);
        std::set<int> solids;
        if (const int at = solidsOf.FindIndex(face); at >= 1)
            for (const TopoDS_Shape &solid : solidsOf(at))
                if (const int k = p.joined.solids.FindIndex(solid); k >= 1)
                    solids.insert(p.joined.origin[size_t(k - 1)]);
        d.faceSolids.push_back({solids.begin(), solids.end()});
        // Its wall thickness, as measured for the thin walls.
        const int at = p.joinedFaces.FindIndex(geometry.fmap(f));
        d.thickness.push_back(at >= 1 ? p.thickness[size_t(at - 1)] : 0);
        double size = 0;
        for (const auto &[g, h] : p.walls.faceSize)
            if (g == at)
                size = h;
        d.faceSize.push_back(size);
    }
    if (p.joined.faceNumber.empty())
        return d;
    // A fluid cut out of its box: by the part's numbers, each face's record
    // as it was whole, its wall and its size those of what is left of it.
    Description by = d;
    const size_t n = p.joined.whole.size();
    by.kinds.clear();
    by.areas.clear();
    by.centres.clear();
    for (const gf::core::FaceSignature &w : p.joined.whole) {
        by.kinds.push_back(w.kind);
        by.areas.push_back(w.area);
        by.centres.push_back(w.centre);
    }
    by.faceSolids.assign(n, {});
    by.thickness.assign(n, 0);
    by.faceSize.assign(n, 0);
    auto least = [](double &into, double x) { into = into == 0 ? x : x == 0 ? into : std::min(into, x); };
    for (size_t f = 0; f < d.kinds.size(); ++f) {
        const size_t k = size_t(p.joined.numberOf(int(f) + 1) - 1);
        by.faceSolids[k] = d.faceSolids[f];
        least(by.thickness[k], d.thickness[f]);
        least(by.faceSize[k], d.faceSize[f]);
    }
    for (std::vector<int> &faces : by.edgeFaces) {
        std::set<int> named;
        for (int f : faces)
            named.insert(p.joined.numberOf(f));
        faces.assign(named.begin(), named.end());
    }
    return by;
}

} // namespace

namespace {

// A core of cubes (Recipe::hexCore): the grid's nodes by number, the cubes
// by their corners in VTK's order, and the Netgen points the shell's
// tetrahedra share with them.
struct Core {
    std::array<double, 3> origin{0, 0, 0};
    double size = 0;
    long long nx = 0, ny = 0;
    std::vector<std::array<long long, 8>> cubes;
    std::vector<int> cubeDomain;  // each cube's Netgen domain (its solid), from 1
    std::map<long long, netgen::PointIndex> netgenPoint;
    long long node(long long i, long long j, long long k) const { return i + (nx + 1) * (j + (ny + 1) * k); }
    std::array<double, 3> at(long long n) const
    {
        const long long i = n % (nx + 1), j = (n / (nx + 1)) % (ny + 1), k = n / ((nx + 1) * (ny + 1));
        return {origin[0] + double(i) * size, origin[1] + double(j) * size, origin[2] + double(k) * size};
    }
};

double pointTriangle(const gp_Pnt &p, const netgen::Point<3> &a, const netgen::Point<3> &b, const netgen::Point<3> &c)
{
    // The distance from p to the triangle (Ericson's closest point, in
    // the triangle's own terms).
    using V = std::array<double, 3>;
    auto sub = [](const V &x, const V &y) { return V{x[0] - y[0], x[1] - y[1], x[2] - y[2]}; };
    auto dot = [](const V &x, const V &y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    const V P{p.X(), p.Y(), p.Z()}, A{a(0), a(1), a(2)}, B{b(0), b(1), b(2)}, C{c(0), c(1), c(2)};
    const V ab = sub(B, A), ac = sub(C, A), ap = sub(P, A);
    auto dist = [&](const V &q) { const V d = sub(P, q); return std::sqrt(dot(d, d)); };
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0)
        return dist(A);
    const V bp = sub(P, B);
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3)
        return dist(B);
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        const double v = d1 / (d1 - d3);
        return dist({A[0] + v * ab[0], A[1] + v * ab[1], A[2] + v * ab[2]});
    }
    const V cp = sub(P, C);
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6)
        return dist(C);
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        const double w = d2 / (d2 - d6);
        return dist({A[0] + w * ac[0], A[1] + w * ac[1], A[2] + w * ac[2]});
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
        const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return dist({B[0] + w * (C[0] - B[0]), B[1] + w * (C[1] - B[1]), B[2] + w * (C[2] - B[2])});
    }
    const double denom = 1 / (va + vb + vc), v = vb * denom, w = vc * denom;
    return dist({A[0] + ab[0] * v + ac[0] * w, A[1] + ab[1] * v + ac[1] * w, A[2] + ab[2] * v + ac[2] * w});
}

// The core put into a mesh holding the solid's surface: the cubes of the
// grid (from the surface's lowest corner, cubes of `size`) whose corners
// are all inside the solid and at least a cube from its surface;
// their outside squares, each in two triangles, a face of the mesh with
// the core on the side Netgen leaves empty; then Netgen fills the shell
// between the two surfaces with tetrahedra. Empty when done, else why not.
QString addCore(netgen::Mesh &mesh, const std::vector<TopoDS_Shape> &domains, double size, double room,
                const netgen::MeshingParameters &mp, Core &core)
{
    // `domains`: Netgen's domains' solids, domain d at d - 1. Each solid
    // gets the cubes clear of every face, the faces between solids too,
    // and its shell is filled against its own core.
    // The surface's triangles and its extent.
    std::vector<std::array<netgen::PointIndex, 3>> surface;
    std::array<double, 3> low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
    for (netgen::SurfaceElementIndex si : mesh.SurfaceElements().Range()) {
        const auto el = mesh[si];
        if (el.GetNP() != 3)
            return "the surface is not all triangles";
        surface.push_back({el[0], el[1], el[2]});
        for (int k = 0; k < 3; ++k)
            for (int d = 0; d < 3; ++d) {
                low[size_t(d)] = std::min(low[size_t(d)], mesh[el[k]](d));
                high[size_t(d)] = std::max(high[size_t(d)], mesh[el[k]](d));
            }
    }
    if (surface.empty())
        return "Netgen made no surface";
    core.origin = low;
    core.size = size;
    std::array<long long, 3> n{};
    for (int d = 0; d < 3; ++d)
        n[size_t(d)] = std::max<long long>(1, (long long)std::ceil((high[size_t(d)] - low[size_t(d)]) / size - 1e-9));
    core.nx = n[0];
    core.ny = n[1];

    // Which way Netgen turns its triangles: it takes each as it is for its
    // face's domin and turned over for its domout (meshclass.cpp,
    // FindOpenElements). The surface's volume, each triangle counted for
    // its face's domin (the solid, or turned if the solid is its domout),
    // is above 0 exactly when normals point out of domin. (One triangle
    // probed from just past it misjudged this at a ball's pole and a
    // pipe's seam.)
    double signedVolume = 0;
    for (netgen::SurfaceElementIndex si : mesh.SurfaceElements().Range()) {
        const auto el = mesh[si];
        const netgen::Point<3> &a = mesh[el[0]], &b = mesh[el[1]], &c = mesh[el[2]];
        const double six = a(0) * (b(1) * c(2) - b(2) * c(1)) - a(1) * (b(0) * c(2) - b(2) * c(0))
                           + a(2) * (b(0) * c(1) - b(1) * c(0));
        signedVolume += (mesh.GetFaceDescriptor(el.GetIndex()).DomainIn() != 0 ? six : -six) / 6;
    }
    const bool towardOut = signedVolume > 0;  // normals point from domin to domout
    std::vector<std::unique_ptr<BRepClass3d_SolidClassifier>> classify;
    for (const TopoDS_Shape &solid : domains)
        classify.push_back(std::make_unique<BRepClass3d_SolidClassifier>(solid));
    // The domain a point is inside, from 1; 0: none.
    auto inside = [&](const gp_Pnt &p) {
        for (size_t d = 0; d < classify.size(); ++d) {
            classify[d]->Perform(p, 1e-9);
            if (classify[d]->State() == TopAbs_IN)
                return int(d) + 1;
        }
        return 0;
    };

    BoxGrid boxes(size);
    for (const auto &t : surface) {
        BoxGrid::P low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
        for (const netgen::PointIndex c : t)
            for (int d = 0; d < 3; ++d)
                low[size_t(d)] = std::min(low[size_t(d)], mesh[c](d)), high[size_t(d)] = std::max(high[size_t(d)], mesh[c](d));
        boxes.add(low, high);
    }
    // The grid's nodes inside, a cube clear of the surface: each marked
    // with its domain.
    std::vector<int> clear(size_t((n[0] + 1) * (n[1] + 1) * (n[2] + 1)), 0);
    for (long long k = 0; k <= n[2]; ++k)
        for (long long j = 0; j <= n[1]; ++j)
            for (long long i = 0; i <= n[0]; ++i) {
                const std::array<double, 3> x = core.at(core.node(i, j, k));
                const gp_Pnt p(x[0], x[1], x[2]);
                const int domain = inside(p);
                if (domain == 0)
                    continue;
                double nearest = 1e300;  // or more than is asked
                const double reach = size + room;
                boxes.touching({p.X() - reach, p.Y() - reach, p.Z() - reach}, {p.X() + reach, p.Y() + reach, p.Z() + reach},
                           [&](int i) {
                               const auto &t = surface[size_t(i)];
                               nearest = std::min(nearest, pointTriangle(p, mesh[t[0]], mesh[t[1]], mesh[t[2]]));
                           });
                if (nearest >= size + room - 1e-9 * size)
                    clear[size_t(core.node(i, j, k))] = domain;
            }
    // The cubes all of whose corners are clear in one domain: that domain.
    std::vector<int> isCube(size_t(n[0] * n[1] * n[2]), 0);
    auto cubeAt = [&](long long i, long long j, long long k) { return size_t(i + n[0] * (j + n[1] * k)); };
    auto cornersOf = [&](long long i, long long j, long long k) {
        return std::array<long long, 8>{core.node(i, j, k),         core.node(i + 1, j, k),
                                        core.node(i + 1, j + 1, k), core.node(i, j + 1, k),
                                        core.node(i, j, k + 1),     core.node(i + 1, j, k + 1),
                                        core.node(i + 1, j + 1, k + 1), core.node(i, j + 1, k + 1)};
    };
    for (long long k = 0; k < n[2]; ++k)
        for (long long j = 0; j < n[1]; ++j)
            for (long long i = 0; i < n[0]; ++i) {
                const auto corners = cornersOf(i, j, k);
                const int domain = clear[size_t(corners[0])];
                bool all = domain != 0;
                for (long long c : corners)
                    all = all && clear[size_t(c)] == domain;
                isCube[cubeAt(i, j, k)] = all ? domain : 0;
            }
    // The core's outside must be a surface the shell can be meshed against:
    // no two cubes meeting at an edge or a corner only. Around each grid
    // node, the cubes of its 2 x 2 x 2 block must be one piece, face to
    // face; where they are not, all but the largest piece go (the first,
    // of equals), until none is left so. (A curved pipe's staircase of
    // cubes had such corners, and Netgen could not fill its shell.)
    for (bool changed = true; changed;) {
        changed = false;
        for (long long k = 0; k <= n[2]; ++k)
            for (long long j = 0; j <= n[1]; ++j)
                for (long long i = 0; i <= n[0]; ++i) {
                    // The block's cubes, as (di, dj, dk) in 0..1.
                    std::vector<std::array<int, 3>> in;
                    for (int dk = 0; dk < 2; ++dk)
                        for (int dj = 0; dj < 2; ++dj)
                            for (int di = 0; di < 2; ++di) {
                                const long long ci = i - 1 + di, cj = j - 1 + dj, ck = k - 1 + dk;
                                if (ci >= 0 && cj >= 0 && ck >= 0 && ci < n[0] && cj < n[1] && ck < n[2]
                                    && isCube[cubeAt(ci, cj, ck)])
                                    in.push_back({di, dj, dk});
                            }
                    if (in.size() < 2)
                        continue;
                    std::vector<int> piece(in.size(), -1);
                    int pieces = 0;
                    for (size_t a = 0; a < in.size(); ++a) {
                        if (piece[a] >= 0)
                            continue;
                        std::vector<size_t> todo{a};
                        piece[a] = pieces;
                        while (!todo.empty()) {
                            const size_t at = todo.back();
                            todo.pop_back();
                            for (size_t b = 0; b < in.size(); ++b) {
                                const int apart = std::abs(in[at][0] - in[b][0]) + std::abs(in[at][1] - in[b][1])
                                                  + std::abs(in[at][2] - in[b][2]);
                                if (piece[b] < 0 && apart == 1) {
                                    piece[b] = pieces;
                                    todo.push_back(b);
                                }
                            }
                        }
                        ++pieces;
                    }
                    if (pieces < 2)
                        continue;
                    std::vector<int> size(size_t(pieces), 0);
                    for (int p : piece)
                        ++size[size_t(p)];
                    const int keep = int(std::max_element(size.begin(), size.end()) - size.begin());
                    for (size_t a = 0; a < in.size(); ++a)
                        if (piece[a] != keep) {
                            isCube[cubeAt(i - 1 + in[a][0], j - 1 + in[a][1], k - 1 + in[a][2])] = 0;
                            changed = true;
                        }
                }
    }
    for (long long k = 0; k < n[2]; ++k)
        for (long long j = 0; j < n[1]; ++j)
            for (long long i = 0; i < n[0]; ++i)
                if (isCube[cubeAt(i, j, k)]) {
                    core.cubes.push_back(cornersOf(i, j, k));
                    core.cubeDomain.push_back(isCube[cubeAt(i, j, k)]);
                }
    if (core.cubes.empty())
        return room > 0 ? QString("no cube of %1 fits a cube and %2 clear of the surface").arg(size).arg(room)
                        : QString("no cube of %1 fits a cube clear of the surface").arg(size);

    // The core's outside: each cube's square with no cube beyond it, as
    // two triangles across the diagonal from its lowest-numbered corner,
    // turned as Netgen turns the solid's own faces relative to the solid
    // (here the shell, the solid that is meshed, is behind them).
    // A face of the core in each domain: that domain's shell is its domin.
    std::map<int, netgen::FaceRegionIndex> faceIndexOf;
    auto faceIndexFor = [&](int domain) {
        auto it = faceIndexOf.find(domain);
        if (it == faceIndexOf.end())
            it = faceIndexOf
                     .emplace(domain, mesh.AddFaceDescriptor(netgen::FaceDescriptor(mesh.GetNFD() + 1, domain, 0, -1)))
                     .first;
        return it->second;
    };
    auto pointOf = [&](long long node) {
        auto it = core.netgenPoint.find(node);
        if (it == core.netgenPoint.end()) {
            const std::array<double, 3> x = core.at(node);
            it = core.netgenPoint.emplace(node, mesh.AddPoint(netgen::Point<3>(x[0], x[1], x[2]), 1, netgen::SURFACEPOINT))
                     .first;
        }
        return it->second;
    };
    for (long long k = 0; k < n[2]; ++k)
        for (long long j = 0; j < n[1]; ++j)
            for (long long i = 0; i < n[0]; ++i) {
                if (!isCube[cubeAt(i, j, k)])
                    continue;
                // Each side: the neighbour across it, and its square's
                // corners turned out of the cube (into the shell).
                const struct {
                    int di, dj, dk;
                    std::array<std::array<int, 3>, 4> c;
                } sides[6] = {
                    {-1, 0, 0, {{{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}}},
                    {1, 0, 0, {{{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}}}},
                    {0, -1, 0, {{{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}}},
                    {0, 1, 0, {{{0, 1, 0}, {0, 1, 1}, {1, 1, 1}, {1, 1, 0}}}},
                    {0, 0, -1, {{{0, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 0}}}},
                    {0, 0, 1, {{{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}}},
                };
                for (const auto &s : sides) {
                    const long long ni = i + s.di, nj = j + s.dj, nk = k + s.dk;
                    if (ni >= 0 && nj >= 0 && nk >= 0 && ni < n[0] && nj < n[1] && nk < n[2] && isCube[cubeAt(ni, nj, nk)])
                        continue;
                    std::array<long long, 4> q;
                    for (int c = 0; c < 4; ++c)
                        q[size_t(c)] = core.node(i + s.c[size_t(c)][0], j + s.c[size_t(c)][1], k + s.c[size_t(c)][2]);
                    // Start at the lowest-numbered corner: the diagonal is
                    // the same seen from either side.
                    const auto first = std::min_element(q.begin(), q.end()) - q.begin();
                    std::rotate(q.begin(), q.begin() + first, q.end());
                    // q turns out of the cube, into the shell. The core's
                    // face has the shell as domin, the core as domout: so
                    // where normals point from domin to domout, it turns
                    // into the cube.
                    for (const std::array<long long, 3> &t : {std::array<long long, 3>{q[0], q[1], q[2]},
                                                              std::array<long long, 3>{q[0], q[2], q[3]}}) {
                        netgen::Element2d el(3);
                        el.SetIndex(faceIndexFor(isCube[cubeAt(i, j, k)]));
                        if (towardOut) {
                            el[0] = pointOf(t[0]);
                            el[1] = pointOf(t[2]);
                            el[2] = pointOf(t[1]);
                        } else {
                            el[0] = pointOf(t[0]);
                            el[1] = pointOf(t[1]);
                            el[2] = pointOf(t[2]);
                        }
                        mesh.AddSurfaceElement(el);
                    }
                }
            }
    if (netgen::MeshVolume(mp, mesh) != netgen::MESHING3_OK)
        return "Netgen could not fill the shell around the core";
    netgen::OptimizeVolume(mp, mesh);
    return {};
}

} // namespace

// Netgen's settings for a recipe, and how the provenance says them.
static void fixSettings(netgen::MeshingParameters &parameters, const Recipe &recipe)
{
    parameters.maxh = recipe.maxSize / recipe.finer;
    // Every other setting the mesh depends on, given here rather than
    // left to Netgen's defaults, which may move between versions; the
    // values are those defaults at the pinned commit (meshtype.hpp).
    parameters.grading = 0.3;
    // Over finer as every other size: on a curved face Netgen's size
    // is its radius over this.
    parameters.curvaturesafety = 2 * recipe.finer;
    parameters.segmentsperedge = 1;
    parameters.minh = 0;
    parameters.closeedgefac = std::nullopt;
    parameters.optimize2d = "smcmSmcmSmcm";
    parameters.optsteps2d = 3;
    parameters.optimize3d = "cmdDmustm";
    parameters.optsteps3d = 3;
    parameters.parallel_meshing = true;
    parameters.nthreads = 4;
}
static QString settingsSaid(const netgen::MeshingParameters &parameters)
{
    // Said as used, for the provenance.
    return QString("settings: grading %1, curvature safety %2, segments per edge %3, smallest element %4, "
                       "close edges %5, surface optimisation %6 x%7, volume optimisation %8 x%9, %10 threads")
                   .arg(parameters.grading)
                   .arg(parameters.curvaturesafety)
                   .arg(parameters.segmentsperedge)
                   .arg(parameters.minh)
                   .arg(parameters.closeedgefac ? QString::number(*parameters.closeedgefac) : QString("off"))
                   .arg(QString::fromStdString(parameters.optimize2d))
                   .arg(parameters.optsteps2d)
                   .arg(QString::fromStdString(parameters.optimize3d))
                   .arg(parameters.optsteps3d)
                   .arg(parameters.parallel_meshing ? parameters.nthreads : 1);
}

// The geometry's edges, faces and solids, as a mesh's field data has them.
static void addDescription(vtkUnstructuredGrid *grid, const Description &described,
                           const std::set<std::array<vtkIdType, 3>> &segments,
                           const std::vector<gf::core::SolidSignature> &solidSignatures)
{
    vtkNew<vtkIntArray> edgeSegments;
    edgeSegments->SetName("edge segments");
    edgeSegments->SetNumberOfComponents(3);
    for (const auto &k : segments) {
        const int t[3] = {int(k[0]), int(k[1]), int(k[2])};
        edgeSegments->InsertNextTypedTuple(t);
    }
    vtkNew<vtkDoubleArray> edgeEnds;
    edgeEnds->SetName("edge ends");
    edgeEnds->SetNumberOfComponents(6);
    vtkNew<vtkIntArray> edgeStraight;
    edgeStraight->SetName("edge straight");
    for (int e = 0; e < int(described.edgeEnds.size()); ++e) {
        edgeEnds->InsertNextTypedTuple(described.edgeEnds[size_t(e)].data());
        edgeStraight->InsertNextValue(described.edgeStraight[size_t(e)] ? 1 : 0);
    }
    grid->GetFieldData()->AddArray(edgeSegments);
    grid->GetFieldData()->AddArray(edgeEnds);
    grid->GetFieldData()->AddArray(edgeStraight);

    // Each face's signature and wall thickness (describe()).
    vtkNew<vtkStringArray> faceKind;
    faceKind->SetName("face kind");
    vtkNew<vtkDoubleArray> faceArea;
    faceArea->SetName("face area");
    vtkNew<vtkDoubleArray> faceCentre;
    faceCentre->SetName("face centre");
    faceCentre->SetNumberOfComponents(3);
    vtkNew<vtkDoubleArray> faceThickness;
    faceThickness->SetName("face thickness");
    for (size_t f = 0; f < described.kinds.size(); ++f) {
        faceKind->InsertNextValue(described.kinds[f].toStdString());
        faceArea->InsertNextValue(described.areas[f]);
        faceCentre->InsertNextTypedTuple(described.centres[f].data());
        faceThickness->InsertNextValue(described.thickness[f]);
    }
    grid->GetFieldData()->AddArray(faceThickness);
    vtkNew<vtkDoubleArray> solidVolume;
    solidVolume->SetName("solid volume");
    vtkNew<vtkDoubleArray> solidCentre;
    solidCentre->SetName("solid centre");
    solidCentre->SetNumberOfComponents(3);
    for (const gf::core::SolidSignature &v : solidSignatures) {
        solidVolume->InsertNextValue(v.volume);
        solidCentre->InsertNextTypedTuple(v.centre.data());
    }
    grid->GetFieldData()->AddArray(solidVolume);
    grid->GetFieldData()->AddArray(solidCentre);
    grid->GetFieldData()->AddArray(faceKind);
    grid->GetFieldData()->AddArray(faceArea);
    grid->GetFieldData()->AddArray(faceCentre);
}

// A film's mesh (mesh/ThinFilm), under netgenLock.
static gf::core::ResultsSeries meshFilmOf(const QString &stepPath, const Recipe &recipe, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return gf::core::ResultsSeries{};
    };
    const QString file = QFileInfo(stepPath).fileName();
    if (recipe.order != 2)
        return fail(QString("a film's prisms are of order 2, and the recipe's order is %1: one of order 1 cannot bend").arg(recipe.order));
    for (const auto &[asked, what] : {std::pair{recipe.hexCore > 0, "a core of cubes"}, {!recipe.around.empty(), "a fluid around it"},
                                      {recipe.insideWet != 0, "a fluid inside it"}, {recipe.apart, "solids kept apart"},
                                      {!recipe.layers.walls.empty(), "wall layers"},
                                      {!recipe.sizeFrom.isEmpty(), "sizes from results"}})
        if (asked)
            return fail(QString("the recipe asks for a film and for %1, which are not made together").arg(what));
    Prepared prepared;
    FilmShape film;
    FilmLevels levels;
    FilmMesh made;
    netgen::MeshingParameters parameters;
    std::map<int, double> sizes, curved;
    try {
        Recipe plain = recipe;
        plain.throughWall = 0;
        if (const QString why = prepare(stepPath, plain, file, false, prepared); !why.isEmpty())
            return fail(why);
        if (prepared.fileSolids != 1)
            return fail(QString("%1 holds %2 solids; a film is one solid, its layers the recipe's").arg(file).arg(prepared.fileSolids));
        film = filmOf(prepared.joined.shape, recipe.film->from);
        if (!film.why.isEmpty())
            return fail(QString("%1 is no film: %2").arg(file, film.why));
        QString why;
        levels = filmLevels(recipe.film->layers, film.thickness, recipe.finer, &why);
        if (!why.isEmpty())
            return fail(QString("%1: %2").arg(file, why));
        fixSettings(parameters, recipe);
        if (const auto whole = recipe.solidSizes.find(1); whole != recipe.solidSizes.end())
            parameters.maxh = std::min(parameters.maxh, whole->second / recipe.finer);
        for (const auto &[f, size] : recipe.faceSizes)
            sizes[f] = size / recipe.finer;
        double most = 0;
        for (int f : film.side) {
            if (const double h = curvedSize(prepared.joined.shape, f, film.thickness) / recipe.finer; h < parameters.maxh) {
                const auto at = sizes.emplace(f, h).first;
                at->second = std::min(at->second, h);
                curved[f] = h;
            }
            GProp_GProps area;
            BRepGProp::SurfaceProperties(prepared.joinedFaces(f), area);
            const double h = sizes.count(f) ? std::min(sizes[f], parameters.maxh) : parameters.maxh;
            most += std::abs(area.Mass()) / (0.433 * h * h) * double(levels.layerOf.size());
        }
        if (most > kMostElements)
            return fail(QString("%1 asks for about %2 million prisms, more than GridForge begins (%3 million); a larger "
                                "size along the film, or fewer elements through it")
                            .arg(file, QString::number(most / 1e6, 'f', 0), QString::number(kMostElements / 1e6, 'f', 0)));
        for (const auto &[p, h] : prepared.walls.finer)
            parameters.meshsize_points.Append(
                netgen::MeshingParameters::MeshSizePoint(netgen::Point<3>(p.X(), p.Y(), p.Z()), h));
        if (!recipe.regions.empty())
            parameters.meshsize_function = [regions = recipe.regions, finer = recipe.finer,
                                            grading = parameters.grading](const netgen::Point<3> &p) {
                return sizeAt(regions, finer, grading, {p(0), p(1), p(2)});
            };
        why = meshFilm(prepared.joined.shape, *prepared.geometry, film, levels, recipe.film->uneven, sizes, parameters, made);
        if (!why.isEmpty())
            return fail(QString("%1: %2").arg(file, why));
    } catch (const std::exception &e) {
        return fail(QString("Netgen could not mesh %1: %2").arg(file, e.what()));
    }

    vtkUnstructuredGrid *grid = made.grid;
    vtkNew<vtkIntArray> nodeIds, elementIds;
    nodeIds->SetName("node id");
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p)
        nodeIds->InsertNextValue(int(p + 1));
    grid->GetPointData()->AddArray(nodeIds);
    elementIds->SetName("element id");
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
        elementIds->InsertNextValue(int(c + 1));
    grid->GetCellData()->AddArray(elementIds);
    gf::core::setSideFaces(grid, made.sideFace);

    gf::core::ResultsSeries series;
    series.points.push_back({0.0, made.grid});
    // Each layer a solid of its own: its volume and centre its elements'.
    std::vector<gf::core::SolidSignature> layers;
    for (size_t l = 0; l < made.layerCells.size(); ++l) {
        std::set<vtkIdType> nodes;
        double volume = 0;
        std::array<double, 3> centre{};
        for (vtkIdType c : made.layerCells[l]) {
            vtkIdType n;
            const vtkIdType *pts;
            grid->GetCellPoints(c, n, pts);
            nodes.insert(pts, pts + n);
            double x[6][3], height = 0, middle[3] = {};
            for (int k = 0; k < 6; ++k) {
                grid->GetPoint(pts[k], x[k]);
                for (int d = 0; d < 3; ++d)
                    middle[d] += x[k][d] / 6;
            }
            const gp_Vec a(x[1][0] - x[0][0], x[1][1] - x[0][1], x[1][2] - x[0][2]),
                b(x[2][0] - x[0][0], x[2][1] - x[0][1], x[2][2] - x[0][2]),
                up(x[3][0] - x[0][0], x[3][1] - x[0][1], x[3][2] - x[0][2]);
            height = std::abs(a.Crossed(b).Dot(up)) / 2;
            volume += height;
            for (int d = 0; d < 3; ++d)
                centre[size_t(d)] += height * middle[d];
        }
        for (double &x : centre)
            x /= volume;
        layers.push_back({volume, centre});
        const QString name = QString("Solid%1").arg(l + 1);
        series.sets.push_back({name, true, {nodes.begin(), nodes.end()}});
        series.sets.push_back({name, false, made.layerCells[l]});
    }
    if (layers.size() == 1)
        layers = prepared.solidSignatures;  // the geometry's own
    addDescription(grid, describe(prepared), made.segments, layers);
    for (size_t f = 0; f < made.faceNodes.size(); ++f)
        series.sets.push_back({QString("Face%1").arg(f + 1), true, {made.faceNodes[f].begin(), made.faceNodes[f].end()}});
    std::stable_partition(series.sets.begin(), series.sets.end(), [](const gf::core::NamedSet &s) { return s.nodes; });

    if (prepared.turned > 0)
        series.provenance << QString("turned: %1 of %2 inside out, the faces now looking out").arg(plural(prepared.turned, "solid", "solids"), file);
    if (prepared.loose > 0)
        series.provenance << QString("left out: %1 of %2 in no solid").arg(plural(prepared.loose, "face", "faces"), file);
    auto n = [](double x) { return QString::number(x, 'g', 6); };
    QStringList through;
    for (size_t l = 0; l < layers.size(); ++l) {
        double low = 1, high = 0;
        int count = 0;
        for (size_t k = 0; k < levels.layerOf.size(); ++k)
            if (levels.layerOf[k] == int(l)) {
                low = std::min(low, levels.at[k]);
                high = std::max(high, levels.at[k + 1]);
                ++count;
            }
        through << QString("Solid%1 %2 thick in %3").arg(l + 1).arg(n((high - low) * film.thickness), plural(count, "element", "elements"));
    }
    series.provenance << "mesher: " + engine() << "source: " + file
                      << QString("recipe: a film, largest element along it %1, order 2%2")
                             .arg(recipe.maxSize)
                             .arg(recipe.finer != 1 ? QString(", every size over %1 and every count through it times it, rounded up "
                                                              "(finer, for a convergence check)").arg(recipe.finer)
                                                    : QString())
                      << settingsSaid(parameters) << QString("geometry kernel: OpenCASCADE %1").arg(OCC_VERSION_COMPLETE)
                      << QString("film: %1 thick; %2 covered with %3 triangles by Netgen, each carried straight "
                                 "through to the other side by GridForge; from there: %4")
                             .arg(n(film.thickness), film.side.size() == 1 ? QString("face %1").arg(film.side[0])
                                                                          : QString("the %1 faces with face %2").arg(film.side.size()).arg(film.side[0]))
                             .arg(made.triangles)
                             .arg(through.join(", "));
    if (recipe.film->thickness > 0)
        series.provenance << QString("film: %1 is a surface alone; made %2 thick, %3").arg(file, n(film.thickness),
                                 recipe.film->surface == "middle" ? QString("the surface in its middle")
                                                                  : QString("all to the surface's %1").arg(recipe.film->surface));
    if (!curved.empty()) {
        QStringList by;
        for (const auto &[f, size] : curved)
            by << QString("face %1 at %2").arg(f).arg(n(size));
        series.provenance << "curved: no coarser than the root of the radius times the thickness, so that it bends as it should: " + by.join(", ");
    }
    if (!recipe.faceSizes.empty()) {
        QStringList asked;
        for (const auto &[f, size] : recipe.faceSizes)
            asked << QString("face %1 at %2").arg(f).arg(n(size / recipe.finer));
        series.provenance << "finer faces: " + asked.join(", ");
    }
    if (!recipe.solidSizes.empty())
        series.provenance << QString("finer solids: the film at %1").arg(n(parameters.maxh));
    if (!recipe.regions.empty()) {
        QStringList asked;
        for (const SizeRegion &region : recipe.regions)
            asked << describe(region, recipe.finer);
        series.provenance << "finer regions: " + asked.join(", ");
    }
    series.provenance << QString("model: %1 quadratic prisms, %2 nodes").arg(grid->GetNumberOfCells()).arg(grid->GetNumberOfPoints());
    vtkNew<vtkStringArray> provenance;
    provenance->SetName("provenance");
    for (const QString &line : series.provenance)
        provenance->InsertNextValue(line.toStdString());
    grid->GetFieldData()->AddArray(provenance);
    return series;
}

static gf::core::ResultsSeries meshStepOf(const QString &stepPath, const Recipe &recipe, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return gf::core::ResultsSeries{};
    };
    if (!(recipe.maxSize > 0))
        return fail("the recipe has no largest element size");
    if (!(recipe.finer >= 1))
        return fail(QString("the recipe's finer is %1; it divides every size, and is 1 or more").arg(recipe.finer));
    if (recipe.order != 1 && recipe.order != 2)
        return fail(QString("the recipe's order is %1; only 1 and 2 are made").arg(recipe.order));
    if (recipe.hexCore < 0 || (recipe.hexCore > 0 && recipe.order != 1))
        return fail(QString("the recipe's core of cubes is %1 at order %2; a core is of cubes above 0, at order 1")
                        .arg(recipe.hexCore)
                        .arg(recipe.order));
    for (size_t i = 0; i < recipe.regions.size(); ++i)
        if (const SizeRegion &r = recipe.regions[i];
            !gf::core::regionProblem(r.shape, r.at, r.size).isEmpty())
            return fail(QString("the recipe's region %1: %2").arg(i + 1).arg(gf::core::regionProblem(r.shape, r.at, r.size)));
    if (recipe.elements != "tetrahedra")
        return fail(QString("the recipe asks for %1; GridForge's mesher makes tetrahedra (Gmsh, a mesh toolkit, "
                            "makes hexahedra)").arg(recipe.elements));
    if (!QFileInfo(stepPath).isFile())
        return fail(QString("cannot read %1: no such file").arg(stepPath));

    // One meshing at a time, whichever thread asks (a window meshing in
    // the background while another study opens): netgenLock().
    const std::lock_guard<std::mutex> one(netgenLock());
    ngcore::printmessage_importance = 0;  // Netgen's progress messages off
    // and its warnings, which name elements by number: a failure is said
    // in GridForge's words (whyNetgenFailed). Kept when tracing.
    netgen::printwarnings = qEnvironmentVariableIsSet("GF_MESH_TRACE");
    if (recipe.film)
        return meshFilmOf(stepPath, recipe, error);

    const QString file = QFileInfo(stepPath).fileName();
    std::shared_ptr<netgen::OCCGeometry> geometry;
    auto mesh = std::make_shared<netgen::Mesh>();
    int fileSolids = 0;
    Joined joined;
    QString settings;
    TopTools_IndexedMapOfShape joinedFaces;
    std::vector<double> thickness, thinFaces;
    Walls walls;
    std::vector<gf::core::SolidSignature> solidSignatures;
    Prepared prepared;
    Core core;
    netgen::SecondOrderRepair secondOrder;
    std::shared_ptr<ErrorSizes> fromResults;
    QString fromResultsSaid;
    try {
        if (const QString why = prepare(stepPath, recipe, file, true, prepared); !why.isEmpty())
            return fail(why);
        fileSolids = prepared.fileSolids;
        joined = prepared.joined;
        joinedFaces = prepared.joinedFaces;
        thickness = prepared.thickness;
        thinFaces = prepared.thinFaces;
        walls = prepared.walls;
        solidSignatures = prepared.solidSignatures;
        geometry = prepared.geometry;
        netgen::MeshingParameters parameters;
        fixSettings(parameters, recipe);
        for (const auto &[p, h] : walls.finer)
            parameters.meshsize_points.Append(netgen::MeshingParameters::MeshSizePoint(
                netgen::Point<3>(p.X(), p.Y(), p.Z()), h));
        // Sizes from a solve's error (mesh/ResultsSizes), read once.
        if (!recipe.sizeFrom.isEmpty()) {
            const QString name = QFileInfo(recipe.sizeFrom).fileName();
            QString why;
            auto read = std::make_shared<ErrorSizes>(
                errorSizes(recipe.sizeFrom, recipe.targetError, recipe.sizeFromScale, &why));
            if (read->nodes == 0)
                return fail(why.startsWith(name) ? why : QString("sizes from %1: %2").arg(name, why));
            fromResults = read;
            QFile f(recipe.sizeFrom);
            QCryptographicHash h(QCryptographicHash::Sha256);
            if (f.open(QIODevice::ReadOnly))
                h.addData(&f);
            fromResultsSaid = QString("sizes from results: %1 (sha256 %2), stress error relative to the part's "
                                      "highest stress (ccx's estimate times von Mises stress over its largest, "
                                      "derived by GridForge) at most %3 %, over the target of %4 % at %5 of %6 "
                                      "nodes; sizes there down to %7")
                                  .arg(name, QString::fromLatin1(h.result().toHex().left(16)))
                                  .arg(QString::number(read->largestError, 'g', 4))
                                  .arg(recipe.targetError)
                                  .arg(read->over)
                                  .arg(read->nodes)
                                  .arg(QString::number(read->smallestSize / recipe.finer, 'g', 4));
        }
        // Regions of space and sizes from results, as a size field our
        // Netgen fork samples over its mesh-size tree
        // (MeshingParameters::meshsize_function): every stage then sees
        // them, the volume's too. Where both ask, the smaller.
        // Each point's answer kept: our fork's RestrictToFunction asks the
        // corners its boxes share, and asks again on every pass (measured
        // 2026-12-11, a plate sized from 23259 nodes' errors: 1.2 million
        // asked, 192114 points). Kept by the coordinates' exact bits, so a
        // point is the same point only when it is.
        if (!recipe.regions.empty() || fromResults)
            parameters.meshsize_function = [regions = recipe.regions, finer = recipe.finer,
                                            grading = parameters.grading, results = fromResults,
                                            known = std::make_shared<std::unordered_map<PointBits, double, PointBitsHash>>()](
                                               const netgen::Point<3> &p) {
                const PointBits key = pointBits(p(0), p(1), p(2));
                if (const auto at = known->find(key); at != known->end())
                    return at->second;
                double h = regions.empty() ? INFINITY : sizeAt(regions, finer, grading, {p(0), p(1), p(2)});
                if (results)
                    h = std::min(h, sizeAt(*results, {p(0), p(1), p(2)}) / finer);
                known->emplace(key, h);
                return h;
            };
        settings = settingsSaid(parameters);
        mesh->SetGeometry(geometry);
        if (qEnvironmentVariableIsSet("GF_MESH_TRACE") && recipe.hexCore > 0)
            return fail("GF_MESH_TRACE follows Netgen's stages for tetrahedra alone; unset it to make a core of cubes");
        if (qEnvironmentVariableIsSet("GF_MESH_TRACE")) {
            // Stage by stage, a fingerprint after each, to find where two
            // machines' meshes of the same study part (2026-11-18): the
            // walls measured, then Netgen's edges, surface, volume and
            // its optimisation, each run on from the last.
            QCryptographicHash walled(QCryptographicHash::Sha256);
            for (double t : thickness)
                walled.addData(QByteArray::number(t, 'g', 17) + '\n');
            for (const auto &[p, h] : walls.finer)
                walled.addData(QString("%1 %2 %3 %4\n").arg(p.X(), 0, 'g', 17).arg(p.Y(), 0, 'g', 17)
                                   .arg(p.Z(), 0, 'g', 17).arg(h, 0, 'g', 17).toUtf8());
            std::fprintf(stderr, "trace: walls %zu faces, %zu points, %s\n", thickness.size(), walls.finer.size(),
                         walled.result().toHex().left(16).constData());
            const struct {
                int start, end;
                const char *name;
            } stages[] = {{netgen::MESHCONST_ANALYSE, netgen::MESHCONST_MESHEDGES, "edges"},
                          {netgen::MESHCONST_MESHSURFACE, netgen::MESHCONST_OPTSURFACE, "surface"},
                          {netgen::MESHCONST_MESHVOLUME, netgen::MESHCONST_MESHVOLUME, "volume"},
                          {netgen::MESHCONST_OPTVOLUME, netgen::MESHCONST_OPTVOLUME, "optimised"}};
            for (const auto &stage : stages) {
                netgen::MeshingParameters staged = parameters;
                staged.perfstepsstart = stage.start;
                staged.perfstepsend = stage.end;
                if (geometry->GenerateMesh(mesh, staged) != 0)
                    return fail("Netgen could not mesh " + file + whyNetgenFailed(*mesh, *geometry, joined));
                QCryptographicHash h(QCryptographicHash::Sha256);
                for (netgen::PointIndex pi : mesh->Points().Range()) {
                    const netgen::Point<3> &p = (*mesh)[pi];
                    h.addData(QString("%1 %2 %3\n").arg(p(0), 0, 'g', 12).arg(p(1), 0, 'g', 12).arg(p(2), 0, 'g', 12)
                                  .toUtf8());
                }
                std::fprintf(stderr, "trace: %-9s %zu points, %zu segments, %zu surface, %zu volume elements, %s\n",
                             stage.name, size_t(mesh->GetNP()), size_t(mesh->GetNSeg()), size_t(mesh->GetNSE()),
                             size_t(mesh->GetNE()), h.result().toHex().left(16).constData());
            }
        } else if (recipe.hexCore > 0) {
            parameters.perfstepsend = netgen::MESHCONST_OPTSURFACE;
            if (geometry->GenerateMesh(mesh, parameters) != 0 || facesUncovered(*geometry))
                return fail("Netgen could not mesh the surface of " + file + whyNetgenFailed(*mesh, *geometry, joined));
            std::vector<TopoDS_Shape> domains;  // Netgen's domain d is the geometry's solid d
            for (int d = 1; d <= geometry->somap.Extent(); ++d)
                domains.push_back(geometry->somap(d));
            const QString why = addCore(*mesh, domains, recipe.hexCore, recipe.hexCoreRoom, parameters, core);
            if (!why.isEmpty())
                return fail(why + " (" + file + ")");
        } else {
            // The surface first. Netgen goes on to fill the volume though a
            // face was left uncovered, and ended the program there (memory
            // written past its end, seen 2026-12-24 on a face 0.0001 mm
            // wide).
            netgen::MeshingParameters staged = parameters;
            staged.perfstepsend = netgen::MESHCONST_OPTSURFACE;
            bool failed = geometry->GenerateMesh(mesh, staged) != 0 || facesUncovered(*geometry);
            if (!failed) {
                staged = parameters;
                staged.perfstepsstart = netgen::MESHCONST_MESHVOLUME;
                failed = geometry->GenerateMesh(mesh, staged) != 0;
            }
            if (failed)
                return fail("Netgen could not mesh " + file + whyNetgenFailed(*mesh, *geometry, joined));
        }
        if (recipe.order == 2) {
            geometry->GetRefinement().MakeSecondOrder(*mesh);
            // Middle nodes on the geometry can fold an element on a slender
            // curved part (a torus, 2026-12-09); ccx refuses it. Mended in
            // our Netgen fork, and said.
            secondOrder = netgen::Refinement::RepairSecondOrder(*mesh);
        }
    } catch (const std::exception &e) {
        return fail(QString("Netgen could not mesh %1: %2").arg(file, e.what()));
    }

    // Points, numbered from 1 in Netgen's order: only those an element
    // uses. Netgen keeps others (a dogbone's arc centres, outside the
    // part), which would stretch the grid and every node set.
    std::set<netgen::PointIndex> usedPoints;
    for (netgen::ElementIndex ei : mesh->VolumeElements().Range()) {
        const auto el = (*mesh)[ei];
        for (int k = 0; k < el.GetNP(); ++k)
            usedPoints.insert(el[k]);
    }
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    vtkNew<vtkIntArray> nodeIds;
    nodeIds->SetName("node id");
    std::map<netgen::PointIndex, vtkIdType> place;
    for (netgen::PointIndex pi : mesh->Points().Range()) {
        if (!usedPoints.count(pi))
            continue;
        const netgen::Point<3> &p = (*mesh)[pi];
        place[pi] = points->InsertNextPoint(p(0), p(1), p(2));
        nodeIds->InsertNextValue(static_cast<int>(place[pi] + 1));
    }

    auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    grid->SetPoints(points);
    grid->GetPointData()->AddArray(nodeIds);
    vtkNew<vtkIntArray> elementIds;
    elementIds->SetName("element id");

    // Netgen's domains are the joined shape's solids; each is named for
    // the file's solid it came from.
    const int solids = fileSolids;
    const int walkedFaces = geometry->fmap.Extent(), faces = joined.faceCount(walkedFaces);
    std::vector<int> solidOfDomain(geometry->somap.Extent() + 1, 0);
    for (int d = 1; d <= geometry->somap.Extent(); ++d) {
        const int index = joined.solids.FindIndex(geometry->somap(d));
        if (index < 1)
            return fail(QString("lost track of a solid of %1 between joining and meshing").arg(file));
        solidOfDomain[d] = joined.origin[index - 1];
    }
    std::vector<std::vector<vtkIdType>> solidCells(solids);
    for (netgen::ElementIndex ei : mesh->VolumeElements().Range()) {
        const auto el = (*mesh)[ei];
        const int np = el.GetNP();
        if (np != 4 && np != 10)
            return fail(QString("Netgen made a %1-node volume element; only tetrahedra are taken").arg(np));
        vtkIdType ids[10];
        for (int k = 0; k < np; ++k)
            ids[k] = place[el[np == 4 ? tet4[k] : tet10[k]]];
        const vtkIdType cell = grid->InsertNextCell(np == 4 ? VTK_TETRA : VTK_QUADRATIC_TETRA, np, ids);
        elementIds->InsertNextValue(static_cast<int>(cell + 1));
        const int domain = el.GetIndex().Nr1();
        const int solid = domain >= 1 && domain < static_cast<int>(solidOfDomain.size())
                              ? solidOfDomain[domain]
                              : 0;  // from 1, in the file's order
        if (solid >= 1 && solid <= solids)
            solidCells[solid - 1].push_back(cell);
    }
    // The core's cubes, after the tetrahedra: their corners on the shell
    // are Netgen's points, the rest the grid's own, numbered after.
    std::map<long long, vtkIdType> gridPoint;
    for (const auto &[node, pi] : core.netgenPoint)
        if (const auto at = place.find(pi); at != place.end())
            gridPoint[node] = at->second;
    for (size_t q = 0; q < core.cubes.size(); ++q) {
        const std::array<long long, 8> &cube = core.cubes[q];
        vtkIdType ids[8];
        for (int k = 0; k < 8; ++k) {
            auto at = gridPoint.find(cube[size_t(k)]);
            if (at == gridPoint.end()) {
                const std::array<double, 3> x = core.at(cube[size_t(k)]);
                at = gridPoint.emplace(cube[size_t(k)], points->InsertNextPoint(x.data())).first;
                nodeIds->InsertNextValue(static_cast<int>(at->second + 1));
            }
            ids[k] = at->second;
        }
        const vtkIdType cell = grid->InsertNextCell(VTK_HEXAHEDRON, 8, ids);
        elementIds->InsertNextValue(static_cast<int>(cell + 1));
        const int domain = core.cubeDomain[q];
        const int solid = domain >= 1 && domain < static_cast<int>(solidOfDomain.size()) ? solidOfDomain[domain] : 0;
        if (solid >= 1 && solid <= solids)
            solidCells[solid - 1].push_back(cell);
    }
    grid->GetCellData()->AddArray(elementIds);

    // The nodes of each geometry face, from the surface elements on it,
    // and the face each such side is on, by its corners (core/SideFaces:
    // the deck loads a face group's sides by it, not by their nodes).
    std::vector<std::set<vtkIdType>> faceNodes(faces);
    std::map<gf::core::SideKey, int> sideFace;
    for (netgen::SurfaceElementIndex si : mesh->SurfaceElements().Range()) {
        const auto el = (*mesh)[si];
        const int walked = mesh->GetFaceDescriptor(el.GetIndex()).SurfNr();  // 1-based
        if (walked < 1 || walked > walkedFaces)
            continue;
        const int face = joined.numberOf(walked);
        for (int k = 0; k < el.GetNP(); ++k)
            if (const auto at = place.find(el[k]); at != place.end())
                faceNodes[face - 1].insert(at->second);
        std::vector<vtkIdType> corners;  // a triangle's corners come first, then its middles
        for (int k = 0; k < 3 && k < el.GetNP(); ++k)
            if (const auto at = place.find(el[k]); at != place.end())
                corners.push_back(at->second);
        if (corners.size() == 3)
            sideFace[gf::core::sideKey(corners)] = face;
    }
    gf::core::setSideFaces(grid, sideFace);

    // The geometry's edges, for drawing and picking one and for a load
    // along it: each mesh segment (once: Netgen's own list holds each
    // once, seen 2026-11-18; the set keeps it so), split at its middle
    // node; each edge's ends, its curve's first
    // and last points; and whether it is straight. Numbered as Netgen
    // numbers OpenCASCADE's edges, from 1.
    const Description described = describe(prepared);
    const int edges = static_cast<int>(described.edgeEnds.size());
    std::set<std::array<vtkIdType, 3>> segments;  // edge, then the two points, smaller first
    auto addSegment = [&](int e, vtkIdType a, vtkIdType b) {
        segments.insert({e, std::min(a, b), std::max(a, b)});
    };
    for (const netgen::Segment &seg : mesh->LineSegments()) {
        const int e = mesh->GetEdgeDescriptor(seg).EdgeNr();
        const auto a = place.find(seg[0]), b = place.find(seg[1]);
        if (e < 1 || e > edges || a == place.end() || b == place.end())
            continue;
        const auto m = seg.GetNP() == 3 ? place.find(seg[2]) : place.end();
        if (m != place.end()) {
            addSegment(e, a->second, m->second);
            addSegment(e, m->second, b->second);
        } else {
            addSegment(e, a->second, b->second);
        }
    }
    addDescription(grid, described, segments, solidSignatures);

    gf::core::ResultsSeries series;
    series.points.push_back({0.0, grid});
    for (int s = 0; s < solids; ++s) {
        const QString name = QString("Solid%1").arg(s + 1);
        std::set<vtkIdType> nodes;
        for (vtkIdType c : solidCells[s]) {
            vtkIdType n;
            const vtkIdType *pts;
            grid->GetCellPoints(c, n, pts);
            nodes.insert(pts, pts + n);
        }
        series.sets.push_back({name, true, {nodes.begin(), nodes.end()}});
        series.sets.push_back({name, false, solidCells[s]});
    }
    for (int f = 0; f < faces; ++f)
        series.sets.push_back({QString("Face%1").arg(f + 1), true,
                               {faceNodes[f].begin(), faceNodes[f].end()}});
    // Node sets first, as the Gmsh hand-off orders them.
    std::stable_partition(series.sets.begin(), series.sets.end(),
                          [](const gf::core::NamedSet &s) { return s.nodes; });

    if (prepared.turned > 0)
        series.provenance << QString("turned: %1 of %2 inside out, the faces now looking out").arg(plural(prepared.turned, "solid", "solids"), file);
    if (prepared.loose > 0)
        series.provenance << QString("left out: %1 of %2 in no solid").arg(plural(prepared.loose, "face", "faces"), file);
    series.provenance << "mesher: " + engine()
                      << "source: " + file
                      << QString("recipe: largest element %1, order %2, %3")
                             .arg(recipe.maxSize)
                             .arg(recipe.order)
                             .arg((recipe.throughWall > 0 ? QString("%1 elements through a wall").arg(recipe.throughWall)
                                                          : QString("no elements added through thin walls"))
                                  + (recipe.finer != 1 ? QString(", every size over %1 (finer, for a convergence "
                                                                 "check)").arg(recipe.finer)
                                                       : QString()))
                      << settings
                      << QString("geometry kernel: OpenCASCADE %1").arg(OCC_VERSION_COMPLETE);
    if (!recipe.faceSizes.empty()) {
        QStringList asked;
        for (const auto &[f, size] : recipe.faceSizes)
            asked << QString("face %1 at %2").arg(f).arg(QString::number(size / recipe.finer, 'g', 6));
        series.provenance << "finer faces: " + asked.join(", ");
    }
    if (!joined.faceNumber.empty()) {
        QStringList dry;
        for (int f = 0; f < faces; ++f)
            if (faceNodes[size_t(f)].empty())
                dry << QString::number(f + 1);
        series.provenance << QString("fluid: cut out of its box, which the part reaches or has a cavity in%1")
                                 .arg(dry.isEmpty() ? QString() : "; no fluid on face " + dry.join(", "));
    }
    if (recipe.around.size() == 6)
        series.provenance << QString("fluid: around %1, in the box from (%2, %3, %4) to (%5, %6, %7)")
                                 .arg(file)
                                 .arg(recipe.around[0]).arg(recipe.around[1]).arg(recipe.around[2])
                                 .arg(recipe.around[3]).arg(recipe.around[4]).arg(recipe.around[5]);
    if (recipe.insideWet > 0) {
        QStringList openings;
        for (int f : recipe.insideOpenings)
            openings << QString::number(f);
        series.provenance << QString("fluid: inside %1, the space at its face %2, open at %3; the faces above are the "
                                     "fluid's own, its wetted ones in the part's order and then the openings")
                                 .arg(file).arg(recipe.insideWet).arg(openings.join(", "));
    }
    if (!recipe.solidSizes.empty()) {
        QStringList asked;
        for (const auto &[s, size] : recipe.solidSizes)
            asked << QString("solid %1 at %2").arg(s).arg(QString::number(size / recipe.finer, 'g', 6));
        series.provenance << "finer solids: " + asked.join(", ");
    }
    if (!fromResultsSaid.isEmpty())
        series.provenance << fromResultsSaid;
    if (!recipe.regions.empty()) {
        QStringList asked;
        for (const SizeRegion &region : recipe.regions)
            asked << describe(region, recipe.finer);
        series.provenance << "finer regions: " + asked.join(", ");
    }
    if (secondOrder.folded > 0) {
        QString line = QString("second order: %1 folded by %2 middle nodes on the geometry; %3 mended")
                           .arg(plural(secondOrder.folded, "element", "elements"),
                                secondOrder.folded == 1 ? "its" : "their")
                           .arg(secondOrder.mended);
        QStringList how;
        if (secondOrder.straightenedInside > 0)
            how << plural(secondOrder.straightenedInside, "middle node", "middle nodes") + " inside put straight";
        if (secondOrder.drawnIn > 0)
            how << QString("%1 on the surface drawn in, moved at most %2 from the geometry")
                       .arg(secondOrder.drawnIn)
                       .arg(QString::number(secondOrder.maxOffset, 'g', 3));
        if (secondOrder.together > 0)
            how << QString("%1 with the elements beside, all straight").arg(secondOrder.together);
        if (!how.isEmpty())
            line += " (" + how.join(", ") + ")";
        if (secondOrder.left > 0)
            line += QString("; %1 still folded").arg(secondOrder.left);
        series.provenance << line;
    }
    if (!thinFaces.empty()) {
        const auto [thinnest, thickest] = std::minmax_element(thinFaces.begin(), thinFaces.end());
        auto n = [](double x) { return QString::number(x, 'g', 6); };
        // A range as written: equal to six figures, one number.
        auto range = [&](double a, double b) { return n(a) == n(b) ? n(a) : n(a) + " to " + n(b); };
        series.provenance << QString("thin walls: %1 %2 thick, sized %3 for %4 elements through")
                                 .arg(plural(static_cast<int>(thinFaces.size()), "face", "faces"),
                                      range(*thinnest, *thickest),
                                      range(*thinnest / (recipe.throughWall + 1) / recipe.finer,
                                            *thickest / (recipe.throughWall + 1) / recipe.finer))
                                 .arg(recipe.throughWall);
    }
    series.provenance << joined.nearly;
    if (!prepared.narrow.faces.empty())
        series.provenance << QString("narrow faces: %1, %2 across at the least, sized from %3 along their curved edges, "
                                     "so that no element's straight side reaches the edge beside")
                                 .arg(plural(int(prepared.narrow.faces.size()), "face", "faces"),
                                      QString::number(prepared.narrow.gap, 'g', 4),
                                      QString::number(prepared.narrow.size / recipe.finer, 'g', 4));
    if (fileSolids > 1 && recipe.apart)
        series.provenance << QString("kept apart: %1, each meshed as it is, for contact")
                                 .arg(plural(fileSolids, "solid", "solids"));
    else if (fileSolids > 1)
        series.provenance << QString("joined: %1, sharing %2")
                                 .arg(plural(fileSolids, "solid", "solids"),
                                      plural(joined.sharedFaces, "face", "faces"));
    if (recipe.hexCore > 0)
        series.provenance << QString("core: %1 cubes of %2, a cube clear of the surface%4; the shell around them "
                                     "%3 tetrahedra meeting each cube's square face in two triangles: for a "
                                     "finite-volume solver, not CalculiX")
                                 .arg(core.cubes.size())
                                 .arg(recipe.hexCore)
                                 .arg(grid->GetNumberOfCells() - vtkIdType(core.cubes.size()))
                                 .arg(recipe.hexCoreRoom > 0
                                          ? QString(" and %1 more, for wall layers").arg(recipe.hexCoreRoom)
                                          : QString());
    series.provenance
                      << QString("model: %1 %2%3, %4 nodes")
                             .arg(grid->GetNumberOfCells())
                             .arg(recipe.order == 2 ? "quadratic " : "")
                             .arg(recipe.hexCore > 0 ? "cells" : "tetrahedra")
                             .arg(grid->GetNumberOfPoints())
                      << "node order: Netgen's, put into VTK's by GridForge"
                      << QString("sets: %1, as %2; %3, as node sets")
                             .arg(plural(solids, "solid", "solids"),
                                  solids == 1 ? "an element set and a node set"
                                              : "element sets and node sets",
                                  plural(faces, "face", "faces"));
    vtkNew<vtkStringArray> provenance;
    provenance->SetName("provenance");
    for (const QString &line : series.provenance)
        provenance->InsertNextValue(line.toStdString());
    grid->GetFieldData()->AddArray(provenance);
    return series;
}

static bool writeMesherGeometryOf(const QString &geometryPath, const Recipe &recipe, const QString &folder, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (!QFileInfo(geometryPath).isFile())
        return fail(QString("cannot read %1: no such file").arg(geometryPath));
    const QString file = QFileInfo(geometryPath).fileName();
    const std::lock_guard<std::mutex> one(netgenLock());
    ngcore::printmessage_importance = 0;
    Prepared prepared;
    if (const QString why = prepare(geometryPath, recipe, file, false, prepared); !why.isEmpty())
        return fail(why);
    const Description d = describe(prepared);

    const QString brep = QDir(folder).filePath("part.brep");
    if (!BRepTools::Write(prepared.joined.shape, brep.toUtf8().constData()))
        return fail(QString("cannot write %1").arg(brep));

    auto point = [](const double *x, int n) {
        QJsonArray a;
        for (int k = 0; k < n; ++k)
            a.append(x[k]);
        return a;
    };
    QJsonArray faces, edges, solids;
    auto numbers = [](const std::vector<int> &v) {
        QJsonArray a;
        for (int n : v)
            a.append(n);
        return a;
    };
    for (size_t f = 0; f < d.kinds.size(); ++f)
        faces.append(QJsonObject{{"kind", d.kinds[f]},
                                 {"area", d.areas[f]},
                                 {"centre", point(d.centres[f].data(), 3)},
                                 {"thickness", d.thickness[f]},
                                 {"solids", numbers(d.faceSolids[f])},
                                 {"size", d.faceSize[f]}});
    for (size_t e = 0; e < d.edgeEnds.size(); ++e)
        edges.append(QJsonObject{{"ends", point(d.edgeEnds[e].data(), 6)},
                                 {"straight", bool(d.edgeStraight[e])},
                                 {"length", d.edgeLength[e]},
                                 {"centre", point(d.edgeCentre[e].data(), 3)},
                                 {"faces", numbers(d.edgeFaces[e])}});
    for (const gf::core::SolidSignature &v : prepared.solidSignatures)
        solids.append(QJsonObject{{"volume", v.volume}, {"centre", point(v.centre.data(), 3)}});
    const QJsonObject json{{"format", "gridforge-geometry"},
                           {"version", "1.0"},
                           {"source", file},
                           {"apart", recipe.apart},
                           {"faces", faces},
                           {"edges", edges},
                           {"solids", solids}};
    QSaveFile out(QDir(folder).filePath("geometry.json"));
    if (!out.open(QIODevice::WriteOnly) || !gf::core::writeAll(out, QJsonDocument(json).toJson()) || !out.commit())
        return fail(QString("cannot write %1").arg(out.fileName()));
    return true;
}

gf::core::ResultsSeries meshStep(const QString &stepPath, const Recipe &recipe, QString *error)
{
    return guarded<gf::core::ResultsSeries>(stepPath, error, [&] { return meshStepOf(stepPath, recipe, error); });
}

bool writeMesherGeometry(const QString &geometryPath, const Recipe &recipe, const QString &folder, QString *error)
{
    return guarded<bool>(geometryPath, error, [&] { return writeMesherGeometryOf(geometryPath, recipe, folder, error); });
}

} // namespace gf::mesh
