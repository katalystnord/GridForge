// A quick look at a study (core/QuickLook): what is made coarse and what is
// left out; and gf-study look as a user runs it, with the stand-in ccx.

#include "box_study.h"

#include "core/QuickLook.h"

#include <QJsonArray>
#include <QProcess>

#include <cstdio>

namespace {
int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

QJsonObject json(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}
QByteArray text(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
void put(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(bytes);
}
QJsonObject parsed(const char *t) { return QJsonDocument::fromJson(t).object(); }

QJsonObject refined(const BoxStudy &box)
{
    QJsonObject o = box.study();
    o["steps"] = parsed(R"({"s": [
        {"id": "part", "kind": "input", "file": "box.step"},
        {"id": "other", "kind": "input", "file": "box.step"},
        {"id": "flow", "kind": "solve", "by": {"toolkit": "openfoam"}, "inputs": {"mesh": "mesh.mesh"}},
        {"id": "mesh", "kind": "mesh", "by": "gridforge", "inputs": {"geometry": "part.file"},
         "parameters": {"maxSize": 3, "order": 1, "refine": {"Pulled": 0.5},
                        "regions": [{"ball": [0, 0, 0, 6], "size": 0.25}]}},
        {"id": "solve", "kind": "solve", "by": {"toolkit": "calculix"}, "inputs": {"mesh": "mesh.mesh"}},
        {"id": "finer", "kind": "mesh", "by": "gridforge",
         "inputs": {"geometry": "part.file", "sizeFrom": "solve.results"}, "parameters": {"maxSize": 3, "targetError": 5}},
        {"id": "finer-solve", "kind": "solve", "by": {"toolkit": "calculix"}, "inputs": {"mesh": "finer.mesh"}}]})")["s"];
    return o;
}

void every_size_is_twice_as_large_and_nothing_comes_after_the_solve()
{
    BoxStudy box;
    QString error = "x";
    const QJsonObject coarse = gf::core::quickLookStudy(refined(box), &error);
    CHECK(error.isEmpty());
    const QJsonArray steps = coarse["steps"].toArray();
    CHECK(steps.size() == 3);
    CHECK(steps[0].toObject()["id"] == "part" && steps[1].toObject()["id"] == "mesh" && steps[2].toObject()["id"] == "solve");
    const QJsonObject p = steps[1].toObject()["parameters"].toObject();
    CHECK(p["maxSize"].toDouble() == 6);
    CHECK(p["refine"].toObject()["Pulled"].toDouble() == 1);
    CHECK(p["regions"].toArray()[0].toObject()["size"].toDouble() == 0.5);
    CHECK(p["regions"].toArray()[0].toObject()["ball"].toArray().size() == 4);
    CHECK(p["throughWall"].toInt() == 1);  // the mesher's own is 2
    CHECK(p["order"].toInt() == 2);        // never straight elements
    CHECK(coarse["setup"].toObject()["quick look"].toString().contains("twice as large"));
    // The set-up else as it was, and one that reads.
    QJsonObject setup = coarse["setup"].toObject();
    setup.remove("quick look");
    CHECK(setup == box.setup());
}

void a_wall_already_at_one_element_asks_for_none()
{
    BoxStudy box;
    QJsonObject o = refined(box);
    QJsonArray steps = o["steps"].toArray();
    QJsonObject mesh = steps[3].toObject(), p = mesh["parameters"].toObject();
    for (const auto &[asked, expected] : {std::pair{1, 0}, std::pair{0, 0}, std::pair{3, 2}}) {
        p["throughWall"] = asked;
        mesh["parameters"] = p;
        steps[3] = mesh;
        o["steps"] = steps;
        const QJsonObject coarse = gf::core::quickLookStudy(o, nullptr);
        CHECK(coarse["steps"].toArray()[1].toObject()["parameters"].toObject()["throughWall"].toInt(-1) == expected);
    }
}

void where_there_is_none_it_is_said()
{
    BoxStudy box;
    QString error;
    QJsonObject o = box.study();
    QJsonArray steps;
    for (const QJsonValue &v : o["steps"].toArray()) {
        QJsonObject s = v.toObject();
        if (s["kind"] == "solve")
            s["by"] = QJsonObject{{"toolkit", "openfoam"}};
        steps.append(s);
    }
    o["steps"] = steps;
    CHECK(gf::core::quickLookStudy(o, &error).isEmpty() && error.contains("no CalculiX solve"));
    gf::core::Study other;
    CHECK(gf::core::whyNoQuickLook(other).contains("no step"));
    CHECK(gf::core::quickLookStudy(gf::core::quickLookStudy(box.study(), nullptr), &error).isEmpty() && error == "this study is one already");
    other.setup.steps.resize(1);
    other.setup.steps[0].name = "Fall";
    other.setup.steps[0].kind = "impact";
    CHECK(gf::core::whyNoQuickLook(other).contains("Fall is a step of another kind (impact)"));
}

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

void it_is_solved_beside_the_study_and_says_what_it_is()
{
    BoxStudy box;
    const QByteArray before = text(box.folder + "/study.json");
    const QString look = gf::core::quickLookFolder(box.folder);
    CHECK(look == QDir::cleanPath(box.folder) + "-look");
    Ran r = gfStudy({"look", box.folder});
    if (r.code != 0)
        std::printf("%s\n", qPrintable(r.said));
    CHECK(r.code == 0 && r.said.contains("largest displacement: ") && r.said.contains("QUICK LOOK, not the study's own solve"));
    CHECK(text(box.folder + "/study.json") == before && !QFile::exists(box.folder + "/steps"));
    const QJsonObject report = json(look + "/steps/solve/runs/1/results/results.json");
    CHECK(report["quick look"].toString().contains("twice as large"));
    CHECK(!report["provenance"].toArray().isEmpty() && report["provenance"].toArray().first().toString().startsWith("QUICK LOOK"));
    // Again, nothing changed: nothing solved again.
    r = gfStudy({"look", box.folder});
    CHECK(r.code == 0 && !QFile::exists(look + "/steps/solve/runs/2"));
    // A look at a look, and into somebody's own folder.
    r = gfStudy({"look", look});
    CHECK(r.code == 1 && r.said.contains("this study is one already") && !QFile::exists(look + "-look"));
    QDir(look).removeRecursively();
    QDir().mkpath(look);
    put(look + "/mine.txt", "mine");
    r = gfStudy({"look", box.folder});
    CHECK(r.code == 1 && r.said.contains("holds something else") && text(look + "/mine.txt") == "mine"
          && !QFile::exists(look + "/study.json"));
    // The study's own solve says nothing of the kind.
    CHECK(gfStudy({"run", box.folder}).code == 0);
    const QJsonObject own = json(box.folder + "/steps/solve/runs/1/results/results.json");
    CHECK(!own.isEmpty() && !own.contains("quick look") && !own["provenance"].toArray().first().toString().startsWith("QUICK"));
}
} // namespace

int main()
{
    qputenv("GF_CCX", GF_FAKE_CCX);
    qputenv("FAKE_CCX_FROM", GF_FIXTURES "/calculix/box-setup");
    every_size_is_twice_as_large_and_nothing_comes_after_the_solve();
    a_wall_already_at_one_element_asks_for_none();
    where_there_is_none_it_is_said();
    it_is_solved_beside_the_study_and_says_what_it_is();
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
