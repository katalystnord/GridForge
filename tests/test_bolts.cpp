// Bolts tightened to a force (study spec 4.14): the mesh cut across their shanks,
// the deck's ties, what the set-up takes and refuses, and what the solver's .dat
// says of them. With "--solved GF_STUDY EXAMPLES OUT" three studies are
// solved by the real ccx and held to answers by hand: a stud in a sleeve, two
// pins of which one is tilted, and a joint of two plates in contact, pulled open.

#include "calculix/BoltCut.h"
#include "calculix/DeckWriter.h"
#include "calculix/FrequencyResponse.h"
#include "core/LoadChoice.h"
#include "core/Setup.h"
#include "core/SideFaces.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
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
#include <QTemporaryDir>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkDataArray.h>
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
#include <set>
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

const QString kStudies = QString(GF_FIXTURES) + "/studies/";

QJsonObject studyAt(const QString &folder)
{
    QFile f(folder + "/study.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
}

// The set-up with one of its steps' or its own values changed.
QJsonObject setupOf(const QString &folder, const QJsonObject &changed = {}, const QJsonObject &inFirstStep = {})
{
    QJsonObject setup = studyAt(folder)["setup"].toObject();
    for (const QString &k : changed.keys())
        setup[k] = changed[k];
    QJsonArray steps = setup["steps"].toArray();
    QJsonObject first = steps[0].toObject();
    for (const QString &k : inFirstStep.keys())
        first[k] = inFirstStep[k];
    steps[0] = first;
    setup["steps"] = steps;
    return setup;
}

struct Cut {
    gf::core::Setup setup;
    gf::core::ResultsSeries before, after;
    std::vector<Bolt> bolts;
    QString error;
    QString deck()
    {
        QString why;
        const QString text = analysisInp(setup, after, "mesh.inp", &why, bolts);
        CHECK(why.isEmpty() || (error = why, text.isEmpty()));
        return text;
    }
};

Cut cut(const QString &part, const QJsonObject &setup, double size, int order = 2)
{
    Cut c;
    c.setup = gf::core::readSetup(setup, &c.error);
    if (!c.error.isEmpty())
        return c;
    c.before = gf::mesh::meshStep(part, gf::mesh::Recipe{size, order}, &c.error);
    if (c.error.isEmpty())
        gf::mesh::addGroupSets(c.before, c.setup, &c.error);
    if (c.error.isEmpty())
        c.after = cutBolts(c.before, c.setup, &c.bolts, &c.error);
    return c;
}

const QString kPins = kStudies + "two-pins", kStud = kStudies + "bolted-stud";

std::set<vtkIdType> nodesOf(vtkUnstructuredGrid *g, vtkIdType c)
{
    vtkIdType n;
    const vtkIdType *p;
    g->GetCellPoints(c, n, p);
    return {p, p + n};
}

double heightAlong(vtkUnstructuredGrid *g, vtkIdType c, const Bolt &b)
{
    double z = 0;
    const std::set<vtkIdType> its = nodesOf(g, c);
    for (vtkIdType p : its) {
        double x[3];
        g->GetPoint(p, x);
        for (int d = 0; d < 3; ++d)
            z += (x[d] - b.at[size_t(d)]) * b.along[size_t(d)] / double(its.size());
    }
    return z;
}

CASE(each_pin_is_cut_across_its_middle)
{
    for (int order : {1, 2}) {
        const Cut c = cut(kPins + "/pins.step", setupOf(kPins), 3, order);
        CHECK(c.error.isEmpty() && c.bolts.size() == 2);
        if (c.bolts.size() != 2)
            return;
        const double third = 1 / std::sqrt(3.0);
        const double at[2][3] = {{0, 0, 20}, {40, 10, 10}}, along[2][3] = {{0, 0, 1}, {third, third, third}}, radius[2] = {4, 3};
        vtkUnstructuredGrid *was = c.before.points[0].grid, *now = c.after.points[0].grid;
        size_t doubled = 0;
        for (int k = 0; k < 2; ++k) {
            const Bolt &b = c.bolts[size_t(k)];
            for (int d = 0; d < 3; ++d)
                CHECK(std::abs(b.at[size_t(d)] - at[k][d]) < 1e-6 && std::abs(b.along[size_t(d)] - along[k][d]) < 1e-9);
            CHECK(std::abs(b.radius - radius[k]) < 1e-6 && b.whole > 0.8 && b.whole <= 1 && b.force == 12000);
            CHECK(b.name == QString("Pins, %1 of 2").arg(k + 1));
            doubled += b.nodes.size();
            // Nothing left that holds the two sides together: none of the
            // elements that meet the cut by an edge or a corner either.
            std::set<vtkIdType> one, other;
            for (const auto &[p, q] : b.nodes) {
                one.insert(p);
                other.insert(q);
                double x[3], y[3];
                now->GetPoint(p, x);
                now->GetPoint(q, y);
                CHECK(std::equal(x, x + 3, y));
            }
            for (vtkIdType e = 0; e < now->GetNumberOfCells(); ++e)
                for (vtkIdType p : nodesOf(now, e)) {
                    if (one.count(p))
                        CHECK(heightAlong(now, e, b) < 0);
                    if (other.count(p))
                        CHECK(heightAlong(now, e, b) > 0);
                }
        }
        CHECK(now->GetNumberOfPoints() == was->GetNumberOfPoints() + vtkIdType(doubled) && now->GetNumberOfCells() == was->GetNumberOfCells());
        // The doubles have ids of their own, and are in their originals' sets.
        std::set<long long> ids;
        for (vtkIdType p = 0; p < now->GetNumberOfPoints(); ++p)
            ids.insert(static_cast<long long>(now->GetPointData()->GetArray("node id")->GetTuple1(p)));
        CHECK(vtkIdType(ids.size()) == now->GetNumberOfPoints() && c.bolts[0].length > *ids.rbegin()
              && c.bolts[1].length == c.bolts[0].length + 1);
        CHECK(gf::core::sideFaces(now).size() == gf::core::sideFaces(was).size());
        for (const gf::core::NamedSet &s : c.after.sets)
            if (s.nodes && s.name == "Upright")
                for (const auto &[p, q] : c.bolts[0].nodes)
                    CHECK(std::count(s.members.begin(), s.members.end(), q) == 1);
    }
}

CASE(the_deck_ties_each_pair_to_the_bolts_length)
{
    Cut c = cut(kStud + "/sleeve.step", setupOf(kStud), 5);
    CHECK(c.error.isEmpty() && c.bolts.size() == 1);
    if (c.bolts.size() != 1)
        return;
    const QString deck = c.deck(), length = QString::number(c.bolts[0].length);
    CHECK(deck.contains("*NODE, NSET=GFBOLTS\n" + length + ", 0, 0, 40\n"));
    CHECK(deck.count("*EQUATION\n2\n") == 2 * int(c.bolts[0].nodes.size()) && deck.count("*EQUATION\n3\n") == int(c.bolts[0].nodes.size()));
    CHECK(deck.contains(", 3, -1, " + length + ", 1, 1\n"));
    const QString one = deck.section("** step Tighten\n", 1).section("*END STEP", 0, 0), two = deck.section("** step Pull\n", 1);
    CHECK(one.contains("*CLOAD\n" + length + ", 1, 10000\n") && !one.contains("FIXED"));
    CHECK(two.contains("*BOUNDARY, FIXED\nGFBOLTS, 1, 1\n") && two.contains("\n" + length + ", 1, 0\n"));
    CHECK(deck.count("*NODE PRINT, NSET=GFBOLTS\nU, RF\n") == 2);
    // Shaken: its length kept in the modes, and no more put on it by what is made of them.
    for (const bool swings : {false, true}) {
        QJsonObject shaking = setupOf(kStud);
        QJsonArray both = shaking["steps"].toArray();
        QJsonObject last = both[1].toObject();
        last["kind"] = swings ? "response over time" : "frequency response";
        last["preload"] = true, last["damping"] = 0.02, last["output"] = QJsonArray{"displacement"};
        if (swings)
            last["over time"] = QJsonObject{{"duration", 0.001}, {"time step", 1e-5}};
        else
            last["from"] = 5, last["to"] = 500;
        both[1] = last;
        shaking["steps"] = both;
        QJsonObject materials = shaking["materials"].toObject();
        for (const QString &m : materials.keys()) {
            QJsonObject material = materials[m].toObject(), values = material["values"].toObject();
            values["Density"] = 7.85e-9;
            material["values"] = values;
            materials[m] = material;
        }
        shaking["materials"] = materials;
        const gf::core::Setup kept = c.setup;
        c.setup = gf::core::readSetup(shaking, &c.error);
        CHECK(c.error.isEmpty() && needsRepairs(c.setup).startsWith("step " + c.setup.steps[1].name));
        const QString made = c.deck(), modes = made.section("*FREQUENCY", 1).section("*END STEP", 0, 0), sum = made.section(swings ? "*MODAL DYNAMIC" : "*STEADY STATE DYNAMICS", 1);
        CHECK(modes.contains("*BOUNDARY, FIXED\nGFBOLTS, 1, 1\n"));
        CHECK(sum.contains("*BOUNDARY\nGFBOLTS, 1, 1, 0\n") && !sum.contains("FIXED") && made.count("*NODE PRINT, NSET=GFBOLTS") == 1);
        c.setup = kept;
    }
    // A step that drops what came before holds the bolt all the same.
    QJsonObject setup = setupOf(kStud);
    QJsonArray steps = setup["steps"].toArray();
    QJsonObject last = steps[1].toObject();
    last["replace"] = true;
    steps[1] = last;
    setup["steps"] = steps;
    c.setup = gf::core::readSetup(setup, &c.error);
    const QString replaced = c.deck();
    CHECK(replaced.contains("*BOUNDARY, FIXED\nGFBOLTS, 1, 1\n") && replaced.indexOf("*BOUNDARY, OP=NEW") < replaced.indexOf("*BOUNDARY, FIXED"));
    // The mesh as it was, uncut: refused, not solved without the bolt.
    QString error;
    CHECK(analysisInp(c.setup, c.before, "mesh.inp", &error).isEmpty() && error.contains("not cut"));
}

CASE(a_shank_cut_at_planes_of_symmetry)
{
    const QString joint = QString(GF_EXAMPLES) + "/bolted-joint";
    Cut c;
    c.setup = gf::core::readSetup(setupOf(joint), &c.error);
    gf::mesh::Recipe recipe{4, 2};
    recipe.apart = true;
    c.before = gf::mesh::meshStep(joint + "/joint.step", recipe, &c.error);
    gf::mesh::addGroupSets(c.before, c.setup, &c.error);
    c.after = cutBolts(c.before, c.setup, &c.bolts, &c.error);
    CHECK(c.error.isEmpty() && c.bolts.size() == 1);
    if (c.bolts.size() != 1)
        return;
    CHECK(c.bolts[0].whole > 0.2 && c.bolts[0].whole <= 0.25);
    // No equation where the plane holds both nodes of a pair already.
    const QString deck = c.deck();
    CHECK(c.error.isEmpty() && deck.count("*EQUATION") > 0 && deck.count("*EQUATION") < 3 * int(c.bolts[0].nodes.size()));
    CHECK(boltNotes(c.setup, c.bolts, {}).join('\n').contains("% of a round shank is in the part"));
}

CASE(what_is_no_free_shank_is_refused)
{
    auto loads = [](const QString &group) { return QJsonObject{{"loads", QJsonArray{QJsonObject{{"group", group}, {"bolt", QJsonObject{{"force", 1}}}}}}}; };
    const QString pins = kPins + "/pins.step";
    CHECK(cut(pins, setupOf(kPins, {}, loads("Hole")), 3).error.contains("face 13 is a hole's"));
    CHECK(cut(pins, setupOf(kPins, {}, loads("Ends")), 3).error.contains("face 2 is not a cylinder"));
    // The sleeve joined to the stud all along: something else holds it there.
    QJsonObject setup = setupOf(kStud);
    QJsonObject groups = setup["groups"].toObject();
    groups["Held"] = QJsonObject{{"faces", QJsonArray{1}}};
    setup["groups"] = groups;
    setup["supports"] = QJsonArray{QJsonObject{{"group", "Bottom"}, {"fixed", true}}, QJsonObject{{"group", "Held"}, {"fixed", true}}};
    Cut held = cut(kStud + "/sleeve.step", setup, 5);
    CHECK(held.error.isEmpty());
    QString error;
    CHECK(analysisInp(held.setup, held.after, "mesh.inp", &error, held.bolts).isEmpty() && error.contains("the support \"Held\" is on the shank"));
    // A mesh that does not say which face each side is on.
    held.before.points[0].grid->GetFieldData()->RemoveArray("side faces");
    cutBolts(held.before, held.setup, &held.bolts, &error);
    CHECK(error.contains("mesh the part again") && held.bolts.empty());
}

CASE(bolts_are_tightened_once_and_first)
{
    auto refused = [](const QJsonObject &setup) {
        QString error;
        gf::core::readSetup(setup, &error);
        return error;
    };
    const QJsonObject bolt{{"group", "Shank"}, {"bolt", QJsonObject{{"force", 5}}}};
    CHECK(refused(setupOf(kStud)).isEmpty());
    QJsonObject setup = setupOf(kStud);
    QJsonArray steps = setup["steps"].toArray();
    QJsonObject later = steps[1].toObject();
    later["loads"] = QJsonArray{bolt};
    steps[1] = later;
    setup["steps"] = steps;
    CHECK(refused(setup).contains("tightened in the first step"));
    later = QJsonObject{{"name", "Ring"}, {"kind", "frequency"}, {"output", QJsonArray{"displacement"}}};
    steps[1] = later;
    setup["steps"] = steps;
    CHECK(refused(setup).contains("step \"Ring\": bolts are tightened before it"));
    later["preload"] = true;
    steps[1] = later;
    setup["steps"] = steps;
    CHECK(refused(setup).isEmpty());
    later["kind"] = "buckle";
    steps[1] = later;
    setup["steps"] = steps;
    CHECK(refused(setup).contains("a buckle step with tightened bolts is not checked yet"));
    CHECK(refused(setupOf(kStud, {}, {{"loads", QJsonArray{bolt, bolt}}})).contains("face 1 is a bolt in \"Shank\" already"));
    for (const QJsonValue &force : {QJsonValue(0), QJsonValue(-5), QJsonValue("much")})
        CHECK(refused(setupOf(kStud, {}, {{"loads", QJsonArray{QJsonObject{{"group", "Shank"}, {"bolt", QJsonObject{{"force", force}}}}}}}))
                  .contains("a force above 0"));
    CHECK(refused(setupOf(kStud, {}, {{"loads", QJsonArray{QJsonObject{{"group", "Stud"}, {"bolt", QJsonObject{{"force", 5}}}}}}}))
              .contains("the round face of its shank"));
}

CASE(what_each_bolt_pulls_with_is_read_and_said)
{
    QString error;
    const gf::core::Setup setup = gf::core::readSetup(setupOf(kStud), &error);
    Bolt b;
    b.group = b.name = "Shank";
    b.force = 10000;
    b.length = 3178;
    // ccx 2.23's own words, a second set's among them.
    const QString dat = "\n displacements (vx,vy,vz) for set GFBOLTS and time  0.1000000E+01\n\n      3178  3.603004E-02  0.000000E+00  0.000000E+00\n"
                        "\n forces (fx,fy,fz) for set GFBOLTS and time  0.1000000E+01\n\n      3178  1.000000E+04  0.000000E+00  0.000000E+00\n"
                        "\n forces (fx,fy,fz) for set OTHER and time  0.1000000E+01\n\n      3178  7.000000E+00  0.000000E+00  0.000000E+00\n"
                        "\n displacements (vx,vy,vz) for set GFBOLTS and time  0.2000000E+01\n\n      3178  3.603004E-02  0.000000E+00  0.000000E+00\n"
                        "\n forces (fx,fy,fz) for set GFBOLTS and time  0.2000000E+01\n\n      3178  1.277546E+04  0.000000E+00  0.000000E+00\n";
    const auto states = boltStates(dat, {b}, &error);
    CHECK(error.isEmpty() && states.size() == 1 && states[0].size() == 2);
    const QJsonArray report = boltReport(setup, {b}, states);
    CHECK(report[0]["steps"][0]["force"].toDouble() == 10000 && report[0]["steps"][1]["force"].toDouble() == 12775.46
          && report[0]["steps"][1]["step"].toString() == "Pull");
    CHECK(boltWords(report, setup.units).value(0)
          == "bolt Shank: drawn in 0.03603 mm; it pulls with 10000 N at the end of Tighten, 12775 N at the end of Pull");
    CHECK(boltNotes(setup, {b}, report).isEmpty());
    boltStates("", {b}, &error);
    CHECK(error.contains("not in it"));
    // Loaded as it is tightened, its force cannot follow; pushed, it is said.
    gf::core::Setup at_once = setup;
    at_once.steps[0].loads.push_back(setup.steps[1].loads[0]);
    CHECK(boltNotes(at_once, {b}, report).join('\n').contains("give them in a step after it"));
    auto pushed = states;
    pushed[0][1].force = -20;
    CHECK(boltNotes(setup, {b}, boltReport(setup, {b}, pushed)).join('\n').contains("pushes instead of pulling at the end of step Pull (-20 N)"));
}

CASE(a_bolt_is_given_and_changed_in_a_study)
{
    QString error;
    gf::core::LoadChoice c;
    c.kind = gf::core::LoadChoice::Kind::Bolt;
    c.group = "Shank";
    CHECK(gf::core::entryOf(c, &error).isEmpty() && error.contains("above 0"));
    c.magnitude = 2500;
    const QJsonObject entry = gf::core::entryOf(c, &error);
    CHECK(entry == QJsonObject({{"group", "Shank"}, {"bolt", QJsonObject{{"force", 2500}}}}));
    CHECK(gf::core::choiceOf(entry).kind == gf::core::LoadChoice::Kind::Bolt && gf::core::choiceOf(entry).magnitude == 2500);
    QTemporaryDir dir;
    const QString study = dir.path() + "/stud";
    CHECK(QDir().mkpath(study) && QFile::copy(kStud + "/study.json", study + "/study.json")
          && QFile::copy(kStud + "/sleeve.step", study + "/sleeve.step"));
    CHECK(gf::core::addItem(study, "supports", entry, &error).isEmpty() && !error.isEmpty());
    CHECK(gf::core::editStudy(study, "load:0:0", {{"force", 7000.0}}, &error) && error.isEmpty());
    const gf::core::Study read = gf::core::readStudy(study, &error);
    CHECK(read.setup.steps[0].loads[0].force == 7000);
    QStringList words;
    std::function<void(const gf::core::OutlineItem &)> walk = [&](const gf::core::OutlineItem &i) {
        words << i.title + ": " + i.detail;
        for (const auto &child : i.children)
            walk(child);
    };
    for (const auto &i : gf::core::studyOutline(read))
        walk(i);
    CHECK(words.contains("Bolt: Shank: tightened to 7000 N, then held at that length"));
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
    double force(int bolt, int step) const { return report["bolts"][bolt]["steps"][step]["force"].toDouble(); }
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

// The stress along `way`, its least and most over the nodes within `reach` of a
// point along it and up to `radius` off its axis.
std::pair<double, double> stressAlong(vtkUnstructuredGrid *g, const double at[3], const double way[3], double radius, double reach)
{
    std::pair<double, double> out{1e300, -1e300};
    vtkDataArray *s = g ? g->GetPointData()->GetArray("STRESS") : nullptr;
    CHECK(s && s->GetNumberOfComponents() == 6);
    for (vtkIdType p = 0; s && p < g->GetNumberOfPoints(); ++p) {
        double x[3], t[6];
        g->GetPoint(p, x);
        double z = 0, r = 0;
        for (int d = 0; d < 3; ++d)
            z += (x[d] - at[d]) * way[d];
        for (int d = 0; d < 3; ++d)
            r += std::pow(x[d] - at[d] - z * way[d], 2);
        if (std::abs(z) > reach || std::sqrt(r) > radius * 1.001)
            continue;
        s->GetTuple(p, t);  // xx yy zz xy yz zx
        const double a = way[0], b = way[1], c = way[2];
        const double v = a * a * t[0] + b * b * t[1] + c * c * t[2] + 2 * (a * b * t[3] + b * c * t[4] + c * a * t[5]);
        out = {std::min(out.first, v), std::max(out.second, v)};
    }
    return out;
}

int solved(const QString &gfStudy, const QString &examples, const QString &out)
{
    constexpr double pi = std::numbers::pi, E = 210000;
    auto within = [](double v, double hand, double share) { return std::abs(v / hand - 1) < share; };

    Solved stud = solve(gfStudy, kStud, "sleeve.step", out + "/stud", studyAt(kStud));
    const double A = pi * 25, B = pi * (225 - 64), drawn = 10000 * 60 / E * (1 / A + 1 / B), pulled = 10000 + 8000 * A / (A + B);
    std::printf("the stud: drawn in %g mm, by hand %g; then pulls with %g N, by hand %g\n",
                stud.report["bolts"][0]["steps"][0]["drawn in"].toDouble(), drawn, stud.force(0, 1), pulled);
    CHECK(within(stud.report["bolts"][0]["steps"][0]["drawn in"].toDouble(), drawn, 0.015));
    CHECK(within(stud.force(0, 0), 10000, 1e-6) && within(stud.force(0, 1), pulled, 0.002));
    const double middle[3] = {0, 0, 40}, up[3] = {0, 0, 1};
    for (int step : {1, 2}) {
        const auto [least, most] = stressAlong(stud.at(step), middle, up, 5, 15);
        const double hand = (step == 1 ? 10000 : pulled) / A;
        std::printf("  step %d: %g to %g MPa along it, at its cut too; by hand %g\n", step, least, most, hand);
        CHECK(within(least, hand, 0.005) && within(most, hand, 0.005));
    }

    // Tilted, every direction is in the ties.
    Solved pins = solve(gfStudy, kPins, "pins.step", out + "/pins", studyAt(kPins));
    const double third = 1 / std::sqrt(3.0), at[2][3] = {{0, 0, 20}, {40, 10, 10}}, way[2][3] = {{0, 0, 1}, {third, third, third}};
    const double radius[2] = {4, 3}, length[2] = {40, 20 * std::sqrt(3.0)};
    for (int k = 0; k < 2; ++k) {
        const double section = pi * radius[k] * radius[k], hand = 12000 / section, in = 12000 * length[k] / (E * section);
        const auto [least, most] = stressAlong(pins.at(1), at[k], way[k], radius[k], 5);
        const double its = pins.report["bolts"][k]["steps"][0]["drawn in"].toDouble();
        std::printf("pin %d: %g to %g MPa, by hand %g; drawn in %g mm, by hand %g\n", k + 1, least, most, hand, its, in);
        CHECK(within(least, hand, 0.01) && within(most, hand, 0.01) && within(its, in, 0.03));
    }

    // Plates in contact: pulled harder than it was tightened, the joint opens
    // and the bolt has the whole pull, which statics alone says.
    const QString joint = examples + "/bolted-joint";
    QJsonObject study = studyAt(joint), setup = study["setup"].toObject();
    QJsonArray steps = setup["steps"].toArray();
    QJsonObject pull = steps[1].toObject();
    QJsonArray loads = pull["loads"].toArray();
    QJsonObject load = loads[0].toObject();
    const Solved shut = solve(gfStudy, joint, "joint.step", out + "/shut", study);
    load["force"] = QJsonObject{{"z", 8000}};
    loads[0] = load;
    pull["loads"] = loads;
    steps[1] = pull;
    setup["steps"] = steps;
    study["setup"] = setup;
    const Solved open = solve(gfStudy, joint, "joint.step", out + "/open", study);
    std::printf("the joint: tightened to 5000 N, %g N under a pull of 2000 and %g N under one of 8000\n", shut.force(0, 1), open.force(0, 1));
    CHECK(within(shut.force(0, 0), 5000, 1e-6) && within(shut.force(0, 1), 5000, 0.02));
    CHECK(within(open.force(0, 1), 8000, 1e-4));

    // A round bar held at both ends, tightened to 30 kN: it rings as a clamped beam
    // with shear under that tension, 13.49 % higher than slack (1137.7 Hz; Ritz's
    // method). The solid's own ends are a little stiffer than a beam's.
    const QJsonObject steel{{"values", QJsonObject{{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"Density", 7.85e-9}}}};
    const QJsonObject rings{{"name", "Rings"}, {"kind", "frequency"}, {"modes", 2}, {"output", QJsonArray{"displacement"}}};
    QJsonObject tight = rings;
    tight["preload"] = true;
    const QJsonObject tighten{{"name", "Tighten"}, {"kind", "static"}, {"output", QJsonArray{"displacement"}},
                              {"loads", QJsonArray{QJsonObject{{"group", "Round"}, {"bolt", QJsonObject{{"force", 30000}}}}}}};
    double first[2] = {};
    for (int k = 0; k < 2; ++k) {
        QJsonObject bar = studyAt(joint);
        bar["setup"] = QJsonObject{{"units", "mm-N-s"},
                                   {"groups", QJsonObject{{"Bar", QJsonObject{{"solids", QJsonArray{1}}}}, {"Round", QJsonObject{{"faces", QJsonArray{1}}}},
                                                          {"Ends", QJsonObject{{"faces", QJsonArray{2, 3}}}}}},
                                   {"materials", QJsonObject{{"Steel", steel}}},
                                   {"assign", QJsonObject{{"Bar", "Steel"}}},
                                   {"supports", QJsonArray{QJsonObject{{"group", "Ends"}, {"fixed", true}}}},
                                   {"steps", k ? QJsonArray{tighten, tight} : QJsonArray{rings}}};
        const QJsonArray made = bar["steps"].toArray();
        QJsonObject part = made[0].toObject(), mesh = made[1].toObject();
        part["file"] = "round-bar.step";
        mesh["parameters"] = QJsonObject{{"maxSize", 4}, {"order", 2}};
        bar["steps"] = QJsonArray{part, mesh, made[2]};
        const QString to = out + (k ? "/tight" : "/slack");
        const Solved s = solve(gfStudy, GF_FIXTURES "/step", "round-bar.step", to, bar);
        QFile dat(to + "/steps/solve/runs/1/work/job.dat");
        QString error;
        CHECK(dat.open(QIODevice::ReadOnly));
        const std::vector<double> f = naturalFrequencies(QString::fromLatin1(dat.readAll()), &error);
        CHECK(f.size() == 2);
        first[k] = f.empty() ? 0 : f[0];
        if (k)  // its force told for the step that tightened it, not for the modes
            CHECK(s.report["bolts"][0]["steps"].toArray().size() == 1 && within(s.report["bolts"][0]["steps"][0]["force"].toDouble(), 30000, 1e-6));
    }
    std::printf("a bar rings at %g Hz slack, by hand 1137.7, and %g tightened: %g times, by hand 1.1349\n", first[0], first[1], first[1] / first[0]);
    CHECK(within(first[0], 1137.7, 0.01) && within(first[1] / first[0], 1.1349, 0.002));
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
