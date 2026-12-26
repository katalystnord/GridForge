#include "core/ProcessTree.h"
#include "core/JobRunner.h"
#include "core/ToolkitTrust.h"

#include <QDir>
#include <QProcessEnvironment>
#include <algorithm>
#include <QJsonDocument>

namespace gf::core {

ProtocolLine readProtocolLine(const QByteArray &bytes)
{
    ProtocolLine p;
    p.text = QString::fromUtf8(bytes).trimmed();
    const QJsonDocument d = QJsonDocument::fromJson(bytes);
    if (!d.isObject())
        return p;
    const QJsonObject o = d.object();
    const QString type = o["type"].toString();
    if (type == "progress") {
        p.type = ProtocolLine::Type::Progress;
        p.fraction = o["fraction"].toDouble();
        p.text = o["text"].toString();
    } else if (type == "metric") {
        p.type = ProtocolLine::Type::Metric;
        p.name = o["name"].toString();
        p.value = o["value"].toDouble();
        if (o["target"].isDouble())
            p.target = o["target"].toDouble();
        p.text = o["text"].toString();
    } else if (type == "log") {
        p.type = ProtocolLine::Type::Log;
        p.level = o["level"].toString();
        p.text = o["text"].toString();
    } else if (type == "file") {
        p.type = ProtocolLine::Type::File;
        p.path = o["path"].toString();
        p.role = o["role"].toString();
        p.text.clear();
    }
    return p;
}

QString metricLogText(const ProtocolLine &l)
{
    QString text = QString("%1: %2 (%3)").arg(l.name).arg(l.value).arg(l.text);
    if (l.target)
        text += QString(", to %1").arg(*l.target);
    return text;
}

void addMetric(std::vector<MetricSeries> &series, const ProtocolLine &l)
{
    if (l.type != ProtocolLine::Type::Metric)
        return;
    auto it = std::find_if(series.begin(), series.end(), [&](const MetricSeries &s) { return s.name == l.name; });
    if (it == series.end())
        it = series.insert(series.end(), MetricSeries{l.name, {}, {}});
    it->values.push_back(l.value);
    if (l.target)
        it->target = l.target;
}

JobRunner::JobRunner(QObject *parent)
    : QObject(parent)
{
    // Standard error kept as the log, line by line (toolkits spec,
    // section 5): it had gone to GridForge's own, unseen from the desktop.
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &JobRunner::readOutput);
    connect(&m_process, &QProcess::readyReadStandardError, this, &JobRunner::readErrors);
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        readOutput();
        readErrors();
        if (!m_errors.trimmed().isEmpty())
            emit line(errorLine(m_errors));
        m_errors.clear();
        if (!m_pending.trimmed().isEmpty())
            emit line(readProtocolLine(m_pending));
        m_pending.clear();
        m_kill.stop();
        const int exit = status == QProcess::NormalExit ? code : (m_stopping ? 3 : 1);
        emit finished(m_stopping && exit != 0 ? 3 : exit, exit == 0 ? m_results : QString(), m_stopping);
    });
    m_kill.setSingleShot(true);
    m_kill.setInterval(10000);
    connect(&m_kill, &QTimer::timeout, this, [this] {
        if (running())
            m_process.kill();
    });
}

JobRunner::~JobRunner()
{
    // A toolkit must not outlive what started it: asked, then made, to stop.
    if (running()) {
        stopAndWait(m_process, 10000);
    }
}

bool JobRunner::start(const Toolkit &toolkit, const QString &jobFolder, QString *error)
{
    if (running()) {
        if (error)
            *error = "a job is already running";
        return false;
    }
    if (toolkit.held) {
        if (error)
            *error = heldWords(toolkit);
        return false;
    }
    m_job = QDir(jobFolder).absolutePath();
    m_results.clear();
    m_pending.clear();
    m_stopping = false;
    const QStringList command = commandFor(toolkit, m_job);
    endsWithThisProcess(m_process);
    // A program found where its installer put it, told to the adapter.
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    for (const auto &[variable, program] : namedByPlaces(toolkit))
        environment.insert(variable, program);
    // Python leaves no __pycache__ in the toolkit's folder, which is what a
    // study's own was allowed by (core/ToolkitTrust).
    environment.insert("PYTHONDONTWRITEBYTECODE", "1");
    m_process.setProcessEnvironment(environment);
    m_process.start(command.first(), command.mid(1));
    if (!m_process.waitForStarted(10000)) {
        if (error)
            *error = QString("%1 did not start: %2").arg(command.first(), m_process.errorString());
        return false;
    }
    if (error)
        error->clear();
    return true;
}

void JobRunner::stop()
{
    if (!running() || m_stopping)
        return;
    m_stopping = true;
    askToStop(m_process);
    m_kill.start();
}

void JobRunner::readOutput()
{
    m_pending += m_process.readAllStandardOutput();
    qsizetype nl;
    while ((nl = m_pending.indexOf('\n')) >= 0) {
        const QByteArray bytes = m_pending.left(nl);
        m_pending.remove(0, nl + 1);
        if (bytes.trimmed().isEmpty())
            continue;
        const ProtocolLine p = readProtocolLine(bytes);
        if (p.type == ProtocolLine::Type::File && p.role.isEmpty()) {  // a deck, a log: not the results
            // In the job folder, or not taken (toolkits spec, section 5).
            const QString clean = QDir::cleanPath(p.path);
            if (QDir::isAbsolutePath(p.path) || clean == ".." || clean.startsWith("../")) {
                ProtocolLine refused;
                refused.type = ProtocolLine::Type::Log;
                refused.level = "error";
                refused.text = "the results named outside the job folder are not taken: " + p.path;
                emit line(refused);
                continue;
            }
            m_results = QDir(m_job).absoluteFilePath(clean);
        }
        emit line(p);
    }
}

ProtocolLine JobRunner::errorLine(const QByteArray &bytes)
{
    ProtocolLine l;
    l.type = ProtocolLine::Type::Log;
    l.level = "info";
    l.text = QString::fromUtf8(bytes).trimmed();
    return l;
}

void JobRunner::readErrors()
{
    m_errors += m_process.readAllStandardError();
    qsizetype nl;
    while ((nl = m_errors.indexOf('\n')) >= 0) {
        const QByteArray bytes = m_errors.left(nl);
        m_errors.remove(0, nl + 1);
        if (!bytes.trimmed().isEmpty())
            emit line(errorLine(bytes));
    }
}

} // namespace gf::core
