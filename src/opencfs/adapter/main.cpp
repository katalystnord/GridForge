// gf-opencfs: the openCFS toolkit's adapter (docs/specs/toolkits-v1.md),
// for an electric.static solve (study spec 4.16) or an electric.current one (4.17).
//
//   gf-opencfs JOB
//
// Reads the job folder, writes openCFS's input into JOB/work (job.xml,
// mat.xml, job.msh), runs cfs there as its own process, and says what
// happens as one JSON object per line on standard output. The results go to
// JOB/results: results.vtkhdf and results.json; openCFS's own files stay in
// work/ (tenet 10).
//
// cfs is the program GF_CFS names, else the cfs beside this adapter, else
// "cfs" on PATH. Exit codes: 0 solved; 1 cfs failed; 2 the job could not be
// started; 3 cancelled.
//
// openCFS is MIT, and is run, never linked.

#include "core/ApplicationInfo.h"
#include "core/FileWrite.h"
#include "core/Job.h"
#include "core/ProcessTree.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/Signals.h"
#include "core/Toolkit.h"
#include "opencfs/ElectricCase.h"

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

// The field energy, or a current's power, openCFS gives itself, over its regions; none if it did not.
std::optional<double> energyOf(const QDir &work, const QString &result, int regions)
{
    double sum = 0;
    for (int r = 1; r <= regions; ++r) {
        const QStringList rows = textOf(work.filePath(QString("history/job-%1-region-r%2.hist").arg(result).arg(r))).split('\n', Qt::SkipEmptyParts);
        bool ok = false;
        const double value = rows.isEmpty() ? 0 : rows.last().simplified().section(' ', -1).toDouble(&ok);
        if (!ok)
            return std::nullopt;
        sum += value;
    }
    return sum;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    gf::core::endChildrenWithThisProcess();
    gf::core::catchSignals({SIGTERM, SIGINT}, onTerm);
    if (argc != 2)
        return refuse("usage: gf-opencfs JOB", 2);
    const QDir job(QString::fromLocal8Bit(argv[1]));
    QString error;
    const gf::core::SolveJob solve = gf::core::readSolveJob(job.path(), &error);
    if (!error.isEmpty())
        return refuse(error, 2);
    const bool conducts = solve.kind == gf::core::kElectricConduction;
    if (!conducts && solve.kind != gf::core::kElectrostatic)
        return refuse(QString("gf-opencfs solves %1 and %2; this job is %3").arg(gf::core::kElectrostatic, gf::core::kElectricConduction, solve.kind), 2);
    const gf::core::Setup setup = gf::core::readSetup(solve.setup, &error);
    if (!error.isEmpty())
        return refuse("job.json: " + error, 2);
    const gf::opencfs::ElectricCase made = gf::opencfs::electricCase(setup, solve.mesh, &error);
    if (!made.ok())
        return refuse(error, 2);
    if (made.conducts != conducts)
        return refuse(QString("job.json: the solve asks for %1 and the step is an %2").arg(solve.kind, setup.steps.front().kind), 2);
    if (!job.mkpath("work") || !job.mkpath("results"))
        return refuse("cannot make the folders of " + job.path(), 2);
    const QDir work(job.filePath("work"));
    for (const auto &[name, text] : {std::pair{"job.msh", made.mesh}, std::pair{"mat.xml", made.materials}, std::pair{"job.xml", made.input}})
        if (!writeText(work.filePath(name), text))
            return refuse("cannot write " + work.filePath(name), 2);
    say({{"type", "file"}, {"path", "work/job.xml"}, {"role", "deck"}});

    const QString beside = gf::core::programIn(QCoreApplication::applicationDirPath(), "cfs");
    const std::optional<QString> named = gf::core::namedProgram("cfs");
    const QString cfs = named ? *named : !beside.isEmpty() ? beside : QStandardPaths::findExecutable("cfs");
    if (cfs.isEmpty())
        return refuse("openCFS not found: " + qEnvironmentVariable("GF_CFS", "cfs"), 2);
    // What a run before this one left would be taken for this one's.
    QFile::remove(work.filePath("results_hdf5/job.cfs"));
    for (const QString &old : QDir(work.filePath("history")).entryList({"job-*.hist"}, QDir::Files))
        QFile::remove(work.filePath("history/" + old));

    QProcess process;
    process.setWorkingDirectory(work.path());
    process.setStandardOutputFile(work.filePath("cfs.log"));
    process.setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    // Its schemas are beside it, not where it was built.
    if (const QString schemas = QDir::cleanPath(QFileInfo(cfs).absolutePath() + "/../share/xml");
        !environment.contains("CFS_SCHEMA_ROOT") && QFileInfo(schemas + "/CFS-Simulation").isDir())
        environment.insert("CFS_SCHEMA_ROOT", schemas);
    process.setProcessEnvironment(environment);
    gf::core::endsWithThisProcess(process);
    process.start(cfs, {"-t", QString::number(std::clamp(QThread::idealThreadCount() / 2, 1, 8)), "-p", "job.xml", "job"});
    if (!process.waitForStarted(10000))
        return refuse("openCFS did not start: " + cfs, 2);
    say({{"type", "log"}, {"level", "info"}, {"text", "openCFS started: " + cfs}});
    say({{"type", "progress"}, {"fraction", 0.1},
         {"text", QString("the potential at %1 nodes").arg(solve.mesh.points.front().grid->GetNumberOfPoints())}});
    while (!process.waitForFinished(200))
        if (cancelled) {
            gf::core::stopAndWait(process, 5000);
            return refuse("cancelled: openCFS stopped before it had the potential; its files are kept in work/", 3);
        }
    const QString log = textOf(work.filePath("cfs.log"));
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        static const QRegularExpression caught("CAUGHT EXCEPTION:\\s*(.+?)\\n\\s*(\\*{5,}|\\n|$)", QRegularExpression::DotMatchesEverythingOption);
        const QRegularExpressionMatch m = caught.match(log);
        const QStringList lines = log.split('\n', Qt::SkipEmptyParts);
        return refuse("openCFS: " + (m.hasMatch() ? m.captured(1).simplified()
                                                  : QString("stopped with exit code %1%2").arg(process.exitCode())
                                                        .arg(lines.isEmpty() ? QString() : ": " + lines.last().simplified())), 1);
    }
    static const QRegularExpression version("v\\. ([0-9][0-9.]*) - '([^']*)'");
    const QRegularExpressionMatch v = version.match(log);
    const QString solver = v.hasMatch() ? "openCFS " + v.captured(1) : QString("openCFS, its version not told");

    say({{"type", "log"}, {"level", "info"}, {"text", conducts ? "openCFS finished; working out the current from its potential" : "openCFS finished; working out the field from its potential"}});
    const double toMeters = setup.units == gf::core::Units::MillimetreNewtonSecond ? 1e-3 : 1;
    const std::vector<double> potential = gf::opencfs::readPotential(work.filePath("results_hdf5/job.cfs"), solve.mesh, toMeters, &error);
    if (!error.isEmpty())
        return refuse(error, 1);
    gf::opencfs::ElectricAnswers answers;
    gf::core::ResultsSeries results = gf::opencfs::electricResults(solve.mesh, made, potential, toMeters, &answers, &error);
    if (!error.isEmpty())
        return refuse("the results: " + error, 1);

    QStringList notes{"the electric field, its energy and the charges are worked out by GridForge from openCFS's potential (derived)",
                      "every face not held at a potential has no charge on it, as a plane of symmetry: where the space around goes on, the mesh must "
                      "reach far enough out", "at a sharp edge or corner of a conductor the field has no end: its largest there grows with a finer mesh"};
    if (conducts)
        notes = {"the current density, the currents and the heat made are worked out by GridForge from openCFS's potential (derived)",
                 "every face not held at a potential or given a current is insulated",
                 "the conductivity is the one given: a metal conducts less as it warms, which is not taken into account",
                 "at a sharp inner corner, or the edge of a contact, the current density has no end: its largest there grows with a finer mesh"};
    for (const gf::opencfs::Electrode &e : made.electrodes)
        if (e.amps)
            notes << QString("the current into \"%1\" was given: solved at 1 V above the rest and scaled, its faces at one potential").arg(e.group);
    if (made.regions > 1)
        notes << QString(conducts ? "where two materials meet the current density along their faces jumps" : "where two materials meet the field jumps") + ", and the value at their shared nodes is the mean of both sides";
    QStringList warnings;
    double sum = 0, most = 0;
    for (double q : answers.charges) {
        sum += q;
        most = std::max(most, std::abs(q));
    }
    if (std::abs(sum) > 0.01 * most)
        warnings << QString("the %3 do not cancel: %1 %4 is left over, %2 % of the largest").arg(sum, 0, 'g', 3).arg(100 * std::abs(sum) / most, 0, 'f', 1).arg(conducts ? "currents" : "charges", conducts ? "A" : "C");
    // Two ways to the same number: openCFS's own energy and ours.
    if (std::optional<double> own = energyOf(work, conducts ? "elecPower" : "elecEnergy", made.regions); !own)
        notes << QString("openCFS's own %1 was not told, so ours is not held against it").arg(conducts ? "power" : "energy");
    else if (std::abs(*own * answers.scale * answers.scale - answers.energy) > 0.01 * answers.energy)
        warnings << QString("openCFS gives the %3 as %1 %4, and the %5 here %2 %4").arg(*own * answers.scale * answers.scale, 0, 'g', 6).arg(answers.energy, 0, 'g', 6)
                        .arg(conducts ? "power" : "energy", conducts ? "W" : "J", conducts ? "current" : "field");

    QJsonArray electrodes;
    for (size_t e = 0; e < made.electrodes.size(); ++e)
        electrodes.append(QJsonObject{{"group", made.electrodes[e].group}, {"potential V", answers.volts[e]}, {conducts ? "current A" : "charge C", answers.charges[e]}});
    QJsonArray largest;
    for (const auto &l : answers.largest)
        largest.append(QJsonObject{{"material", l.material}, {conducts ? "current density A/m2" : "field V/m", l.field}, {"at", QJsonArray{l.at[0], l.at[1], l.at[2]}}});
    QJsonObject electric{{conducts ? "power W" : "energy J", answers.energy}, {"held", electrodes}, {"largest", largest}};
    if (answers.capacitance)
        electric["capacitance F"] = *answers.capacitance;
    if (answers.resistance)
        electric["resistance ohm"] = *answers.resistance;

    results.provenance << "solver: " + solver;
    for (const QString &note : notes)
        results.provenance << "note: " + note;
    for (const QString &warning : warnings)
        results.provenance << "warning: " + warning;
    results.provenance << gf::core::unitsLine(gf::core::unitsName(setup.units));
    results.provenance << QString("toolkit: gf-opencfs (%1 %2, build %3)")
                              .arg(gf::core::applicationName(), gf::core::applicationVersion(), gf::core::applicationBuild());
    if (!gf::core::writeVtkHdf(results, job.filePath("results/results.vtkhdf"), &error))
        return refuse(error, 1);
    const QJsonObject report{{"format", "gridforge-results"},
                             {"version", "1.0"},
                             {"toolkit", "opencfs"},
                             {"toolkit_version", gf::core::applicationVersion()},
                             {"solver", solver},
                             {"trust", "solved"},
                             {"units", gf::core::unitsName(setup.units)},
                             {"files", QJsonArray{"results/results.vtkhdf"}},
                             {"deck", "work/job.xml"},
                             {"time points", QJsonArray{1}},
                             {"show", "potential"},
                             {conducts ? "current" : "electric", electric},
                             {"notes", QJsonArray::fromStringList(notes)},
                             {"warnings", QJsonArray::fromStringList(warnings)},
                             {"provenance", QJsonArray::fromStringList(results.provenance)}};
    if (!writeText(job.filePath("results/results.json"), QJsonDocument(report).toJson()))
        return refuse("cannot write " + job.filePath("results/results.json"), 1);
    if (cancelled) {
        QFile::remove(job.filePath("results/results.vtkhdf"));
        QFile::remove(job.filePath("results/results.json"));
        return refuse("cancelled: openCFS had finished; its files are kept in work/", 3);
    }
    for (const QString &warning : warnings)
        say({{"type", "log"}, {"level", "warning"}, {"text", warning}});
    if (answers.capacitance)
        say({{"type", "log"}, {"level", "info"}, {"text", QString("capacitance %1 F").arg(*answers.capacitance, 0, 'g', 6)}});
    if (answers.resistance)
        say({{"type", "log"}, {"level", "info"}, {"text", QString("resistance %1 ohm, %2 W of heat").arg(*answers.resistance, 0, 'g', 6).arg(answers.energy, 0, 'g', 6)}});
    say({{"type", "file"}, {"path", "results/results.vtkhdf"}});
    return 0;
}
