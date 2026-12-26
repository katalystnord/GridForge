// Elastic supports (study spec 4.6): what is read, refused, written for ccx and
// shown, and, with "--solved GF_STUDY EXAMPLES OUT", by the real ccx: a beam on an
// elastic bed, a pad, a bounce, a tube in a springy surround and a warm pad.

#include "core/LoadChoice.h"
#include "core/StudyEdit.h"
#include "calculix/FrequencyResponse.h"
#include "calculix/DeckWriter.h"
#include "core/Setup.h"
#include "core/Study.h"
#include "core/StudyOutline.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkHDFReader.h>
#include <vtkInformation.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkTetra.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <vector>

using namespace gf::calculix;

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
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

const QString kBed = QString(GF_EXAMPLES) + "/elastic-bed";

QJsonObject studyAt(const QString &folder)
{
    QFile f(folder + "/study.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
}

// A study's set-up with other supports, steps or values.
QJsonObject with(QJsonObject study, const QString &key, const QJsonValue &value)
{
    QJsonObject setup = study["setup"].toObject();
    setup[key] = value;
    study["setup"] = setup;
    return study;
}

QJsonArray onSprings(const QString &group, double stiffness, QJsonArray supports)
{
    QJsonArray out;
    for (const QJsonValue &s : supports)
        if (!s.toObject().contains("elastic"))
            out << s;
    out << QJsonObject{{"group", group}, {"elastic", QJsonObject{{"stiffness", stiffness}}}};
    return out;
}

QJsonArray supportsOf(const QJsonObject &study) { return study["setup"].toObject()["supports"].toArray(); }

// The beam pressed from above by 5 MPa: its groups with "Over".
QJsonObject pad()
{
    QJsonObject study = studyAt(kBed), groups = study["setup"].toObject()["groups"].toObject();
    groups["Over"] = QJsonObject{{"faces", QJsonArray{6}}};
    const auto pressed = [](const char *name, double p) {
        return QJsonObject{{"name", name}, {"kind", "static"}, {"loads", QJsonArray{QJsonObject{{"group", "Over"}, {"pressure", p}}}}, {"output", QJsonArray{"displacement"}}};
    };
    QJsonObject second = pressed("Half", 2.5);
    second["replace"] = true;
    return with(with(study, "groups", groups), "steps", QJsonArray{pressed("Whole", 5), second});
}

CASE(an_elastic_support_is_read_and_checked)
{
    QString error;
    const QJsonObject study = studyAt(kBed);
    auto read = [&](const QJsonObject &support) {
        gf::core::readSetup(with(study, "supports", QJsonArray{support})["setup"].toObject(), &error);
        return error;
    };
    const gf::core::Setup setup = gf::core::readSetup(study["setup"].toObject(), &error);
    CHECK(error.isEmpty() && setup.supports.size() == 3 && setup.supports[2].elastic == 11.2 && !setup.supports[0].elastic);
    for (double k : {0.0, -1.0})
        CHECK(read({{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", k}}}}).startsWith("supports[0].elastic.stiffness: a number above 0"));
    CHECK(read({{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 1}, {"along", 1}}}}).startsWith("supports[0].elastic.along: not a word here"));
    CHECK(read({{"group", "Under"}, {"elastic", QJsonObject{}}}).startsWith("supports[0].elastic.stiffness"));
    CHECK(read({{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 1}, {"pushes only", 1}}}}) == "supports[0].elastic.pushes only: true or false");
    CHECK(!setup.supports[2].pushesOnly && setup.supports[2].elasticAlong == 0);
    CHECK(read({{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 1}, {"stiffness along", 0.4}}}}).isEmpty());
    for (const QJsonValue &k : {QJsonValue(-1), QJsonValue("1")})
        CHECK(read({{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 1}, {"stiffness along", k}}}}).startsWith("supports[0].elastic.stiffness along: a number, 0 or above"));
    CHECK(read({{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 1}, {"stiffness along", 1}, {"pushes only", true}}}})
              .startsWith("supports[0].elastic: faces that may lift off cannot be kept from sliding too"));
    CHECK(read({{"group", "Under"}, {"fixed", true}, {"elastic", QJsonObject{{"stiffness", 1}}}}).contains("stands alone"));
    CHECK(read({{"group", "Under"}}) == "supports[0]: says neither fixed, symmetry, elastic nor a displacement");
    QJsonArray steps = study["setup"].toObject()["steps"].toArray();
    QJsonObject step = steps[0].toObject();
    step["supports"] = QJsonArray{QJsonObject{{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 1}}}}};
    gf::core::readSetup(with(study, "steps", QJsonArray{step})["setup"].toObject(), &error);
    CHECK(error.startsWith("steps[0].supports[0].elastic: an elastic support is there from the start"));
}

// A part nothing holds is refused before ccx gives it 3e11 mm (review
// 2026-12-26); springs hold it square to their faces, and along them only
// where they are given that too.
CASE(springs_hold_a_part_the_ways_they_push)
{
    QString error;
    auto deck = [&](const QJsonObject &elastic) {
        const gf::core::Setup setup =
            gf::core::readSetup(with(pad(), "supports", QJsonArray{QJsonObject{{"group", "Under"}, {"elastic", elastic}}})["setup"].toObject(), &error);
        CHECK(error.isEmpty());
        gf::core::ResultsSeries mesh = gf::mesh::meshStep(kBed + "/beam.step", gf::mesh::Recipe{10, 1}, &error);
        gf::mesh::addGroupSets(mesh, setup, &error);
        return analysisInp(setup, mesh, "mesh.inp", &error);
    };
    CHECK(deck({{"stiffness", 11.2}}).isEmpty() && error.contains("the part is not held: it can still move along"));
    CHECK(!deck({{"stiffness", 11.2}, {"stiffness along", 1}}).isEmpty() && error.isEmpty());
}

CASE(springs_are_written_at_the_faces_points)
{
    QString error;
    const gf::core::Setup setup = gf::core::readSetup(pad()["setup"].toObject(), &error);
    CHECK(error.isEmpty());
    for (int order : {1, 2}) {
        gf::core::ResultsSeries mesh = gf::mesh::meshStep(kBed + "/beam.step", gf::mesh::Recipe{10, order}, &error);
        gf::mesh::addGroupSets(mesh, setup, &error);
        const QString deck = analysisInp(setup, mesh, "mesh.inp", &error);
        CHECK(error.isEmpty());
        // Every equation's roots, squared and summed over its own nodes' shares,
        // come to the stiffness times the area: 11.2 x 200 x 10.
        double sum = 0;
        int springs = 0;
        const QStringList lines = deck.split('\n');
        for (qsizetype i = 0; i < lines.size(); ++i) {
            if (lines[i] != "*EQUATION")
                continue;
            ++springs;
            const int terms = lines[i + 1].toInt();
            QStringList words;
            for (qsizetype k = i + 2; words.size() < 3 * terms; ++k) {
                CHECK(lines[k].split(", ").size() <= 12);
                words << lines[k].split(", ");
            }
            CHECK(words.size() == 3 * terms && words[1] == "1" && words[2] == "-1");
            double root = 0;
            for (int t = 1; t < terms; ++t) {
                CHECK(words[3 * t + 1] == "3");  // the bed is square to z
                root += words[3 * t + 2].toDouble();
            }
            CHECK(root < 0);  // down, out of the part, is what pushes on the bed
            sum += root * root;
        }
        CHECK(springs > 0 && std::abs(sum - 11.2 * 2000) < 1e-6 * 22400);
        CHECK(deck.contains("*SPRING, ELSET=GFSPRING\n1\n1.\n") && deck.count("*ELEMENT, TYPE=SPRING1") == 1);
        // Held again where a step replaces what is held.
        CHECK(deck.count("GFSPRINGS, 2, 3\n") == 2 && !deck.contains("GFSPRINGS, 11"));
    }
}

// The round bar of tests/fixtures/step, 10 mm thick and 200 long, so stiff that it
// moves as one, in a sleeve of springs and held by nothing else: pushed along
// itself, then turned about itself instead.
QJsonObject sleeved(double along)
{
    QJsonObject study = studyAt(kBed);
    QJsonArray made = study["steps"].toArray();
    QJsonObject part = made[0].toObject(), mesh = made[1].toObject();
    part["file"] = "round-bar.step";
    mesh["parameters"] = QJsonObject{{"maxSize", 4}, {"order", 2}};
    study["steps"] = QJsonArray{part, mesh, made[2]};
    const auto step = [](const char *name, const QJsonObject &load) {
        return QJsonObject{{"name", name}, {"kind", "static"}, {"loads", QJsonArray{load}}, {"output", QJsonArray{"displacement"}}};
    };
    QJsonObject turned = step("Turned", {{"group", "End"}, {"moment", QJsonObject{{"x", 10000}}}});
    turned["replace"] = true;
    study["setup"] = QJsonObject{{"units", "mm-N-s"},
                                 {"groups", QJsonObject{{"Bar", QJsonObject{{"solids", QJsonArray{1}}}}, {"Round", QJsonObject{{"faces", QJsonArray{1}}}},
                                                        {"End", QJsonObject{{"faces", QJsonArray{2}}}}}},
                                 {"materials", QJsonObject{{"Stiff", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 2.1e9}, {"PoissonRatio", 0.3}}}}}}},
                                 {"assign", QJsonObject{{"Bar", "Stiff"}}},
                                 {"supports", QJsonArray{QJsonObject{{"group", "Round"}, {"elastic", QJsonObject{{"stiffness", 1}, {"stiffness along", along}}}}}},
                                 {"steps", QJsonArray{step("Pushed", {{"group", "End"}, {"force", QJsonObject{{"x", 1000}}}}), turned}}};
    return study;
}

CASE(a_face_is_kept_from_sliding_by_springs_along_it)
{
    QString error, why;
    const gf::core::Setup setup = gf::core::readSetup(sleeved(0.5)["setup"].toObject(), &error);
    CHECK(error.isEmpty());
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/round-bar.step", gf::mesh::Recipe{4, 2}, &error);
    gf::mesh::addGroupSets(mesh, setup, &error);
    const QString deck = analysisInp(setup, mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("** Round rests on springs, 1 of pressure for each length it moves across itself, 0.5 of shear for each it slides"));
    // Three springs a point: one along x more than none, by 0.5 times the area.
    double alongX = 0;
    int springs = 0;
    const QStringList lines = deck.split('\n');
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (lines[i] != "*EQUATION")
            continue;
        ++springs;
        QStringList words;
        for (qsizetype k = i + 2; words.size() < 3 * lines[i + 1].toInt(); ++k)
            words << lines[k].split(", ");
        double root = 0;
        for (qsizetype t = 3; t < words.size(); t += 3)
            root += words[t + 1] == "1" ? words[t + 2].toDouble() : 0;
        alongX += root * root;
    }
    const double area = 2 * std::numbers::pi * 5 * 200;
    CHECK(springs > 0 && springs % 3 == 0 && std::abs(alongX / (0.5 * area) - 1) < 1e-3);
    // Moved by 0.1 mm along itself and 0.2 across: each pushed back by its own.
    gf::core::ResultsSeries results;
    gf::core::TimePoint t;
    t.time = 1;
    t.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    t.grid->DeepCopy(mesh.points.front().grid);
    vtkNew<vtkDoubleArray> u;
    u->SetName("DISP");
    u->SetNumberOfComponents(3);
    for (vtkIdType p = 0; p < t.grid->GetNumberOfPoints(); ++p)
        u->InsertNextTuple3(0.1, 0.2, 0);
    t.grid->GetPointData()->AddArray(u);
    results.points.push_back(t);
    const QJsonArray report = elasticReport(setup, mesh, results, &why);
    const QJsonValue force = report[0]["steps"][0]["force"];
    // Across the bar half its round faces the way it moves, half slides along it.
    CHECK(report[0]["stiffness along"] == 0.5 && std::abs(force["x"].toDouble() / (-0.5 * 0.1 * area) - 1) < 1e-3);
    CHECK(std::abs(force["y"].toDouble() / (-(1 + 0.5) / 2 * 0.2 * area) - 1) < 1e-3 && std::abs(force["z"].toDouble()) < 1);
}

// The beam as a rigid block on a bed, pressed 50 mm off its middle: more than a
// sixth of its length, so part of it lifts off a bed that only pushes.
QJsonObject block(bool pushesOnly)
{
    QJsonObject study = studyAt(kBed), setup = study["setup"].toObject(), groups = setup["groups"].toObject();
    groups["Far"] = QJsonObject{{"faces", QJsonArray{2}}};
    setup["groups"] = groups;
    setup["materials"] = QJsonObject{{"Steel", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 2.1e9}, {"PoissonRatio", 0.3}}}}}};
    QJsonObject bed{{"stiffness", 1}};
    if (pushesOnly)
        bed["pushes only"] = true;
    // Next to nothing along the block, so that it does not slide away.
    setup["supports"] = QJsonArray{QJsonObject{{"group", "Side"}, {"symmetry", true}},
                                   QJsonObject{{"group", "Far"}, {"elastic", QJsonObject{{"stiffness", 1e-4}}}}, QJsonObject{{"group", "Under"}, {"elastic", bed}}};
    setup["steps"] = QJsonArray{QJsonObject{{"name", "Pressed"}, {"kind", "static"}, {"output", QJsonArray{"displacement"}},
                                            {"loads", QJsonArray{QJsonObject{{"group", "Middle"}, {"force", QJsonObject{{"z", -500}}},
                                                                             {"at", QJsonObject{{"x", 50}, {"y", 0}, {"z", 5}}}}}}}};
    study["setup"] = setup;
    return study;
}

CASE(a_bed_that_only_pushes_is_solved_again_and_again)
{
    QString error;
    const auto deckOf = [&](const QJsonObject &study) {
        const gf::core::Setup setup = gf::core::readSetup(study["setup"].toObject(), &error);
        CHECK(error.isEmpty());
        gf::core::ResultsSeries mesh = gf::mesh::meshStep(kBed + "/beam.step", gf::mesh::Recipe{10, 1}, &error);
        gf::mesh::addGroupSets(mesh, setup, &error);
        return analysisInp(setup, mesh, "mesh.inp", &error);
    };
    // Both kinds in one deck, each with its own spring; NLGEOM, for without it
    // ccx 2.23 lets every spring pull.
    const QString deck = deckOf(block(true));
    CHECK(error.isEmpty() && deck.contains("*SPRING, ELSET=GFSPRING\n1\n1.\n")
          && deck.contains("*SPRING, ELSET=GFPUSH, NONLINEAR\n1\n0.,-1.e9\n0.,0.\n1.e9,1.e9\n") && deck.contains("*STEP, NLGEOM"));
    CHECK(deck.contains("turned on by itself: the elastic support Under only pushes"));
    const QString stuck = deckOf(block(false));
    CHECK(!stuck.contains("NLGEOM") && !stuck.contains("GFPUSH"));
    const auto steps = [&](const QJsonObject &change) {
        QJsonObject step = block(true)["setup"].toObject()["steps"][0].toObject();
        for (auto it = change.begin(); it != change.end(); ++it)
            step[it.key()] = it.value();
        return with(block(true), "steps", QJsonArray{step});
    };
    deckOf(steps({{"nonlinear geometry", false}}));
    CHECK(error == "step Pressed: large displacements turned off, but the elastic support Under only pushes, and ccx would let it pull with them off");
    deckOf(steps({{"kind", "buckle"}}));
    CHECK(error.contains("buckling with the elastic support Under, which only pushes, is not checked yet"));
}

CASE(an_elastic_support_is_shown_and_edited)
{
    QString error;
    gf::core::LoadChoice choice;
    choice.kind = gf::core::LoadChoice::Kind::Elastic;
    choice.group = "Under";
    CHECK(gf::core::entryOf(choice, &error).isEmpty() && error == "an elastic support needs a stiffness above 0");
    choice.magnitude = 3;
    const QJsonObject entry = gf::core::entryOf(choice, &error);
    CHECK(entry == (QJsonObject{{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 3}}}}));
    CHECK(gf::core::choiceOf(entry, true).kind == choice.kind && gf::core::choiceOf(entry, true).magnitude == 3);
    choice.pushesOnly = true;
    const QJsonObject lifts = gf::core::entryOf(choice, &error);
    CHECK(lifts["elastic"].toObject().value("pushes only") == true && gf::core::choiceOf(lifts, true).pushesOnly && !gf::core::choiceOf(entry, true).pushesOnly);
    choice.along = 0.4;  // not with one that may lift off
    CHECK(gf::core::entryOf(choice, &error) == lifts);
    choice.pushesOnly = false;
    const QJsonObject grips = gf::core::entryOf(choice, &error);
    CHECK(grips["elastic"].toObject().value("stiffness along") == 0.4 && gf::core::choiceOf(grips, true).along == 0.4 && gf::core::choiceOf(entry, true).along == 0);
    choice.along = -1;
    CHECK(gf::core::entryOf(choice, &error).isEmpty() && error == "the stiffness along the faces is 0, sliding freely, or above");
    QTemporaryDir dir;
    for (const char *name : {"beam.step", "study.json"})
        CHECK(QFile::copy(kBed + "/" + name, dir.filePath(name)));
    gf::core::Study study = gf::core::readStudy(dir.path(), &error);
    const auto fields = gf::core::editableFields(study, "support:2");
    CHECK(fields.size() == 2 && fields[1].name == "stiffness along" && !fields[1].value && fields[0].name == "stiffness" && fields[0].value == 11.2 && fields[0].unit == "MPa/mm");
    CHECK(gf::core::editStudy(dir.path(), "support:2", {{"stiffness", 20.0}}, &error) && error.isEmpty());
    study = gf::core::readStudy(dir.path(), &error);
    CHECK(study.setup.supports[2].elastic == 20.0);
    QStringList said;
    for (const auto &item : gf::core::studyOutline(study))
        for (const auto &child : item.children)
            said << child.title + ": " + child.detail;
    CHECK(said.contains("Elastic: Under: gives 20 MPa at 1 mm, across the faces"));
    CHECK(gf::core::addItem(dir.path(), "supports", entry, &error) == "support:3");
    // Its stiffness changed, it still only pushes.
    CHECK(gf::core::addItem(dir.path(), "supports", lifts, &error) == "support:4" && gf::core::editStudy(dir.path(), "support:4", {{"stiffness", 5.0}}, &error));
    study = gf::core::readStudy(dir.path(), &error);
    CHECK(study.setup.supports[4].pushesOnly && study.setup.supports[4].elastic == 5.0);
    CHECK(gf::core::editableFields(study, "support:4").size() == 1 && gf::core::editableFields(study, "support:3").size() == 2);
    CHECK(gf::core::editStudy(dir.path(), "support:3", {{"stiffness along", 0.7}}, &error) && gf::core::readStudy(dir.path(), &error).setup.supports[3].elasticAlong == 0.7);
    CHECK(gf::core::editStudy(dir.path(), "support:3", {{"stiffness along", std::nullopt}}, &error)
          && gf::core::readStudy(dir.path(), &error).setup.supports[3].elasticAlong == 0);
}

CASE(what_a_support_carries_is_found_from_how_far_it_moved)
{
    // Moved by hand: sunk by 0.15 mm and tipped, by 0.001 of the length along x, so
    // the bed pushes at one end and pulls over the last quarter of it.
    QString error, why;
    const gf::core::Setup setup = gf::core::readSetup(pad()["setup"].toObject(), &error);
    for (int order : {1, 2}) {
        gf::core::ResultsSeries mesh = gf::mesh::meshStep(kBed + "/beam.step", gf::mesh::Recipe{10, order}, &error);
        gf::mesh::addGroupSets(mesh, setup, &error);
        CHECK(elasticReport(setup, mesh, mesh, &why).isEmpty() && why == "step Whole gives no displacement, which they are found from");
        gf::core::ResultsSeries results;
        for (double time : {0.5, 1.0, 2.0}) {
            gf::core::TimePoint t;
            t.time = time;
            t.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
            t.grid->DeepCopy(mesh.points.front().grid);
            vtkNew<vtkDoubleArray> u;
            u->SetName("DISP");
            u->SetNumberOfComponents(3);
            for (vtkIdType p = 0; p < t.grid->GetNumberOfPoints(); ++p)
                u->InsertNextTuple3(7, 0, time * (-0.15 + 0.001 * t.grid->GetPoint(p)[0]));  // sliding is free
            t.grid->GetPointData()->AddArray(u);
            results.points.push_back(t);
        }
        const QJsonArray report = elasticReport(setup, mesh, results, &why);
        CHECK(why.isEmpty() && report.size() == 1 && report[0]["group"] == "Under" && report[0]["steps"].toArray().size() == 2);
        // 0.05 mm on average, 1.68 MPa at one end and 0.56 the other way at the other.
        const QJsonValue whole = report[0]["steps"][0], half = report[0]["steps"][1];
        CHECK(whole["step"] == "Whole" && half["step"] == "Half" && std::abs(whole["force"]["z"].toDouble() - 1120) < 1e-6);
        CHECK(std::abs(whole["share pulled"].toDouble() - 0.25) < 0.03);
        CHECK(whole["largest pressure"].toDouble() > 1.5 && whole["largest pressure"].toDouble() < 1.68);
        CHECK(std::abs(half["largest pull"].toDouble() / whole["largest pull"].toDouble() - 2) < 1e-9);
        // The modes of a frequency step after the loads are no state of the part.
        QJsonArray steps = pad()["setup"].toObject()["steps"].toArray();
        steps[1] = QJsonObject{{"name", "Rings"}, {"kind", "frequency"}, {"preload", true}, {"output", QJsonArray{"displacement"}}};
        const gf::core::Setup rings = gf::core::readSetup(with(pad(), "steps", steps)["setup"].toObject(), &error);
        CHECK(error.isEmpty() && rings.steps.size() == 2);
        results.points[2].name = "mode 1, 2 Hz";
        const QJsonArray before = elasticReport(rings, mesh, results, &why);
        CHECK(before[0]["steps"].toArray().size() == 1 && before[0]["steps"][0] == whole);
        const QStringList notes = elasticNotes(report, setup.units);
        CHECK(notes.size() == 1 && notes[0].contains("Under pulls on") && notes[0].contains("at the end of step Whole"));
    }
    const QJsonArray pushed{QJsonObject{{"group", "Under"}, {"steps", QJsonArray{QJsonObject{{"step", "Whole"}, {"force", QJsonObject{{"x", 1e-9}, {"y", -20}, {"z", 500}}}, {"largest pressure", 1}, {"largest pull", 0.001}}}}}};
    CHECK(elasticWords(pushed) == QStringList{"elastic support Under: it gives the part (0, -20, 500) N at the end of Whole"});
    CHECK(elasticNotes(pushed, setup.units).isEmpty());
}

// Solved by the real ccx.

struct Solved {
    QJsonObject report;
    vtkSmartPointer<vtkHDFReader> reader;
    vtkUnstructuredGrid *at(double time)
    {
        reader->UpdateTimeStep(time);
        auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
        return c ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(0, 0)) : nullptr;
    }
};

Solved solve(const QString &gfStudy, const QString &from, const QString &part, const QString &to, const QJsonObject &study)
{
    QDir(to).removeRecursively();
    QDir().mkpath(to);
    QFile file(to + "/study.json");
    CHECK(QFile::copy(from + "/" + part, to + "/" + part) && file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(gfStudy, {"run", to});
    CHECK(p.waitForFinished(500000));
    std::printf("%s\n", p.readAll().constData());
    CHECK(p.exitCode() == 0);
    Solved s;
    QFile json(to + "/steps/solve/runs/1/results/results.json");
    CHECK(json.open(QIODevice::ReadOnly));
    s.report = QJsonDocument::fromJson(json.readAll()).object();
    s.reader = vtkSmartPointer<vtkHDFReader>::New();
    s.reader->SetFileName((to + "/steps/solve/runs/1/results/results.vtkhdf").toUtf8().constData());
    s.reader->UpdateInformation();
    return s;
}

// The least and the most of `of` (a point, its movement) over the points `where`.
struct Range {
    double least = 1e300, most = -1e300;
};
Range over(vtkUnstructuredGrid *g, const std::function<bool(const double *)> &where, const std::function<double(const double *, const double *)> &of)
{
    Range r;
    vtkDataArray *u = g ? g->GetPointData()->GetArray("DISP") : nullptr;
    CHECK(u);
    for (vtkIdType p = 0; u && p < g->GetNumberOfPoints(); ++p) {
        double x[3], d[3];
        g->GetPoint(p, x);
        u->GetTuple(p, d);
        if (where(x)) {
            r.least = std::min(r.least, of(x, d));
            r.most = std::max(r.most, of(x, d));
        }
    }
    return r;
}

bool near(const Range &r, double by, double share) { return std::abs(r.least / by - 1) < share && std::abs(r.most / by - 1) < share; }

// What the one elastic support gives the part at a step's end, in N.
double given(const Solved &s, int step, const char *axis)
{
    return s.report["elastic supports"][0]["steps"][step]["force"][axis].toDouble();
}

int solved(const QString &gfStudy, const QString &examples, const QString &out)
{
    const auto down = [](const double *, const double *d) { return d[2]; };
    const auto under = [](const double *x) { return x[2] < 1e-6; };
    const auto above = [](const double *x) { return x[2] > 10 - 1e-6; };
    const QString bed = examples + "/elastic-bed";
    const QJsonObject beam = studyAt(bed);

    // A beam on an elastic bed (Winkler's), with its shear (Timoshenko's), 400 mm
    // long, pressed by 1000 N at its middle: its equations solved by Ritz's method.
    Solved s = solve(gfStudy, bed, "beam.step", out + "/beam", beam);
    const Range middle = over(s.at(1), [&](const double *x) { return under(x) && x[0] < 1e-6; }, down);
    const Range end = over(s.at(1), [&](const double *x) { return under(x) && x[0] > 200 - 1e-6; }, down);
    std::printf("the middle goes down %g to %g mm, by hand 0.0907; the end up %g to %g, by hand 0.00426\n", -middle.most, -middle.least, end.least, end.most);
    CHECK(near(middle, -0.0907, 0.01) && near(end, 0.00426, 0.01));

    CHECK(std::abs(given(s, 0, "z") - 500) < 0.01);  // half the beam's
    CHECK(s.report["notes"].toArray().size() == 1 && s.report["notes"][0].toString().contains("Under pulls on"));

    // Pressed evenly it sinks by the pressure over the stiffness, and its top by
    // p h / E more; half of that by half the pressure, in a step that replaces the first.
    s = solve(gfStudy, bed, "beam.step", out + "/pad", pad());
    for (int k : {1, 2}) {
        CHECK(near(over(s.at(k), under, down), -5 / 11.2 / k, 1e-5));
        CHECK(std::abs(given(s, k - 1, "z") - 10000.0 / k) < 0.1);
        CHECK(near(over(s.at(k), above, down), -(5 / 11.2 + 50.0 / 210000) / k, 1e-5));
    }

    // A rigid block of length L pressed by P at e = 50 mm off its middle: a bed that
    // only pushes holds it over 3 (L / 2 - e) = 150 mm and gives 2 P / (3 b (L / 2 - e))
    // at its edge; one that pulls too, P / (b L) (1 + 6 e / L) there. 1 MPa/mm: the
    // pressures are how far it goes down, too.
    for (bool pushesOnly : {true, false}) {
        s = solve(gfStudy, bed, "beam.step", out + (pushesOnly ? "/lifts" : "/stuck"), block(pushesOnly));
        const Range edge = over(s.at(1), [&](const double *x) { return under(x) && x[0] < 1e-6; }, down);
        const Range far = over(s.at(1), [&](const double *x) { return under(x) && x[0] > 200 - 1e-6; }, down);
        const QJsonValue told = s.report["elastic supports"][1]["steps"][0];
        const double hand = pushesOnly ? 2.0 / 3 : 0.625, there = pushesOnly ? hand / 3 : 0.125;
        std::printf("the block goes down %g mm, by hand %g, and its far end up %g, by hand %g; %g %% lifted off\n", -edge.least, hand, far.most, there,
                    100 * told["share lifted off"].toDouble());
        CHECK(near(edge, -hand, 0.005) && near(far, there, 0.01) && std::abs(told["force"]["z"].toDouble() - 500) < 0.5);
        CHECK(pushesOnly ? std::abs(told["share lifted off"].toDouble() - 0.25) < 0.02 && told["largest pull"].toDouble() == 0
                         : !told.toObject().contains("share lifted off") && told["largest pull"].toDouble() > 0.12);
    }

    // The bar in its sleeve: F over the stiffness and the area, along; T over
    // those and the radius, round.
    s = solve(gfStudy, QString(GF_FIXTURES) + "/step", "round-bar.step", out + "/sleeved", sleeved(0.5));
    const auto skin = [](const double *x) { return std::hypot(x[1], x[2]) > 5 - 1e-3; };
    const double sleeve = 0.5 * 2 * std::numbers::pi * 5 * 200;
    const Range slid = over(s.at(1), skin, [](const double *, const double *d) { return d[0]; });
    const Range round = over(s.at(2), skin, [](const double *x, const double *d) { return (x[1] * d[2] - x[2] * d[1]) / 5; });
    std::printf("the bar slides %g to %g mm, by hand %g; its skin turns %g to %g, by hand %g\n", slid.least, slid.most, 1000 / sleeve, round.least, round.most,
                10000 / 5.0 / sleeve);
    CHECK(near(slid, 1000 / sleeve, 0.001) && near(round, 10000 / 5.0 / sleeve, 0.001) && std::abs(given(s, 0, "x") + 1000) < 0.5);

    // On soft springs it bounces whole, at sqrt(k / (rho h)) / 2 pi.
    const QJsonObject soft = with(with(beam, "supports", onSprings("Under", 0.1, supportsOf(beam))), "steps",
                                  QJsonArray{QJsonObject{{"name", "Bounces"}, {"kind", "frequency"}, {"modes", 2}, {"output", QJsonArray{"displacement"}}}});
    CHECK(!solve(gfStudy, bed, "beam.step", out + "/soft", soft).report.contains("elastic supports"));
    QFile dat(out + "/soft/steps/solve/runs/1/work/job.dat");
    QString error;
    CHECK(dat.open(QIODevice::ReadOnly));
    const std::vector<double> f = naturalFrequencies(QString::fromLatin1(dat.readAll()), &error);
    const double bounce = std::sqrt(0.1 / 7.85e-8) / (2 * std::numbers::pi);
    std::printf("bounces at %g Hz, by hand %g\n", f.empty() ? 0 : f[0], bounce);
    CHECK(!f.empty() && std::abs(f[0] / bounce - 1) < 1e-4);

    // Warm, too: 100 K more, and it grows 0.012 mm in height, off the springs.
    QJsonObject steel = beam["setup"].toObject()["materials"].toObject()["Steel"].toObject(), values = steel["values"].toObject();
    values["ThermalExpansionCoefficient"] = 1.2e-5;
    values["ThermalConductivity"] = 50;
    steel["values"] = values;
    const QJsonObject warm = with(with(pad(), "materials", QJsonObject{{"Steel", steel}}), "steps",
                                  QJsonArray{QJsonObject{{"name", "Warm"}, {"kind", "thermal stress"}, {"start temperature", 293.15},
                                                         {"loads", QJsonArray{QJsonObject{{"group", "Over"}, {"temperature", 393.15}}, QJsonObject{{"group", "Over"}, {"pressure", 5}}}},
                                                         {"output", QJsonArray{"displacement", "temperature"}}}});
    s = solve(gfStudy, bed, "beam.step", out + "/warm", warm);
    CHECK(near(over(s.at(1), under, down), -5 / 11.2, 1e-5) && near(over(s.at(1), above, down), -(5 / 11.2 + 50.0 / 210000 - 0.012), 1e-5));
    CHECK(std::abs(given(s, 0, "z") - 10000) < 0.1);

    // Lame's thick tube, 100 MPa inside, its outside against springs all round:
    // the pressure there is the stiffness times how far it is pushed out.
    constexpr double a = 20, b = 40, E = 210000, nu = 0.3, p = 100, k = 2000, g = (1 + nu) / E;
    // Radial stress A - B / r^2, movement g ((1 - 2 nu) A r + B / r).
    const double m = 1 + k * g * (1 - 2 * nu) * b, n = k * g / b - 1 / (b * b), B = p / (1 / (a * a) + n / m), A = -n * B / m;
    const auto moved = [&](double r) { return g * ((1 - 2 * nu) * A * r + B / r); };
    const QJsonObject tube = studyAt(examples + "/tube-heat");
    s = solve(gfStudy, examples + "/tube-heat", "tube.step", out + "/tube",
              with(with(tube, "supports", onSprings("Outside", k, supportsOf(tube))), "steps",
                   QJsonArray{QJsonObject{{"name", "Pressed"}, {"kind", "static"}, {"loads", QJsonArray{QJsonObject{{"group", "Inside"}, {"pressure", p}}}}, {"output", QJsonArray{"displacement"}}}}));
    const auto outward = [](const double *x, const double *d) { return (x[0] * d[0] + x[1] * d[1]) / std::hypot(x[0], x[1]); };
    const Range in = over(s.at(1), [](const double *x) { return std::hypot(x[0], x[1]) < 20 + 1e-3; }, outward);
    const Range outside = over(s.at(1), [](const double *x) { return std::hypot(x[0], x[1]) > 40 - 1e-3; }, outward);
    std::printf("the tube's inside moves %g to %g mm, by hand %g; its outside %g to %g, by hand %g\n", in.least, in.most, moved(a), outside.least,
                outside.most, moved(b));
    // A quarter of it, 10 mm long: its pressure over the width it shows to x.
    std::printf("the springs give it %g N along x, by hand %g\n", given(s, 0, "x"), -k * moved(b) * b * 10);
    for (const char *axis : {"x", "y"})
        CHECK(std::abs(given(s, 0, axis) / (-k * moved(b) * b * 10) - 1) < 0.001);
    CHECK(near(in, moved(a), 0.001) && near(outside, moved(b), 0.001));
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && QString(argv[1]) == "--solved")
        return solved(argv[2], argv[3], argv[4]);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
