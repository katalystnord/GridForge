#pragma once

// gf-study run (study spec 2.2): a study's steps run as they become ready,
// each in steps/<id>/runs/<n>/ with its run record. Steps on separate
// branches run at the same time, as many at once as `jobs` allows: a mesh
// by the mesh worker (gf-study mesh-worker, a process of its own), a solve
// or a derive by its toolkit through the toolkit door, a comparison in
// place. A step whose fingerprint is its latest record's is up to date and
// left, unless asked to run again (`again`): then a repeatable step's new
// outputs must be its last run's bytes (2.3), and a difference is a fault.
// Every line is said with the step's id before it; each run keeps what was
// said for it in its folder (log.txt, or the mesher's mesh.log).

#include "core/JobRunner.h"
#include "core/Study.h"
#include "core/StudyRun.h"
#include "core/Toolkit.h"

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QStringList>

#include <map>
#include <memory>

namespace gf::cli {

struct RunOptions {
    int jobs = 2;          // steps that run a program, at once at most
    QStringList again;     // steps run again though up to date
    QString worker;        // this program, for gf-study mesh-worker
    QStringList toolkitFolders;
    bool verbose = false;  // a toolkit's metrics said too
};

class StudyRunner : public QObject
{
    Q_OBJECT
public:
    StudyRunner(const gf::core::Study &study, const RunOptions &options, QObject *parent = nullptr);
    ~StudyRunner() override;

    void start();
    // Every running step asked to stop (a toolkit as toolkits spec 5 says,
    // a mesher ended); no step started after. finished(3) when all ended.
    void stop();

signals:
    // A line for the terminal, the step's id first; a problem is said on
    // standard error.
    void said(const QString &line, bool problem);
    // 0: every step made or up to date; 1: a step failed, or a repeatable
    // step did not repeat; 3: stopped.
    void finished(int code);

private:
    struct Run {
        const gf::core::StudyStep *step = nullptr;
        QString folder;
        int run = 0;
        QJsonObject fingerprint;
        gf::core::RunRecord before;  // run again from the same fingerprint (--again): its last run
        bool repeatable = false;
        QString who;                 // in words, for the repeat check's fault
        QElapsedTimer clock;
        QStringList log;
        std::unique_ptr<gf::core::JobRunner> job;
        QProcess *worker = nullptr;
    };

    void next();
    // Starts a step; true when it ended at once (an input, a comparison,
    // a step up to date, or a fault before anything ran).
    bool begin(const gf::core::StudyStep &step);
    void say(Run *run, const QString &id, const QString &text, bool problem = false);
    void made(Run &r, const std::map<QString, QString> &outputs, const QString &log = "log.txt");
    void failed(Run *r, const QString &id, const QString &why);
    void ended(const QString &id);
    bool startMesh(Run &r, QString *why);
    bool startSolve(Run &r, const gf::core::Toolkit &toolkit, QString *why);
    bool startDerive(Run &r, const gf::core::Toolkit &toolkit, const QString &kind, QString *why);
    void runCompare(Run &r);
    bool startJob(Run &r, const gf::core::Toolkit &toolkit, QString *why);

    gf::core::Study m_study;
    RunOptions m_options;
    gf::core::ToolkitSet m_toolkits;
    gf::core::HashCache m_hashes;
    QSet<QString> m_started, m_done, m_failed;
    std::map<QString, std::unique_ptr<Run>> m_running;
    bool m_stopping = false, m_fault = false, m_over = false, m_inNext = false;
};

} // namespace gf::cli
