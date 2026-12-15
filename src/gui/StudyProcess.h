#pragma once

// gf-study from the window (homework 3f, 2026-12-15, out of it): the
// study's other steps run (gf-study run or refine) and the Runs item's
// states asked (gf-study status), each in a process of its own so the
// window keeps answering (tenet 7). What their lines say is read here by
// pure functions; the window says it and draws it.

#include <QObject>
#include <QString>
#include <QStringList>

#include <map>

class QProcess;

namespace gf::gui {

// One line of gf-study's: a problem ("gf-study: ..."); a step's tool's
// detail ("<step>:" and then indented), which only the Job dock shows;
// else a step's own line, which leads the status bar. Refine's verdict
// ("refine: stopped: <why>") given apart.
struct StudyLine {
    QString text;
    bool problem = false;
    bool detail = false;
    QString verdict;
};
StudyLine readStudyLine(const QString &line);

// gf-study status's answer: each step's words, by its id.
std::map<QString, QString> readStatus(const QString &out);

// The badge a run row's words earn (study spec 2.2, the checklist's): up
// to date done; not run yet, out of date, after another or a run's state
// to run; anything else, its state not taken, a problem.
enum class RunMark { Done, Pending, Problem };
RunMark runMark(const QString &words);

// gf-study run or refine on a study, its lines as they come.
class StudyRun : public QObject
{
    Q_OBJECT
public:
    explicit StudyRun(QObject *parent = nullptr);
    // Stopped as Stop stops it, given its time (toolkits spec 5).
    ~StudyRun() override;

    void start(const QString &program, const QStringList &arguments, const QString &folder);
    bool running() const { return m_process != nullptr; }
    QString folder() const { return m_folder; }  // the study it runs, kept after it ends
    // Asked to stop, as Stop asks a toolkit (core::askToStop).
    void stop();
    bool stopped() const { return m_stopped; }

signals:
    void line(const gf::gui::StudyLine &line);
    // Its exit code; -1 if it crashed or did not start.
    void finished(int exitCode);

private:
    void readLines();
    QProcess *m_process = nullptr;
    QString m_folder;
    bool m_stopped = false;
};

// gf-study status on a study. Asked while it runs, asked once more when it
// has answered.
class StatusQuery : public QObject
{
    Q_OBJECT
public:
    explicit StatusQuery(QObject *parent = nullptr);
    ~StatusQuery() override;

    void ask(const QString &program, const QString &folder);

signals:
    // Each step's words; `exitCode` not 0 with `error` (gf-study's own
    // words, or that it could not be started) when it failed.
    void answered(const QString &folder, const std::map<QString, QString> &said, int exitCode, const QString &error);

private:
    QProcess *m_process = nullptr;
    bool m_again = false;
    QString m_program, m_folder;
};

} // namespace gf::gui
