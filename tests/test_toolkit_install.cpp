// A toolkit's program fetched from its maker (core/ToolkitInstall): opened
// only if it is the file the manifest names. curl fetches from file:///
// here, so no network is needed.

#include "core/ToolkitInstall.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>

#include <cstdio>

using namespace gf::core;

namespace {
int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

QByteArray bytes(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
void put(const QString &path, const QByteArray &b)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(b);
}

struct Got {
    QString path, why, opened;
};
Got install(const ToolkitInstall &what, const QString &folder, bool stopAtOnce = false)
{
    ToolkitInstaller i;
    Got got;
    i.open = [&](const QString &path, QString *) {
        got.opened = path;
        return true;
    };
    QEventLoop loop;
    bool done = false;
    QObject::connect(&i, &ToolkitInstaller::finished, [&](const QString &path, const QString &why) {
        got.path = path;
        got.why = why;
        done = true;
        loop.quit();
    });
    i.start(what, folder);
    if (stopAtOnce)
        i.stop();
    if (!done) {
        QTimer::singleShot(60000, &loop, &QEventLoop::quit);
        loop.exec();
    }
    CHECK(done && !i.running());
    return got;
}

void only_the_file_the_manifest_names_is_opened()
{
    QTemporaryDir dir;
    const QString from = dir.filePath("made/setup.exe"), to = dir.filePath("to");
    QDir(dir.path()).mkpath("made");
    const QByteArray right(9 << 20, 'x');  // more than is read at a time
    put(from, right);
    ToolkitInstall what{"windows", "Setup", QUrl::fromLocalFile(from).toString(),
                        QString::fromLatin1(QCryptographicHash::hash(right, QCryptographicHash::Sha256).toHex()),
                        right.size(), {}};
    Got g = install(what, to);
    CHECK(g.why.isEmpty() && g.opened == to + "/setup.exe" && bytes(g.opened) == right);
    // Kept: used again without being fetched.
    QFile::remove(from);
    g = install(what, to);
    CHECK(g.why.isEmpty() && !g.opened.isEmpty());
    // One there of the same size but broken is fetched again, not opened.
    put(from, right);
    put(to + "/setup.exe", QByteArray(right.size(), 'y'));
    g = install(what, to);
    CHECK(g.why.isEmpty() && bytes(to + "/setup.exe") == right);
    // Another file at the same place: deleted, never opened.
    QFile::remove(to + "/setup.exe");
    put(from, "something else");
    g = install(what, to);
    CHECK(g.opened.isEmpty() && g.why.contains("is not the installer GridForge was checked with"));
    CHECK(QDir(to).entryList(QDir::Files).isEmpty());
    // Nothing there.
    QFile::remove(from);
    g = install(what, to);
    CHECK(g.opened.isEmpty() && g.why.startsWith("it could not be fetched: "));
    put(from, right);
    g = install(what, to, true);
    CHECK(g.opened.isEmpty() && g.why == "stopped" && QDir(to).entryList(QDir::Files).isEmpty());
    // From a copy elsewhere, checked the same.
    put(dir.filePath("copy.bin"), right);
    QFile::remove(from);
    qputenv("GF_INSTALL_FROM", QUrl::fromLocalFile(dir.filePath("copy.bin")).toEncoded());
    g = install(what, to);
    CHECK(g.why.isEmpty() && g.opened == to + "/setup.exe");
    qunsetenv("GF_INSTALL_FROM");
    // No curl.
    QFile::remove(to + "/setup.exe");
    qputenv("GF_CURL", "/no/such/curl");
    qputenv("PATH", "");
    g = install(what, to);
    CHECK(g.opened.isEmpty() && g.why.contains("curl"));
}

void a_manifest_says_what_is_installed_in_full()
{
    QTemporaryDir dir;
    auto read = [&](const QByteArray &install) {
        put(dir.filePath("toolkit.json"), R"({"format": "gridforge-toolkit", "version": "1.0", "id": "x", "command": ["x", "{job}"],
            "stages": [{"stage": "solve", "kinds": ["k"], "trust": "solved"}], "install": [)" + install + "]}");
        QString error;
        const Toolkit t = readToolkit(dir.path(), &error);
        return t.id.isEmpty() ? error : QString("read");
    };
    const QByteArray sum(64, 'a');
    CHECK(read(R"({"platform": "windows", "url": "https://a/b.exe", "bytes": 5, "sha256": ")" + sum + "\"}") == "read");
    CHECK(read(R"({"platform": "windows", "url": "http://a/b.exe", "bytes": 5, "sha256": ")" + sum + "\"}").contains("https only"));
    CHECK(read(R"({"platform": "windows", "url": "https://a/b.exe", "bytes": 5})").contains("sha256"));
}

// The one offered is the one the Windows CI solves a flow with.
void openfoams_installer_is_the_one_tested()
{
    QString error;
    const Toolkit t = readToolkit(QString(GF_SHIPPED_TOOLKITS) + "/openfoam", &error);
    qputenv("GF_INSTALL_PLATFORM", "windows");
    const ToolkitInstall *i = installFor(t);
    CHECK(i);
    const QString test = QString::fromUtf8(bytes(QString(GF_SHIPPED_TOOLKITS) + "/../tools/windows/openfoam-test.ps1"));
    CHECK(i && test.contains("'" + i->url + "'") && test.contains("'" + i->sha256 + "'"));
    qputenv("GF_INSTALL_PLATFORM", "macos");
    CHECK(!installFor(t));
}
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    a_manifest_says_what_is_installed_in_full();
    openfoams_installer_is_the_one_tested();
    only_the_file_the_manifest_names_is_opened();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
