#include "openfoam/PolyMeshWriter.h"

#include "core/ApplicationInfo.h"
#include "core/Setup.h"
#include "core/FileWrite.h"

#include <QDir>
#include <QSaveFile>

#include <charconv>

namespace gf::openfoam {

// The shortest text that reads back as the same double.
QString foamNumber(double x)
{
    if (x == 0)
        return "0";
    char buffer[40];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, x);
    return QString::fromLatin1(buffer, static_cast<int>(result.ptr - buffer));
}

// Each file's header (the user guide's "File format": a FoamFile
// dictionary), after a line saying who wrote it.
QString foamHeader(const QString &cls, const QString &location, const QString &object, const QString &note)
{
    QString text = QString("// Written by %1 %2 (build %3)\n\nFoamFile\n{\n    version     2.0;\n    format      ascii;\n"
                           "    arch        \"LSB;label=32;scalar=64\";\n    class       %4;\n")
                       .arg(gf::core::applicationName(), gf::core::applicationVersion(), gf::core::applicationBuild(), cls);
    if (!note.isEmpty())
        text += QString("    note        \"%1\";\n").arg(note);
    text += QString("    location    \"%1\";\n    object      %2;\n}\n\n").arg(location, object);
    return text;
}

namespace {

bool write(const QString &path, const QString &text, QString *error)
{
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly) && gf::core::writeAll(f, text.toUtf8()) && f.commit())
        return true;
    *error = "cannot write " + path;
    return false;
}

QString labels(const std::vector<int> &list)
{
    QString text = QString("%1\n(\n").arg(list.size());
    for (int n : list)
        text += QString::number(n) + '\n';
    return text + ")\n";
}

} // namespace

bool writeCase(const gf::core::PolyMesh &mesh, const QString &folder, const QString &name, double toMetres,
               QString *error)
{
    const QDir dir(folder);
    if (!QDir().mkpath(dir.filePath("constant/polyMesh")) || !QDir().mkpath(dir.filePath("system"))) {
        *error = "cannot make " + folder;
        return false;
    }
    const QString at = "constant/polyMesh";

    QString points = foamHeader("vectorField", at, "points",
                            QString("in metres: the mesh's lengths times %1").arg(foamNumber(toMetres)))
                     + QString("%1\n(\n").arg(mesh.points.size());
    for (const auto &p : mesh.points)
        points += QString("(%1 %2 %3)\n").arg(foamNumber(p[0] * toMetres), foamNumber(p[1] * toMetres), foamNumber(p[2] * toMetres));
    points += ")\n";

    QString faces = foamHeader("faceList", at, "faces") + QString("%1\n(\n").arg(mesh.faces.size());
    for (const auto &f : mesh.faces) {
        faces += QString::number(f.size()) + '(';
        for (size_t k = 0; k < f.size(); ++k)
            faces += (k ? " " : "") + QString::number(f[k]);
        faces += ")\n";
    }
    faces += ")\n";

    const QString note = QString("nPoints:%1  nCells:%2  nFaces:%3  nInternalFaces:%4")
                             .arg(mesh.points.size())
                             .arg(mesh.cells)
                             .arg(mesh.faces.size())
                             .arg(mesh.internalFaces());
    const QString owner = foamHeader("labelList", at, "owner", note) + labels(mesh.owner);
    const QString neighbour = foamHeader("labelList", at, "neighbour", note) + labels(mesh.neighbour);

    QString boundary = foamHeader("polyBoundaryMesh", at, "boundary") + QString("%1\n(\n").arg(mesh.patches.size());
    for (const gf::core::PolyPatch &p : mesh.patches)
        boundary += QString("    %1\n    {\n        type            %2;\n        nFaces          %3;\n"
                            "        startFace       %4;\n    }\n")
                        .arg(p.name, p.type)
                        .arg(p.size)
                        .arg(p.start);
    boundary += ")\n";

    // Only what reading the case needs: its times, from 0, one step.
    const QString control = foamHeader("dictionary", "system", "controlDict")
                            + "startFrom       startTime;\nstartTime       0;\nstopAt          endTime;\n"
                              "endTime         1;\ndeltaT          1;\nwriteControl    timeStep;\nwriteInterval   1;\n";

    QString provenance;
    for (const QString &line : mesh.provenance)
        provenance += "// " + gf::core::oneLine(line) + '\n';

    return write(dir.filePath(at + "/points"), provenance + points, error)
           && write(dir.filePath(at + "/faces"), faces, error) && write(dir.filePath(at + "/owner"), owner, error)
           && write(dir.filePath(at + "/neighbour"), neighbour, error)
           && write(dir.filePath(at + "/boundary"), boundary, error)
           && write(dir.filePath("system/controlDict"), control, error)
           && write(dir.filePath(name + ".foam"), QString(), error);
}

} // namespace gf::openfoam
