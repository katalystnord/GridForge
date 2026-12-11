#include "cli/StudyRunner.h"

#include "core/Job.h"
#include "core/MaterialCard.h"
#include "core/MeshRun.h"
#include "core/Setup.h"
#include "core/StudyLengths.h"
#include "core/TestCurve.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimer>

#include <vtkUnstructuredGrid.h>

namespace gf::cli {

using namespace gf::core;

StudyRunner::StudyRunner(const Study &study, const RunOptions &options, QObject *parent)
    : QObject(parent), m_study(study), m_options(options), m_toolkits(findToolkits(options.toolkitFolders)),
      m_hashes(study.folder)
{
}

StudyRunner::~StudyRunner()
{
    for (auto &[id, r] : m_running) {
        if (r->worker) {
            r->worker->disconnect(this);
            r->worker->kill();
            r->worker->waitForFinished(2000);
        }
        if (r->job)
            r->job->disconnect(this);
    }
    m_hashes.save(nullptr);
}

void StudyRunner::start()
{
    QTimer::singleShot(0, this, &StudyRunner::next);
}

void StudyRunner::stop()
{
    if (m_stopping)
        return;
    m_stopping = true;
    for (auto &[id, r] : m_running) {
        say(r.get(), id, "stopping");
        if (r->job)
            r->job->stop();
        if (r->worker)
            r->worker->terminate();
    }
    QTimer::singleShot(0, this, &StudyRunner::next);
}

void StudyRunner::say(Run *run, const QString &id, const QString &text, bool problem)
{
    if (run)
        run->log << text;
    emit said(problem ? QString("gf-study: %1: %2").arg(id, text) : QString("%1: %2").arg(id, text), problem);
}

void StudyRunner::next()
{
    if (m_over || m_inNext)
        return;
    m_inNext = true;
    // Every step that may start, in the file's order; a step that ends at
    // once (an input, one up to date) may make others ready.
    for (bool again = true; again && !m_stopping;) {
        again = false;
        for (const StudyStep *s : readySteps(m_study, m_done, m_started)) {
            const bool program = s->kind == "mesh" || s->kind == "solve" || s->kind == "derive";
            if (program && static_cast<int>(m_running.size()) >= std::max(1, m_options.jobs))
                continue;  // waits for a place; an input or comparison need none
            if (begin(*s))
                again = true;
        }
    }
    m_inNext = false;
    if (!m_running.empty())
        return;
    // Nothing runs, nothing more can start: the end.
    m_over = true;
    for (const StudyStep &s : m_study.steps)
        if (!m_started.contains(s.id)) {
            QStringList why;
            for (const QString &f : m_failed)
                if (stepsAfter(m_study, f).contains(s.id))
                    why << f;
            emit said(QString("%1: not run: %2").arg(s.id, m_stopping ? QString("stopped before it began")
                                                                      : "it takes from " + why.join(", ")
                                                                            + ", which did not run to its end"),
                      false);
        }
    QString error;
    if (!m_hashes.save(&error))
        emit said("gf-study: " + error, true);
    const int code = m_stopping ? 3 : (m_failed.isEmpty() && !m_fault ? 0 : 1);
    QTimer::singleShot(0, this, [this, code] { emit finished(code); });
}

bool StudyRunner::begin(const StudyStep &step)
{
    m_started.insert(step.id);
    if (step.kind == "input") {
        say(nullptr, step.id, step.file);
        m_done.insert(step.id);
        return true;
    }
    auto run = std::make_unique<Run>();
    Run &r = *run;
    r.step = &step;
    r.clock.start();

    // Who does it, as the fingerprint keeps it, and whether it repeats.
    QJsonObject who = gridforgeWho();
    r.repeatable = true;
    r.who = "GridForge";
    const Toolkit *toolkit = nullptr;
    QString kind = step.parameters["kind"].toString();
    if (step.kind == "mesh" && step.by == "gridforge") {
        who = gf::mesh::mesherWho();
        r.who = "GridForge's mesher";
    } else if (step.kind != "compare") {
        toolkit = m_toolkits.find(step.by);
        const QString stage = step.kind;
        const ToolkitStage *offered = nullptr;
        // The stage found in the toolkit's own list (offered points into it).
        if (toolkit)
            for (const ToolkitStage &st : toolkit->stages)
                if (st.stage == stage && (kind.isEmpty() || st.kinds.contains(kind)) && !offered)
                    offered = &st;
        if (!toolkit || !offered) {
            QStringList found;
            for (const Toolkit &t : m_toolkits.toolkits)
                found << t.id;
            failed(nullptr, step.id,
                   !toolkit ? QString("no toolkit \"%1\" (found: %2)").arg(step.by, found.join(", "))
                            : QString("%1 has no %2 stage%3").arg(toolkit->name, stage,
                                                                 kind.isEmpty() ? QString() : " for " + kind));
            return true;
        }
        if (kind.isEmpty())
            kind = step.kind == "solve" ? QString("structural.static") : offered->kinds.value(0);
        who = toolkitWho(*toolkit);
        r.repeatable = offered->repeatable;
        r.who = toolkit->name;
    }

    QString why;
    r.fingerprint = fingerprint(m_study, step, who, &why, &m_hashes);
    if (r.fingerprint.isEmpty()) {
        failed(nullptr, step.id, why);
        return true;
    }
    QString note;
    const bool outdated = outOfDate(m_study, step, r.fingerprint, &note);
    const RunRecord last = latestRun(m_study, step.id);
    if (!outdated && !m_options.again.contains(step.id)) {
        say(nullptr, step.id, QString("up to date (run %1%2)").arg(last.run).arg(note.isEmpty() ? "" : "; " + note));
        m_done.insert(step.id);
        return true;
    }
    if (!outdated)
        r.before = last;  // run again from the same fingerprint: checked against it

    // What it takes from a step that does not repeat is said (2.3).
    for (const auto &[name, links] : step.inputs)
        for (const QString &link : links) {
            const RunRecord from = latestRun(m_study, link.section('.', 0, 0));
            if (from.run && from.json["repeatable"].isBool() && !from.json["repeatable"].toBool())
                say(&r, step.id,
                    QString("takes %1 from run %2 of %3, which does not repeat itself byte for byte")
                        .arg(link)
                        .arg(from.run)
                        .arg(link.section('.', 0, 0)));
        }

    if (step.kind == "compare") {
        runCompare(r);
        return true;
    }
    r.folder = nextRunFolder(m_study, step.id);
    r.run = QDir(r.folder).dirName().toInt();
    if (!QFileInfo(r.folder).isDir()) {
        failed(nullptr, step.id, "cannot make " + r.folder);
        return true;
    }
    const QString id = step.id;
    Run *placed = run.get();
    m_running[id] = std::move(run);
    bool started = false;
    if (step.kind == "mesh")
        started = startMesh(*placed, &why);
    else if (step.kind == "solve")
        started = startSolve(*placed, *toolkit, &why);
    else
        started = startDerive(*placed, *toolkit, kind, &why);
    if (!started) {
        failed(placed, id, why);
        return true;
    }
    return false;
}

bool StudyRunner::startMesh(Run &r, QString *why)
{
    const StudyStep &step = *r.step;
    const QString geometry =
        linkedFile(m_study, step.inputs.count("geometry") ? step.inputs.at("geometry").value(0) : QString(), why);
    if (geometry.isEmpty()) {
        if (why->isEmpty())
            *why = "no geometry";
        return false;
    }
    QJsonObject given = step.parameters;
    if (step.inputs.count("sizeFrom"))
        given["sizeFrom"] = linkedFile(m_study, step.inputs.at("sizeFrom").value(0), why);
    QString error;
    QJsonObject recipe = meshParameters(given, m_study.setup, &error);
    if (!error.isEmpty()) {
        *why = error;
        return false;
    }
    if (step.by != "gridforge")
        recipe["toolkit"] = step.by;
    say(&r, step.id,
        QString("run %1, meshing %2%3...")
            .arg(r.run)
            .arg(QFileInfo(geometry).fileName(), step.by == "gridforge" ? QString() : " with " + r.who));
    r.worker = new QProcess(this);
    r.worker->setProcessChannelMode(QProcess::SeparateChannels);
    const QString id = step.id;
    connect(r.worker, &QProcess::finished, this, [this, id](int code, QProcess::ExitStatus status) {
        Run &r = *m_running.at(id);
        const QString err = QString::fromLocal8Bit(r.worker->readAllStandardError()).trimmed();
        r.worker->deleteLater();
        r.worker = nullptr;
        if (m_stopping) {
            failed(&r, id, "stopped");
            return;
        }
        QString error;
        const ResultsSeries mesh = status == QProcess::NormalExit && code == 0
                                       ? readMeshFile(QDir(r.folder).filePath("mesh.vtu"), &error)
                                       : ResultsSeries{};
        if (mesh.points.empty()) {
            QString reason = err.section('\n', -1).remove(QRegularExpression("^gf-study: "));
            if (status != QProcess::NormalExit)
                reason = "the mesher crashed";
            failed(&r, id, reason.isEmpty() ? error : reason);
            return;
        }
        vtkUnstructuredGrid *grid = mesh.points.front().grid;
        say(&r, id,
            QString("run %1 made %2, %3 nodes (%4 s)")
                .arg(r.run)
                .arg(gf::mesh::elementsInWords(grid))
                .arg(grid->GetNumberOfPoints())
                .arg(r.clock.elapsed() / 1000.0, 0, 'f', 1));
        for (const QString &line : mesh.provenance)
            if (line.startsWith("sizes from results") || line.startsWith("wall layers"))
                say(nullptr, id, "  " + line);
        made(r, {{"mesh", "mesh.vtu"}}, "mesh.log");
    });
    r.worker->start(m_options.worker, {"mesh-worker", geometry, "--recipe",
                                       QString::fromUtf8(QJsonDocument(recipe).toJson(QJsonDocument::Compact)), "-o",
                                       QDir(r.folder).filePath("mesh.vtu")});
    return true;
}

bool StudyRunner::startSolve(Run &r, const Toolkit &toolkit, QString *why)
{
    const StudyStep &step = *r.step;
    const QString meshFile =
        linkedFile(m_study, step.inputs.count("mesh") ? step.inputs.at("mesh").value(0) : QString(), why);
    if (meshFile.isEmpty()) {
        if (why->isEmpty())
            *why = "no mesh";
        return false;
    }
    QString error;
    ResultsSeries mesh = readMeshFile(meshFile, &error);
    Setup setup = m_study.setup;
    if (error.isEmpty()) {
        toStudyLengths(mesh, setup.units);
        gf::mesh::addGroupSets(mesh, setup, &error);
    }
    if (error.isEmpty())
        fillFromCards(setup, m_study.folder, &error);
    const QString kind = step.parameters["kind"].toString("structural.static");
    if (error.isEmpty())
        writeSolveJob(r.folder, kind, setup, m_study.setupJson, m_study.folder, mesh, &error);
    if (!error.isEmpty()) {
        *why = error;
        return false;
    }
    say(&r, step.id,
        QString("run %1, solving with %2 (%3 nodes, %4 elements)")
            .arg(r.run)
            .arg(toolkit.name)
            .arg(mesh.points.front().grid->GetNumberOfPoints())
            .arg(mesh.points.front().grid->GetNumberOfCells()));
    return startJob(r, toolkit, why);
}

bool StudyRunner::startDerive(Run &r, const Toolkit &toolkit, const QString &kind, QString *why)
{
    const StudyStep &step = *r.step;
    std::map<QString, std::vector<std::pair<QString, QString>>> inputs;
    for (const auto &[name, links] : step.inputs)
        for (const QString &link : links) {
            const QString file = linkedFile(m_study, link, why);
            if (file.isEmpty())
                return false;
            inputs[name].push_back({link, file});
        }
    QString error;
    if (!writeDeriveJob(r.folder, kind, step.parameters, inputs, &error)) {
        *why = error;
        return false;
    }
    say(&r, step.id, QString("run %1, deriving with %2 (%3)").arg(r.run).arg(toolkit.name, kind));
    return startJob(r, toolkit, why);
}

bool StudyRunner::startJob(Run &r, const Toolkit &toolkit, QString *why)
{
    if (const Availability a = availability(toolkit); !a.ready) {
        *why = QString("%1 cannot run here: not found: %2").arg(toolkit.name, a.missing.join(", "));
        return false;
    }
    r.job = std::make_unique<JobRunner>();
    const QString id = r.step->id, name = toolkit.name;
    connect(r.job.get(), &JobRunner::line, this, [this, id](const ProtocolLine &l) {
        Run *r = m_running.count(id) ? m_running.at(id).get() : nullptr;
        using Type = ProtocolLine::Type;
        if (l.type == Type::Progress)
            say(r, id, QString("  %1%  %2").arg(100 * l.fraction, 3, 'f', 0).arg(l.text));
        else if (l.type == Type::Metric) {
            const QString text = QString("        %1: %2 (%3)").arg(l.name).arg(l.value).arg(l.text);
            if (m_options.verbose)
                say(r, id, text);
            else if (r)
                r->log << text;
        } else if (l.type == Type::Log)
            say(r, id, QString("  %1: %2").arg(l.level, l.text));
        else if (l.type == Type::Other)
            say(r, id, "  " + l.text);
    });
    connect(r.job.get(), &JobRunner::finished, this, [this, id, name](int exit, const QString &results, bool) {
        Run &r = *m_running.at(id);
        if (exit == 3 || m_stopping) {
            failed(&r, id, QString("%1 stopped; its files are kept in %2").arg(name, r.folder));
            return;
        }
        if (exit != 0 || results.isEmpty()) {
            failed(&r, id, QString("%1 stopped with exit code %2 (see %3)").arg(name).arg(exit).arg(r.folder));
            return;
        }
        const QString relative = QDir(r.folder).relativeFilePath(QFileInfo(results).absoluteFilePath());
        if (relative.startsWith("..")) {
            failed(&r, id, QString("the results came back as %1, outside the run's folder").arg(results));
            return;
        }
        if (r.step->kind == "solve" && relative != outputFile("solve", "results")) {
            failed(&r, id, QString("the results came back as %1, not as %2").arg(relative, outputFile("solve", "results")));
            return;
        }
        QFile reportFile(QDir(r.folder).filePath("results/results.json"));
        const QJsonObject report = reportFile.open(QIODevice::ReadOnly)
                                       ? QJsonDocument::fromJson(reportFile.readAll()).object()
                                       : QJsonObject();
        say(&r, id,
            QString("run %1 made %2 (%3%4)")
                .arg(r.run)
                .arg(QDir(m_study.folder).relativeFilePath(QFileInfo(results).absoluteFilePath()))
                .arg(report["trust"].toString("trust not said"),
                     report.contains("solver") ? " by " + report["solver"].toString() : QString()));
        made(r, {{"results", relative}});
    });
    return r.job->start(toolkit, r.folder, why);
}

void StudyRunner::runCompare(Run &r)
{
    const StudyStep &step = *r.step;
    const QString solveId = step.inputs.at("results").value(0).section('.', 0, 0);
    const RunRecord solved = latestRun(m_study, solveId);
    QString error;
    const ComparisonRun done = runComparison(m_study, step, solved.output("results"), solved.run, &error);
    if (!error.isEmpty()) {
        failed(nullptr, step.id, error);
        return;
    }
    r.folder = QFileInfo(done.csv).absolutePath();
    r.run = solved.run;
    say(&r, step.id, QString("%1 run %2 against the test: %3").arg(solveId).arg(solved.run).arg(done.words));
    made(r, {{"comparison", QFileInfo(done.csv).fileName()}});
}

void StudyRunner::made(Run &r, const std::map<QString, QString> &outputs, const QString &log)
{
    const QString id = r.step->id;
    QJsonObject extra{{"repeatable", r.repeatable}};
    // What was said for it, kept in its folder; a mesh's log is the
    // mesher's own (mesh.log, by the mesh worker).
    if (log == "log.txt") {
        QSaveFile f(QDir(r.folder).filePath(log));
        if (f.open(QIODevice::WriteOnly)) {
            f.write((r.log.join('\n') + '\n').toUtf8());
            f.commit();
        }
    }
    if (QFileInfo(QDir(r.folder).filePath(log)).isFile())
        extra["log"] = log;
    // Run again from the same fingerprint (2.3): a repeatable step makes
    // the same bytes, or that is a fault.
    if (r.before.run) {
        QStringList differ;
        const QJsonObject was = r.before.json["outputs"].toObject();
        for (const auto &[name, file] : outputs)
            if (m_hashes.again(QDir(r.folder).filePath(file)) != was[name].toObject()["sha256"].toString())
                differ << file;
        extra["repeated"] = QJsonObject{{"run", r.before.run}, {"same", differ.isEmpty()}};
        if (!r.repeatable)
            say(nullptr, id,
                QString("run %1 again from run %2's fingerprint; %3 does not say it repeats itself, so its outputs "
                        "are not held to run %2's")
                    .arg(r.run)
                    .arg(r.before.run)
                    .arg(r.who));
        else if (differ.isEmpty())
            say(nullptr, id,
                QString("run %1 made the same bytes as run %2 from the same fingerprint (repeatable, checked)")
                    .arg(r.run)
                    .arg(r.before.run));
        else {
            m_fault = true;
            say(nullptr, id,
                QString("run %1 is not what run %2 made from the same fingerprint (%3 differ), and %4 is to repeat "
                        "itself byte for byte (study spec 2.3); run %1 is kept, and the steps after go on from run %2")
                    .arg(r.run)
                    .arg(r.before.run)
                    .arg(differ.join(", "), r.who),
                true);
        }
    }
    QString error;
    if (!writeRunRecord(r.folder, *r.step, r.fingerprint, outputs, r.clock.elapsed() / 1000.0, &error, &m_hashes,
                        extra)) {
        failed(&r, id, error);
        return;
    }
    m_done.insert(id);
    ended(id);
}

void StudyRunner::failed(Run *r, const QString &id, const QString &why)
{
    say(r, id, why, true);
    if (r && !r->folder.isEmpty() && QFileInfo(r->folder).isDir()) {
        // The run's folder kept, without a record, with what was said.
        QSaveFile f(QDir(r->folder).filePath("log.txt"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write((r->log.join('\n') + '\n').toUtf8());
            f.commit();
        }
    }
    if (!m_stopping || why != "stopped")
        m_failed.insert(id);
    ended(id);
}

void StudyRunner::ended(const QString &id)
{
    if (auto it = m_running.find(id); it != m_running.end()) {
        // Let go once its own signal has returned.
        std::unique_ptr<Run> gone = std::move(it->second);
        m_running.erase(it);
        if (gone->job)
            gone->job.release()->deleteLater();
    }
    QTimer::singleShot(0, this, &StudyRunner::next);
}

} // namespace gf::cli
