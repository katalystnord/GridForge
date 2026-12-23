#include "core/ToolkitInstall.h"

#include "core/ProcessTree.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

namespace gf::core {

namespace {

// The installer asks for administrator's rights (Windows's own question):
// OpenCFD's installs Microsoft MPI only with them.
bool openAsAdministrator(const QString &path, QString *error)
{
#ifdef Q_OS_WIN
    const std::wstring file = QDir::toNativeSeparators(path).toStdWString();
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"runas", file.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32)
        return true;
    *error = GetLastError() == ERROR_CANCELLED ? QString("Windows was not allowed to open it")
                                               : "Windows could not open " + path;
#else
    *error = "no way to open " + path + " on this system";
#endif
    return false;
}

} // namespace

QString installPlatform()
{
    if (qEnvironmentVariableIsSet("GF_INSTALL_PLATFORM"))
        return qEnvironmentVariable("GF_INSTALL_PLATFORM");
#if defined(Q_OS_WIN)
    return "windows";
#elif defined(Q_OS_MACOS)
    return "macos";
#else
    return "linux";
#endif
}

const ToolkitInstall *installFor(const Toolkit &t)
{
    for (const ToolkitInstall &i : t.installs)
        if (i.platform == installPlatform())
            return &i;
    return nullptr;
}

ToolkitInstaller::ToolkitInstaller(QObject *parent) : QObject(parent), open(openAsAdministrator)
{
    m_watch.setInterval(300);
    connect(&m_watch, &QTimer::timeout, this,
            [this] { emit progress(QFileInfo(m_path + ".part").size(), m_what.bytes); });
    m_step.setInterval(0);
    connect(&m_step, &QTimer::timeout, this, &ToolkitInstaller::checkMore);
    connect(&m_curl, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && m_running)
            end("curl, which fetches it, is not on this computer; it can be fetched by hand from " + m_what.url);
    });
    connect(&m_curl, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (!m_running)
            return;
        m_watch.stop();
        if (status != QProcess::NormalExit || code != 0) {
            const QString said = QString::fromLocal8Bit(m_curl.readAllStandardError()).simplified();
            QFile::remove(m_path + ".part");
            end("it could not be fetched: " + (said.isEmpty() ? QString("curl ended with %1").arg(code) : said));
            return;
        }
        check(m_path + ".part", true);
    });
}

ToolkitInstaller::~ToolkitInstaller()
{
    m_running = false;
    if (m_curl.state() != QProcess::NotRunning)
        stopAndWait(m_curl, 1000);
}

void ToolkitInstaller::start(const ToolkitInstall &what, const QString &folder)
{
    if (m_running)
        return;
    m_running = true;
    m_what = what;
    m_path = QDir(folder).absoluteFilePath(QUrl(what.url).fileName());
    if (!QDir().mkpath(folder)) {
        end("cannot make " + folder);
        return;
    }
    if (QFileInfo(m_path).size() == what.bytes)
        check(m_path, false);
    else
        fetch();
}

void ToolkitInstaller::fetch()
{
    QFile::remove(m_path + ".part");
    emit progress(0, m_what.bytes);
    m_watch.start();
    const QString from = qEnvironmentVariable("GF_INSTALL_FROM", m_what.url);
    const QString curl = namedProgram("curl").value_or(QStandardPaths::findExecutable("curl"));
    endsWithThisProcess(m_curl);
    // A redirect may not leave https; a line that has died is given up.
    m_curl.start(curl.isEmpty() ? QString("curl") : curl,
                 {"--fail", "--location", "--silent", "--show-error", "--proto-redir", "=https", "--connect-timeout", "30",
                  "--speed-limit", "1000", "--speed-time", "60", "--retry", "3", "--output", m_path + ".part", from});
    m_curl.closeWriteChannel();
}

void ToolkitInstaller::stop()
{
    if (!m_running)
        return;
    m_running = false;
    m_step.stop();
    m_file.close();
    if (m_curl.state() != QProcess::NotRunning)
        stopAndWait(m_curl, 1000);
    QFile::remove(m_path + ".part");
    m_running = true;
    end("stopped");
}

void ToolkitInstaller::check(const QString &path, bool fetched)
{
    m_fetched = fetched;
    m_hash.reset();
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadOnly)) {
        end("cannot read " + path);
        return;
    }
    m_step.start();
}

// A little at a time, between the window's own events.
void ToolkitInstaller::checkMore()
{
    const QByteArray some = m_file.read(4 << 20);
    m_hash.addData(some);
    if (!some.isEmpty() && !m_file.atEnd())
        return;
    m_step.stop();
    m_file.close();
    const QString found = m_file.fileName();
    if (QString::fromLatin1(m_hash.result().toHex()) != m_what.sha256) {
        QFile::remove(found);
        if (!m_fetched)
            fetch();  // an old or broken one from before
        else
            end("what was fetched is not the installer GridForge was checked with, so it was deleted, not opened");
        return;
    }
    if (m_fetched) {
        QFile::remove(m_path);
        if (!QFile::rename(found, m_path)) {
            end("cannot write " + m_path);
            return;
        }
    }
    QString why;
    if (!open(m_path, &why) && why.isEmpty())
        why = "it could not be opened";
    end(why);
}

void ToolkitInstaller::end(const QString &why)
{
    m_running = false;
    m_watch.stop();
    m_step.stop();
    emit finished(m_path, why);
}

} // namespace gf::core
