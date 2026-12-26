// gf-study sweep and gf-study parameters, run as a user runs them, on the
// box study with the stand-in ccx (which gives the same results for every
// case: what is tested is that each case is made, kept and accounted for).

#include "box_study.h"

#include "core/Sweep.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <QThread>

#include <cstdio>
#ifndef Q_OS_WIN
#include <csignal>
#endif

namespace {
int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

struct Ran {
    int code = -1;
    QString said;
};
Ran gfStudy(const QStringList &arguments)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(GF_STUDY, arguments);
    if (!p.waitForFinished(120000))
        return {};
    return {p.exitCode(), QString::fromUtf8(p.readAll()).replace("\r\n", "\n")};
}

void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(text);
}
QByteArray text(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
QJsonObject json(const QString &path) { return QJsonDocument::fromJson(text(path)).object(); }

QByteArray plan(const char *parameters)
{
    return QByteArray(R"({"format": "gridforge-parameter-study", "version": "1.0", "study": "box-tension",
        "parameters": [)") + parameters + "]}";
}
const char *moduli = R"({"name": "stiffness", "item": "material:Steel", "field": "YoungsModulus",
                         "values": [100000, 200000, 300000]})";

void every_case_is_kept_and_a_second_go_leaves_them()
{
    BoxStudy box;
    const QDir dir(box.dir.path());
    const QByteArray before = text(box.folder + "/study.json");
    put(dir.filePath("plan.json"), plan(moduli));
    const QStringList sweep{"sweep", dir.filePath("plan.json"), "-o", dir.filePath("out"), "--jobs", "3"};
    Ran r = gfStudy(sweep);
    if (r.code != 0)
        std::printf("%s\n", qPrintable(r.said));
    CHECK(r.code == 0 && r.said.contains("3 of 3 cases solved"));
    CHECK(text(box.folder + "/study.json") == before && !QFile::exists(box.folder + "/steps"));
    const QStringList table = QString::fromUtf8(text(dir.filePath("out/table.csv"))).split('\n', Qt::SkipEmptyParts);
    CHECK(table.size() == 4);
    CHECK(table.value(0) == "case,stiffness (MPa),state,largest displacement (mm),largest von Mises stress (MPa),why");
    CHECK(table.value(2).startsWith("2,200000,solved,"));
    const QJsonObject kept = json(dir.filePath("out/sweep.json"));
    CHECK(kept["cases"].toArray().size() == 3 && !kept["fingerprint"].toString().isEmpty());
    const QJsonObject second = kept["cases"].toArray()[1].toObject();
    CHECK(second["folder"].toString() == "cases/002" && second["state"].toString() == "solved");
    CHECK(second["parameters"].toObject()["stiffness"].toDouble() == 200000);
    CHECK(second["results"].toObject()["largest displacement"].toObject()["value"].toDouble() > 0);
    CHECK(json(dir.filePath("out/cases/003/study.json"))["setup"].toObject()["materials"].toObject()["Steel"]
              .toObject()["values"].toObject()["YoungsModulus"].toDouble() == 300000);
    // Read back as the window reads it.
    const gf::core::SweepTable t = gf::core::readSweepTable(dir.filePath("out"));
    CHECK(t.parameters == QStringList{"stiffness (MPa)"} && t.cases.size() == 3);
    CHECK(t.quantities == (QStringList{"largest displacement (mm)", "largest von Mises stress (MPa)"}));
    CHECK(t.cases[1].values == std::vector<double>{200000} && t.cases[1].gave.at("largest displacement (mm)") > 0);
    CHECK(QFile::exists(t.cases[1].folder + "/study.json") && !t.fingerprint.isEmpty());
    r = gfStudy(sweep);
    CHECK(r.code == 0);
    CHECK(QDir(dir.filePath("out/cases/001/steps/solve/runs")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() == 1);
}

// The same from a FreeCAD file, whose dimensions have units and are drawn by
// FreeCAD (here its stand-in): a length it cannot build fails that case.
void a_freecad_files_dimension_is_varied()
{
    qputenv("GF_FREECADCMD", GF_FAKE_FREECADCMD);
    BoxStudy box;
    const QDir dir(box.dir.path());
    qputenv("GF_FAKE_STEP", (box.folder + "/box.step").toUtf8());
    put(dir.filePath("box.FCStd"), "a FreeCAD file");
    Ran r = gfStudy({"parameters", dir.filePath("box.FCStd")});
    CHECK(r.code == 0 && r.said.contains("\"constant\": \"VarSet.length\"   10 mm"));
    const char *length = R"({"name": "length", "geometry": "part", "script": "box.FCStd",
                             "constant": "VarSet.length", "values": [10, -1, 99, 12]})";
    put(dir.filePath("plan.json"), plan(length));
    const QStringList sweep{"sweep", dir.filePath("plan.json"), "-o", dir.filePath("out")};
    r = gfStudy(sweep);
    const QStringList table = QString::fromUtf8(text(dir.filePath("out/table.csv"))).split('\n', Qt::SkipEmptyParts);
    if (table.size() != 5)
        std::printf("%s\n", qPrintable(r.said));
    CHECK(r.code == 1 && table.size() == 5);
    CHECK(table.value(0).startsWith("case,length (mm),state,") && table.value(1).startsWith("1,10,solved,"));
    CHECK(table.value(2).startsWith("2,-1,failed,") && table.value(2).contains("Length of box too small"));
    // FreeCAD's end fails the case it was at, and the next has a new one.
    CHECK(table.value(3).startsWith("3,99,failed,") && table.value(3).contains("ended without an answer"));
    CHECK(table.value(4).startsWith("4,12,solved,"));
    const QJsonObject drawn = json(dir.filePath("out/cases/001/geometry/box.FCStd.json"));
    CHECK(drawn["drawn by"].toString() == "FreeCAD 0.0.0");
    CHECK(drawn["constants"].toObject()["VarSet.length"].toDouble() == 10);
    CHECK(json(dir.filePath("out/sweep.json"))["inputs"].toArray()[0].toObject()["unit"].toString() == "mm");
    // Again: drawn already, whoever drew it.
    const QDateTime was = QFileInfo(dir.filePath("out/cases/001/box.step")).lastModified();
    r = gfStudy(sweep);
    CHECK(QFileInfo(dir.filePath("out/cases/001/box.step")).lastModified() == was);
    put(dir.filePath("plan.json"), plan(R"({"name": "r", "geometry": "part", "script": "box.FCStd",
                                             "constant": "VarSet.r", "values": [1]})"));
    r = gfStudy(sweep);
    CHECK(r.code == 1 && r.said.contains("box.FCStd has no dimension VarSet.r that can be set; it has VarSet.length"));
}

// The second case cannot keep its runs: a file stands where their folder goes.
void a_case_that_fails_is_said_and_the_others_go_on()
{
    BoxStudy box;
    const QDir dir(box.dir.path());
    put(dir.filePath("plan.json"), plan(moduli));
    put(dir.filePath("out/sweep.json"), "{}");
    put(dir.filePath("out/cases/002/steps"), "in the way");
    const Ran r = gfStudy({"sweep", dir.filePath("plan.json"), "-o", dir.filePath("out")});
    CHECK(r.code == 1 && r.said.contains("2 of 3 cases solved"));
    CHECK(r.said.contains("stiffness 200000: failed: "));
    const QJsonArray cases = json(dir.filePath("out/sweep.json"))["cases"].toArray();
    CHECK(cases.size() == 3 && cases[0].toObject()["state"].toString() == "solved");
    CHECK(cases[1].toObject()["state"].toString() == "failed" && !cases[1].toObject()["why"].toString().isEmpty());
    CHECK(!cases[1].toObject().contains("results"));
    CHECK(cases[2].toObject()["state"].toString() == "solved");
}

void a_sweep_that_cannot_be_right_is_refused_before_anything_runs()
{
    BoxStudy box;
    const QDir dir(box.dir.path());
    auto refused = [&](const QByteArray &p, const QString &out, const QString &why) {
        put(dir.filePath("plan.json"), p);
        const Ran r = gfStudy({"sweep", dir.filePath("plan.json"), "-o", dir.filePath(out)});
        if (r.code != 1 || !r.said.contains(why))
            std::printf("  said: %s\n", qPrintable(r.said));
        return r.code == 1 && r.said.contains(why) && !QFile::exists(dir.filePath(out + "/cases"));
    };
    CHECK(refused(plan(moduli), "box-tension/out", "sweep copies the study; -o is a folder outside it"));
    put(dir.filePath("mine/letter.txt"), "kept");
    CHECK(refused(plan(moduli), "mine", "holds something else"));
    CHECK(refused(plan(R"({"name": "a", "item": "material:Wood", "field": "YoungsModulus", "values": [1]})"), "o",
                  "case 1: parameter \"a\": "));
    CHECK(refused(plan(R"({"name": "nu", "item": "material:Steel", "field": "PoissonRatio", "values": [0.3, 0.7]})"), "o",
                  "case 2: "));
    // A constant Gmsh would not take from outside: every case the same.
    put(dir.filePath("box.geo"), "r = 2;\nBox(1) = {0, 0, 0, r, 20, 30};\n");
    CHECK(refused(plan(R"({"name": "r", "geometry": "part", "script": "box.geo", "constant": "r", "values": [1, 2]})"), "o",
                  "box.geo has no DefineConstant[ r = ... ]"));
}

// The box drawn 10, 12 and then 10 long with a hole through it, which has a
// face more: that case's groups cannot be trusted.
void a_geometry_is_drawn_for_each_case_and_other_faces_are_caught()
{
    if (QStandardPaths::findExecutable("gmsh").isEmpty() && !qEnvironmentVariableIsSet("GF_GMSH")) {
        std::printf("  (skipped: no gmsh)\n");
        return;
    }
    BoxStudy box;
    const QDir dir(box.dir.path());
    put(dir.filePath("box.geo"), "SetFactory(\"OpenCASCADE\");\nDefineConstant[ long = 10, hole = 0 ];\n"
                                 "Box(1) = {0, 0, 0, long, 20, 30};\nIf (hole > 0)\n"
                                 "  Cylinder(2) = {5, 10, -1, 0, 0, 32, hole};\n"
                                 "  BooleanDifference{ Volume{1}; Delete; }{ Volume{2}; Delete; }\nEndIf\n");
    const QByteArray p = QByteArray(plan(R"({"name": "long", "geometry": "part", "script": "box.geo", "constant": "long",
         "values": [10, 12, 10]}, {"name": "hole", "geometry": "part", "script": "box.geo", "constant": "hole",
         "values": [0, 0, 3]})")).replace("\"parameters\"", "\"cases\": \"listed\", \"parameters\"");
    put(dir.filePath("plan.json"), p);
    const QStringList sweep{"sweep", dir.filePath("plan.json"), "-o", dir.filePath("out"), "--jobs", "3"};
    // Gmsh runs any command a script holds: not before it is allowed.
    Ran r = gfStudy(sweep);
    CHECK(r.code == 1 && r.said.contains("has not been allowed to: gf-study trust ") && !QFile::exists(dir.filePath("out/cases")));
    r = gfStudy({"trust", dir.filePath("plan.json")});
    CHECK(r.code == 0 && r.said.contains("allowed to run, until it changes: "));
    r = gfStudy(sweep);
    const QJsonArray cases = json(dir.filePath("out/sweep.json"))["cases"].toArray();
    if (cases.size() != 3 || cases[1].toObject()["state"].toString() != "solved")
        std::printf("%s\n", qPrintable(r.said));
    CHECK(r.code == 1 && cases.size() == 3);
    CHECK(cases[0].toObject()["state"].toString() == "solved" && cases[1].toObject()["state"].toString() == "solved");
    CHECK(cases[2].toObject()["state"].toString() == "failed");
    CHECK(cases[2].toObject()["why"].toString().startsWith("its geometry has 7 faces and 1 solids, case 1's 6 and 1"));
    CHECK(json(dir.filePath("out/cases/002/geometry/box.geo.json"))["constants"].toObject()["long"].toDouble() == 12);
    // Again: drawn already, so nothing is out of date.
    const QByteArray drawn = text(dir.filePath("out/cases/002/box.step"));
    CHECK(drawn != text(box.folder + "/box.step"));
    gfStudy(sweep);
    CHECK(text(dir.filePath("out/cases/002/box.step")) == drawn);
    CHECK(QDir(dir.filePath("out/cases/002/steps/solve/runs")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() == 1);
    // Changed, it is asked about again.
    put(dir.filePath("box.geo"), text(dir.filePath("box.geo")) + "SystemCall \"echo\";\n");
    CHECK(gfStudy(sweep).said.contains("has not been allowed to"));
}

// Another plan in the same folder wrote over the table that was there (review
// 2026-12-26). The same one again adds none.
void a_table_of_another_plan_is_kept_beside_the_new_one()
{
    BoxStudy box;
    const QDir dir(box.dir.path());
    const QStringList sweep{"sweep", dir.filePath("plan.json"), "-o", dir.filePath("out")};
    put(dir.filePath("plan.json"), plan(moduli));
    gfStudy(sweep);
    const QByteArray first = text(dir.filePath("out/table.csv"));
    gfStudy(sweep);
    CHECK(!first.isEmpty() && !QFile::exists(dir.filePath("out/table-1.csv")));
    put(dir.filePath("plan.json"), plan(QString(moduli).replace("300000", "250000").toUtf8().constData()));
    const Ran r = gfStudy(sweep);
    CHECK(r.said.contains("is kept as table-1.csv") && text(dir.filePath("out/table-1.csv")) == first);
    CHECK(text(dir.filePath("out/table.csv")) != first && QFile::exists(dir.filePath("out/sweep-1.json")));
}

#ifndef Q_OS_WIN
// By the paths' text alone, a folder reached through a link was outside the
// study, and the mesh check's cleaning took the study's geometry (review
// 2026-12-26). And a folder that holds something else is left alone.
void a_mesh_check_is_kept_out_of_the_study_and_of_others_folders()
{
    BoxStudy box;
    const QDir dir(box.dir.path());
    CHECK(QFile::link(box.folder, dir.filePath("link")));
    const QByteArray part = text(box.folder + "/box.step");
    Ran r = gfStudy({"converge", box.folder, "-o", dir.filePath("link/check")});
    CHECK(r.code == 1 && r.said.contains("-o is a folder outside it"));
    r = gfStudy({"converge", dir.filePath("link"), "-o", box.folder});
    CHECK(r.code == 1 && !part.isEmpty() && text(box.folder + "/box.step") == part);
    put(dir.filePath("mine/letter.txt"), "kept");
    r = gfStudy({"converge", box.folder, "-o", dir.filePath("mine")});
    CHECK(r.code == 1 && r.said.contains("holds something else") && text(dir.filePath("mine/letter.txt")) == "kept");
    put(dir.filePath("plan.json"), plan(moduli));
    r = gfStudy({"sweep", dir.filePath("plan.json"), "-o", dir.filePath("link/out")});
    CHECK(r.code == 1 && r.said.contains("-o is a folder outside it"));
}
#endif

#ifndef Q_OS_WIN  // where a program cannot be asked to stop, only ended
// Stopped while its first cases solve (a stand-in that waits 60 s): soon
// over, no solver left, what it had is kept, and gone on with next time.
void a_sweep_stopped_ends_its_solvers_and_goes_on_later()
{
    BoxStudy box;
    const QDir dir(box.dir.path());
    put(dir.filePath("plan.json"), plan(moduli));
    const QString pidFile = dir.filePath("ccx.pid");
    const QStringList sweep{"sweep", dir.filePath("plan.json"), "-o", dir.filePath("out"), "--jobs", "1"};
    QProcess p;
    QProcessEnvironment slow = QProcessEnvironment::systemEnvironment();
    slow.insert("FAKE_CCX_SLOW", "60");
    slow.insert("FAKE_CCX_PIDFILE", pidFile);
    p.setProcessEnvironment(slow);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(GF_STUDY, sweep);
    for (int i = 0; i < 300 && text(pidFile).trimmed().isEmpty(); ++i)
        p.waitForFinished(100);
    const int solver = text(pidFile).trimmed().toInt();
    CHECK(solver > 0 && ::kill(solver, 0) == 0);
    p.terminate();
    CHECK(p.waitForFinished(20000));
    CHECK(p.exitStatus() == QProcess::NormalExit && p.exitCode() == 3);
    CHECK(QString::fromUtf8(p.readAll()).contains("stopped; run it again to go on"));
    for (int i = 0; i < 50 && ::kill(solver, 0) == 0; ++i)
        QThread::msleep(100);
    CHECK(::kill(solver, 0) != 0);
    const gf::core::SweepTable t = gf::core::readSweepTable(dir.filePath("out"));
    CHECK(t.cases.size() == 3 && t.cases[0].state == "not run" && t.cases[0].why == "stopped");
    CHECK(gfStudy(sweep).code == 0);
    CHECK(gf::core::readSweepTable(dir.filePath("out")).cases[0].state == "solved");
}
#endif

void what_may_vary_is_listed_as_a_plan_names_it()
{
    BoxStudy box;
    const Ran r = gfStudy({"parameters", box.folder});
    CHECK(r.code == 0);
    CHECK(r.said.contains("\"item\": \"material:Steel\", \"field\": \"YoungsModulus\""));
}
} // namespace

int main()
{
    qputenv("GF_CCX", GF_FAKE_CCX);
    QTemporaryDir trust;
    qputenv("GF_TRUSTED_TOOLKITS", trust.filePath("trusted.json").toLocal8Bit());
    qputenv("FAKE_CCX_FROM", GF_FIXTURES "/calculix/box-setup");
    a_table_of_another_plan_is_kept_beside_the_new_one();
    every_case_is_kept_and_a_second_go_leaves_them();
    a_case_that_fails_is_said_and_the_others_go_on();
    a_sweep_that_cannot_be_right_is_refused_before_anything_runs();
    a_geometry_is_drawn_for_each_case_and_other_faces_are_caught();
    a_freecad_files_dimension_is_varied();
#ifndef Q_OS_WIN
    a_mesh_check_is_kept_out_of_the_study_and_of_others_folders();
    a_sweep_stopped_ends_its_solvers_and_goes_on_later();
#endif
    what_may_vary_is_listed_as_a_plan_names_it();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
