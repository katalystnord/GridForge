// gf-openfoam: the OpenFOAM® toolkit's adapter (docs/specs/toolkits-v1.md),
// for a structural.static solve by OpenFOAM's solid solver.
//
//   gf-openfoam JOB
//
// Reads the job folder (job.json, mesh/mesh.vtu), makes the mesh's
// polyhedral dual (mesh/Dual: a cell for each node of its linear
// tetrahedra) and writes it as a case in JOB/work/case, with the set-up as
// openfoam/SolidCase writes it; runs foamRun there as its own process,
// saying the displacement's residual as it falls, OpenFOAM's errors in its
// own words; then gives the solution back as node values on the job's own
// mesh (openfoam/DualResults), with its sets: JOB/results/results.vtkhdf
// and results.json. OpenFOAM's own files stay in work/case (tenet 10).
//
// OpenFOAM is found as its users set it up: foamRun on PATH in an
// environment already read (WM_PROJECT_DIR set); else the foamRun that
// GF_FOAMRUN names, or the one on PATH, its install's etc/bashrc read
// first; else the newest /opt/openfoam*/etc/bashrc. The environment is
// read with ParaView_TYPE=none: with ParaView "system" the script runs
// pvdataserver --version, which on Ubuntu 26.04 never returns (seen
// 2026-12-11).
//
// Exit codes: 0 solved; 1 OpenFOAM failed or did not converge; 2 the job
// could not be started; 3 cancelled (SIGTERM: foamRun is stopped, its
// files kept, no results written).
//
// OpenFOAM is GPL-3.0-or-later and is run, never linked. This offering is
// not approved or endorsed by OpenCFD Limited, producer and distributor of
// the OpenFOAM software via www.openfoam.com, and owner of the OPENFOAM®
// and OpenCFD® trade marks.

#include "core/ApplicationInfo.h"
#include "core/Job.h"
#include "core/Setup.h"
#include "core/Toolkit.h"
#include "mesh/Dual.h"
#include "openfoam/DualResults.h"
#include "openfoam/FieldFile.h"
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

#include <cmath>
#include <csignal>
#include <cstdio>
#include <optional>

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
        return Runner{onPath, {}, onPath + " (its environment already read)"};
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

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    struct sigaction term = {};
    term.sa_handler = onTerm;
    sigaction(SIGTERM, &term, nullptr);
    if (argc != 2)
        return refuse("usage: gf-openfoam JOB", 2);
    const QDir job(QString::fromLocal8Bit(argv[1]));

    // The job, its set-up and the case.
    QString error;
    const gf::core::SolveJob solve = gf::core::readSolveJob(job.path(), &error);
    if (!error.isEmpty())
        return refuse(error, 2);
    if (solve.kind != "structural.static")
        return refuse(QString("gf-openfoam solves structural.static; this job is %1").arg(solve.kind), 2);
    const gf::core::Setup setup = gf::core::readSetup(solve.setup, &error);
    if (!error.isEmpty())
        return refuse("job.json: " + error, 2);
    gf::core::PolyMesh dual = gf::mesh::dualMesh(solve.mesh, &error);
    if (!error.isEmpty() || dual.cells == 0)
        return refuse("the mesh's polyhedral dual: " + error, 2);
    const gf::mesh::PolyQuality quality = gf::mesh::measure(dual);
    if (!quality.sound())
        return refuse("the mesh's polyhedral dual is not sound as OpenFOAM's checkMesh checks it: "
                          + gf::mesh::unsound(quality).join("; "),
                      2);
    const gf::openfoam::SolidCase solid = gf::openfoam::solidCase(setup, dual, kTolerance, &error);
    if (!error.isEmpty())
        return refuse(error, 2);
    for (gf::core::PolyPatch &p : dual.patches)
        if (const auto it = solid.patchTypes.find(p.name); it != solid.patchTypes.end())
            p.type = it->second;
    const bool millimetres = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const double toMetres = millimetres ? 1e-3 : 1, toPascals = millimetres ? 1e6 : 1;
    const QDir work(job.filePath("work"));
    const QString casePath = work.filePath("case");
    QDir(casePath).removeRecursively();
    if (!gf::openfoam::writeCase(dual, casePath, "case", toMetres, &error))
        return refuse(error, 2);
    for (const auto &[path, text] : solid.files) {
        if (!QDir().mkpath(QFileInfo(QDir(casePath).filePath(path)).absolutePath())
            || !writeText(QDir(casePath).filePath(path), text))
            return refuse("cannot write " + QDir(casePath).filePath(path), 2);
    }
    say({{"type", "log"},
         {"level", "info"},
         {"text", QString("the case: the mesh's polyhedral dual, %1 cells for its %1 nodes; %2")
                      .arg(dual.cells)
                      .arg(gf::mesh::soundness(quality))}});
    for (const QString &line : solid.said)
        say({{"type", "log"}, {"level", "info"}, {"text", line}});
    // The boundary conditions are what a deck is to ccx: said at once.
    say({{"type", "file"}, {"path", "work/case/0/D"}, {"role", "deck"}});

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
    auto follow = [&] {
        const QByteArray log = readAll(work.filePath("foamRun.log"));
        const qsizetype end = log.lastIndexOf('\n') + 1;
        if (end <= seen)
            return;
        const QString text = QString::fromUtf8(log.mid(seen, end - seen));
        seen = end;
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
             {"text", QString("correction %1").arg(corrections)}});
        say({{"type", "progress"},
             {"fraction", fraction},
             {"text", QString("correction %1, residual %2 (to %3)").arg(corrections).arg(last, 0, 'g', 3).arg(kTolerance)}});
    };
    while (!process.waitForFinished(200)) {
        follow();
        if (cancelled) {
            process.terminate();
            if (!process.waitForFinished(5000)) {
                process.kill();
                process.waitForFinished(5000);
            }
            follow();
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
    if (!(last <= kTolerance))
        return refuse(QString("OpenFOAM's solid solver did not converge: the displacement's residual %1 after %2 "
                              "corrections, where %3 was asked (work/foamRun.log)")
                          .arg(last, 0, 'g', 3)
                          .arg(corrections)
                          .arg(kTolerance),
                      1);
    const QRegularExpressionMatch version = QRegularExpression("Version:\\s+(\\S+)").match(log);
    const QRegularExpressionMatch build = QRegularExpression("Build\\s*:\\s*(\\S+)").match(log);
    const QString solver = QString("OpenFOAM %1 (build %2), solidDisplacement")
                               .arg(version.hasMatch() ? version.captured(1) : QString("(version not said)"),
                                    build.hasMatch() ? build.captured(1) : QString("not said"));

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
