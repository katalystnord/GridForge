// core/FileWrite: a file replaced whole, even while another reads it.

#include "core/FileWrite.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>
#include <vector>

using namespace gf::core;

namespace {

int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                           \
    void name();                             \
    static Register reg_##name(#name, name); \
    void name()
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

CASE(a_file_is_written_and_replaced_whole)
{
    QTemporaryDir dir;
    const QString path = dir.filePath("study.json");
    CHECK(replaceFile(path, "first"));
    CHECK(contents(path) == "first");
    CHECK(replaceFile(path, "second"));
    CHECK(contents(path) == "second");
}

// Windows: a reader that holds the file a moment no longer makes the
// replacing fail ("Access is denied", the walkthrough on CI, 2026-12-14).
CASE(a_file_being_read_is_replaced_once_its_reader_lets_go)
{
    QTemporaryDir dir;
    const QString path = dir.filePath("study.json");
    CHECK(replaceFile(path, "before"));
    QFile reader(path);
    CHECK(reader.open(QIODevice::ReadOnly));
    std::thread letGo([&reader] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        reader.close();
    });
    QString error;
    const bool written = replaceFile(path, "after", &error);
    letGo.join();
    CHECK(written);
    if (!written)
        std::printf("  (%s)\n", qPrintable(error));
    CHECK(contents(path) == "after");
}

// A full disk takes part of what is written, and QSaveFile's commit() still
// says yes: a study cut short in the middle was "written" (review 2026-12-26).
CASE(a_write_that_a_full_disk_cuts_short_is_no_write)
{
    struct Full : QIODevice {
        qint64 readData(char *, qint64) override { return -1; }
        qint64 writeData(const char *, qint64 n) override { return std::min<qint64>(n, 4096); }
    } disk;
    CHECK(disk.open(QIODevice::WriteOnly));
    CHECK(writeAll(disk, QByteArray(1000, 'x')));
    CHECK(!writeAll(disk, QByteArray(100000, 'x')));
}

CASE(a_file_that_cannot_be_written_says_where_and_why)
{
    QTemporaryDir dir;
    const QString path = dir.filePath("no-such-folder/study.json");
    QString error;
    CHECK(!replaceFile(path, "x", &error));
    CHECK(error.startsWith("cannot write " + path + ": ") && error.size() > QString("cannot write " + path + ": ").size());
}

} // namespace

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
