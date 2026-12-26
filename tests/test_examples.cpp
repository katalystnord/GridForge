// The shipped examples: listed by their READMEs' titles, and copied to where
// they can be written, without what was solved in them.

#include "core/Examples.h"
#include "core/Study.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdio>

using namespace gf::core;

namespace {

int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            ++failures; \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
        } \
    } while (0)

void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    CHECK(f.open(QIODevice::WriteOnly) && f.write(text) == text.size());
}

void the_ones_with_a_study_are_listed_by_title()
{
    QTemporaryDir dir;
    put(dir.filePath("a/study.json"), "{}");
    put(dir.filePath("a/README.md"), "# The second\r\n\r\nwords\r\n");
    put(dir.filePath("b/study/study.json"), "{}");
    put(dir.filePath("b/README.md"), "# The first\n");
    put(dir.filePath("only-a-part/README.md"), "# No study\n");
    put(dir.filePath("untitled/study.json"), "{}");
    const std::vector<Example> all = examples(dir.path());
    CHECK(all.size() == 3);
    if (all.size() == 3) {
        CHECK(all[0].title == "The first" && all[0].name == "b" && all[0].study == "study");
        CHECK(all[1].title == "The second" && all[1].study.isEmpty());
        CHECK(all[2].title == "untitled");
    }
    CHECK(examples({}).empty() && examples(dir.filePath("none")).empty());
}

void a_copy_leaves_the_results_and_can_be_written()
{
    QTemporaryDir dir;
    put(dir.filePath("from/bar/study.json"), "{}");
    put(dir.filePath("from/bar/materials/steel.FCMat"), "card");
    put(dir.filePath("from/bar/steps/solve/runs/1/run.json"), "{}");
    put(dir.filePath("from/bar/job/model.frd"), "x");
    QFile::setPermissions(dir.filePath("from/bar/study.json"), QFile::ReadOwner);
    const Example bar{"bar", "Bar", dir.filePath("from/bar"), {}};
    QString error = "none";
    const QString one = copyExample(bar, dir.filePath("mine"), &error);
    CHECK(error.isEmpty() && one == dir.filePath("mine/bar"));
    CHECK(QFile::exists(one + "/study.json") && QFile::exists(one + "/materials/steel.FCMat"));
    CHECK(!QFile::exists(one + "/steps") && !QFile::exists(one + "/job"));
    CHECK(QFile::permissions(one + "/study.json") & QFile::WriteOwner);
    // Again: beside the first, never over it.
    CHECK(copyExample(bar, dir.filePath("mine"), &error) == dir.filePath("mine/bar-2"));
    put(dir.filePath("a file"), "x");
    CHECK(copyExample(bar, dir.filePath("a file"), &error).isEmpty() && error.startsWith("cannot write "));
    QFile::setPermissions(dir.filePath("from/bar/study.json"), QFile::ReadOwner | QFile::WriteOwner);
}

void the_installed_ones_are_found_first()
{
    QTemporaryDir dir;
    CHECK(shippedExamplesFolder(dir.filePath("bin"), GF_EXAMPLES) == QDir::cleanPath(GF_EXAMPLES));
    QDir().mkpath(dir.filePath("bin"));
    QDir().mkpath(dir.filePath("share/gridforge/examples"));
    CHECK(shippedExamplesFolder(dir.filePath("bin"), GF_EXAMPLES) == dir.filePath("share/gridforge/examples"));
    CHECK(shippedExamplesFolder("/nowhere/bin", "/nowhere/else").isEmpty());
}

// Every one GridForge ships: titled, and its copy a study that reads.
void every_shipped_one_opens_as_a_study()
{
    const std::vector<Example> all = examples(GF_EXAMPLES);
    CHECK(all.size() >= 20);
    QTemporaryDir dir;
    for (const Example &e : all) {
        QString error;
        const QString study = copyExample(e, dir.path(), &error);
        const Study read = readStudy(study, &error);
        if (e.title == e.name || !error.isEmpty() || read.steps.empty())
            std::printf("  %s: %s\n", qPrintable(e.name), qPrintable(error));
        CHECK(e.title != e.name && error.isEmpty() && !read.steps.empty());
    }
}

} // namespace

int main()
{
    the_ones_with_a_study_are_listed_by_title();
    a_copy_leaves_the_results_and_can_be_written();
    the_installed_ones_are_found_first();
    every_shipped_one_opens_as_a_study();
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
