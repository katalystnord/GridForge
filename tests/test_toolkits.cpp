// Toolkits (docs/specs/toolkits-v1.md): every toolkit, the shipped CalculiX
// and OpenFOAM ones included, is a folder with a toolkit.json, reached
// through the same door. These cases read the manifests, say which toolkit
// can do what a study needs and why another cannot, and refuse a broken
// manifest with its reason.

#include "core/StudyRun.h"
#include "core/ToolkitTrust.h"
#include "core/JobRunner.h"
#include "core/Signals.h"
#include "core/Toolkit.h"

#include <QFileInfo>
#include <QFile>
#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <QTimer>
#include <QEventLoop>
#include <QTemporaryDir>

#include <csignal>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using namespace gf::core;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif
#ifndef GF_SHIPPED_TOOLKITS
#error "GF_SHIPPED_TOOLKITS must point at toolkits/"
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

QString fixture(const char *rel) { return QString(GF_FIXTURES) + "/toolkits/" + rel; }

// A fixture's launcher, as a toolkit's command finds it: `name` on Linux
// and macOS (a shell script), `name`.cmd beside it on Windows.
QString launcher(const QString &folder, const QString &name)
{
#ifdef Q_OS_WIN
    return QDir(folder).absoluteFilePath(name + ".cmd");
#else
    return QDir(folder).absoluteFilePath(name);
#endif
}

// The shell a scripted toolkit runs in: sh as found on the PATH, as
// Windows has no /bin/sh (Git's sh there).
QString shell()
{
    const QString found = QStandardPaths::findExecutable("sh");
    return found.isEmpty() ? QStringLiteral("/bin/sh") : found;
}

const Offer *offerFor(const std::vector<Offer> &offers, const QString &id)
{
    for (const auto &o : offers)
        if (o.toolkit->id == id)
            return &o;
    return nullptr;
}

} // namespace

CASE(the_shipped_calculix_and_openfoam_manifests_are_read)
{
    const ToolkitSet set = findToolkits({GF_SHIPPED_TOOLKITS});
    CHECK(set.problems.isEmpty());
    const Toolkit *ccx = set.find("calculix");
    const Toolkit *of = set.find("openfoam");
    CHECK(ccx && ccx->name == "CalculiX");
    CHECK(of && of->name == QString::fromUtf8("OpenFOAM®"));
    // OpenCFD's Disclaimer travels with the toolkit, to be shown with it.
    CHECK(of && of->notices.size() == 2
          && of->notices[0].startsWith("This offering is not approved or endorsed by OpenCFD"));
    // Since 2026-12-12 its one stage is what gf-openfoam does: a static
    // solid solve (OpenFOAM's solidDisplacement), linear elastic; since
    // 2026-12-13 a steady laminar flow too (incompressibleFluid).
    CHECK(of && of->stages.size() == 1 && of->stages[0].stage == "solve"
          && of->stages[0].kinds == (QStringList{"structural.static", "fluid.incompressible.steady",
                                                         "fluid.incompressible.transient"})
          && of->stages[0].features.isEmpty());
    // Gmsh: a mesh stage, its program named so it can be looked for.
    const Toolkit *gmsh = set.find("gmsh");
    CHECK(gmsh && gmsh->name == "Gmsh" && gmsh->stages.size() == 1 && gmsh->stages[0].stage == "mesh");
    CHECK(gmsh && gmsh->requirements.size() == 1 && gmsh->requirements[0].oneOf == QStringList{"gmsh"});
}

CASE(the_shipped_toolkits_are_found_beside_the_program_first)
{
    // Installed (the AppImage, the .deb): <bin>/../lib/gridforge/toolkits
    // (programs, so lib, not share: Debian policy), and only
    // that: the source tree a build was made from is on the building machine
    // alone, and a toolkit there would replace the installed one of its
    // name (found running the AppImage, 2026-11-18). Else the source tree.
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("usr/bin");
    QDir(dir.path()).mkpath("usr/lib/gridforge/toolkits");
    QDir(dir.path()).mkpath("source/toolkits");
    const QString bin = dir.filePath("usr/bin"), source = dir.filePath("source/toolkits");
    CHECK((shippedToolkitFolders(bin, source) == QStringList{QDir::cleanPath(dir.filePath("usr/lib/gridforge/toolkits"))}));
    CHECK((shippedToolkitFolders(dir.filePath("elsewhere"), source) == QStringList{source}));
    CHECK(shippedToolkitFolders(dir.filePath("elsewhere"), dir.filePath("gone")).isEmpty());
}

CASE(a_toolkit_is_offered_only_for_what_it_declares)
{
    const ToolkitSet set = findToolkits({GF_SHIPPED_TOOLKITS});
    const auto offers = set.offers("solve", "structural.static", {"plasticity"});
    const Offer *ccx = offerFor(offers, "calculix");
    const Offer *of = offerFor(offers, "openfoam");
    CHECK(ccx && ccx->can);
    // OpenFOAM solves it, elastic only: offered, but not with plasticity.
    CHECK(of && !of->can && of->why.contains("plasticity"));
}

CASE(a_missing_feature_is_named)
{
    const ToolkitSet set = findToolkits({GF_SHIPPED_TOOLKITS, fixture("elastic-only/..")});
    const auto offers = set.offers("solve", "structural.static", {"plasticity"});
    const Offer *e = offerFor(offers, "elastic-only");
    CHECK(e && !e->can && e->why.contains("plasticity"));
}

CASE(a_surrogate_says_it_is_one)
{
    const ToolkitSet set = findToolkits({fixture("ann-surrogate/..")});
    const auto offers = set.offers("solve", "structural.static", {"plasticity"});
    const Offer *ann = offerFor(offers, "ann-surrogate");
    CHECK(ann && ann->can && ann->trust == "surrogate");
}

CASE(a_broken_manifest_is_refused_with_its_reason)
{
    const ToolkitSet set = findToolkits({fixture("")});
    for (const char *id : {"no-command", "bad-stage", "no-job", "bad-trust"})
        CHECK(set.find(id) == nullptr);
    const QString all = set.problems.join("\n");
    CHECK(all.contains("no-command") && all.contains("no command"));
    CHECK(all.contains("bad-stage") && all.contains("\"simulate\""));
    CHECK(all.contains("no-job") && all.contains("{job}"));
    CHECK(all.contains("bad-trust") && all.contains("\"guessed\""));
    // The good ones in the same folder are still read.
    CHECK(set.find("elastic-only") != nullptr);
}

CASE(a_later_folder_overrides_an_earlier_one_and_says_so)
{
    const ToolkitSet set = findToolkits({fixture("override-a"), fixture("override-b")});
    const Toolkit *t = set.find("calculix");
    CHECK(t && t->command.value(0) == "second");
    CHECK(set.notes.join("\n").contains("calculix"));
}

CASE(a_toolkit_whose_programs_are_missing_says_which)
{
    const ToolkitSet set = findToolkits({fixture("needs-missing/..")});
    const Toolkit *t = set.find("needs-missing");
    CHECK(t != nullptr);
    if (!t)
        return;
    const Availability a = availability(*t);
    CHECK(!a.ready);
    CHECK(a.missing.contains("no-such-program-gf-test"));
    // Its own program, in its folder, is found there.
    CHECK(!a.missing.contains("run"));
}

CASE(a_required_program_may_be_named_by_the_environment)
{
    // GF_<PROGRAM> names where a required program is (toolkits spec,
    // section 3): ccx from FreeCAD's Flatpak, say, through a wrapper.
    const ToolkitSet set = findToolkits({fixture("needs-missing/..")});
    const Toolkit *t = set.find("needs-missing");
    CHECK(t);
    if (!t)
        return;
    qputenv("GF_NO_SUCH_PROGRAM_GF_TEST", launcher(fixture("needs-missing"), "run").toLocal8Bit());
    CHECK(availability(*t).ready);
    qputenv("GF_NO_SUCH_PROGRAM_GF_TEST", "/no/such/file");
    CHECK(!availability(*t).ready);  // named, but not there: still missing
    qunsetenv("GF_NO_SUCH_PROGRAM_GF_TEST");
    CHECK(!availability(*t).ready);
}

// GF_<PROGRAM> means one thing wherever it is read (review 2026-11-28: the
// window read GF_GMSH as a path only, so a name on PATH left Gmsh "not
// installed", while the adapter looked the same name up and ran it). A
// value with a "/" is a path; a bare name is looked up on PATH.
CASE(a_program_named_by_the_environment_means_the_same_everywhere)
{
    const QString sh = QStandardPaths::findExecutable("sh");
    CHECK(!sh.isEmpty());
    qunsetenv("GF_NO_SUCH_PROGRAM_GF_TEST");
    CHECK(!namedProgram("no-such-program-gf-test"));  // not named: each finds it its own way
    qputenv("GF_NO_SUCH_PROGRAM_GF_TEST", "sh");
    CHECK(namedProgram("no-such-program-gf-test") == sh);
    const ToolkitSet set = findToolkits({fixture("needs-missing/..")});
    const Toolkit *t = set.find("needs-missing");
    CHECK(t && availability(*t).ready);  // the window offers what the adapter would run
    qputenv("GF_NO_SUCH_PROGRAM_GF_TEST", sh.toLocal8Bit());
    CHECK(namedProgram("no-such-program-gf-test") == sh);
    qputenv("GF_NO_SUCH_PROGRAM_GF_TEST", "/no/such/file");
    CHECK(namedProgram("no-such-program-gf-test") == QString());  // named, and not there
    qputenv("GF_NO_SUCH_PROGRAM_GF_TEST", "no-such-name-on-path-gf");
    CHECK(namedProgram("no-such-program-gf-test") == QString());
    qunsetenv("GF_NO_SUCH_PROGRAM_GF_TEST");
}

CASE(the_protocol_lines_are_read_by_type)
{
    // toolkits spec, section 5: one JSON object per line; anything else is
    // the log, kept as text.
    ProtocolLine p = readProtocolLine(R"({"type": "progress", "fraction": 0.42, "text": "step 1, increment 7"})");
    CHECK(p.type == ProtocolLine::Type::Progress && p.fraction == 0.42 && p.text == "step 1, increment 7");
    p = readProtocolLine(R"({"type": "metric", "name": "force residual", "value": 3.1e-5, "text": "iteration 2"})");
    CHECK(p.type == ProtocolLine::Type::Metric && p.name == "force residual" && p.value == 3.1e-5
          && p.text == "iteration 2");
    p = readProtocolLine(R"({"type": "log", "level": "warning", "text": "PE below 0"})");
    CHECK(p.type == ProtocolLine::Type::Log && p.level == "warning" && p.text == "PE below 0");
    p = readProtocolLine(R"({"type": "file", "path": "results/results.vtkhdf"})");
    CHECK(p.type == ProtocolLine::Type::File && p.path == "results/results.vtkhdf" && p.role.isEmpty());
    // A file with a role: the toolkit's deck, shown, not taken for results.
    p = readProtocolLine(R"({"type": "file", "path": "work/job.inp", "role": "deck"})");
    CHECK(p.type == ProtocolLine::Type::File && p.path == "work/job.inp" && p.role == "deck");
    p = readProtocolLine("ccx printed this");
    CHECK(p.type == ProtocolLine::Type::Other && p.text == "ccx printed this");
    p = readProtocolLine(R"({"type": "something new"})");
    CHECK(p.type == ProtocolLine::Type::Other && p.text == R"({"type": "something new"})");
}

CASE(a_metric_says_its_target_and_is_kept_by_name_in_order)
{
    // A metric may name the value its solver works down to (a residual's
    // control): drawn as the plot's dashed line, said in the log.
    ProtocolLine p = readProtocolLine(
        R"({"type": "metric", "name": "pressure residual", "value": 0.02, "target": 1e-5, "text": "iteration 1"})");
    CHECK(p.type == ProtocolLine::Type::Metric && p.target && *p.target == 1e-5);
    CHECK(metricLogText(p) == "pressure residual: 0.02 (iteration 1), to 1e-05");
    ProtocolLine q = readProtocolLine(R"({"type": "metric", "name": "force residual", "value": 0.6952, "text": "x"})");
    CHECK(!q.target);
    CHECK(metricLogText(q) == "force residual: 0.6952 (x)");
    // Kept as series, each name in the order it first came, its values in
    // the order they came.
    std::vector<MetricSeries> series;
    ProtocolLine u = p;
    u.name = "velocity residual";
    u.value = 0.5;
    u.target = 1e-6;
    addMetric(series, u);
    addMetric(series, p);
    u.value = 0.25;
    addMetric(series, u);
    addMetric(series, readProtocolLine(R"({"type": "log", "level": "info", "text": "not a metric"})"));
    CHECK(series.size() == 2);
    if (series.size() == 2) {
        CHECK(series[0].name == "velocity residual" && series[0].values == (std::vector<double>{0.5, 0.25})
              && series[0].target == 1e-6);
        CHECK(series[1].name == "pressure residual" && series[1].values == (std::vector<double>{0.02})
              && series[1].target == 1e-5);
    }
}

CASE(the_command_names_the_job_folder)
{
    const ToolkitSet set = findToolkits({fixture("needs-missing/..")});
    const Toolkit *t = set.find("needs-missing");
    CHECK(t != nullptr);
    if (!t)
        return;
    const QStringList argv = commandFor(*t, "/tmp/job 1");
    CHECK(argv.size() == 2);
    CHECK(argv.value(0) == launcher(fixture("needs-missing"), "run"));
    CHECK(argv.value(1) == "/tmp/job 1");
}

namespace {

// Until the runner says its job ended, at most 10 s, in an event loop.
// (A loop of processEvents(AllEvents, 10) does not wait: it returns at
// once when nothing is pending, so 500 of them took under a millisecond,
// and a sanitized run's toolkit was sometimes not done by then.)
void waitForEnd(JobRunner &runner, const bool &done)
{
    if (done)
        return;
    QEventLoop loop;
    QObject::connect(&runner, &JobRunner::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    loop.exec();
}

} // namespace

CASE(a_deck_said_after_the_results_is_not_taken_for_them)
{
    // A toolkit may say its files in any order; only a file without a role
    // is the results (toolkits spec, section 5).
    Toolkit t;
    t.command = {shell(), "-c",
                 R"(echo '{"type": "file", "path": "results/r.vtkhdf"}'; )"
                 R"(echo '{"type": "file", "path": "work/job.inp", "role": "deck"}')",
                 "{job}"};
    JobRunner runner;
    QString results;
    bool done = false;
    QObject::connect(&runner, &JobRunner::finished, [&](int, const QString &r, bool) {
        results = r;
        done = true;
    });
    QString error;
    CHECK(runner.start(t, QDir::tempPath(), &error));
    waitForEnd(runner, done);
    CHECK(done && results == QDir(QDir::tempPath()).absoluteFilePath("results/r.vtkhdf"));
}

namespace {

// The runner's lines and results for a toolkit that runs `script`.
struct Ran {
    std::vector<ProtocolLine> lines;
    QString results;
    bool done = false;
};
Ran runScript(const QString &script, const QString &job)
{
    Toolkit t;
    t.command = {shell(), "-c", script, "{job}"};
    JobRunner runner;
    Ran ran;
    QObject::connect(&runner, &JobRunner::line, [&](const ProtocolLine &l) { ran.lines.push_back(l); });
    QObject::connect(&runner, &JobRunner::finished, [&](int, const QString &r, bool) {
        ran.results = r;
        ran.done = true;
    });
    QString error;
    CHECK(runner.start(t, job, &error));
    waitForEnd(runner, ran.done);
    return ran;
}

} // namespace

// A toolkit's results are in its job folder (toolkits spec, section 5):
// one named outside it is not opened as the results, and is said (review
// 2026-11-28: "/etc/x" and "../../x" were taken).
CASE(results_named_outside_the_job_folder_are_not_taken)
{
    QTemporaryDir dir;
    for (const char *path : {"/etc/hostname", "../../elsewhere.vtkhdf"}) {
        const Ran r = runScript(QString(R"(echo '{"type": "file", "path": "%1"}')").arg(path), dir.path());
        CHECK(r.done && r.results.isEmpty());
        bool said = false;
        for (const ProtocolLine &l : r.lines)
            said = said || (l.type == ProtocolLine::Type::Log && l.level == "error"
                            && l.text == QString("the results named outside the job folder are not taken: %1").arg(path));
        CHECK(said);
    }
}

// Anything a toolkit writes to its standard error is kept as its log
// (toolkits spec, section 5): a Python toolkit's traceback was lost
// (review 2026-11-28: it went to GridForge's own standard error).
CASE(a_toolkits_standard_error_is_kept_as_its_log)
{
    QTemporaryDir dir;
    const Ran r = runScript(R"(echo 'Traceback (most recent call last):' >&2; echo 'ValueError: no mesh' >&2; exit 1)",
                            dir.path());
    CHECK(r.done);
    QStringList logged;
    for (const ProtocolLine &l : r.lines)
        if (l.type == ProtocolLine::Type::Log)
            logged << l.level + ": " + l.text;
    // As "info": standard error is also where progress bars and warnings
    // go; the Job dock keeps it all, and a failed run points there.
    CHECK(logged == (QStringList{"info: Traceback (most recent call last):", "info: ValueError: no mesh"}));
}

// Where its installers put a program, looked in last: the latest version of
// the first place that has one, and the adapter told which.
CASE(a_program_is_found_where_its_installer_puts_it)
{
    QTemporaryDir dir;
    auto put = [&](const QString &path) {
        const QString file = dir.filePath(path);
        QDir().mkpath(QFileInfo(file).absolutePath());
        QFile f(file);
        CHECK(f.open(QIODevice::WriteOnly) && f.write("x") == 1);
        f.close();
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        return file;
    };
    // .exe: what runs on Windows is told by its name, elsewhere by its mode.
    const QString nine = put("opt/foam9/platforms/a/bin/run-gf.exe"), fourteen = put("opt/foam14/platforms/a/bin/run-gf.exe"),
                  other = put("usr/lib/v2512/other-gf.exe");
    QDir().mkpath(dir.filePath("opt/foam20/platforms"));  // an install half removed
    const QString first = dir.filePath("opt/foam*/platforms/*/bin/run-gf.exe"), second = dir.filePath("usr/lib/v*/other-gf.exe");
    CHECK(programInPlaces({first, second}) == fourteen);
    CHECK(programInPlaces({second, first}) == other);
    CHECK(programInPlaces({dir.filePath("none/*/run-gf.exe"), second}) == other);
    CHECK(programInPlaces({}).isEmpty() && programInPlaces({dir.filePath("none/*/x")}).isEmpty());

    Toolkit t;
    t.folder = dir.path();
    t.command = {QStandardPaths::findExecutable("sh")};
    ToolkitRequirement r;
    r.oneOf = QStringList{"run-gf", "other-gf"};
    t.requirements = {r};
    CHECK(!availability(t).ready && namedByPlaces(t).empty());
    t.requirements[0].places = QStringList{first, second};
    CHECK(availability(t).ready);
    CHECK(namedByPlaces(t) == (std::map<QString, QString>{{"GF_RUN_GF", fourteen}}));
    // One the user names comes first, and is missing if it is not there.
    qputenv("GF_OTHER_GF", nine.toLocal8Bit());
    CHECK(availability(t).ready && namedByPlaces(t).empty());
    qputenv("GF_OTHER_GF", "/no/such/file");
    CHECK(!availability(t).ready && namedByPlaces(t).empty());
    qunsetenv("GF_OTHER_GF");
}

// A step solved by the toolkit it names or not at all: with CalculiX not
// found and OpenFOAM there, the window ran a study that names CalculiX
// with OpenFOAM's solid solver (2026-12-23).
CASE(the_toolkit_a_step_names_is_the_one_that_solves_it)
{
    ToolkitSet set;
    for (const char *id : {"first", "second"}) {
        Toolkit t;
        t.id = id, t.name = QString(id).toUpper(), t.folder = QDir::tempPath();
        t.command = QStringList{QStandardPaths::findExecutable("sh")};
        ToolkitStage stage;
        stage.stage = "solve", stage.kinds = QStringList{"structural.static"};
        t.stages = {stage};
        set.toolkits.push_back(t);
    }
    QString why;
    auto solver = [&](const char *id, const char *kind = "structural.static") {
        const Toolkit *t = namedToolkit(set, id, "solve", kind, &why);
        return t ? t->id : QString();
    };
    CHECK(solver("first") == "first" && solver("second") == "second" && solver("") == "first");
    CHECK(solver("third").isEmpty() && why == "the toolkit third does not solve structural.static");
    ToolkitRequirement r;
    r.oneOf = QStringList{"no-such-program-gf-test"};
    set.toolkits[0].requirements = {r};
    CHECK(solver("first").isEmpty() && why == "FIRST cannot solve here: not found: no-such-program-gf-test");
    CHECK(solver("second") == "second");
}

// The version of a program a toolkit runs (ccx 2.23) is part of what a
// step is made from (study spec 2.2): a requirement may say how to ask
// it, and the answer is read by its pattern.
CASE(a_required_programs_version_is_asked_as_its_manifest_says)
{
    const QString root = QString(GF_FIXTURES) + "/toolkit-versions";
    const ToolkitSet set = findToolkits({root});
    const Toolkit *t = set.find("versioned");
    CHECK(t);
    if (!t)
        return;
    CHECK(t->requirements.size() == 1 && t->requirements[0].versionArguments == QStringList{"--version"});
    CHECK(t->stages.size() == 1 && t->stages[0].repeatable);
    qputenv("GF_FAKEPROG", launcher(root, "fakeprog").toLocal8Bit());
    std::map<QString, QString> v = programVersions(*t);
    CHECK(v.size() == 1 && v["fakeprog"] == "3.1.4");
    qputenv("GF_FAKEPROG", "/no/such/fakeprog");
    v = programVersions(*t);
    CHECK(v.size() == 1 && v["fakeprog"].isNull());  // not found: no version, not a made-up one
    qunsetenv("GF_FAKEPROG");
    // A stage that says nothing of repeating is not taken as repeatable.
    const ToolkitSet found = findToolkits({fixture("elastic-only/..")});  // kept: find points into it
    const Toolkit *elastic = found.find("elastic-only");
    CHECK(elastic && !elastic->stages.empty() && !elastic->stages[0].repeatable);
}

// The shipped toolkits ask their programs' versions: ccx says "This is
// Version 2.23" to -v (ccx 2.23 from FreeCAD's Flatpak, 2026-12-10), and
// the stand-in ccx the same.
CASE(the_shipped_toolkits_ask_their_programs_versions)
{
    const ToolkitSet set = findToolkits({GF_SHIPPED_TOOLKITS});
    const Toolkit *ccx = set.find("calculix");
    CHECK(ccx && ccx->requirements.size() == 1 && ccx->requirements[0].versionArguments == QStringList{"-v"});
    if (!ccx)
        return;
    qputenv("GF_CCX", QByteArray(GF_FAKE_CCX));
    std::map<QString, QString> v = programVersions(*ccx);
    CHECK(v["ccx"] == "2.23");
    qunsetenv("GF_CCX");
    const Toolkit *gmsh = set.find("gmsh");
    CHECK(gmsh && gmsh->requirements.size() == 1 && gmsh->requirements[0].versionArguments == QStringList{"--version"});
}

// PATH with a folder first, in the platform's own separator (";" on
// Windows, ":" elsewhere), once (ROADMAP, Windows and macOS).
CASE(a_folder_is_put_first_on_path_once_in_the_platforms_separator)
{
    const QChar sep = QDir::listSeparator();
    const QString a = QDir::toNativeSeparators("/opt/gf/bin"), b = QDir::toNativeSeparators("/usr/bin");
    CHECK(pathWith(a, b) == a + sep + b);
    CHECK(pathWith(a, a + sep + b) == a + sep + b);  // there already: kept as it is
    CHECK(pathWith(a, b + sep + a) == a + sep + b + sep + a);  // first is what counts
    CHECK(pathWith(a, "") == a);
}

// A program in a folder, by the name the toolkits and adapters use: on
// Windows its file is name.exe, and "ccx" finds it.
CASE(a_program_in_a_folder_is_found_by_its_name_on_every_platform)
{
    QTemporaryDir dir;
#ifdef Q_OS_WIN
    const QString file = dir.filePath("prog.exe");
#else
    const QString file = dir.filePath("prog");
#endif
    QFile f(file);
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("x");
    f.close();
    f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
    CHECK(QFileInfo(programIn(dir.path(), "prog")) == QFileInfo(file));
    CHECK(programIn(dir.path(), "other").isEmpty());
    // Not executable: not a program (where the file system says so).
#ifndef Q_OS_WIN
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    CHECK(programIn(dir.path(), "prog").isEmpty());
#endif
}

// Being asked to stop: the handler is called on each signal named, on
// every platform (std::raise reaches it on Windows too).
namespace {
volatile std::sig_atomic_t stopped = 0;
extern "C" void noteStop(int s) { stopped = s; }
} // namespace
CASE(a_stop_asked_by_signal_reaches_the_handler)
{
    catchSignals({SIGINT, SIGTERM}, noteStop);
    std::raise(SIGTERM);
    CHECK(stopped == SIGTERM);
    std::raise(SIGINT);
    CHECK(stopped == SIGINT);
    std::signal(SIGINT, SIG_DFL);
    std::signal(SIGTERM, SIG_DFL);
}

// A study's own toolkit is held until it is allowed: no program of its is
// started, not even to ask a version (opening a study did, 2026-12-24).
// Allowed by what it holds: a copy needs no asking, a change does.
// "{python}" and "{toolkit}/..." in a command (2026-12-24): the same manifest
// starts a script on every platform, and names nothing outside its folder.
CASE(a_toolkit_in_python_is_started_with_the_python_found_here)
{
    QTemporaryDir dir;
    auto read = [&](const QByteArray &command, QString *error) {
        QFile f(dir.filePath("toolkit.json"));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(R"({"format": "gridforge-toolkit", "version": "1.0", "id": "own", "name": "Own",
            "stages": [{"stage": "derive", "kinds": ["x"], "trust": "derived"}], "command": )" + command + "}");
        f.close();
        return readToolkit(dir.path(), error);
    };
    QString error;
    const Toolkit t = read(R"(["{python}", "{toolkit}/run.py", "{job}"])", &error);
    CHECK(error.isEmpty() && t.id == "own");
    // This program stands in for a Python: named, it is taken, whatever is on PATH.
    qputenv("GF_PYTHON3", QCoreApplication::applicationFilePath().toLocal8Bit());
    CHECK(commandFor(t, "/a job") == (QStringList{QCoreApplication::applicationFilePath(), t.folder + "/run.py", "/a job"}));
    CHECK(availability(t).ready);
    const QProcessEnvironment e = environmentFor(t);
    CHECK(QFileInfo(e.value("PYTHONPATH").split(QDir::listSeparator()).first() + "/gridforge/toolkit.py").isFile());
    CHECK(e.value("PYTHONDONTWRITEBYTECODE") == "1");
    // Named but not there: missing, never another in its place.
    qputenv("GF_PYTHON3", "/nowhere/python3");
    CHECK(!availability(t).ready && availability(t).missing == QStringList{"Python 3"});
    qunsetenv("GF_PYTHON3");
    for (const char *command : {R"(["{python}", "{toolkit}/../run.py", "{job}"])", R"(["{python}", "{toolkit}\\..\\run.py", "{job}"])",
                                R"(["{python}", "{toolkit}", "{job}"])"}) {
        CHECK(read(command, &error).id.isEmpty() && error.contains("does not name a file in the toolkit's folder"));
    }
    CHECK(read(R"(["env", "{python}", "{job}"])", &error).id.isEmpty() && error.contains("the first word"));
}

CASE(a_studys_own_toolkit_is_held_until_allowed_and_again_when_changed)
{
    QTemporaryDir dir;
    qputenv("GF_TRUSTED_TOOLKITS", dir.filePath("trusted.json").toLocal8Bit());
    auto write = [](const QString &path, const QByteArray &text) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly) && f.write(text) == text.size());
    };
    const QByteArray manifest = R"({"format": "gridforge-toolkit", "version": "1.0", "id": "own", "name": "Own",
        "toolkit_version": "1", "stages": [{"stage": "solve", "kinds": ["structural.static"], "trust": "solved"}],
        "command": ["../../run", "{job}"], "requires": [], "notices": []})";
    auto study = [&](const char *name) {
        const QString folder = dir.filePath(name);
        write(folder + "/toolkits/own/toolkit.json", manifest);
        write(folder + "/toolkits/own/lib/part.py", "print(1)");
        write(folder + "/run", "#!/bin/sh");
        write(folder + "/run.exe", "MZ");
        for (const char *f : {"/run", "/run.exe"})
            QFile::setPermissions(folder + f, QFile::permissions(folder + f) | QFile::ExeOwner);
        return folder;
    };
    auto held = [](const QString &folder) {
        ToolkitSet set = findToolkits({GF_SHIPPED_TOOLKITS, folder + "/toolkits"});
        holdUntrusted(set, folder);
        return heldToolkits(set);
    };
    const QString a = study("a"), b = study("b");
    CHECK(held(a).size() == 1 && held(a).front().id == "own");  // the shipped ones never
    // Held: nothing asked of its programs, and no job started.
    Toolkit t = held(a).front();
    ToolkitRequirement r;
    r.oneOf = QStringList{"cmake"}, r.versionArguments = QStringList{"--version"}, r.versionPattern = "([0-9.]+)";
    t.requirements = {r};
    CHECK(programVersions(t).empty());
    JobRunner runner;
    QString error;
    CHECK(!runner.start(t, dir.path(), &error) && error.contains("gf-study trust"));
    CHECK(trustToolkit(held(a).front(), a, &error) && error.isEmpty());
    CHECK(held(a).empty() && held(b).empty());  // and its copy
    // Changed: a file in it, a file more, or the program it starts beside it.
    write(b + "/toolkits/own/lib/part.py", "print(2)");
    CHECK(held(b).size() == 1 && held(a).empty());
    write(b + "/toolkits/own/lib/part.py", "print(1)");
    CHECK(held(b).empty());
    write(b + "/toolkits/own/.hidden", "x");
    CHECK(held(b).size() == 1);
    write(a + "/run", "#!/bin/sh\necho other");
    write(a + "/run.exe", "MZ other");
    CHECK(held(a).size() == 1);
    // A program it only "requires", beside it in the study, is run to ask
    // its version: changed, it is asked about again (review 2026-12-26).
    const QString c = study("c");
    write(c + "/toolkits/own/toolkit.json",
          QByteArray(manifest).replace(R"("requires": [])", R"("requires": [{"program": "../../helper"}])"));
    write(c + "/helper", "#!/bin/sh");
    CHECK(trustToolkit(held(c).front(), c, &error) && held(c).empty());
    write(c + "/helper", "#!/bin/sh\necho other");
    CHECK(held(c).size() == 1);
    // What it holds is part of what made a step, whatever version it says.
    ToolkitSet before = findToolkits({a + "/toolkits"}), after = findToolkits({b + "/toolkits"});
    holdUntrusted(before, a), holdUntrusted(after, b);
    CHECK(before.toolkits.front().contents != after.toolkits.front().contents);
    CHECK(toolkitWho(before.toolkits.front()) != toolkitWho(after.toolkits.front()));
    // A Gmsh script, the same way.
    CHECK(!scriptTrusted("Box(1) = {0};"));
    CHECK(trustScript("Box(1) = {0};", dir.filePath("box.geo"), &error) && scriptTrusted("Box(1) = {0};"));
    CHECK(!scriptTrusted("Box(1) = {1};"));
    qunsetenv("GF_TRUSTED_TOOLKITS");
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    for (const auto &[name, f] : cases()) {
        const int before = failures;
        f();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%zu cases, %d failed\n", cases().size(), failures);
    return failures == 0 ? 0 : 1;
}
