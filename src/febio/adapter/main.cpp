// gf-febio: the FEBio toolkit's adapter (docs/specs/toolkits-v1.md), for a
// structural.static solve; docs/febio.md.
//
//   gf-febio JOB
//
// Reads the job folder, writes FEBio's input into JOB/work (job.feb), runs
// febio4 there as its own process, and says what happens as one JSON object per
// line on standard output. The results go to JOB/results: results.vtkhdf and
// results.json; FEBio's own files stay in work/ (tenet 10).
//
// febio4 is the program GF_FEBIO4 names, else the one beside this adapter, else
// "febio4" on PATH. Exit codes: 0 solved; 1 FEBio failed; 2 the job could not be
// started; 3 cancelled.
//
// FEBio is MIT, and is run, never linked.

#include "core/ApplicationInfo.h"
#include "core/FileWrite.h"
#include "core/Job.h"
#include "core/ProcessTree.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/Signals.h"
#include "core/Toolkit.h"
#include "febio/Model.h"
#include "febio/PlotFile.h"
#include "febio/Results.h"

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
#include <QThread>

#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <optional>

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

QString textOf(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    static const QRegularExpression colors("\x1b\\[[0-9;]*m");
    return QString::fromUtf8(f.readAll()).remove(colors);
}

QByteArray bytesOf(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// What FEBio says went wrong: what is in its boxes headed ERROR, each once.
QString errorIn(const QString &log)
{
    static const QRegularExpression box("\\*\\s+ERROR\\s+\\*\\s*\\n(.*?)\\*{20,}", QRegularExpression::DotMatchesEverythingOption);
    QStringList said;
    for (auto all = box.globalMatch(log); all.hasNext();)
        if (const QString text = all.next().captured(1).remove('*').simplified(); !said.contains(text))
            said << text;
    return said.join("; ");
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    gf::core::endChildrenWithThisProcess();
    gf::core::catchSignals({SIGTERM, SIGINT}, onTerm);
    if (argc != 2)
        return refuse("usage: gf-febio JOB", 2);
    const QDir job(QString::fromLocal8Bit(argv[1]));
    QString error;
    const gf::core::SolveJob solve = gf::core::readSolveJob(job.path(), &error);
    if (!error.isEmpty())
        return refuse(error, 2);
    if (solve.kind != "structural.static")
        return refuse(QString("gf-febio solves structural.static; this job is %1").arg(solve.kind), 2);
    const gf::core::Setup setup = gf::core::readSetup(solve.setup, &error);
    if (!error.isEmpty())
        return refuse("job.json: " + error, 2);
    const gf::febio::Model model = gf::febio::febioModel(setup, solve.mesh, &error);
    if (!model.ok())
        return refuse(error, 2);
    if (!job.mkpath("work") || !job.mkpath("results"))
        return refuse("cannot make the folders of " + job.path(), 2);
    const QDir work(job.filePath("work"));
    if (!writeText(work.filePath("job.feb"), model.text))
        return refuse("cannot write " + work.filePath("job.feb"), 2);
    say({{"type", "file"}, {"path", "work/job.feb"}, {"role", "deck"}});

    const QString beside = gf::core::programIn(QCoreApplication::applicationDirPath(), "febio4");
    const std::optional<QString> named = gf::core::namedProgram("febio4");
    const QString febio = named ? *named : !beside.isEmpty() ? beside : QStandardPaths::findExecutable("febio4");
    if (febio.isEmpty())
        return refuse("FEBio not found: " + qEnvironmentVariable("GF_FEBIO4", "febio4"), 2);
    for (const char *old : {"job.log", "job.xplt"})
        QFile::remove(work.filePath(old));  // what a run before left would be taken for this one's
    QProcess process;
    process.setWorkingDirectory(work.path());
    process.setStandardOutputFile(work.filePath("febio.out"));
    process.setStandardInputFile(QProcess::nullDevice());  // it asks there what to do when it is interrupted
    process.setProcessChannelMode(QProcess::MergedChannels);
    gf::core::endsWithThisProcess(process);
    process.start(febio, {"-i", "job.feb", "-o", "job.log", "-p", "job.xplt", "-noconfig"});
    if (!process.waitForStarted(10000))
        return refuse("FEBio did not start: " + febio, 2);
    say({{"type", "log"}, {"level", "info"}, {"text", "FEBio started: " + febio}});
    const double end = model.ends.back();
    double reached = -1;
    static const QRegularExpression done("converged at time : ([0-9.eE+-]+)");
    while (!process.waitForFinished(300)) {
        if (cancelled) {
            gf::core::stopAndWait(process, 5000);
            return refuse(QString("cancelled: FEBio stopped at time %1 of %2; its files are kept in work/").arg(std::max(reached, 0.0)).arg(end), 3);
        }
        double now = reached;
        for (auto all = done.globalMatch(textOf(work.filePath("job.log"))); all.hasNext();)
            now = all.next().captured(1).toDouble();
        if (now > reached) {
            reached = now;
            say({{"type", "progress"}, {"fraction", std::min(1.0, now / end)},
                 {"text", now < model.swollen * (1 - 1e-6) ? QString("swelling, %1 % of the charge").arg(100 * now / model.swollen, 0, 'f', 0)
                                                           : QString("time %1 of %2").arg(now, 0, 'g', 4).arg(end, 0, 'g', 4)}});
        }
    }
    const QString log = textOf(work.filePath("job.log"));
    const bool normal = log.contains("N O R M A L   T E R M I N A T I O N");
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || !normal) {
        const QString why = errorIn(log.isEmpty() ? textOf(work.filePath("febio.out")) : log);
        return refuse(QString("FEBio did not finish%1: %2").arg(reached > 0 ? QString(" (it came to time %1 of %2)").arg(reached).arg(end) : QString(),
                                                                why.isEmpty() ? QString("exit code %1; its log is work/job.log").arg(process.exitCode()) : why), 1);
    }
    static const QRegularExpression version("version ([0-9][0-9.]*[0-9])");
    const QRegularExpressionMatch v = version.match(log);
    const QString solver = v.hasMatch() ? "FEBio " + v.captured(1) : QString("FEBio, its version not told");

    const std::vector<gf::febio::PlotState> states = gf::febio::readPlotFile(bytesOf(work.filePath("job.xplt")), &error);
    if (!error.isEmpty())
        return refuse(error, 1);
    if (states.empty() || std::abs(states.back().time - end) > 1e-5 * end)
        return refuse("FEBio's plot file stops before the end", 1);
    gf::core::ResultsSeries results = gf::febio::febioResults(setup, solve.mesh, model, states, &error);
    if (!error.isEmpty())
        return refuse(error, 1);

    QStringList notes = model.notes, warnings;
    notes << "stress is the mean of the elements round a node; where two materials meet, of both";
    if (const gf::core::Material *wet = gf::core::swells(setup))
        notes << QString("%1 swells to rest: how long the water takes is not solved, and the stress is the whole of it, the water's pressure and "
                         "the solid's together").arg(wet->name);
    if (log.contains("singular") || log.contains("zero pivot", Qt::CaseInsensitive))
        warnings << "something in the part may move with nothing holding it: its place along that way means nothing";
    if (const QString left = gf::core::limitsNotLookedAt(setup); !left.isEmpty())
        warnings << left;
    for (const gf::core::AnalysisStep &step : setup.steps)
        if (step.output.contains("strain"))
            warnings << QString("step %1: strain is not given by FEBio's toolkit yet").arg(step.name);
    notes << warnings;

    results.provenance << "solver: " + solver;
    for (const QString &note : notes)
        results.provenance << "note: " + note;
    results.provenance << gf::core::unitsLine(gf::core::unitsName(setup.units));
    results.provenance << QString("toolkit: gf-febio (%1 %2, build %3)")
                              .arg(gf::core::applicationName(), gf::core::applicationVersion(), gf::core::applicationBuild());
    if (!gf::core::writeVtkHdf(results, job.filePath("results/results.vtkhdf"), &error))
        return refuse(error, 1);
    QJsonArray times, names;
    bool named_ = false;
    for (const gf::core::TimePoint &p : results.points) {
        times.append(p.time);
        names.append(p.name);
        named_ = named_ || !p.name.isEmpty();
    }
    QJsonObject report{{"format", "gridforge-results"},
                       {"version", "1.0"},
                       {"toolkit", "febio"},
                       {"toolkit_version", gf::core::applicationVersion()},
                       {"solver", solver},
                       {"trust", "solved"},
                       {"units", gf::core::unitsName(setup.units)},
                       {"files", QJsonArray{"results/results.vtkhdf"}},
                       {"deck", "work/job.feb"},
                       {"time points", times},
                       {"notes", QJsonArray::fromStringList(notes)},
                       {"warnings", QJsonArray::fromStringList(warnings)},
                       {"provenance", QJsonArray::fromStringList(results.provenance)}};
    if (named_)
        report["time point names"] = names;
    if (!writeText(job.filePath("results/results.json"), QJsonDocument(report).toJson()))
        return refuse("cannot write " + job.filePath("results/results.json"), 1);
    if (cancelled) {
        QFile::remove(job.filePath("results/results.vtkhdf"));
        QFile::remove(job.filePath("results/results.json"));
        return refuse("cancelled: FEBio had finished; its files are kept in work/", 3);
    }
    for (const QString &warning : warnings)
        say({{"type", "log"}, {"level", "warning"}, {"text", warning}});
    say({{"type", "file"}, {"path", "results/results.vtkhdf"}});
    return 0;
}
