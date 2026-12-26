#include "gmsh/GmshJob.h"

#include "gmsh/MshToVtk.h"

#include <QJsonArray>
#include <QRegularExpression>

#include <vtkCellType.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkIntArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkStringArray.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace gf::gmsh {

QString measureScript(const QString &brep)
{
    // Each measure printed to 17 digits, so nothing is lost on the way.
    return QString(R"(// Written by GridForge: the geometry measured, for naming Gmsh's mesh as
// GridForge numbers the geometry (src/gmsh/GmshJob.h).
SetFactory("OpenCASCADE");
Merge "%1";
v() = Volume{:};
For i In {0:#v()-1}
  m = Mass Volume{v(i)};
  c() = CenterOfMass Volume{v(i)};
  Printf("gridforge volume %g %.17g %.17g %.17g %.17g", v(i), m, c(0), c(1), c(2));
  b() = Boundary{Volume{v(i)};};
  For j In {0:#b()-1}
    Printf("gridforge bound volume %g %g", v(i), Fabs(b(j)));
  EndFor
EndFor
s() = Surface{:};
For i In {0:#s()-1}
  m = Mass Surface{s(i)};
  c() = CenterOfMass Surface{s(i)};
  Printf("gridforge surface %g %.17g %.17g %.17g %.17g", s(i), m, c(0), c(1), c(2));
  b() = Boundary{Surface{s(i)};};
  For j In {0:#b()-1}
    Printf("gridforge bound surface %g %g", s(i), Fabs(b(j)));
  EndFor
EndFor
l() = Curve{:};
For i In {0:#l()-1}
  m = Mass Curve{l(i)};
  c() = CenterOfMass Curve{l(i)};
  Printf("gridforge curve %g %.17g %.17g %.17g %.17g", l(i), m, c(0), c(1), c(2));
EndFor
Printf("gridforge counted %g %g %g", #v(), #s(), #l());
)")
        .arg(brep);
}

Measured parseMeasured(const QString &output, QString *error)
{
    Measured m;
    std::map<int, MeasuredEntity *> volumes, surfaces;
    bool counted = false;
    int nv = 0, ns = 0, nc = 0;
    // Bounds may come before or after the entity they name in principle;
    // kept aside and added after.
    std::vector<std::pair<bool, std::pair<int, int>>> bounds;  // (volume?, (owner, bound))
    for (const QString &raw : output.split('\n')) {
        const QString line = raw.trimmed();
        if (!line.startsWith("gridforge "))
            continue;
        const QStringList f = line.split(' ', Qt::SkipEmptyParts);
        auto number = [&](int k, bool *ok) { return f.value(k).toDouble(ok); };
        bool ok = true, all = true;
        if (f.size() == 7 && (f[1] == "volume" || f[1] == "surface" || f[1] == "curve")) {
            MeasuredEntity e;
            e.tag = f[2].toInt(&ok);
            all = all && ok;
            e.size = number(3, &ok);
            all = all && ok;
            for (int k = 0; k < 3; ++k) {
                e.centre[size_t(k)] = number(4 + k, &ok);
                all = all && ok;
            }
            if (!all) {
                *error = "Gmsh's measures cannot be read: " + line;
                return {};
            }
            (f[1] == "volume" ? m.volumes : f[1] == "surface" ? m.surfaces : m.curves).push_back(e);
        } else if (f.size() == 5 && f[1] == "bound" && (f[2] == "volume" || f[2] == "surface")) {
            bool a = false, b = false;
            const int owner = f[3].toInt(&a), bound = f[4].toInt(&b);
            if (!a || !b) {
                *error = "Gmsh's measures cannot be read: " + line;
                return {};
            }
            bounds.push_back({f[2] == "volume", {owner, bound}});
        } else if (f.size() == 5 && f[1] == "counted") {
            bool a = false, b = false, c = false;
            nv = f[2].toInt(&a);
            ns = f[3].toInt(&b);
            nc = f[4].toInt(&c);
            counted = a && b && c;
        } else {
            *error = "Gmsh's measures cannot be read: " + line;
            return {};
        }
    }
    if (!counted || int(m.volumes.size()) != nv || int(m.surfaces.size()) != ns || int(m.curves.size()) != nc) {
        *error = "Gmsh did not finish measuring the geometry";
        return {};
    }
    for (MeasuredEntity &v : m.volumes)
        volumes[v.tag] = &v;
    for (MeasuredEntity &s : m.surfaces)
        surfaces[s.tag] = &s;
    for (const auto &[isVolume, pair] : bounds) {
        auto &owners = isVolume ? volumes : surfaces;
        const auto it = owners.find(pair.first);
        if (it == owners.end()) {
            *error = QString("Gmsh's measures name %1 %2, which they do not measure")
                         .arg(isVolume ? "volume" : "surface")
                         .arg(pair.first);
            return {};
        }
        it->second->bounds.push_back(pair.second);
    }
    return m;
}

namespace {

std::array<double, 3> point(const QJsonValue &v)
{
    const QJsonArray a = v.toArray();
    return {a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble()};
}

double distance(const std::array<double, 3> &a, const std::array<double, 3> &b)
{
    return std::sqrt(std::pow(a[0] - b[0], 2) + std::pow(a[1] - b[1], 2) + std::pow(a[2] - b[2], 2));
}

// Alike to rounding: the size within a millionth of it, the centre within
// a millionth of the entity's own length (the root of an area, the cube
// root of a volume), as study spec 4.2 matches a face.
bool alike(double sizeA, const std::array<double, 3> &a, double sizeB, const std::array<double, 3> &b, double power)
{
    const double scale = std::pow(std::abs(sizeB), power);
    return std::abs(sizeA - sizeB) <= 1e-6 * std::abs(sizeB) && distance(a, b) <= 1e-6 * scale + 1e-12;
}

QString near(const std::array<double, 3> &c)
{
    auto n = [](double x) { return QString::number(std::abs(x) < 1e-9 ? 0 : x, 'g', 6); };
    return QString("(%1, %2, %3)").arg(n(c[0]), n(c[1]), n(c[2]));
}

} // namespace

Matching match(const Measured &measured, const QJsonObject &geometry, QString *error)
{
    Matching m;
    const QJsonArray solids = geometry["solids"].toArray(), faces = geometry["faces"].toArray(),
                     edges = geometry["edges"].toArray();
    auto fail = [&](const QString &why) {
        *error = why;
        return Matching{};
    };

    // Volumes: by volume and centre. Two alike would be one solid twice,
    // which GridForge refuses as overlapping before Gmsh is run.
    std::set<int> taken;
    for (const MeasuredEntity &v : measured.volumes) {
        std::vector<int> found;
        for (int k = 0; k < solids.size(); ++k) {
            const QJsonObject s = solids[k].toObject();
            if (alike(v.size, v.centre, s["volume"].toDouble(), point(s["centre"]), 1.0 / 3))
                found.push_back(k + 1);
        }
        if (found.size() != 1)
            return fail(QString("Gmsh's volume %1 (%2 at %3) is %4 of GridForge's solids")
                            .arg(v.tag)
                            .arg(v.size, 0, 'g', 6)
                            .arg(near(v.centre))
                            .arg(found.empty() ? QString("none") : QString("%1").arg(found.size())));
        if (!taken.insert(found[0]).second)
            return fail(QString("Gmsh's volumes %1 and another are both solid %2").arg(v.tag).arg(found[0]));
        m.solidOfVolume[v.tag] = found[0];
    }
    for (int k = 1; k <= solids.size(); ++k)
        if (!taken.count(k))
            return fail(QString("Gmsh has no volume for solid %1").arg(k));

    // Surfaces: by area and centre; alike ones by the solids they bound.
    std::map<int, std::set<int>> solidsOfSurface;
    for (const MeasuredEntity &v : measured.volumes)
        for (int s : v.bounds)
            solidsOfSurface[s].insert(m.solidOfVolume[v.tag]);
    taken.clear();
    for (const MeasuredEntity &s : measured.surfaces) {
        std::vector<int> found;
        for (int f = 0; f < faces.size(); ++f) {
            const QJsonObject face = faces[f].toObject();
            if (alike(s.size, s.centre, face["area"].toDouble(), point(face["centre"]), 0.5))
                found.push_back(f + 1);
        }
        if (found.size() > 1) {
            std::vector<int> owned;
            for (int f : found) {
                std::set<int> owners;
                for (const QJsonValue &k : faces[f - 1].toObject()["solids"].toArray())
                    owners.insert(k.toInt());
                if (owners == solidsOfSurface[s.tag])
                    owned.push_back(f);
            }
            found = owned;
        }
        if (found.size() != 1)
            return fail(QString("Gmsh's surface %1 (%2 at %3) is %4 of GridForge's faces")
                            .arg(s.tag)
                            .arg(s.size, 0, 'g', 6)
                            .arg(near(s.centre))
                            .arg(found.empty() ? QString("none") : QString("%1").arg(found.size())));
        if (!taken.insert(found[0]).second)
            return fail(QString("Gmsh's surface %1 and another are both face %2").arg(s.tag).arg(found[0]));
        m.faceOfSurface[s.tag] = found[0];
    }
    for (int f = 1; f <= faces.size(); ++f)
        if (!taken.count(f))
            return fail(QString("Gmsh has no surface for face %1").arg(f));

    // Curves: by length and centre; alike ones by the faces they bound.
    std::map<int, std::set<int>> facesOfCurve;
    for (const MeasuredEntity &s : measured.surfaces)
        for (int c : s.bounds)
            facesOfCurve[c].insert(m.faceOfSurface[s.tag]);
    taken.clear();
    for (const MeasuredEntity &c : measured.curves) {
        std::vector<int> found;
        for (int e = 0; e < edges.size(); ++e) {
            const QJsonObject edge = edges[e].toObject();
            if (edge["length"].toDouble() > 0
                && alike(c.size, c.centre, edge["length"].toDouble(), point(edge["centre"]), 1))
                found.push_back(e + 1);
        }
        if (found.size() > 1) {
            std::vector<int> owned;
            for (int e : found) {
                std::set<int> owners;
                for (const QJsonValue &f : edges[e - 1].toObject()["faces"].toArray())
                    owners.insert(f.toInt());
                if (owners == facesOfCurve[c.tag])
                    owned.push_back(e);
            }
            found = owned;
        }
        if (found.size() != 1)
            return fail(QString("Gmsh's curve %1 (%2 long at %3) is %4 of GridForge's edges")
                            .arg(c.tag)
                            .arg(c.size, 0, 'g', 6)
                            .arg(near(c.centre))
                            .arg(found.empty() ? QString("none") : QString("%1").arg(found.size())));
        if (!taken.insert(found[0]).second)
            return fail(QString("Gmsh's curve %1 and another are both edge %2").arg(c.tag).arg(found[0]));
        m.edgeOfCurve[c.tag] = found[0];
    }
    for (int e = 1; e <= edges.size(); ++e)
        if (!taken.count(e) && edges[e - 1].toObject()["length"].toDouble() > 0)
            return fail(QString("Gmsh has no curve for edge %1").arg(e));
    return m;
}

QString meshScript(const QString &brep, const Matching &matching, const QJsonObject &geometry,
                   const QJsonObject &parameters, QString *settings, QString *error)
{
    const double maxSize = parameters["maxSize"].toDouble();
    const int order = parameters.contains("order") ? parameters["order"].toInt() : 1;
    const double finer = parameters.contains("finer") ? parameters["finer"].toDouble() : 1;
    if (!(maxSize > 0)) {
        *error = "the mesh step has no largest element size (maxSize)";
        return {};
    }
    if (order != 1 && order != 2) {
        *error = QString("the mesh step's order is %1; Gmsh is asked for 1 or 2").arg(order);
        return {};
    }
    if (!(finer >= 1)) {
        *error = QString("the mesh step's finer is %1; it divides every size, and is 1 or more").arg(finer);
        return {};
    }
    const QString elements = parameters.contains("elements") ? parameters["elements"].toString() : "tetrahedra";
    if (elements != "tetrahedra" && elements != "hexahedra") {
        *error = QString("the mesh step's elements are \"%1\"; Gmsh is asked for tetrahedra or hexahedra").arg(elements);
        return {};
    }
    for (const QString &key : parameters.keys())
        if (!QStringList{"maxSize", "order", "finer", "throughWall", "refine", "faceSizes", "solidSizes", "regions",
                         "apart", "toolkit", "elements"}
                 .contains(key)) {
            *error = QString("the mesh step's \"%1\" is not one Gmsh is given").arg(key);
            return {};
        }

    // A group of solids' size (refine) and regions of space, each over
    // finer as every size is (the faces' sizes arrive so already).
    std::vector<std::pair<int, double>> solidSizes;
    for (const QJsonValue &pair : parameters["solidSizes"].toArray())
        solidSizes.push_back({pair.toArray().at(0).toInt(), pair.toArray().at(1).toDouble() / finer});
    const QJsonArray regions = parameters["regions"].toArray();

    // Hexahedra are cut evenly, every curve at the largest element: a face
    // asking smaller would not get it (review 2026-11-28: the plate's
    // 1.5 mm wall, one element through), so it is refused.
    if (elements == "hexahedra") {
        const double cut = maxSize / finer;
        const QJsonArray faces = geometry.value("faces").toArray();
        for (int f = 1; f <= faces.size(); ++f)
            if (const double size = faces[f - 1].toObject().value("size").toDouble(); size > 0 && size < cut) {
                *error = QString("face %1 asks elements of %2 (a thin wall, or refine), but Gmsh's hexahedra are cut "
                                 "evenly at %3 throughout: mesh it with tetrahedra, or with a largest element of %2 "
                                 "or less")
                             .arg(f)
                             .arg(QString::number(size, 'g', 6), QString::number(cut, 'g', 6));
                return {};
            }
        auto refuse = [&](const QString &what, double size, const QString &why) {
            *error = QString("%1 asks elements of %2%3, but Gmsh's hexahedra are cut evenly at %4 throughout: mesh it "
                             "with tetrahedra, or with a largest element of %2 or less")
                         .arg(what, QString::number(size, 'g', 6), why, QString::number(cut, 'g', 6));
            return QString();
        };
        for (const auto &[k, size] : solidSizes)
            if (size < cut)
                return refuse(QString("solid %1").arg(k), size, " (refine)");
        for (qsizetype i = 0; i < regions.size(); ++i)
            if (const double size = regions[i].toObject()["size"].toDouble() / finer; size < cut)
                return refuse(QString("region %1").arg(i + 1), size, {});
    }

    auto list = [](const std::vector<int> &tags) {
        QStringList s;
        for (int t : tags)
            s << QString::number(t);
        return s.join(", ");
    };
    QString text = QString("// Written by GridForge: Gmsh's mesh of the geometry, its groups named as\n"
                           "// GridForge numbers the geometry (src/gmsh/GmshJob.h).\n"
                           "SetFactory(\"OpenCASCADE\");\nMerge \"%1\";\n")
                       .arg(brep);
    std::map<int, std::vector<int>> volumesOf, surfacesOf, curvesOf;
    for (const auto &[tag, k] : matching.solidOfVolume)
        volumesOf[k].push_back(tag);
    for (const auto &[tag, f] : matching.faceOfSurface)
        surfacesOf[f].push_back(tag);
    for (const auto &[tag, e] : matching.edgeOfCurve)
        curvesOf[e].push_back(tag);
    for (const auto &[k, tags] : volumesOf)
        text += QString("Physical Volume(\"Solid%1\") = {%2};\n").arg(k).arg(list(tags));
    for (const auto &[f, tags] : surfacesOf)
        text += QString("Physical Surface(\"Face%1\") = {%2};\n").arg(f).arg(list(tags));
    for (const auto &[e, tags] : curvesOf)
        text += QString("Physical Curve(\"Edge%1\") = {%2};\n").arg(e).arg(list(tags));

    // The sizes the recipe asks on faces (thin walls, refine), each a
    // constant field on its surfaces; the smallest wins where they meet.
    std::map<double, std::vector<int>> bySize;
    const QJsonArray faces = geometry["faces"].toArray();
    for (const auto &[tag, f] : matching.faceOfSurface)
        if (const double size = faces[f - 1].toObject()["size"].toDouble(); size > 0)
            bySize[size].push_back(tag);
    int field = 0;
    QStringList fields;
    for (const auto &[size, tags] : bySize) {
        ++field;
        text += QString("Field[%1] = Constant;\nField[%1].SurfacesList = {%2};\nField[%1].VIn = %3;\n"
                        "Field[%1].VOut = 1e22;\n")
                    .arg(field)
                    .arg(list(tags))
                    .arg(QString::number(size, 'g', 17));
        fields << QString::number(field);
    }
    for (const auto &[k, size] : solidSizes) {
        // The solid's volumes, their faces included (IncludeBoundary, 1 by
        // default), as GridForge's mesher meshes a refined solid.
        ++field;
        text += QString("Field[%1] = Constant;\nField[%1].VolumesList = {%2};\nField[%1].VIn = %3;\n"
                        "Field[%1].VOut = 1e22;\n")
                    .arg(field)
                    .arg(list(volumesOf[k]))
                    .arg(QString::number(size, 'g', 17));
        fields << QString::number(field);
    }
    for (const QJsonValue &v : regions) {
        const QJsonObject r = v.toObject();
        const QString size = QString::number(r["size"].toDouble() / finer, 'g', 17);
        auto at = [&](const char *shape, int i) { return QString::number(r[shape].toArray().at(i).toDouble(), 'g', 17); };
        ++field;
        if (r.contains("box"))
            text += QString("Field[%1] = Box;\nField[%1].VIn = %2;\nField[%1].VOut = 1e22;\nField[%1].XMin = %3;\n"
                            "Field[%1].YMin = %4;\nField[%1].ZMin = %5;\nField[%1].XMax = %6;\nField[%1].YMax = %7;\n"
                            "Field[%1].ZMax = %8;\n")
                        .arg(field)
                        .arg(size, at("box", 0), at("box", 1), at("box", 2), at("box", 3), at("box", 4), at("box", 5));
        else
            text += QString("Field[%1] = Ball;\nField[%1].VIn = %2;\nField[%1].VOut = 1e22;\nField[%1].XCenter = %3;\n"
                            "Field[%1].YCenter = %4;\nField[%1].ZCenter = %5;\nField[%1].Radius = %6;\n")
                        .arg(field)
                        .arg(size, at("ball", 0), at("ball", 1), at("ball", 2), at("ball", 3));
        fields << QString::number(field);
    }
    if (field > 0) {
        ++field;
        text += QString("Field[%1] = Min;\nField[%1].FieldsList = {%2};\nBackground Field = %1;\n")
                    .arg(field)
                    .arg(fields.join(", "));
    }

    // Hexahedra: Gmsh's transfinite meshing, every curve cut into as many
    // equal pieces as the largest element needs, every surface a grid of
    // quadrilaterals, every volume of hexahedra. Only a block of six
    // four-sided faces (and its opposite edges cut alike) takes it; Gmsh
    // says which surface or volume does not.
    if (elements == "hexahedra")
        text += QString("l() = Curve{:};\nFor i In {0:#l()-1}\n  length = Mass Curve{l(i)};\n"
                        "  Transfinite Curve{l(i)} = Ceil(length / %1 - 1e-9) + 1;\nEndFor\n"
                        "Transfinite Surface{:};\nRecombine Surface{:};\nTransfinite Volume{:};\n")
                    .arg(QString::number(maxSize / finer, 'g', 17));

    // Every setting the mesh depends on, given: Gmsh 4.14's defaults where
    // GridForge has no reason to differ, one thread so that the same job
    // always gives the same mesh (study spec 2.3).
    const QString largest = QString::number(maxSize / finer, 'g', 17);
    const QStringList options = {
        "Mesh.MeshSizeMax = " + largest,
        "Mesh.MeshSizeMin = 0",
        "Mesh.MeshSizeFactor = 1",
        "Mesh.MeshSizeFromPoints = 0",
        // As fine round a curve as GridForge's own mesher (half its radius,
        // 4 pi elements to a turn): with none, a hole's edge had 7 nodes for
        // 12, and its peak stress was the mesh's (review 2026-12-26). A grid
        // of hexahedra takes its sizes from its curves alone.
        QString("Mesh.MeshSizeFromCurvature = %1").arg(elements == "hexahedra" ? 0 : qRound(4 * M_PI * finer)),
        "Mesh.MeshSizeExtendFromBoundary = 1",
        "Mesh.Algorithm = 6",
        "Mesh.Algorithm3D = 1",
        "Mesh.Optimize = 1",
        "Mesh.OptimizeNetgen = 0",
        QString("Mesh.ElementOrder = %1").arg(order),
        // 20-node hexahedra, not 27: ccx has no 27-node one.
        "Mesh.SecondOrderIncomplete = 1",
        "Mesh.SecondOrderLinear = 0",
        "Mesh.HighOrderOptimize = 0",
        "Mesh.RandomSeed = 1",
        "General.NumThreads = 1",
        "Mesh.SaveAll = 0",
    };
    for (const QString &o : options)
        text += o + ";\n";
    if (settings)
        *settings = "settings: " + options.join(", ");
    return text;
}

gf::core::ResultsSeries namedMesh(const MshFile &msh, const QJsonObject &geometry, const QStringList &provenance,
                                  QString *error)
{
    gf::core::ResultsSeries series = toSeries(msh, "mesh.msh", error);
    if (!error->isEmpty())
        return {};
    vtkUnstructuredGrid *grid = series.points.front().grid;
    // Tetrahedra or hexahedra, as asked; never a mix.
    std::set<int> types;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
        types.insert(grid->GetCellType(c));
    const std::set<std::set<int>> asked = {{VTK_TETRA}, {VTK_QUADRATIC_TETRA}, {VTK_HEXAHEDRON},
                                           {VTK_QUADRATIC_HEXAHEDRON}};
    if (!asked.count(types)) {
        *error = "Gmsh made other elements than the tetrahedra or hexahedra it was asked for";
        return {};
    }

    // The edges: from each Edge<n> group's line elements, each split at its
    // middle node, as gf_mesh hands them on; the Edge<n> sets themselves
    // are not gf_mesh's, and go.
    std::map<long long, vtkIdType> pointOf;
    vtkDataArray *nodeIds = grid->GetPointData()->GetArray("node id");
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p)
        pointOf[static_cast<long long>(nodeIds->GetTuple1(p))] = p;
    std::map<std::pair<int, int>, int> edgeOfEntity;  // (dimension 1, tag) -> edge
    std::map<int, QString> names;
    for (const MshPhysicalName &n : msh.physicalNames)
        if (n.dimension == 1)
            names[n.tag] = n.name;
    for (const MshEntity &e : msh.entities)
        if (e.dimension == 1)
            for (int p : e.physicalTags)
                if (const QRegularExpressionMatch m = QRegularExpression("^Edge(\\d+)$").match(names[p]); m.hasMatch())
                    edgeOfEntity[{1, e.tag}] = m.captured(1).toInt();
    std::set<std::array<vtkIdType, 3>> segments;
    for (const MshElement &el : msh.elements) {
        if (el.type != MshElementType::Line2 && el.type != MshElementType::Line3)
            continue;
        const auto at = edgeOfEntity.find({1, el.entityTag});
        if (at == edgeOfEntity.end())
            continue;
        std::vector<vtkIdType> pts;
        for (long long tag : el.nodes) {
            const auto p = pointOf.find(tag);
            if (p == pointOf.end()) {
                *error = QString("Gmsh's edge element %1 has a node no volume element has").arg(el.tag);
                return {};
            }
            pts.push_back(p->second);
        }
        auto add = [&](vtkIdType a, vtkIdType b) {
            segments.insert({vtkIdType(at->second), std::min(a, b), std::max(a, b)});
        };
        if (pts.size() == 3) {  // Gmsh's line3: the ends, then the middle
            add(pts[0], pts[2]);
            add(pts[2], pts[1]);
        } else {
            add(pts[0], pts[1]);
        }
    }
    series.sets.erase(std::remove_if(series.sets.begin(), series.sets.end(),
                                     [](const gf::core::NamedSet &s) { return s.name.startsWith("Edge"); }),
                      series.sets.end());

    vtkFieldData *fd = grid->GetFieldData();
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
    for (const QJsonValue &v : geometry["edges"].toArray()) {
        const QJsonArray e = v.toObject()["ends"].toArray();
        double ends[6];
        for (int k = 0; k < 6; ++k)
            ends[k] = e.at(k).toDouble();
        edgeEnds->InsertNextTypedTuple(ends);
        edgeStraight->InsertNextValue(v.toObject()["straight"].toBool() ? 1 : 0);
    }
    vtkNew<vtkStringArray> faceKind;
    faceKind->SetName("face kind");
    vtkNew<vtkDoubleArray> faceArea, faceCentre, faceThickness;
    faceArea->SetName("face area");
    faceCentre->SetName("face centre");
    faceCentre->SetNumberOfComponents(3);
    faceThickness->SetName("face thickness");
    for (const QJsonValue &v : geometry["faces"].toArray()) {
        const QJsonObject f = v.toObject();
        faceKind->InsertNextValue(f["kind"].toString().toStdString());
        faceArea->InsertNextValue(f["area"].toDouble());
        faceCentre->InsertNextTypedTuple(point(f["centre"]).data());
        faceThickness->InsertNextValue(f["thickness"].toDouble());
    }
    vtkNew<vtkDoubleArray> solidVolume, solidCentre;
    solidVolume->SetName("solid volume");
    solidCentre->SetName("solid centre");
    solidCentre->SetNumberOfComponents(3);
    for (const QJsonValue &v : geometry["solids"].toArray()) {
        solidVolume->InsertNextValue(v.toObject()["volume"].toDouble());
        solidCentre->InsertNextTypedTuple(point(v.toObject()["centre"]).data());
    }
    for (vtkAbstractArray *a : std::initializer_list<vtkAbstractArray *>{
             edgeSegments, edgeEnds, edgeStraight, faceThickness, solidVolume, solidCentre, faceKind, faceArea,
             faceCentre})
        fd->AddArray(a);

    // Every face and solid of the geometry has its set, as gf_mesh's mesh
    // has (a set Gmsh left empty would be a face with no nodes).
    const int faces = int(geometry["faces"].toArray().size()), solids = int(geometry["solids"].toArray().size());
    std::set<QString> have;
    for (const gf::core::NamedSet &s : series.sets)
        have.insert(s.name);
    for (int f = 1; f <= faces; ++f)
        if (!have.count(QString("Face%1").arg(f))) {
            *error = QString("Gmsh's mesh has no nodes on face %1").arg(f);
            return {};
        }
    for (int k = 1; k <= solids; ++k)
        if (!have.count(QString("Solid%1").arg(k))) {
            *error = QString("Gmsh's mesh has no elements in solid %1").arg(k);
            return {};
        }
    // Ordered as gf_mesh orders them: the solids' sets, then the faces',
    // node sets first, each by its number.
    auto rank = [](const gf::core::NamedSet &s) {
        const bool solid = s.name.startsWith("Solid");
        return std::tuple{!s.nodes, !solid, s.name.mid(solid ? 5 : 4).toInt()};
    };
    std::stable_sort(series.sets.begin(), series.sets.end(),
                     [&](const gf::core::NamedSet &a, const gf::core::NamedSet &b) { return rank(a) < rank(b); });

    series.provenance = provenance + series.provenance.filter(QRegularExpression("^(format|model|node order):"));
    vtkNew<vtkStringArray> lines;
    lines->SetName("provenance");
    for (const QString &line : series.provenance)
        lines->InsertNextValue(line.toStdString());
    fd->RemoveArray("provenance");
    fd->AddArray(lines);
    return series;
}

QString elementsAsAsked(const gf::core::ResultsSeries &mesh, const QJsonObject &parameters)
{
    const QString elements = parameters.value("elements").toString("tetrahedra");
    const int order = parameters.value("order").toInt(1);
    const int asked = elements == "hexahedra" ? (order == 2 ? VTK_QUADRATIC_HEXAHEDRON : VTK_HEXAHEDRON)
                                              : (order == 2 ? VTK_QUADRATIC_TETRA : VTK_TETRA);
    auto words = [](int type) {
        switch (type) {
        case VTK_TETRA: return QString("linear tetrahedra");
        case VTK_QUADRATIC_TETRA: return QString("quadratic tetrahedra");
        case VTK_HEXAHEDRON: return QString("linear hexahedra");
        case VTK_QUADRATIC_HEXAHEDRON: return QString("quadratic hexahedra");
        default: return QString("cells of VTK type %1").arg(type);
        }
    };
    vtkUnstructuredGrid *grid = mesh.points.empty() ? nullptr : mesh.points.front().grid.Get();
    std::map<int, vtkIdType> made;
    for (vtkIdType c = 0; grid && c < grid->GetNumberOfCells(); ++c)
        ++made[grid->GetCellType(c)];
    made.erase(asked);
    if (made.empty())
        return {};
    QStringList other;
    for (const auto &[type, count] : made)
        other << QString("%1 %2").arg(count).arg(words(type));
    return QString("Gmsh made %1 where %2 were asked (a setting from outside the job?)")
        .arg(other.join(" and "), words(asked));
}

} // namespace gf::gmsh
