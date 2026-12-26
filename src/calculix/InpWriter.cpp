#include "calculix/InpWriter.h"

#include "core/ApplicationInfo.h"
#include "core/Setup.h"
#include "core/FileWrite.h"

#include <QRegularExpression>

#include <QSaveFile>

#include <vtkCellData.h>
#include <vtkCellType.h>
#include <vtkDataArray.h>
#include <vtkPointData.h>

#include <charconv>
#include <set>
#include <array>
#include <algorithm>
#include <map>
#include <vector>

namespace gf::calculix {

namespace {

// A VTK cell as a ccx solid element: for each of the element's nodes in
// ccx's order (its manual's element pages), the cell's point in VTK's.
// Each proven by ccx solving a fixture to its hand answer (box-gfmesh,
// box-gmsh-*).
struct Solid {
    int cell;
    const char *keyword;
    std::vector<int> order;
};

const std::vector<Solid> &solids()
{
    static const std::vector<Solid> all = {
        {VTK_TETRA, "C3D4", {0, 1, 2, 3}},
        {VTK_QUADRATIC_TETRA, "C3D10", {0, 1, 2, 3, 4, 5, 6, 7, 8, 9}},
        {VTK_HEXAHEDRON, "C3D8", {0, 1, 2, 3, 4, 5, 6, 7}},
        // ccx's edge middles go round the bottom, the top, then up, as VTK's.
        {VTK_QUADRATIC_HEXAHEDRON, "C3D20", {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19}},
        // VTK's linear wedge has its base triangle facing out of it, ccx's
        // into it: the base and the top each turned over.
        {VTK_WEDGE, "C3D6", {0, 2, 1, 3, 5, 4}},
        // VTK's quadratic wedge faces the other way from its linear one,
        // as ccx's does: the same order.
        {VTK_QUADRATIC_WEDGE, "C3D15", {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14}},
    };
    return all;
}

const Solid *solidFor(int cell)
{
    for (const Solid &s : solids())
        if (s.cell == cell)
            return &s;
    return nullptr;
}

} // namespace

QString inpNumber(double x)
{
    if (x == 0)
        return "0";
    // The shortest text that reads back exactly, if it fits in 20
    // characters; ccx 2.23 refuses a number with an exponent longer than
    // 21 (tried 2026-11-17). Else as many digits as 20 characters hold.
    char buffer[40];
    auto result = std::to_chars(buffer, buffer + sizeof buffer, x);
    for (int digits = 16; result.ptr - buffer > 20 && digits > 0; --digits)
        result = std::to_chars(buffer, buffer + sizeof buffer, x, std::chars_format::general, digits);
    return QString::fromLatin1(buffer, static_cast<int>(result.ptr - buffer));
}

namespace {

QString cellName(int type)
{
    static const std::map<int, QString> names = {
        {VTK_VERTEX, "vertex"},       {VTK_LINE, "line"},
        {VTK_TRIANGLE, "triangle"},   {VTK_QUAD, "quadrilateral"},
        {VTK_HEXAHEDRON, "hexahedron"}, {VTK_WEDGE, "wedge"},
        {VTK_PYRAMID, "pyramid"},     {VTK_QUADRATIC_HEXAHEDRON, "quadratic hexahedron"},
        {VTK_QUADRATIC_WEDGE, "quadratic wedge"}, {VTK_QUADRATIC_TRIANGLE, "quadratic triangle"},
        {VTK_QUADRATIC_QUAD, "quadratic quadrilateral"}, {VTK_QUADRATIC_EDGE, "quadratic line"},
    };
    const auto it = names.find(type);
    return it != names.end() ? it->second : QString("VTK cell type %1").arg(type);
}

// The id of each point or cell: the grid's array of that name, or the
// place counted from 1.
long long idOf(vtkDataArray *ids, vtkIdType at)
{
    return ids ? static_cast<long long>(ids->GetTuple1(at)) : static_cast<long long>(at + 1);
}

} // namespace

const std::vector<int> *ccxOrder(int vtkCellType)
{
    const Solid *s = solidFor(vtkCellType);
    return s ? &s->order : nullptr;
}

QString inpName(const QString &name)
{
    QString out = name;
    // A star begins a keyword or a comment: the support of a group "*clamp"
    // was a keyword ccx did not know, and held nothing (review 2026-12-26).
    for (QChar &c : out)
        if (c == ' ' || c == ',' || c == '*' || c == '"' || c.category() == QChar::Other_Control)
            c = '_';
    // ccx reads a set's name as a number first, by its first ten letters:
    // a group "7" was node 7 (review 2026-12-23).
    static const QRegularExpression number("^[+-]?[0-9]+$");
    if (number.match(out.left(10)).hasMatch())
        out.prepend("SET_");
    return out;
}

QString meshInp(const gf::core::ResultsSeries &mesh, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QString();
    };
    if (mesh.points.empty() || !mesh.points.front().grid)
        return fail("no mesh to write");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    vtkDataArray *nodeIds = grid->GetPointData()->GetArray("node id");
    vtkDataArray *elementIds = grid->GetCellData()->GetArray("element id");

    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        const int type = grid->GetCellType(c);
        if (!solidFor(type))
            return fail(QString("a %1 is not written to a CalculiX deck yet; tetrahedra, hexahedra and wedges are")
                            .arg(cellName(type)));
    }
    // A cube's face met by two triangles (a core of cubes in a shell of
    // tetrahedra, for a finite-volume solver) joins nothing in a deck:
    // CalculiX would take the cube and the tetrahedra as unconnected.
    {
        std::set<std::array<vtkIdType, 3>> triangles;
        static const int sides[4][3] = {{0, 1, 3}, {1, 2, 3}, {2, 0, 3}, {0, 2, 1}};
        for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
            if (grid->GetCellType(c) == VTK_TETRA) {
                vtkIdType n;
                const vtkIdType *p;
                grid->GetCellPoints(c, n, p);
                for (const auto &side : sides) {
                    std::array<vtkIdType, 3> key{p[side[0]], p[side[1]], p[side[2]]};
                    std::sort(key.begin(), key.end());
                    triangles.insert(key);
                }
            }
        auto has = [&](vtkIdType a, vtkIdType b, vtkIdType c) {
            std::array<vtkIdType, 3> key{a, b, c};
            std::sort(key.begin(), key.end());
            return triangles.count(key) > 0;
        };
        static const int quads[6][4] = {{0, 4, 7, 3}, {1, 2, 6, 5}, {0, 1, 5, 4}, {3, 7, 6, 2}, {0, 3, 2, 1}, {4, 5, 6, 7}};
        for (vtkIdType c = 0; !triangles.empty() && c < grid->GetNumberOfCells(); ++c)
            if (grid->GetCellType(c) == VTK_HEXAHEDRON) {
                vtkIdType n;
                const vtkIdType *p;
                grid->GetCellPoints(c, n, p);
                for (const auto &q : quads) {
                    const vtkIdType a = p[q[0]], b = p[q[1]], d = p[q[2]], e = p[q[3]];
                    if ((has(a, b, d) && has(a, d, e)) || (has(b, d, e) && has(b, e, a)))
                        return fail("a cube's face is met by two triangles (a core of cubes in a shell of "
                                    "tetrahedra): the mesh is for a finite-volume solver; CalculiX would take the "
                                    "cube and the tetrahedra as unconnected");
                }
            }
    }
    std::map<std::pair<bool, QString>, QString> written;  // (nodes, as written) -> as named
    for (const gf::core::NamedSet &set : mesh.sets) {
        if (set.name.isEmpty())
            return fail("a set has no name");
        const auto [at, fresh] = written.emplace(std::pair{set.nodes, inpName(set.name).toUpper()}, set.name);
        if (!fresh && at->second != set.name)  // ccx ignores case too
            return fail(QString("the sets \"%1\" and \"%2\" would both be written as %3")
                            .arg(std::min(at->second, set.name), std::max(at->second, set.name),
                                 inpName(set.name)));
    }

    QString text;
    text += QString("** written by %1 %2 (build %3)\n")
                .arg(gf::core::applicationName(), gf::core::applicationVersion(),
                     gf::core::applicationBuild());
    for (const QString &line : mesh.provenance)
        text += "** " + gf::core::oneLine(line) + "\n";
    QStringList renamed;
    for (const gf::core::NamedSet &set : mesh.sets)
        if (inpName(set.name) != set.name && !renamed.contains(set.name))
            renamed << set.name;
    for (const QString &name : renamed)
        text += QString("** the set \"%1\" is written as %2: a CalculiX set name has no spaces or commas\n")
                    .arg(gf::core::oneLine(name), inpName(name));

    text += "*NODE, NSET=NALL\n";
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p) {
        double x[3];
        grid->GetPoint(p, x);
        text += QString("%1, %2, %3, %4\n").arg(idOf(nodeIds, p)).arg(inpNumber(x[0]), inpNumber(x[1]), inpNumber(x[2]));
    }
    // One *ELEMENT block per type, in the order of solids() above. ccx
    // reads at most 16 entries on a line and goes on to the next (ccx
    // 2.23's elements.f): a C3D20 is written 1 + 15, then 5.
    for (const Solid &solid : solids()) {
        QString block;
        for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
            if (grid->GetCellType(c) != solid.cell)
                continue;
            vtkIdType n;
            const vtkIdType *pts;
            grid->GetCellPoints(c, n, pts);
            block += QString::number(idOf(elementIds, c));
            for (size_t k = 0; k < solid.order.size(); ++k)
                block += (k == 15 ? ",\n" : ", ") + QString::number(idOf(nodeIds, pts[solid.order[k]]));
            block += "\n";
        }
        if (!block.isEmpty())
            text += QString("*ELEMENT, TYPE=%1, ELSET=EALL\n").arg(solid.keyword) + block;
    }

    for (const gf::core::NamedSet &set : mesh.sets) {
        text += set.nodes ? QString("*NSET, NSET=%1\n").arg(inpName(set.name))
                          : QString("*ELSET, ELSET=%1\n").arg(inpName(set.name));
        for (size_t k = 0; k < set.members.size(); ++k) {
            text += QString::number(idOf(set.nodes ? nodeIds : elementIds, set.members[k]));
            text += (k + 1) % 10 == 0 || k + 1 == set.members.size() ? "\n" : ", ";
        }
    }
    return text;
}

bool writeMeshInp(const gf::core::ResultsSeries &mesh, const QString &path, QString *error)
{
    const QString text = meshInp(mesh, error);
    if (text.isEmpty())
        return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !gf::core::writeAll(file, text.toUtf8()) || !file.commit()) {
        if (error)
            *error = QString("cannot write %1").arg(path);
        return false;
    }
    return true;
}

} // namespace gf::calculix
