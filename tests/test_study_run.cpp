// Running a study's steps (study spec 2.2, core/StudyRun): each run's
// record, what puts a step out of date, and what a link names. The steps
// themselves are not run here (gf-study run is tested in CMake); a run's
// outputs are stood in for by files of known bytes.

#include "core/Study.h"
#include "core/StudyRun.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::core;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif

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
#define CASE(name)                                  \
    void name();                                    \
    static Register reg_##name(#name, name);        \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

const QString dogbone = QString(GF_FIXTURES) + "/studies/dogbone";

// SHA-256 of "abc", FIPS 180-2's own example.
const QString abc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

// The dogbone study copied to a folder of its own, to be changed.
struct Copy {
    QTemporaryDir dir;
    Copy()
    {
        QDir(dir.path()).mkpath("materials");
        for (const char *f : {"study.json", "dogbone.step", "materials/tensense-ro.FCMat",
                              "materials/tensense-ro-plastic.inp"})
            QFile::copy(dogbone + "/" + f, QDir(dir.path()).filePath(f));
        for (const QString &f : QDir(dir.path()).entryList(QDir::Files))
            QFile(QDir(dir.path()).filePath(f)).setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        QFile(QDir(dir.path()).filePath("materials/tensense-ro.FCMat"))
            .setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    }
    QString path(const QString &f) const { return QDir(dir.path()).filePath(f); }
    Study read() const
    {
        QString error;
        Study s = readStudy(dir.path(), &error);
        CHECK(error.isEmpty());
        if (!error.isEmpty())
            std::printf("  (%s)\n", qPrintable(error));
        return s;
    }
    void append(const QString &f, const QByteArray &bytes) const
    {
        QFile file(path(f));
        CHECK(file.open(QIODevice::Append));
        file.write(bytes);
    }
    // The mesh step's maxSize changed in study.json.
    void meshSize(double size) const
    {
        QFile f(path("study.json"));
        CHECK(f.open(QIODevice::ReadOnly));
        QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        QJsonArray steps = o["steps"].toArray();
        QJsonObject mesh = steps[1].toObject();
        QJsonObject p = mesh["parameters"].toObject();
        p["maxSize"] = size;
        mesh["parameters"] = p;
        steps[1] = mesh;
        o["steps"] = steps;
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QJsonDocument(o).toJson());
    }
};

const QJsonObject who{{"program", "GridForge"}, {"version", "test"}};

// A run of a step that made `bytes` as its output, recorded.
int recordRun(const Study &s, const QString &id, const QString &output, const QByteArray &bytes)
{
    const StudyStep &step = *s.step(id);
    QString why;
    const QJsonObject fp = fingerprint(s, step, who, &why);
    CHECK(!fp.isEmpty());
    const QString folder = nextRunFolder(s, id);
    const QString file = outputFile(step.kind, output);
    QDir(folder).mkpath(QFileInfo(QDir(folder).filePath(file)).path());
    QFile f(QDir(folder).filePath(file));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write(bytes);
    f.close();
    QString error;
    CHECK(writeRunRecord(folder, step, fp, {{output, file}}, 0.5, &error));
    return QDir(folder).dirName().toInt();
}

} // namespace

CASE(a_file_is_hashed_as_sha256_says)
{
    QTemporaryDir dir;
    QFile f(QDir(dir.path()).filePath("abc"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("abc");
    f.close();
    CHECK(sha256Of(f.fileName()) == abc);
    CHECK(sha256Of(QDir(dir.path()).filePath("none")).isEmpty());
}

CASE(each_kind_of_step_keeps_its_output_where_its_record_says)
{
    CHECK(outputFile("mesh", "mesh") == "mesh.vtu");
    CHECK(outputFile("solve", "results") == "results/results.vtkhdf");
    CHECK(outputFile("mesh", "results").isEmpty());
}

CASE(a_step_never_run_is_out_of_date_and_once_recorded_is_not)
{
    Copy c;
    const Study s = c.read();
    const StudyStep &mesh = *s.step("mesh");
    QString why;
    const QJsonObject fp = fingerprint(s, mesh, who, &why);
    CHECK(why.isEmpty());
    CHECK(fp["inputs"].toObject()["geometry"].toArray().at(0).toObject()["link"].toString() == "part.file");
    CHECK(fp["inputs"].toObject()["geometry"].toArray().at(0).toObject()["sha256"].toString()
          == sha256Of(c.path("dogbone.step")));
    CHECK(fp["parameters"].toObject()["maxSize"].toDouble() == 3);
    CHECK(fp["who"].toObject() == who);
    CHECK(latestRun(s, "mesh").run == 0);
    CHECK(outOfDate(s, mesh, fp));

    CHECK(recordRun(s, "mesh", "mesh", "abc") == 1);
    const RunRecord r = latestRun(s, "mesh");
    CHECK(r.run == 1);
    CHECK(r.json["format"].toString() == "gridforge-run" && r.json["step"].toString() == "mesh");
    CHECK(r.json["outputs"].toObject()["mesh"].toObject()["sha256"].toString() == abc);
    CHECK(r.output("mesh") == QDir(c.path("steps/mesh/runs/1")).filePath("mesh.vtu"));
    CHECK(!outOfDate(s, mesh, fingerprint(s, mesh, who, &why)));
    // Another program, or another build of this one, may mesh otherwise.
    CHECK(outOfDate(s, mesh, fingerprint(s, mesh, QJsonObject{{"program", "GridForge"}, {"version", "other"}}, &why)));
}

CASE(a_changed_input_or_parameter_puts_a_step_out_of_date)
{
    Copy c;
    {
        const Study s = c.read();
        recordRun(s, "mesh", "mesh", "abc");
        recordRun(s, "solve", "results", "abc");
    }
    QString why;
    c.meshSize(2.5);
    {
        const Study s = c.read();
        CHECK(outOfDate(s, *s.step("mesh"), fingerprint(s, *s.step("mesh"), who, &why)));
        CHECK(!outOfDate(s, *s.step("solve"), fingerprint(s, *s.step("solve"), who, &why)));
    }
    c.meshSize(3);
    c.append("dogbone.step", "\n");
    {
        const Study s = c.read();
        CHECK(outOfDate(s, *s.step("mesh"), fingerprint(s, *s.step("mesh"), who, &why)));
    }
    Copy d;
    {
        const Study s = d.read();
        recordRun(s, "mesh", "mesh", "abc");
        recordRun(s, "solve", "results", "abc");
    }
    // A material card the solve reads: the solve, not the mesh.
    d.append("materials/tensense-ro.FCMat", "\n");
    {
        const Study s = d.read();
        CHECK(!outOfDate(s, *s.step("mesh"), fingerprint(s, *s.step("mesh"), who, &why)));
        const QJsonObject fp = fingerprint(s, *s.step("solve"), who, &why);
        CHECK(fp["files"].toObject()["materials/tensense-ro.FCMat"].toString()
              == sha256Of(d.path("materials/tensense-ro.FCMat")));
        CHECK(fp["files"].toObject().contains("materials/tensense-ro-plastic.inp"));
        CHECK(fp["setup"].toObject()["units"].toString() == "mm-N-s");
        CHECK(outOfDate(s, *s.step("solve"), fp));
    }
}

CASE(a_step_waits_for_the_steps_it_takes_and_follows_what_they_made)
{
    Copy c;
    QString why;
    {
        const Study s = c.read();
        CHECK(fingerprint(s, *s.step("solve"), who, &why).isEmpty());
        CHECK(why == "mesh.mesh: the step mesh has not run");
        CHECK(linkedFile(s, "mesh.mesh", &why).isEmpty());
        CHECK(linkedFile(s, "part.file", &why) == c.path("dogbone.step"));
        recordRun(s, "mesh", "mesh", "abc");
        const QJsonObject fp = fingerprint(s, *s.step("solve"), who, &why);
        CHECK(fp["inputs"].toObject()["mesh"].toArray().at(0).toObject()["sha256"].toString() == abc);
        recordRun(s, "solve", "results", "abc");
        // The mesh made again, the same bytes: the solve is not out of
        // date (a repeatable mesher, 2.3); other bytes: it is.
        recordRun(s, "mesh", "mesh", "abc");
        CHECK(!outOfDate(s, *s.step("solve"), fingerprint(s, *s.step("solve"), who, &why)));
        CHECK(recordRun(s, "mesh", "mesh", "abd") == 3);
        CHECK(outOfDate(s, *s.step("solve"), fingerprint(s, *s.step("solve"), who, &why)));
        CHECK(linkedFile(s, "mesh.mesh", &why) == c.path("steps/mesh/runs/3/mesh.vtu"));
    }
}

CASE(a_run_that_did_not_finish_is_kept_and_passed_over)
{
    Copy c;
    const Study s = c.read();
    recordRun(s, "mesh", "mesh", "abc");
    const QString unfinished = nextRunFolder(s, "mesh");  // no record: stopped, or failed
    CHECK(QDir(unfinished).dirName() == "2");
    CHECK(latestRun(s, "mesh").run == 1);
    QString why;
    CHECK(linkedFile(s, "mesh.mesh", &why) == c.path("steps/mesh/runs/1/mesh.vtu"));
    CHECK(QDir(nextRunFolder(s, "mesh")).dirName() == "3");
}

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
