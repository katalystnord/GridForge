// gf-study: the application's work without a window, for scripts, CI and
// the test suite.
//
//   gf-study --version
//   gf-study convert job.frd [-o DIR] [--deck job.inp] [--pvd]
//       results to one .vtkhdf for ParaView, with the deck's named sets as
//       blocks (the deck: job.inp beside the results, unless named); with
//       --pvd, a .vtu series and its .pvd instead (no sets)
//   gf-study convert mesh.msh [-o DIR] [--pvd] [--inp]
//       a Gmsh mesh likewise, its physical groups as the sets; with --inp,
//       also <name>.inp, the mesh and its groups for a CalculiX deck
//   Every command that meshes takes --mesher gmsh: the Gmsh toolkit meshes
//   instead of gf_mesh, through its job folder (kept as <name>-mesh-job,
//   mesh-job, or JOB-mesh), its mesh named as gf_mesh's (src/gmsh/GmshJob.h).
//   gf-study mesh part.step --size H [--order 2] [-o DIR] [--pvd] [--inp] [--dual] [--case]
//            [--size-from RESULTS --target-error PERCENT]
//            [--layers FACES --first-layer T [--layer-count N] [--growth R]] [--hex-core H]
//            [--around X0,Y0,Z0,X1,Y1,Z1]
//       the STEP's solids meshed with tetrahedra (gf_mesh, Netgen), to one
//       .vtkhdf with each solid and face as a set; with --inp, also
//       <name>.inp, the mesh and its sets for a CalculiX deck to *INCLUDE;
//       with --dual (linear tetrahedra), <name>-dual/, the mesh's polyhedral
//       dual as an OpenFOAM case's mesh (constant/polyMesh), a patch per face;
//       with --layers, wall layers on those faces (mesh/Layers), each
//       face's coverage said; with --case, the mesh's own cells (its
//       tetrahedra and prisms) as such a case, <name>-case/; with
//       --hex-core H, a core of cubes of size H inside, in a shell of
//       tetrahedra (for --case: a cube's face met by two triangles is a
//       polyhedron's two faces there, and no element of CalculiX's); with
//       --around, the fluid around the part instead: the space inside that
//       box with the part taken out, the part's faces keeping their
//       numbers and the box's sides after them (x0, x1, y0, y1, z0, z1)
//   gf-study deck setup.json part.step --size H [--order 2] [-o DIR]
//       a CalculiX job from a set-up (study spec, section 4; the file holds
//       the "setup" object): the part meshed, its groups as sets, written
//       to mesh.inp, and the analysis deck <setup name>.inp around it
//   gf-study solve setup.json part.step --size H [--order 2] -o JOB
//       the same set-up solved: the job folder written (toolkits spec,
//       section 4), the solve toolkit found by its manifest and run, its
//       progress shown; the results left in JOB/results
//   gf-study converge setup.json part.step --size H [--ratio 1.5] -o DIR
//       the set-up solved on three meshes, each finer than the last by the
//       ratio in every size, in DIR/mesh-1..3; how far the largest
//       displacement and von Mises stress can be trusted against the mesh
//       (core/Convergence), on the terminal and in DIR/convergence.json
//   gf-study compare results.vtkhdf test.vtp --force-on GROUP --gauge "x,y,z;x,y,z" [-o compare.csv]
//   gf-study compare results.vtkhdf field.vtu --seen-on GROUP --landmarks "NAME=x,y,z;..." --force-on GROUP [-o compare.vtu]
//       measured against predicted (core/TestCurve): the solve's force on
//       the group against a virtual extensometer's strain, beside the
//       test's as MatterSense analyzed it (its .vtp); in words, and in a CSV
//   gf-study geometry part.step -o DIR [--apart]
//       the geometry as another mesher is handed it (a mesh toolkit's
//       job): DIR/part.brep, the shape as gf_mesh would mesh it, and
//       DIR/geometry.json, its faces, edges and solids in gf_mesh's
//       numbering (touching solids joined, unless --apart)
//   gf-study run STUDY
//       a study (its folder or its study.json) run as study spec 2.2 says:
//       each step whose fingerprint differs from its latest run record's,
//       or that has none, run in the file's order into
//       steps/<id>/runs/<n>/ with its record (core/StudyRun); the rest
//       said to be up to date. A mesh step sized by a solve's error is
//       meshed from that solve's latest results
//   gf-study check STUDY
//       the full check of study spec 5.4: every file the study's hashes
//       keep (steps/hashes.json, a file known by its size and time) and
//       every run's outputs hashed again; what changed unseen is named,
//       and the exit code is 1
//   gf-study mesh-worker part.step --recipe JSON -o mesh.vtu
//       what the window runs to mesh (core/MeshRun): the part meshed by
//       the mesh step's parameters as study.json keeps them, to one .vtu
//       holding the mesh exactly, with its sets and provenance; a reason
//       on standard error, and exit code 1, if it cannot
//   Both mesh commands measure the mesh: the verdict and measures on the
//   terminal, the report for agents in <name>.quality.json beside it, and
//   each cell's "mean ratio" on the grid for ParaView.

#include "core/ToolkitTrust.h"
#include "core/ProcessTree.h"
#include "calculix/FrdToVtk.h"
#include "calculix/DeckWriter.h"
#include "calculix/InpWriter.h"
#include "core/Convergence.h"
#include "core/FileWrite.h"
#include "core/FoamFit.h"
#include "core/TimeTable.h"
#include "core/ReducedModel.h"
#include "core/QuickLook.h"
#include "core/Refine.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"
#include "core/DrawnPart.h"
#include "core/Sweep.h"
#include "core/TestCurve.h"
#include "core/FieldCompare.h"
#include "core/Study.h"
#include "core/StudyRun.h"
#include "cli/StudyRunner.h"
#include "core/Job.h"
#include "core/MeshRun.h"
#include "core/JobRunner.h"
#include "core/MaterialCard.h"
#include "core/Toolkit.h"
#include "core/Setup.h"
#include "core/StudyLengths.h"
#include "mesh/Groups.h"
#include "core/ApplicationInfo.h"
#include "gmsh/MshToVtk.h"
#include "mesh/Dual.h"
#include "mesh/Layers.h"
#include "openfoam/PolyMeshWriter.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"
#include "mesh/ResultsSizes.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkNew.h>

#include <array>
#include "core/Signals.h"

#include <csignal>
#include <cstdio>
#include <functional>

namespace {

// Writes the series beside the input (or into outDir); the path written,
// or empty with *error set.
QString write(const gf::core::ResultsSeries &series, const QFileInfo &in, const QString &outDir,
              bool pvd, QString *error)
{
    const QString dir = outDir.isEmpty() ? in.absolutePath() : outDir;
    if (!QDir().mkpath(dir)) {
        *error = QString("cannot make the folder %1").arg(dir);
        return {};
    }
    if (pvd)
        return gf::core::writeVtuSeries(series, dir, in.completeBaseName(), error).value(0);
    const QString path = QDir(dir).filePath(in.completeBaseName() + ".vtkhdf");
    return gf::core::writeVtkHdf(series, path, error) ? path : QString();
}

// Measures the mesh, puts each cell's mean ratio on the grid, and says
// where the report for agents will go. Call before writing the mesh.
gf::mesh::Quality measureMesh(const gf::core::ResultsSeries &series)
{
    vtkUnstructuredGrid *grid = series.points.front().grid;
    const gf::mesh::Quality quality = gf::mesh::measure(grid);
    vtkNew<vtkDoubleArray> ratio;
    ratio->SetName("mean ratio");  // -1 where not measured
    for (double r : quality.meanRatio)
        ratio->InsertNextValue(r);
    grid->GetCellData()->AddArray(ratio);
    return quality;
}

// Writes <mesh>.quality.json beside the mesh written and prints the
// summary; false with a message if the report cannot be written.
bool reportQuality(const gf::mesh::Quality &quality, vtkUnstructuredGrid *grid, const QString &written)
{
    const QFileInfo out(written);
    const QString path = out.absoluteDir().filePath(out.completeBaseName() + ".quality.json");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)
        || !gf::core::writeAll(file, QJsonDocument(gf::mesh::toJson(quality, grid)).toJson()) || !file.commit()) {
        std::fprintf(stderr, "gf-study: cannot write %s\n", qPrintable(path));
        return false;
    }
    std::printf("quality (%s):\n", qPrintable(path));
    for (const QString &line : gf::mesh::summary(quality))
        std::printf("  %s\n", qPrintable(line));
    return true;
}

int convertMesh(const QString &input, const QString &outDir, bool pvd, bool inp)
{
    const QFileInfo in(input);
    const gf::gmsh::MshFile msh = gf::gmsh::readMsh(input);
    QString error;
    const gf::core::ResultsSeries series = gf::gmsh::toSeries(msh, in.fileName(), &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s: %s\n", qPrintable(input), qPrintable(error));
        return 1;
    }
    const gf::mesh::Quality quality = measureMesh(series);
    const QString written = write(series, in, outDir, pvd, &error);
    if (written.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    const vtkIdType cells = series.points.front().grid->GetNumberOfCells();
    const QString sets = pvd ? QString("no sets: a .vtu series has no blocks")
                             : QString("%1 set%2 from its physical groups")
                                   .arg(series.sets.size())
                                   .arg(series.sets.size() == 1 ? "" : "s");
    std::printf("wrote %s (a mesh: %zu nodes, %lld elements, %s)\n", qPrintable(written),
                msh.nodes.size(), static_cast<long long>(cells), qPrintable(sets));
    for (const QString &line : series.provenance)
        std::printf("  %s\n", qPrintable(line));
    if (inp) {
        const QString deck = QFileInfo(written).absoluteDir().filePath(in.completeBaseName() + ".inp");
        if (!gf::calculix::writeMeshInp(series, deck, &error)) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
            return 1;
        }
        std::printf("wrote %s (the mesh and its groups, for a CalculiX deck to *INCLUDE)\n", qPrintable(deck));
    }
    return reportQuality(quality, series.points.front().grid, written) ? 0 : 1;
}

// --through-wall onto a recipe: elements through a thin wall, a whole
// number, 0 or more; the recipe's default when not given.
bool throughWallOnto(gf::mesh::Recipe &recipe, const QString &throughWall)
{
    if (throughWall.isEmpty())
        return true;
    bool ok = false;
    const int n = throughWall.toInt(&ok);
    if (!ok || n < 0) {
        std::fprintf(stderr, "gf-study: --through-wall is a whole number, 0 or more (0: none added), not %s\n",
                     qPrintable(throughWall));
        return false;
    }
    recipe.throughWall = n;
    return true;
}

// --mesher NAME: who meshes, for mesh, deck, solve and converge: gf_mesh
// ("gridforge", the default) or a mesh toolkit by its id ("gmsh").
QString mesherOption;
// --elements KIND: the recipe's elements ("tetrahedra", or "hexahedra").
QString elementsOption = "tetrahedra";
// --apart: touching solids kept apart, for mesh, deck, solve and converge.
bool apartOption = false;
// --size-from RESULTS --target-error PERCENT: the mesh sized by an earlier
// solve's stress error (mesh/ResultsSizes), for mesh, deck and solve.
QString sizeFromOption, targetErrorOption;

// --size-from and --target-error onto the recipe; false, said, if they do
// not go together or the target is no number.
bool sizeFromOnto(gf::mesh::Recipe &recipe)
{
    if (sizeFromOption.isEmpty() && targetErrorOption.isEmpty())
        return true;
    if (sizeFromOption.isEmpty() || targetErrorOption.isEmpty()) {
        std::fprintf(stderr, "gf-study: --size-from (an earlier solve's results) and --target-error (in percent) "
                             "go together\n");
        return false;
    }
    bool ok = false;
    recipe.sizeFrom = QFileInfo(sizeFromOption).absoluteFilePath();
    recipe.targetError = targetErrorOption.toDouble(&ok);
    if (!ok) {
        std::fprintf(stderr, "gf-study: --target-error is a percentage, not %s\n", qPrintable(targetErrorOption));
        return false;
    }
    return true;
}


// The geometry meshed by `mesher`: gf_mesh itself, or a mesh toolkit
// through its door (toolkits spec, section 4): the job folder `jobDir`
// written (geometry/part.brep and geometry.json by gf_mesh, job.json with
// the recipe), the toolkit run on it, its results/mesh.vtu read. The job
// folder is kept (tenet 10). Progress said on standard output if `say`.
// With a study's folder, the user's toolkits and the study's own mesh too,
// the study's own once it has been allowed (core/ToolkitTrust).
gf::core::ResultsSeries meshWith(const QString &input, const gf::mesh::Recipe &recipe, const QString &mesher,
                                 const QString &jobDir, bool say, QString *error, const QString &study = {})
{
    if (mesher.isEmpty() || mesher == "gridforge")
        return gf::mesh::meshStep(input, recipe, error);
    qputenv("PATH", gf::core::pathWith(QCoreApplication::applicationDirPath(), qEnvironmentVariable("PATH")).toLocal8Bit());
    const QString here = QCoreApplication::applicationDirPath();
    gf::core::ToolkitSet toolkits = gf::core::findToolkits(
        study.isEmpty() ? gf::core::shippedToolkitFolders(here, GF_SHIPPED_TOOLKITS)
                        : gf::core::studyToolkitFolders(here, GF_SHIPPED_TOOLKITS, study));
    gf::core::holdUntrusted(toolkits, study);
    const gf::core::Toolkit *toolkit = toolkits.find(mesher);
    bool meshes = false;
    for (const gf::core::ToolkitStage &stage : toolkit ? toolkit->stages : std::vector<gf::core::ToolkitStage>{})
        meshes = meshes || stage.stage == "mesh";
    if (!toolkit || !meshes) {
        *error = QString("no mesh toolkit \"%1\"; gridforge meshes, or a toolkit with a mesh stage").arg(mesher);
        return {};
    }
    if (toolkit->held) {
        *error = gf::core::heldWords(*toolkit);
        return {};
    }
    if (const gf::core::Availability a = gf::core::availability(*toolkit); !a.ready) {
        *error = QString("%1 cannot mesh here: not found: %2").arg(toolkit->name, a.missing.join(", "));
        return {};
    }
    // A fresh job each time: what an earlier run left would be taken for
    // this one's.
    const QDir job(jobDir);
    for (const char *old : {"geometry", "work", "results"})
        QDir(job.filePath(old)).removeRecursively();
    if (!QDir().mkpath(job.filePath("geometry"))
        || !gf::mesh::writeMesherGeometry(input, recipe, job.filePath("geometry"), error)) {
        if (error->isEmpty())
            *error = "cannot make " + job.filePath("geometry");
        return {};
    }
    QSaveFile spec(job.filePath("job.json"));
    const QJsonObject jobJson{{"format", "gridforge-job"}, {"version", "1.0"}, {"stage", "mesh"},
                              {"parameters", gf::mesh::recipeJson(recipe)}};
    if (!spec.open(QIODevice::WriteOnly) || !gf::core::writeAll(spec, QJsonDocument(jobJson).toJson()) || !spec.commit()) {
        *error = "cannot write " + spec.fileName();
        return {};
    }
    const QStringList command = gf::core::commandFor(*toolkit, job.absolutePath());
    QProcess process;
    gf::core::endsWithThisProcess(process);
    process.setProcessEnvironment(gf::core::environmentFor(*toolkit));
    process.start(command.front(), command.mid(1));
    if (!process.waitForStarted(10000)) {
        *error = QString("%1 could not be started: %2").arg(toolkit->name, command.front());
        return {};
    }
    QString problem;
    QByteArray pending;
    auto read = [&] {
        pending += process.readAllStandardOutput();
        for (qsizetype nl = pending.indexOf('\n'); nl >= 0; nl = pending.indexOf('\n')) {
            const gf::core::ProtocolLine l = gf::core::readProtocolLine(pending.left(nl));
            pending.remove(0, nl + 1);
            using Type = gf::core::ProtocolLine::Type;
            if (l.type == Type::Log && l.level == "error")
                problem = l.text;
            if (say && l.type == Type::Progress)
                std::printf("  %3.0f%%  %s\n", 100 * l.fraction, qPrintable(l.text));
            else if (say && l.type == Type::Log)
                std::printf("  %s: %s\n", qPrintable(l.level), qPrintable(l.text));
            std::fflush(stdout);
        }
    };
    while (!process.waitForFinished(200))
        read();
    read();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        *error = problem.isEmpty() ? QString("%1 stopped with exit code %2").arg(toolkit->name).arg(process.exitCode())
                                   : problem;
        return {};
    }
    const gf::core::ResultsSeries made = gf::core::readMeshFile(job.filePath("results/mesh.vtu"), error);
    if (!error->isEmpty())
        return {};
    // Every solid and face of the geometry has its set, whoever meshed it:
    // a load on one that has none would be left out without a word.
    QFile described(job.filePath("geometry/geometry.json"));
    const QJsonObject geometry =
        described.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(described.readAll()).object() : QJsonObject();
    std::set<QString> named;
    for (const gf::core::NamedSet &s : made.sets)
        if (!s.members.empty())
            named.insert((s.nodes ? "nodes " : "elements ") + s.name);
    for (const auto &[what, set, kind] : {std::tuple{"faces", "nodes Face", "nodes on face"},
                                          std::tuple{"solids", "elements Solid", "elements in solid"}})
        for (int k = 1; k <= int(geometry[what].toArray().size()); ++k)
            if (!named.count(set + QString::number(k))) {
                *error = QString("%1's mesh names no %2 %3").arg(toolkit->name, kind).arg(k);
                return {};
            }
    return made;
}

// --dual: the mesh's polyhedral dual written as an OpenFOAM case's mesh.
bool dualOption = false;
// --case: the mesh's own cells written so (tetrahedra, prisms, hexahedra).
bool caseOption = false;
// --hex-core H: a core of cubes of this size in a shell of tetrahedra.
QString hexCoreOption;
// --around X0,Y0,Z0,X1,Y1,Z1: the fluid around the part, in that box.
QString aroundOption;
// --inside F, --openings F,F: the fluid inside the part.
QString insideOption, openingsOption;
// --layers FACES (and --layer-count, --first-layer, --growth): wall layers.
QString layersOption, layerCountOption, firstLayerOption, growthOption;

// The layers --layers asks for; false, with the reason said, if they are
// not well asked.
bool layerRecipe(gf::mesh::LayerRecipe &recipe)
{
    for (const QString &f : layersOption.split(',', Qt::SkipEmptyParts)) {
        bool ok = false;
        recipe.walls.push_back(f.trimmed().toInt(&ok));
        if (!ok) {
            std::fprintf(stderr, "gf-study: --layers is the faces' numbers, as 3,4,5; not %s\n", qPrintable(layersOption));
            return false;
        }
    }
    bool ok = true;
    if (!layerCountOption.isEmpty())
        recipe.layers = layerCountOption.toInt(&ok);
    if (ok && !growthOption.isEmpty())
        recipe.growth = growthOption.toDouble(&ok);
    if (ok)
        recipe.firstThickness = firstLayerOption.toDouble(&ok);
    if (!ok) {
        std::fprintf(stderr, "gf-study: --layers needs --first-layer (a thickness); --layer-count is a whole number, "
                             "--growth a number\n");
        return false;
    }
    return true;
}

// The mesh with wall layers on the faces --layers names, if it names any;
// false, with the reason said, if they cannot be made.
bool withLayers(gf::core::ResultsSeries &series)
{
    if (layersOption.isEmpty())
        return true;
    gf::mesh::LayerRecipe recipe;
    if (!layerRecipe(recipe))
        return false;
    gf::mesh::LayerReport report;
    QString error;
    gf::core::ResultsSeries layered = gf::mesh::addLayers(series, recipe, &report, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return false;
    }
    std::printf("wall layers:\n");
    for (const QString &line : gf::mesh::summary(report))
        std::printf("  %s\n", qPrintable(line));
    series = layered;
    return true;
}

// A mesh as finite-volume cells: "dual", a polyhedron for each node (with
// wall layers, their prisms kept), or "cells", its own linear cells.
gf::core::PolyMesh finiteVolumeOf(const gf::core::ResultsSeries &series, const QString &kind, QString *error)
{
    if (kind == "cells")
        return gf::mesh::cellsAsPolyMesh(series, error);
    const bool layered = series.points.front().grid->GetCellData()->GetArray("layer") != nullptr;
    return layered ? gf::mesh::dualWithLayers(series, error) : gf::mesh::dualMesh(series, error);
}

int mesh(const QString &input, const QString &size, const QString &order, const QString &throughWall,
         const QString &outDir, bool pvd, bool inp, bool apart)
{
    bool sizeOk = false, orderOk = false;
    gf::mesh::Recipe recipe{size.toDouble(&sizeOk), order.isEmpty() ? 1 : order.toInt(&orderOk)};
    recipe.apart = apart;
    recipe.elements = elementsOption;
    for (const QString &x : aroundOption.split(',', Qt::SkipEmptyParts)) {
        bool ok = false;
        recipe.around.push_back(x.trimmed().toDouble(&ok));
        if (!ok) {
            std::fprintf(stderr, "gf-study: --around is a box's corners, x0,y0,z0,x1,y1,z1; not %s\n",
                         qPrintable(aroundOption));
            return 1;
        }
    }
    if (!insideOption.isEmpty()) {
        bool ok = false;
        recipe.insideWet = insideOption.toInt(&ok);
        for (const QString &x : openingsOption.split(',', Qt::SkipEmptyParts)) {
            bool one = false;
            recipe.insideOpenings.push_back(x.trimmed().toInt(&one));
            ok = ok && one;
        }
        if (!ok || recipe.insideWet < 1 || recipe.insideOpenings.empty()) {
            std::fprintf(stderr, "gf-study: --inside is a face the fluid touches, --openings the flat faces around "
                                 "the openings, as 3,10; not %s and %s\n",
                         qPrintable(insideOption), openingsOption.isEmpty() ? "none" : qPrintable(openingsOption));
            return 1;
        }
    } else if (!openingsOption.isEmpty()) {
        std::fprintf(stderr, "gf-study: --openings goes with --inside, a face the fluid touches\n");
        return 1;
    }
    if (!hexCoreOption.isEmpty()) {
        bool ok = false;
        recipe.hexCore = hexCoreOption.toDouble(&ok);
        if (!ok || !(recipe.hexCore > 0)) {
            std::fprintf(stderr, "gf-study: --hex-core is the cubes' size, above 0; not %s\n", qPrintable(hexCoreOption));
            return 1;
        }
        // Wall layers to go on after: the core leaves them their room.
        gf::mesh::LayerRecipe layers;
        if (!layersOption.isEmpty()) {
            if (!layerRecipe(layers))
                return 1;
            recipe.hexCoreRoom = layers.total();
        }
    }
    if (!throughWallOnto(recipe, throughWall) || !sizeFromOnto(recipe))
        return 1;
    if (!sizeOk) {
        std::fprintf(stderr, "gf-study: mesh needs --size, the largest element edge\n");
        return 1;
    }
    if (!order.isEmpty() && !orderOk) {
        std::fprintf(stderr, "gf-study: --order is 1 or 2, not %s\n", qPrintable(order));
        return 1;
    }
    const QFileInfo in(input);
    QString error;
    const QString job = QDir(outDir.isEmpty() ? in.absolutePath() : outDir).filePath(in.completeBaseName() + "-mesh-job");
    gf::core::ResultsSeries series = meshWith(input, recipe, mesherOption, job, true, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    if (!withLayers(series))
        return 1;
    const gf::mesh::Quality quality = measureMesh(series);
    const QString written = write(series, in, outDir, pvd, &error);
    if (written.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    vtkUnstructuredGrid *grid = series.points.front().grid;
    const QString sets = pvd ? QString("no sets: a .vtu series has no blocks")
                             : QString("%1 sets from its solids and faces").arg(series.sets.size());
    std::printf("wrote %s (a mesh: %lld nodes, %lld elements, %s)\n", qPrintable(written),
                static_cast<long long>(grid->GetNumberOfPoints()),
                static_cast<long long>(grid->GetNumberOfCells()), qPrintable(sets));
    for (const QString &line : series.provenance)
        std::printf("  %s\n", qPrintable(line));
    if (inp) {
        const QString deck = QFileInfo(written).absoluteDir().filePath(in.completeBaseName() + ".inp");
        if (!gf::calculix::writeMeshInp(series, deck, &error)) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
            return 1;
        }
        std::printf("wrote %s (the mesh and its sets, for a CalculiX deck to *INCLUDE)\n", qPrintable(deck));
    }
    if (dualOption) {
        const gf::core::PolyMesh dual = finiteVolumeOf(series, "dual", &error);
        const QString name = in.completeBaseName() + "-dual";
        const QString folder = QFileInfo(written).absoluteDir().filePath(name);
        if (!error.isEmpty() || !gf::openfoam::writeCase(dual, folder, name, 0.001, &error)) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
            return 1;
        }
        const gf::mesh::PolyQuality q = gf::mesh::measure(dual, 0.001);
        std::printf("wrote %s (the polyhedral dual: %d cells, %d faces, %zu patches; points in metres; open %s.foam in ParaView)\n",
                    qPrintable(folder), dual.cells, q.faces, dual.patches.size(), qPrintable(name));
        std::printf("  %s: %d cells not closed (by area or by edge), %d of no or negative volume, %d faces out of order; volume %s; "
                    "%s\n",
                    q.sound() ? "sound" : "NOT sound", q.notClosed + q.openEdges, q.notPositive, q.outOfOrder,
                    qPrintable(QString::number(q.volume, 'g', 10)), qPrintable(gf::mesh::soundness(q)));
        if (!q.sound()) {
            std::fprintf(stderr, "gf-study: not sound as OpenFOAM's checkMesh checks it: %s\n",
                         qPrintable(gf::mesh::unsound(q).join("; ")));
            return 1;
        }
    }
    if (caseOption) {
        const gf::core::PolyMesh cells = finiteVolumeOf(series, "cells", &error);
        const QString name = in.completeBaseName() + "-case";
        const QString folder = QFileInfo(written).absoluteDir().filePath(name);
        if (!error.isEmpty() || !gf::openfoam::writeCase(cells, folder, name, 0.001, &error)) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
            return 1;
        }
        const gf::mesh::PolyQuality q = gf::mesh::measure(cells, 0.001);
        std::printf("wrote %s (the mesh's own cells: %d cells, %d faces, %zu patches; points in metres; open %s.foam in ParaView)\n",
                    qPrintable(folder), cells.cells, q.faces, cells.patches.size(), qPrintable(name));
        std::printf("  %s: %d cells not closed (by area or by edge), %d of no or negative volume, %d faces out of order; volume %s; "
                    "%s\n",
                    q.sound() ? "sound" : "NOT sound", q.notClosed + q.openEdges, q.notPositive, q.outOfOrder,
                    qPrintable(QString::number(q.volume, 'g', 10)), qPrintable(gf::mesh::soundness(q)));
        if (!q.sound()) {
            std::fprintf(stderr, "gf-study: not sound as OpenFOAM's checkMesh checks it: %s\n",
                         qPrintable(gf::mesh::unsound(q).join("; ")));
            return 1;
        }
    }
    return reportQuality(quality, grid, written) ? 0 : 1;
}

// The window's meshing, in a process of its own (core/MeshRun): a crash in
// the engine ends this process, not the window.
int meshWorker(const QString &input, const QString &recipeJson, const QString &out, const QString &study)
{
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(recipeJson.toUtf8(), &parse);
    if (out.isEmpty() || parse.error != QJsonParseError::NoError || !doc.isObject()) {
        std::fprintf(stderr, "gf-study: mesh-worker needs --recipe, the mesh step's parameters as JSON, "
                             "and -o, the file to write\n");
        return 1;
    }
    QString error;
    // A mesh step by a toolkit says so in its recipe ("toolkit": "gmsh"),
    // its job kept beside the mesh file.
    const QString toolkit = doc.object()["toolkit"].toString();
    const gf::mesh::Recipe recipe = gf::mesh::recipeFrom(doc.object());
    gf::core::ResultsSeries series =
        meshWith(input, recipe, toolkit, QFileInfo(out).absoluteDir().filePath("mesh-job"), false, &error, study);
    // Wall layers, if the step asks them, on whoever's tetrahedra; their
    // report, face by face, kept in the mesh's provenance.
    if (error.isEmpty() && !recipe.layers.walls.empty()) {
        gf::mesh::LayerReport report;
        gf::core::ResultsSeries layered = gf::mesh::addLayers(series, recipe.layers, &report, &error);
        if (error.isEmpty()) {
            // Face by face (the first line, the prisms and coverage, the
            // layers' own provenance line says already).
            for (const QString &line : gf::mesh::summary(report).mid(1))
                layered.provenance << "wall layers: " + line;
            series = layered;
        } else {
            error = "the wall layers: " + error;
        }
    }
    // A finite-volume case, if the step asks one (study spec: the mesh
    // step's finiteVolume), beside the mesh in case/, in metres as
    // OpenFOAM reads them; said in the provenance, refused if not sound.
    const QString finiteVolume = doc.object()["finiteVolume"].toString();
    if (error.isEmpty() && !finiteVolume.isEmpty()) {
        const gf::core::PolyMesh poly = finiteVolumeOf(series, finiteVolume, &error);
        const QString folder = QFileInfo(out).absoluteDir().filePath("case");
        if (error.isEmpty()) {
            const gf::mesh::PolyQuality q = gf::mesh::measure(poly, 0.001);
            const bool layered = series.points.front().grid->GetCellData()->GetArray("layer") != nullptr;
            const QString what = finiteVolume == "cells" ? QString("the mesh's own cells")
                                 : layered               ? QString("the polyhedral dual, the wall layers' prisms kept")
                                                         : QString("the polyhedral dual");
            series.provenance << QString("finite-volume case: %1, %2 cells, %3 faces, %4 patches, in metres "
                                         "(case/case.foam)")
                                     .arg(what)
                                     .arg(poly.cells)
                                     .arg(q.faces)
                                     .arg(poly.patches.size());
            if (!q.sound())
                error = "the finite-volume case is not sound as OpenFOAM's checkMesh checks it: "
                        + gf::mesh::unsound(q).join("; ");
            else
                series.provenance << QString("finite-volume case: sound as OpenFOAM's checkMesh checks it, "
                                             "filling %1 mm3; %2")
                                         .arg(QString::number(q.volume, 'g', 10), gf::mesh::soundness(q));
        }
        if (error.isEmpty())
            gf::openfoam::writeCase(poly, folder, "case", 0.001, &error);
        if (!error.isEmpty() && !error.startsWith("the finite-volume case"))
            error = "the finite-volume case: " + error;
    }
    if (error.isEmpty())
        gf::core::writeMeshFile(series, out, &error);
    // The mesher's account beside the mesh (<name>.log): its provenance,
    // every stage and choice it said, or why it could not; a run's log
    // (study spec 2.2).
    QSaveFile log(QFileInfo(out).absoluteDir().filePath(QFileInfo(out).completeBaseName() + ".log"));
    if (log.open(QIODevice::WriteOnly)) {
        QStringList lines = series.provenance;
        if (!error.isEmpty())
            lines << "could not mesh: " + error;
        log.write((lines.join('\n') + '\n').toUtf8());
        log.commit();
    }
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    return 0;
}

// --refine GROUP=SIZE, each given: the mesh step's "refine" (study spec
// 2.1), for deck, solve and converge.
QJsonObject refineOption;

// --verbose: the solver's residual at each iteration too (a long plastic
// run says a hundred or more).
bool verbose = false;

// Measured against predicted (core/TestCurve): a results file's curve,
// through a virtual extensometer and a group's reactions, beside a test's
// curve as MatterSense analyzed it; the two in words, and side by side in a
// CSV for a plot.
int compare(const QString &results, const QString &measuredPath, const QString &group, const QString &gauge,
            const QString &timesText, const QString &out)
{
    bool timesOk = true;
    const int times = timesText.isEmpty() ? 1 : timesText.toInt(&timesOk);
    if (!timesOk || times < 1) {
        std::fprintf(stderr, "gf-study: --times is a whole number, 1 or more, not %s\n", qPrintable(timesText));
        return 1;
    }
    std::array<double, 3> ends[2];
    const QStringList points = gauge.split(';');
    bool ok = points.size() == 2 && !group.isEmpty();
    for (int p = 0; ok && p < 2; ++p) {
        const QStringList xyz = points[p].split(',');
        ok = xyz.size() == 3;
        for (int d = 0; ok && d < 3; ++d)
            ends[p][d] = xyz[d].trimmed().toDouble(&ok);
    }
    if (!ok) {
        std::fprintf(stderr, "gf-study: compare needs --force-on GROUP and --gauge \"x,y,z;x,y,z\", the "
                             "extensometer's two points in the part as it was made\n");
        return 1;
    }
    QString error;
    gf::core::TestCurve measured = gf::core::readTenSenseCurve(measuredPath, &error);
    gf::core::countFrom(measured, gf::core::tenSenseStrainZero(measuredPath));
    gf::core::TestCurve predicted;
    if (error.isEmpty())
        predicted = gf::core::predictedCurve(results, group, ends[0], ends[1], &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    // A model that is a part of the test piece by symmetry carries that
    // part of its force.
    if (times > 1) {
        for (double &f : predicted.force)
            f *= times;
        predicted.source += QString(", its force times %1 (the model is 1/%1 of the test piece)").arg(times);
    }
    const gf::core::CurveComparison c = gf::core::compareCurves(measured, predicted);
    std::printf("%s\n%s\n%s\n", qPrintable(measured.source), qPrintable(predicted.source),
                qPrintable(gf::core::comparisonWords(c)));
    if (!out.isEmpty()) {
        QSaveFile csv(out);
        const QByteArray text = gf::core::comparisonCsv(measured, predicted, c);
        if (!csv.open(QIODevice::WriteOnly) || !gf::core::writeAll(csv, text) || !csv.commit()) {
            std::fprintf(stderr, "gf-study: cannot write %s\n", qPrintable(out));
            return 1;
        }
        std::printf("wrote %s\n", qPrintable(out));
    }
    return 0;
}

// The same for a field a camera measured (core/FieldCompare), a .vtu.
int compareSeen(const QString &results, const QString &measuredPath, const QString &face, const QString &landmarks,
                const QString &group, const QString &timesText, const QString &mirrors, const QString &timeText, const QString &out)
{
    gf::core::FieldQuestion q;
    q.face = face;
    q.forceOn = group;
    q.mirrors = mirrors.split(';', Qt::SkipEmptyParts);
    bool ok = !face.isEmpty();
    for (const QString &mark : landmarks.split(';', Qt::SkipEmptyParts)) {
        const QStringList xyz = mark.section('=', -1).split(',');
        gf::core::Landmark l{mark.section('=', 0, -2).trimmed(), {}};
        ok = ok && xyz.size() == 3 && !l.name.isEmpty();
        for (int d = 0; ok && d < 3; ++d)
            l.at[d] = xyz[d].trimmed().toDouble(&ok);
        q.marks.push_back(l);
    }
    if (!ok || q.marks.size() < 2) {
        std::fprintf(stderr, "gf-study: compare with a camera's field needs --seen-on GROUP, the face it saw, and "
                             "--landmarks \"NAME=x,y,z;NAME=x,y,z\", two or more, each with its point on the part\n");
        return 1;
    }
    if (!timesText.isEmpty()) {
        q.modelShare = timesText.toInt(&ok);
        if (!ok || q.modelShare < 1) {
            std::fprintf(stderr, "gf-study: --times is a whole number, 1 or more, not %s\n", qPrintable(timesText));
            return 1;
        }
    }
    if (!timeText.isEmpty()) {
        q.time = timeText.toDouble(&ok);
        if (!ok) {
            std::fprintf(stderr, "gf-study: --time is a time of the solve, not %s\n", qPrintable(timeText));
            return 1;
        }
    }
    QString error;
    const gf::core::MeasuredField measured = gf::core::readMeasuredField(measuredPath, &error);
    gf::core::FieldComparison c;
    if (error.isEmpty())
        c = gf::core::compareField(measured, results, q, &error);
    if (error.isEmpty() && !out.isEmpty())
        error = gf::core::writeFieldComparison(c, out);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    for (const QString &line : c.provenance)
        std::printf("%s\n", qPrintable(line));
    std::printf("%s\n", qPrintable(c.words));
    if (!out.isEmpty())
        std::printf("wrote %s\n", qPrintable(out));
    return 0;
}

// The set-up read and filled from its cards, and the part meshed with its
// groups as sets: what both deck and solve start from.
bool prepare(const QString &setupFile, const QString &part, const QString &size, const QString &order,
             const QString &throughWall,
             gf::core::Setup *setup, QJsonObject *setupJson, gf::core::ResultsSeries *mesh, const QString &meshJob,
             double finer = 1)
{
    QFile f(setupFile);
    if (!f.open(QIODevice::ReadOnly)) {
        std::fprintf(stderr, "gf-study: cannot read %s\n", qPrintable(setupFile));
        return false;
    }
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parse);
    if (parse.error != QJsonParseError::NoError) {
        std::fprintf(stderr, "gf-study: %s: %s at byte %d\n", qPrintable(setupFile),
                     qPrintable(parse.errorString()), parse.offset);
        return false;
    }
    QString error;
    *setupJson = doc.object()["setup"].toObject();
    *setup = gf::core::readSetup(*setupJson, &error);
    if (error.isEmpty())
        gf::core::fillFromCards(*setup, QFileInfo(setupFile).absolutePath(), &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s: %s\n", qPrintable(setupFile), qPrintable(error));
        return false;
    }
    bool sizeOk = false, orderOk = false;
    gf::mesh::Recipe recipe{size.toDouble(&sizeOk), order.isEmpty() ? 1 : order.toInt(&orderOk)};
    if (!throughWallOnto(recipe, throughWall))
        return false;
    if (!sizeOk || (!order.isEmpty() && !orderOk)) {
        std::fprintf(stderr, "gf-study: --size is needed, and --order is 1 or 2\n");
        return false;
    }
    recipe.finer = finer;
    recipe.elements = elementsOption;
    // Kept apart when asked, and always for contact, which needs a surface
    // on each side (core::meshParameters).
    recipe.apart = apartOption || !setup->contacts.empty();
    // The sizes in the study's lengths, given to the mesher in the
    // geometry's millimetres, as a study's mesh step's are
    // (core::meshParameters); the mesh comes back in the study's lengths.
    QJsonObject given{{"maxSize", recipe.maxSize}};
    if (!refineOption.isEmpty())
        given["refine"] = refineOption;
    gf::mesh::Recipe sized;
    if (!sizeFromOnto(sized))
        return false;
    if (!sized.sizeFrom.isEmpty()) {
        given["sizeFrom"] = sized.sizeFrom;
        given["targetError"] = sized.targetError;
    }
    const QJsonObject resolved = gf::core::meshParameters(given, *setup, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return false;
    }
    const gf::mesh::Recipe inMillimetres = gf::mesh::recipeFrom(resolved);
    recipe.maxSize = inMillimetres.maxSize;
    recipe.faceSizes = inMillimetres.faceSizes;
    recipe.solidSizes = inMillimetres.solidSizes;
    recipe.sizeFrom = inMillimetres.sizeFrom;
    recipe.targetError = inMillimetres.targetError;
    recipe.sizeFromScale = inMillimetres.sizeFromScale;
    *mesh = meshWith(part, recipe, mesherOption, meshJob, true, &error);
    if (error.isEmpty()) {
        gf::core::toStudyLengths(*mesh, setup->units);
        gf::mesh::addGroupSets(*mesh, *setup, &error);
    }
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return false;
    }
    return true;
}

int solvePrepared(const QString &studyDir, const QString &kind, const gf::core::Setup &setup,
                  const QJsonObject &setupJson, const gf::core::ResultsSeries &mesh, const QString &jobDir,
                  QString *resultsOut, const QString &toolkitId = {});

volatile std::sig_atomic_t interrupted = 0;
extern "C" void onInterrupt(int) { interrupted = 1; }

int solve(const QString &setupFile, const QString &part, const QString &size, const QString &order,
          const QString &throughWall, const QString &jobDir)
{
    if (jobDir.isEmpty()) {
        std::fprintf(stderr, "gf-study: solve needs -o JOB, the job folder to write\n");
        return 1;
    }
    gf::core::Setup setup;
    QJsonObject setupJson;
    gf::core::ResultsSeries mesh;
    if (!prepare(setupFile, part, size, order, throughWall, &setup, &setupJson, &mesh,
                 QDir(jobDir).absolutePath() + "-mesh"))
        return 1;
    return solvePrepared(QFileInfo(setupFile).absolutePath(), "structural.static", setup, setupJson, mesh, jobDir,
                         nullptr);
}

// A prepared set-up and mesh solved in jobDir by its toolkit, as the
// window does; 0 when solved (the results file in *results), 3 when
// cancelled, 1 otherwise.
int solvePrepared(const QString &studyDir, const QString &kind, const gf::core::Setup &setup,
                  const QJsonObject &setupJson, const gf::core::ResultsSeries &mesh, const QString &jobDir,
                  QString *resultsOut, const QString &toolkitId)
{
    QString error;
    if (!gf::core::writeSolveJob(jobDir, kind, setup, setupJson, studyDir, mesh, &error)) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    std::printf("wrote the job %s (%lld nodes, %lld elements)\n", qPrintable(QDir(jobDir).absolutePath()),
                static_cast<long long>(mesh.points.front().grid->GetNumberOfPoints()),
                static_cast<long long>(mesh.points.front().grid->GetNumberOfCells()));

    // The solve toolkit, by its manifest; this program's own folder is
    // searched for its command first (the shipped adapters sit beside it).
    qputenv("PATH", gf::core::pathWith(QCoreApplication::applicationDirPath(), qEnvironmentVariable("PATH")).toLocal8Bit());
    const gf::core::ToolkitSet toolkits = gf::core::findToolkits(gf::core::shippedToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS));
    QString why;
    // The toolkit a study's step names (toolkitId), or any ready one.
    const gf::core::Toolkit *toolkit = gf::core::namedToolkit(toolkits, toolkitId, "solve", kind, &why);
    if (!toolkit) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(why));
        return 1;
    }
    std::printf("solving with %s (%s)\n", qPrintable(toolkit->name),
                qPrintable(gf::core::commandFor(*toolkit, QDir(jobDir).absolutePath()).join(' ')));
    std::fflush(stdout);

    // The same runner as the window's. Ctrl+C (or SIGTERM) cancels: the toolkit is asked
    // to stop (SIGTERM, toolkits spec 5), and killed 10 s later if not.
    gf::core::catchSignals({SIGINT, SIGTERM}, onInterrupt);  // the window's Stop, on a study's run
    gf::core::JobRunner runner;
    QEventLoop loop;
    int code = 1;
    QString result;
    QObject::connect(&runner, &gf::core::JobRunner::line, [](const gf::core::ProtocolLine &l) {
        using Type = gf::core::ProtocolLine::Type;
        if (l.type == Type::Progress)
            std::printf("  %3.0f%%  %s\n", 100 * l.fraction, qPrintable(l.text));
        else if (l.type == Type::Metric && verbose)
            std::printf("        %s\n", qPrintable(gf::core::metricLogText(l)));
        else if (l.type == Type::Log)
            std::printf("  %s: %s\n", qPrintable(l.level), qPrintable(l.text));
        else if (l.type == Type::Other)
            std::printf("  %s\n", qPrintable(l.text));  // kept, as the spec says: anything else is the log
        std::fflush(stdout);
    });
    QObject::connect(&runner, &gf::core::JobRunner::finished, [&](int exit, const QString &results, bool) {
        code = exit;
        result = results;
        loop.quit();
    });
    QTimer watchInterrupt;
    QObject::connect(&watchInterrupt, &QTimer::timeout, [&] {
        if (interrupted && runner.running()) {
            interrupted = 0;
            std::printf("  cancelling: %s asked to stop\n", qPrintable(toolkit->name));
            std::fflush(stdout);
            runner.stop();
        }
    });
    watchInterrupt.start(100);
    if (!runner.start(*toolkit, jobDir, &why)) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(why));
        return 1;
    }
    loop.exec();
    if (code == 3) {
        std::printf("cancelled; the job's files are kept in %s\n", qPrintable(QDir(jobDir).absolutePath()));
        return 3;
    }
    if (code != 0 || result.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s stopped with exit code %d\n", qPrintable(toolkit->name), code);
        return 1;
    }
    QFile reportFile(QDir(jobDir).filePath("results/results.json"));
    reportFile.open(QIODevice::ReadOnly);
    const QJsonObject report = QJsonDocument::fromJson(reportFile.readAll()).object();
    std::printf("results: %s (%s by %s)\n", qPrintable(result), qPrintable(report["trust"].toString()),
                qPrintable(report["solver"].toString()));
    if (resultsOut)
        *resultsOut = result;
    return 0;
}

const char *const kConvergenceMethod =
    "Richardson extrapolation and the grid convergence index (safety factor 1.25), as Celik et al. 2008, ASME J. "
    "Fluids Eng. 130(7) 078001; the order from f = f0 + C h^p with h from the element counts";

// How far the results can be trusted against the mesh (core/Convergence):
// the set-up solved on three meshes, each finer than the last by `ratio`
// in every size the recipe makes, and the largest displacement and the
// largest von Mises stress compared.
int converge(const QString &setupFile, const QString &part, const QString &size, const QString &order,
             const QString &throughWall, const QString &outDir, const QString &ratioText)
{
    if (outDir.isEmpty()) {
        std::fprintf(stderr, "gf-study: converge needs -o DIR, the folder for its three jobs\n");
        return 1;
    }
    bool ratioOk = true;
    const double ratio = ratioText.isEmpty() ? 1.5 : ratioText.toDouble(&ratioOk);
    if (!ratioOk || !std::isfinite(ratio) || !(ratio >= 1.3)) {
        // Celik et al. (2008): a ratio of at least 1.3, for the meshes'
        // differences to stand clear of other errors.
        std::fprintf(stderr, "gf-study: --ratio is 1.3 or more, not %s\n", qPrintable(ratioText));
        return 1;
    }
    struct Solved {
        double finer;
        vtkIdType elements, nodes;
        gf::core::ResultPeaks peaks;
    };
    std::vector<Solved> solved;
    gf::core::Setup setup;
    for (int k = 0; k < 3; ++k) {
        const double finer = std::pow(ratio, k);
        QJsonObject setupJson;
        gf::core::ResultsSeries mesh;
        std::printf("mesh %d of 3: every size over %s\n", k + 1, qPrintable(QString::number(finer, 'g', 4)));
        std::fflush(stdout);
        if (!prepare(setupFile, part, size, order, throughWall, &setup, &setupJson, &mesh,
                     QDir(outDir).filePath(QString("mesh-%1-mesh").arg(k + 1)), finer))
            return 1;
        const QString job = QDir(outDir).filePath(QString("mesh-%1").arg(k + 1));
        QString results;
        if (const int code = solvePrepared(QFileInfo(setupFile).absolutePath(), "structural.static", setup, setupJson, mesh,
                                                 job, &results); code != 0)
            return code;
        if (const QString &kind = setup.steps.back().kind; kind == "frequency" || kind == "buckle" || gf::core::ofModes(setup.steps.back())) {
            std::fprintf(stderr, "gf-study: a mode's shape has no size of its own to compare; check it as a study, by "
                                 "its modes: gf-study converge STUDY -o DIR\n");
            return 1;
        }
        const gf::core::ResultPeaks peaks = gf::core::resultPeaks(results);
        if (!peaks.error.isEmpty()) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(peaks.error));
            return 1;
        }
        if (peaks.displacement < 0) {
            std::fprintf(stderr, "gf-study: %s holds no displacement; a heat step is checked as a study: "
                                 "gf-study converge STUDY -o DIR\n", qPrintable(results));
            return 1;
        }
        vtkUnstructuredGrid *g = mesh.points.front().grid;
        solved.push_back({finer, g->GetNumberOfCells(), g->GetNumberOfPoints(), peaks});
    }
    const bool mm = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const QString length = mm ? "mm" : "m", stress = mm ? "MPa" : "Pa";
    QJsonArray meshes;
    std::printf("\nmesh convergence (ratio %s; Celik et al. 2008, grid convergence index):\n",
                qPrintable(QString::number(ratio)));
    for (const Solved &s : solved) {
        std::printf("  every size over %-6s %8lld elements: largest displacement %s %s, largest von Mises %s\n",
                    qPrintable(QString::number(s.finer, 'g', 4)), static_cast<long long>(s.elements),
                    qPrintable(QString::number(s.peaks.displacement, 'g', 6)), qPrintable(length),
                    s.peaks.vonMises < 0 ? "none"
                                         : qPrintable(QString::number(s.peaks.vonMises, 'g', 6) + " " + stress));
        meshes.append(QJsonObject{{"finer", s.finer}, {"elements", double(s.elements)}, {"nodes", double(s.nodes)},
                                  {"largest displacement", s.peaks.displacement},
                                  {"largest von Mises stress", s.peaks.vonMises}});
    }
    // The ratios the meshes really have, from their element counts: Netgen
    // grades and rounds, so they are not the ratio asked for exactly.
    const double rCoarse = gf::core::refinementRatio(solved[0].elements, solved[1].elements);
    const double rFine = gf::core::refinementRatio(solved[1].elements, solved[2].elements);
    std::printf("  element sizes' ratios, from the counts: %s, then %s\n",
                qPrintable(QString::number(rCoarse, 'f', 3)), qPrintable(QString::number(rFine, 'f', 3)));
    QJsonObject verdicts;
    auto judge = [&](const char *quantity, const QString &unit, double a, double b, double c) {
        const QString words = gf::core::convergenceWords(quantity, unit, a, b, c, rCoarse, rFine);
        std::printf("  %s\n", qPrintable(words));
        verdicts[quantity] = words;
    };
    judge("largest displacement", length, solved[0].peaks.displacement, solved[1].peaks.displacement,
          solved[2].peaks.displacement);
    if (solved[0].peaks.vonMises >= 0)
        judge("largest von Mises stress", stress, solved[0].peaks.vonMises, solved[1].peaks.vonMises,
              solved[2].peaks.vonMises);
    QSaveFile report(QDir(outDir).filePath("convergence.json"));
    const QJsonObject json{{"ratio asked", ratio},
                           {"ratios from the element counts", QJsonArray{rCoarse, rFine}},
                           {"method", kConvergenceMethod},
                           {"meshes", meshes},
                           {"verdicts", verdicts}};
    if (!report.open(QIODevice::WriteOnly) || !gf::core::writeAll(report, QJsonDocument(json).toJson()) || !report.commit()) {
        std::fprintf(stderr, "gf-study: cannot write %s\n", qPrintable(report.fileName()));
        return 1;
    }
    std::printf("wrote %s\n", qPrintable(QDir(outDir).absoluteFilePath("convergence.json")));
    return 0;
}

int deck(const QString &setupFile, const QString &part, const QString &size, const QString &order,
         const QString &throughWall, const QString &outDir)
{
    gf::core::Setup setup;
    QJsonObject setupJson;
    gf::core::ResultsSeries mesh;
    // The deck beside the set-up unless -o says where; a mesh toolkit's job
    // beside the deck (review 2026-11-28: it went where the command was run).
    const QString dir = outDir.isEmpty() ? QFileInfo(setupFile).absolutePath() : outDir;
    if (!prepare(setupFile, part, size, order, throughWall, &setup, &setupJson, &mesh,
                 QDir(dir).filePath("mesh-job")))
        return 1;
    QString error;
    std::vector<gf::calculix::Bolt> bolts;
    mesh = gf::calculix::cutBolts(mesh, setup, &bolts, &error);
    const QString text = error.isEmpty() ? gf::calculix::analysisInp(setup, mesh, "mesh.inp", &error, bolts) : QString();
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    QDir().mkpath(dir);
    const QString meshPath = QDir(dir).filePath("mesh.inp");
    const QString deckPath = QDir(dir).filePath(QFileInfo(setupFile).completeBaseName() + ".inp");
    QSaveFile out(deckPath);
    if (!gf::calculix::writeMeshInp(mesh, meshPath, &error) || !out.open(QIODevice::WriteOnly)
        || !gf::core::writeAll(out, text.toUtf8()) || !out.commit()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error.isEmpty() ? "cannot write " + deckPath : error));
        return 1;
    }
    std::printf("wrote %s (the mesh: %lld nodes, %lld elements, with the set-up's groups as sets)\n",
                qPrintable(meshPath), static_cast<long long>(mesh.points.front().grid->GetNumberOfPoints()),
                static_cast<long long>(mesh.points.front().grid->GetNumberOfCells()));
    std::printf("wrote %s (the job's deck: %zu material%s, %zu step%s)\n", qPrintable(deckPath),
                setup.materials.size(), setup.materials.size() == 1 ? "" : "s", setup.steps.size(),
                setup.steps.size() == 1 ? "" : "s");
    return 0;
}

// A study run (study spec 2.2) by cli/StudyRunner: its out-of-date steps
// as they become ready, branches at the same time (--jobs, 2 by
// default), each in steps/<id>/runs/<n>/ with its run record; --again
// runs steps up to date again, a repeatable one held to its last run's
// bytes. Ctrl+C or SIGTERM stops it. 0 when every step is made, 3 when
// stopped, 1 otherwise.
int runStudy(const QString &path, const QString &jobsText, const QStringList &again)
{
    QString error;
    const gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    gf::cli::RunOptions options;
    bool ok = true;
    options.jobs = jobsText.isEmpty() ? 2 : jobsText.toInt(&ok);
    if (!ok || options.jobs < 1) {
        std::fprintf(stderr, "gf-study: --jobs is how many steps may run at once, 1 or more; not %s\n",
                     qPrintable(jobsText));
        return 1;
    }
    for (const QString &a : again)
        for (const QString &id : a.split(',', Qt::SkipEmptyParts)) {
            const gf::core::StudyStep *s = study.step(id.trimmed());
            if (!s || s->kind == "input") {
                std::fprintf(stderr, "gf-study: --again names steps that run; %s is %s\n", qPrintable(id),
                             s ? "an input" : "no step of the study");
                return 1;
            }
            options.again << s->id;
        }
    options.worker = QCoreApplication::applicationFilePath();
    options.verbose = verbose;
    qputenv("PATH", gf::core::pathWith(QCoreApplication::applicationDirPath(), qEnvironmentVariable("PATH")).toLocal8Bit());
    options.toolkitFolders = gf::core::studyToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS,
                                                           study.folder);
    gf::cli::StudyRunner runner(study, options);
    int code = 1;
    QEventLoop loop;
    QObject::connect(&runner, &gf::cli::StudyRunner::said, [](const QString &line, bool problem) {
        std::fprintf(problem ? stderr : stdout, "%s\n", qPrintable(line));
        std::fflush(problem ? stderr : stdout);
    });
    QObject::connect(&runner, &gf::cli::StudyRunner::finished, [&](int c) {
        code = c;
        loop.quit();
    });
    gf::core::catchSignals({SIGINT, SIGTERM}, onInterrupt);  // the window's Stop
    QTimer watchInterrupt;
    QObject::connect(&watchInterrupt, &QTimer::timeout, [&] {
        if (interrupted) {
            interrupted = 0;
            runner.stop();
        }
    });
    watchInterrupt.start(100);
    runner.start();
    loop.exec();
    return code;
}

// Meshing by a solve's error until its peak settles (core/Refine; study
// spec 3, "Loops"): the study run first, then pass after pass, each adding
// a mesh sized by the last solve's stress error and a solve on it to
// study.json, and run as gf-study run runs it. 0 when the passes stop of
// themselves or at the most asked, 1 on a fault, 3 when stopped.
int refineStudy(const QString &path, const QString &from, const QString &targetText, const QString &passesText,
                const QString &settleText)
{
    auto fail = [](const QString &why) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(why));
        return 1;
    };
    bool ok = true;
    const double target = targetText.toDouble(&ok);
    if (targetText.isEmpty() || !ok || !(target > 0))
        return fail("refine needs --target-error, the stress error in percent to bring every node under");
    const int most = passesText.isEmpty() ? 3 : passesText.toInt(&ok);
    if (!ok || most < 1)
        return fail("--passes is how many passes at most, 1 or more; not " + passesText);
    const double settle = settleText.isEmpty() ? 1 : settleText.toDouble(&ok);
    if (!ok || !(settle >= 0))
        return fail("--settle is the change in the peak, in percent, under which it has settled; not " + settleText);

    QString error;
    gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty())
        return fail(error);
    QString solve = from;
    if (solve.isEmpty())
        for (const gf::core::StudyStep &s : study.steps)
            if (s.kind == "solve")
                solve = s.id;  // the last
    if (solve.isEmpty())
        return fail("the study has no solve step to refine from");
    // Checked before anything runs.
    const auto named = std::find_if(study.steps.begin(), study.steps.end(),
                                    [&](const gf::core::StudyStep &s) { return s.id == solve; });
    if (named == study.steps.end())
        return fail("the study has no step " + solve);
    if (named->kind != "solve")
        return fail(QString("%1 is a%2 %3 step; refine starts from a solve")
                        .arg(solve, !named->kind.isEmpty() && QString("aeiou").contains(named->kind.front()) ? "n" : "", named->kind));
    if (const QString why = gf::core::whyNotRefined(study.setup); !why.isEmpty())
        return fail(why);
    {
        // What the next mesh is sized by, asked for if the study does not.
        QFile file(QDir(study.folder).filePath("study.json"));
        if (!file.open(QIODevice::ReadOnly))
            return fail("cannot read " + file.fileName());
        const QJsonObject before = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        if (const QJsonObject asked = gf::core::withStressError(before); asked != before) {
            if (!gf::core::replaceFile(file.fileName(), QJsonDocument(asked).toJson(), &error))
                return fail(error);
            std::printf("refine: \"stress error\" added to the set-up's output, to mesh by\n");
        }
    }
    const bool metres = study.setup.units == gf::core::Units::MetreNewtonSecond;
    const QString stress = metres ? "Pa" : "MPa";

    std::vector<gf::core::RefinePass> passes;
    for (;;) {
        // The study as it stands made up to date, the solve included.
        if (const int code = runStudy(study.folder, {}, {}); code != 0)
            return code;
        study = gf::core::readStudy(study.folder, &error);
        const QString results = gf::core::latestRun(study, solve).output("results");
        const gf::core::ResultPeaks peaks = gf::core::resultPeaks(results);
        const gf::mesh::ErrorSizes errors = gf::mesh::errorSizes(results, target, metres ? 1000 : 1, &error);
        if (!peaks.error.isEmpty() || peaks.vonMises < 0)
            return fail(QString("%1's results give no von Mises stress%2")
                            .arg(solve, peaks.error.isEmpty() ? QString() : ": " + peaks.error));
        if (errors.nodes == 0)
            return fail(QString("%1's results give no stress error to mesh by: %2").arg(solve, error));
        passes.push_back({solve, errors.nodes, peaks.vonMises, errors.over, errors.largestError});
        std::printf("refine: %s\n", qPrintable(gf::core::refineSummary({passes.back()}, target, stress).value(0)));
        const gf::core::RefineVerdict verdict = gf::core::refineVerdict(passes, target, settle / 100, most, stress);
        if (!verdict.again) {
            std::printf("refine: stopped: %s\n", qPrintable(verdict.why));
            for (const QString &line : gf::core::refineSummary(passes, target, stress).mid(int(passes.size())))
                std::printf("refine: %s\n", qPrintable(line));
            return 0;
        }
        // The next pass, written into study.json.
        QFile file(QDir(study.folder).filePath("study.json"));
        if (!file.open(QIODevice::ReadOnly))
            return fail("cannot read " + file.fileName());
        QString mesh, next;
        const QJsonObject after =
            gf::core::withRefinePass(QJsonDocument::fromJson(file.readAll()).object(), solve, target, &mesh, &next, &error);
        file.close();
        if (after.isEmpty())
            return fail(error);
        gf::core::readStudyJson(after, study.folder, &error);
        if (!error.isEmpty())
            return fail(error);
        QSaveFile out(file.fileName());
        if (!out.open(QIODevice::WriteOnly) || !gf::core::writeAll(out, QJsonDocument(after).toJson()) || !out.commit())
            return fail("cannot write " + out.fileName());
        std::printf("refine: %s; pass %zu: %s (meshed by %s's error, under %s %%) and %s added\n", qPrintable(verdict.why),
                    passes.size(), qPrintable(mesh), qPrintable(solve), qPrintable(QString::number(target, 'g', 3)),
                    qPrintable(next));
        std::fflush(stdout);
        solve = next;
    }
}

// What a study's solve is compared by, from its results: a flow's pressure
// drop and the forces on its walls; a part's largest displacement and von
// Mises stress; how far apart its temperatures are and the heat through
// each held face; a natural frequency or a buckling step's first three modes
// (their shapes have no size of their own to compare). Empty, and *error, if
// they hold none of it, or a flow that had not converged.
std::vector<gf::core::FlowValue> solvedValues(const QString &results, const gf::core::Setup &setup, bool *flow,
                                              QString *error)
{
    QFile reportFile(QFileInfo(results).absoluteDir().filePath("results.json"));
    const QJsonObject report =
        reportFile.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(reportFile.readAll()).object() : QJsonObject{};
    *flow = report.contains("flow");
    if (*flow)
        return gf::core::flowValues(report, error);
    const bool mm = setup.units == gf::core::Units::MillimetreNewtonSecond;
    std::vector<gf::core::FlowValue> values;
    if (const QJsonObject current = report["current"].toObject(); !current.isEmpty()) {
        error->clear();
        if (current.contains("resistance ohm"))
            values.push_back({"resistance", "ohm", current["resistance ohm"].toDouble()});
        values.push_back({"heat made", "W", current["power W"].toDouble()});
        for (const QJsonValue &h : current["held"].toArray()) {
            values.push_back({"current into " + h["group"].toString(), "A", h["current A"].toDouble()});
            values.push_back({"potential of " + h["group"].toString(), "V", h["potential V"].toDouble()});
        }
        for (const QJsonValue &l : current["largest"].toArray())
            values.push_back({"largest current density in " + l["material"].toString(), "A/m2", l["current density A/m2"].toDouble()});
        return values;
    }
    if (const QJsonObject electric = report["electric"].toObject(); !electric.isEmpty()) {
        error->clear();
        if (electric.contains("capacitance F"))
            values.push_back({"capacitance", "F", electric["capacitance F"].toDouble()});
        else
            values.push_back({"energy", "J", electric["energy J"].toDouble()});
        for (const QJsonValue &h : electric["held"].toArray())
            values.push_back({"charge on " + h["group"].toString(), "C", h["charge C"].toDouble()});
        for (const QJsonValue &l : electric["largest"].toArray())
            values.push_back({"strongest field in " + l["material"].toString(), "V/m", l["field V/m"].toDouble()});
        return values;
    }
    if (const QJsonObject magnetic = report["magnetic"].toObject(); !magnetic.isEmpty()) {
        error->clear();
        if (magnetic.contains("inductance H"))
            values.push_back({"inductance", "H", magnetic["inductance H"].toDouble()});
        values.push_back({"energy", "J", magnetic["energy J"].toDouble()});
        if (magnetic.contains("resistance ohm"))
            values.push_back({"resistance", "ohm", magnetic["resistance ohm"].toDouble()});
        for (const QJsonValue &l : magnetic["largest"].toArray())
            values.push_back({"strongest field in " + l["material"].toString(), "T", l["flux density T"].toDouble()});
        return values;
    }
    if (const QJsonObject piezo = report["piezoelectric"].toObject(); !piezo.isEmpty()) {
        error->clear();
        values.push_back({"largest displacement", mm ? "mm" : "m", piezo["displacement m"].toDouble() * (mm ? 1e3 : 1)});
        if (piezo.contains("capacitance F"))
            values.push_back({"capacitance", "F", piezo["capacitance F"].toDouble()});
        for (const QJsonValue &h : piezo["held"].toArray())
            if (h["unconnected"].toBool())
                values.push_back({"potential of " + h["group"].toString(), "V", h["potential V"].toDouble()});
            else
                values.push_back({"charge on " + h["group"].toString(), "C", h["charge C"].toDouble()});
        for (const QJsonValue &l : piezo["largest"].toArray())
            values.push_back({"largest von Mises stress in " + l["material"].toString(), mm ? "MPa" : "Pa", l["von Mises stress Pa"].toDouble() * (mm ? 1e-6 : 1)});
        return values;
    }
    if (gf::core::isAcoustic(setup) || setup.steps.front().kind == gf::core::kPiezoResonance) {
        error->clear();
        for (const QJsonValue &m : report["modes"].toArray())
            if (values.size() < 3)
                values.push_back({QString("resonance %1").arg(m["mode"].toInt()), "Hz", m["frequency"].toDouble()});
        if (values.empty())
            *error = results + ": no resonances to compare";
        return values;
    }
    if (const gf::core::AnalysisStep &last = setup.steps.back(); last.kind == "frequency" || last.kind == "buckle") {
        error->clear();
        // The last time points are the modes, each one's time its frequency
        // or its factor.
        const QJsonArray times = report["time points"].toArray();
        const bool ring = last.kind == "frequency";
        for (int k = 0; k < std::min(last.modes, 3); ++k)
            if (const int at = int(times.size()) - last.modes + k; at >= 0)
                values.push_back({QString(ring ? "natural frequency %1" : "buckling factor %1").arg(k + 1),
                                  ring ? "Hz" : "", times[at].toDouble()});
        if (values.empty())
            *error = results + ": no modes to compare";
        return values;
    }
    // Shaken: the most it reaches over the range, and where it rings.
    const QJsonObject shaken = report["response"].toObject();
    if (!shaken.isEmpty()) {
        error->clear();
        for (const QJsonValue &v : shaken["peaks"].toArray())
            values.push_back({v["quantity"].toString(), v["unit"].toString(), v["most"].toDouble()});
        if (const QJsonArray rings = shaken["natural frequencies"].toArray(); !rings.isEmpty())
            values.push_back({"natural frequency 1", "Hz", rings[0].toDouble()});
        if (values.empty())
            *error = results + ": no displacement or stress to compare";
        return values;
    }
    // Heat over time: its largest along the way, and what it has taken up by
    // the end; its last moment alone says little of its worst.
    const QJsonObject warmed = report["heat"].toObject()["over time"].toObject();
    if (!warmed.isEmpty()) {
        error->clear();
        for (const QJsonValue &v : warmed["extremes"].toArray()) {
            const QJsonObject o = v.toObject();
            const QString quantity = o["quantity"].toString(), unit = o["unit"].toString();
            if (quantity.startsWith("largest "))
                values.push_back({quantity, unit, o["most"].toDouble()});
            else if (quantity == "average")  // in kelvin, so of its own size: the rise
                values.push_back({"average temperature's rise", unit,
                                  o["at the end"].toDouble() - setup.steps.front().startTemperature});
            else if (quantity.startsWith("heat in at "))
                values.push_back({quantity + ", at the end", unit, o["at the end"].toDouble()});
        }
        if (values.empty())
            *error = results + ": no temperature, displacement or stress to compare";
        return values;
    }
    const gf::core::ResultPeaks peaks = gf::core::resultPeaks(results);
    *error = peaks.error;
    if (!error->isEmpty())
        return values;
    if (peaks.displacement >= 0)
        values.push_back({"largest displacement", mm ? "mm" : "m", peaks.displacement});
    if (peaks.vonMises >= 0)
        values.push_back({"largest von Mises stress", mm ? "MPa" : "Pa", peaks.vonMises});
    if (peaks.temperatures >= 0)
        values.push_back({"hottest less coldest", "K", peaks.temperatures});
    const QJsonObject heat = report["heat"].toObject();
    for (const QJsonValue &h : heat["held"].toArray())
        values.push_back({"heat in at " + h.toObject()["group"].toString(), heat["unit"].toString(),
                          h.toObject()["heat in"].toDouble()});
    if (values.empty())
        *error = results + ": no displacement, stress or temperature to compare";
    return values;
}

// How far a study's results can be trusted against its mesh: the study
// copied three times into outDir, each finer than the last by `ratio`
// (core::finerStudy), each run as gf-study run does, and its last solve
// compared: a flow's pressure drop and the forces on its walls, a part's
// largest displacement and von Mises stress. The study itself is not
// touched. Three meshes and the grid convergence index as converge above.
int convergeStudy(const QString &path, const QString &outDir, const QString &ratioText)
{
    auto fail = [](const QString &why) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(why));
        return 1;
    };
    if (outDir.isEmpty())
        return fail("converge needs -o DIR, the folder for its three studies");
    bool ratioOk = true;
    const double ratio = ratioText.isEmpty() ? 1.5 : ratioText.toDouble(&ratioOk);
    if (!ratioOk || !std::isfinite(ratio) || !(ratio >= 1.3))
        return fail(QString("--ratio is 1.3 or more, not %1").arg(ratioText));
    QString error;
    const gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty())
        return fail(error);
    const QDir from(QFileInfo(study.folder).absoluteFilePath());
    const QString to = QDir::cleanPath(QFileInfo(outDir).absoluteFilePath());
    if (gf::core::liesIn(to, from.absolutePath()))
        return fail("converge copies the study; -o is a folder outside it");
    if (gf::core::liesIn(from.absolutePath(), to))
        // Its copies would be made over the study's own files.
        return fail("converge writes its studies there; -o is a folder the study does not lie in");
    // A check's folder is known by its convergence.json, there from the
    // start; anything else in a folder is someone's own.
    if (const QDir there(to); there.exists() && !there.isEmpty() && !there.exists("convergence.json"))
        return fail(to + " holds something else; -o is a new folder, or a mesh check's own");
    QString solve, mesh;
    for (const gf::core::StudyStep &s : study.steps)
        if (s.kind == "solve") {
            solve = s.id;  // the last, and the mesh it is solved on
            const auto on = s.inputs.find("mesh");
            const gf::core::StudyStep *of =
                on == s.inputs.end() || on->second.empty() ? nullptr : study.step(on->second.front().section('.', 0, 0));
            mesh = of && of->kind == "mesh" ? of->id : QString();
        }
    if (solve.isEmpty() || mesh.isEmpty())
        return fail("converge needs a study with a mesh and a solve step");
    QFile file(from.filePath("study.json"));
    if (!file.open(QIODevice::ReadOnly))
        return fail("cannot read " + file.fileName());
    const QJsonObject asked = QJsonDocument::fromJson(file.readAll()).object();
    file.close();

    const QString fingerprint = gf::core::studyFingerprint(from.absolutePath(), asked);

    const bool mm = study.setup.units == gf::core::Units::MillimetreNewtonSecond;
    struct Solved {
        double finer, elements;
        std::vector<gf::core::FlowValue> values;
        QJsonObject report;  // the solve's results.json
    };
    std::vector<Solved> solved;
    bool flow = false;
    if (!QDir(to).exists("convergence.json")) {
        QDir().mkpath(to);
        if (!gf::core::replaceFile(QDir(to).filePath("convergence.json"),
                                   QJsonDocument(QJsonObject{{"study", from.absolutePath()}}).toJson(), &error))
            return fail(error);
    }
    for (int k = 0; k < 3; ++k) {
        const double finer = std::pow(ratio, k);
        std::printf("mesh %d of 3: every size over %s\n", k + 1, qPrintable(QString::number(finer, 'g', 4)));
        std::fflush(stdout);
        // The study's files, without its runs.
        const QDir copy(QDir(to).filePath(QString("mesh-%1").arg(k + 1)));
        QDirIterator files(from.absolutePath(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const QString file = files.next(), name = from.relativeFilePath(file);
            if (name.startsWith("steps/") || name == "study.json")
                continue;
            const QString target = copy.filePath(name);
            QDir().mkpath(QFileInfo(target).absolutePath());
            QFile::remove(target);
            if (!QFile::copy(file, target))
                return fail("cannot copy " + file + " to " + target);
        }
        QDir().mkpath(copy.absolutePath());
        QSaveFile written(copy.filePath("study.json"));
        if (!written.open(QIODevice::WriteOnly)
            || !gf::core::writeAll(written, QJsonDocument(gf::core::finerStudy(asked, finer)).toJson()) || !written.commit())
            return fail("cannot write " + written.fileName());
        if (const int code = runStudy(copy.absolutePath(), {}, {}); code != 0)
            return code;
        const gf::core::Study made = gf::core::readStudy(copy.absolutePath(), &error);
        if (!error.isEmpty())
            return fail(error);
        const QString results = gf::core::latestRun(made, solve).output("results");
        const gf::core::ResultsSeries grid = gf::core::readMeshFile(gf::core::latestRun(made, mesh).output("mesh"), &error);
        if (!error.isEmpty() || grid.points.empty())
            return fail(QString("mesh %1's mesh: %2").arg(k + 1).arg(error));
        Solved s{finer, double(grid.points.front().grid->GetNumberOfCells()), {}};
        s.values = solvedValues(results, study.setup, &flow, &error);
        if (!error.isEmpty())
            return fail(QString("mesh %1: %2").arg(k + 1).arg(error));
        if (QFile r(QFileInfo(results).absoluteDir().filePath("results.json")); r.open(QIODevice::ReadOnly))
            s.report = QJsonDocument::fromJson(r.readAll()).object();
        solved.push_back(s);
    }
    std::printf("\nmesh convergence (ratio %s; Celik et al. 2008, grid convergence index):\n",
                qPrintable(QString::number(ratio)));
    QJsonArray meshes;
    for (const Solved &s : solved) {
        QStringList words;
        QJsonObject one{{"finer", s.finer}, {"elements", s.elements}};
        for (const gf::core::FlowValue &v : s.values) {
            words << QString("%1 %2 %3").arg(v.quantity, QString::number(v.value, 'g', 6), v.unit);
            one[v.quantity] = v.value;
        }
        std::printf("  every size over %-6s %8.0f elements: %s\n", qPrintable(QString::number(s.finer, 'g', 4)), s.elements,
                    qPrintable(words.join(", ")));
        if (const QString walls = gf::core::wallDistanceWords(s.report); !walls.isEmpty()) {
            std::printf("      at the walls: %s\n", qPrintable(walls));
            one["y+"] = s.report["flow"].toObject()["y+"];
        }
        meshes.append(one);
    }
    const double rCoarse = gf::core::refinementRatio(solved[0].elements, solved[1].elements);
    const double rFine = gf::core::refinementRatio(solved[1].elements, solved[2].elements);
    std::printf("  element sizes' ratios, from the counts: %s, then %s\n",
                qPrintable(QString::number(rCoarse, 'f', 3)), qPrintable(QString::number(rFine, 'f', 3)));
    QJsonObject verdicts, settles;
    for (size_t q = 0; q < solved[0].values.size(); ++q) {
        const gf::core::FlowValue &v = solved[0].values[q];
        const QString words = gf::core::convergenceWords(v.quantity, v.unit, v.value, solved[1].values[q].value,
                                                         solved[2].values[q].value, rCoarse, rFine, flow);
        std::printf("  %s\n", qPrintable(words));
        verdicts[v.quantity] = words;
        settles[v.quantity] = gf::core::convergence(v.value, solved[1].values[q].value, solved[2].values[q].value,
                                                    rCoarse, rFine).settles();
    }
    // Three meshes, one time step: what the steps cost is in all of them.
    if (const std::optional<gf::core::OverTime> &over = study.setup.steps.back().overTime; over)
        std::printf("  the time step was %s s on every mesh, so what it costs is not in this: solve once more with half of "
                    "it to see\n",
                    qPrintable(QString::number(over->timeStep)));
    QSaveFile report(QDir(to).filePath("convergence.json"));
    const QJsonObject json{{"study", from.absolutePath()},
                           {"ratio asked", ratio},
                           {"ratios from the element counts", QJsonArray{rCoarse, rFine}},
                           {"method", kConvergenceMethod},
                           {"meshes", meshes},
                           {"verdicts", verdicts},
                           {"settles", settles},
                           {"fingerprint", fingerprint}};
    if (!report.open(QIODevice::WriteOnly) || !gf::core::writeAll(report, QJsonDocument(json).toJson()) || !report.commit())
        return fail("cannot write " + report.fileName());
    std::printf("wrote %s\n", qPrintable(report.fileName()));
    return 0;
}

// What a parameter study may vary: every number of the study that the
// window's Properties edit, as a plan names it.
// Of a file that draws a part, the dimensions it lets be set.
int studyParameters(const QString &path, bool json)
{
    QString error;
    if (gf::core::isFreeCadFile(path) || path.endsWith(".geo")) {
        const auto dimensions = gf::core::PartDrawer().dimensionsOf(path, &error);
        if (!error.isEmpty()) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
            return 1;
        }
        QJsonArray all;
        for (const gf::core::ScriptConstant &c : dimensions)
            all.append(QJsonObject{{"constant", c.name}, {"unit", c.unit}, {"value", c.number ? QJsonValue(c.value) : QJsonValue()}});
        if (json) {
            std::printf("%s\n", QJsonDocument(all).toJson(QJsonDocument::Compact).constData());
            return 0;
        }
        std::printf(dimensions.empty() ? "%s lets no dimension be set\n" : "The dimensions %s lets be set, and their values now:\n",
                    qPrintable(QFileInfo(path).fileName()));
        for (const gf::core::ScriptConstant &c : dimensions)
            std::printf("  \"constant\": \"%s\"   %s%s\n", qPrintable(c.name),
                        qPrintable(c.number ? gf::core::tableNumber(c.value) : QString("worked out")),
                        qPrintable(c.unit.isEmpty() ? QString() : " " + c.unit));
        return 0;
    }
    const gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    if (json) {
        QJsonArray all;
        for (const gf::core::Variable &v : gf::core::studyVariables(study))
            all.append(QJsonObject{{"item", v.item}, {"field", v.field}, {"title", v.title}, {"label", v.label},
                                   {"unit", v.unit}, {"value", v.value}, {"from card", v.fromCard}});
        std::printf("%s\n", QJsonDocument(all).toJson(QJsonDocument::Compact).constData());
        return 0;
    }
    std::printf("What a parameter study may vary (\"item\", \"field\"), and its value now:\n");
    for (const gf::core::Variable &v : gf::core::studyVariables(study))
        std::printf("  \"item\": \"%s\", \"field\": \"%s\"   %s, %s: %s%s%s\n", qPrintable(v.item), qPrintable(v.field),
                    qPrintable(v.title), qPrintable(v.label), qPrintable(gf::core::tableNumber(v.value)),
                    qPrintable(v.unit.isEmpty() ? QString() : " " + v.unit), v.fromCard ? " (its card's)" : "");
    return 0;
}

// A model trained on a parameter study's cases (python/gridforge/surrogate.py)
// by the Python found here: what the window's Train a Model runs.
int trainModel(const QString &sweep, const QString &model)
{
    if (model.isEmpty()) {
        std::fprintf(stderr, "gf-study: train needs -o MODEL, a new folder for the model\n");
        return 1;
    }
    const QString python = gf::core::pythonProgram();
    if (python.isEmpty()) {
        std::fprintf(stderr, "gf-study: training a model needs Python with numpy, VTK and scikit-learn, and no Python is "
                             "found here; GF_PYTHON3 names one. Asking a trained model needs none\n");
        return 1;
    }
    gf::core::Toolkit as;
    as.command = QStringList{"{python}"};
    QProcess run;
    gf::core::endsWithThisProcess(run);
    run.setProcessEnvironment(gf::core::environmentFor(as));
    run.setProcessChannelMode(QProcess::ForwardedChannels);
    gf::core::catchSignals({SIGINT, SIGTERM}, onInterrupt);
    QEventLoop loop;
    QObject::connect(&run, &QProcess::finished, &loop, &QEventLoop::quit);
    QObject::connect(&run, &QProcess::errorOccurred, &loop, [&](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            loop.quit();
    });
    QTimer watch;
    bool stopped = false;
    QObject::connect(&watch, &QTimer::timeout, [&] {
        if (!interrupted || stopped)
            return;
        stopped = true;
        gf::core::askToStop(run);
        QTimer::singleShot(5000, &run, [&run] { run.kill(); });
    });
    watch.start(100);
    QTimer::singleShot(0, [&] {
        run.start(python, {"-m", "gridforge.surrogate", QFileInfo(sweep).absoluteFilePath(), "-o",
                           QFileInfo(model).absoluteFilePath()});
    });
    loop.exec();
    if (run.error() == QProcess::FailedToStart) {
        std::fprintf(stderr, "gf-study: %s cannot be started\n", qPrintable(python));
        return 1;
    }
    return !stopped && run.exitStatus() == QProcess::NormalExit ? run.exitCode() : 1;
}

// One of those numbers set in study.json, checked as the window's Apply
// checks it: refused, the file is left as it was.
int setNumber(const QString &path, const QString &item, const QString &field, const QString &value)
{
    bool number = false;
    const double v = value.toDouble(&number);
    QString error;
    const gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    bool known = false;
    for (const gf::core::Variable &one : gf::core::studyVariables(study))
        known = known || (one.item == item && one.field == field);
    if (!number)
        error = QString("%1 is not a number").arg(value);
    else if (!known)
        error = QString("the study has no \"%1\", \"%2\"; gf-study parameters STUDY lists what it has").arg(item, field);
    else
        gf::core::editStudy(study.folder, item, {{field, v}}, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    return 0;
}

// What a trained model (core/ReducedModel) predicts at these inputs, in
// place of a solve: DIR/results/results.vtkhdf and results.json beside it, both
// saying that it is a prediction, and whether it is one the model was
// trained for.
int predictWith(const QString &folder, const QStringList &set, const QString &outDir)
{
    auto fail = [](const QString &why) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(why));
        return 1;
    };
    if (outDir.isEmpty())
        return fail("predict needs -o DIR, the folder for what it gives");
    std::map<QString, double> inputs;
    for (const QString &one : set) {
        const qsizetype eq = one.lastIndexOf('=');
        bool ok = false;
        const double v = eq > 0 ? one.mid(eq + 1).toDouble(&ok) : 0;
        if (!ok)
            return fail("--set is NAME=VALUE, not " + one);
        inputs[one.left(eq).trimmed()] = v;
    }
    QString error;
    const gf::core::ReducedModel model = gf::core::readReducedModel(folder, &error);
    if (!error.isEmpty())
        return fail(error);
    const gf::core::Prediction p = gf::core::predict(model, inputs, &error);
    if (!error.isEmpty())
        return fail(error);
    const QDir out(outDir);
    if (!out.mkpath("results"))
        return fail("cannot make " + out.filePath("results"));
    if (!gf::core::writeVtkHdf(p.series, out.filePath("results/results.vtkhdf"), &error)
        || !gf::core::replaceFile(out.filePath("results/results.json"),
                                  QJsonDocument(gf::core::predictionReport(model, p)).toJson(), &error))
        return fail(error);
    for (const QString &line : p.series.provenance)
        std::printf("%s\n", qPrintable(line));
    // Give or take: the model's own word, which holds inside its range only.
    for (const QString &line : gf::core::predictedNumbers(gf::core::predictionReport(model, p)))
        std::printf("%s\n", qPrintable(line));
    std::printf("%s\nwrote %s\n",
                p.inside ? "(give or take: two standard deviations)" : "how far off is not known: outside its range",
                qPrintable(out.filePath("results/results.vtkhdf")));
    return 0;
}

// A parameter study (core/Sweep, docs/parameter-studies.md): each case a
// whole study of its own in DIR/cases/<n>, run by gf-study run in a
// process of its own, `jobs` at once. A case that fails is said and the
// others go on; a case already made is up to date and left. What each gave
// is in DIR/table.csv for a spreadsheet, and in DIR/sweep.json with where
// it came from. 1 if any case failed.
// A study's files copied to another folder, without its runs, its study.json
// and those `except`, which the copy has of its own.
bool copyStudyFiles(const QDir &from, const QDir &to, const std::function<bool(const QString &)> &except, QString *why)
{
    QDirIterator files(from.absolutePath(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString source = files.next(), name = from.relativeFilePath(source);
        if (name.startsWith("steps/") || name == "study.json" || except(name))
            continue;
        const QString target = to.filePath(name);
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile::remove(target);
        if (!QFile::copy(source, target)) {
            *why = "cannot copy " + source + " to " + target;
            return false;
        }
    }
    return QDir().mkpath(to.absolutePath());
}

int lookAtStudy(const QString &path)
{
    auto fail = [](const QString &why) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(why));
        return 1;
    };
    QString error;
    const gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty())
        return fail(error);
    auto object = [](const QString &file) {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    };
    const QDir from(study.folder), to(gf::core::quickLookFolder(study.folder));
    const QJsonObject coarse = gf::core::quickLookStudy(object(from.filePath("study.json")), &error);
    if (!error.isEmpty())
        return fail("no quick look: " + error);
    // Somebody's own folder of that name is left alone.
    if (to.exists() && !to.isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot)
        && !object(to.filePath("study.json"))["setup"].toObject().contains("quick look"))
        return fail(to.absolutePath() + " holds something else, and a quick look is kept there");
    // The study.json first: a copy cut short is then still known for a quick look.
    QDir().mkpath(to.absolutePath());
    if (!gf::core::replaceFile(to.filePath("study.json"), QJsonDocument(coarse).toJson(), &error)
        || !copyStudyFiles(from, to, [](const QString &) { return false; }, &error))
        return fail(error);
    if (const int code = runStudy(to.absolutePath(), {}, {}); code != 0)
        return code;
    const gf::core::Study made = gf::core::readStudy(to.absolutePath(), &error);
    bool flow = false;
    if (error.isEmpty())
        for (const gf::core::FlowValue &v :
             solvedValues(gf::core::latestRun(made, made.stepsOf("solve").front()->id).output("results"), made.setup, &flow, &error))
            std::printf("%s: %s %s\n", qPrintable(v.quantity), qPrintable(QString::number(v.value, 'g', 4)), qPrintable(v.unit));
    if (!error.isEmpty())
        return fail(error);
    std::printf("%s\n", qPrintable(gf::core::quickLookWords(made.setup.quickLook)));
    return 0;
}

int sweepStudy(const QString &planPath, const QString &outDir, const QString &jobsText)
{
    auto fail = [](const QString &why) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(why));
        return 1;
    };
    if (outDir.isEmpty())
        return fail("sweep needs -o DIR, the folder for its cases");
    bool ok = true;
    const int jobs = jobsText.isEmpty() ? 2 : jobsText.toInt(&ok);
    if (!ok || jobs < 1)
        return fail("--jobs is how many cases may run at once, 1 or more; not " + jobsText);
    QFile planFile(planPath);
    if (!planFile.open(QIODevice::ReadOnly))
        return fail("cannot read " + planPath);
    const QJsonDocument planJson = QJsonDocument::fromJson(planFile.readAll());
    planFile.close();
    if (!planJson.isObject())
        return fail(planPath + " is not JSON");
    QString error;
    const gf::core::Sweep sweep = gf::core::readSweep(planJson.object(), &error);
    if (!error.isEmpty())
        return fail(planPath + ": " + error);
    const QDir planDir = QFileInfo(planPath).absoluteDir();
    const gf::core::Study study = gf::core::readStudy(planDir.absoluteFilePath(sweep.study), &error);
    if (!error.isEmpty())
        return fail(error);
    const QDir from(QFileInfo(study.folder).absoluteFilePath());
    const QDir to(QDir::cleanPath(QFileInfo(outDir).absoluteFilePath()));
    if (gf::core::liesIn(to.absolutePath(), from.absolutePath()))
        return fail("sweep copies the study; -o is a folder outside it");
    if (gf::core::liesIn(from.absolutePath(), to.absolutePath()))
        return fail("sweep writes its cases there; -o is a folder the study does not lie in");
    // The plan itself may lie in it, as the window keeps it.
    const QStringList there = to.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    const bool planOnly = there.size() == 1 && QFileInfo(to.filePath(there[0])) == QFileInfo(planPath);
    if (!there.isEmpty() && !planOnly && !to.exists("sweep.json"))
        return fail(to.absolutePath() + " holds something else; -o is a new folder, or a sweep's own");
    QString solve, mesh;
    for (const gf::core::StudyStep &s : study.steps)
        if (s.kind == "solve") {
            solve = s.id;  // the last, and the mesh it is solved on
            const auto on = s.inputs.find("mesh");
            const gf::core::StudyStep *of =
                on == s.inputs.end() || on->second.empty() ? nullptr : study.step(on->second.front().section('.', 0, 0));
            mesh = of && of->kind == "mesh" ? of->id : QString();
        }
    if (solve.isEmpty() || mesh.isEmpty())
        return fail("sweep needs a study with a mesh and a solve step");
    QFile file(from.filePath("study.json"));
    if (!file.open(QIODevice::ReadOnly))
        return fail("cannot read " + file.fileName());
    const QJsonObject asked = QJsonDocument::fromJson(file.readAll()).object();
    file.close();

    // A geometry drawn anew for each case, from the plan's Gmsh script or
    // FreeCAD file.
    std::map<QString, QString> drawn;  // the geometry's file in the study, and its script
    gf::core::PartDrawer drawer;
    std::map<QString, std::vector<gf::core::ScriptConstant>> dimensions;  // each script's
    std::map<QString, QByteArray> scripts;  // each as it was allowed to run
    for (const gf::core::SweepParameter &p : sweep.parameters) {
        if (p.geometry.isEmpty())
            continue;
        const gf::core::StudyStep *input = study.step(p.geometry);
        if (!input || input->kind != "input")
            return fail(QString("parameter \"%1\": the study has no input step %2").arg(p.name, p.geometry));
        const QString name = from.relativeFilePath(from.absoluteFilePath(input->file));
        const QString script = planDir.absoluteFilePath(p.script);
        if (!dimensions.count(script)) {
            dimensions[script] = drawer.dimensionsOf(script, &error);
            if (!error.isEmpty())
                return fail(QString("parameter \"%1\": %2").arg(p.name, error));
        }
        // Gmsh takes a value from outside only for a constant declared so;
        // any other would keep its own, every case the same, unsaid.
        const auto &constants = dimensions[script];
        if (std::none_of(constants.begin(), constants.end(), [&](const auto &c) { return c.name == p.constant; })) {
            if (!gf::core::isFreeCadFile(script))
                return fail(QString("parameter \"%1\": %2 has no DefineConstant[ %3 = ... ], which is what lets it be set")
                                .arg(p.name, p.script, p.constant));
            QStringList has;
            for (const auto &c : constants)
                has << c.name;
            return fail(QString("parameter \"%1\": %2 has no dimension %3 that can be set; it has %4")
                            .arg(p.name, p.script, p.constant, has.isEmpty() ? QString("none") : has.join(", ")));
        }
        if (drawn.count(name) && drawn[name] != script)
            return fail(QString("%1 is drawn by two scripts").arg(name));
        if (!scripts.count(script)) {
            QFile text(script);
            if (!text.open(QIODevice::ReadOnly))
                return fail(QString("parameter \"%1\": cannot read %2").arg(p.name, script));
            scripts[script] = text.readAll();
        }
        if (!gf::core::isFreeCadFile(script) && !gf::core::scriptTrusted(scripts[script]))
            return fail(QString("the plan's Gmsh script, %1, can run any program, and has not been allowed to: "
                                "gf-study trust %2 allows it, if you trust who made it")
                            .arg(p.script, planPath));
        drawn[name] = script;
        if (!gf::core::isFreeCadFile(script) && qEnvironmentVariable("GF_GMSH").isEmpty()
            && QStandardPaths::findExecutable("gmsh").isEmpty())
            return fail(QString("parameter \"%1\" needs Gmsh to draw the geometry, and there is none on PATH").arg(p.name));
    }

    const std::vector<std::vector<double>> cases = gf::core::sweepCases(sweep);
    // Every case's study made and read before any is run.
    std::vector<QJsonObject> studies;
    std::vector<gf::core::Setup> setups;
    for (size_t k = 0; k < cases.size(); ++k) {
        studies.push_back(gf::core::caseStudy(asked, sweep, cases[k], &error));
        // The faces of a part drawn anew have other areas than those the
        // groups were made on; each case's faces are counted instead, below.
        if (!drawn.empty() && error.isEmpty()) {
            QJsonObject setup = studies.back()["setup"].toObject(), groups = setup["groups"].toObject();
            for (const QString &group : groups.keys()) {
                QJsonObject g = groups[group].toObject();
                g.remove("signatures");
                groups[group] = g;
            }
            setup["groups"] = groups;
            studies.back()["setup"] = setup;
        }
        if (error.isEmpty())
            setups.push_back(gf::core::readStudyJson(studies.back(), from.absolutePath(), &error).setup);
        if (!error.isEmpty())
            return fail(QString("case %1: %2").arg(k + 1).arg(error));
    }
    // A steady flow is begun from its nearest solved case, where every case has
    // the one mesh.
    gf::core::SweepStarts starts;
    const gf::core::AnalysisStep *step = study.setup.steps.empty() ? nullptr : &study.setup.steps.front();
    const bool warm = sweep.nearest && drawn.empty() && step && step->kind == "flow" && !step->overTime && study.step(solve)->by == "openfoam"
                      && std::all_of(studies.begin(), studies.end(), [&](const QJsonObject &one) {
                             return one["steps"] == asked["steps"] && one["setup"].toObject()["groups"] == asked["setup"].toObject()["groups"];
                         });
    if (warm) {
        starts = gf::core::sweepStarts(cases);
    } else {
        starts.from.assign(cases.size(), -1);
        for (size_t k = 0; k < cases.size(); ++k)
            starts.order.push_back(int(k));
    }
    auto shown = [](double v) { return QString::number(v, 'g', 6); };
    const auto exact = gf::core::tableNumber;
    const int digits = std::max(3, int(QString::number(cases.size()).size()));
    std::printf("%zu cases of %s, %d at once\n", cases.size(), qPrintable(from.dirName()), jobs);
    std::fflush(stdout);

    struct Made {
        QString state = "not run", why;
        std::vector<gf::core::FlowValue> values;
        int faces = 0, solids = 0;
        int begunFrom = -1;
        QString words;
    };
    std::vector<Made> made(cases.size());
    const bool mm = study.setup.units == gf::core::Units::MillimetreNewtonSecond;
    auto caseDir = [&](size_t k) { return QDir(to.filePath(QString("cases/%1").arg(k + 1, digits, 10, QChar('0')))); };

    // A case's folder: the study's files without its runs, its own
    // study.json, and its geometry drawn unless it is these values' already.
    auto prepare = [&](size_t k, QString *why) {
        if (!drawn.empty())
            drawer.willReach(to.absolutePath());
        const QDir dir = caseDir(k);
        if (!copyStudyFiles(from, dir, [&](const QString &name) { return drawn.count(name) > 0; }, why))
            return false;
        for (const auto &[name, script] : drawn) {
            const QByteArray lines = scripts.at(script);
            QJsonObject constants;
            std::map<QString, double> values;
            for (size_t p = 0; p < sweep.parameters.size(); ++p)
                if (const gf::core::SweepParameter &of = sweep.parameters[p];
                    !of.geometry.isEmpty() && planDir.absoluteFilePath(of.script) == script) {
                    constants[of.constant] = cases[k][p];
                    values[of.constant] = cases[k][p];
                }
            const QString step = dir.filePath(name), kept = dir.filePath("geometry/" + QFileInfo(script).fileName());
            QJsonObject now{{"script sha256", QString::fromLatin1(
                                                        QCryptographicHash::hash(lines, QCryptographicHash::Sha256).toHex())},
                            {"constants", constants}};
            QFile was(kept + ".json");
            if (QFile::exists(step) && was.open(QIODevice::ReadOnly)) {
                QJsonObject then = QJsonDocument::fromJson(was.readAll()).object();
                then.remove("drawn by");
                if (then == now)
                    continue;  // drawn already: a STEP file holds the time, so again would be other bytes
            }
            was.close();
            QDir().mkpath(QFileInfo(kept).absolutePath());
            QDir().mkpath(QFileInfo(step).absolutePath());
            QFile::remove(kept + ".json");
            QFile::remove(step);
            QFile copy(kept);
            if (!copy.open(QIODevice::WriteOnly) || copy.write(lines) != lines.size()) {
                *why = "cannot write " + kept;
                return false;
            }
            copy.close();
            QString by;
            if (!drawer.draw(kept, values, step, why, &by))
                return false;
            if (!by.isEmpty())
                now["drawn by"] = by;
            QSaveFile record(kept + ".json");
            if (!record.open(QIODevice::WriteOnly) || !gf::core::writeAll(record, QJsonDocument(now).toJson()) || !record.commit()) {
                *why = "cannot write " + record.fileName();
                return false;
            }
        }
        QJsonObject own = studies[k];
        auto withStart = [](QJsonObject one, const QJsonValue &start) {
            QJsonObject setup = one["setup"].toObject();
            QJsonArray steps = setup["steps"].toArray();
            QJsonObject flow = steps[0].toObject();
            if (start.isUndefined())
                flow.remove("start");
            else
                flow["start"] = start;
            steps[0] = flow;
            setup["steps"] = steps;
            one["setup"] = setup;
            return one;
        };
        if (warm) {
            // Solved already, however it was begun: left as it is.
            QFile there(dir.filePath("study.json"));
            const QJsonObject was = there.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(there.readAll()).object() : QJsonObject();
            there.close();
            QString unread;
            const bool same = !was.isEmpty() && !was["setup"].toObject()["steps"].toArray().isEmpty() && withStart(was, QJsonValue::Undefined) == own;
            const gf::core::Study before = same ? gf::core::readStudy(dir.absolutePath(), &unread) : gf::core::Study{};
            const int parent = starts.from[k];
            if (same && unread.isEmpty() && !gf::core::latestRun(before, solve).output("results").isEmpty()) {
                own = was;
            } else if (parent >= 0 && made[size_t(parent)].state == "solved") {
                const gf::core::Study solved = gf::core::readStudy(caseDir(size_t(parent)).absolutePath(), &unread);
                const QString results = unread.isEmpty() ? gf::core::latestRun(solved, solve).output("results") : QString();
                const QDir kept(QFileInfo(results).absoluteDir().filePath("../work/case"));
                QString last;
                for (const QString &d : kept.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                    if (bool number = false; d.toDouble(&number) > last.toDouble() && number)
                        last = d;
                // Not kept: from still fluid, as a case with none to begin from.
                if (!results.isEmpty() && !last.isEmpty() && !gf::core::startHash(kept.filePath(last)).isEmpty()) {
                    if (!gf::core::copyStart(kept.filePath(last), dir.filePath("start"), why))
                        return false;
                    own = withStart(own, QJsonObject{{"folder", "start"},
                                                     {"from", QString("case %1").arg(parent + 1)},
                                                     {"scale", gf::core::speedRatio(setups[k], setups[size_t(parent)])},
                                                     {"sha256", gf::core::startHash(dir.filePath("start"))}});
                }
            }
            const QJsonObject flow = own["setup"].toObject()["steps"].toArray().first().toObject();
            const QString of = flow["start"].toObject()["from"].toString();
            made[k].begunFrom = of.startsWith("case ") ? of.mid(5).toInt() - 1 : -1;
        }
        QSaveFile written(dir.filePath("study.json"));
        if (!written.open(QIODevice::WriteOnly) || !gf::core::writeAll(written, QJsonDocument(own).toJson())
            || !written.commit()) {
            *why = "cannot write " + written.fileName();
            return false;
        }
        return true;
    };
    auto read = [&](size_t k) {
        Made &m = made[k];
        const gf::core::Study one = gf::core::readStudy(caseDir(k).absolutePath(), &m.why);
        bool flow = false;
        if (m.why.isEmpty())
            m.values = solvedValues(gf::core::latestRun(one, solve).output("results"), study.setup, &flow, &m.why);
        QString unread;
        if (const QString made = one.steps.empty() ? QString() : gf::core::latestRun(one, mesh).output("mesh");
            !made.isEmpty()) {
            const gf::core::ResultsSeries grid = gf::core::readMeshFile(made, &unread);
            for (const gf::core::NamedSet &set : grid.sets)
                if (set.nodes) {
                    static const QRegularExpression face("^Face[0-9]+$"), solid("^Solid[0-9]+$");
                    m.faces += face.match(set.name).hasMatch() ? 1 : 0;
                    m.solids += solid.match(set.name).hasMatch() ? 1 : 0;
                }
        }
        if (m.why.isEmpty())
            m.why = unread;
        m.state = m.why.isEmpty() ? "solved" : "failed";
    };
    QJsonArray inputs;  // what varies: the study's own value of each
    auto write = [&]() {
        QStringList columns;  // every quantity any case gave, in the order met
        for (const Made &m : made)
            for (const gf::core::FlowValue &v : m.values)
                if (const QString c = QString("%1 (%2)").arg(v.quantity, v.unit); !columns.contains(c))
                    columns << c;
        QStringList head{"case"};
        QJsonObject units;
        for (const gf::core::SweepParameter &p : sweep.parameters) {
            QString unit;
            if (!p.item.isEmpty())
                for (const gf::core::EditableField &f : gf::core::editableFields(study, p.item))
                    if (f.name == p.field)
                        unit = f.unit;
            if (const auto of = dimensions.find(planDir.absoluteFilePath(p.script)); !p.constant.isEmpty() && of != dimensions.end())
                for (const auto &c : of->second)
                    if (c.name == p.constant)
                        unit = c.unit;
            if (!unit.isEmpty())
                units[p.name] = unit;
            head << (unit.isEmpty() ? p.name : QString("%1 (%2)").arg(p.name, unit));
        }
        QString table = gf::core::csvLine(head + QStringList{"state"} + columns + QStringList{"why"});
        QJsonArray list;
        for (size_t k = 0; k < cases.size(); ++k) {
            const Made &m = made[k];
            QStringList line{QString::number(k + 1)};
            QJsonObject values, results;
            for (size_t p = 0; p < cases[k].size(); ++p) {
                line << exact(cases[k][p]);
                values[sweep.parameters[p].name] = cases[k][p];
            }
            line << m.state;
            for (const QString &c : columns) {
                QString cell;
                for (const gf::core::FlowValue &v : m.values)
                    if (QString("%1 (%2)").arg(v.quantity, v.unit) == c) {
                        cell = exact(v.value);
                        results[v.quantity] = QJsonObject{{"value", v.value}, {"unit", v.unit}};
                    }
                line << cell;
            }
            table += gf::core::csvLine(line << m.why);
            QJsonObject one{{"case", int(k + 1)}, {"folder", to.relativeFilePath(caseDir(k).absolutePath())},
                            {"parameters", values}, {"state", m.state}};
            if (m.begunFrom >= 0)
                one["begun from"] = m.begunFrom + 1;
            if (!m.values.empty())
                one["results"] = results;
            if (!m.why.isEmpty())
                one["why"] = m.why;
            list.append(one);
        }
        const QJsonObject record{{"format", "gridforge-sweep"},
                                 {"version", "1.0"},
                                 {"plan", planJson.object()},
                                 {"study", from.absolutePath()},
                                 {"fingerprint", gf::core::studyFingerprint(from.absolutePath(), asked)},
                                 {"made by", QString("%1 %2 (build %3)")
                                                 .arg(gf::core::applicationName(), gf::core::applicationVersion(),
                                                      gf::core::applicationBuild())},
                                 {"units", units},
                                 {"inputs", inputs},
                                 {"cases", list}};
        for (const auto &[name, bytes] : {std::pair{QString("table.csv"), table.toUtf8()},
                                          std::pair{QString("sweep.json"), QJsonDocument(record).toJson()}}) {
            // The window may be reading it (core/FileWrite).
            if (!gf::core::replaceFile(to.filePath(name), bytes, &error))
                return false;
        }
        return true;
    };
    // The study's own value of each that varies, for a model trained on the
    // cases to say what study it is of (gridforge.surrogate).
    for (const gf::core::SweepParameter &p : sweep.parameters)
        for (const gf::core::Variable &v : gf::core::studyVariables(study))
            if (!p.item.isEmpty() && v.item == p.item && v.field == p.field)
                inputs.append(QJsonObject{{"name", p.name}, {"value", v.value}, {"unit", v.unit}, {"from card", v.fromCard}});
    // A dimension's own value is its script's, if that is a plain number; its
    // unit is the script's too, and a Gmsh script does not say it.
    for (const gf::core::SweepParameter &p : sweep.parameters)
        if (!p.constant.isEmpty())
            for (const auto &c : dimensions[planDir.absoluteFilePath(p.script)])
                if (c.name == p.constant)
                    inputs.append(QJsonObject{{"name", p.name}, {"unit", c.unit},
                                              {"value", c.number ? QJsonValue(c.value) : QJsonValue()}});
    QDir().mkpath(to.absolutePath());
    // Another plan's table, or this one's of the study as it was, stays beside
    // the new one: it was written over (review 2026-12-26).
    if (const gf::core::SweepTable was = gf::core::readSweepTable(to.absolutePath());
        !was.plan.isEmpty() && (was.plan != planJson.object() || was.fingerprint != gf::core::studyFingerprint(from.absolutePath(), asked))) {
        int n = 1;
        while (to.exists(QString("sweep-%1.json").arg(n)) || to.exists(QString("table-%1.csv").arg(n)))
            ++n;
        for (const auto &[name, kept] : {std::pair{QString("table.csv"), QString("table-%1.csv").arg(n)},
                                         std::pair{QString("sweep.json"), QString("sweep-%1.json").arg(n)}})
            if (to.exists(name) && !QFile::copy(to.filePath(name), to.filePath(kept)))
                return fail("cannot keep the table that is there as " + to.filePath(kept));
        std::printf("the table that was there, of another plan or of the study as it was, is kept as table-%d.csv\n", n);
        std::fflush(stdout);
    }
    if (!write())  // the folder is this sweep's from the start, and can be gone on with
        return fail(error);

    QEventLoop loop;
    size_t next = 0, over = 0;  // how many begun, and how many done
    std::vector<bool> begun(cases.size(), false), done(cases.size(), false);
    int running = 0;
    std::vector<QProcess *> runs;  // those running
    bool stopping = false;
    std::function<void()> start;
    auto ended = [&](size_t k) {
        ++over;
        done[k] = true;
        QStringList words;
        for (size_t p = 0; p < cases[k].size(); ++p)
            words << sweep.parameters[p].name + " " + shown(cases[k][p]);
        QStringList gave;
        for (const gf::core::FlowValue &v : made[k].values)
            gave << QString("%1 %2 %3").arg(v.quantity, shown(v.value), v.unit);
        const bool failed = made[k].state != "solved";
        write();
        const QString from = made[k].begunFrom < 0 ? QString() : QString("; begun from case %1").arg(made[k].begunFrom + 1);
        std::fprintf(failed ? stderr : stdout, "case %zu (%zu of %zu): %s: %s\n", k + 1, over, cases.size(),
                     qPrintable(words.join(", ")), qPrintable(failed ? "failed: " + made[k].why : gave.join(", ") + from));
        std::fflush(failed ? stderr : stdout);
    };
    start = [&]() {
        while (!stopping && running < jobs && next < cases.size()) {
            // The next whose case to begin from is done, however it ended.
            const auto ready = std::find_if(starts.order.begin(), starts.order.end(), [&](int k) {
                return !begun[size_t(k)] && (starts.from[size_t(k)] < 0 || done[size_t(starts.from[size_t(k)])]);
            });
            if (ready == starts.order.end())
                return;  // one that is running is waited for
            const size_t k = size_t(*ready);
            begun[k] = true;
            ++next;
            if (!prepare(k, &made[k].why)) {
                made[k].state = "failed";
                ended(k);
                continue;
            }
            auto *run = new QProcess;
            gf::core::endsWithThisProcess(*run);
            run->setProcessChannelMode(QProcess::MergedChannels);
            run->setStandardOutputFile(caseDir(k).filePath("run.log"));
            auto finished = [&, k, run](bool good) {
                run->deleteLater();
                --running;
                runs.erase(std::find(runs.begin(), runs.end(), run));
                if (!good && stopping) {
                    made[k].why = "stopped";  // its state still "not run": it is taken up again next time
                    if (running == 0)
                        loop.quit();
                    return;
                }
                if (good) {
                    read(k);
                } else {
                    // The run's own last words.
                    QFile log(caseDir(k).filePath("run.log"));
                    QString last;
                    if (log.open(QIODevice::ReadOnly | QIODevice::Text))
                        for (const QString &line : QString::fromUtf8(log.readAll()).split('\n', Qt::SkipEmptyParts))
                            last = line.trimmed();
                    read(k);  // its faces are counted all the same: other ones are often why
                    made[k].values.clear();
                    made[k].state = "failed";
                    made[k].why = last.isEmpty() ? QString("gf-study run said nothing") : last;
                }
                ended(k);
                start();
                if (running == 0 && (stopping || next == cases.size()))
                    loop.quit();
            };
            QObject::connect(run, &QProcess::finished, run, [finished](int code, QProcess::ExitStatus status) {
                finished(status == QProcess::NormalExit && code == 0);
            });
            QObject::connect(run, &QProcess::errorOccurred, run, [finished](QProcess::ProcessError e) {
                if (e == QProcess::FailedToStart)
                    finished(false);
            });
            ++running;
            runs.push_back(run);
            run->start(QCoreApplication::applicationFilePath(), {"run", caseDir(k).absolutePath()});
        }
    };
    // Ctrl+C or the window's Stop: no case started after, and each running
    // one asked to stop as gf-study run is, so its solver ends with it.
    gf::core::catchSignals({SIGINT, SIGTERM}, onInterrupt);
    QTimer watchInterrupt;
    QObject::connect(&watchInterrupt, &QTimer::timeout, [&] {
        if (!interrupted)
            return;
        interrupted = 0;
        stopping = true;
        for (QProcess *run : runs)
            gf::core::askToStop(*run);
        // A solver that does not stop is killed by its run after 10 s; a
        // run that has not ended by then is ended here.
        QTimer::singleShot(15000, &loop, [&] {
            for (QProcess *run : std::vector<QProcess *>(runs))
                run->kill();
        });
    });
    watchInterrupt.start(100);
    QTimer::singleShot(0, [&] {
        start();
        if (running == 0)
            loop.quit();
    });
    loop.exec();
    // A drawn geometry with other faces than the first solved case's has its
    // faces numbered otherwise: a group may be on another face than was
    // meant, and the case's numbers another problem's. (As many faces is no
    // proof that they are the same ones: docs/parameter-studies.md.)
    const auto first = std::find_if(made.begin(), made.end(), [](const Made &m) { return m.state == "solved"; });
    if (first != made.end())
        for (auto m = first + 1; m != made.end(); ++m)
            if (m->faces + m->solids > 0 && (m->faces != first->faces || m->solids != first->solids)) {
                m->state = "failed";
                m->why = QString("its geometry has %1 faces and %2 solids, case %3's %4 and %5, so its groups may not "
                                 "be on the same faces")
                             .arg(m->faces).arg(m->solids).arg(first - made.begin() + 1).arg(first->faces).arg(first->solids);
                m->values.clear();
                std::fprintf(stderr, "case %d: failed: %s\n", int(m - made.begin() + 1), qPrintable(m->why));
            }
    if (!write())
        return fail(error);
    const auto solved = std::count_if(made.begin(), made.end(), [](const Made &m) { return m.state == "solved"; });
    std::printf("%d of %zu cases solved; wrote %s\n", int(solved), cases.size(), qPrintable(to.filePath("table.csv")));
    if (stopping) {
        std::printf("stopped; run it again to go on\n");
        return 3;
    }
    return size_t(solved) == cases.size() ? 0 : 1;
}

// Each step's state (study spec 2.2): up to date and from which run, or
// out of date and what changed, or after which steps it runs; nothing run.
std::vector<gf::core::StepState> statesOf(const gf::core::Study &study)
{
    qputenv("PATH", gf::core::pathWith(QCoreApplication::applicationDirPath(), qEnvironmentVariable("PATH")).toLocal8Bit());
    gf::core::ToolkitSet toolkits = gf::core::findToolkits(
        gf::core::studyToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS, study.folder));
    gf::core::holdUntrusted(toolkits, study.folder);  // opening a study runs none of its programs
    gf::core::HashCache hashes(study.folder);
    const auto states = gf::core::studyState(
        study, [&](const gf::core::StudyStep &step, QString *why) { return gf::mesh::stepWho(step, toolkits, why); },
        &hashes);
    hashes.save(nullptr);
    return states;
}

int studyStatus(const QString &path)
{
    QString error;
    const gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    for (const gf::core::StepState &st : statesOf(study))
        std::printf("%s: %s\n", qPrintable(st.id), qPrintable(st.words()));
    return 0;
}

// The pictures kept with a study, drawn by GridForge itself, which has the
// graphics this program goes without (GridForge --pictures). A step out of
// date is said: its pictures show the study as it was.
int drawPictures(const QString &path, const QString &out)
{
    QString error;
    const gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    QSet<QString> shown;
    if (QFile kept(QDir(study.folder).filePath("pictures.json")); kept.open(QIODevice::ReadOnly))
        for (const QJsonValue &v : QJsonDocument::fromJson(kept.readAll()).object()["pictures"].toArray())
            shown.insert(v.toObject()["results"].toString().section('/', 1, 1));
    if (!shown.isEmpty())
        for (const gf::core::StepState &st : statesOf(study))
            if (shown.contains(st.id) && !st.upToDate)
                std::fprintf(stderr, "gf-study: %s is not up to date, and its pictures show its last run (%s)\n", qPrintable(st.id), qPrintable(st.words()));
    QProcess drawing;
    drawing.setProcessChannelMode(QProcess::ForwardedChannels);
    gf::core::endsWithThisProcess(drawing);
    QString program = QDir(QCoreApplication::applicationDirPath()).filePath("GridForge");
    QStringList arguments{"--pictures", study.folder, out.isEmpty() ? QDir(study.folder).filePath("pictures") : out};
#ifdef Q_OS_LINUX
    // With no display, as on a server: on one made for it, drawn by the processor.
    if (qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        if (const QString xvfb = QStandardPaths::findExecutable("xvfb-run"); !xvfb.isEmpty()) {
            arguments = QStringList{"-a", "-s", "-screen 0 1280x1024x24", program} + arguments;
            program = xvfb;
            qputenv("LIBGL_ALWAYS_SOFTWARE", "1");
        }
#endif
    drawing.start(program, arguments);
    if (!drawing.waitForStarted()) {
        std::fprintf(stderr, "gf-study: GridForge, which draws them, is not beside gf-study: %s\n", qPrintable(drawing.errorString()));
        return 1;
    }
    drawing.waitForFinished(-1);
    return drawing.exitStatus() == QProcess::NormalExit ? drawing.exitCode() : 1;
}

// The toolkits a study brings with it allowed to run, each said.
int fitFoamTo(const QString &path, const QString &poisson, const QString &terms, bool counted, const QString &study, const QString &name)
{
    auto refuse = [&](const QString &why) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(why));
        return 1;
    };
    bool number = true, whole = true;
    const double nu = poisson.toDouble(&number);
    const int count = terms.toInt(&whole);
    if (!number)
        return refuse(QString("--poisson is a number, not %1").arg(poisson));
    if (counted && (!whole || count < 1 || count > 3))
        return refuse(QString("--terms is 1, 2 or 3, not %1").arg(terms));
    if (study.isEmpty() != name.isEmpty())
        return refuse("--study (the study to add the foam to) and --name (what to call it) go together");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return refuse(QString("%1: %2").arg(path, file.errorString()));
    QString error;
    const std::vector<std::array<double, 2>> rows = gf::core::readPairs(QString::fromUtf8(file.readAll()), &error);
    const std::optional<gf::core::FoamFit> fit = rows.empty() ? std::nullopt : gf::core::fitFoam(rows, nu, count, &error);
    if (!fit)
        return refuse(QString("%1: %2").arg(path, error));
    if (!study.isEmpty() && !gf::core::addFoamMaterial(study, name, fit->terms, &error, path, &*fit))
        return refuse(error);
    for (const gf::core::FoamTerm &t : fit->terms)
        std::printf("mu %.7g, alpha %.7g, nu %.7g\n", t.mu, t.alpha, t.nu);
    std::printf("%s\n", qPrintable(gf::core::foamFitWords(*fit)));
    if (!study.isEmpty())
        std::printf("added to %s as %s, with the curve\n", qPrintable(study), qPrintable(name));
    return 0;
}

int trustStudy(const QString &path)
{
    QString error;
    // A parameter study's plan: the scripts that draw its part.
    if (QFileInfo(path).isFile() && QFileInfo(path).fileName() != "study.json") {
        const QStringList scripts = gf::core::planScripts(path, &error);
        for (const QString &script : scripts) {
            QFile text(script);
            if (!text.open(QIODevice::ReadOnly))
                error = "cannot read " + script;
            else if (gf::core::trustScript(text.readAll(), script, &error))
                std::printf("allowed to run, until it changes: %s\n", qPrintable(script));
            if (!error.isEmpty())
                break;
        }
        if (!error.isEmpty()) {
            std::fprintf(stderr, "gf-study: %s: %s\n", qPrintable(path), qPrintable(error));
            return 1;
        }
        if (scripts.isEmpty())
            std::printf("the plan has no script to allow\n");
        return 0;
    }
    const gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    gf::core::ToolkitSet toolkits = gf::core::findToolkits(
        gf::core::studyToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS, study.folder));
    gf::core::holdUntrusted(toolkits, study.folder);
    const std::vector<gf::core::Toolkit> held = gf::core::heldToolkits(toolkits);
    for (const gf::core::Toolkit &t : held) {
        if (!gf::core::trustToolkit(t, study.folder, &error)) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
            return 1;
        }
        std::printf("allowed to run, until it changes: %s (%s)\n", qPrintable(t.name), qPrintable(t.folder));
    }
    if (held.empty())
        std::printf("the study brings no toolkit that is not allowed already\n");
    return 0;
}

// The full check (study spec 5.4): every file the study's hashes keep,
// and every run's outputs, hashed again. 0 when nothing changed unseen,
// 1 when something did (each named), or on a fault.
int checkStudyFiles(const QString &path)
{
    QString error;
    const gf::core::Study study = gf::core::readStudy(path, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    const gf::core::StudyCheck check = gf::core::checkStudy(study, &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    std::printf("%d file%s hashed again\n", check.files, check.files == 1 ? "" : "s");
    for (const QString &f : check.changed)
        std::printf("changed under the same size and time: %s\n", qPrintable(f));
    for (const QString &f : check.outputs)
        std::printf("no longer what its run made: %s\n", qPrintable(f));
    if (check.changed.isEmpty() && check.outputs.isEmpty())
        std::printf("nothing changed unseen\n");
    return check.changed.isEmpty() && check.outputs.isEmpty() ? 0 : 1;
}

int convert(const QString &input, const QString &outDir, QString deck, bool pvd)
{
    const QFileInfo in(input);
    const gf::calculix::FrdFile frd = gf::calculix::readFrd(input);
    if (!frd.ok()) {
        std::fprintf(stderr, "gf-study: %s: %s\n", qPrintable(input), qPrintable(frd.error));
        return 1;
    }
    QString error;
    gf::core::ResultsSeries series = gf::calculix::toSeries(frd, in.fileName(), &error);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s: %s\n", qPrintable(input), qPrintable(error));
        return 1;
    }

    // The named sets live in the deck, not in the results.
    QString sets;
    const bool named = !deck.isEmpty();
    if (!named)
        deck = in.absoluteDir().filePath(in.completeBaseName() + ".inp");
    const QString deckName = QFileInfo(deck).fileName();
    if (pvd) {
        sets = ", no sets: a .vtu series has no blocks";
    } else if (!named && !QFileInfo::exists(deck)) {
        sets = QString(", no sets: no %1 beside it").arg(deckName);
    } else {
        const gf::calculix::InpSets read = gf::calculix::readInpSets(deck);
        if (!read.ok()) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(read.error));
            return 1;
        }
        gf::calculix::addSets(series, read, deckName);
        sets = QString(", %1 set%2 from %3")
                   .arg(read.sets.size())
                   .arg(read.sets.size() == 1 ? "" : "s", deckName);
    }

    const QString written = write(series, in, outDir, pvd, &error);
    if (written.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    const size_t n = series.points.size();
    std::printf("wrote %s (%zu time point%s, %zu nodes, %zu elements%s)\n", qPrintable(written), n,
                n == 1 ? "" : "s", frd.nodes.size(), frd.elements.size(), qPrintable(sets));
    for (const QString &line : series.provenance)
        std::printf("  %s\n", qPrintable(line));
    return 0;
}

} // namespace

#ifdef _WIN32
// The console shows what is printed as UTF-8, as the program writes it
// (its manifest makes UTF-8 its code page; resources/windows).
extern "C" __declspec(dllimport) int __stdcall SetConsoleOutputCP(unsigned int codePage);
#endif

int main(int argc, char *argv[])
{
    gf::core::endChildrenWithThisProcess();  // what it starts ends with it (Windows)
#ifdef _WIN32
    SetConsoleOutputCP(65001);  // CP_UTF8
#endif
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("gf-study"));
    QCoreApplication::setApplicationVersion(gf::core::applicationVersion());

    QCommandLineParser parser;
    parser.setApplicationDescription(gf::core::applicationName() + ", the " + gf::core::applicationSubtitle()
                                     + ", without a window.\n\n"
                                     "Commands:\n"
                                     "  convert job.frd   CalculiX results to one .vtkhdf for "
                                     "ParaView, the deck's named sets as blocks\n"
                                     "  convert mesh.msh  a Gmsh mesh likewise, its physical "
                                     "groups as the sets\n"
                                     "  mesh part.step    the part's solids meshed with "
                                     "tetrahedra, each solid and face as a set\n"
                                     "  deck setup.json part.step   a CalculiX job from a set-up: "
                                     "mesh.inp and the deck around it\n"
                                     "  solve setup.json part.step -o JOB   the set-up solved by "
                                     "its toolkit, results in JOB/results\n"
                                     "  converge setup.json part.step -o DIR   the set-up solved "
                                     "on three meshes, each finer by --ratio, and how far its "
                                     "results can be trusted against the mesh\n"
                                     "  converge STUDY -o DIR   the same for a study, copied and run three "
                                     "times: a flow's pressure drop and the forces on its walls, a part's "
                                     "displacement and stress\n"
                                     "  parameters STUDY   what of a study a parameter study may vary; "
                                     "--json for a program to read; of a .geo or .FCStd file, the "
                                     "dimensions it lets be set\n"
                                     "  set STUDY ITEM FIELD VALUE   one of those numbers set in study.json\n"
                                     "  fit-foam TEST.csv  a foam's terms from its compression test: rows of strain "
                                     "and stress; with --study and --name, added to that study with the curve\n"
                                     "  trust STUDY        a toolkit the study brings with it allowed to run "
                                     "(a program its maker chose), until it changes\n"
                                     "  size PART          the largest element suggested for a STEP or .brep, mm\n"
                                     "  geometry PART --size H -o DIR   the part as GridForge numbers it (a .brep) with the sizes its mesher would use, for another mesher\n"
                                     "  sweep PLAN.json -o DIR   a study solved many times, some of its values "
                                     "changed from case to case: every case kept, and a table of what each gave\n"
                                     "  train DIR -o MODEL   a model trained on a sweep's cases, all on one mesh, "
                                     "to be asked in place of a solve; needs Python with scikit-learn\n"
                                     "  predict MODEL -o DIR   what a trained model predicts in place of a "
                                     "solve, at --set NAME=VALUE; labelled a prediction\n"
                                     "  compare results.vtkhdf test.vtp --force-on GROUP --gauge \"x,y,z;x,y,z\"   "
                                     "a solve's curve beside a test's, as MatterSense analyzed it\n"
                                     "  compare results.vtkhdf field.vtu --seen-on GROUP --landmarks \"NAME=x,y,z;NAME=x,y,z\" --force-on GROUP   "
                                     "a solve's movements and strains beside those a camera measured on a face, as SurView exports them\n"
                                     "  run STUDY   a study's out-of-date steps run as they become ready, "
                                     "separate branches at once (--jobs), each in steps/<id>/runs/<n> with its "
                                     "run record and log\n"
                                     "  status STUDY   each step: up to date (from which run), or out of "
                                     "date and what changed\n"
                                     "  look STUDY   a quick look at a part's strength or vibration: the study solved by CalculiX on elements "
                                     "twice as large, in STUDY-look beside it; the study is not touched, and the results say "
                                     "what they are\n"
                                     "  picture STUDY   every picture kept with the study (Results, Save Picture, "
                                     "in the window) drawn again from its step's latest run, into the study's pictures/ "
                                     "or -o DIR\n"
                                     "  refine STUDY --target-error E   meshed again by the last solve's stress "
                                     "error, a mesh and a solve added each pass, until the peak settles\n"
                                     "  check STUDY   every file the study's runs know hashed again: "
                                     "what changed unseen\n"
                                     "  mesh-worker part.step --recipe JSON -o mesh.vtu   what the "
                                     "window runs to mesh, in a process of its own\n\n"
                                     "A part is a STEP file or a .brep (as FreeCAD's exportBrep "
                                     "writes it, in mm). A set-up is a study.json, or a file "
                                     "holding its \"setup\".");
    parser.addHelpOption();
    const QCommandLineOption versionOpt("version", "Print the version and build.");
    const QCommandLineOption outOpt({"o", "out"},
                                    "Write into DIR (default: beside the input).", "DIR");
    const QCommandLineOption deckOpt("deck",
                                     "Read the named sets from FILE (default: job.inp beside "
                                     "the results, if there is one).", "FILE");
    const QCommandLineOption pvdOpt("pvd",
                                    "Write a .vtu series and its .pvd instead (no sets).");
    parser.addOption(versionOpt);
    parser.addOption(outOpt);
    parser.addOption(deckOpt);
    const QCommandLineOption sizeOpt("size", "the largest element edge: for mesh, in the geometry's mm; "
                                             "for deck, solve and converge, in the set-up's lengths "
                                             "(0.005 in m-N-s is 5 mm).", "H");
    const QCommandLineOption orderOpt("order", "mesh: 1 (straight edges, the default) or 2 "
                                               "(a middle node on each edge, on the geometry).",
                                      "N");
    const QCommandLineOption inpOpt("inp", "mesh, convert mesh.msh: also write the mesh and its sets as "
                                           "<name>.inp, for a CalculiX deck to *INCLUDE.");
    parser.addOption(pvdOpt);
    parser.addOption(inpOpt);
    parser.addOption(sizeOpt);
    parser.addOption(orderOpt);
    const QCommandLineOption wallOpt("through-wall", "mesh: elements through a thin wall (default 2; 0: none "
                                                     "added). A wall (a face at least four times as wide as "
                                                     "the wall behind it is thick) is meshed at its thickness "
                                                     "over N + 1, where that is finer than --size.",
                                     "N");
    parser.addOption(wallOpt);
    const QCommandLineOption apartOpt("apart", "mesh, deck, solve, converge, geometry: touching solids kept "
                                               "apart, each meshed as it is, the face where two touch a face of "
                                               "each (for contact). deck, solve and converge keep them apart "
                                               "anyway when the set-up has contact.");
    parser.addOption(apartOpt);
    const QCommandLineOption mesherOpt("mesher", "mesh, deck, solve, converge: who meshes: gridforge (gf_mesh, "
                                                 "the default) or a mesh toolkit by its id (gmsh), its job "
                                                 "folder kept beside what is written.",
                                       "NAME");
    parser.addOption(mesherOpt);
    const QCommandLineOption dualOpt("dual", "mesh: also write the mesh's polyhedral dual (a cell for each node of "
                                             "linear tetrahedra) as an OpenFOAM case's mesh, <name>-dual/, in metres.");
    parser.addOption(dualOpt);
    const QCommandLineOption caseOpt("case", "mesh: also write the mesh's own linear cells (tetrahedra, prisms, "
                                             "hexahedra) as an OpenFOAM case's mesh, <name>-case/, in metres.");
    parser.addOption(caseOpt);
    const QCommandLineOption hexCoreOpt("hex-core", "mesh: a core of cubes of this size, a cube clear of the "
                                                    "surface, in a shell of tetrahedra: for a finite-volume solver "
                                                    "(with --case), not CalculiX. Each solid its own core; order 1.",
                                        "H");
    parser.addOption(hexCoreOpt);
    const QCommandLineOption aroundOpt("around", "mesh: the fluid around the part instead of the part: the space "
                                                 "inside this box (its corners, x0,y0,z0,x1,y1,z1) with the part "
                                                 "taken out. The part's faces keep their numbers; the box's sides "
                                                 "follow, x0, x1, y0, y1, z0, z1.",
                                       "BOX");
    parser.addOption(aroundOpt);
    const QCommandLineOption insideOpt("inside", "mesh: the fluid inside the part instead of the part: the space "
                                                 "reached from this face, one the fluid touches; with --openings.",
                                       "FACE");
    parser.addOption(insideOpt);
    const QCommandLineOption openingsOpt("openings", "mesh: the flat faces around the openings (their numbers, as "
                                                     "3,10), each closed by a flat cap. The fluid's faces are the "
                                                     "wetted ones, then the caps.",
                                         "FACES");
    parser.addOption(openingsOpt);
    const QCommandLineOption layersOpt("layers", "mesh: wall layers on these faces (their numbers, as 3,4,5): linear "
                                                 "tetrahedra only; with --first-layer.", "FACES");
    parser.addOption(layersOpt);
    const QCommandLineOption layerCountOpt("layer-count", "mesh: how many wall layers (3).", "N");
    parser.addOption(layerCountOpt);
    const QCommandLineOption firstLayerOpt("first-layer", "mesh: the wall layer on the wall, its thickness.", "T");
    parser.addOption(firstLayerOpt);
    const QCommandLineOption growthOpt("growth", "mesh: each wall layer's thickness over the one before (1.2).", "R");
    parser.addOption(growthOpt);
    const QCommandLineOption elementsOpt("elements", "mesh, deck, solve, converge: tetrahedra (the default) or "
                                                     "hexahedra (Gmsh's, of blocks: --mesher gmsh).",
                                         "KIND");
    parser.addOption(elementsOpt);
    const QCommandLineOption studyOpt("study", "mesh-worker: the study, whose own toolkits may mesh. fit-foam: the study "
                                               "the foam is added to, with --name.", "DIR");
    parser.addOption(studyOpt);
    const QCommandLineOption poissonOpt("poisson", "fit-foam: how much the foam widens as it is pressed (0).", "NU", "0");
    parser.addOption(poissonOpt);
    const QCommandLineOption termsOpt("terms", "fit-foam: how many terms, 1 to 3 (as few as do).", "N", "0");
    parser.addOption(termsOpt);
    const QCommandLineOption nameOpt("name", "fit-foam: the material's name in --study.", "NAME");
    parser.addOption(nameOpt);
    const QCommandLineOption recipeOpt("recipe", "mesh-worker: the mesh step's parameters, as study.json "
                                                 "keeps them (JSON).", "JSON");
    parser.addOption(recipeOpt);
    const QCommandLineOption ratioOpt("ratio", "converge: how much finer each mesh is than the last (default "
                                               "1.5; at least 1.3).", "R");
    parser.addOption(ratioOpt);
    const QCommandLineOption refineOpt("refine", "deck, solve, converge: a group of faces meshed finer, its "
                                                 "largest element there, in the set-up's lengths (repeatable: --refine Fillet=0.5).",
                                       "GROUP=SIZE");
    parser.addOption(refineOpt);
    const QCommandLineOption sizeFromOpt("size-from", "mesh, deck, solve: the mesh sized by an earlier solve's stress "
                                                      "error: its results (results.vtkhdf, its steps' output with "
                                                      "\"stress error\"); with --target-error. For mesh, the results' "
                                                      "lengths in millimetres; for deck and solve, the set-up's.",
                                         "RESULTS");
    parser.addOption(sizeFromOpt);
    const QCommandLineOption targetErrorOpt("target-error", "mesh, deck, solve: with --size-from, the stress error "
                                                            "in percent each node is to be brought under; refine: "
                                                            "the target of every pass.",
                                            "PERCENT");
    parser.addOption(targetErrorOpt);
    const QCommandLineOption verboseOpt("verbose", "solve, converge: also the solver's residual at each "
                                                   "iteration.");
    parser.addOption(verboseOpt);
    const QCommandLineOption forceOnOpt("force-on", "compare: the group of faces the test's force acts on.",
                                        "GROUP");
    const QCommandLineOption gaugeOpt("gauge", "compare: the extensometer's two points in the part as made, "
                                               "\"x,y,z;x,y,z\".",
                                      "POINTS");
    parser.addOption(forceOnOpt);
    const QCommandLineOption timesOpt("times", "compare: the model is 1/N of the test piece by symmetry (a "
                                               "quarter: 4); its force is taken N times.",
                                      "N");
    parser.addOption(timesOpt);
    const QCommandLineOption seenOnOpt("seen-on", "compare, a camera's field: the group of faces the camera saw.", "GROUP");
    parser.addOption(seenOnOpt);
    const QCommandLineOption landmarksOpt("landmarks", "compare, a camera's field: two or more of the marks named on the "
                                                       "photograph, each with its point on the part, \"NAME=x,y,z;NAME=x,y,z\".",
                                          "MARKS");
    parser.addOption(landmarksOpt);
    const QCommandLineOption mirrorOpt("mirror", "compare, a camera's field: the flat faces a part modeled by symmetry is "
                                                 "mirrored in, \"GROUP;GROUP\".",
                                       "GROUPS");
    parser.addOption(mirrorOpt);
    const QCommandLineOption timeOpt("time", "compare, a camera's field: the solve's time the photograph was taken at, "
                                             "where its force is not known.",
                                     "T");
    parser.addOption(timeOpt);
    parser.addOption(gaugeOpt);
    const QCommandLineOption jsonOpt("json", "parameters: as JSON.");
    parser.addOption(jsonOpt);
    const QCommandLineOption jobsOpt("jobs", "run: how many steps may run at once, on separate branches; sweep: how many cases "
                                             "(default 2).",
                                     "N");
    parser.addOption(jobsOpt);
    const QCommandLineOption fromOpt("from", "refine: the solve to start from (default: the study's last).", "STEP");
    parser.addOption(fromOpt);
    const QCommandLineOption passesOpt("passes", "refine: how many passes at most, each a mesh and a solve added "
                                                 "(default 3).", "N");
    parser.addOption(passesOpt);
    const QCommandLineOption settleOpt("settle", "refine: the change in the peak von Mises stress, in percent, under "
                                                 "which it has settled (default 1).", "PERCENT");
    parser.addOption(settleOpt);
    const QCommandLineOption againOpt("again", "run: these steps run again though up to date (a comma list, "
                                               "or the option given again); a repeatable one must make its last "
                                               "run's bytes.",
                                      "STEPS");
    parser.addOption(againOpt);
    const QCommandLineOption setOpt("set", "predict: an input of the model and its value; given again for each. One "
                                           "not given takes the model's usual value.",
                                    "NAME=VALUE");
    parser.addOption(setOpt);
    parser.addPositionalArgument("command", "What to do: one of the commands above.");
    parser.addPositionalArgument("file", "The input file.");
    parser.process(app);

    if (parser.isSet(versionOpt)) {
        std::printf("%s %s (build %s)\n", qPrintable(gf::core::applicationName()),
                    qPrintable(gf::core::applicationVersion()),
                    qPrintable(gf::core::applicationBuild()));
        return 0;
    }
    for (const QString &r : parser.values(refineOpt)) {
        const qsizetype eq = r.lastIndexOf('=');
        bool ok = false;
        const double size = eq > 0 ? r.mid(eq + 1).toDouble(&ok) : 0;
        if (!ok) {
            std::fprintf(stderr, "gf-study: --refine is GROUP=SIZE, not %s\n", qPrintable(r));
            return 1;
        }
        refineOption[r.left(eq)] = size;
    }
    verbose = parser.isSet(verboseOpt);
    mesherOption = parser.value(mesherOpt);
    dualOption = parser.isSet(dualOpt);
    caseOption = parser.isSet(caseOpt);
    hexCoreOption = parser.value(hexCoreOpt);
    aroundOption = parser.value(aroundOpt);
    insideOption = parser.value(insideOpt);
    openingsOption = parser.value(openingsOpt);
    layersOption = parser.value(layersOpt);
    layerCountOption = parser.value(layerCountOpt);
    firstLayerOption = parser.value(firstLayerOpt);
    growthOption = parser.value(growthOpt);
    elementsOption = parser.isSet(elementsOpt) ? parser.value(elementsOpt) : QString("tetrahedra");
    apartOption = parser.isSet(apartOpt);
    sizeFromOption = parser.value(sizeFromOpt);
    targetErrorOption = parser.value(targetErrorOpt);
    const QStringList args = parser.positionalArguments();

    // Each command's options; any other is refused by name, never dropped
    // (review 2026-11-28: --refine on mesh, --apart on deck went unseen).
    bool known = false;  // the command, whatever its arguments
    if (!args.isEmpty()) {
        const QStringList out{"o", "out"}, recipe{"size", "order", "through-wall", "mesher", "elements", "refine",
                                                  "apart"};
        const std::vector<std::pair<QString, QStringList>> takes = {
            {"convert", out + QStringList{"deck", "pvd", "inp"}},
            {"mesh", out + QStringList{"size", "order", "through-wall", "pvd", "inp", "apart", "mesher", "dual", "case",
                                       "hex-core", "layers", "layer-count", "first-layer", "growth", "elements",
                                       "size-from", "target-error", "around", "inside", "openings"}},
            {"deck", out + recipe + QStringList{"size-from", "target-error"}},
            {"solve", out + recipe + QStringList{"verbose", "size-from", "target-error"}},
            {"converge", out + recipe + QStringList{"verbose", "ratio"}},
            {"compare", out + QStringList{"force-on", "gauge", "times", "seen-on", "landmarks", "mirror", "time"}},
            {"geometry", out + QStringList{"size", "order", "through-wall", "apart"}},
            {"mesh-worker", out + QStringList{"recipe", "study"}},
            {"run", QStringList{"verbose", "jobs", "again"}},
            {"check", QStringList{}},
            {"parameters", QStringList{"json"}},
            {"set", QStringList{}},
            {"size", QStringList{}},
            {"trust", QStringList{}},
            {"fit-foam", QStringList{"poisson", "terms", "study", "name"}},
            {"sweep", out + QStringList{"jobs"}},
            {"predict", out + QStringList{"set"}},
            {"train", out},
            {"status", QStringList{}},
            {"picture", out},
            {"look", QStringList{"verbose"}},
            {"refine", QStringList{"verbose", "target-error", "from", "passes", "settle"}},
        };
        const auto command = std::find_if(takes.begin(), takes.end(), [&](const auto &c) { return c.first == args[0]; });
        known = command != takes.end();
        if (command != takes.end())
            for (const QString &option : parser.optionNames())
                if (!command->second.contains(option)) {
                    QStringList where;
                    for (const auto &[name, options] : takes)
                        if (options.contains(option))
                            where << name;
                    std::fprintf(stderr, "gf-study: --%s is not an option of %s; it is for %s\n", qPrintable(option),
                                 qPrintable(args[0]), qPrintable(where.join(", ")));
                    return 1;
                }
        // The layers' shape without the layers.
        if (args[0] == "mesh" && !parser.isSet(layersOpt))
            for (const QCommandLineOption *o : {&layerCountOpt, &firstLayerOpt, &growthOpt})
                if (parser.isSet(*o)) {
                    std::fprintf(stderr, "gf-study: --%s is for wall layers; name their walls with --layers\n",
                                 qPrintable(o->names().front()));
                    return 1;
                }
    }
    if (args.size() == 2 && args[0] == "convert" && args[1].endsWith(".msh", Qt::CaseInsensitive)) {
        if (parser.isSet(deckOpt)) {
            std::fprintf(stderr, "gf-study: --deck is for CalculiX results; a .msh holds "
                                 "its own sets\n");
            return 1;
        }
        return convertMesh(args[1], parser.value(outOpt), parser.isSet(pvdOpt), parser.isSet(inpOpt));
    }
    if (args.size() == 3 && args[0] == "solve")
        return solve(args[1], args[2], parser.value(sizeOpt), parser.value(orderOpt), parser.value(wallOpt),
                     parser.value(outOpt));
    if (args.size() == 3 && args[0] == "deck")
        return deck(args[1], args[2], parser.value(sizeOpt), parser.value(orderOpt), parser.value(wallOpt),
                    parser.value(outOpt));
    if (args.size() == 3 && args[0] == "compare" && args[2].endsWith(".vtu", Qt::CaseInsensitive))
        return compareSeen(args[1], args[2], parser.value(seenOnOpt), parser.value(landmarksOpt), parser.value(forceOnOpt), parser.value(timesOpt),
                           parser.value(mirrorOpt), parser.value(timeOpt), parser.value(outOpt));
    if (args.size() == 3 && args[0] == "compare")
        return compare(args[1], args[2], parser.value(forceOnOpt), parser.value(gaugeOpt), parser.value(timesOpt),
                       parser.value(outOpt));
    if (args.size() == 2 && args[0] == "converge") {
        // A study's sizes are its own; only how much finer is asked.
        for (const char *o : {"size", "order", "through-wall", "mesher", "refine", "elements", "apart"})
            if (parser.isSet(o)) {
                std::fprintf(stderr, "gf-study: --%s is not an option of converge STUDY; the study's mesh step says it\n", o);
                return 1;
            }
        return convergeStudy(args[1], parser.value(outOpt), parser.value(ratioOpt));
    }
    if (args.size() == 2 && args[0] == "fit-foam")
        return fitFoamTo(args[1], parser.value(poissonOpt), parser.value(termsOpt), parser.isSet(termsOpt), parser.value(studyOpt), parser.value(nameOpt));
    if (args.size() == 2 && args[0] == "trust")
        return trustStudy(args[1]);
    if (args.size() == 2 && args[0] == "size") {
        // For the window, which reads no geometry itself: a damaged file can
        // end or hang the program that reads it.
        QString error;
        const double size = gf::mesh::suggestedSize(args[1], &error);
        if (!(size > 0 && std::isfinite(size))) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(error.isEmpty() ? args[1] + " has no size" : error));
            return 1;
        }
        std::printf("%s\n", qPrintable(QString::number(size, 'g', 17)));
        return 0;
    }
    if (args.size() == 2 && args[0] == "parameters")
        return studyParameters(args[1], parser.isSet(jsonOpt));
    if (args.size() == 5 && args[0] == "set")
        return setNumber(args[1], args[2], args[3], args[4]);
    if (args.size() == 2 && args[0] == "predict")
        return predictWith(args[1], parser.values(setOpt), parser.value(outOpt));
    if (args.size() == 2 && args[0] == "train")
        return trainModel(args[1], parser.value(outOpt));
    if (args.size() == 2 && args[0] == "sweep")
        return sweepStudy(args[1], parser.value(outOpt), parser.value(jobsOpt));
    if (args.size() == 3 && args[0] == "converge")
        return converge(args[1], args[2], parser.value(sizeOpt), parser.value(orderOpt), parser.value(wallOpt),
                        parser.value(outOpt), parser.value(ratioOpt));
    if (args.size() == 2 && args[0] == "geometry") {
        const QString out = parser.value(outOpt);
        if (out.isEmpty()) {
            std::fprintf(stderr, "gf-study: geometry needs -o DIR\n");
            return 1;
        }
        // The faces' sizes (thin walls) are the recipe's: --size (1 if not
        // given), --order, --through-wall, as for mesh.
        bool sizeOk = true, orderOk = true;
        gf::mesh::Recipe recipe{parser.isSet(sizeOpt) ? parser.value(sizeOpt).toDouble(&sizeOk) : 1.0,
                                parser.isSet(orderOpt) ? parser.value(orderOpt).toInt(&orderOk) : 1};
        if (!sizeOk || !orderOk) {
            std::fprintf(stderr, "gf-study: --size is a number, --order 1 or 2\n");
            return 1;
        }
        if (!throughWallOnto(recipe, parser.value(wallOpt)))
            return 1;
        recipe.apart = apartOption;
        QString error;
        if (!QDir().mkpath(out) || !gf::mesh::writeMesherGeometry(args[1], recipe, out, &error)) {
            std::fprintf(stderr, "gf-study: %s\n", qPrintable(error.isEmpty() ? "cannot make " + out : error));
            return 1;
        }
        QFile written(QDir(out).filePath("geometry.json"));
        int sized = 0;
        if (written.open(QIODevice::ReadOnly))
            for (const QJsonValue &f : QJsonDocument::fromJson(written.readAll()).object().value("faces").toArray())
                sized += f.toObject().value("size").toDouble() > 0 ? 1 : 0;
        std::printf("wrote %s/part.brep and %s/geometry.json (largest element %s, %d faces given a size of their own)\n",
                    qPrintable(out), qPrintable(out), qPrintable(QString::number(recipe.maxSize, 'g', 6)), sized);
        return 0;
    }
    if (args.size() == 2 && args[0] == "run")
        return runStudy(args[1], parser.value(jobsOpt), parser.values(againOpt));
    if (args.size() == 2 && args[0] == "status")
        return studyStatus(args[1]);
    if (args.size() == 2 && args[0] == "look")
        return lookAtStudy(args[1]);
    if (args.size() == 2 && args[0] == "picture")
        return drawPictures(args[1], parser.value(outOpt));
    if (args.size() == 2 && args[0] == "refine")
        return refineStudy(args[1], parser.value(fromOpt), parser.value(targetErrorOpt), parser.value(passesOpt),
                           parser.value(settleOpt));
    if (args.size() == 2 && args[0] == "check")
        return checkStudyFiles(args[1]);
    if (args.size() == 2 && args[0] == "mesh-worker")
        return meshWorker(args[1], parser.value(recipeOpt), parser.value(outOpt), parser.value(studyOpt));
    if (args.size() == 2 && args[0] == "mesh")
        return mesh(args[1], parser.value(sizeOpt), parser.value(orderOpt), parser.value(wallOpt), parser.value(outOpt),
                    parser.isSet(pvdOpt), parser.isSet(inpOpt), parser.isSet(apartOpt));
    if (args.size() == 2 && args[0] == "convert")
        return convert(args[1], parser.value(outOpt), parser.value(deckOpt),
                       parser.isSet(pvdOpt));
    if (known)
        std::fprintf(stderr, "gf-study: %s takes other arguments than were given; it is one of these:\n\n",
                     qPrintable(args[0]));
    else if (!args.isEmpty())
        std::fprintf(stderr, "gf-study: not a command: %s\n\n", qPrintable(args.join(' ')));
    parser.showHelp(1);
}
