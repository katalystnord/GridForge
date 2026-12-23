// gf-openfoam: the OpenFOAM® toolkit's adapter (docs/specs/toolkits-v1.md),
// for a structural.static solve by OpenFOAM's solid solver and a
// fluid.incompressible.steady solve by its incompressible one (laminar).
//
//   gf-openfoam JOB
//
// Reads the job folder (job.json, mesh/mesh.vtu), makes the mesh's
// polyhedral dual (mesh/Dual: a cell for each node of its linear
// tetrahedra) and writes it as a case in JOB/work/case, with the set-up as
// openfoam/SolidCase or openfoam/FlowCase writes it; runs foamRun there as
// its own process, saying the residuals as they fall, OpenFOAM's errors in
// its own words; then gives the solution back as node values on the job's
// own mesh (openfoam/DualResults), with its sets: JOB/results/results.vtkhdf
// and results.json; a flow's also with its pressure drop and flow rates,
// and whether it converged. OpenFOAM's own files stay in work/case (tenet
// 10).
//
// OpenFOAM is found as its users set it up: foamRun on PATH in an
// environment already read (WM_PROJECT_DIR set); else the foamRun that
// GF_FOAMRUN names, or the one on PATH, its install's etc/bashrc read
// first; else the newest /opt/openfoam*/etc/bashrc. The environment is
// read with ParaView_TYPE=none: with ParaView "system" the script runs
// pvdataserver --version, which on Ubuntu 26.04 never returns (seen
// 2026-12-11).
//
// Exit codes: 0 solved (a flow that ran out of iterations too, said to be
// not converged); 1 OpenFOAM failed, or the solid did not converge; 2 the job
// could not be started; 3 cancelled (SIGTERM: foamRun is stopped, its
// files kept, no results written).
//
// OpenFOAM is GPL-3.0-or-later and is run, never linked. This offering is
// not approved or endorsed by OpenCFD Limited, producer and distributor of
// the OpenFOAM software via www.openfoam.com, and owner of the OPENFOAM®
// and OpenCFD® trade marks.

#include "core/ProcessTree.h"
#include "core/ApplicationInfo.h"
#include "core/Job.h"
#include "core/Setup.h"
#include "core/Toolkit.h"
#include "mesh/Dual.h"
#include "openfoam/DualResults.h"
#include "openfoam/FieldFile.h"
#include "openfoam/FlowCase.h"
#include "openfoam/PolyMeshWriter.h"
#include "openfoam/SolidCase.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <set>

#include <cmath>
#include "core/Signals.h"

#include <csignal>
#include <cstdio>
#include <optional>
#include <vtkCellData.h>
#include <vtkUnstructuredGrid.h>

namespace {

volatile std::sig_atomic_t cancelled = 0;
extern "C" void onTerm(int) { cancelled = 1; }

// The displacement's initial residual the solve must get under.
constexpr double kTolerance = 1e-6;

void say(const QJsonObject &message)
{
    std::fputs(QJsonDocument(message).toJson(QJsonDocument::Compact).constData(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

int refuse(const QString &why, int code)
{
    say({{"type", "log"}, {"level", code == 3 ? "info" : "error"}, {"text", why}});
    return code;
}

bool writeText(const QString &path, const QString &text)
{
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(text.toUtf8()) >= 0 && f.commit();
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// How foamRun is started: the program and the arguments before the case.
struct Runner {
    QString program;
    QStringList arguments;
    QString where;  // in words, for the log
};

std::optional<Runner> findOpenFoam(QString *looked)
{
    const QString onPath = QStandardPaths::findExecutable("foamRun");
    if (!onPath.isEmpty() && qEnvironmentVariableIsSet("WM_PROJECT_DIR"))
        return Runner{onPath, {"-case"}, onPath + " (its environment already read)"};
    auto through = [](const QString &bashrc) {
        // bash reads the environment, then becomes foamRun ("exec"), so a
        // SIGTERM reaches foamRun itself.
        return Runner{"bash",
                      {"-c", "source \"$0\" ParaView_TYPE=none >/dev/null 2>&1 && exec foamRun -case \"$1\"", bashrc},
                      bashrc};
    };
    const std::optional<QString> named = gf::core::namedProgram("foamRun");
    const QString foamRun = named ? *named : onPath;
    if (!foamRun.isEmpty()) {
        // <install>/platforms/<platform>/bin/foamRun: <install>/etc/bashrc.
        const QString bashrc = QDir::cleanPath(QFileInfo(foamRun).absolutePath() + "/../../../etc/bashrc");
        if (QFileInfo(bashrc).isFile())
            return through(bashrc);
        *looked = QString("%1, but no %2 beside it").arg(foamRun, bashrc);
        return std::nullopt;
    }
    QStringList installs = QDir("/opt").entryList({"openfoam*"}, QDir::Dirs, QDir::Name);
    std::sort(installs.begin(), installs.end(), [](const QString &a, const QString &b) {
        const int x = a.mid(8).toInt(), y = b.mid(8).toInt();
        return x != y ? x < y : a < b;
    });
    for (qsizetype k = installs.size() - 1; k >= 0; --k) {
        const QString bashrc = "/opt/" + installs[k] + "/etc/bashrc";
        if (QFileInfo(bashrc).isFile())
            return through(bashrc);
    }
    *looked = named ? QString("GF_FOAMRUN (%1) not found").arg(qEnvironmentVariable("GF_FOAMRUN"))
                    : QString("foamRun not on PATH, and no /opt/openfoam*/etc/bashrc");
    return std::nullopt;
}

} // namespace

// The solver and its version, from foamRun's log.
QString solverOf(const QString &log, const QString &module)
{
    const QRegularExpressionMatch version = QRegularExpression("Version:\\s+(\\S+)").match(log);
    const QRegularExpressionMatch build = QRegularExpression("Build\\s*:\\s*(\\S+)").match(log);
    return QString("OpenFOAM %1 (build %2), %3")
        .arg(version.hasMatch() ? version.captured(1) : QString("(version not said)"),
             build.hasMatch() ? build.captured(1) : QString("not said"), module);
}

// A flow solved: its fields at the job's nodes, its pressure drop and flow
// rates from OpenFOAM's own averages, whether it converged; the results
// written as a structural solve's are, results.json with a "flow" part.
int flowResults(const QDir &job, const gf::core::SolveJob &solve, const gf::core::Setup &setup,
                const gf::core::PolyMesh &dual, const gf::openfoam::FlowCase &fluid,
                const gf::openfoam::FlowProgress &progress, const QString &log, double toMetres, double toPascals)
{
    const QDir work(job.filePath("work"));
    const QDir caseDir(work.filePath("case"));
    // The last iteration written: where it converged, or the last allowed.
    QString last;
    double lastTime = 0;
    for (const QString &d : caseDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        const double t = d.toDouble(&number);
        if (number && t > lastTime)
            lastTime = t, last = d;
    }
    if (last.isEmpty())
        return refuse("foamRun wrote no solution (work/foamRun.log)", 1);
    const int iterations = progress.converged ? progress.convergedAt : int(lastTime);
    const QString solver = solverOf(log, "incompressibleFluid");
    say({{"type", "log"},
         {"level", progress.converged ? "info" : "warning"},
         {"text", progress.converged
                      ? QString("foamRun converged in %1 iterations; reading its fields").arg(iterations)
                      : QString("foamRun did not converge in its %1 iterations: the residuals %2 (velocity) and %3 "
                                "(pressure), where %4 and %5 were asked; its last iteration is kept and read")
                            .arg(iterations)
                            .arg(progress.velocity, 0, 'g', 3)
                            .arg(progress.pressure, 0, 'g', 3)
                            .arg(fluid.velocityResidual)
                            .arg(fluid.pressureResidual)}});
    const gf::openfoam::FieldFile u = gf::openfoam::readField(caseDir.filePath(last + "/U"));
    if (!u.ok())
        return refuse(u.error, 1);
    const gf::openfoam::FieldFile p = gf::openfoam::readField(caseDir.filePath(last + "/p"));
    if (!p.ok())
        return refuse(p.error, 1);
    QString error;
    const std::set<QString> walls(fluid.walls.begin(), fluid.walls.end());
    // The solver's pressure over density, m^2/s^2, times the density is
    // pascals; over the pascals per study pressure unit, the study's.
    const double toPressure = fluid.density / toPascals;
    gf::core::ResultsSeries results =
        gf::openfoam::dualFlowResults(solve.mesh, dual, u, p, 1 / toMetres, toPressure, walls, &error);
    if (!error.isEmpty())
        return refuse("the results: " + error, 1);

    // OpenFOAM's own averages over the inlets and outlets, each iteration.
    auto values = [&](const char *name) {
        return gf::openfoam::surfaceValues(
            readAll(caseDir.filePath(QString("postProcessing/%1/0/surfaceFieldValue.dat").arg(name))));
    };
    const auto inP = values("inletPressure"), outP = values("outletPressure"), inQ = values("inletFlowRate"),
               outQ = values("outletFlowRate");
    if (inP.empty() || outP.empty() || inQ.empty() || outQ.empty())
        return refuse("foamRun wrote no averages over the inlets and outlets (work/case/postProcessing)", 1);
    const double toVolume = 1 / (toMetres * toMetres * toMetres);  // m^3 to the study's
    auto drop = [&](size_t k) { return (inP[k].second - outP[k].second) * toPressure; };
    const size_t n = std::min(inP.size(), outP.size());
    const double pressureDrop = drop(n - 1);
    // How much the drop still moved over the last tenth of the iterations.
    const size_t tenth = n - 1 - std::min(n - 1, std::max<size_t>(1, n / 10));
    const double settled = pressureDrop != 0 ? std::abs(pressureDrop - drop(tenth)) / std::abs(pressureDrop) : 0;
    const double inflow = -inQ.back().second * toVolume, outflow = outQ.back().second * toVolume;
    const bool millimetres = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const QString pressureUnit = millimetres ? "MPa" : "Pa", flowUnit = millimetres ? "mm^3/s" : "m^3/s";
    say({{"type", "log"},
         {"level", "info"},
         {"text", QString("the pressure drop from the inlets to the outlets %1 %2 (it moved %3% over the last "
                          "tenth of the iterations); %4 %5 in, %6 %5 out")
                      .arg(pressureDrop, 0, 'g', 6)
                      .arg(pressureUnit)
                      .arg(settled * 100, 0, 'g', 2)
                      .arg(inflow, 0, 'g', 6)
                      .arg(flowUnit)
                      .arg(outflow, 0, 'g', 6)}});

    // The force on each named group of walls, in newtons in both of the
    // study's unit systems.
    QJsonArray forces;
    for (const gf::openfoam::FlowCase::WallForce &w : fluid.forces) {
        const auto v = gf::openfoam::forceValues(
            readAll(caseDir.filePath(QString("postProcessing/%1/0/forces.dat").arg(w.function))));
        if (v.empty())
            return refuse(QString("foamRun wrote no force on %1 (work/case/postProcessing/%2)").arg(w.group, w.function), 1);
        auto whole = [&](size_t k) {
            std::array<double, 3> f{};
            for (int d = 0; d < 3; ++d)
                f[d] = v[k].pressure[d] + v[k].friction[d];
            return f;
        };
        auto size = [](double x, double y, double z) { return std::sqrt(x * x + y * y + z * z); };
        const std::array<double, 3> f = whole(v.size() - 1),
                                    before = whole(v.size() - 1 - std::min(v.size() - 1, std::max<size_t>(1, v.size() / 10)));
        const double all = size(f[0], f[1], f[2]);
        const double moved = all > 0 ? size(f[0] - before[0], f[1] - before[1], f[2] - before[2]) / all : 0;
        const std::array<double, 3> &p3 = v.back().pressure, &v3 = v.back().friction;
        forces.append(QJsonObject{{"on", w.group},
                                  {"force", QJsonArray{f[0], f[1], f[2]}},
                                  {"pressure", QJsonArray{p3[0], p3[1], p3[2]}},
                                  {"friction", QJsonArray{v3[0], v3[1], v3[2]}},
                                  {"moved over the last tenth", moved}});
        auto xyz = [](const std::array<double, 3> &a) {
            return QString("(%1, %2, %3)").arg(a[0], 0, 'g', 4).arg(a[1], 0, 'g', 4).arg(a[2], 0, 'g', 4);
        };
        say({{"type", "log"},
             {"level", "info"},
             {"text", QString("the force on %1: %2 N in x, y, z; the pressure's part %3, the friction's %4 (it moved "
                              "%5% over the last tenth of the iterations)")
                          .arg(w.group, xyz(f), xyz(p3), xyz(v3))
                          .arg(moved * 100, 0, 'g', 2)}});
    }

    // How the mesh fits the turbulence model's wall law (y+).
    const std::vector<gf::openfoam::WallDistance> atWalls =
        fluid.turbulence.isEmpty()
            ? std::vector<gf::openfoam::WallDistance>{}
            : gf::openfoam::wallDistances(readAll(caseDir.filePath("postProcessing/yPlus/0/yPlus.dat")));
    if (!fluid.turbulence.isEmpty() && !fluid.walls.isEmpty() && atWalls.empty())
        return refuse("foamRun wrote no y+ at the walls (work/case/postProcessing/yPlus)", 1);
    const gf::openfoam::WallWords fits = gf::openfoam::wallWords(atWalls);
    if (!fits.text.isEmpty())
        say({{"type", "log"}, {"level", fits.warning ? "warning" : "info"}, {"text", fits.text}});

    QStringList notes{
        "solved by finite volumes on the mesh's polyhedral dual: a node's value is its cell's, carried from the cell's "
        "centre to the node by the cell's least-squares gradient (derived); on the walls the velocity is 0, as their "
        "condition says",
        QString("steady, incompressible and %1; the pressure is the solver's pressure over the density times "
                "the fluid's density, %2 kg/m^3")
            .arg(fluid.turbulence.isEmpty() ? QString("laminar")
                                            : QString("turbulent by %1 (the mean flow, its swirls modelled, not solved)")
                                                  .arg(fluid.turbulence))
            .arg(fluid.density),
        progress.converged
            ? QString("converged in %1 iterations: every residual under SIMPLE's control (velocity %2, pressure %3)")
                  .arg(iterations)
                  .arg(fluid.velocityResidual)
                  .arg(fluid.pressureResidual)
            : QString("NOT converged: the %1 iterations ran out with the residuals at %2 (velocity) and %3 "
                      "(pressure); the last iteration is shown")
                  .arg(iterations)
                  .arg(progress.velocity, 0, 'g', 3)
                  .arg(progress.pressure, 0, 'g', 3)};
    if (!fits.text.isEmpty())
        notes << fits.text;
    results.provenance << "solver: " + solver;
    for (const QString &note : notes)
        results.provenance << "note: " + note;
    results.provenance << QString("toolkit: gf-openfoam (%1 %2, build %3)")
                              .arg(gf::core::applicationName(), gf::core::applicationVersion(),
                                   gf::core::applicationBuild());
    if (!gf::core::writeVtkHdf(results, job.filePath("results/results.vtkhdf"), &error))
        return refuse(error, 1);
    QJsonArray provenance;
    for (const QString &line : results.provenance)
        provenance.append(line);
    QJsonObject summary{{"converged", progress.converged},
                              {"iterations", iterations},
                              {"pressure drop", pressureDrop},
                              {"pressure drop moved over the last tenth", settled},
                              {"inlet pressure", inP.back().second * toPressure},
                              {"outlet pressure", outP.back().second * toPressure},
                              {"inflow", inflow},
                              {"outflow", outflow},
                              {"pressure unit", pressureUnit},
                              {"flow unit", flowUnit},
                              {"forces", forces},
                              {"force unit", "N"},
                              {"density", fluid.density}};
    if (!fluid.turbulence.isEmpty()) {
        QJsonArray yPlus;
        for (const gf::openfoam::WallDistance &w : atWalls)
            yPlus.append(QJsonObject{{"on", w.patch}, {"least", w.least}, {"most", w.most}, {"average", w.average}});
        summary["turbulence"] = fluid.turbulence;
        summary["y+"] = yPlus;
    }
    const QJsonObject report{{"format", "gridforge-results"},
                             {"version", "1.0"},
                             {"toolkit", "openfoam"},
                             {"toolkit_version", gf::core::applicationVersion()},
                             {"solver", solver},
                             {"trust", "solved"},
                             {"files", QJsonArray{"results/results.vtkhdf"}},
                             {"deck", "work/case/0/U"},
                             {"time points", QJsonArray{1}},
                             {"flow", summary},
                             {"notes", QJsonArray::fromStringList(notes)},
                             {"provenance", provenance}};
    if (!writeText(job.filePath("results/results.json"), QJsonDocument(report).toJson()))
        return refuse("cannot write " + job.filePath("results/results.json"), 1);
    if (cancelled) {
        QFile::remove(job.filePath("results/results.vtkhdf"));
        QFile::remove(job.filePath("results/results.json"));
        return refuse("cancelled: foamRun had finished, its results written but not offered; its files are kept in "
                      "work/case",
                      3);
    }
    say({{"type", "file"}, {"path", "results/results.vtkhdf"}});
    return 0;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    gf::core::endChildrenWithThisProcess();
    gf::core::catchSignals({SIGTERM}, onTerm);
    if (argc != 2)
        return refuse("usage: gf-openfoam JOB", 2);
    const QDir job(QString::fromLocal8Bit(argv[1]));

    // The job, its set-up and the case.
    QString error;
    const gf::core::SolveJob solve = gf::core::readSolveJob(job.path(), &error);
    if (!error.isEmpty())
        return refuse(error, 2);
    const bool flow = solve.kind == "fluid.incompressible.steady";
    if (solve.kind != "structural.static" && !flow)
        return refuse(
            QString("gf-openfoam solves structural.static and fluid.incompressible.steady; this job is %1").arg(solve.kind),
            2);
    const gf::core::Setup setup = gf::core::readSetup(solve.setup, &error);
    if (!error.isEmpty())
        return refuse("job.json: " + error, 2);
    // A flow's mesh may have wall layers (mesh/Layers): their dual keeps them.
    vtkUnstructuredGrid *grid = solve.mesh.points.empty() ? nullptr : solve.mesh.points.front().grid.Get();
    const bool layered = flow && grid && grid->GetCellData()->HasArray("layer");
    gf::core::PolyMesh dual =
        layered ? gf::mesh::dualWithLayers(solve.mesh, &error) : gf::mesh::dualMesh(solve.mesh, &error);
    if (!error.isEmpty() || dual.cells == 0)
        return refuse("the mesh's polyhedral dual: " + error, 2);
    const gf::mesh::PolyQuality quality = gf::mesh::measure(dual);
    if (!quality.sound())
        return refuse("the mesh's polyhedral dual is not sound as OpenFOAM's checkMesh checks it: "
                          + gf::mesh::unsound(quality).join("; "),
                      2);
    gf::openfoam::SolidCase solid;
    gf::openfoam::FlowCase fluid;
    if (flow)
        fluid = gf::openfoam::flowCase(setup, dual, &error);
    else
        solid = gf::openfoam::solidCase(setup, dual, kTolerance, &error);
    if (!error.isEmpty())
        return refuse(error, 2);
    const std::map<QString, QString> &caseFiles = flow ? fluid.files : solid.files;
    const std::map<QString, QString> &patchTypes = flow ? fluid.patchTypes : solid.patchTypes;
    for (gf::core::PolyPatch &p : dual.patches)
        if (const auto it = patchTypes.find(p.name); it != patchTypes.end())
            p.type = it->second;
    const bool millimetres = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const double toMetres = millimetres ? 1e-3 : 1, toPascals = millimetres ? 1e6 : 1;
    const QDir work(job.filePath("work"));
    const QString casePath = work.filePath("case");
    QDir(casePath).removeRecursively();
    if (!gf::openfoam::writeCase(dual, casePath, "case", toMetres, &error))
        return refuse(error, 2);
    for (const auto &[path, text] : caseFiles) {
        if (!QDir().mkpath(QFileInfo(QDir(casePath).filePath(path)).absolutePath())
            || !writeText(QDir(casePath).filePath(path), text))
            return refuse("cannot write " + QDir(casePath).filePath(path), 2);
    }
    say({{"type", "log"},
         {"level", "info"},
         {"text", QString("the case: the mesh's polyhedral dual, %1 cells for its %1 nodes; %2")
                      .arg(dual.cells)
                      .arg(gf::mesh::soundness(quality))}});
    for (const QString &line : flow ? fluid.said : solid.said)
        say({{"type", "log"}, {"level", "info"}, {"text", line}});
    // The boundary conditions are what a deck is to ccx: said at once.
    const QString deck = flow ? "work/case/0/U" : "work/case/0/D";
    say({{"type", "file"}, {"path", deck}, {"role", "deck"}});

    // foamRun.
    QString looked;
    const std::optional<Runner> runner = findOpenFoam(&looked);
    if (!runner)
        return refuse("OpenFOAM not found: " + looked, 2);
    QProcess process;
    process.setWorkingDirectory(casePath);
    process.setStandardOutputFile(work.filePath("foamRun.log"));
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setStandardInputFile(QProcess::nullDevice());
    gf::core::endsWithThisProcess(process);
    process.start(runner->program, runner->arguments + QStringList{casePath});
    if (!process.waitForStarted(10000))
        return refuse("foamRun did not start: " + runner->where, 2);
    say({{"type", "log"}, {"level", "info"}, {"text", "foamRun started: " + runner->where}});

    // Progress: the displacement's initial residual, per correction, from
    // the log as it grows ("Solving for Dx, Initial residual = ...").
    static const QRegularExpression residual("Solving for D([xyz]), Initial residual = ([^,]+),");
    qsizetype seen = 0;
    int corrections = 0;
    double first = 0, last = 0;
    std::array<double, 3> latest{1, 1, 1};
    // A flow's: its residuals over SIMPLE's control, the worse of the two.
    gf::openfoam::FlowProgress flowProgress;
    int flowSaid = 0;
    double flowFirst = 0;
    const int maxIterations = flow ? setup.steps.front().iterations : 0;
    auto followFlow = [&](const QString &text) {
        gf::openfoam::followFlow(flowProgress, text);
        if (flowProgress.iterations == flowSaid || !flowProgress.pressureSeen)
            return;
        flowSaid = flowProgress.iterations;
        const double over = std::max(flowProgress.velocity / fluid.velocityResidual,
                                     flowProgress.pressure / fluid.pressureResidual);
        if (flowFirst == 0)
            flowFirst = over;
        const double byResidual =
            flowFirst > 1 && over > 0 ? std::clamp(std::log(flowFirst / over) / std::log(flowFirst), 0.0, 1.0) : 0;
        const double fraction = std::max(byResidual, double(flowSaid) / std::max(maxIterations, 1));
        say({{"type", "metric"},
             {"name", "velocity residual"},
             {"value", flowProgress.velocity},
             {"target", fluid.velocityResidual},
             {"text", QString("iteration %1").arg(flowSaid)}});
        say({{"type", "metric"},
             {"name", "pressure residual"},
             {"value", flowProgress.pressure},
             {"target", fluid.pressureResidual},
             {"text", QString("iteration %1").arg(flowSaid)}});
        say({{"type", "progress"},
             {"fraction", std::min(fraction, 1.0)},
             {"text", QString("iteration %1 of at most %2, residuals %3 (velocity, to %4) and %5 (pressure, to %6)")
                          .arg(flowSaid)
                          .arg(maxIterations)
                          .arg(flowProgress.velocity, 0, 'g', 3)
                          .arg(fluid.velocityResidual)
                          .arg(flowProgress.pressure, 0, 'g', 3)
                          .arg(fluid.pressureResidual)}});
    };
    auto follow = [&] {
        const QByteArray log = readAll(work.filePath("foamRun.log"));
        const qsizetype end = log.lastIndexOf('\n') + 1;
        if (end <= seen)
            return;
        const QString text = QString::fromUtf8(log.mid(seen, end - seen));
        seen = end;
        if (flow) {
            followFlow(text);
            return;
        }
        bool any = false;
        for (auto it = residual.globalMatch(text); it.hasNext();) {
            const QRegularExpressionMatch m = it.next();
            const int k = m.captured(1).at(0).unicode() - 'x';
            latest[size_t(k)] = m.captured(2).toDouble();
            if (k == 2) {
                ++corrections;
                any = true;
            }
        }
        if (!any)
            return;
        last = std::max({latest[0], latest[1], latest[2]});
        if (first == 0)
            first = last;
        // How far from the first residual to the tolerance, in decades.
        const double fraction = first > kTolerance && last > 0
                                    ? std::clamp(std::log(first / last) / std::log(first / kTolerance), 0.0, 1.0)
                                    : 0;
        say({{"type", "metric"},
             {"name", "displacement residual"},
             {"value", last},
             {"target", kTolerance},
             {"text", QString("correction %1").arg(corrections)}});
        say({{"type", "progress"},
             {"fraction", fraction},
             {"text", QString("correction %1, residual %2 (to %3)").arg(corrections).arg(last, 0, 'g', 3).arg(kTolerance)}});
    };
    while (!process.waitForFinished(200)) {
        follow();
        if (cancelled) {
            gf::core::stopAndWait(process, 5000);
            follow();
            if (flow)
                return refuse(QString("cancelled: foamRun stopped after %1 iterations; its files are kept in work/case")
                                  .arg(flowProgress.iterations),
                              3);
            return refuse(corrections == 0 ? QString("cancelled: before foamRun's first correction")
                                           : QString("cancelled: foamRun stopped after %1 corrections, the residual "
                                                     "%2; its files are kept in work/case")
                                                 .arg(corrections)
                                                 .arg(last, 0, 'g', 3),
                          3);
        }
    }
    follow();
    if (cancelled)
        return refuse("cancelled: foamRun had finished, its results not yet read; its files are kept in work/case", 3);

    const QString log = QString::fromUtf8(readAll(work.filePath("foamRun.log")));
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        // OpenFOAM's own words: the FATAL ERROR's message, its first lines.
        const qsizetype at = log.indexOf("FOAM FATAL");
        QString words;
        if (at >= 0) {
            const QStringList lines = log.mid(at).split('\n');
            for (qsizetype k = 1; k < lines.size() && k < 6; ++k)
                if (!lines[k].trimmed().isEmpty() && !lines[k].trimmed().startsWith("From ") && !lines[k].contains(" in file "))
                    words += (words.isEmpty() ? "" : " ") + lines[k].simplified();
        }
        return refuse(QString("foamRun stopped with exit code %1%2 (work/foamRun.log)")
                          .arg(process.exitCode())
                          .arg(words.isEmpty() ? QString() : ": " + words),
                      1);
    }
    if (flow)
        return flowResults(job, solve, setup, dual, fluid, flowProgress, log, toMetres, toPascals);
    if (!(last <= kTolerance))
        return refuse(QString("OpenFOAM's solid solver did not converge: the displacement's residual %1 after %2 "
                              "corrections, where %3 was asked (work/foamRun.log)")
                          .arg(last, 0, 'g', 3)
                          .arg(corrections)
                          .arg(kTolerance),
                      1);
    const QString solver = solverOf(log, "solidDisplacement");

    // The results on the job's mesh.
    say({{"type", "log"}, {"level", "info"}, {"text", QString("foamRun finished after %1 corrections; reading its fields").arg(corrections)}});
    const gf::openfoam::FieldFile d = gf::openfoam::readField(QDir(casePath).filePath("1/D"));
    if (!d.ok())
        return refuse(d.error, 1);
    const gf::openfoam::FieldFile sigma = gf::openfoam::readField(QDir(casePath).filePath("1/sigma"));
    if (!sigma.ok())
        return refuse(sigma.error, 1);
    gf::core::ResultsSeries results =
        gf::openfoam::dualResults(solve.mesh, dual, d, sigma, 1 / toMetres, toPascals, solid.held, &error);
    if (!error.isEmpty())
        return refuse("the results: " + error, 1);
    const QStringList notes{
        "solved by finite volumes on the mesh's polyhedral dual: a node's value is its cell's, carried from the cell's "
        "centre to the node by the cell's least-squares gradient (derived)",
        QString("converged to a displacement residual of %1 in %2 corrections").arg(last, 0, 'g', 3).arg(corrections)};
    results.provenance << "solver: " + solver;
    for (const QString &note : notes)
        results.provenance << "note: " + note;
    results.provenance << QString("toolkit: gf-openfoam (%1 %2, build %3)")
                              .arg(gf::core::applicationName(), gf::core::applicationVersion(),
                                   gf::core::applicationBuild());
    if (!gf::core::writeVtkHdf(results, job.filePath("results/results.vtkhdf"), &error))
        return refuse(error, 1);
    QJsonArray provenance;
    for (const QString &line : results.provenance)
        provenance.append(line);
    const QJsonObject report{{"format", "gridforge-results"},
                             {"version", "1.0"},
                             {"toolkit", "openfoam"},
                             {"toolkit_version", gf::core::applicationVersion()},
                             {"solver", solver},
                             {"trust", "solved"},
                             {"files", QJsonArray{"results/results.vtkhdf"}},
                             {"deck", "work/case/0/D"},
                             {"time points", QJsonArray{1}},
                             {"notes", QJsonArray::fromStringList(notes)},
                             {"provenance", provenance}};
    if (!writeText(job.filePath("results/results.json"), QJsonDocument(report).toJson()))
        return refuse("cannot write " + job.filePath("results/results.json"), 1);
    if (cancelled) {
        QFile::remove(job.filePath("results/results.vtkhdf"));
        QFile::remove(job.filePath("results/results.json"));
        return refuse("cancelled: foamRun had finished, its results written but not offered; its files are kept in "
                      "work/case",
                      3);
    }
    say({{"type", "file"}, {"path", "results/results.vtkhdf"}});
    return 0;
}
