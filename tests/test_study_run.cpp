// Running a study's steps (study spec 2.2, core/StudyRun): each run's
// record, what puts a step out of date, and what a link names. The steps
// themselves are not run here (gf-study run is tested in CMake); a run's
// outputs are stood in for by files of known bytes.

#include "core/Study.h"
#include "core/StudyRun.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QDateTime>

#include <cstdio>
#include <functional>
#include <map>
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

CASE(a_step_whose_output_is_gone_is_out_of_date)
{
    // Review 2026-12-23: a results file deleted, and the step "up to date".
    Copy c;
    const Study s = c.read();
    recordRun(s, "mesh", "mesh", "abc");
    QString why;
    const QJsonObject fp = fingerprint(s, *s.step("mesh"), who, &why);
    CHECK(!outOfDate(s, *s.step("mesh"), fp));
    CHECK(QFile::remove(latestRun(s, "mesh").output("mesh")));
    CHECK(outOfDate(s, *s.step("mesh"), fp));
    const auto states = studyState(s, [](const StudyStep &, QString *) { return who; });
    CHECK(!states.empty() && !states[0].upToDate && states[0].changed == QStringList({"its mesh.vtu is gone"}));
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

// A mesh run's outputs (study spec 2.2): its mesh.vtu, and every file of
// the finite-volume case beside it, each by its path, so each is hashed
// and kept in the record (tenet 10).
CASE(a_mesh_runs_outputs_are_its_mesh_and_every_file_of_its_case)
{
    QTemporaryDir dir;
    const QDir run(dir.path());
    auto touch = [&](const QString &file) {
        QDir().mkpath(QFileInfo(run.filePath(file)).absolutePath());
        QFile f(run.filePath(file));
        f.open(QIODevice::WriteOnly);
        f.write("x");
    };
    touch("mesh.vtu");
    touch("mesh.log");
    CHECK(meshRunOutputs(run.path()) == (std::map<QString, QString>{{"mesh", "mesh.vtu"}}));
    for (const char *f : {"case/constant/polyMesh/points", "case/constant/polyMesh/faces", "case/system/controlDict",
                          "case/case.foam"})
        touch(f);
    CHECK(meshRunOutputs(run.path())
          == (std::map<QString, QString>{{"mesh", "mesh.vtu"},
                                         {"case/case.foam", "case/case.foam"},
                                         {"case/constant/polyMesh/faces", "case/constant/polyMesh/faces"},
                                         {"case/constant/polyMesh/points", "case/constant/polyMesh/points"},
                                         {"case/system/controlDict", "case/system/controlDict"}}));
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

// Study spec 2.3: a run made again from the same fingerprint that did not
// repeat its last run's bytes is a fault. It is kept, its record saying
// so, but links go on naming the run before it, so what came after that
// run stays as it was.
CASE(a_run_that_did_not_repeat_is_kept_and_not_linked)
{
    Copy c;
    const Study s = c.read();
    recordRun(s, "mesh", "mesh", "abc");
    const StudyStep &step = *s.step("mesh");
    QString why;
    const QJsonObject fp = fingerprint(s, step, who, &why);
    const QString folder = nextRunFolder(s, "mesh");
    QFile f(QDir(folder).filePath("mesh.vtu"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("abd");
    f.close();
    QString error;
    CHECK(writeRunRecord(folder, step, fp, {{"mesh", "mesh.vtu"}}, 0.5, &error, nullptr,
                         QJsonObject{{"repeated", QJsonObject{{"run", 1}, {"same", false}}}}));
    CHECK(QFile::exists(c.path("steps/mesh/runs/2/run.json")));
    CHECK(latestRun(s, "mesh").run == 1);
    CHECK(linkedFile(s, "mesh.mesh", &why) == c.path("steps/mesh/runs/1/mesh.vtu"));
    CHECK(!outOfDate(s, step, fp));
    CHECK(QDir(nextRunFolder(s, "mesh")).dirName() == "3");
}

// What was derived from a solve's results is found by the hashes in the
// runs' records, through a step derived from a derived one; and not once
// the solve has made others.
CASE(what_was_derived_from_a_solves_results_is_found_by_its_record)
{
    Copy c;
    QFile f(c.path("study.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QJsonArray steps = o["steps"].toArray();
    auto derive = [&](const char *id, const char *link) {
        steps.append(QJsonObject{{"id", id}, {"kind", "derive"}, {"by", QJsonObject{{"toolkit", "x"}}},
                                 {"inputs", QJsonObject{{"results", link}}}, {"parameters", QJsonObject{{"kind", "x"}}}});
    };
    derive("first", "solve.results");
    derive("second", "first.results");
    o["steps"] = steps;
    CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(QJsonDocument(o).toJson());
    f.close();
    const Study s = c.read();
    auto derived = [&](const char *id, const char *name, const QByteArray &bytes) {
        const StudyStep &step = *s.step(id);
        QString why;
        const QJsonObject fp = fingerprint(s, step, who, &why);
        const QString folder = nextRunFolder(s, id), file = QString("results/") + name;
        QDir(folder).mkpath("results");
        QFile out(QDir(folder).filePath(file));
        CHECK(!fp.isEmpty() && out.open(QIODevice::WriteOnly));
        out.write(bytes);
        out.close();
        CHECK(writeRunRecord(folder, step, fp, {{"results", file}}, 0.5, &why));
        return QDir(folder).filePath(file);
    };
    recordRun(s, "mesh", "mesh", "m");
    recordRun(s, "solve", "results", "one");
    const QString one = c.path("steps/solve/runs/1/results/results.vtkhdf");
    CHECK(derivedResults(s, one).isEmpty());
    const QString first = derived("first", "results.vtkhdf", "one and more");
    CHECK(derivedResults(s, one) == first);
    derived("second", "table.csv", "1,2");  // nothing the window shows
    CHECK(derivedResults(s, one) == first);
    const QString second = derived("second", "results.vtkhdf", "and more");
    CHECK(derivedResults(s, one) == second);
    recordRun(s, "solve", "results", "two");
    CHECK(derivedResults(s, c.path("steps/solve/runs/2/results/results.vtkhdf")).isEmpty());
    CHECK(derivedResults(s, one) == second);
    CHECK(derivedResults(s, {}).isEmpty());
}

// Spec 5.4: a file is hashed when written; after that, one whose size and
// time are unchanged is taken as unchanged. The full check hashes every
// file again and finds what changed under the same size and time.
CASE(a_file_is_known_by_its_size_and_time_until_a_full_check)
{
    Copy c;
    const QString step = c.path("dogbone.step");
    QString error;
    {
        HashCache cache(c.dir.path());
        CHECK(cache.of(step) == sha256Of(step));
        CHECK(cache.save(&error));
    }
    CHECK(QFile::exists(c.path("steps/hashes.json")));
    // One byte changed, the size and the time put back as they were.
    QFile f(step);
    CHECK(f.open(QIODevice::ReadWrite));
    const QDateTime when = f.fileTime(QFileDevice::FileModificationTime);
    const QByteArray first = f.read(1);
    f.seek(0);
    f.write(first == "I" ? "J" : "I");
    f.close();
    CHECK(f.open(QIODevice::ReadWrite));
    CHECK(f.setFileTime(when, QFileDevice::FileModificationTime));
    f.close();
    HashCache cache(c.dir.path());
    const QString now = sha256Of(step);
    CHECK(cache.of(step) != now);  // taken as unchanged, as the spec says
    // A file whose time moved is hashed again.
    const QString other = c.path("materials/tensense-ro.FCMat");
    CHECK(cache.of(other) == sha256Of(other));
    CHECK(cache.save(&error));
    const Study s = c.read();
    const StudyCheck check = checkStudy(s, &error);
    if (!error.isEmpty())
        std::printf("  checkStudy: %s\n", qPrintable(error));
    CHECK(error.isEmpty());
    CHECK(check.files == 2);  // the two files kept; no runs
    CHECK(check.changed == QStringList{"dogbone.step"});
    // The check keeps what it found: the next look sees the new bytes.
    HashCache after(c.dir.path());
    CHECK(after.of(step) == now);
}

// The full check also hashes every run's outputs against its record: an
// output changed since it was made is named.
CASE(a_full_check_finds_an_output_changed_since_its_run)
{
    Copy c;
    const Study s = c.read();
    recordRun(s, "mesh", "mesh", "abc");
    QString error;
    CHECK(checkStudy(s, &error).outputs.isEmpty());
    QFile f(c.path("steps/mesh/runs/1/mesh.vtu"));
    CHECK(f.open(QIODevice::Append));
    f.write("d");
    f.close();
    const StudyCheck check = checkStudy(s, &error);
    CHECK(check.outputs == QStringList{"steps/mesh/runs/1/mesh.vtu"});
}

// A program a step was run with, not found here: its version cannot be
// asked, and the step is not put out of date for that alone; it is said.
CASE(a_program_not_found_here_does_not_put_a_step_out_of_date)
{
    Copy c;
    const Study s = c.read();
    const StudyStep &mesh = *s.step("mesh");
    QString why;
    const QJsonObject then{{"toolkit", "calculix"}, {"version", "0.0.1"}, {"programs", QJsonObject{{"ccx", "2.23"}}}};
    const QJsonObject missing{{"toolkit", "calculix"}, {"version", "0.0.1"}, {"programs", QJsonObject{{"ccx", QJsonValue::Null}}}};
    const QJsonObject other{{"toolkit", "calculix"}, {"version", "0.0.1"}, {"programs", QJsonObject{{"ccx", "2.22"}}}};
    const QJsonObject fp = fingerprint(s, mesh, then, &why);
    const QString folder = nextRunFolder(s, "mesh");
    QFile out(QDir(folder).filePath("mesh.vtu"));
    CHECK(out.open(QIODevice::WriteOnly));
    out.write("abc");
    out.close();
    QString error;
    CHECK(writeRunRecord(folder, mesh, fp, {{"mesh", "mesh.vtu"}}, 1, &error));
    QString note;
    CHECK(!outOfDate(s, mesh, fingerprint(s, mesh, then, &why), &note) && note.isEmpty());
    CHECK(!outOfDate(s, mesh, fingerprint(s, mesh, missing, &why), &note));
    CHECK(note == "ccx is not found here, so its version (2.23 when run) is not checked");
    CHECK(outOfDate(s, mesh, fingerprint(s, mesh, other, &why), &note));
}

// Why a step is out of date, in words (study spec 2.2): each input that
// is other bytes, each parameter that changed, the set-up, a file it
// reads, and who would make it.
CASE(what_changed_since_a_run_is_said_in_words)
{
    const QJsonObject then{
        {"inputs", QJsonObject{{"geometry", QJsonArray{QJsonObject{{"link", "part.file"}, {"sha256", "aa"}}}},
                               {"sizeFrom", QJsonArray{QJsonObject{{"link", "solve.results"}, {"sha256", "bb"}}}}}},
        {"parameters", QJsonObject{{"maxSize", 5}, {"order", 2}}},
        {"by", "gridforge"},
        {"who", QJsonObject{{"toolkit", "calculix"}, {"version", "0.1.0"}, {"programs", QJsonObject{{"ccx", "2.23"}}}}},
        {"setup", QJsonObject{{"units", "mm-N-s"}}},
        {"files", QJsonObject{{"materials/steel.FCMat", "cc"}}}};
    CHECK(whatChanged(then, then).isEmpty());
    QJsonObject now = then;
    QJsonObject inputs = now["inputs"].toObject();
    inputs["geometry"] = QJsonArray{QJsonObject{{"link", "part.file"}, {"sha256", "ab"}}};
    now["inputs"] = inputs;
    now["parameters"] = QJsonObject{{"maxSize", 3}, {"order", 2}, {"finer", 2}};
    CHECK(whatChanged(then, now)
          == (QStringList{"its geometry (part.file) is other bytes", "maxSize 5, now 3", "finer given, 2"}));
    now = then;
    now["who"] = QJsonObject{{"toolkit", "calculix"}, {"version", "0.1.0"}, {"programs", QJsonObject{{"ccx", "2.24"}}}};
    now["setup"] = QJsonObject{{"units", "m-N-s"}};
    now["files"] = QJsonObject{{"materials/steel.FCMat", "cd"}};
    CHECK(whatChanged(then, now)
          == (QStringList{"its set-up changed", "materials/steel.FCMat is other bytes", "ccx 2.23, now 2.24"}));
    now = then;
    now["who"] = QJsonObject{{"program", "GridForge"}, {"version", "0.1.0"}, {"build", "abc"}};
    QJsonObject was = then;
    was["who"] = QJsonObject{{"program", "GridForge"}, {"version", "0.0.1"}, {"build", "xyz"}};
    CHECK(whatChanged(was, now) == QStringList{"made by GridForge 0.0.1 (xyz), now 0.1.0 (abc)"});
    now = then;
    now["by"] = QJsonObject{{"toolkit", "gmsh"}};
    now["who"] = QJsonObject{{"toolkit", "gmsh"}, {"version", "0.1.0"}};
    CHECK(whatChanged(then, now) == QStringList{"made by calculix 0.1.0, now gmsh 0.1.0"});
}

// Every step's state, for gf-study status and the window's tree: up to
// date (and from which run), out of date and why, not run, or waiting on a
// step before it that will run first.
CASE(each_steps_state_is_said_with_its_reason)
{
    Copy c;
    auto whoOf = [](const StudyStep &, QString *) { return who; };
    auto stateOf = [&](const Study &s, const QString &id) {
        for (const StepState &st : studyState(s, whoOf))
            if (st.id == id)
                return st;
        return StepState{};
    };
    {
        const Study s = c.read();
        CHECK(studyState(s, whoOf).size() == 2);  // the input is no step that runs
        StepState m = stateOf(s, "mesh");
        CHECK(!m.upToDate && m.run == 0 && m.words() == "not run yet");
        StepState so = stateOf(s, "solve");
        CHECK(!so.upToDate && so.waitsOn == QStringList{"mesh"} && so.words() == "runs after mesh");
        recordRun(s, "mesh", "mesh", "abc");
        recordRun(s, "solve", "results", "abc");
    }
    {
        const Study s = c.read();
        CHECK(stateOf(s, "mesh").upToDate && stateOf(s, "mesh").words() == "up to date (run 1)");
        CHECK(stateOf(s, "solve").words() == "up to date (run 1)");
    }
    c.meshSize(2.5);
    {
        const Study s = c.read();
        const StepState m = stateOf(s, "mesh");
        CHECK(!m.upToDate && m.run == 1 && m.words() == "out of date since run 1: maxSize 3, now 2.5");
        // The solve is as its mesh was; it runs again after the mesh, and
        // is out of date only if the mesh comes out other bytes.
        const StepState so = stateOf(s, "solve");
        CHECK(!so.upToDate && so.waitsOn == QStringList{"mesh"} && so.words() == "run 1; runs after mesh");
    }
}

// Two branches (study spec 2.2: "steps on separate branches may run at
// the same time"): a step may start once every step it takes from is
// done, whatever else runs; a failed step stops only what comes after it.
CASE(steps_on_separate_branches_may_start_together)
{
    Copy c;
    QFile f(c.path("study.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QJsonArray steps = o["steps"].toArray();
    QJsonObject coarse = steps[1].toObject();
    coarse["id"] = "coarse";
    QJsonObject solveCoarse = steps[2].toObject();
    solveCoarse["id"] = "solve-coarse";
    solveCoarse["inputs"] = QJsonObject{{"mesh", "coarse.mesh"}};
    steps.append(coarse);
    steps.append(solveCoarse);
    o["steps"] = steps;
    QString error;
    const Study s = readStudyJson(o, c.dir.path(), &error);
    CHECK(error.isEmpty());
    auto ids = [](const std::vector<const StudyStep *> &v) {
        QStringList out;
        for (const StudyStep *x : v)
            out << x->id;
        return out;
    };
    CHECK(stepsTaken(*s.step("solve-coarse")) == QStringList{"coarse"});
    CHECK(ids(readySteps(s, {}, {})) == QStringList{"part"});
    CHECK(ids(readySteps(s, {"part"}, {"part"})) == (QStringList{"mesh", "coarse"}));
    CHECK(ids(readySteps(s, {"part", "coarse"}, {"part", "mesh", "coarse"})) == QStringList{"solve-coarse"});
    CHECK(ids(readySteps(s, {"part", "mesh", "coarse"}, {"part", "mesh", "coarse"})) == (QStringList{"solve", "solve-coarse"}));
    CHECK(stepsAfter(s, "mesh") == QStringList{"solve"});
    CHECK(stepsAfter(s, "part") == (QStringList{"mesh", "solve", "coarse", "solve-coarse"}));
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
