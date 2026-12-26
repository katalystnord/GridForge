// A part shaken by loads that come and go as their tables say (study spec 4.13):
// what the set-up takes and refuses, the deck's cards and tables, what is said of
// the results, and the study's own edits. With "--beam GF_STUDY EXAMPLES OUT"
// examples/shocked-beam solved by the real ccx, held to beam theory, its modes
// followed through the shock by hand; then two loads with tables of their own on
// the same faces, held to the one load they add up to.

#include "calculix/DeckWriter.h"
#include "calculix/FrequencyResponse.h"
#include "core/LoadChoice.h"
#include "core/MaterialChoice.h"
#include "core/Refine.h"
#include "core/Setup.h"
#include "core/Stress.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"
#include "core/TimeTable.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"

#include <vtkSmartPointer.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <vtkDoubleArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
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

QJsonObject example()
{
    QFile f(QString(GF_EXAMPLES) + "/shocked-beam/study.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
}

QJsonObject changedStudy(const QJsonObject &changed)
{
    QJsonObject study = example(), setup = study["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
    for (const QString &key : changed.keys())
        changed[key].isNull() ? step.remove(key) : void(step[key] = changed[key]);
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    return study;
}
gf::core::Setup beam(const QJsonObject &changed, QString *error)
{
    return gf::core::readSetup(changedStudy(changed)["setup"].toObject(), error);
}

QJsonArray table(const std::vector<std::array<double, 2>> &rows)
{
    QJsonArray out;
    for (const auto &[time, share] : rows)
        out.append(QJsonArray{time, share});
    return out;
}
QJsonObject push(double force, const QJsonArray &over = {})
{
    QJsonObject o{{"group", "Tip"}, {"force", QJsonObject{{"y", force}}}};
    if (!over.isEmpty())
        o["over time"] = over;
    return o;
}

CASE(loads_with_tables_of_their_own_are_read)
{
    QString error;
    gf::core::Setup s = beam({}, &error);
    CHECK(error.isEmpty() && s.steps.size() == 1);
    if (s.steps.empty())
        return;
    const gf::core::AnalysisStep &step = s.steps[0];
    CHECK(step.overTime && step.overTime->duration == 0.03 && step.overTime->keepEvery == 0.0004 && step.damping == 0.02 && step.modes == 20);
    CHECK(step.loads.size() == 1 && step.loads[0].share.points.size() == 21 && !step.loads[0].share.repeats);
    CHECK(gf::core::ofModes(step) && gf::core::neededValues(s).contains("Density"));
    CHECK(gf::core::whyNotRefined(s).contains("largest somewhere on the way there"));
    s = beam({{"damping", 0}, {"modes", 5}, {"loads", QJsonArray{push(10)}}}, &error);
    CHECK(error.isEmpty() && s.steps[0].damping == 0.0 && s.steps[0].modes == 5 && s.steps[0].loads[0].share.points.empty());

    auto refused = [&](const QJsonObject &changed) {
        QString why;
        beam(changed, &why);
        return why;
    };
    CHECK(refused({{"over time", QJsonValue()}}).contains("steps[0].over time: not given"));
    CHECK(refused({{"damping", QJsonValue()}}).contains("steps[0].damping: a share of critical damping, from 0"));
    CHECK(refused({{"damping", 1}}).contains("below 1 (2 % is 0.02)"));
    CHECK(refused({{"from", 10}}).contains("only a frequency or a frequency response step has it"));
    CHECK(refused({{"increments", QJsonObject{{"initial", 0.1}}}}).contains("a response over time has none"));
    CHECK(refused({{"over time", QJsonObject{{"duration", 0.03}, {"time step", 0.0001}, {"starts from", "rest"}}}}).contains("starts from"));
    CHECK(refused({{"loads", QJsonArray{QJsonObject{{"group", "Tip"}, {"displacement", QJsonObject{{"y", 1}}}}}}})
              .contains("steps[0].loads[0]: a response over time takes a force, a moment, a pressure or gravity"));
    CHECK(refused({{"loads", QJsonArray{push(1, table({{0, 0}, {0.01, 0}}))}}}).contains("0 all the time: nothing would act"));
    CHECK(refused({{"loads", QJsonArray{push(1, table({{0.01, 0}, {0.02, 1}}))}}}).contains("the first time is to be 0"));
    // Up and down again between two steps: ccx would never see it.
    CHECK(refused({{"loads", QJsonArray{push(1, table({{0, 0}, {0.00004, 1}, {0.00008, 0}}))}}})
              .contains("it turns at 4e-05 s and is back by 8e-05 s, within one time step of 0.0001 s"));
    QJsonObject again = push(1);
    again["repeats"] = true;
    CHECK(refused({{"loads", QJsonArray{again}}}).contains("nothing to repeat"));
    // Another kind of step says so rather than dropping the table.
    CHECK(refused({{"kind", "static"}, {"over time", QJsonValue()}, {"damping", QJsonValue()}})
              .contains("steps[0].loads[0].over time: a static step's load has none; a response over time's or an impact's has"));
    QJsonObject setup = example()["setup"].toObject();
    setup["steps"] = QJsonArray{setup["steps"].toArray()[0], QJsonObject{{"name", "Still"}, {"kind", "static"}}};
    gf::core::readSetup(setup, &error);
    CHECK(error.contains("steps[1]: a response over time step "));
}

CASE(the_steps_fit_between_the_times_kept)
{
    // ccx runs past the end where they do not (0.03025 s of 0.03, 2.23).
    gf::core::OverTime over;
    over.duration = 0.03, over.timeStep = 0.0001, over.keepEvery = 0.00025;
    CHECK(gf::core::fittedSteps(over).perKept == 3 && std::abs(gf::core::fittedSteps(over).length - 0.00025 / 3) < 1e-18);
    over.keepEvery = 0.001;  // 0.001 / 0.0001 is 10 but for a rounding
    CHECK(gf::core::fittedSteps(over).perKept == 10);
    over.timeStep = 0.001;
    CHECK(gf::core::fittedSteps(over).perKept == 1 && gf::core::fittedSteps(over).length == 0.001);
}

// The lines under a card, up to the next.
QStringList under(const QString &deck, const QString &card)
{
    QStringList out;
    const qsizetype at = deck.indexOf(card + "\n");
    if (at < 0)
        return out;
    for (const QString &line : deck.mid(at + card.size() + 1).split('\n')) {
        if (line.startsWith('*'))
            break;
        out << line;
    }
    return out;
}

CASE(the_deck_finds_the_modes_and_then_follows_them)
{
    QString error;
    gf::core::Setup s = beam({}, &error);
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/shocked-beam/beam.step", gf::mesh::Recipe{8, 2}, &error);
    gf::mesh::addGroupSets(mesh, s, &error);
    CHECK(error.isEmpty());
    QString deck = analysisInp(s, mesh, "mesh.inp", &error);
    CHECK(error.isEmpty());
    CHECK(deck.contains("*STEP\n*FREQUENCY, STORAGE=YES\n20\n*END STEP\n"));
    CHECK(deck.contains("*STEP, INC=1000000\n*MODAL DYNAMIC\n1e-04, 0.03\n*MODAL DAMPING\n1, 20, 0.02\n*DLOAD, AMPLITUDE=L1\nEALL, GRAV, 147150, 0, 1, 0\n"));
    CHECK(deck.endsWith("*NODE FILE, FREQUENCY=4\nU, RF\n*EL FILE, FREQUENCY=4\nS\n*END STEP\n"));
    CHECK(under(deck, "*AMPLITUDE, NAME=L1").size() == 21 && deck.indexOf("*AMPLITUDE") < deck.indexOf("*STEP"));
    // No damping, and a load that acts at once and stays: no card, no table.
    deck = analysisInp(beam({{"damping", 0}, {"loads", QJsonArray{push(10)}}}, &error), mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && !deck.contains("*MODAL DAMPING") && !deck.contains("AMPLITUDE") && under(deck, "*CLOAD").size() > 3);

    // One mode alone damped.
    deck = analysisInp(beam({{"damping", QJsonObject{{"mass", 20}, {"stiffness", 1e-5}}}}, &error), mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("*MODAL DAMPING, RAYLEIGH\n1, 20, 20, 1e-05\n") && !deck.contains("*MODAL DAMPING\n")
          && deck.contains("damping by the mass and the stiffness"));
    deck = analysisInp(beam({{"damping", 0}, {"damping by mode", QJsonArray{QJsonArray{2, 0.05}, QJsonArray{3, 0}}}}, &error), mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("*MODAL DAMPING\n2, 2, 0.05\n3, 3, 0\n*DLOAD"));

    // Three on the same faces, ccx's stop: one table of their sum, as shares of the
    // largest, for every node alike; times of either.
    const QJsonArray one = table({{0, 0}, {0.01, 1}, {0.02, 0}}), other = table({{0, 1}, {0.004, 0}});
    s = beam({{"loads", QJsonArray{push(10, one), push(-4, other), push(3)}}}, &error);
    CHECK(error.isEmpty());
    deck = analysisInp(s, mesh, "mesh.inp", &error);
    CHECK(error.isEmpty());
    const QStringList alone = under(analysisInp(beam({{"loads", QJsonArray{push(1)}}}, &error), mesh, "mesh.inp", &error), "*CLOAD");
    const QStringList sum = under(deck, "*AMPLITUDE, NAME=SUM1"), forces = under(deck, "*CLOAD, AMPLITUDE=SUM1");
    CHECK(sum.size() == 4 && !forces.isEmpty() && !deck.contains("*CLOAD\n") && deck.count("NAME=SUM") == 1 && forces.size() == alone.size());
    if (sum.size() == 4 && !alone.isEmpty()) {
        CHECK(std::abs(forces[0].section(',', 2).toDouble() / alone[0].section(',', 2).toDouble() - 10) < 1e-9);
        const double wanted[4][2] = {{0, -0.1}, {0.004, 0.7}, {0.01, 1.3}, {0.02, 0.3}};
        for (int k = 0; k < 4; ++k)
            CHECK(std::abs(sum[k].section(',', 0, 0).toDouble() - wanted[k][0]) < 1e-12
                  && std::abs(sum[k].section(',', 1).toDouble() - wanted[k][1]) < 1e-8);
    }
    // With the same table they are simply added.
    deck = analysisInp(beam({{"loads", QJsonArray{push(10, one), push(-4, one)}}}, &error), mesh, "mesh.inp", &error);
    CHECK(!deck.contains("SUM") && under(deck, "*CLOAD, AMPLITUDE=L1").size() == alone.size());
    // Gravity twice the same way, which ccx takes wrong without a word; two ways are two.
    auto pull = [](double y, double z, const QJsonArray &over) { return QJsonObject{{"gravity", QJsonObject{{"y", y}, {"z", z}}}, {"over time", over}}; };
    deck = analysisInp(beam({{"loads", QJsonArray{pull(100, 0, one), pull(50, 0, other), pull(0, 7, other)}}}, &error), mesh, "mesh.inp", &error);
    CHECK(deck.count("GRAV") == 2 && under(deck, "*DLOAD, AMPLITUDE=SUM1") == QStringList("EALL, GRAV, 100, 0, 1, 0")
          && under(deck, "*DLOAD, AMPLITUDE=L3") == QStringList("EALL, GRAV, 7, 0, 0, 1"));
    CHECK(under(deck, "*AMPLITUDE, NAME=SUM1") == QStringList({"0, 0.5", "0.004, 0.4", "0.01, 1", "0.02, 0"}));
    // Pressures on the same faces: one table for them all, not one a face.
    auto press = [](double p, const QJsonArray &over) { return QJsonObject{{"group", "Tip"}, {"pressure", p}, {"over time", over}}; };
    deck = analysisInp(beam({{"loads", QJsonArray{press(2, one), press(1, other)}}}, &error), mesh, "mesh.inp", &error);
    CHECK(deck.count("NAME=SUM") == 1 && under(deck, "*DLOAD, AMPLITUDE=SUM1").size() > 1);

    auto refused = [&](auto change) {
        gf::core::Setup t = beam({}, &error);
        change(t);
        CHECK(analysisInp(t, mesh, "mesh.inp", &error).isEmpty());
        return error;
    };
    CHECK(refused([](gf::core::Setup &t) { t.materials[0].values.erase("Density"); })
          == "step Shock: a response over time needs the mass, but material Steel has no Density");
    CHECK(refused([](gf::core::Setup &t) { t.supports.clear(); })
              .startsWith("step Shock: nothing holds the part, so it stands on nothing that could shake it"));
    CHECK(refused([](gf::core::Setup &t) { t.steps[0].output << "strain"; })
          == "step Shock: output \"strain\"; a response over time gives displacement, reaction and stress");
}

CASE(what_is_said_of_its_largest)
{
    QString error;
    const gf::core::Setup s = beam({}, &error);
    gf::core::ResultsSeries series;
    for (double t : {0.0004, 0.0008, 0.0012}) {
        vtkNew<vtkPoints> points;
        points->InsertNextPoint(0, 0, 0);
        points->InsertNextPoint(1, 0, 0);
        vtkSmartPointer<vtkUnstructuredGrid> g = vtkSmartPointer<vtkUnstructuredGrid>::New();
        g->SetPoints(points);
        vtkNew<vtkDoubleArray> d, m;
        d->SetName("DISP");
        d->SetNumberOfComponents(3);
        d->InsertNextTuple3(0, 0, 0);
        d->InsertNextTuple3(0, -3 * t, 4 * t);
        m->SetName(gf::core::kVonMisesName);
        m->InsertNextValue(t == 0.0008 ? 90 : 10);
        m->InsertNextValue(0);
        g->GetPointData()->AddArray(d);
        g->GetPointData()->AddArray(m);
        gf::core::TimePoint point;
        point.time = t;
        point.grid = g;
        series.points.push_back(point);
    }
    gf::core::TimeTable t = swingTable(series, s);
    CHECK(t.heads == QStringList({"time s", "largest displacement mm", "largest von Mises stress MPa"}) && t.rows() == 3);
    CHECK(t.rows() == 3 && std::abs(t.columns[1][2] - 0.006) < 1e-12 && t.columns[2][1] == 90);
    // Growing to the end; and ten times kept to the slowest swing.
    const QStringList notes = swingNotes({209.3}, t, s.steps[0]);
    CHECK(notes.size() == 1 && notes[0].contains("largest at the end, 0.0012 s"));
    t.columns[1] = {1, 3, 2};
    CHECK(swingNotes({209.3}, t, s.steps[0]).isEmpty() && swingNotes({250}, t, s.steps[0]).isEmpty());
    CHECK(swingNotes({260}, t, s.steps[0]).size() == 1 && swingNotes({260}, t, s.steps[0])[0].contains("keep ten to a swing, every 0.00038 s or less"));
    gf::core::Setup still = s;
    still.steps[0].kind = "static";
    CHECK(swingTable(series, still).rows() == 0);
}

CASE(a_study_is_knocked_and_its_loads_come_and_go)
{
    QTemporaryDir dir;
    const QString study = dir.path() + "/beam";
    QString error;
    CHECK(gf::core::createStudy(study, QString(GF_EXAMPLES) + "/shocked-beam/beam.step", 8, &error));
    CHECK(gf::core::addFaceGroup(study, "Root", {1}, &error) && gf::core::addFaceGroup(study, "Tip", {2}, &error));
    CHECK(gf::core::addStep(study, "Knock", &error, gf::core::kResponseOverTime) && error.isEmpty());
    gf::core::Study s = gf::core::readStudy(study, &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 1 && s.setup.steps[0].overTime && s.setup.steps[0].overTime->keepEvery == 0.001);
    QStringList names;
    for (const auto &f : gf::core::editableFields(s, "step:0"))
        names << f.name;
    CHECK(names == QStringList({"duration", "time step", "keep every", "damping", "modes"}));
    CHECK(gf::core::editStudy(study, "step:0", {{"duration", 0.05}, {"time step", 0.0002}, {"keep every", std::nullopt}, {"damping", 0.01}, {"modes", 8.0}}, &error));
    CHECK(!gf::core::editStudy(study, "step:0", {{"starts from", 1.0}}, &error) && error == "step:0 has no starts from to edit");
    CHECK(!gf::core::editStudy(study, "step:0", {{"from", 1.0}}, &error) && error == "step:0 has no from to edit");
    s = gf::core::readStudy(study, &error);
    CHECK(s.setup.steps[0].overTime->duration == 0.05 && s.setup.steps[0].overTime->keepEvery == 0.0025 && s.setup.steps[0].damping == 0.01
          && s.setup.steps[0].modes == 8);
    // A load's table, written and shown again.
    gf::core::LoadChoice c;
    c.kind = gf::core::LoadChoice::Kind::Force;
    c.group = "Tip";
    c.direction.from = gf::core::Direction::From::Axis;
    c.direction.axis = 1;
    c.magnitude = 10;
    c.shares = {{0, 0}, {0.005, 1}, {0.01, 0}};
    c.repeats = true;
    const QJsonObject entry = gf::core::entryOf(c, &error);
    CHECK(entry["over time"].toArray().size() == 3 && entry["repeats"].toBool());
    CHECK(gf::core::choiceOf(entry).shares == c.shares && gf::core::choiceOf(entry).repeats);
    CHECK(!gf::core::addItem(study, "step:0", entry, &error).isEmpty() && error.isEmpty());
    if (!error.isEmpty())
        std::printf("  %s\n", qPrintable(error));
    CHECK(!gf::core::addItem(study, "step:0", QJsonObject{{"gravity", QJsonObject{{"z", -9810}}}, {"over time", table({{0, 1}, {0.01, 0}})}}, &error).isEmpty());
    s = gf::core::readStudy(study, &error);
    QStringList details;
    for (const gf::core::OutlineItem &item : gf::core::studyOutline(s))
        for (const gf::core::OutlineItem &child : item.children) {
            details << child.detail;
            for (const gf::core::OutlineItem &load : child.children)
                details << load.detail;
        }
    CHECK(details.contains("response over 0.05 s, damping 0.01"));
    CHECK(details.join('\n').contains(", times a share that repeats every 0.01 s") && details.join('\n').contains(" mm/s2, times a share given up to 0.01 s"));
    CHECK(!gf::core::addStep(study, "Rings", &error, "frequency") && error == "a response over time step is the last step of its study");
    CHECK(!gf::core::addStep(study, "Hot", &error, "heat") && error.contains("is the last step of its study"));
}

CASE(a_part_may_be_moving_as_its_swing_starts)
{
    QString error;
    const auto moving = [](const QJsonObject &v) { return QJsonObject{{"moving", QJsonArray{QJsonObject{{"group", "Beam"}, {"velocity", v}}}}}; };
    gf::core::Setup s = beam(moving({{"y", 500}}), &error);
    CHECK(error.isEmpty() && s.steps[0].moving.size() == 1 && s.steps[0].moving[0].velocity[1] == 500);
    beam(moving({{"y", 0}}), &error);
    CHECK(error.contains("steps[0].moving[0].velocity: 0: it does not move"));
    beam({{"moving", QJsonArray{QJsonObject{{"group", "Tip"}, {"velocity", QJsonObject{{"y", 5}}}}}}}, &error);
    CHECK(error.contains("solids move; group \"Tip\" has none"));
    // No load needed with it: thrown to 500 mm/s in two steps of 0.1 ms, 5e6 mm/s2 times 3 and
    // -1/2, whose first moment about time 0 is none.
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/shocked-beam/beam.step", gf::mesh::Recipe{8, 2}, &error);
    gf::mesh::addGroupSets(mesh, s, &error);
    s.steps[0].loads.clear();
    const QString deck = analysisInp(s, mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("Beam, GRAV, 5e+06, 0, 1, 0\n") && !deck.contains("*INITIAL CONDITIONS"));
    CHECK(under(deck, "*AMPLITUDE, NAME=L1") == QStringList({"0, 3", "1e-04, -0.5", "2e-04, 0"}));
    CHECK(deck.contains("** step Shock: Beam moves at 0, 500, 0 as it starts") && deck.contains("from a speed over"));
    s.steps[0].moving.clear();
    CHECK(analysisInp(s, mesh, "mesh.inp", &error).isEmpty() && error.contains("or a part of it moving as it starts"));
}

CASE(what_the_modes_leave_out_over_time_is_found_without_an_acceleration)
{
    // Moved whole along y as a sine, too slow to even itself out, 0.7 of a swing in 0.03 s, sixty times kept: its mass, 32000 mm3
    // of steel, times its acceleration is the push of 10 N and what holds it together.
    QString error;
    gf::core::Setup setup = beam({{"loads", QJsonArray{QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"y", 10}}}}}}}, &error);
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/shocked-beam/beam.step", gf::mesh::Recipe{8, 2}, &error);
    gf::mesh::addGroupSets(mesh, setup, &error);
    CHECK(error.isEmpty());
    std::vector<vtkIdType> root;
    for (const gf::core::NamedSet &s : mesh.sets)
        if (s.nodes && s.name == "Root")
            root = s.members;
    CHECK(!root.empty());
    const double w = 2 * std::numbers::pi * 0.7 / 0.03, mass = 7.85e-9 * 32000;
    auto told = [&](double short_, int kept) {
        gf::core::ResultsSeries out;
        for (int k = 1; k <= kept; ++k) {
            gf::core::TimePoint t;
            t.time = 0.03 * k / kept;
            t.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
            t.grid->DeepCopy(mesh.points.front().grid);
            const vtkIdType n = t.grid->GetNumberOfPoints();
            const double u = std::sin(w * t.time), held = -w * w * u * mass - (10 - short_);
            for (const char *name : {"DISP", "FORC"}) {
                vtkNew<vtkDoubleArray> a;
                a->SetName(name);
                a->SetNumberOfComponents(3);
                a->SetNumberOfTuples(n);
                a->Fill(0);
                if (*name == 'D')
                    for (vtkIdType p = 0; p < n; ++p)
                        a->SetComponent(p, 1, u);
                else
                    for (vtkIdType p : root)
                        a->SetComponent(p, 1, held / double(root.size()));
                t.grid->GetPointData()->AddArray(a);
            }
            out.points.push_back(t);
        }
        QString note;
        const gf::core::TimeTable table = supportForces(setup, mesh, out, &note);
        CHECK(table.heads == QStringList({"time s", "force in Root N"}) && int(table.rows()) == kept);
        CHECK(std::abs(table.columns[1][0] - std::abs(-w * w * std::sin(w * 0.03 / kept) * mass - (10 - short_))) < 1e-6);
        return note;
    };
    CHECK(told(0, 60).isEmpty());
    CHECK(told(1.5, 60).startsWith("the 20 modes leave out 1.5 N of the 10 N that push the part, so the forces in what holds it may be off by as much while"));
    CHECK(told(1.5, 5).isEmpty());  // too few times to weigh
}

// The beam by hand, 200 x 10 x 16 mm: Euler-Bernoulli's clamped-free modes, each
// one mass on one spring, stepped through the pull on every bit of it in steps far
// finer than any swing.
constexpr double kLength = 200, kArea = 160, kInertia = 16 * 1000 / 12.0, kYoung = 210000, kDensity = 7.85e-9;
struct Moment {
    double tip = 0, root = 0;  // mm; MPa
    double held = 0;           // N at the root: the pull on all of it, less what speeds it up
};
std::vector<Moment> byHand(const gf::core::ShareOverTime &share, double pull, double damping, double until, double dt, double speed = 0)
{
    constexpr double beta[] = {1.8751040687, 4.6940911330, 7.8547574382, 10.99554073};
    std::vector<Moment> out(size_t(std::lround(until / dt)) + 1);
    for (int n = 0; n < 4; ++n) {
        const double b = beta[n], sigma = (std::cosh(b) + std::cos(b)) / (std::sinh(b) + std::sin(b));
        const double w = std::pow(b / kLength, 2) * std::sqrt(kYoung * kInertia / (kDensity * kArea));
        const double tip = n % 2 == 0 ? 2 : -2, bend = kYoung * 5 * 2 * std::pow(b / kLength, 2);  // the shape's mean square is 1
        double q = 0, v = speed * 2 * sigma / b;
        for (size_t k = 1; k < out.size(); ++k) {
            const double now = pull * gf::core::valueOverTime(share, double(k - 1) * dt, 1), a = now * 2 * sigma / b;
            v += dt * (a - 2 * damping * w * v - w * w * q);
            q += dt * v;
            out[k].tip += tip * q;
            out[k].root += bend * q;
            out[k].held += kDensity * kArea * kLength * ((n == 0 ? now : 0) - 2 * sigma / b * (a - 2 * damping * w * v - w * w * q));
        }
    }
    return out;
}

bool copyStudy(const QString &examples, const QString &to, const QJsonObject &study)
{
    QDir(to).removeRecursively();
    QDir().mkpath(to);
    QFile file(to + "/study.json");
    return QFile::copy(examples + "/shocked-beam/beam.step", to + "/beam.step") && file.open(QIODevice::WriteOnly)
           && file.write(QJsonDocument(study).toJson()) > 0;
}

gf::core::TimeTable solved(const QString &gfStudy, const QString &folder, QJsonObject *report)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(gfStudy, {"run", folder});
    CHECK(p.waitForFinished(500000));
    std::printf("%s\n", p.readAll().constData());
    CHECK(p.exitCode() == 0);
    const QString results = folder + "/steps/solve/runs/1/results/";
    QFile json(results + "results.json"), csv(results + "over-time.csv");
    CHECK(json.open(QIODevice::ReadOnly) && csv.open(QIODevice::ReadOnly));
    *report = QJsonDocument::fromJson(json.readAll()).object();
    QString error;
    return gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &error);
}

int solveBeam(const QString &gfStudy, const QString &examples, const QString &out)
{
    QJsonObject report;
    CHECK(copyStudy(examples, out + "/shock", example()));
    gf::core::TimeTable t = solved(gfStudy, out + "/shock", &report);
    CHECK(t.columns.size() == 4 && t.rows() == 75);
    if (t.columns.size() != 4 || t.rows() != 75)
        return 1;
    CHECK(std::abs(t.columns[0].back() - 0.03) < 1e-9 && report["notes"].toArray().size() == 1);
    std::printf("told: %s\n", qPrintable(report["notes"].toArray()[0].toString()));
    QString error;
    const gf::core::Setup s = beam({}, &error);
    constexpr double dt = 1e-6;
    const std::vector<Moment> hand = byHand(s.steps[0].loads[0].share, 147150, 0.02, 0.03, dt);
    double most = 0, worst = 0, off = 0, offStress = 0, held = 0, offHeld = 0;
    for (size_t k = 0; k < t.rows(); ++k) {
        const Moment &h = hand[size_t(std::lround(t.columns[0][k] / dt))];
        most = std::max(most, std::abs(h.tip));
        worst = std::max(worst, std::abs(h.root));
        off = std::max(off, std::abs(t.columns[1][k] - std::abs(h.tip)));
        offStress = std::max(offStress, std::abs(t.columns[2][k] - std::abs(h.root)));
        held = std::max(held, std::abs(h.held));
        offHeld = std::max(offHeld, std::abs(t.columns[3][k] - std::abs(h.held)));
        std::printf("the root holds %8.3f N, by hand %8.3f; ", t.columns[3][k], std::abs(h.held));
        std::printf("%8.4g s %10.5f mm, by hand %10.5f; %9.4f MPa, by hand %9.4f\n", t.columns[0][k], t.columns[1][k], std::abs(h.tip),
                    t.columns[2][k], std::abs(h.root));
    }
    const QJsonArray peaks = report["response"].toObject()["peaks"].toArray();
    std::printf("largest: %g mm, by hand %g, never further off than %g; %g MPa, by hand %g, never further off than %g\n",
                peaks[0]["most"].toDouble(), most, off, peaks[1]["most"].toDouble(), worst, offStress);
    CHECK(std::abs(peaks[0]["most"].toDouble() / most - 1) < 0.01 && off < 0.02 * most);
    CHECK(std::abs(peaks[1]["most"].toDouble() / worst - 1) < 0.05 && offStress < 0.08 * worst);
    std::printf("the root holds %g N at the most, by hand %g, never further off than %g\n", peaks[2]["most"].toDouble(), held, offHeld);
    CHECK(peaks[2]["quantity"] == "force in Root");
    // Short of it by what the 20 modes leave out, which is told: 1.6 N of the 36.9 N.
    CHECK(held - peaks[2]["most"].toDouble() > 1.4 && held - peaks[2]["most"].toDouble() < 1.8 && offHeld < 1.8);
    CHECK(report["notes"].toArray()[0].toString().startsWith("the 20 modes leave out 1.6 N of the 36.9 N that push the part"));

    // Dropped: all of it at 500 mm/s along y as its root is stopped, and shaken half as hard
    // as above beside it, so that the two meet on the same solids.
    {
        QJsonObject study = example(), setup = study["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
        step["moving"] = QJsonArray{QJsonObject{{"group", "Beam"}, {"velocity", QJsonObject{{"y", 500}}}}};
        QJsonObject half = step["loads"].toArray()[0].toObject();
        half["gravity"] = QJsonObject{{"y", 73575}};
        step["loads"] = QJsonArray{half};
        setup["steps"] = QJsonArray{step};
        study["setup"] = setup;
        CHECK(copyStudy(examples, out + "/dropped", study));
        QJsonObject said;
        const gf::core::TimeTable d = solved(gfStudy, out + "/dropped", &said);
        const std::vector<Moment> by = byHand(s.steps[0].loads[0].share, 73575, 0.02, 0.03, dt, 500);
        double top = 0, apart = 0, solvedTop = 0;
        for (size_t k = 0; k < d.rows(); ++k) {
            const double h = std::abs(by[size_t(std::lround(d.columns[0][k] / dt))].tip);
            top = std::max(top, h), solvedTop = std::max(solvedTop, d.columns[1][k]), apart = std::max(apart, std::abs(d.columns[1][k] - h));
        }
        std::printf("dropped at 500 mm/s and shaken: %g mm at the most, by hand %g, never further off than %g\n", solvedTop, top, apart);
        CHECK(d.rows() == 75 && top > 0.55 && std::abs(solvedTop / top - 1) < 0.015 && apart < 0.04 * top);
    }

    // Hung free and knocked at its end, 10 N in a tent of 1 ms: it flies off and turns, 1/m and
    // 3/m at the end, and swings, each free-free mode 2 there.
    {
        QJsonObject study = example(), setup = study["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
        setup.remove("supports");
        step["over time"] = QJsonObject{{"duration", 0.01}, {"time step", 5e-5}, {"keep every", 5e-4}};
        step["loads"] = QJsonArray{QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"y", 10}}},
                                               {"over time", QJsonArray{QJsonArray{0, 0}, QJsonArray{5e-4, 1}, QJsonArray{1e-3, 0}}}}};
        setup["steps"] = QJsonArray{step};
        study["setup"] = setup;
        CHECK(copyStudy(examples, out + "/free", study));
        QJsonObject said;
        const gf::core::TimeTable d = solved(gfStudy, out + "/free", &said);
        const double mass = 7.85e-9 * 160 * 200, fine = 1e-6;
        std::vector<std::array<double, 2>> parts{{1 + 3 / (1 + std::pow(10 / 200.0, 2)), 0}};
        for (double b : {4.7300407, 7.8532046, 10.9956078, 14.1371655})
            parts.push_back({4, std::pow(b / 200, 2) * std::sqrt(210000 * (16 * 1000 / 12.0) / (7.85e-9 * 160))});
        std::vector<double> q(parts.size(), 0), v(parts.size(), 0), end{0};
        for (int i = 0; i < 10000; ++i) {
            const double t = (i + 0.5) * fine, push = 10 * std::max(0.0, t < 5e-4 ? t / 5e-4 : 2 - t / 5e-4) / mass;
            double sum = 0;
            for (size_t k = 0; k < parts.size(); ++k) {
                v[k] += fine * (parts[k][0] * push - parts[k][1] * parts[k][1] * q[k] - 2 * 0.02 * parts[k][1] * v[k]);
                sum += q[k] += fine * v[k];
            }
            end.push_back(sum);
        }
        CHECK(d.rows() == 20);
        for (size_t k = 0; k < d.rows(); ++k) {
            const double by = end[size_t(std::lround(d.columns[0][k] / fine))];
            if (k == 1 || k == 9 || k == 19)
                std::printf("free, knocked: %g s %g mm, by hand %g\n", d.columns[0][k], d.columns[1][k], by);
            CHECK(std::abs(d.columns[1][k] / by - 1) < 0.01);
        }
    }

    // Two forces and two pressures on the same faces, each by its own table,
    // against the one that they add up to.
    const QJsonArray one = table({{0, 0}, {0.004, 1}, {0.01, 0}}), other = table({{0, 1}, {0.006, 0}});
    const QJsonArray both = table({{0, -0.4}, {0.004, 1 - 0.4 / 3}, {0.006, 2.0 / 3}, {0.01, 0}});
    auto press = [](double p, const QJsonArray &over) { return QJsonObject{{"group", "Tip"}, {"pressure", p}, {"over time", over}}; };
    const QJsonObject over{{"duration", 0.012}, {"time step", 0.0002}, {"keep every", 0.0004}};
    gf::core::TimeTable sums[2];
    for (int k = 0; k < 2; ++k) {
        const QJsonArray loads = k == 0 ? QJsonArray{push(10, one), push(-4, other), press(2, one), press(-0.8, other)}
                                        : QJsonArray{push(10, both), press(2, both)};
        QJsonObject study = changedStudy({{"over time", over}, {"loads", loads}});
        QJsonArray steps = study["steps"].toArray();
        QJsonObject mesh = steps[1].toObject();
        mesh["parameters"] = QJsonObject{{"maxSize", 10}, {"order", 2}};
        steps[1] = mesh;
        study["steps"] = steps;
        CHECK(copyStudy(examples, out + QString("/sum%1").arg(k), study));
        sums[k] = solved(gfStudy, out + QString("/sum%1").arg(k), &report);
    }
    CHECK(sums[0].rows() == 30 && sums[1].rows() == 30);
    double apart = 0, size = 0;
    for (size_t k = 0; k < std::min(sums[0].rows(), sums[1].rows()); ++k) {
        apart = std::max(apart, std::abs(sums[0].columns[1][k] - sums[1].columns[1][k]));
        size = std::max(size, sums[1].columns[1][k]);
    }
    std::printf("two loads that meet against their sum: %g mm apart at the most, of %g\n", apart, size);
    CHECK(size > 0.05 && apart < 1e-4 * size);
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && QString(argv[1]) == "--beam")
        return solveBeam(argv[2], argv[3], argv[4]);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
