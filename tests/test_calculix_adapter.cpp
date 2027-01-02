// gf-calculix, the CalculiX toolkit's adapter (toolkits spec, sections 4
// and 5): given a job folder it writes the deck into work/, runs ccx
// there, says its progress as JSON lines, and leaves the results in
// results/. Run here with a stand-in ccx (fake_ccx.cpp) that replays
// what ccx 2.23 wrote for box-setup, so the test needs no ccx; the job is
// box-setup's, so the replayed results fit its mesh.

#include "calculix/FrdReader.h"
#include "calculix/FrdToVtk.h"
#include "calculix/HeatFlow.h"
#include "calculix/InpSets.h"
#include "core/Job.h"
#include "core/MaterialCard.h"
#include "core/Setup.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>

#include <vtkFieldData.h>
#include <vtkStringArray.h>
#include <vtkDataAssembly.h>
#include <vtkDoubleArray.h>
#include <vtkHDFReader.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkPoints.h>

#include <cmath>
#include <csignal>
#include <cstdio>
#include <functional>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/types.h>
#include <unistd.h>
#endif

using namespace gf::core;

#if !defined(GF_FIXTURES) || !defined(GF_ADAPTER) || !defined(GF_STUDY)
#error "GF_FIXTURES, GF_ADAPTER and GF_STUDY must be defined"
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

const QString fixtures = GF_FIXTURES;

// A fixture's job (box-setup's unless named), written into `folder`;
// `change` may alter its set-up first.
bool makeJob(const QString &folder, const QString &fixture = "box-setup",
             const std::function<void(QJsonObject &)> &change = {}, const QString &job = "tension",
             const QString &geometry = "box.step", int throughWall = 2)
{
    QFile f(fixtures + "/calculix/" + fixture + "/" + job + ".json");
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QJsonObject json = QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject();
    if (change)
        change(json);
    QString error;
    Setup setup = readSetup(json, &error);
    fillFromCards(setup, fixtures, &error);
    gf::mesh::Recipe recipe{5, 2};
    recipe.throughWall = throughWall;
    recipe.apart = !setup.contacts.empty();
    ResultsSeries mesh = gf::mesh::meshStep(fixtures + "/step/" + geometry, recipe, &error);
    gf::mesh::addGroupSets(mesh, setup, &error);
    return writeSolveJob(folder, "structural.static", setup, json, fixtures, mesh, &error);
}

struct Run {
    int exitCode = -1;
    std::vector<QJsonObject> lines;  // standard output, one JSON object each
    QStringList notJson;
};

Run run(const QString &job, const QString &ccx, const QString &fail = {}, const QString &from = "box-setup",
        const QString &fixtureJob = "tension")
{
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("GF_CCX", ccx);
    env.insert("FAKE_CCX_FROM", fixtures + "/calculix/" + from);
    env.insert("FAKE_CCX_JOB", fixtureJob);
    if (!fail.isEmpty())
        env.insert("FAKE_CCX_FAIL", fail);
    p.setProcessEnvironment(env);
    p.start(GF_ADAPTER, {job});
    p.waitForFinished(60000);
    Run r;
    r.exitCode = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    for (const QByteArray &line : p.readAllStandardOutput().split('\n')) {
        if (line.trimmed().isEmpty())
            continue;
        const QJsonDocument d = QJsonDocument::fromJson(line);
        if (d.isObject() && d.object().contains("type"))
            r.lines.push_back(d.object());
        else
            r.notJson << QString::fromUtf8(line);
    }
    return r;
}

const QJsonObject *first(const Run &r, const QString &type, const QString &level = {})
{
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == type && (level.isEmpty() || o["level"].toString() == level))
            return &o;
    return nullptr;
}

const QString fake = QString(GF_FAKE_CCX);

} // namespace

// After ccx, reading and writing its results takes a while on a long run
// (a minute for 52 increments, 2026-11-19): each part said as it starts,
// so the job never sits silent (tenet 7), and in order: ccx done, the
// results read, the file written, then the file named.
CASE(the_adapter_says_what_it_does_after_ccx)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path()));
    const Run r = run(dir.path(), fake);
    CHECK(r.exitCode == 0);
    QStringList said;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "log" && o["level"].toString() == "info")
            said << o["text"].toString();
        else if (o["type"].toString() == "file" && o["role"].toString().isEmpty())
            said << "(file)";
    const qsizetype done = said.indexOf("ccx finished; reading its results (job.frd)");
    const qsizetype write = said.indexOf("writing the results for ParaView: 1 time point");
    CHECK(done >= 0 && write > done);
    CHECK(write >= 0 && said.indexOf("(file)") > write);
    if (done < 0 || write < 0)
        std::printf("  (said: %s)\n", qPrintable(said.join(" | ")));
}

CASE(a_job_is_solved_and_its_results_left_in_results)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path()));
    const Run r = run(dir.path(), fake);
    CHECK(r.exitCode == 0);
    CHECK(r.notJson.isEmpty());  // standard output is the protocol only
    for (const QString &l : r.notJson)
        std::printf("  (not JSON: %s)\n", qPrintable(l));
    const QDir d(dir.path());
    CHECK(d.exists("work/job.inp") && d.exists("work/mesh.inp"));
    CHECK(d.exists("work/job.frd") && d.exists("work/ccx.log"));  // ccx's own files kept
    CHECK(d.exists("results/results.vtkhdf") && d.exists("results/results.json"));
    const QJsonObject *file = nullptr, *deck = nullptr;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "file")
            (o["role"].toString() == "deck" ? deck : file) = &o;
    CHECK(file && (*file)["path"].toString() == "results/results.vtkhdf");
    // The deck is said as soon as it is written, before ccx runs.
    CHECK(deck && (*deck)["path"].toString() == "work/job.inp");
    CHECK(deck && first(r, "progress") && deck < first(r, "progress"));
}

CASE(a_failing_ccx_still_says_its_deck)
{
    // The deck matters most when the solve fails: it is said all the same.
    QTemporaryDir dir;
    makeJob(dir.path());
    const Run r = run(dir.path(), fake, "1");
    bool deck = false;
    for (const QJsonObject &o : r.lines)
        deck = deck || (o["type"].toString() == "file" && o["role"].toString() == "deck"
                        && o["path"].toString() == "work/job.inp");
    CHECK(r.exitCode != 0 && deck);
}

CASE(progress_is_said_as_the_increments_finish)
{
    QTemporaryDir dir;
    makeJob(dir.path());
    const Run r = run(dir.path(), fake);
    bool done = false;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "progress" && o["fraction"].toDouble() == 1.0
            && o["text"].toString() == "step 1, increment 1")
            done = true;
    CHECK(done);
}

CASE(the_results_say_who_solved_them_and_hold_the_sets)
{
    QTemporaryDir dir;
    makeJob(dir.path());
    run(dir.path(), fake);
    QFile f(QDir(dir.path()).filePath("results/results.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject j = QJsonDocument::fromJson(f.readAll()).object();
    CHECK(j["format"].toString() == "gridforge-results");
    CHECK(j["toolkit"].toString() == "calculix");
    CHECK(j["solver"].toString() == "CalculiX Version 2.23");
    CHECK(j["trust"].toString() == "solved");
    CHECK(j["time points"].toArray() == QJsonArray({1.0}));  // box-setup: one increment, at 1
    CHECK(j["files"].toArray() == QJsonArray({"results/results.vtkhdf"}));
    CHECK(j["deck"].toString() == "work/job.inp");  // for a study opened later
    CHECK(j["provenance"].toArray().size() > 2);
    CHECK(j["units"].toString() == "mm-N-s");

    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(QDir(dir.path()).filePath("results/results.vtkhdf").toUtf8().constData());
    reader->Update();
    auto *pdc = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    CHECK(pdc && pdc->GetDataAssembly());
    QStringList names;
    if (pdc && pdc->GetDataAssembly()) {
        vtkDataAssembly *a = pdc->GetDataAssembly();
        std::function<void(int)> walk = [&](int node) {
            names << a->GetNodeName(node);
            for (int child : a->GetChildNodes(node, false))
                walk(child);
        };
        walk(0);
    }
    CHECK(names.contains("Pulled") && names.contains("Steel_part") && names.contains("Model"));
    // Opened elsewhere, the file itself says what its numbers are in.
    auto *g = pdc ? vtkUnstructuredGrid::SafeDownCast(pdc->GetPartition(0, 0)) : nullptr;
    auto *said = g ? vtkStringArray::SafeDownCast(g->GetFieldData()->GetAbstractArray("provenance")) : nullptr;
    CHECK(said && said->LookupValue("units: mm-N-s (lengths in mm, forces in N, times in s, stresses and pressures in MPa, "
                                    "temperatures in K, heat flows in mW)") >= 0);
}

CASE(a_failing_ccx_is_said_with_its_own_words)
{
    QTemporaryDir dir;
    makeJob(dir.path());
    const Run r = run(dir.path(), fake, "1");
    CHECK(r.exitCode == 1);
    const QJsonObject *error = first(r, "log", "error");
    CHECK(error && (*error)["text"].toString().contains("*ERROR reading *MATERIAL"));
    CHECK(!QDir(dir.path()).exists("results/results.vtkhdf"));
}

CASE(ccx_giving_up_on_radiation_is_said_with_what_to_do)
{
    QTemporaryDir hot, cold;
    CHECK(makeJob(hot.path(), "column-radiating", {}, "radiating", "column.step", 0) && makeJob(cold.path()));
    const Run r = run(hot.path(), fake, "cutbacks", "column-radiating", "radiating"), plain = run(cold.path(), fake, "cutbacks");
    const QJsonObject *error = first(r, "log", "error"), *other = first(plain, "log", "error");
    CHECK(r.exitCode == 1 && error && (*error)["text"].toString().contains("too many cutbacks"));
    CHECK(error && (*error)["text"].toString().endsWith("make the step one over time, long enough to settle"));
    CHECK(other && !(*other)["text"].toString().contains("radiation"));
}

CASE(an_error_ccx_prints_is_a_failure_whatever_its_exit_code)
{
    // Defensive: no ccx has been seen to print *ERROR and exit 0; if one
    // does, its results are not passed on.
    QTemporaryDir dir;
    makeJob(dir.path());
    const Run r = run(dir.path(), fake, "quiet");
    CHECK(r.exitCode == 1);
    CHECK(!QDir(dir.path()).exists("results/results.vtkhdf"));
}

CASE(progress_follows_the_steps)
{
    // box-twosteps, solved by ccx 2.23: total time 1 after step 1, 2 after
    // step 2, so half way, then done.
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "box-twosteps"));
    const Run r = run(dir.path(), fake, {}, "box-twosteps");
    QStringList progress;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "progress")
            progress << QString("%1 %2").arg(o["fraction"].toDouble()).arg(o["text"].toString());
    CHECK(progress == QStringList({"0.5 step 1, increment 1", "1 step 2, increment 1"}));
}

CASE(progress_follows_each_steps_own_period)
{
    // box-twosteps with its first step's period set to 2. The stand-in
    // replays ccx's rows for period 1, so step 1 ends at step time 1: half
    // of its period, a quarter of the solve. Total time over the step
    // count said a half (review 2026-11-28).
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "box-twosteps", [](QJsonObject &o) {
        QJsonArray steps = o["steps"].toArray();
        QJsonObject first = steps[0].toObject();
        first["increments"] = QJsonObject{{"period", 2}};
        steps[0] = first;
        o["steps"] = steps;
    }));
    const Run r = run(dir.path(), fake, {}, "box-twosteps");
    QStringList progress;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "progress")
            progress << QString("%1 %2").arg(o["fraction"].toDouble()).arg(o["text"].toString());
    CHECK(progress == QStringList({"0.25 step 1, increment 1", "1 step 2, increment 1"}));
}

CASE(a_plastic_block_is_included_from_where_ccx_runs)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "box-setup", [](QJsonObject &o) {
        QJsonObject materials = o["materials"].toObject(), steel = materials["Steel"].toObject();
        steel["plastic"] = "materials/tensense-ro-plastic.inp";
        materials["Steel"] = steel;
        o["materials"] = materials;
    }));
    run(dir.path(), fake);
    QFile deck(QDir(dir.path()).filePath("work/job.inp"));
    CHECK(deck.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(deck.readAll());
    CHECK(text.contains("*INCLUDE, INPUT=../materials/Steel-plastic.inp\n"));
    CHECK(QFileInfo(QDir(dir.path()).filePath("work/../materials/Steel-plastic.inp")).isFile());
    CHECK(text.contains("*STEP, NLGEOM"));
}

CASE(a_frequency_run_lists_its_modes_in_hertz)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "column-frequency", {}, "ring", "column.step", 0));
    const Run r = run(dir.path(), fake, {}, "column-frequency", "ring");
    CHECK(r.exitCode == 0);
    QFile f(QDir(dir.path()).filePath("results/results.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonArray names = QJsonDocument::fromJson(f.readAll()).object()["time point names"].toArray();
    CHECK(names.size() == 6 && names[0] == "mode 1, 209.2576 Hz" && names[2] == "mode 3, 1296.702 Hz");
    // And in the job's log, one line a mode: the table of frequencies.
    QStringList said;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "log")
            said << o["text"].toString();
    CHECK(said.contains("mode 1, 209.2576 Hz: moves 62 % of the mass along x") && said.contains("mode 6, 3569.305 Hz: moves 7 % of the mass along y")
          && said.contains("the 6 modes together move 87 % of the mass along x, 87 % along y, 0 % along z"));
}

CASE(only_the_modes_in_the_range_are_kept_by_their_own_numbers)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "column-frequency", [](QJsonObject &setup) {
        QJsonArray steps = setup["steps"].toArray();
        QJsonObject step = steps[0].toObject();
        step["from"] = 1000;
        step["to"] = 5000;
        steps[0] = step;
        setup["steps"] = steps;
    }, "ring", "column.step", 0));
    const Run r = run(dir.path(), fake, {}, "column-frequency", "ring");
    CHECK(r.exitCode == 0);
    QFile f(QDir(dir.path()).filePath("results/results.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject report = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonArray names = report["time point names"].toArray(), modes = report["modes"].toArray();
    CHECK(names.size() == 4 && names[0] == "mode 3, 1296.702 Hz" && names[3] == "mode 6, 3569.305 Hz");
    CHECK(modes.size() == 4 && modes[0]["mode"] == 3 && std::abs(modes[0]["frequency"].toDouble() - 1296.702) < 0.001
          && std::abs(modes[0]["share of mass"]["x"].toDouble() - 0.19) < 0.005);
    QStringList said, warned;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "log")
            (o["level"].toString() == "warning" ? warned : said) << o["text"].toString();
    CHECK(said.contains("mode 3, 1296.702 Hz: moves 19 % of the mass along x") && !said.join('\n').contains("mode 1,"));
    CHECK(warned.contains("the 6 lowest modes looked through end at 3569.3 Hz: there may be more from 1000 Hz up to 5000 Hz; ask for more modes"));
}

// The column's base at 120 C, its top at 40 by a film: 2000 mW through it
// (by hand: 100 K over 200 / 50 + 1 / 1 on 100 mm2).
CASE(a_heat_run_says_the_heat_through_each_held_face)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "column-heat", {}, "heat", "column.step", 0));
    const Run r = run(dir.path(), fake, {}, "column-heat", "heat");
    CHECK(r.exitCode == 0);
    QFile f(QDir(dir.path()).filePath("results/results.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject heat = QJsonDocument::fromJson(f.readAll()).object()["heat"].toObject();
    const QJsonArray held = heat["held"].toArray();
    CHECK(heat["unit"] == "mW" && held.size() == 1);  // the film's face is not held
    const QJsonObject base = held.at(0).toObject();
    CHECK(base["group"] == "Base" && base["temperature"].toDouble() == 393.15);
    CHECK(std::abs(base["heat in"].toDouble() - 2000) < 0.1);
    QStringList said;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "log")
            said << o["text"].toString();
    CHECK(said.contains(QString::fromUtf8("Base, held at 120 \u00b0C: 2000 mW into the part")));
}

// The column's base at 120 C from the first moment, kept at four times: a row
// to each in its table, and what was largest, and when.
CASE(a_warming_column_is_kept_as_a_table_over_time)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "column-warming", {}, "warming", "column.step", 0));
    const Run r = run(dir.path(), fake, {}, "column-warming", "warming");
    CHECK(r.exitCode == 0);
    QFile f(QDir(dir.path()).filePath("results/results.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject heat = QJsonDocument::fromJson(f.readAll()).object()["heat"].toObject(),
                      over = heat["over time"].toObject();
    CHECK(over["duration"].toDouble() == 2000 && over["steps"].toInt() == 105);
    QFile csv(QDir(dir.path()).filePath(over["table"].toString()));
    CHECK(csv.open(QIODevice::ReadOnly));
    QString error;
    const gf::core::TimeTable t = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &error);
    CHECK(t.heads == QStringList({"time s", "hottest K", "coldest K", "average K", "heat in at Base mW"}));
    CHECK(t.rows() == 4 && t.columns[0][3] == 2000 && std::abs(t.columns[1][0] - 393.15) < 1e-3);
    // Heat in, by hand k A 100 / L times 2 sum exp(-b^2 a t): 905.9 mW after
    // 2000 s.
    CHECK(t.rows() == 4 && std::abs(t.columns[4][3] / 905.9 - 1) < 0.02);
    // What ccx brings to balance there is heat; "force residual: 0" was said.
    QStringList balanced;
    double most = 0;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "metric") {
            balanced << o["name"].toString();
            most = std::max(most, o["value"].toDouble());
        }
    CHECK(balanced.size() == 210 && balanced.count("heat residual") == 210 && most == 9683);
    // The log says when.
    QStringList said;
    for (const QJsonObject &o : r.lines)
        if (o["type"].toString() == "log")
            said << o["text"].toString();
    CHECK(said.filter(QRegularExpression(QString::fromUtf8("^at 2000 s: Base, held at 120 \u00b0C: 9[0-9.]+ mW into the part$"))).size() == 1);
    CHECK(said.filter(QRegularExpression(QString::fromUtf8("^on average 10[0-9.]+ \u00b0C at its end, 2000 s$"))).size() == 1);
    if (said.filter("on average").size() == 1)
        std::printf("  (%s)\n", qPrintable(said.filter("on average").first()));
}

// From its steady state: the times said are from when it began to cool.
CASE(a_column_cooling_from_its_steady_state_starts_at_nought)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "column-cooling", {}, "cooling", "column.step", 0));
    const Run r = run(dir.path(), fake, {}, "column-cooling", "cooling");
    CHECK(r.exitCode == 0);
    QFile f(QDir(dir.path()).filePath("results/results.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    CHECK(o["time points"].toArray() == QJsonArray({500, 1000, 1500, 2000}));
    CHECK(o["heat"]["over time"]["started from"] == "the steady state of its first moment");
    double most = 0;
    for (const QJsonObject &line : r.lines)
        if (line["type"].toString() == "progress")
            most = std::max(most, line["fraction"].toDouble());
    CHECK(std::abs(most - 1) < 1e-9);
}

// A ball held at 120 C all over, 2000 mW made inside it: 2000 mW out. ccx's
// own sum at the held nodes is 1558, the heat made at them left out.
CASE(heat_made_inside_leaves_whole_through_the_held_face)
{
    QFile f(fixtures + "/calculix/ball-source/source.json");
    CHECK(f.open(QIODevice::ReadOnly));
    QString error;
    const Setup setup = readSetup(QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject(), &error);
    ResultsSeries s = gf::calculix::toSeries(
        gf::calculix::readFrd(fixtures + "/calculix/ball-source/source.frd"), "source.frd", &error);
    gf::calculix::addSets(s, gf::calculix::readInpSets(fixtures + "/calculix/ball-source/mesh.inp"), "mesh.inp");
    const auto held = gf::calculix::heatThroughHeld(s, setup, s);  // the results hold the mesh too
    CHECK(held.size() == 1 && std::abs(held[0].flow + 2000) < 0.5);
    if (held.size() == 1)
        std::printf("  (the ball: %.3f mW)\n", held[0].flow);
}

// Two faces with an edge between them: the edge's nodes counted once.
CASE(heat_at_an_edge_two_held_faces_share_is_counted_once)
{
    ResultsSeries s;
    auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
    vtkNew<vtkPoints> points;
    vtkNew<vtkDoubleArray> rfl;
    rfl->SetName("RFL");
    for (double v : {1.0, 2.0, 4.0}) {
        points->InsertNextPoint(v, 0, 0);
        rfl->InsertNextValue(-v);
    }
    g->SetPoints(points);
    g->GetPointData()->AddArray(rfl);
    s.points.push_back({1, g, {}});
    s.sets = {{"LEFT", true, {0, 1}}, {"Right", true, {1, 2}}};
    AnalysisStep step;
    step.kind = "heat";
    for (const char *name : {"Left", "Right"}) {
        Load l;
        l.kind = Load::Kind::Temperature;
        l.group = name;
        l.temperature = 293.15;
        step.loads.push_back(l);
    }
    Setup setup;
    setup.steps = {step};
    const auto held = gf::calculix::heatThroughHeld(s, setup, s);
    CHECK(held.size() == 2 && held[0].flow == -3 && held[1].flow == -4 && held[1].shared == 1);
    CHECK(gf::calculix::heldHeatWords(held[1], Units::MetreNewtonSecond)
          == QString::fromUtf8("Right, held at 20 \u00b0C: 4 W out of the part (1 of its nodes counted with a face before it)"));
    setup.steps.front().kind = "static";
    CHECK(gf::calculix::heatThroughHeld(s, setup, s).empty());
}

CASE(the_equations_are_solved_in_one_thread_unless_more_are_asked_for)
{
    // Debian's ccx has SPOOLES in threads, which is wrong now and then (its bug 1155316).
    QTemporaryDir dir;
    CHECK(makeJob(dir.path()));
    const QString told = dir.filePath("threads");
    auto threads = [&] {
        CHECK(run(dir.path(), fake).exitCode == 0);
        QFile f(told);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString("no file");
    };
    qunsetenv("CCX_NPROC_EQUATION_SOLVER");
    qputenv("FAKE_CCX_THREADS", told.toUtf8());
    CHECK(threads() == "1");
    qputenv("CCX_NPROC_EQUATION_SOLVER", "4");
    CHECK(threads() == "4");
    qunsetenv("CCX_NPROC_EQUATION_SOLVER");
    qunsetenv("FAKE_CCX_THREADS");
}

CASE(a_step_of_the_decks_own_is_not_counted_among_the_studys)
{
    // Two blocks that rub: the deck has an empty step ahead. ccx's second step
    // (box-twosteps' rows) is then the study's only one.
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "box-contact", [](QJsonObject &o) {
        QJsonArray pairs = o["contact"].toArray();
        QJsonObject pair = pairs[0].toObject();
        pair["friction"] = 0.3;
        pairs[0] = pair;
        o["contact"] = pairs;
    }, "push", "twoboxes.step"));
    QStringList progress;
    for (const QJsonObject &o : run(dir.path(), fake, {}, "box-twosteps").lines) {
        if (o["type"].toString() == "progress")
            progress << QString("%1 %2").arg(o["fraction"].toDouble()).arg(o["text"].toString());
        if (o["type"].toString() == "metric")
            CHECK(o["text"].toString().startsWith("step 1, "));
    }
    CHECK(progress == QStringList({"1 step 1, increment 1"}));
    if (progress != QStringList({"1 step 1, increment 1"}))
        std::printf("  (said: %s)\n", qPrintable(progress.join(" | ")));
}

CASE(a_ccx_without_the_repairs_is_said_to_miss_buckling_loads)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "column-buckle", {}, "buckle", "column.step", 0));
    run(dir.path(), fake, {}, "column-buckle", "buckle");
    QFile f(QDir(dir.path()).filePath("results/results.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonArray beware = QJsonDocument::fromJson(f.readAll()).object()["warnings"].toArray();
    CHECK(beware.size() == 1 && beware[0].toString().startsWith("step Buckle: this ccx does not carry GridForge's repairs, and misses"));
}

CASE(a_buckling_run_names_its_modes_in_its_report)
{
    // results.json says what each time point is (toolkits spec 4): the
    // static solution, then each mode with its buckling factor.
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "column-buckle", {}, "buckle", "column.step", 0));
    const Run r = run(dir.path(), fake, {}, "column-buckle", "buckle");
    CHECK(r.exitCode == 0);
    QFile f(QDir(dir.path()).filePath("results/results.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject j = QJsonDocument::fromJson(f.readAll()).object();
    CHECK(j["time points"].toArray().size() == 4);
    CHECK(j["time point names"].toArray()
          == QJsonArray({"static, under the buckling load", "buckling mode 1, factor 10813.54",
                         "buckling mode 2, factor 10813.65", "buckling mode 3, factor 95786.14"}));
    // An increment needs none: box-setup's report has no such list.
    QTemporaryDir plain;
    makeJob(plain.path());
    run(plain.path(), fake);
    QFile g(QDir(plain.path()).filePath("results/results.json"));
    CHECK(g.open(QIODevice::ReadOnly) && !QJsonDocument::fromJson(g.readAll()).object().contains("time point names"));
}

CASE(a_foam_reaches_the_deck_through_the_job)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "box-setup", [](QJsonObject &o) {
        QJsonObject materials = o["materials"].toObject(), steel = materials["Steel"].toObject();
        steel.remove("card");
        steel.remove("values");
        steel["hyperfoam"] = QJsonArray{QJsonObject{{"mu", 0.164}, {"alpha", 8.88}, {"nu", 0.1}}};
        materials["Steel"] = steel;
        o["materials"] = materials;
    }));
    run(dir.path(), fake);
    QFile deck(QDir(dir.path()).filePath("work/job.inp"));
    CHECK(deck.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(deck.readAll());
    CHECK(text.contains("*HYPERFOAM, N=2\n0.164, 8.88, 0, 1, 0.1, 0\n"));
}

CASE(a_foam_past_its_test_is_told_with_its_results)
{
    // The stand-in gives box-setup's own answer: a bar pulled by a thousandth. Fitted
    // to a test that pulled by none, it stays inside the hundredth let by; held to a bar
    // solved for real in ccx_presses_a_foam_past_its_test_and_it_is_told.
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "box-setup", [](QJsonObject &o) {
        QJsonObject materials = o["materials"].toObject(), steel = materials["Steel"].toObject();
        steel.remove("card");
        steel.remove("values");
        steel["hyperfoam"] = QJsonArray{QJsonObject{{"mu", 0.164}, {"alpha", 8.88}, {"nu", 0.1}}};
        steel["fitted to"] = QJsonObject{{"file", "inputs/foam.csv"}, {"how", "1 term, within 1 %"}, {"pressed by", 0.5}, {"pulled by", 0}};
        materials["Steel"] = steel;
        o["materials"] = materials;
    }));
    run(dir.path(), fake);
    QFile deck(QDir(dir.path()).filePath("work/job.inp")), report(QDir(dir.path()).filePath("results/results.json"));
    CHECK(deck.open(QIODevice::ReadOnly) && report.open(QIODevice::ReadOnly));
    CHECK(QString::fromUtf8(deck.readAll()).contains("a hyperfoam fitted to inputs/foam.csv: 1 term, within 1 %"));
    CHECK(!report.readAll().contains("past the test"));
}

// Starts `program args` with the stand-in ccx made slow; returns once a
// line holding `ready` has been printed (or 20 s have passed).
// Whether the process of that id still runs.
bool alive(qint64 pid)
{
#ifdef _WIN32
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid));
    if (!h)
        return false;
    const bool running = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
    CloseHandle(h);
    return running;
#else
    return ::kill(pid_t(pid), 0) == 0;
#endif
}

struct Slow {
    QProcess p;
    QByteArray out;
    bool start(const QString &program, const QStringList &args, const QByteArray &ready)
    {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GF_CCX", fake);
        env.insert("FAKE_CCX_FROM", fixtures + "/calculix/box-setup");
        env.insert("FAKE_CCX_SLOW", "60");
        p.setProcessEnvironment(env);
        p.start(program, args);
        for (int k = 0; k < 200 && !out.contains(ready); ++k) {
            p.waitForReadyRead(100);
            out += p.readAllStandardOutput();
        }
        return out.contains(ready);
    }
    void finish(int ms)
    {
        p.waitForFinished(ms);
        out += p.readAllStandardOutput();
    }
};

CASE(a_solve_is_cancelled_by_sigterm_and_says_so)
{
    // The application stops a toolkit with SIGTERM (toolkits spec, 5):
    // the adapter stops ccx, keeps its files, says where it had got to,
    // leaves no results and exits with 3.
#ifdef _WIN32
    // No SIGTERM on Windows: its Stop is still to be made (ROADMAP,
    // Windows and macOS), as ctrl_c_cancels_... says.
    std::printf("  (not on Windows: no SIGTERM)\n");
    return;
#endif
    QTemporaryDir dir;
    makeJob(dir.path());
    Slow s;
    CHECK(s.start(GF_ADAPTER, {dir.path()}, "step 1, increment 1"));
    QElapsedTimer clock;
    clock.start();
    s.p.terminate();
    s.finish(15000);
    CHECK(s.p.state() == QProcess::NotRunning && clock.elapsed() < 10000);
    CHECK(s.p.exitStatus() == QProcess::NormalExit && s.p.exitCode() == 3);
    CHECK(s.out.contains(R"("text":"cancelled: ccx stopped after step 1, increment 1")"));
    const QDir d(dir.path());
    CHECK(!d.exists("results/results.vtkhdf"));
    CHECK(d.exists("work/job.inp") && d.exists("work/job.sta"));  // kept
}

// Ctrl+C in a terminal reaches every program of it, the adapter too: a
// cancel, not a failed solve (review 2026-12-23).
CASE(ctrl_c_reaching_the_adapter_is_a_cancel)
{
#ifdef _WIN32
    std::printf("  (not on Windows: no SIGINT to another process)\n");
#else
    QTemporaryDir dir;
    makeJob(dir.path());
    Slow s;
    CHECK(s.start(GF_ADAPTER, {dir.path()}, "step 1, increment 1"));
    ::kill(static_cast<pid_t>(s.p.processId()), SIGINT);
    s.finish(15000);
    CHECK(s.p.exitStatus() == QProcess::NormalExit && s.p.exitCode() == 3);
    CHECK(s.out.contains(R"("text":"cancelled: ccx stopped after step 1, increment 1")"));
#endif
}

// Review 2026-11-28: a Stop that came as the solver ended was lost. ccx
// done, the adapter read and wrote the results, and ended 0 with them
// offered, as if no Stop had been asked for.
CASE(a_cancel_as_ccx_ends_is_a_cancel_and_offers_no_results)
{
#ifdef _WIN32
    // The stand-in's SIGTERM to the adapter: none on Windows (as above).
    std::printf("  (not on Windows: no SIGTERM)\n");
    return;
#endif
    QTemporaryDir dir;
    makeJob(dir.path());
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("GF_CCX", fake);
    env.insert("FAKE_CCX_FROM", fixtures + "/calculix/box-setup");
    env.insert("FAKE_CCX_TERM_PARENT", "1");
    p.setProcessEnvironment(env);
    p.start(GF_ADAPTER, {dir.path()});
    p.waitForFinished(60000);
    const QByteArray out = p.readAllStandardOutput();
    CHECK(p.exitStatus() == QProcess::NormalExit && p.exitCode() == 3);
    CHECK(out.contains(R"("text":"cancelled: )"));
    CHECK(!out.contains(R"("type":"file","path":"results/)") && !out.contains(R"("path":"results/results.vtkhdf")"));
    const QDir d(dir.path());
    CHECK(d.exists("work/job.frd") && d.exists("work/job.inp"));  // kept, as every cancel keeps them
    if (p.exitCode() != 3)
        std::printf("  (exit %d)\n", p.exitCode());
}

// A killed adapter takes its ccx with it (ports, 2026-12-14): on Windows,
// QProcess::terminate() does nothing to a console program and kill() ends
// the adapter alone, so ccx went on solving, holding the files and output
// the adapter had been handed (the walkthrough's logs locked on CI). The
// same on Linux when the adapter is killed rather than asked to stop.
CASE(a_killed_adapter_takes_its_ccx_with_it)
{
#ifdef Q_OS_MACOS
    // No way for a child to follow its parent's end on macOS: what is
    // asked of the adapter there is SIGTERM, which it passes on.
    std::printf("  (not on macOS: no parent-death signal)\n");
    return;
#else
    QTemporaryDir dir;
    makeJob(dir.path());
    const QString pidFile = dir.filePath("ccx.pid");
    qputenv("FAKE_CCX_PIDFILE", pidFile.toLocal8Bit());
    Slow s;
    const bool started = s.start(GF_ADAPTER, {dir.path()}, "step 1, increment 1");
    qunsetenv("FAKE_CCX_PIDFILE");
    CHECK(started);
    QFile f(pidFile);
    CHECK(f.open(QIODevice::ReadOnly));
    const qint64 ccx = f.readAll().trimmed().toLongLong();
    f.close();
    CHECK(ccx > 0 && alive(ccx));
    s.p.kill();
    s.finish(15000);
    QElapsedTimer clock;
    clock.start();
    while (alive(ccx) && clock.elapsed() < 10000)
        QThread::msleep(100);
    CHECK(!alive(ccx));
    if (alive(ccx))
        std::printf("  (ccx %lld still running)\n", ccx);
#endif
}

CASE(ctrl_c_cancels_a_solve_from_the_command_line)
{
#ifdef _WIN32
    // No signal from one process to another on Windows: its Stop is still
    // to be made (ROADMAP, Windows and macOS).
    std::printf("  (not on Windows: no SIGINT to another process)\n");
    return;
#else
    QTemporaryDir dir;
    Slow s;
    CHECK(s.start(GF_STUDY,
                  {"solve", fixtures + "/calculix/box-setup/tension.json", fixtures + "/step/box.step", "--size",
                   "5", "--order", "2", "-o", dir.path()},
                  "step 1, increment 1"));
    QElapsedTimer clock;
    clock.start();
    ::kill(static_cast<pid_t>(s.p.processId()), SIGINT);
    s.finish(15000);
    CHECK(s.p.state() == QProcess::NotRunning);
    CHECK(s.p.exitCode() == 3);
    // The toolkit asked, not killed: it said where ccx had got to, at once.
    CHECK(s.out.contains("cancelled: ccx stopped after step 1, increment 1"));
    CHECK(clock.elapsed() < 9000);
    CHECK(!QDir(dir.path()).exists("results/results.vtkhdf"));
#endif
}

// The stand-in answers as the released ccx does, which gets this wrong.
CASE(shaking_parts_in_contact_is_refused_with_a_ccx_that_gets_it_wrong)
{
    QTemporaryDir dir;
    CHECK(makeJob(dir.path(), "box-setup", [](QJsonObject &setup) {
        setup["materials"] = QJsonObject{
            {"Steel", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"Density", 7.85e-9}}}}}};
        QJsonArray steps = setup["steps"].toArray();
        QJsonObject still = steps[0].toObject(), shaken = still;
        still["loads"] = shaken["loads"] = QJsonArray{QJsonObject{{"group", "Pulled"}, {"force", QJsonObject{{"x", 10}}}}};
        still["output"] = shaken["output"] = QJsonArray{"displacement"};
        for (const char *key : {"supports", "raw", "increments", "nonlinear geometry"})
            shaken.remove(key);
        shaken["name"] = "Shaken", shaken["kind"] = "frequency response", shaken["preload"] = true;
        shaken["from"] = 5, shaken["to"] = 500, shaken["damping"] = 0.02;
        setup["steps"] = QJsonArray{still, shaken};
        setup["contact"] = QJsonArray{QJsonObject{{"between", QJsonArray{"Side", "Pulled"}}, {"stiffness", 1e6}}};
    }));
    const Run r = run(dir.path(), GF_FAKE_CCX);
    CHECK(r.exitCode == 2 && !r.lines.empty());
    const QString said = r.lines.empty() ? QString() : QString::fromUtf8(QJsonDocument(r.lines.back()).toJson());
    if (!said.contains("needs the CalculiX that GridForge ships"))
        std::printf("%s\n", qPrintable(said));
    CHECK(said.contains("step Shaken: shaking parts in contact, or bolted, needs the CalculiX that GridForge ships") && said.contains("This is Version 2.23"));
}

CASE(no_ccx_is_said_before_anything_runs)
{
    QTemporaryDir dir;
    makeJob(dir.path());
    const Run r = run(dir.path(), "/no/such/ccx");
    CHECK(r.exitCode == 2);
    const QJsonObject *error = first(r, "log", "error");
    CHECK(error && (*error)["text"].toString() == "ccx not found: /no/such/ccx");
}

CASE(the_ccx_beside_the_adapter_is_found_without_being_named)
{
    // The AppImage's toolkit folder: the adapter and ccx side by side, no
    // GF_CCX, no ccx on PATH (David, 2026-11-18: ccx is bundled).
    QTemporaryDir dir, kit;
    makeJob(dir.path());
#ifdef _WIN32
    const QString exe = ".exe";
#else
    const QString exe;
#endif
    CHECK(QFile::copy(GF_ADAPTER, kit.filePath("gf-calculix" + exe)) && QFile::copy(fake, kit.filePath("ccx" + exe)));
    for (const QString &f : {"gf-calculix" + exe, "ccx" + exe})
        QFile(kit.filePath(f)).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove("GF_CCX");
#ifndef _WIN32
    // No ccx on PATH. On Windows the PATH is kept: the copied adapter finds
    // its libraries by it, and no ccx is installed there.
    env.insert("PATH", "/usr/bin:/bin");
#endif
    env.insert("FAKE_CCX_FROM", fixtures + "/calculix/box-setup");
    p.setProcessEnvironment(env);
    p.start(kit.filePath("gf-calculix" + exe), {dir.path()});
    p.waitForFinished(60000);
    CHECK(p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0);
    CHECK(QFile::exists(dir.filePath("results/results.vtkhdf")));
    CHECK(QString(p.readAllStandardOutput()).contains(kit.filePath("ccx" + exe)));  // said which ran
}

CASE(a_folder_that_is_not_a_job_is_refused)
{
    QTemporaryDir dir;
    const Run r = run(dir.path(), fake);
    CHECK(r.exitCode == 2);
    const QJsonObject *error = first(r, "log", "error");
    CHECK(error && (*error)["text"].toString().startsWith("no job.json in "));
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
