#pragma once

// A program a toolkit needs, fetched from its own maker and its own
// installer started (toolkits spec, "install"): GridForge neither carries
// it nor passes it on. As FreeCAD's CfdOF does for OpenFOAM® on Windows,
// but the file is checked to be the one the manifest names before it is
// opened.

#include "core/Toolkit.h"

#include <QCryptographicHash>
#include <QFile>
#include <QObject>
#include <QProcess>
#include <QTimer>

#include <functional>

namespace gf::core {

// "windows", "macos" or "linux"; GF_INSTALL_PLATFORM stands in for it in
// tests.
QString installPlatform();

// What the toolkit offers to install here; null if nothing.
const ToolkitInstall *installFor(const Toolkit &t);

// Fetches it with curl, which Windows 10 and macOS come with: no network
// code of our own. One at a time; the caller's thread is never held up.
class ToolkitInstaller : public QObject
{
    Q_OBJECT
public:
    explicit ToolkitInstaller(QObject *parent = nullptr);
    ~ToolkitInstaller() override;

    // Into `folder`, under the file's own name; one there already that is
    // the right one is used. GF_INSTALL_FROM names another place to fetch
    // it from (a local copy: file:///...), checked just the same.
    void start(const ToolkitInstall &what, const QString &folder);
    void stop();
    bool running() const { return m_running; }

    // How a checked installer is opened; false and *error if it is not.
    std::function<bool(const QString &path, QString *error)> open;

signals:
    void progress(qint64 done, qint64 total);
    // `why` empty when the installer is open.
    void finished(const QString &path, const QString &why);

private:
    void fetch();
    void check(const QString &path, bool fetched);
    void checkMore();
    void end(const QString &why);

    ToolkitInstall m_what;
    QString m_path;
    bool m_running = false, m_fetched = false;
    QProcess m_curl;
    QTimer m_watch, m_step;
    QFile m_file;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
};

} // namespace gf::core
