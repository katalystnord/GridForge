// gf-gmsh: the Gmsh toolkit's adapter (docs/specs/toolkits-v1.md), a mesh
// stage.
//
//   gf-gmsh JOB
//
// Reads the job folder:
//   job.json             {"format": "gridforge-job", "version": "1.0",
//                         "stage": "mesh", "parameters": {...}}, the mesh
//                         step's parameters as study.json keeps them
//   geometry/part.brep   the shape as gf_mesh would mesh it
//   geometry/geometry.json  its faces, edges and solids in gf_mesh's
//                         numbering (gf::mesh::writeMesherGeometry)
// runs Gmsh twice in JOB/work (src/gmsh/GmshJob.h: measured, then meshed
// with every group named as GridForge numbers the geometry), and writes
// JOB/results/mesh.vtu (core/MeshRun's exact mesh file, its sets and
// provenance with it) and JOB/results/results.json. Gmsh's scripts, logs
// and mesh.msh stay in work/ (tenet 10). It says what happens as one JSON
// object per line on standard output (section 5).
//
// Gmsh is the program GF_GMSH names, else the gmsh beside this adapter,
// else "gmsh" on PATH. Exit codes: 0 meshed; 1 Gmsh failed or its mesh
// could not be named; 2 the job could not be started; 3 cancelled
// (SIGTERM: Gmsh is stopped, its files stay in work/).
//
// Gmsh is GPL-2.0-or-later and is run, never linked.

#include "core/ProcessTree.h"
#include "core/Toolkit.h"
#include "core/ApplicationInfo.h"
#include "core/MeshRun.h"
#include "gmsh/GmshJob.h"
#include "gmsh/MshReader.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <optional>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

#include "core/Signals.h"
#include "core/FileWrite.h"

#include <csignal>
#include <cstdio>

namespace {

volatile std::sig_atomic_t cancelled = 0;
extern "C" void onTerm(int) { cancelled = 1; }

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

// Gmsh run in work/ on a script, its output to `log`; its progress said
// from the stages it reports, between `from` and `to`. False with *why if
// it failed; *stopped if cancelled.
bool runGmsh(const QString &gmsh, const QDir &work, const QStringList &arguments, const QString &log, double from,
             double to, QString *why, bool *stopped)
{
    QProcess process;
    process.setWorkingDirectory(work.path());
    // A home of its own, empty: Gmsh reads a .gmshrc and .gmsh-options
    // from its home (GMSH_HOME, else HOME) at every start, and a setting
    // there (Mesh.ScalingFactor) changed the mesh unseen (review
    // 2026-11-28). The script gives every setting the mesh depends on.
    const QString home = work.filePath("gmsh-home");
    QDir(home).removeRecursively();
    QDir().mkpath(home);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char *name : {"GMSH_HOME", "HOME", "XDG_CONFIG_HOME"})
        env.insert(name, home);
    process.setProcessEnvironment(env);
    process.setStandardOutputFile(work.filePath(log));
    process.setProcessChannelMode(QProcess::MergedChannels);
    gf::core::endsWithThisProcess(process);
    process.start(gmsh, arguments);
    if (!process.waitForStarted(10000)) {
        *why = "Gmsh did not start: " + gmsh;
        return false;
    }
    // Gmsh's own words for its stages (4.14), each a share of the way.
    const std::vector<std::pair<const char *, double>> stages = {
        {"Meshing 1D", 0.05}, {"Meshing 2D", 0.15}, {"Meshing 3D", 0.4},
        {"Optimizing mesh", 0.75}, {"Meshing order 2", 0.85}, {"Writing", 0.95}};
    size_t said = 0;
    while (!process.waitForFinished(200)) {
        const QByteArray text = readAll(work.filePath(log));
        for (size_t k = said; k < stages.size(); ++k)
            if (text.contains(stages[k].first)) {
                for (; said <= k; ++said)
                    ;
                say({{"type", "progress"},
                     {"fraction", from + (to - from) * stages[k].second},
                     {"text", QString(stages[k].first).toLower()}});
            }
        if (cancelled) {
            gf::core::stopAndWait(process, 5000);
            *stopped = true;
            return false;
        }
    }
    const QString out = QString::fromUtf8(readAll(work.filePath(log)));
    const qsizetype at = out.indexOf("Error   : ");
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || at >= 0) {
        *why = at >= 0 ? "Gmsh: " + out.mid(at + 10).section('\n', 0, 0).trimmed()
                       : QString("Gmsh stopped with exit code %1").arg(process.exitCode());
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    gf::core::endChildrenWithThisProcess();
    gf::core::catchSignals({SIGTERM, SIGINT}, onTerm);  // SIGINT: Ctrl+C in a terminal, which reaches this too
    if (argc != 2)
        return refuse("usage: gf-gmsh JOB", 2);
    const QDir job(QString::fromLocal8Bit(argv[1]));

    const QJsonObject spec = QJsonDocument::fromJson(readAll(job.filePath("job.json"))).object();
    if (spec["format"].toString() != "gridforge-job" || spec["stage"].toString() != "mesh")
        return refuse("job.json: not a mesh stage's job", 2);
    const QJsonObject parameters = spec["parameters"].toObject();
    const QJsonObject geometry =
        QJsonDocument::fromJson(readAll(job.filePath("geometry/geometry.json"))).object();
    if (geometry["format"].toString() != "gridforge-geometry")
        return refuse("geometry/geometry.json: not GridForge's geometry", 2);
    if (!QFileInfo(job.filePath("geometry/part.brep")).isFile())
        return refuse("geometry/part.brep: no such file", 2);
    const QDir work(job.filePath("work"));
    if (!QDir().mkpath(work.path()) || !QDir().mkpath(job.filePath("results")))
        return refuse("cannot make work/ and results/ in " + job.path(), 2);

    const QString beside = gf::core::programIn(QCoreApplication::applicationDirPath(), "gmsh");
    const QString named = qEnvironmentVariable("GF_GMSH", "gmsh");  // as said when not found
    // GF_GMSH read as the window reads it (core::namedProgram): a path, or a
    // name on PATH; not set, the gmsh beside this adapter, else on PATH.
    const std::optional<QString> fromVariable = gf::core::namedProgram("gmsh");
    const QString gmsh = fromVariable                         ? *fromVariable
                      : !beside.isEmpty()                 ? beside
                                                          : QStandardPaths::findExecutable("gmsh");
    if (gmsh.isEmpty())
        return refuse("Gmsh not found: " + named, 2);
    QProcess versionOf;
    gf::core::endsWithThisProcess(versionOf);
    versionOf.start(gmsh, {"--version"});
    if (!versionOf.waitForFinished(10000))
        gf::core::stopAndWait(versionOf, 0);
    const QString version = QString::fromUtf8(versionOf.readAllStandardError() + versionOf.readAllStandardOutput())
                                .trimmed()
                                .section('\n', 0, 0);
    say({{"type", "log"}, {"level", "info"}, {"text", QString("Gmsh %1: %2").arg(version, gmsh)}});

    // 1. Measured.
    QString why;
    bool stopped = false;
    if (!writeText(work.filePath("measure.geo"), gf::gmsh::measureScript("../geometry/part.brep")))
        return refuse("cannot write " + work.filePath("measure.geo"), 2);
    if (!runGmsh(gmsh, work, {"measure.geo", "-parse_and_exit", "-nopopup"}, "measure.log", 0, 0.05,
                 &why, &stopped))
        return stopped ? refuse("cancelled: while Gmsh measured the geometry", 3) : refuse(why, 1);
    QString error;
    const gf::gmsh::Measured measured =
        gf::gmsh::parseMeasured(QString::fromUtf8(readAll(work.filePath("measure.log"))), &error);
    if (!error.isEmpty())
        return refuse(error, 1);
    // 2. Matched.
    const gf::gmsh::Matching matching = gf::gmsh::match(measured, geometry, &error);
    if (!error.isEmpty())
        return refuse(error, 1);
    // 3. Meshed.
    QString settings;
    const QString script =
        gf::gmsh::meshScript("../geometry/part.brep", matching, geometry, parameters, &settings, &error);
    if (script.isEmpty())
        return refuse(error, 2);
    if (!writeText(work.filePath("mesh.geo"), script))
        return refuse("cannot write " + work.filePath("mesh.geo"), 2);
    QFile::remove(work.filePath("mesh.msh"));
    if (!runGmsh(gmsh, work, {"mesh.geo", "-3", "-nopopup", "-format", "msh41", "-o", "mesh.msh"}, "gmsh.log", 0.05,
                 0.95, &why, &stopped))
        return stopped ? refuse("cancelled: while Gmsh meshed", 3) : refuse(why, 1);
    // A Stop that comes once Gmsh has finished is a Stop all the same
    // (review 2026-11-28: it was lost, and the mesh offered): nothing is
    // offered, Gmsh's files are kept, a mesh not yet offered is taken away.
    auto stoppedAfterGmsh = [&](const char *where) {
        QFile::remove(job.filePath("results/mesh.vtu"));
        QFile::remove(job.filePath("results/results.json"));
        return refuse(QString("cancelled: Gmsh had finished, %1; its files are kept in work/").arg(where), 3);
    };
    if (cancelled)
        return stoppedAfterGmsh("its mesh not yet read");
    // 4. Named.
    const gf::gmsh::MshFile msh = gf::gmsh::readMsh(work.filePath("mesh.msh"));
    if (!msh.ok())
        return refuse("mesh.msh: " + msh.error, 1);
    auto n = [](double x) { return QString::number(x, 'g', 6); };
    QStringList provenance = {
        QString("mesher: Gmsh %1, run by gf-gmsh (%2 %3, build %4)")
            .arg(version, gf::core::applicationName(), gf::core::applicationVersion(), gf::core::applicationBuild()),
        "source: " + geometry["source"].toString(),
        QString("recipe: largest element %1, order %2%3")
            .arg(n(parameters["maxSize"].toDouble()))
            .arg(parameters.contains("order") ? parameters["order"].toInt() : 1)
            .arg(parameters.contains("finer") && parameters["finer"].toDouble() != 1
                     ? QString(", every size over %1 (finer, for a convergence check)").arg(n(parameters["finer"].toDouble()))
                     : QString()),
        settings,
        "Gmsh's own settings files (.gmshrc, .gmsh-options) kept out: it ran with a home of its own",
        QString("geometry: GridForge's (part.brep, geometry.json), each of Gmsh's %1 volumes, %2 surfaces and %3 "
                "curves found among its solids, faces and edges by their measures")
            .arg(measured.volumes.size())
            .arg(measured.surfaces.size())
            .arg(measured.curves.size())
    };
    if (geometry["solids"].toArray().size() > 1)
        provenance << (geometry["apart"].toBool()
                           ? QString("kept apart: %1 solids, each meshed as it is, for contact")
                                 .arg(geometry["solids"].toArray().size())
                           : QString("joined: %1 solids, sharing the faces where they touch")
                                 .arg(geometry["solids"].toArray().size()));
    // A group of solids' size and regions of space, in the words
    // GridForge's own mesher says them (gf_mesh's describe).
    const double finer = parameters.contains("finer") ? parameters["finer"].toDouble() : 1;
    if (const QJsonArray solids = parameters["solidSizes"].toArray(); !solids.isEmpty()) {
        QStringList asked;
        for (const QJsonValue &pair : solids)
            asked << QString("solid %1 at %2").arg(pair.toArray().at(0).toInt()).arg(n(pair.toArray().at(1).toDouble() / finer));
        provenance << "finer solids: " + asked.join(", ");
    }
    if (const QJsonArray regions = parameters["regions"].toArray(); !regions.isEmpty()) {
        QStringList asked;
        for (const QJsonValue &v : regions) {
            const QJsonObject r = v.toObject();
            const bool ball = r.contains("ball");
            QStringList a;
            for (const QJsonValue &x : r[ball ? "ball" : "box"].toArray())
                a << n(x.toDouble());
            const QString size = n(r["size"].toDouble() / finer);
            asked << (ball && a.size() == 4
                          ? QString("a ball at (%1, %2, %3) of radius %4 at %5").arg(a[0], a[1], a[2], a[3], size)
                      : !ball && a.size() == 6
                          ? QString("a box from (%1, %2, %3) to (%4, %5, %6) at %7")
                                .arg(a[0], a[1], a[2], a[3], a[4], a[5], size)
                          : QString("a region of %1 numbers at %2").arg(a.size()).arg(size));
        }
        provenance << "finer regions: " + asked.join(", ");
    }
    const gf::core::ResultsSeries mesh = gf::gmsh::namedMesh(msh, geometry, provenance, &error);
    if (!error.isEmpty())
        return refuse(error, 1);
    if (const QString other = gf::gmsh::elementsAsAsked(mesh, parameters); !other.isEmpty())
        return refuse(other, 1);
    if (cancelled)
        return stoppedAfterGmsh("its mesh named but not written");
    if (!gf::core::writeMeshFile(mesh, job.filePath("results/mesh.vtu"), &error))
        return refuse(error, 1);
    const QJsonObject report{{"format", "gridforge-results"},
                             {"version", "1.0"},
                             {"toolkit", "gmsh"},
                             {"toolkit_version", gf::core::applicationVersion()},
                             {"mesher", "Gmsh " + version},
                             {"files", QJsonArray{"results/mesh.vtu"}},
                             {"provenance", QJsonArray::fromStringList(mesh.provenance)}};
    if (!writeText(job.filePath("results/results.json"), QJsonDocument(report).toJson()))
        return refuse("cannot write " + job.filePath("results/results.json"), 1);
    if (cancelled)
        return stoppedAfterGmsh("its mesh written but not offered");
    say({{"type", "progress"}, {"fraction", 1.0}, {"text", "meshed"}});
    say({{"type", "file"}, {"path", "results/mesh.vtu"}});
    return 0;
}
