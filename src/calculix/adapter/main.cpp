// gf-calculix: the CalculiX toolkit's adapter (docs/specs/toolkits-v1.md).
//
//   gf-calculix JOB
//
// Reads the job folder (job.json, mesh/mesh.vtu, materials/), writes the
// deck into JOB/work (mesh.inp and job.inp), runs ccx there as its own
// process, and says what happens as one JSON object per line on standard
// output (section 5): progress per increment from job.sta, the force
// residual per iteration from job.cvg, errors in ccx's own words, and the
// results file. The results go to JOB/results: results.vtkhdf (with the
// mesh's sets) and results.json (who solved them, how far to trust them).
// ccx's own files stay in work/ (tenet 10).
//
// ccx is the program GF_CCX names, else the ccx beside this adapter (the
// packages ship them so), else "ccx" on PATH. Exit codes: 0
// solved; 1 ccx failed; 2 the job could not be started; 3 cancelled.
//
// Cancelling (the application sends SIGTERM): ccx is stopped (SIGTERM,
// then SIGKILL after 5 s), its files stay in work/, no results are
// written, and the last line says where it had got to.
//
// ccx is GPL-2.0-only and is run, never linked.

#include "core/ProcessTree.h"
#include "core/Toolkit.h"
#include "calculix/DeckWriter.h"
#include "calculix/FrdToVtk.h"
#include "calculix/Limits.h"
#include "calculix/LayerStress.h"
#include "calculix/MaterialAxes.h"
#include "calculix/FrequencyResponse.h"
#include "calculix/Impact.h"
#include "calculix/HeatFlow.h"
#include "calculix/InpSets.h"
#include "calculix/InpWriter.h"
#include "calculix/JobProgress.h"
#include "core/ApplicationInfo.h"
#include "core/Job.h"
#include "core/QuickLook.h"
#include "core/Setup.h"
#include "core/Temperature.h"
#include "core/TimeTable.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <optional>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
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

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    gf::core::endChildrenWithThisProcess();  // ccx ends with this, however it ends
    gf::core::catchSignals({SIGTERM, SIGINT}, onTerm);  // SIGINT: Ctrl+C in a terminal, which reaches this too
    if (argc != 2)
        return refuse("usage: gf-calculix JOB", 2);
    const QDir job(QString::fromLocal8Bit(argv[1]));

    // The job, its deck.
    QString error;
    gf::core::SolveJob solve = gf::core::readSolveJob(job.path(), &error);
    if (!error.isEmpty())
        return refuse(error, 2);
    gf::core::Setup setup = gf::core::readSetup(solve.setup, &error);
    if (!error.isEmpty())
        return refuse("job.json: " + error, 2);
    for (gf::core::Material &m : setup.materials)
        if (!m.plastic.isEmpty())
            m.plastic = "../" + m.plastic;  // ccx runs in work/
    for (const auto &[group, from] : setup.mapped)
        for (const QString &note : from.notes)
            say({{"type", "log"}, {"level", "warning"}, {"text", group + ": " + note}});
    std::vector<gf::calculix::Bolt> bolts;
    solve.mesh = gf::calculix::cutBolts(solve.mesh, setup, &bolts, &error);
    if (!error.isEmpty())
        return refuse(error, 2);
    const QString deck = gf::calculix::analysisInp(setup, solve.mesh, "mesh.inp", &error, bolts);
    if (deck.isEmpty())
        return refuse(error, 2);
    const QDir work(job.filePath("work"));
    if (!gf::calculix::writeMeshInp(solve.mesh, work.filePath("mesh.inp"), &error))
        return refuse(error, 2);
    if (!writeText(work.filePath("job.inp"), deck))
        return refuse("cannot write " + work.filePath("job.inp"), 2);
    // Said at once: the deck matters most when the solve then fails.
    say({{"type", "file"}, {"path", "work/job.inp"}, {"role", "deck"}});

    // ccx.
    // Where GF_CCX names it; else the ccx beside this adapter, as the
    // packages ship them (David, 2026-11-18: ccx bundled); else on PATH.
    const QString beside = gf::core::programIn(QCoreApplication::applicationDirPath(), "ccx");
    const QString named = qEnvironmentVariable("GF_CCX", "ccx");  // as said when not found
    // GF_CCX read as the window reads it (core::namedProgram): a path, or a
    // name on PATH; not set, the ccx beside this adapter, else on PATH.
    const std::optional<QString> fromVariable = gf::core::namedProgram("ccx");
    const QString ccx = fromVariable                         ? *fromVariable
                      : !beside.isEmpty()                 ? beside
                                                          : QStandardPaths::findExecutable("ccx");
    if (ccx.isEmpty())
        return refuse("ccx not found: " + named, 2);
    if (const QString why = gf::calculix::needsRepairs(setup); !why.isEmpty()) {
        QProcess asked;
        asked.setProcessChannelMode(QProcess::MergedChannels);
        gf::core::endsWithThisProcess(asked);
        asked.start(ccx, {"-v"});
        asked.waitForFinished(10000);
        const QString says = QString::fromUtf8(asked.readAll()).simplified();
        if (!says.contains(gf::calculix::kRepaired))
            return refuse(QString("%1. %2 says \"%3\"").arg(why, ccx, says), 2);
    }
    // One thread for the equations, unless asked for more: a ccx of somebody else's may have
    // SPOOLES in threads, which gives wrong answers now and then, and no word (Debian's
    // bug 1155316). Ours has one. The rest of ccx goes by OMP_NUM_THREADS as before.
    if (!qEnvironmentVariableIsSet("CCX_NPROC_EQUATION_SOLVER"))
        qputenv("CCX_NPROC_EQUATION_SOLVER", "1");
    for (const char *old : {"job.sta", "job.cvg", "job.frd", "job.dat"})
        QFile::remove(work.filePath(old));
    // What the faces of cavities see of each other, first: ccx writes it, it is
    // fitted, and the solve reads it (ViewFactors.h).
    const std::vector<gf::calculix::Cavity> cavities = gf::calculix::cavities(setup, solve.mesh);
    QStringList cavityNotes;
    if (!cavities.empty()) {
        const std::vector<gf::calculix::CavityFace> faces = gf::calculix::cavityFaces(setup, solve.mesh);
        // Time and memory go with the square of the faces: 2482 took 16 s and
        // 0.4 GB on 8 threads (2026-12-25), and past some 16000 the file's
        // records no longer fit in one piece.
        constexpr size_t kMostFaces = 15000;
        if (faces.size() > kMostFaces)
            return refuse(QString("%1 element faces look into cavities; %2 is the most, as each is held against every other: a coarser "
                                  "mesh on those faces is enough for radiation").arg(faces.size()).arg(kMostFaces), 2);
        for (const gf::calculix::Cavity &c : cavities)
            if (c.openEdges > 0)
                cavityNotes << QString("cavity %1 is said to be closed, but its faces leave %2 edges of the mesh open: a face is "
                                       "missing, or it is cut at a plane of symmetry, whose other half the solver does not see. All "
                                       "its heat is shared among the faces named").arg(c.name).arg(c.openEdges);
        say({{"type", "log"}, {"level", "info"},
             {"text", QString("what %1 element faces in %2 see of each other, by ccx").arg(faces.size())
                          .arg(cavities.size() == 1 ? QString("a cavity") : QString("%1 cavities").arg(cavities.size()))}});
        for (const char *old : {"views.vwf", "job.vwf"})
            QFile::remove(work.filePath(old));
        if (!writeText(work.filePath("views.inp"), QString(deck).replace("*VIEWFACTOR, READ", "*VIEWFACTOR, WRITE ONLY")))
            return refuse("cannot write " + work.filePath("views.inp"), 2);
        QProcess looking;
        looking.setWorkingDirectory(work.path());
        looking.setStandardOutputFile(work.filePath("views.log"));
        looking.setProcessChannelMode(QProcess::MergedChannels);
        gf::core::endsWithThisProcess(looking);
        looking.start(ccx, {"-i", "views"});
        if (!looking.waitForStarted(10000))
            return refuse("ccx did not start: " + ccx, 2);
        while (!looking.waitForFinished(200))
            if (cancelled) {
                gf::core::stopAndWait(looking, 5000);
                return refuse("cancelled: before ccx had what the faces see of each other", 3);
            }
        // It stops by itself once they are written, with no word on how it went.
        gf::calculix::ViewFactors views = gf::calculix::readViewFactors(work.filePath("views.vwf"), faces, &error);
        if (!error.isEmpty()) {
            const QString log = QString::fromUtf8(readAll(work.filePath("views.log")));
            const qsizetype at = log.indexOf("*ERROR");
            return refuse("what the faces see of each other: " + (at >= 0 ? log.mid(at).section('\n', 0, 1).simplified() : error), 1);
        }
        std::vector<bool> closed;
        for (const gf::calculix::Cavity &c : cavities)
            closed.push_back(c.closed);
        const std::vector<gf::calculix::FittedViews> fitted = gf::calculix::fitViewFactors(views, faces, closed);
        for (size_t c = 0; c < cavities.size(); ++c) {
            const QString seen = QString::number(100 * fitted[c].seen, 'f', 1);
            if (cavities[c].closed && !fitted[c].fits)
                return refuse(fitted[c].seen < 1e-3
                                  ? QString("cavity %1: its faces see nothing of each other; name the faces around them too, or give the "
                                            "temperature around it").arg(cavities[c].name)
                                  : QString("cavity %1: its faces cannot see each other alone, as one is larger than all it sees; name the "
                                      "missing faces, or give the temperature around it").arg(cavities[c].name), 1);
            say({{"type", "log"}, {"level", "info"},
                 {"text", cavities[c].closed
                              ? QString("cavity %1: its faces saw %2 % of all round in each other; closed, so fitted to 100 %, what one "
                                        "gives another being what that one takes").arg(cavities[c].name, seen)
                              : QString("cavity %1: its faces see %2 % of all round in each other, the rest is around it; some of "
                                        "that may be views ccx misses, fewer on a finer mesh").arg(cavities[c].name, seen)}});
        }
        if (!gf::calculix::writeViewFactors(views, work.filePath("job.vwf"), &error))
            return refuse(error, 1);
        QFile::remove(work.filePath("views.vwf"));
    }
    QProcess process;
    process.setWorkingDirectory(work.path());
    process.setStandardOutputFile(work.filePath("ccx.log"));
    process.setProcessChannelMode(QProcess::MergedChannels);
    gf::core::endsWithThisProcess(process);
    process.start(ccx, {"-i", "job"});
    if (!process.waitForStarted(10000))
        return refuse("ccx did not start: " + ccx, 2);
    say({{"type", "log"}, {"level", "info"}, {"text", "ccx started: " + ccx}});

    // Progress, from what ccx appends as it goes.
    // Each step by its own period (review 2026-11-28: all were taken as 1).
    std::vector<double> periods;
    // The deck's own empty step is none of the study's: not told.
    const int ahead = gf::calculix::startsEmpty(setup) ? 1 : 0;
    const std::optional<gf::core::OverTime> &over = setup.steps.back().overTime;
    if (over && over->fromSteady)
        periods.push_back(over->duration);  // the steady state it starts from
    for (const gf::core::AnalysisStep &step : setup.steps) {
        if (step.kind == gf::core::kResponseOverTime)
            periods.push_back(0);  // its modes first, a step of their own
        periods.push_back(step.overTime ? step.overTime->duration : step.increments.period.value_or(1));
    }
    const bool heatAlone = setup.steps.front().kind == "heat";
    size_t staSeen = 0, cvgSeen = 0;
    int increments = 0;
    QString reached;  // the last increment done, for a cancel
    QString staSaid, cvgSaid;  // a row not read, said once
    auto unread = [&](const char *file, const QString &error, QString *said) {
        if (error.isEmpty() || error == *said)
            return;
        *said = error;
        say({{"type", "log"}, {"level", "warning"}, {"text", QString("%1 %2; the rows after it are still read").arg(file, error)}});
    };
    const bool impact = setup.steps.front().kind == gf::core::kImpact;
    double told = -1;
    auto follow = [&] {
        if (impact) {  // no .sta of its explicit steps: its log says which it is at
            if (const double f = gf::calculix::impactFraction(readAll(work.filePath("ccx.log")), *over); f > told) {
                told = f;
                reached = QString("%1 s of %2 s").arg(f * over->duration, 0, 'g', 4).arg(over->duration);
                say({{"type", "progress"}, {"fraction", f}, {"text", reached}});
            }
            return;
        }
        const gf::calculix::StaFile sta = gf::calculix::parseSta(readAll(work.filePath("job.sta")));
        unread("job.sta", sta.error, &staSaid);
        for (; staSeen < sta.rows.size(); ++staSeen) {
            auto row = sta.rows[staSeen];
            row.step -= ahead;
            if (!row.converged || row.step < 1)
                continue;
            increments = row.increment;
            reached = QString("step %1, increment %2").arg(row.step).arg(row.increment);
            say({{"type", "progress"}, {"fraction", gf::calculix::solvedFraction(row, periods)}, {"text", reached}});
        }
        const gf::calculix::CvgFile cvg = gf::calculix::parseCvg(readAll(work.filePath("job.cvg")));
        unread("job.cvg", cvg.error, &cvgSaid);
        for (; cvgSeen < cvg.rows.size(); ++cvgSeen)
            if (cvg.rows[cvgSeen].step > ahead)
                say({{"type", "metric"},
                 // Temperatures alone balance heat, not force.
                 {"name", heatAlone ? "heat residual" : "force residual"},
                 {"value", heatAlone ? cvg.rows[cvgSeen].fluxResidual : cvg.rows[cvgSeen].forceResidual},
                 {"text", QString("step %1, increment %2, iteration %3")
                              .arg(cvg.rows[cvgSeen].step - ahead)
                              .arg(cvg.rows[cvgSeen].increment)
                              .arg(cvg.rows[cvgSeen].iteration)}});
    };
    while (!process.waitForFinished(200)) {
        follow();
        if (cancelled) {
            gf::core::stopAndWait(process, 5000);
            follow();
            return refuse(reached.isEmpty() ? QString("cancelled: before ccx finished its first increment")
                                            : "cancelled: ccx stopped after " + reached,
                          3);
        }
    }
    follow();
    QFile::remove(work.filePath("job.vwf"));  // large, and made again the same from the deck
    // A Stop that comes once ccx has finished is a Stop all the same (review
    // 2026-11-28: it was lost, and the results offered): nothing is offered,
    // ccx's files are kept, and results not yet offered are taken away, so
    // no one takes the run for a solved one.
    auto stoppedAfterCcx = [&](const char *where) {
        QFile::remove(job.filePath("results/results.vtkhdf"));
        QFile::remove(job.filePath("results/results.json"));
        return refuse(QString("cancelled: ccx had finished, %1; its files are kept in work/").arg(where), 3);
    };
    if (cancelled)
        return stoppedAfterCcx("its results not yet read");

    const QString log = QString::fromUtf8(readAll(work.filePath("ccx.log")));
    const QRegularExpressionMatch version = QRegularExpression("CalculiX Version [0-9.]+(, with GridForge's repairs)?").match(log);
    const qsizetype at = log.indexOf("*ERROR");
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || at >= 0) {
        QString last;  // with no *ERROR, the log's last words say most
        for (const QString &line : log.split('\n', Qt::SkipEmptyParts))
            last = line.simplified();
        const QString words = at >= 0 ? log.mid(at).section('\n', 0, 1).simplified()
                                      : QString("ccx stopped with exit code %1%2")
                                            .arg(process.exitCode())
                                            .arg(last.isEmpty() ? QString() : ": " + last);
        return refuse(words + gf::calculix::radiationGaveUp(words, setup), 1);
    }

    // The results, with the mesh's sets. Each part said as it starts: on a
    // long run they take a while, and the job must not sit silent.
    say({{"type", "log"}, {"level", "info"}, {"text", "ccx finished; reading its results (job.frd)"}});
    gf::calculix::FrdFile frd = gf::calculix::readFrd(work.filePath("job.frd"));
    if (!frd.ok())
        return refuse("job.frd: " + frd.error, 1);
    const bool aboutLoaded = gf::core::ofModes(setup.steps.back()) && setup.steps.back().preload;
    if (aboutLoaded)
        gf::calculix::keepWhatFollowsTheModes(frd);
    gf::core::ResultsSeries results = gf::calculix::toSeries(frd, "job.frd", &error);
    if (!error.isEmpty())
        return refuse("job.frd: " + error, 1);
    const gf::calculix::InpSets sets = gf::calculix::readInpSets(work.filePath("mesh.inp"));
    if (over && over->fromSteady)
        for (gf::core::TimePoint &t : results.points)
            t.time -= over->duration;  // ccx's time runs on from the steady state's step
    if (aboutLoaded && setup.steps.back().kind == gf::core::kResponseOverTime)
        gf::calculix::timesFromTheShaking(results, *setup.steps.back().overTime);
    if (sets.ok())
        gf::calculix::addSets(results, sets, "mesh.inp");
    gf::calculix::addMappedValues(results, solve.mesh);
    const QString ofTheAxes = gf::calculix::addMaterialStress(results, setup);
    QJsonObject layered;
    QString layersUntold;
    const QStringList ofTheLayers = gf::calculix::addLayerStress(results, setup, readAll(work.filePath("job.dat")), readAll(work.filePath("job.inp")), &layered, &layersUntold);
    QStringList overLimits;
    const QStringList ofTheLimits = gf::calculix::addLimitShares(results, setup, &overLimits);
    // Natural frequencies: those in the range asked for, each by the number it has
    // from the lowest up. ccx could leave the others out itself, but then says
    // neither how far it looked nor, with none left, anything at all.
    std::vector<double> hertz;
    std::vector<size_t> kept;
    QStringList modeNotes;
    if (setup.steps.back().kind == "frequency") {
        QString why, note;
        hertz = gf::calculix::naturalFrequencies(QString::fromLatin1(readAll(work.filePath("job.dat"))), &why);
        kept = gf::calculix::modesInRange(hertz, setup.steps.back(), &note);
        if (!note.isEmpty())
            modeNotes << note;
        size_t mode = 0;
        std::erase_if(results.points, [&](const gf::core::TimePoint &t) {
            return !hertz.empty() && t.name.startsWith("mode ") && std::find(kept.begin(), kept.end(), mode++) == kept.end();
        });
    }
    QStringList notes = gf::calculix::extrapolationNotes(results) + cavityNotes + modeNotes;
    // Heat over time: its table, and whether the mesh kept up with it.
    const gf::core::TimeTable warming = gf::calculix::heatOverTime(results, setup, solve.mesh);
    if (const QString beyond = gf::calculix::heatBeyondItsBounds(warming, setup); !beyond.isEmpty())
        notes << beyond;
    // Shaken: its table, and the natural frequencies it is made of.
    const bool swings = setup.steps.back().kind == gf::core::kResponseOverTime;
    gf::core::TimeTable shaken = swings ? gf::calculix::swingTable(results, setup) : gf::calculix::responseTable(results, setup);
    {
        QString leftOut;
        const gf::core::TimeTable held = gf::calculix::supportForces(setup, solve.mesh, results, &leftOut);
        for (qsizetype c = shaken.heads.isEmpty() ? 0 : 1; c < held.heads.size(); ++c) {
            shaken.heads << held.heads[c];
            shaken.columns.push_back(held.columns[size_t(c)]);
        }
        if (!leftOut.isEmpty())
            notes << leftOut;
        if (const std::vector<double> felt = gf::calculix::largestAccelerations(results, setup); !swings && !felt.empty() && felt.size() == shaken.rows()) {
            shaken.heads << "largest acceleration g";
            shaken.columns.push_back(felt);
        }
    }
    // Shaken at random: one more time point, what all the frequencies come to together.
    const std::optional<gf::calculix::RandomSizes> random = gf::calculix::addRandom(results, setup);
    std::vector<double> natural;
    if (gf::core::ofModes(setup.steps.back())) {
        QString why;
        natural = gf::calculix::naturalFrequencies(QString::fromLatin1(readAll(work.filePath("job.dat"))), &why);
        if (!why.isEmpty())
            notes << "the natural frequencies are not told: job.dat: " + why;
        if (setup.supports.empty() && setup.steps.back().supports.empty() && (setup.steps.back().response || swings))
            notes << QString("nothing holds the part: it moves as a whole besides swinging, and the movements told are both together%1; up to "
                             "six of the modes, those near 0 Hz, are that")
                         .arg(swings ? "" : ", the largest at the lowest frequency");
        if (!setup.contacts.empty())
            notes << "the faces that touch at the end of the loads before the shaking are taken to stay so, and the others to stay apart: "
                     "right for a swing too small to part them";
        if (aboutLoaded)
            notes << "the loads before the shaking change how it swings; what is told is the swing alone, and the movement and stress "
                     "they give the part come on top of it";
        notes << (swings ? gf::calculix::swingNotes(natural, shaken, setup.steps.back())
                         : gf::calculix::responseNotes(natural, setup.steps.back()));
        notes << gf::calculix::dampingNotes(natural, setup.steps.back());
    }
    gf::core::TimeTable struck;
    if (impact) {
        const std::vector<gf::calculix::ImpactRow> rows = gf::calculix::impactRows(QString::fromLatin1(readAll(work.filePath("job.dat"))), setup);
        gf::calculix::markTorn(results, setup, solve.mesh, rows);
        struck = gf::calculix::impactTable(results, setup, solve.mesh, rows);
    }
    notes << gf::calculix::tearingNotes(results, setup);
    notes << gf::calculix::foamNotes(setup, solve.mesh, results);
    QJsonObject hit = gf::calculix::impactReport(struck, results, setup, solve.mesh);
    notes << gf::calculix::impactNotes(hit, struck, setup);
    if (impact)
        if (const QString loose = gf::calculix::looseNodes(readAll(work.filePath("ccx.log"))); !loose.isEmpty())
            notes << loose;
    notes << gf::calculix::factorNotes(results, setup, !version.captured(1).isEmpty());
    notes << gf::calculix::buckledNotes(QString::fromLatin1(readAll(work.filePath("job.dat"))), setup);
    QJsonArray bolted;
    if (!bolts.empty()) {
        QString why;
        bolted = gf::calculix::boltReport(setup, bolts, gf::calculix::boltStates(QString::fromLatin1(readAll(work.filePath("job.dat"))), bolts, &why));
        if (!why.isEmpty())
            notes << "what the bolts pull with is not told: job.dat: " + why;
        notes << gf::calculix::boltNotes(setup, bolts, bolted);
    }
    QString untold;
    const QJsonArray resting = aboutLoaded ? QJsonArray() : gf::calculix::elasticReport(setup, solve.mesh, results, &untold);
    if (!untold.isEmpty())
        notes << "what the elastic supports carry is not told: " + untold;
    notes << gf::calculix::elasticNotes(resting, setup.units);
    notes << overLimits;
    if (!layersUntold.isEmpty())
        notes << "the stress by layer is not told: " + layersUntold;
    const QStringList beware = notes;  // the rest only says how to read what is there
    notes << gf::calculix::readingNotes(results, setup);
    if (!ofTheAxes.isEmpty())
        notes << ofTheAxes;
    notes << ofTheLayers;
    for (const QString &line : ofTheLimits)
        if (!overLimits.contains(line))
            notes << line;
    // What nobody said and the solve took all the same.
    for (const auto &[group, material] : setup.assign)
        if (const gf::core::Material *m = setup.material(material); m && gf::core::byDirection(*m) && !setup.orientations.count(group) && setup.steps.front().kind != "heat")
            if (const auto from = setup.mapped.find(group); from == setup.mapped.end() || (from->second.x.isEmpty() && from->second.y.isEmpty()))
                notes << QString("%1 has values by direction, and the study does not say how it is turned in %2: its X, Y and Z were taken as the model's").arg(material, group);
    for (const auto &[group, material] : setup.assign)
        if (const gf::core::Material *m = setup.material(material); m && !m->byDensity.empty())
            if (const auto from = setup.mapped.find(group); from == setup.mapped.end() || from->second.density.isEmpty())
                notes << QString("%1 has a table against density, and no file gives %2 a density place by place: its own stiffness was taken there").arg(material, group);
    for (const QString &note : notes)
        results.provenance << "note: " + note;
    if (!setup.quickLook.isEmpty())
        results.provenance.prepend(gf::core::quickLookWords(setup.quickLook));
    results.provenance << gf::core::unitsLine(gf::core::unitsName(setup.units));
    results.provenance << QString("toolkit: gf-calculix (%1 %2, build %3)")
                              .arg(gf::core::applicationName(), gf::core::applicationVersion(),
                                   gf::core::applicationBuild());
    if (cancelled)
        return stoppedAfterCcx("its results read but not written");
    const QString out = job.filePath("results/results.vtkhdf");
    const qsizetype points = qsizetype(results.points.size());
    say({{"type", "log"},
         {"level", "info"},
         {"text", QString("writing the results for ParaView: %1 time point%2").arg(points).arg(points == 1 ? "" : "s")}});
    if (!gf::core::writeVtkHdf(results, out, &error))
        return refuse(error, 1);
    QJsonArray provenance;
    for (const QString &line : results.provenance)
        provenance.append(line);
    QJsonArray times;  // also in the .vtkhdf; listed here for readers that drop a single one
    QJsonArray names;  // what each is, where its time does not say (buckling modes)
    bool anyName = false;
    for (const gf::core::TimePoint &t : results.points) {
        times.append(t.time);
        names.append(t.name);
        anyName = anyName || !t.name.isEmpty();
    }
    QJsonObject report{{"format", "gridforge-results"},
                             {"version", "1.0"},
                             {"toolkit", "calculix"},
                             {"toolkit_version", gf::core::applicationVersion()},
                             {"solver", version.hasMatch() ? version.captured(0) : QString("CalculiX (version not said)")},
                             {"trust", "solved"},
                             {"units", gf::core::unitsName(setup.units)},
                             {"files", QJsonArray{"results/results.vtkhdf"}},
                             {"deck", "work/job.inp"},
                             {"time points", times},
                             {"notes", QJsonArray::fromStringList(notes)},
                             {"warnings", QJsonArray::fromStringList(beware)},
                             {"provenance", provenance}};
    if (anyName)
        report["time point names"] = names;
    if (!setup.quickLook.isEmpty())
        report["quick look"] = setup.quickLook;
    if (!layered.isEmpty())
        report["film"] = layered;
    if (!bolted.isEmpty()) {
        report["bolts"] = bolted;
        for (const QString &line : gf::calculix::boltWords(bolted, setup.units))
            say({{"type", "log"}, {"level", "info"}, {"text", line}});
    }
    if (!resting.isEmpty()) {
        report["elastic supports"] = resting;
        for (const QString &line : gf::calculix::elasticWords(resting))
            say({{"type", "log"}, {"level", "info"}, {"text", line}});
    }
    // Natural frequencies: how much of the mass each mode moves.
    std::vector<std::array<double, 3>> masses;
    if (setup.steps.back().kind == "frequency") {
        const auto each = gf::calculix::modeMasses(QString::fromLatin1(readAll(work.filePath("job.dat"))));
        QJsonArray modes;
        for (size_t k : kept) {
            QJsonObject mode{{"mode", int(k) + 1}, {"frequency", hertz[k]}};
            if (each.size() == hertz.size()) {
                masses.push_back(each[k]);
                mode["share of mass"] = QJsonObject{{"x", each[k][0]}, {"y", each[k][1]}, {"z", each[k][2]}};
            }
            modes.append(mode);
        }
        if (!modes.isEmpty())
            report["modes"] = modes;
    }
    // What each face held at a temperature gives the part, or takes.
    const std::vector<gf::calculix::HeldHeat> held =
        gf::calculix::heatThroughHeld(results, setup, solve.mesh);
    QStringList said;
    const std::vector<gf::calculix::CavityHeat> passed = gf::calculix::heatFromCavities(results, setup, solve.mesh);
    const std::vector<gf::calculix::ContactHeat> crossed = gf::calculix::heatAcrossContacts(results, setup, solve.mesh);
    if (!held.empty() || !passed.empty() || !crossed.empty() || warming.rows() > 0) {
        QJsonArray faces;
        for (const gf::calculix::HeldHeat &h : held)
            faces.append(QJsonObject{{"group", h.group}, {"temperature", h.temperature}, {"heat in", h.flow}});
        QJsonArray among;
        for (const gf::calculix::CavityHeat &h : passed)
            among.append(QJsonObject{{"group", h.group}, {"cavity", h.cavity}, {"heat in", h.flow}});
        QJsonArray contacts;
        for (const gf::calculix::ContactHeat &h : crossed)
            contacts.append(QJsonObject{{"from", h.dependent}, {"to", h.independent}, {"heat", h.flow}, {"difference K", h.difference},
                                        {"across", h.opposite}, {"widest gap", h.widest}});
        report["heat"] = QJsonObject{
            {"held", faces}, {"cavities", among}, {"contacts", contacts}, {"unit", setup.units == gf::core::Units::MetreNewtonSecond ? "W" : "mW"}};
    }
    if (warming.rows() > 0) {
        if (!writeText(job.filePath("results/over-time.csv"), gf::core::timeTableText(warming)))
            return refuse("cannot write " + job.filePath("results/over-time.csv"), 1);
        // The largest and the least of each, among the times kept, and when.
        QJsonArray extremes;
        for (qsizetype c = 1; c < warming.heads.size(); ++c) {
            const std::vector<double> &v = warming.columns[size_t(c)];
            const auto [least, most] = std::minmax_element(v.begin(), v.end());
            auto when = [&](auto it) { return warming.columns[0][size_t(it - v.begin())]; };
            const QString quantity = warming.heads[c].section(' ', 0, -2), unit = warming.heads[c].section(' ', -1);
            extremes.append(QJsonObject{{"quantity", quantity}, {"unit", unit}, {"least", *least},
                                        {"least at", when(least)}, {"most", *most}, {"most at", when(most)},
                                        {"at the end", v.back()}});
            if (quantity.startsWith("largest "))
                said << QString("%1: %2 %3, at %4 s (of the times kept)").arg(quantity).arg(*most, 0, 'g', 6).arg(unit).arg(when(most));
            else if (quantity == "average")
                said << QString::fromUtf8("on average %1 \u00b0C at its end, %2 s")
                            .arg(gf::core::toCelsius(v.back()), 0, 'g', 6)
                            .arg(warming.columns[0].back());
        }
        QJsonObject heat = report["heat"].toObject();
        heat["over time"] = QJsonObject{{"duration", warming.columns[0].back()},
                                        {"steps", increments},
                                        {"started from", over->fromSteady ? "the steady state of its first moment" : "its start temperature"},
                                        {"extremes", extremes},
                                        {"table", "results/over-time.csv"}};
        report["heat"] = heat;
    }
    if (struck.rows() > 0) {
        if (!writeText(job.filePath("results/over-time.csv"), gf::core::timeTableText(struck)))
            return refuse("cannot write " + job.filePath("results/over-time.csv"), 1);
        hit["table"] = "results/over-time.csv";
        report["impact"] = hit;
        said << gf::calculix::impactWords(hit, setup.units);
    }
    if (shaken.rows() > 0) {
        const QString table = swings ? "results/over-time.csv" : "results/over-frequency.csv";
        if (!writeText(job.filePath(table), gf::core::timeTableText(shaken)))
            return refuse("cannot write " + job.filePath(table), 1);
        const gf::core::ResponseRange r = setup.steps.back().response.value_or(gf::core::ResponseRange{});
        QStringList within;
        QJsonArray rings;
        for (double f : natural) {
            rings.append(f);
            if (f >= r.from && f <= r.to)
                within << QString::number(f, 'g', 6);
        }
        if (!natural.empty() && swings)
            said << QString("made of %1 modes, from %2 to %3 Hz").arg(natural.size()).arg(natural.front(), 0, 'g', 6).arg(natural.back(), 0, 'g', 6);
        else if (!natural.empty())
            said << (within.isEmpty() ? QString("no natural frequency from %1 to %2 Hz; the nearest found are listed in results.json")
                                            .arg(r.from).arg(r.to)
                                      : QString("natural frequencies from %1 to %2 Hz: %3 Hz").arg(r.from).arg(r.to).arg(within.join(", ")));
        QJsonArray peaks;
        for (qsizetype c = 1; c < shaken.heads.size(); ++c) {
            const int at = gf::core::largestRow(shaken, int(c));
            if (at < 0)
                continue;
            const QString quantity = shaken.heads[c].section(' ', 0, -2), unit = shaken.heads[c].section(' ', -1);
            const double most = shaken.columns[size_t(c)][size_t(at)], f = shaken.columns[0][size_t(at)];
            peaks.append(QJsonObject{{"quantity", quantity}, {"unit", unit}, {"most", most}, {"at", f}});
            said << QString(swings ? "%1: %2 %3, at %4 s (of the times kept)" : "%1 in a cycle: %2 %3, at %4 Hz")
                        .arg(quantity).arg(most, 0, 'g', 6).arg(unit).arg(f, 0, 'g', 6);
        }
        report["response"] = QJsonObject{{"from", r.from}, {"to", r.to}, {"damping", r.damping}, {"natural frequencies", rings},
                                         {"peaks", peaks}, {"table", table}};
        if (swings) {
            const gf::core::FittedSteps fitted = gf::core::fittedSteps(*over);
            report["response"] = QJsonObject{{"over time", QJsonObject{{"duration", over->duration}, {"time step", fitted.length}, {"keep every", over->keepEvery}}},
                                             {"damping", *setup.steps.back().damping}, {"natural frequencies", rings}, {"peaks", peaks}, {"table", table}};
        }
        if (random) {
            const bool mm = setup.units == gf::core::Units::MillimetreNewtonSecond;
            const QString length = mm ? "mm" : "m", stress = mm ? "MPa" : "Pa";
            QJsonObject with = report["response"].toObject(), sizes{{"floor g", random->floor}, {"acceleration g", random->acceleration},
                                                                   {"displacement " + length, random->displacement}, {"von Mises stress " + stress, random->vonMises}};
            with["random, 1 sigma"] = sizes;
            report["response"] = with;
            said << QString("shaken at random, 1 sigma: %1 g on the floor; at the most %2 g, %3 %4 and %5 %6 in the part")
                        .arg(random->floor, 0, 'g', 4).arg(random->acceleration, 0, 'g', 4).arg(random->displacement, 0, 'g', 4).arg(length)
                        .arg(random->vonMises, 0, 'g', 4).arg(stress);
        }
        if (const auto &law = setup.steps.back().dampingLaw) {
            QJsonObject with = report["response"].toObject();
            with["damping"] = QJsonObject{{"mass", law->mass}, {"stiffness", law->stiffness}};
            report["response"] = with;
        }
        if (const auto &own = setup.steps.back().dampingByMode; !own.empty()) {
            QJsonArray rows;
            for (const auto &[mode, z] : own)
                rows.append(QJsonArray{mode, z});
            QJsonObject with = report["response"].toObject();
            with["damping by mode"] = rows;
            report["response"] = with;
        }
    }
    if (!writeText(job.filePath("results/results.json"), QJsonDocument(report).toJson()))
        return refuse("cannot write " + job.filePath("results/results.json"), 1);
    if (cancelled)
        return stoppedAfterCcx("its results written but not offered");
    // The table of natural frequencies, a line a mode, the lowest first.
    size_t mode = 0;
    for (const gf::core::TimePoint &t : results.points)
        if (t.name.startsWith("mode ")) {
            say({{"type", "log"}, {"level", "info"},
                 {"text", mode < masses.size() ? t.name + ": " + gf::calculix::modeWords(masses[mode]) : t.name}});
            ++mode;
        }
    if (masses.size() > 1)
        say({{"type", "log"}, {"level", "info"}, {"text", gf::calculix::modesTogether(masses)}});
    for (const gf::calculix::HeldHeat &h : held)
        say({{"type", "log"}, {"level", "info"},
             {"text", (warming.rows() > 0 ? QString("at %1 s: ").arg(warming.columns[0].back()) : QString())
                          + gf::calculix::heldHeatWords(h, setup.units)}});
    for (const gf::calculix::CavityHeat &h : passed)
        say({{"type", "log"}, {"level", "info"},
             {"text", (warming.rows() > 0 ? QString("at %1 s: ").arg(warming.columns[0].back()) : QString())
                          + gf::calculix::cavityHeatWords(h, setup.units)}});
    for (const gf::calculix::ContactHeat &h : crossed)
        say({{"type", "log"}, {"level", h.opposite > 0 ? "info" : "warning"},
             {"text", (warming.rows() > 0 ? QString("at %1 s: ").arg(warming.columns[0].back()) : QString())
                          + gf::calculix::contactHeatWords(h, setup.units)}});
    for (const QString &s : said)
        say({{"type", "log"}, {"level", "info"}, {"text", s}});
    for (const QString &note : notes)
        say({{"type", "log"}, {"level", beware.contains(note) ? "warning" : "info"}, {"text", note}});
    say({{"type", "file"}, {"path", "results/results.vtkhdf"}});
    return 0;
}
