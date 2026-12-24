#include "gui/StudyProcess.h"

#include "core/ProcessTree.h"

#include <QCoreApplication>
#include <QProcess>

namespace gf::gui {

StudyLine readStudyLine(const QString &line)
{
    StudyLine l;
    l.text = line;
    l.problem = line.startsWith("gf-study:");
    static const QString stopped = QStringLiteral("refine: stopped: ");
    if (line.startsWith(stopped))
        l.verdict = line.mid(stopped.size());
    // "<step>: <what>": a step's own lines lead; its tool's, indented after
    // the id, are detail.
    const qsizetype colon = line.indexOf(": ");
    l.detail = colon > 0 && line.mid(colon + 2).startsWith(' ');
    return l;
}

std::map<QString, QString> readStatus(const QString &out)
{
    std::map<QString, QString> said;
    for (const QString &line : out.split('\n', Qt::SkipEmptyParts))
        said[line.section(": ", 0, 0)] = line.section(": ", 1);
    return said;
}

RunMark runMark(const QString &words)
{
    if (words.startsWith("up to date"))
        return RunMark::Done;
    if (words.startsWith("not run yet") || words.startsWith("out of date") || words.startsWith("runs after")
        || words.startsWith("run "))
        return RunMark::Pending;
    return RunMark::Problem;
}

StudyRun::StudyRun(QObject *parent) : QObject(parent) {}

StudyRun::~StudyRun()
{
    if (m_process) {
        m_process->disconnect(this);
        core::stopAndWait(*m_process, 15000);
    }
}

void StudyRun::start(const QString &program, const QStringList &arguments, const QString &folder)
{
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    m_folder = folder;
    m_stopped = false;
    connect(m_process, &QProcess::readyRead, this, &StudyRun::readLines);
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        QProcess *p = m_process;
        // Whatever is left, a last line without its end too.
        readLines();
        const QString left = QString::fromUtf8(p->readAll()).trimmed();
        for (const QString &l : left.split('\n', Qt::SkipEmptyParts))
            emit line(readStudyLine(l.trimmed()));
        m_process = nullptr;
        p->deleteLater();
        emit finished(status == QProcess::NormalExit ? code : -1);
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && m_process) {
            QProcess *p = m_process;
            m_process = nullptr;
            p->deleteLater();
            emit finished(-1);
        }
    });
    core::endsWithThisProcess(*m_process);
    // In text mode: Windows ends gf-study's lines with "\r\n", read as "\n".
    m_process->start(program, arguments, QIODevice::ReadWrite | QIODevice::Text);
}

void StudyRun::readLines()
{
    while (m_process && m_process->canReadLine()) {
        const QString l = QString::fromUtf8(m_process->readLine()).trimmed();
        if (!l.isEmpty())
            emit line(readStudyLine(l));
    }
}

void StudyRun::stop()
{
    if (!m_process)
        return;
    m_stopped = true;
    core::askToStop(*m_process);
}

StatusQuery::StatusQuery(QObject *parent) : QObject(parent) {}

StatusQuery::~StatusQuery()
{
    if (m_process) {
        m_process->disconnect(this);
        core::endWithItsOwn(*m_process);
        m_process->waitForFinished(2000);
    }
}

void StatusQuery::ask(const QString &program, const QString &folder)
{
    if (m_process) {
        m_again = true;  // asked again when this answer is in
        m_program = program;
        m_folder = folder;
        return;
    }
    m_process = new QProcess(this);
    connect(m_process, &QProcess::finished, this, [this, folder](int code, QProcess::ExitStatus) {
        QProcess *p = m_process;
        m_process = nullptr;
        const QString out = QString::fromUtf8(p->readAllStandardOutput());
        QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        if (err.isEmpty() && p->error() == QProcess::FailedToStart)
            err = QCoreApplication::translate("gf::gui::MainWindow", "%1 cannot be started (%2)")
                      .arg(p->program(), p->errorString());
        p->deleteLater();
        emit answered(folder, readStatus(out), code, err);
        if (m_again) {
            m_again = false;
            ask(m_program, m_folder);
        }
    });
    // Not started (gf-study not found): answered as one that ended badly,
    // else the rows would say "checking..." for good and no state would be
    // asked again.
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && m_process)
            emit m_process->finished(-1, QProcess::CrashExit);
    });
    core::inItsOwnGroup(*m_process);
    m_process->start(program, {"status", folder}, QIODevice::ReadOnly | QIODevice::Text);  // "\r\n" read as "\n"
}

} // namespace gf::gui
