// The Gmsh toolkit's job (src/gmsh/GmshJob.h): Gmsh's entities found among
// GridForge's faces, edges and solids by their measures, never guessed;
// the script Gmsh is given; Gmsh's mesh named as gf_mesh names its own.
//
// Fixtures: fixtures/gmsh/measured/twoboxes-apart, GridForge's geometry of
// the two boxes kept apart (gf-study geometry --apart) and what Gmsh 4.14
// measured of the same part.brep (measure.log); and box-gmsh-tet-tension's
// mesh.msh, Gmsh's mesh of the box (fixtures/calculix).

#include "gmsh/GmshJob.h"
#include "gmsh/MshReader.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <vtkCellType.h>
#include <vtkFieldData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <algorithm>
#include <set>
#include <vector>

using namespace gf::gmsh;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif

namespace {

int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                                  \
    void name();                                    \
    static Register reg_##name(#name, name);        \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

QString text(const QString &path)
{
    QFile f(QString(GF_FIXTURES) + "/" + path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
QJsonObject geometry() { return QJsonDocument::fromJson(text("gmsh/measured/twoboxes-apart/geometry.json").toUtf8()).object(); }
QString measures() { return text("gmsh/measured/twoboxes-apart/measure.log"); }

std::set<int> solidsOf(const QJsonObject &g, int face)
{
    std::set<int> out;
    for (const QJsonValue &v : g["faces"].toArray()[face - 1].toObject()["solids"].toArray())
        out.insert(v.toInt());
    return out;
}

} // namespace

CASE(two_faces_alike_in_every_measure_are_told_apart_by_the_solid_each_bounds)
{
    // The boxes touch at x = 10: Gmsh's surfaces 2 and 7 there are alike in
    // area and centre (measure.log), one of each box.
    QString error;
    const Measured m = parseMeasured(measures(), &error);
    CHECK(error.isEmpty() && m.volumes.size() == 2 && m.surfaces.size() == 12 && m.curves.size() == 24);
    const QJsonObject g = geometry();
    const Matching match = gf::gmsh::match(m, g, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty()) {
        std::printf("  (%s)\n", qPrintable(error));
        return;
    }
    CHECK(match.faceOfSurface.size() == 12 && match.edgeOfCurve.size() == 24);
    // Each surface's face bounds the solid its volume is.
    for (const MeasuredEntity &v : m.volumes)
        for (int s : v.bounds)
            CHECK(solidsOf(g, match.faceOfSurface.at(s)) == std::set<int>{match.solidOfVolume.at(v.tag)});
    // The two at x = 10 are two faces, not one.
    CHECK(match.faceOfSurface.at(2) != match.faceOfSurface.at(7));
    // And the solids by their centres: the box at x 0 to 10 is the file's
    // first (twoboxes.geo), its volume Gmsh's 1 (centre 5, 5, 5).
    CHECK(match.solidOfVolume.at(1) == 1 && match.solidOfVolume.at(2) == 2);
}

CASE(a_surface_gridforge_does_not_have_is_refused_by_name)
{
    QString error;
    QJsonObject g = geometry();
    QJsonArray faces = g["faces"].toArray();
    QJsonObject first = faces[0].toObject();
    first["area"] = first["area"].toDouble() * 1.001;  // a face that changed
    faces[0] = first;
    g["faces"] = faces;
    gf::gmsh::match(parseMeasured(measures(), &error), g, &error);
    CHECK(error.startsWith("Gmsh's surface ") && error.contains("is none of GridForge's faces"));
}

CASE(a_face_gmsh_does_not_have_is_refused_by_name)
{
    QString error;
    QStringList lines = measures().split('\n');
    lines.removeIf([](const QString &l) { return l.startsWith("gridforge surface 12 ") || l.contains("bound surface 12 ")
                                                || l == "gridforge bound volume 2 12"; });
    for (QString &l : lines)
        if (l.startsWith("gridforge counted"))
            l = "gridforge counted 2 11 24";
    const Measured m = parseMeasured(lines.join('\n'), &error);
    CHECK(error.isEmpty());
    gf::gmsh::match(m, geometry(), &error);
    CHECK(error.startsWith("Gmsh has no surface for face "));
}

CASE(gmsh_stopping_part_way_through_its_measures_is_said)
{
    QString error;
    QStringList lines = measures().split('\n');
    lines.removeIf([](const QString &l) { return l.startsWith("gridforge counted"); });
    parseMeasured(lines.join('\n'), &error);
    CHECK(error == "Gmsh did not finish measuring the geometry");
}

CASE(faces_alike_that_their_owners_do_not_tell_apart_are_refused)
{
    // Both faces at x = 10 said to bound both solids, by GridForge and by
    // Gmsh alike: nothing left to tell them apart by, so nothing is
    // guessed. (Review 2026-11-28: this case had changed GridForge's side
    // only, so no surface matched at all, "none", and it passed without
    // two faces ever being alike to the end.)
    QString error;
    QJsonObject g = geometry();
    QJsonArray faces = g["faces"].toArray();
    for (int f = 0; f < faces.size(); ++f) {
        QJsonObject o = faces[f].toObject();
        if (o["centre"].toArray()[0].toDouble() == 10)
            o["solids"] = QJsonArray{1, 2};
        faces[f] = o;
    }
    g["faces"] = faces;
    // Gmsh's surfaces there, 2 and 7, each said to bound both volumes too.
    const QString both = measures() + "gridforge bound volume 2 2\ngridforge bound volume 1 7\n";
    const Measured m = parseMeasured(both, &error);
    CHECK(error.isEmpty());
    gf::gmsh::match(m, g, &error);
    CHECK(error == "Gmsh's surface 2 (100 at (10, 5, 5)) is 2 of GridForge's faces");
    if (error != "Gmsh's surface 2 (100 at (10, 5, 5)) is 2 of GridForge's faces")
        std::printf("  (%s)\n", qPrintable(error));
}

// Where the boxes touch, each box has its own four edges, alike to the
// other box's in length and centre (Gmsh's curves 5 and 13, 6 and 14, 7
// and 15, 8 and 16): told apart by the faces they bound.
CASE(curves_alike_in_every_measure_are_told_apart_by_the_faces_each_bounds)
{
    QString error;
    const Measured m = parseMeasured(measures(), &error);
    const QJsonObject g = geometry();
    const Matching match = gf::gmsh::match(m, g, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        return;
    const QJsonArray edges = g["edges"].toArray();
    for (const auto &[a, b] : {std::pair{5, 13}, std::pair{6, 14}, std::pair{7, 15}, std::pair{8, 16}})
        CHECK(match.edgeOfCurve.at(a) != match.edgeOfCurve.at(b));
    // Every curve's edge bounds the faces its surfaces are.
    for (const MeasuredEntity &c : m.curves) {
        std::set<int> faces, expected;
        for (const QJsonValue &f : edges[match.edgeOfCurve.at(c.tag) - 1].toObject()["faces"].toArray())
            faces.insert(f.toInt());
        for (const MeasuredEntity &sf : m.surfaces)
            if (std::find(sf.bounds.begin(), sf.bounds.end(), c.tag) != sf.bounds.end())
                expected.insert(match.faceOfSurface.at(sf.tag));
        CHECK(faces == expected);
    }
}

CASE(curves_alike_that_their_faces_do_not_tell_apart_are_refused)
{
    // The two edges at (10, 5, 10) said to bound all four faces there, by
    // GridForge and by Gmsh alike: nothing is guessed.
    QString error;
    const Measured measured = parseMeasured(measures(), &error);
    const Matching first = gf::gmsh::match(measured, geometry(), &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        return;
    QJsonObject g = geometry();
    QJsonArray edges = g["edges"].toArray();
    std::set<int> fourFaces;
    for (int e : {first.edgeOfCurve.at(8), first.edgeOfCurve.at(16)})
        for (const QJsonValue &f : edges[e - 1].toObject()["faces"].toArray())
            fourFaces.insert(f.toInt());
    CHECK(fourFaces.size() == 4);
    QJsonArray all;
    for (int f : fourFaces)
        all.append(f);
    for (int e : {first.edgeOfCurve.at(8), first.edgeOfCurve.at(16)}) {
        QJsonObject o = edges[e - 1].toObject();
        o["faces"] = all;
        edges[e - 1] = o;
    }
    g["edges"] = edges;
    // Gmsh's side: each surface bounded by curve 8 or 16 said to be bounded by both.
    QString log = measures();
    for (const MeasuredEntity &sf : measured.surfaces) {
        const bool by8 = std::find(sf.bounds.begin(), sf.bounds.end(), 8) != sf.bounds.end(),
                   by16 = std::find(sf.bounds.begin(), sf.bounds.end(), 16) != sf.bounds.end();
        if (by8 && !by16)
            log += QString("gridforge bound surface %1 16\n").arg(sf.tag);
        if (by16 && !by8)
            log += QString("gridforge bound surface %1 8\n").arg(sf.tag);
    }
    gf::gmsh::match(parseMeasured(log, &error), g, &error);
    CHECK(error == "Gmsh's curve 8 (10 long at (10, 5, 10)) is 2 of GridForge's edges");
    if (error != "Gmsh's curve 8 (10 long at (10, 5, 10)) is 2 of GridForge's edges")
        std::printf("  (%s)\n", qPrintable(error));
}

CASE(the_mesh_script_names_every_group_and_gives_every_setting)
{
    QString error, settings;
    const QJsonObject g = geometry();
    const Matching match = gf::gmsh::match(parseMeasured(measures(), &error), g, &error);
    const QString script =
        meshScript("part.brep", match, g, QJsonObject{{"maxSize", 5}, {"order", 2}, {"apart", true}}, &settings, &error);
    CHECK(error.isEmpty());
    for (int k = 1; k <= 2; ++k)
        CHECK(script.contains(QString("Physical Volume(\"Solid%1\") = {").arg(k)));
    for (int f = 1; f <= 12; ++f)
        CHECK(script.contains(QString("Physical Surface(\"Face%1\") = {").arg(f)));
    for (const char *line : {"Mesh.MeshSizeMax = 5;", "Mesh.ElementOrder = 2;", "General.NumThreads = 1;",
                             "Mesh.SecondOrderIncomplete = 1;"})
        CHECK(script.contains(line) && settings.contains(QString(line).chopped(1)));
    CHECK(!script.contains("Transfinite"));
    // Hexahedra: transfinite, each curve cut by the largest element.
    const QString hex = meshScript("part.brep", match, g, QJsonObject{{"maxSize", 5}, {"elements", "hexahedra"}},
                                   &settings, &error);
    CHECK(hex.contains("Transfinite Curve{l(i)} = Ceil(length / 5 - 1e-9) + 1;") && hex.contains("Recombine Surface{:};")
          && hex.contains("Transfinite Volume{:};"));
    // A face's asked size (a thin wall, refine): a field on its surface.
    QJsonObject sized = g;
    QJsonArray faces = sized["faces"].toArray();
    QJsonObject first = faces[0].toObject();
    first["size"] = 0.5;
    faces[0] = first;
    sized["faces"] = faces;
    int surface = 0;
    for (const auto &[tag, f] : match.faceOfSurface)
        if (f == 1)
            surface = tag;
    const QString fields = meshScript("part.brep", match, sized, QJsonObject{{"maxSize", 5}}, &settings, &error);
    CHECK(fields.contains(QString("Field[1] = Constant;\nField[1].SurfacesList = {%1};\nField[1].VIn = 0.5;").arg(surface))
          && fields.contains("Background Field = 2;"));
}

// Gmsh's hexahedra are cut evenly, every curve at the largest element:
// a face asking smaller (a thin wall, refine) would not get it, and the
// plate's 1.5 mm wall got one element through it (review 2026-11-28).
// Refused, saying which face and what to do; a face asking no smaller
// than the cut is no matter.
CASE(hexahedra_are_refused_where_a_face_asks_smaller_than_their_cut)
{
    QString error, settings;
    const QJsonObject g = geometry();
    const Matching match = gf::gmsh::match(parseMeasured(measures(), &error), g, &error);
    auto sizedFace1 = [&](double size) {
        QJsonObject sized = g;
        QJsonArray faces = sized["faces"].toArray();
        QJsonObject first = faces[0].toObject();
        first["size"] = size;
        faces[0] = first;
        sized["faces"] = faces;
        return sized;
    };
    const QJsonObject hexes{{"maxSize", 5}, {"elements", "hexahedra"}};
    CHECK(meshScript("part.brep", match, sizedFace1(0.5), hexes, &settings, &error).isEmpty());
    CHECK(error == "face 1 asks elements of 0.5 (a thin wall, or refine), but Gmsh's hexahedra are cut evenly at 5 "
                   "throughout: mesh it with tetrahedra, or with a largest element of 0.5 or less");
    error.clear();
    CHECK(!meshScript("part.brep", match, sizedFace1(5), hexes, &settings, &error).isEmpty() && error.isEmpty());
    // finer divides the cut too: 5 / 2 = 2.5, still above 0.5.
    QJsonObject finer = hexes;
    finer["finer"] = 2;
    CHECK(meshScript("part.brep", match, sizedFace1(0.5), finer, &settings, &error).isEmpty());
    CHECK(error.contains("cut evenly at 2.5 throughout"));
}

// A group of solids' size (refine) and regions of space (boxes and balls)
// given to Gmsh as fields (added 2026-12-11; refused before): a constant
// size on a solid's volumes, faces included; a Box and a Ball field, each
// its size inside. Each size divided by finer, as every size is; the
// smallest wins where they meet.
CASE(a_solids_size_and_regions_of_space_are_given_to_gmsh_as_fields)
{
    QString error, settings;
    const QJsonObject g = geometry();
    const Matching match = gf::gmsh::match(parseMeasured(measures(), &error), g, &error);
    QStringList volumes;
    for (const auto &[tag, k] : match.solidOfVolume)
        if (k == 2)
            volumes << QString::number(tag);
    const QJsonObject asked{{"maxSize", 5},
                            {"finer", 2},
                            {"solidSizes", QJsonArray() << QJsonArray{2, 3}},
                            {"regions", QJsonArray{QJsonObject{{"box", QJsonArray{0, 1, 2, 3, 4, 5}}, {"size", 1}},
                                                   QJsonObject{{"ball", QJsonArray{6, 7, 8, 2.5}}, {"size", 0.5}}}}};
    const QString script = meshScript("part.brep", match, g, asked, &settings, &error);
    CHECK(error.isEmpty() && !script.isEmpty());
    CHECK(script.contains(QString("Field[1] = Constant;\nField[1].VolumesList = {%1};\nField[1].VIn = 1.5;\n"
                                  "Field[1].VOut = 1e22;\n")
                              .arg(volumes.join(", "))));
    CHECK(script.contains("Field[2] = Box;\nField[2].VIn = 0.5;\nField[2].VOut = 1e22;\nField[2].XMin = 0;\n"
                          "Field[2].YMin = 1;\nField[2].ZMin = 2;\nField[2].XMax = 3;\nField[2].YMax = 4;\n"
                          "Field[2].ZMax = 5;\n"));
    CHECK(script.contains("Field[3] = Ball;\nField[3].VIn = 0.25;\nField[3].VOut = 1e22;\nField[3].XCenter = 6;\n"
                          "Field[3].YCenter = 7;\nField[3].ZCenter = 8;\nField[3].Radius = 2.5;\n"));
    CHECK(script.contains("Field[4] = Min;\nField[4].FieldsList = {1, 2, 3};\nBackground Field = 4;"));
    // Hexahedra are cut evenly: a solid or region asking smaller than the
    // cut would not get it, refused as a face is.
    QJsonObject hexes{{"maxSize", 5}, {"elements", "hexahedra"}, {"solidSizes", QJsonArray() << QJsonArray{2, 3}}};
    CHECK(meshScript("part.brep", match, g, hexes, &settings, &error).isEmpty());
    CHECK(error == "solid 2 asks elements of 3 (refine), but Gmsh's hexahedra are cut evenly at 5 throughout: mesh "
                   "it with tetrahedra, or with a largest element of 3 or less");
    hexes.remove("solidSizes");
    hexes["regions"] = QJsonArray{QJsonObject{{"ball", QJsonArray{6, 7, 8, 2.5}}, {"size", 1}}};
    CHECK(meshScript("part.brep", match, g, hexes, &settings, &error).isEmpty());
    CHECK(error == "region 1 asks elements of 1, but Gmsh's hexahedra are cut evenly at 5 throughout: mesh it with "
                   "tetrahedra, or with a largest element of 1 or less");
}

CASE(a_parameter_gmsh_is_not_given_is_refused)
{
    QString error, settings;
    const QJsonObject g = geometry();
    const Matching match = gf::gmsh::match(parseMeasured(measures(), &error), g, &error);
    CHECK(meshScript("part.brep", match, g, QJsonObject{{"maxSize", 5}, {"grading", 0.3}}, &settings, &error).isEmpty());
    CHECK(error == "the mesh step's \"grading\" is not one Gmsh is given");
    CHECK(meshScript("part.brep", match, g, QJsonObject{{"maxSize", 5}, {"elements", "prisms"}}, &settings, &error).isEmpty());
    CHECK(error.contains("tetrahedra or hexahedra"));
    CHECK(meshScript("part.brep", match, g, QJsonObject{{"order", 2}}, &settings, &error).isEmpty());
    CHECK(error.contains("no largest element size"));
}

// Gmsh's mesh is held to what the job asked: the kind of elements and
// their order. A setting from outside the job (Mesh.SubdivisionAlgorithm
// in a .gmshrc) made hexahedra of a tetrahedra job, accepted (review
// 2026-11-28).
CASE(a_mesh_of_other_elements_than_asked_is_refused)
{
    QString error;
    auto named = [&](const char *fixture) {
        const QJsonObject g =
            QJsonDocument::fromJson(text(QString("calculix/%1/geometry.json").arg(fixture)).toUtf8()).object();
        return namedMesh(readMsh(QString(GF_FIXTURES) + "/calculix/" + fixture + "/mesh.msh"), g, {"mesher: (test)"},
                         &error);
    };
    const gf::core::ResultsSeries tets = named("box-gmsh-tet-tension"), hexes = named("box-gmsh-hex-force");
    CHECK(error.isEmpty() && !tets.points.empty() && !hexes.points.empty());
    if (tets.points.empty() || hexes.points.empty())
        return;
    CHECK(elementsAsAsked(tets, QJsonObject{{"order", 2}}).isEmpty());  // tetrahedra: the default
    CHECK(elementsAsAsked(hexes, QJsonObject{{"order", 2}, {"elements", "hexahedra"}}).isEmpty());
    CHECK(elementsAsAsked(hexes, QJsonObject{{"order", 2}})
          == "Gmsh made 48 quadratic hexahedra where quadratic tetrahedra were asked (a setting from outside the job?)");
    CHECK(elementsAsAsked(tets, QJsonObject{{"order", 1}}).startsWith("Gmsh made ")
          && elementsAsAsked(tets, QJsonObject{{"order", 1}}).endsWith(
              " quadratic tetrahedra where linear tetrahedra were asked (a setting from outside the job?)"));
}

CASE(gmshs_mesh_is_named_as_gf_mesh_names_its_own)
{
    QString error;
    const QJsonObject g =
        QJsonDocument::fromJson(text("calculix/box-gmsh-tet-tension/geometry.json").toUtf8()).object();
    const gf::core::ResultsSeries s =
        namedMesh(readMsh(QString(GF_FIXTURES) + "/calculix/box-gmsh-tet-tension/mesh.msh"), g, {"mesher: (test)"}, &error);
    CHECK(error.isEmpty() && s.points.size() == 1);
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *grid = s.points.front().grid;
    // Solid1 (nodes, elements), Face1 to Face6 (nodes); no Edge sets.
    std::vector<QString> names;
    for (const gf::core::NamedSet &set : s.sets)
        names.push_back(QString("%1%2").arg(set.name, set.nodes ? " nodes" : " elements"));
    CHECK((names == std::vector<QString>{"Solid1 nodes", "Face1 nodes", "Face2 nodes", "Face3 nodes", "Face4 nodes",
                                         "Face5 nodes", "Face6 nodes", "Solid1 elements"}));
    // Each face's nodes on its plane, by hand (box.geo): 1 x = 0, 2 x = 10,
    // 3 y = 0, 4 y = 20, 5 z = 0, 6 z = 30.
    const int axis[6] = {0, 0, 1, 1, 2, 2};
    const double at[6] = {0, 10, 0, 20, 0, 30};
    for (const gf::core::NamedSet &set : s.sets)
        if (set.name.startsWith("Face")) {
            const int f = set.name.mid(4).toInt();
            bool on = !set.members.empty();
            for (vtkIdType p : set.members) {
                double x[3];
                grid->GetPoint(p, x);
                on = on && std::abs(x[axis[f - 1]] - at[f - 1]) < 1e-9;
            }
            CHECK(on);
        }
    // The geometry's measures as gf_mesh hands them on, and the edges'
    // segments, each on its edge's line between its ends.
    vtkFieldData *fd = grid->GetFieldData();
    for (const char *a : {"face kind", "face area", "face centre", "face thickness", "edge ends", "edge straight",
                          "edge segments", "solid volume", "solid centre"})
        CHECK(fd->GetAbstractArray(a));
    vtkDataArray *segments = fd->GetArray("edge segments"), *ends = fd->GetArray("edge ends");
    CHECK(segments && ends && ends->GetNumberOfTuples() == 12);
    if (!segments || !ends)
        return;
    std::set<int> edges;
    bool onLine = segments->GetNumberOfTuples() > 0;
    for (vtkIdType k = 0; k < segments->GetNumberOfTuples(); ++k) {
        const int e = int(segments->GetComponent(k, 0));
        edges.insert(e);
        for (int end = 1; end <= 2; ++end) {
            double x[3];
            grid->GetPoint(vtkIdType(segments->GetComponent(k, end)), x);
            double a[3], b[3];
            for (int d = 0; d < 3; ++d) {
                a[d] = ends->GetComponent(e - 1, d);
                b[d] = ends->GetComponent(e - 1, 3 + d);
            }
            // On the segment from a to b: the distance through x is the
            // distance from a to b.
            auto dist = [](const double *p, const double *q) {
                return std::sqrt(std::pow(p[0] - q[0], 2) + std::pow(p[1] - q[1], 2) + std::pow(p[2] - q[2], 2));
            };
            onLine = onLine && std::abs(dist(a, x) + dist(x, b) - dist(a, b)) < 1e-9;
        }
    }
    CHECK(onLine && edges.size() == 12);
    // And chained through every node of the mesh on the edge (a quadratic
    // edge's middle nodes too): as many segments as nodes less one.
    for (int e = 1; e <= 12; ++e) {
        double a[3], b[3];
        for (int d = 0; d < 3; ++d) {
            a[d] = ends->GetComponent(e - 1, d);
            b[d] = ends->GetComponent(e - 1, 3 + d);
        }
        auto dist = [](const double *p, const double *q) {
            return std::sqrt(std::pow(p[0] - q[0], 2) + std::pow(p[1] - q[1], 2) + std::pow(p[2] - q[2], 2));
        };
        std::set<vtkIdType> onEdge, chained;
        for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p) {
            double x[3];
            grid->GetPoint(p, x);
            if (std::abs(dist(a, x) + dist(x, b) - dist(a, b)) < 1e-9)
                onEdge.insert(p);
        }
        int count = 0;
        for (vtkIdType k = 0; k < segments->GetNumberOfTuples(); ++k)
            if (int(segments->GetComponent(k, 0)) == e) {
                ++count;
                chained.insert(vtkIdType(segments->GetComponent(k, 1)));
                chained.insert(vtkIdType(segments->GetComponent(k, 2)));
            }
        CHECK(chained == onEdge && count == int(onEdge.size()) - 1);
    }
    CHECK(s.provenance.first() == "mesher: (test)");
}

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
