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
#include "openfoam/Install.h"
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
#include <QTemporaryDir>

#include <algorithm>
#include <array>
#include <set>

#include <cmath>
#include "core/Signals.h"
#include "core/FileWrite.h"

#include <csignal>
#include <cstdio>
#include <optional>
#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkPointData.h>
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
    return f.open(QIODevice::WriteOnly) && gf::core::writeAll(f, text.toUtf8()) && f.commit();
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// How OpenFOAM is started: the program and the arguments before the case.
struct Runner {
    QString program;
    QStringList arguments;
    QString where;  // in words, for the log
    gf::openfoam::Line line = gf::openfoam::Line::Foundation;
    bool native = false;  // OpenCFD's for Windows: its environment by nativeEnvironment
};

// The solver's program, by its name: foamRun, or OpenCFD's simpleFoam.
QString program = "foamRun";

QString programOf(gf::openfoam::Line line)
{
    return line == gf::openfoam::Line::OpenCfd ? "simpleFoam" : "foamRun";
}

// Either line of OpenFOAM: the one GF_FOAMRUN or GF_SIMPLEFOAM names;
// else the one on PATH; else the latest installed where its packages put
// it, the Foundation's (/opt) before OpenCFD's (/usr/lib/openfoam).
std::optional<Runner> findOpenFoam(QString *looked)
{
    using gf::openfoam::Line;
    auto through = [](const QString &bashrc, Line line) {
        // bash reads the environment, then becomes the solver ("exec"), so
        // a SIGTERM reaches the solver itself.
        return Runner{"bash",
                      {"-c", QString("source \"$0\" ParaView_TYPE=none >/dev/null 2>&1 && exec %1 -case \"$1\"").arg(programOf(line)),
                       bashrc},
                      bashrc, line};
    };
    // <install>/platforms/<platform>/bin/<program>: <install>/etc/bashrc.
    auto beside = [](const QString &file) {
        return QDir::cleanPath(QFileInfo(file).absolutePath() + "/../../../etc/bashrc");
    };
    // OpenCFD's for Windows runs as it is, with no shell to read a bashrc.
    auto native = [](const QString &file) { return file.endsWith(".exe", Qt::CaseInsensitive); };
    for (const Line line : {Line::Foundation, Line::OpenCfd}) {
        const std::optional<QString> named = gf::core::namedProgram(programOf(line));
        if (!named)
            continue;
        if (named->isEmpty()) {
            const QString variable = "GF_" + programOf(line).toUpper();
            *looked = QString("%1 (%2) not found").arg(variable, qEnvironmentVariable(variable.toLatin1().constData()));
            return std::nullopt;
        }
        if (native(*named) && line == Line::OpenCfd)
            return Runner{*named, {"-case"}, *named, line, true};
        if (QFileInfo(beside(*named)).isFile())
            return through(beside(*named), line);
        if (qEnvironmentVariableIsSet("WM_PROJECT_DIR"))
            return Runner{*named, {"-case"}, *named + " (its environment already read)", line};
        if (line == Line::OpenCfd)  // one that reads its environment itself (a container's)
            return Runner{*named, {"-case"}, *named, line};
        *looked = QString("%1, but no %2 beside it").arg(*named, beside(*named));
        return std::nullopt;
    }
    for (const Line line : {Line::Foundation, Line::OpenCfd}) {
        const QString onPath = QStandardPaths::findExecutable(programOf(line));
        // The Foundation's older versions have a simpleFoam too, whose cases
        // are not these: OpenCFD's versions begin with a v.
        if (onPath.isEmpty()
            || (line == Line::OpenCfd && !qEnvironmentVariable("WM_PROJECT_VERSION", "v").startsWith('v')))
            continue;
        if (qEnvironmentVariableIsSet("WM_PROJECT_DIR"))
            return Runner{onPath, {"-case"}, onPath + " (its environment already read)", line};
        if (native(onPath) && line == Line::OpenCfd)
            return Runner{onPath, {"-case"}, onPath, line, true};
        if (QFileInfo(beside(onPath)).isFile())
            return through(beside(onPath), line);
    }
    for (const auto &[root, line] : {std::pair{QString("/opt/"), Line::Foundation}, std::pair{QString("/usr/lib/openfoam/"), Line::OpenCfd}}) {
        QStringList installs = QDir(root).entryList({"openfoam*"}, QDir::Dirs, QDir::Name);
        std::sort(installs.begin(), installs.end(), [](const QString &a, const QString &b) {
            const int x = a.mid(8).toInt(), y = b.mid(8).toInt();
            return x != y ? x < y : a < b;
        });
        for (qsizetype k = installs.size() - 1; k >= 0; --k)
            if (const QString bashrc = root + installs[k] + "/etc/bashrc"; QFileInfo(bashrc).isFile()) {
                // Its solver there too: an older one has none of this name,
                // and must not hide another line's.
                const QDir platforms(root + installs[k] + "/platforms");
                for (const QString &p : platforms.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                    if (QFileInfo(platforms.filePath(p + "/bin/" + programOf(line))).isFile())
                        return through(bashrc, line);
            }
    }
    *looked = "neither foamRun nor OpenCFD's simpleFoam on PATH, and no /opt/openfoam*/etc/bashrc or "
              "/usr/lib/openfoam/openfoam*/etc/bashrc";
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
        return refuse(program + " wrote no solution (work/" + program + ".log)", 1);
    const int iterations = progress.converged ? progress.convergedAt : int(lastTime);
    const QString solver = solverOf(log, fluid.solver);
    // The most any force or the drop moved over the last tenth, and by that
    // whether a flow out of iterations has settled.
    double movedMost = 0;
    say({{"type", "log"},
         {"level", "info"},
         {"text", progress.converged
                      ? QString(program + " converged in %1 iterations; reading its fields").arg(iterations)
                      : QString(program + " did not converge in its %1 iterations: the residuals %2 (velocity) and %3 "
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
    results.precise.insert("pressure");
    // The pressure the case was solved about, on top again.
    const double about = fluid.referencePressure * toPressure;
    for (gf::core::TimePoint &t : results.points)
        if (vtkDataArray *a = t.grid->GetPointData()->GetArray("pressure")) {
            for (vtkIdType k = 0; k < a->GetNumberOfTuples(); ++k)
                a->SetTuple1(k, a->GetTuple1(k) + about);
            a->Modified();
        }

    // OpenFOAM's own averages over the inlets and outlets, each iteration.
    auto values = [&](const char *name) {
        return gf::openfoam::surfaceValues(
            readAll(caseDir.filePath(QString("postProcessing/%1/0/surfaceFieldValue.dat").arg(name))));
    };
    const auto inP = values("inletPressure"), outP = values("outletPressure"), inQ = values("inletFlowRate"),
               outQ = values("outletFlowRate");
    if (inP.empty() || outP.empty() || inQ.empty() || outQ.empty())
        return refuse(program + " wrote no averages over the inlets and outlets (work/case/postProcessing)", 1);
    const double toVolume = 1 / (toMetres * toMetres * toMetres);  // m^3 to the study's
    auto drop = [&](size_t k) { return (inP[k].second - outP[k].second) * toPressure; };
    const size_t n = std::min(inP.size(), outP.size());
    const double pressureDrop = drop(n - 1);
    // How much the drop still moved over the last tenth of the iterations.
    const size_t tenth = n - 1 - std::min(n - 1, std::max<size_t>(1, n / 10));
    const double settled = pressureDrop != 0 ? std::abs(pressureDrop - drop(tenth)) / std::abs(pressureDrop) : 0;
    movedMost = settled;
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
            readAll(caseDir.filePath(QString("postProcessing/%1/0/%2").arg(w.function, fluid.forceFile))));
        if (v.empty())
            return refuse(QString(program + " wrote no force on %1 (work/case/postProcessing/%2)").arg(w.group, w.function), 1);
        auto whole = [&](size_t k) {
            std::array<double, 3> f{};
            for (int d = 0; d < 3; ++d)
                f[d] = v[k].pressure[d] + v[k].friction[d];
            return f;
        };
        auto size = [](double x, double y, double z) { return std::sqrt(x * x + y * y + z * z); };
        std::array<double, 3> f = whole(v.size() - 1);
        const std::array<double, 3>
                                    before = whole(v.size() - 1 - std::min(v.size() - 1, std::max<size_t>(1, v.size() / 10)));
        const double all = size(f[0], f[1], f[2]);
        const double moved = all > 0 ? size(f[0] - before[0], f[1] - before[1], f[2] - before[2]) / all : 0;
        movedMost = std::max(movedMost, moved);
        std::array<double, 3> p3 = v.back().pressure;
        for (int d = 0; d < 3; ++d) {  // the pressure solved about, after `moved`: that is the flow's own
            f[d] += w.reference[d];
            p3[d] += w.reference[d];
        }
        const std::array<double, 3> &v3 = v.back().friction;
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
        return refuse(program + " wrote no y+ at the walls (work/case/postProcessing/yPlus)", 1);
    const gf::openfoam::WallWords fits = gf::openfoam::wallWords(atWalls);
    if (!fits.text.isEmpty())
        say({{"type", "log"}, {"level", fits.warning ? "warning" : "info"}, {"text", fits.text}});

    const bool still = !progress.converged && gf::openfoam::settled(progress, fluid, movedMost);
    const QString stillWords =
        still ? QString("settled: in the last tenth of its %1 iterations the pressure drop and the forces moved by %2 % at "
                        "most, with the residuals at %3 (velocity) and %4 (pressure), where %5 and %6 were asked")
                    .arg(iterations)
                    .arg(movedMost * 100, 0, 'g', 2)
                    .arg(progress.velocity, 0, 'g', 3)
                    .arg(progress.pressure, 0, 'g', 3)
                    .arg(fluid.velocityResidual)
                    .arg(fluid.pressureResidual)
              : QString();
    if (!progress.converged)
        say({{"type", "log"},
             {"level", still ? "info" : "warning"},
             {"text", still ? stillWords : QString("the flow is NOT converged: more iterations, or a better mesh")}});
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
        : still ? stillWords
            : QString("NOT converged: the %1 iterations ran out with the residuals at %2 (velocity) and %3 "
                      "(pressure); the last iteration is shown")
                  .arg(iterations)
                  .arg(progress.velocity, 0, 'g', 3)
                  .arg(progress.pressure, 0, 'g', 3)};
    if (!fits.text.isEmpty())
        notes << fits.text;
    // What makes the flow another one than was meant: warned of, and in the
    // results for whoever opens them.
    double fastest = 0;
    for (const gf::core::TimePoint &t : results.points)
        if (vtkDataArray *a = t.grid->GetPointData()->GetArray("velocity"))
            fastest = std::max(fastest, a->GetMaxNorm() * toMetres);
    QStringList warnings;
    for (const QString &words : {gf::openfoam::reynoldsWords(fluid), gf::openfoam::speedWords(fluid, fastest)})
        if (!words.isEmpty())
            warnings << words;
    // Fluid coming in where it should leave: the outlet is too near a bend
    // or an eddy, and its even pressure is not what is there.
    double through = 0, back = 0;
    for (const QString &name : fluid.outlets)
        for (const gf::core::PolyPatch &x : dual.patches)
            if (x.name == name)
                for (int f = x.start; f < x.start + x.size; ++f) {
                    const std::vector<int> &loop = dual.faces[size_t(f)];
                    const double *v = nullptr;
                    double value[3];
                    if (vtkDataArray *a = results.points.empty()
                                              ? nullptr
                                              : results.points.back().grid->GetPointData()->GetArray("velocity")) {
                        a->GetTuple(dual.nodeOfCell(dual.owner[size_t(f)]), value);
                        v = value;
                    }
                    if (!v)
                        continue;
                    double flux = 0;
                    const std::array<double, 3> &o = dual.points[size_t(loop[0])];
                    for (size_t n = 1; n + 1 < loop.size(); ++n) {
                        const std::array<double, 3> &a = dual.points[size_t(loop[n])], &b = dual.points[size_t(loop[n + 1])];
                        for (int d = 0; d < 3; ++d) {
                            const int i = (d + 1) % 3, j = (d + 2) % 3;
                            flux += 0.5 * v[d] * ((a[i] - o[i]) * (b[j] - o[j]) - (a[j] - o[j]) * (b[i] - o[i]));
                        }
                    }
                    (flux < 0 ? back : through) += std::abs(flux);
                }
    if (back > 0.01 * through)
        warnings << QString("fluid comes in through the outlets, %1 % as much as leaves by them: an eddy reaches them, and "
                            "their even pressure is not what is there. Move the outlet further from it")
                        .arg(100 * back / std::max(through, back), 0, 'g', 2);
    for (const QString &words : warnings)
        say({{"type", "log"}, {"level", "warning"}, {"text", words}});
    notes << warnings;
    if (!progress.converged && !still)
        warnings.prepend("the flow is not converged");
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
    QJsonObject summary{{"converged", progress.converged || still},
                              {"iterations", iterations},
                              {"pressure drop", pressureDrop},
                              {"pressure drop moved over the last tenth", settled},
                              {"inlet pressure", inP.back().second * toPressure + about},
                              {"outlet pressure", outP.back().second * toPressure + about},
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
                             {"warnings", QJsonArray::fromStringList(warnings)},
                             {"notes", QJsonArray::fromStringList(notes)},
                             {"provenance", provenance}};
    if (!writeText(job.filePath("results/results.json"), QJsonDocument(report).toJson()))
        return refuse("cannot write " + job.filePath("results/results.json"), 1);
    if (cancelled) {
        QFile::remove(job.filePath("results/results.vtkhdf"));
        QFile::remove(job.filePath("results/results.json"));
        return refuse("cancelled: " + program + " had finished, its results written but not offered; its files are kept in "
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
    gf::core::catchSignals({SIGTERM, SIGINT}, onTerm);  // SIGINT: Ctrl+C in a terminal, which reaches this too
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
    // Which OpenFOAM is here decides how the case is written; none, and the
    // case is written all the same, as the Foundation's, before that is said.
    QString looked;
    const std::optional<Runner> runner = findOpenFoam(&looked);
    const gf::openfoam::Line line = runner ? runner->line : gf::openfoam::Line::Foundation;
    program = programOf(line);
    if (!flow && line == gf::openfoam::Line::OpenCfd)
        return refuse("a solid is solved by the OpenFOAM Foundation's solidDisplacement (foamRun); the OpenFOAM found is "
                          "OpenCFD's, " + runner->where,
                      2);
    gf::openfoam::SolidCase solid;
    gf::openfoam::FlowCase fluid;
    if (flow)
        fluid = gf::openfoam::flowCase(setup, dual, &error, line);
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
    if (!runner)
        return refuse("OpenFOAM not found: " + looked, 2);
    // OpenFOAM takes no space, quote or other such letter in a case's path:
    // where there is one, the case is reached by a link with a plain path.
    QString reached = casePath;
    QTemporaryDir plain;
#ifndef Q_OS_WIN
    static const QRegularExpression odd("[^A-Za-z0-9/._+-]");
    if (casePath.contains(odd)) {
        reached = plain.filePath("case");
        if (!plain.isValid() || reached.contains(odd) || !QFile::link(casePath, reached))
            return refuse(QString("OpenFOAM does not take the letters in the path %1, and no plain link to it could be "
                                  "made in %2; move the study to a folder without spaces or quotes in its path")
                              .arg(casePath, QDir::tempPath()),
                          2);
    }
#endif
    QProcess process;
    process.setWorkingDirectory(reached == casePath ? casePath : plain.path());
    process.setStandardOutputFile(work.filePath(program + ".log"));
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setStandardInputFile(QProcess::nullDevice());
    gf::core::endsWithThisProcess(process);
    if (runner->native)
        process.setProcessEnvironment(gf::openfoam::nativeEnvironment(
            runner->program, QProcessEnvironment::systemEnvironment(), QDir::listSeparator()));
    process.start(runner->program, runner->arguments + QStringList{reached});
    if (!process.waitForStarted(10000))
        return refuse(program + " did not start: " + runner->where, 2);
    say({{"type", "log"}, {"level", "info"}, {"text", program + " started: " + runner->where}});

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
        const QByteArray log = readAll(work.filePath(program + ".log"));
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
                return refuse(QString("cancelled: " + program + " stopped after %1 iterations; its files are kept in work/case")
                                  .arg(flowProgress.iterations),
                              3);
            return refuse(corrections == 0 ? QString("cancelled: before " + program + "'s first correction")
                                           : QString("cancelled: " + program + " stopped after %1 corrections, the residual "
                                                     "%2; its files are kept in work/case")
                                                 .arg(corrections)
                                                 .arg(last, 0, 'g', 3),
                          3);
        }
    }
    follow();
    if (cancelled)
        return refuse("cancelled: " + program + " had finished, its results not yet read; its files are kept in work/case", 3);

    const QString log = QString::fromUtf8(readAll(work.filePath(program + ".log")));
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
        // Windows's own code for a DLL that is not there: OpenCFD's links
        // Microsoft's MPI even to run on one processor.
        if (runner->native && uint(process.exitCode()) == 0xC0000135u)
            words = "a library it needs is not there; OpenCFD's OpenFOAM for Windows needs Microsoft MPI, which its "
                    "installer offers (msmpisetup.exe)";
        // No FATAL ERROR: a floating point exception, whose log only holds
        // the stack: the numbers grew without end.
        if (words.isEmpty() && (log.contains("sigFpe") || log.contains("Floating point exception")))
            words = flow ? "the numbers grew without end, as they do where the mesh is too coarse or uneven for the flow, or "
                           "the flow too fast to be laminar: try a finer mesh, wall layers, or the turbulence model"
                         : "the numbers grew without end: try a finer or a more even mesh";
        return refuse(QString(program + " stopped with exit code %1%2 (work/" + program + ".log)")
                          .arg(process.exitCode())
                          .arg(words.isEmpty() ? QString() : ": " + words),
                      1);
    }
    if (flow)
        return flowResults(job, solve, setup, dual, fluid, flowProgress, log, toMetres, toPascals);
    if (!(last <= kTolerance))
        return refuse(QString("OpenFOAM's solid solver did not converge: the displacement's residual %1 after %2 "
                              "corrections, where %3 was asked (work/" + program + ".log)")
                          .arg(last, 0, 'g', 3)
                          .arg(corrections)
                          .arg(kTolerance),
                      1);
    const QString solver = solverOf(log, "solidDisplacement");

    // The results on the job's mesh.
    say({{"type", "log"}, {"level", "info"}, {"text", QString(program + " finished after %1 corrections; reading its fields").arg(corrections)}});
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
        return refuse("cancelled: " + program + " had finished, its results written but not offered; its files are kept in "
                      "work/case",
                      3);
    }
    say({{"type", "file"}, {"path", "results/results.vtkhdf"}});
    return 0;
}
