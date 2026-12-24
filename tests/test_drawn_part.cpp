// A FreeCAD file drawn with other dimensions by FreeCAD itself, on
// fixtures/freecad/plate.FCStd (its README.md says what is in it). Skipped
// where there is no FreeCAD.

#include "core/DrawnPart.h"
#include "mesh/Mesher.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <vtkDataArray.h>
#include <vtkFieldData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <cstdio>
#include <numbers>

namespace {
int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

// The solid's volume, OpenCASCADE's, as the mesher keeps it.
double volumeOf(const QString &step)
{
    QString error;
    gf::mesh::Recipe recipe;
    recipe.maxSize = 20;
    const gf::core::ResultsSeries s = gf::mesh::meshStep(step, recipe, &error);
    if (!error.isEmpty() || s.points.empty())
        return -1;
    auto *grid = s.points.front().grid.Get();
    vtkDataArray *v = grid ? grid->GetFieldData()->GetArray("solid volume") : nullptr;
    return v && v->GetNumberOfTuples() == 1 ? v->GetTuple1(0) : -1;
}
} // namespace

int main()
{
    if (gf::core::freeCadCommand().isEmpty()) {
        std::printf("skipped: no FreeCAD\n");
        return 77;
    }
    // A folder with a space and a letter beyond ASCII in its name.
    const QTemporaryDir dir;
    const QDir at(dir.filePath(QString::fromUtf8("a pl\xc3\xa5t")));
    QDir().mkpath(at.path());
    const QString file = at.filePath("plate.FCStd"), step = at.filePath("plate.step");
    CHECK(QFile::copy(QString(GF_FIXTURES) + "/freecad/plate.FCStd", file));

    gf::core::PartDrawer drawer;
    QString error;
    QStringList are;
    for (const gf::core::ScriptConstant &c : drawer.dimensionsOf(file, &error))
        are << QString("%1 %2 %3").arg(c.name).arg(c.value).arg(c.unit).trimmed();
    // Not Spreadsheet.diameter, VarSet.twice or Sketch.Constraints.depth,
    // which follow from others.
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    are.sort();
    CHECK(are == (QStringList{"Sketch.Constraints.width 40 mm", "Spreadsheet.radius 2 mm", "VarSet.holes 1",
                              "VarSet.thickness 3 mm"}));

    // All three kinds at once; the depth is half the width.
    QString by;
    const bool drawn = drawer.draw(
        file, {{"Spreadsheet.radius", 3}, {"VarSet.thickness", 4}, {"Sketch.Constraints.width", 60}}, step, &error, &by);
    if (!drawn)
        std::printf("  (%s)\n", qPrintable(error));
    CHECK(drawn && by.startsWith("FreeCAD "));
    const double exact = (60 * 30 - std::numbers::pi * 9) * 4, gave = volumeOf(step);
    std::printf("  (%s; volume %.6f, by hand %.6f)\n", qPrintable(by), gave, exact);
    CHECK(std::abs(gave / exact - 1) < 1e-9);

    // A value it cannot be built with: FreeCAD keeps the shape it had, and
    // that must not be taken for the one asked for.
    auto refused = [&](const std::map<QString, double> &values, const char *why) {
        const bool ok = drawer.draw(file, values, step, &error);
        if (ok || !error.contains(why))
            std::printf("  (%s)\n", qPrintable(ok ? QString("drawn") : error));
        CHECK(!ok && error.contains(why) && !QFile::exists(step));
    };
    refused({{"Spreadsheet.radius", -1}}, "Cylinder could not be built with these values");
    refused({{"Spreadsheet.diameter", 5}}, "no dimension Spreadsheet.diameter that can be set");
    refused({{"VarSet.holes", 1.5}}, "VarSet.holes is a whole number");

    QFile empty(at.filePath("no.FCStd"));
    CHECK(empty.open(QIODevice::WriteOnly));
    empty.close();
    CHECK(drawer.dimensionsOf(at.filePath("no.FCStd"), &error).empty() && error.startsWith("FreeCAD, on no.FCStd: "));
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
