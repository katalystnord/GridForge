// A part shaken over a range of frequencies (study spec 4.12): what the set-up
// takes and refuses, the deck's cards, what a cycle reaches from ccx's two halves
// of it, the natural frequencies in the .dat and the study's own edits. With
// "--beam GF_STUDY EXAMPLES OUT" examples/shaken-beam solved by the real ccx, held
// to beam theory: its modes summed, their shapes and stresses by hand.

#include "core/Mapped.h"
#include "calculix/DeckWriter.h"
#include "calculix/FrdToVtk.h"
#include "calculix/FrequencyResponse.h"
#include "core/MaterialChoice.h"
#include "core/LoadChoice.h"
#include "core/Setup.h"
#include "core/Stress.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"
#include "core/TimeTable.h"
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
#include <vtkIdList.h>
#include <vtkTetra.h>
#include <vtkCellData.h>
#include <vtkCallbackCommand.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkExecutive.h>
#include <vtkHDFReader.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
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
    QFile f(QString(GF_EXAMPLES) + "/shaken-beam/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    return QJsonDocument::fromJson(f.readAll()).object();
}

// The example's set-up with its step changed.
gf::core::Setup beam(const QJsonObject &changed, QString *error)
{
    QJsonObject setup = example()["setup"].toObject();
    QJsonObject step = setup["steps"].toArray()[0].toObject();
    for (const QString &key : changed.keys())
        changed[key].isNull() ? step.remove(key) : void(step[key] = changed[key]);
    setup["steps"] = QJsonArray{step};
    return gf::core::readSetup(setup, error);
}

CASE(a_range_a_damping_and_loads_that_come_and_go_are_read)
{
    QString error;
    gf::core::Setup s = beam({}, &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].response);
    if (s.steps.empty() || !s.steps[0].response)
        return;
    CHECK(s.steps[0].response->from == 20 && s.steps[0].response->to == 1500 && s.steps[0].response->damping == 0.02);
    CHECK(s.steps[0].response->points == 10 && s.steps[0].modes == 20);
    s = beam({{"points", 30}, {"modes", 6}}, &error);
    CHECK(error.isEmpty() && s.steps[0].response->points == 30 && s.steps[0].modes == 6);
    // Its mass counts.
    CHECK(gf::core::neededValues(s).contains("Density"));

    auto refused = [&](const QJsonObject &changed) {
        QString why;
        beam(changed, &why);
        return why;
    };
    CHECK(refused({{"damping", QJsonValue()}}).contains("steps[0].damping: a share of critical damping above 0 and below 1"));
    CHECK(refused({{"damping", 0}}).contains("without end"));
    CHECK(refused({{"damping", 2}}).contains("2; it is a share of critical damping, below 1 (2 % is 0.02)"));
    CHECK(refused({{"from", 0}}).contains("steps[0].from: not a frequency above 0"));
    CHECK(refused({{"to", 20}}).contains("steps[0].to: 20 Hz is not above the 20 Hz it starts from"));
    CHECK(refused({{"points", 2}}).contains("3 to 1000"));
    CHECK(refused({{"increments", QJsonObject{{"initial", 0.1}}}}).contains("has none"));
    CHECK(refused({{"replace", true}}).contains("has none"));
    CHECK(refused({{"over time", QJsonObject{{"duration", 1}}}}).contains("over time"));
    CHECK(refused({{"loads", QJsonArray{QJsonObject{{"group", "Tip"}, {"displacement", QJsonObject{{"y", 1}}}}}}})
              .contains("steps[0].loads[0]: a frequency response takes a force, a moment, a pressure, an unbalance or gravity"));
    CHECK(refused({{"kind", "static"}, {"to", QJsonValue()}, {"damping", QJsonValue()}})
              .contains("steps[0].from: only a frequency or a frequency response step has it"));
    // A load behind the others.
    const auto lagging = [](const QJsonValue &by) {
        return QJsonArray{QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"y", 10}}}, {"lags by", by}}};
    };
    CHECK(beam({{"loads", lagging(90)}}, &error).steps[0].loads[0].lag == 90 && error.isEmpty());
    CHECK(refused({{"loads", lagging("90")}}).contains("steps[0].loads[0].lags by: a number of degrees"));
    CHECK(refused({{"kind", "static"}, {"from", QJsonValue()}, {"to", QJsonValue()}, {"damping", QJsonValue()}, {"loads", lagging(90)}})
              .contains("steps[0].loads[0].lags by: a static step's load has none"));
    // A load by a table of the frequency.
    const auto pushed = [](const QJsonArray &rows, const char *kind = "force") {
        return QJsonObject{{"loads", QJsonArray{QJsonObject{{"group", "Tip"}, {kind, QJsonObject{{"y", 10}}}, {"over frequency", rows}}}}};
    };
    const auto row = [](double hz, double share) { return QJsonValue(QJsonArray{hz, share}); };
    s = beam(pushed({row(600, 1), row(1000, 0.5)}), &error);
    CHECK(error.isEmpty() && s.steps[0].loads[0].share.points == (std::vector<std::array<double, 2>>{{600, 1}, {1000, 0.5}}));
    CHECK(refused(pushed({row(600, 1), row(600, 0.5)})).contains("steps[0].loads[0].over frequency: pairs of a frequency in Hz, each above the one before"));
    CHECK(refused(pushed({row(0, 1), row(600, 0.5)})).contains("pairs of a frequency in Hz"));
    CHECK(refused(pushed({row(600, 1)})).contains("two or more pairs of a frequency"));
    CHECK(refused(pushed({row(20, 0), row(600, 0)})).contains("0 at every frequency"));
    CHECK(refused(pushed({row(20, 1), row(600, 0)}, "unbalance")).contains("grows with the square of the speed by itself"));
    // Single modes with a damping of their own.
    s = beam({{"damping by mode", QJsonArray{QJsonArray{3, 0.1}, QJsonArray{1, 0.01}}}}, &error);
    CHECK(error.isEmpty() && s.steps[0].dampingByMode == (std::map<int, double>{{1, 0.01}, {3, 0.1}}));
    const auto own = [](const QJsonArray &rows) { return QJsonObject{{"damping by mode", rows}}; };
    CHECK(refused(own({QJsonValue(QJsonArray{21, 0.1})})).contains("steps[0].damping by mode: mode 21, and the step is made of 20"));
    CHECK(refused(own({QJsonValue(QJsonArray{3, 0})})).contains("mode 3: a share of critical damping, above 0 and below 1"));
    CHECK(refused(own({QJsonArray{3, 0.1}, QJsonArray{3, 0.2}})).contains("mode 3 is there twice"));
    CHECK(refused(own({3})).contains("rows of a mode, counted from 1, and its damping"));
    // Damped by the mass and the stiffness.
    const auto law = [](const QJsonObject &by) { return QJsonObject{{"damping", by}}; };
    s = beam(law({{"mass", 20}, {"stiffness", 1e-5}}), &error);
    CHECK(error.isEmpty() && s.steps[0].dampingLaw && s.steps[0].dampingLaw->mass == 20 && s.steps[0].dampingLaw->stiffness == 1e-5);
    CHECK(refused(law({})).contains("steps[0].damping: by the mass, 1/s, and the stiffness, s, neither below 0 nor both 0"));
    CHECK(refused(law({{"mass", -1}, {"stiffness", 1e-5}})).contains("neither below 0"));
    CHECK(refused(law({{"alpha", 1}})).contains("steps[0].damping.alpha: not one of mass (1/s), stiffness (s)"));
    CHECK(refused({{"damping", QJsonObject{{"mass", 20}}}, {"damping by mode", QJsonArray{QJsonValue(QJsonArray{3, 0.1})}}})
              .contains("steps[0].damping by mode: the step is damped by its mass and stiffness"));
    // An unbalance: about an axis, on faces, in this step alone.
    const auto off = [](const char *group, const QJsonObject &by) { return QJsonArray{QJsonObject{{"group", group}, {"unbalance", by}}}; };
    s = beam({{"loads", off("Tip", {{"x", 5}})}}, &error);
    CHECK(error.isEmpty() && s.steps[0].loads[0].kind == gf::core::Load::Kind::Unbalance && s.steps[0].loads[0].vector.x == 5.0);
    CHECK(refused({{"loads", off("Tip", {{"x", 0}})}}).contains("steps[0].loads[0].unbalance: 0: nothing is off the axis"));
    CHECK(refused({{"loads", off("Beam", {{"x", 5}})}}).contains("an unbalance pulls at faces; group \"Beam\" has none"));
    CHECK(refused({{"kind", "static"}, {"from", QJsonValue()}, {"to", QJsonValue()}, {"damping", QJsonValue()}, {"loads", off("Tip", {{"x", 5}})}})
              .contains("steps[0].loads[0]: an unbalance is a frequency response's"));
    // Alone in its set-up, before or after.
    QJsonObject setup = example()["setup"].toObject();
    const QJsonValue shaken = setup["steps"].toArray()[0];
    const QJsonObject still{{"name", "Still"}, {"kind", "static"}};
    for (const QJsonArray &steps : {QJsonArray{still, shaken}, QJsonArray{shaken, still}}) {
        setup["steps"] = steps;
        gf::core::readSetup(setup, &error);
        CHECK(error.contains(steps[0] == shaken ? "steps[1]: a frequency response step is the last step"
                                                : "steps[1]: a frequency response step after others is about the part as their loads leave it"));
    }
}

CASE(the_deck_finds_the_modes_and_then_sums_them)
{
    QString error;
    gf::core::Setup s = beam({}, &error);
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/shaken-beam/beam.step", gf::mesh::Recipe{8, 2}, &error);
    gf::mesh::addGroupSets(mesh, s, &error);
    CHECK(error.isEmpty());
    QString deck = analysisInp(s, mesh, "mesh.inp", &error);
    CHECK(error.isEmpty());
    // What holds the part is in the modes, never in what follows: there a
    // *BOUNDARY would shake it.
    const QString modes = "*STEP\n*FREQUENCY, STORAGE=YES\n20\n", sum = "*STEP\n*STEADY STATE DYNAMICS\n20, 1500, 10, 3.\n*MODAL DAMPING\n1, 20, 0.02\n*CLOAD\n";
    CHECK(deck.contains(modes + "*END STEP\n") && deck.contains(sum));
    CHECK(deck.endsWith("*NODE FILE\nU, RF\n*EL FILE\nS\n*END STEP\n"));
    s.steps[0].supports = s.supports;
    s.supports.clear();
    deck = analysisInp(s, mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains(modes + "*BOUNDARY\nRoot, 1, 3, 0\n*END STEP\n") && deck.count("*BOUNDARY") == 1);

    // Loads out of step: 60 degrees behind is half of it now and, a quarter of a
    // cycle on, less 0.866 of it; one that lags by nothing is on no second card.
    const auto sizeOf = [](const QString &text, const char *card) {
        double sum = 0;
        const qsizetype at = text.indexOf(card);
        if (at < 0)
            return 0.0;
        for (const QString &line : text.mid(at).split('\n').mid(1)) {
            if (line.startsWith('*'))
                break;
            sum += line.section(", ", 2, 2).toDouble();
        }
        return sum;
    };
    gf::core::Setup t = beam({}, &error);
    CHECK(!analysisInp(t, mesh, "mesh.inp", &error).contains("LOAD CASE"));
    t.steps[0].loads[0].lag = 60;
    gf::core::Load shaken;
    shaken.kind = gf::core::Load::Kind::Gravity;
    shaken.vector.y = 9810;
    t.steps[0].loads.push_back(shaken);
    deck = analysisInp(t, mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("** step Shaken: the force on Tip lags by 60 degrees\n") && deck.contains("come and go each by its own lag"));
    CHECK(std::abs(sizeOf(deck, "*CLOAD\n") - 5) < 1e-9 && std::abs(sizeOf(deck, "*CLOAD, LOAD CASE=2\n") + 10 * std::sqrt(0.75)) < 1e-9);
    CHECK(deck.contains("*DLOAD\nEALL, GRAV, 9810, 0, 1, 0\n") && !deck.contains("*DLOAD, LOAD CASE=2"));
    t.steps[0].loads[1].lag = 90;  // all of it a quarter of a cycle on
    deck = analysisInp(t, mesh, "mesh.inp", &error);
    CHECK(deck.contains("*DLOAD, LOAD CASE=2\nEALL, GRAV, 9810, 0, -1, 0\n") && !deck.contains("*DLOAD\n"));

    deck = analysisInp(beam({{"damping by mode", QJsonArray{QJsonValue(QJsonArray{3, 0.1})}}}, &error), mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("*MODAL DAMPING\n1, 20, 0.02\n3, 3, 0.1\n*CLOAD"));
    // By the mass and the stiffness: ccx takes them third and fourth (modaldampings.f).
    deck = analysisInp(beam({{"damping", QJsonObject{{"mass", 20}, {"stiffness", 1e-5}}}}, &error), mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("*MODAL DAMPING, RAYLEIGH\n1, 20, 20, 1e-05\n*CLOAD") && deck.contains("Hz; damping by the mass and the stiffness\n")
          && !deck.contains("*MODAL DAMPING\n"));
    // 5 g mm about x: 5 along y now, and along z a quarter of a cycle behind, each
    // times 1e-6 of the square of the speed. The other way about, z comes first.
    const auto along = [](const QString &text, const char *card, int axis) {
        double sum = 0;
        for (const QString &line : text.mid(text.indexOf(card)).split('\n').mid(1)) {
            if (line.startsWith('*'))
                break;
            sum += line.section(", ", 1, 1).toInt() == axis ? line.section(", ", 2, 2).toDouble() : 0;
        }
        return sum;
    };
    for (double way : {1.0, -1.0}) {
        gf::core::Setup u = beam({}, &error);
        gf::core::Load &l = u.steps[0].loads[0];
        l.kind = gf::core::Load::Kind::Unbalance;
        l.vector = {};
        l.vector.x = 5 * way;
        deck = analysisInp(u, mesh, "mesh.inp", &error);
        const char *now = "*CLOAD, AMPLITUDE=UNBALANCE\n", *later = "*CLOAD, LOAD CASE=2, AMPLITUDE=UNBALANCE\n";
        CHECK(error.isEmpty() && deck.contains(now) && deck.contains(later) && !deck.contains("*CLOAD\n"));
        CHECK(std::abs(along(deck, now, 2) - 5) < 1e-9 && along(deck, now, 3) == 0);
        CHECK(along(deck, later, 2) == 0 && std::abs(along(deck, later, 3) + 5 * way) < 1e-9);
        const QStringList rows = deck.mid(deck.indexOf("*AMPLITUDE, NAME=UNBALANCE\n")).split('\n').mid(1);
        double before = 0;
        int count = 0;
        for (; !rows[count].startsWith('*'); ++count) {
            const double hz = rows[count].section(", ", 0, 0).toDouble(), n = rows[count].section(", ", 1, 1).toDouble();
            CHECK(std::abs(n / (1e-6 * std::pow(2 * std::numbers::pi * hz, 2)) - 1) < 1e-9 && (count == 0 ? hz == 20 : hz < before * 1.0101));
            before = hz;
        }
        CHECK(count > 400 && before == 1500);
        // Its own lag: a half cycle behind starts at the other side.
        l.lag = 180;
        CHECK(std::abs(along(analysisInp(u, mesh, "mesh.inp", &error), now, 2) + 5) < 1e-9);
    }

    // By a table of the frequency: the size on the load, the shares in the table. Where
    // it meets one without, their sum, held beyond the table's ends.
    const QJsonArray falls{QJsonValue(QJsonArray{600, 1}), QJsonValue(QJsonArray{1000, 0.5})};
    const QJsonObject changing{{"group", "Tip"}, {"force", QJsonObject{{"y", 10}}}, {"over frequency", falls}}, same{{"group", "Tip"}, {"force", QJsonObject{{"y", 5}}}};
    deck = analysisInp(beam({{"loads", QJsonArray{QJsonValue(changing)}}}, &error), mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("*AMPLITUDE, NAME=L1\n600, 1\n1000, 0.5\n*") && std::abs(along(deck, "*CLOAD, AMPLITUDE=L1\n", 2) - 10) < 1e-9);
    CHECK(deck.indexOf("*AMPLITUDE") < deck.indexOf("*STEP"));
    deck = analysisInp(beam({{"loads", QJsonArray{changing, same}}}, &error), mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("*AMPLITUDE, NAME=SUM1\n600, 1.5\n1000, 1\n*") && std::abs(along(deck, "*CLOAD, AMPLITUDE=SUM1\n", 2) - 10) < 1e-9);
    // Two tables, the one ending where the other goes on.
    QJsonObject earlier = same;
    earlier["over frequency"] = QJsonArray{QJsonValue(QJsonArray{100, 0}), QJsonValue(QJsonArray{800, 2})};
    deck = analysisInp(beam({{"loads", QJsonArray{changing, earlier}}}, &error), mesh, "mesh.inp", &error);
    CHECK(deck.contains("*AMPLITUDE, NAME=SUM1\n100, 1\n600, " + QString::number(1 + 5.0 / 7, 'g', 10).left(6)) && deck.contains("\n800, 1.75\n1000, 1.5\n"));

    // Beside a force on the same faces, which ccx stops at ("different amplitudes in one
    // step"): one load where they meet, by the table of their sum; across it, its own.
    gf::core::Setup met = beam({}, &error);
    gf::core::Load off = met.steps[0].loads[0];
    off.kind = gf::core::Load::Kind::Unbalance;
    off.vector = {};
    off.vector.x = 5;
    met.steps[0].loads.push_back(off);
    deck = analysisInp(met, mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.count("NAME=SUM") == 1 && !deck.contains("*CLOAD\n") && !deck.contains("*CLOAD, AMPLITUDE=UNBALANCE\n"));
    CHECK(std::abs(along(deck, "*CLOAD, AMPLITUDE=SUM1\n", 2) - 10) < 1e-9);
    CHECK(std::abs(along(deck, "*CLOAD, LOAD CASE=2, AMPLITUDE=UNBALANCE\n", 3) + 5) < 1e-9);
    const QString first = deck.mid(deck.indexOf("*AMPLITUDE, NAME=SUM1\n")).section('\n', 1, 1);
    CHECK(first.startsWith("20, ") && std::abs(first.section(", ", 1, 1).toDouble() - (1 + 0.5e-6 * std::pow(2 * std::numbers::pi * 20, 2))) < 1e-9);

    auto refused = [&](auto change) {
        gf::core::Setup t = beam({}, &error);
        change(t);
        CHECK(analysisInp(t, mesh, "mesh.inp", &error).isEmpty());
        return error;
    };
    CHECK(refused([](gf::core::Setup &t) { t.materials[0].values.erase("Density"); })
          == "step Shaken: a frequency response needs the mass, but material Steel has no Density");
    CHECK(refused([](gf::core::Setup &t) { t.steps[0].loads.clear(); })
          == "step Shaken: a frequency response needs a load, the one that shakes the part");
    // Held nowhere it swings free, but stands on nothing, and under nothing.
    CHECK(refused([](gf::core::Setup &t) {
              t.supports.clear();
              t.steps[0].loads[0].kind = gf::core::Load::Kind::Gravity;
          }).startsWith("step Shaken: nothing holds the part, so it stands on nothing that could shake it"));
    CHECK(refused([](gf::core::Setup &t) { t.supports.clear(), t.steps[0].dampingLaw = gf::core::DampingLaw{50, 1e-6}; })
              .contains("damping by its mass would hold back its movement as a whole"));
    {
        gf::core::Setup t = beam({}, &error);
        t.supports.clear();
        const QString free = analysisInp(t, mesh, "mesh.inp", &error);
        CHECK(error.isEmpty() && free.contains("** step Shaken: nothing holds the part") && !free.contains("*BOUNDARY"));
    }
    CHECK(refused([](gf::core::Setup &t) { t.supports[0].fixed = false, t.supports[0].displacement.y = 0.5; })
              .startsWith("step Shaken: Root is moved by 0.5; a frequency response takes supports that hold still"));
    CHECK(refused([](gf::core::Setup &t) { t.steps[0].output << "strain"; })
          == "step Shaken: output \"strain\"; a frequency response gives displacement, reaction and stress");
    CHECK(refused([](gf::core::Setup &t) { t.contacts.push_back({"Root", "Tip", 1e6}); }).contains("of parts in contact needs a static step before it"));
}

CASE(what_a_cycle_reaches_is_worked_out_from_its_two_halves)
{
    // Against the cycle gone round in small steps.
    const double a[6] = {30, -10, 5, 12, -7, 3}, b[6] = {-4, 25, 9, -20, 6, 14};
    vtkSmartPointer<vtkUnstructuredGrid> g = vtkSmartPointer<vtkUnstructuredGrid>::New();
    vtkNew<vtkPoints> points;
    points->InsertNextPoint(0, 0, 0);
    points->InsertNextPoint(1, 0, 0);
    g->SetPoints(points);
    auto give = [&](const char *name, const std::vector<std::vector<double>> &rows) {
        vtkNew<vtkDoubleArray> d;
        d->SetName(name);
        d->SetNumberOfComponents(int(rows[0].size()));
        for (const auto &row : rows)
            d->InsertNextTuple(row.data());
        g->GetPointData()->AddArray(d);
    };
    CHECK(!addCycle(g));
    give("DISP", {{3, 1, -2}, {0, 0.5, 0}});
    give("DISPI", {{-1, 4, 2}, {0, 0, 1}});
    give("STRESS", {std::vector<double>(a, a + 6), std::vector<double>(6, 0)});
    give("STRESSI", {std::vector<double>(b, b + 6), std::vector<double>(6, 0)});
    CHECK(addCycle(g));
    double furthest = 0, worst = 0;
    std::array<double, 3> other{};
    for (int k = 0; k < 200000; ++k) {
        const double t = 2 * std::numbers::pi * k / 200000, c = std::cos(t), s = std::sin(t);
        const double u = std::hypot(3 * c + s, c - 4 * s, -2 * c - 2 * s);
        if (u > furthest)
            furthest = u, other = {0, 0.5 * c, -s};
        worst = std::max(worst, gf::core::vonMises({a[0] * c - b[0] * s, a[1] * c - b[1] * s, a[2] * c - b[2] * s, a[3] * c - b[3] * s,
                                                    a[4] * c - b[4] * s, a[5] * c - b[5] * s}));
    }
    vtkPointData *pd = g->GetPointData();
    vtkDataArray *most = pd->GetArray(gf::core::kCycleDisplacementName), *mises = pd->GetArray(gf::core::kCycleVonMisesName),
                 *shape = pd->GetArray(gf::core::kCycleShapeName);
    CHECK(most && mises && shape);
    if (!most || !mises || !shape)
        return;
    CHECK(std::abs(most->GetComponent(0, 0) / furthest - 1) < 1e-8 && std::abs(most->GetComponent(1, 0) - 1) < 1e-12);
    CHECK(std::abs(mises->GetComponent(0, 0) / worst - 1) < 1e-8 && mises->GetComponent(1, 0) == 0);
    // Drawn at the moment the point that moves most is furthest out; the
    // others where they then are, not where they are furthest themselves.
    CHECK(std::abs(std::hypot(shape->GetComponent(0, 0), shape->GetComponent(0, 1), shape->GetComponent(0, 2)) / furthest - 1) < 1e-8);
    const double way = shape->GetComponent(1, 1) * other[1] < 0 ? -1 : 1;  // half a cycle apart is as good
    CHECK(std::abs(shape->GetComponent(1, 1) - way * other[1]) < 1e-4 && std::abs(shape->GetComponent(1, 2) - way * other[2]) < 1e-4);
}

CASE(the_modes_in_a_range_are_kept)
{
    const std::vector<double> found{209, 210, 1297, 3568};
    gf::core::AnalysisStep step;
    QString note;
    auto kept = [&](std::optional<double> from, std::optional<double> to) {
        step.lowestFrequency = from;
        step.highestFrequency = to;
        return modesInRange(found, step, &note);
    };
    using Modes = std::vector<size_t>;
    CHECK(kept({}, {}) == Modes({0, 1, 2, 3}) && note.isEmpty());
    CHECK(kept(210, 1300) == Modes({1, 2}) && note.isEmpty());  // its ends are in it
    CHECK(kept(1000, {}) == Modes({2, 3}) && note.isEmpty());
    CHECK(kept({}, 300) == Modes({0, 1}) && note.isEmpty());
    // The modes asked for run out before the range does.
    CHECK(kept(1000, 4000) == Modes({2, 3})
          && note == "the 4 lowest modes looked through end at 3568 Hz: there may be more from 1000 Hz up to 4000 Hz; ask for more modes");
    // None: all of them kept, and why said.
    CHECK(kept(300, 1000) == Modes({0, 1, 2, 3}) && note == "no natural frequency from 300 Hz up to 1000 Hz, so all those found are kept");
    CHECK(kept(5000, {}) == Modes({0, 1, 2, 3})
          && note == "the 4 lowest modes looked through end at 3568 Hz: there may be more from 5000 Hz; ask for more modes; none so far, so all those found are kept");
    CHECK(modesInRange({}, step, &note).empty() && note.isEmpty());
}

CASE(each_modes_share_of_the_mass_is_read_and_told)
{
    // ccx 2.23's own .dat of a steel column fixed at its foot, bending both ways in
    // turn: beam theory gives a cantilever's modes 61.3, 18.8 and 6.5 % of its mass.
    QFile file(QString(GF_FIXTURES) + "/calculix/column-frequency/ring.dat");
    CHECK(file.open(QIODevice::ReadOnly));
    const QString dat = QString::fromLatin1(file.readAll());
    const auto modes = modeMasses(dat);
    CHECK(modes.size() == 6);
    if (modes.size() != 6)
        return;
    const double hand[3] = {0.613, 0.188, 0.065};
    for (size_t k = 0; k < 6; ++k)
        CHECK(std::abs(modes[k][k % 2] - hand[k / 2]) < 0.004 && modes[k][1 - k % 2] < 1e-3 && modes[k][2] < 1e-6);
    CHECK(modeWords(modes[0]) == "moves 62 % of the mass along x");
    CHECK(modeWords({0.2, 0.004, 0.31}) == "moves 20 % of the mass along x, 31 % along z");
    CHECK(modeWords({0, 0.004, 0}) == "hardly moves the mass along x, y or z");
    CHECK(modesTogether(modes) == "the 6 modes together move 87 % of the mass along x, 87 % along y, 0 % along z");
    CHECK(modeMasses(dat.left(dat.indexOf("T O T A L"))).empty() && modeMasses("nothing").empty());
}

CASE(the_natural_frequencies_are_read_from_the_dat)
{
    // As ccx 2.23 writes them.
    const QString dat = "\n                        S T E P       1\n\n\n     E I G E N V A L U E   O U T P U T\n\n"
                        " MODE NO    EIGENVALUE                       FREQUENCY   \n"
                        "                                     REAL PART            IMAGINARY PART\n"
                        "                           (RAD/TIME)      (CYCLES/TIME     (RAD/TIME)\n\n"
                        "      1   0.1717364E+07   0.1310482E+04   0.2085698E+03   0.0000000E+00\n"
                        "      2   0.4372930E+07   0.2091155E+04   0.3328177E+03   0.0000000E+00\n\n"
                        "     P A R T I C I P A T I O N   F A C T O R S\n\n"
                        "      3   0.4372930E+07   0.2091155E+04   0.9999999E+03   0.0000000E+00\n";
    QString error;
    const std::vector<double> f = naturalFrequencies(dat, &error);
    CHECK(error.isEmpty() && f == std::vector<double>({208.5698, 332.8177}));
    CHECK(naturalFrequencies("nothing", &error).empty() && error == "no eigenvalue output in it");
    CHECK(naturalFrequencies(dat.left(dat.indexOf("      1 ")), &error).empty() && error == "no mode in its eigenvalue output");

    gf::core::AnalysisStep step;
    step.response = gf::core::ResponseRange{10, 200, 0.02};
    CHECK(responseNotes({50, 300}, step).isEmpty());
    step.response->to = 201;
    CHECK(responseNotes({50, 300}, step).size() == 1
          && responseNotes({50, 300}, step)[0].contains("the 2 modes found reach 300 Hz, less than one and a half times the 201 Hz"));
}

CASE(ccxs_two_halves_become_one_result_at_each_frequency)
{
    FrdFile frd;
    frd.nodes = {{1, 0, 0, 0}, {2, 1, 0, 0}};
    for (double hz : {20.0, 209.31876})
        for (int half = 0; half < 2; ++half) {
            FrdDataset d;
            d.name = half ? "DISPI" : "DISP";
            d.value = hz;
            d.analysisType = 1;
            d.step = hz == 20 ? 1 : 2;
            d.components = {{"D1", 2, 1, 0, true}, {"D2", 2, 2, 0, true}, {"D3", 2, 3, 0, true}};
            d.nodeIds = {1, 2};
            d.values = half ? std::vector<double>{0, 0, 0, 0, 4 * hz, 0} : std::vector<double>{0, 0, 0, 0, 0, 3 * hz};
            frd.datasets.push_back(d);
        }
    QString error;
    const gf::core::ResultsSeries series = toSeries(frd, "job.frd", &error);
    CHECK(error.isEmpty() && series.points.size() == 2);
    if (series.points.size() != 2)
        return;
    CHECK(series.points[0].name == "20 Hz" && series.points[1].name == "209.319 Hz");
    gf::core::Setup s = beam({}, &error);
    const gf::core::TimeTable table = responseTable(series, s);
    CHECK(table.heads == QStringList({"frequency Hz", "largest displacement mm"}) && table.rows() == 2);
    CHECK(gf::core::byFrequency(table) && gf::core::largestRow(table, 1) == 1 && gf::core::largestRow(table, 2) == -1);
    CHECK(table.rows() == 2 && std::abs(table.columns[1][0] - 80) < 1e-9);
    CHECK(series.provenance.join('\n').contains("from DISP and DISPI"));
    s.steps[0].response.reset();
    CHECK(responseTable(series, s).rows() == 0);
}

CASE(what_holds_a_shaken_part_is_told_with_what_the_modes_leave_out)
{
    // Moved whole by 0.001 mm, a quarter of a cycle behind by 0.002: its mass, 32000 mm3 of
    // steel, pulls at what holds it by hand, and so does the push of 10 N along y.
    QString error;
    gf::core::Setup setup = beam({{"output", QJsonArray{"displacement", "reaction"}}}, &error);
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/shaken-beam/beam.step", gf::mesh::Recipe{8, 2}, &error);
    gf::mesh::addGroupSets(mesh, setup, &error);
    const double hz = 100, w = 2 * std::numbers::pi * hz, thrown = 7.85e-9 * 32000 * w * w;
    std::vector<vtkIdType> root;
    for (const gf::core::NamedSet &s : mesh.sets)
        if (s.nodes && s.name == "Root")
            root = s.members;
    CHECK(!root.empty());
    auto shaken = [&](double short_) {
        gf::core::ResultsSeries out;
        gf::core::TimePoint t;
        t.time = hz;
        t.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
        t.grid->DeepCopy(mesh.points.front().grid);
        const vtkIdType n = t.grid->GetNumberOfPoints();
        for (const auto &[name, move, held] : {std::tuple{"DISP", 0.001, 0.0}, std::tuple{"DISPI", 0.002, 0.0}, std::tuple{"FORC", 0.0, -(10 - short_ + thrown * 0.001)},
                                               std::tuple{"FORCI", 0.0, -thrown * 0.002}}) {
            vtkNew<vtkDoubleArray> a;
            a->SetName(name);
            a->SetNumberOfComponents(3);
            a->SetNumberOfTuples(n);
            a->Fill(0);
            for (vtkIdType p = 0; p < n; ++p)
                a->SetComponent(p, 1, move);
            for (vtkIdType p : root)
                a->SetComponent(p, 1, move + held / double(root.size()));
            t.grid->GetPointData()->AddArray(a);
        }
        out.points.push_back(t);
        return out;
    };
    QString note;
    gf::core::TimeTable table = supportForces(setup, mesh, shaken(0), &note);
    CHECK(table.heads == QStringList({"frequency Hz", "force in Root N"}) && table.rows() == 1);
    CHECK(table.rows() == 1 && std::abs(table.columns[1][0] / std::hypot(10 + thrown * 0.001, thrown * 0.002) - 1) < 1e-4);
    CHECK(note.isEmpty());
    supportForces(setup, mesh, shaken(1.5), &note);
    CHECK(note.startsWith("the 20 modes leave out 1.5 N of the 10 N that push the part"));
    // With a load whose push is not summed here, nothing is said of the balance.
    setup.steps[0].loads.push_back(setup.steps[0].loads[0]);
    setup.steps[0].loads.back().kind = gf::core::Load::Kind::Pressure;
    CHECK(supportForces(setup, mesh, shaken(1.5), &note).rows() == 1 && note.isEmpty());
    // No reactions asked for: none told.
    gf::core::ResultsSeries without = shaken(0);
    without.points[0].grid->GetPointData()->RemoveArray("FORC");
    CHECK(supportForces(setup, mesh, without, &note).rows() == 0);
}

CASE(what_goes_through_springs_is_told_with_the_dampings_share)
{
    // The beam's root on springs of 0.1 MPa/mm across it and 0.05 along, and the beam moved whole.
    QString error;
    gf::core::Setup setup = beam({{"output", QJsonArray{"displacement", "reaction"}}}, &error);
    setup.supports[0].fixed = false;
    setup.supports[0].elastic = 0.1, setup.supports[0].elasticAlong = 0.05;
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/shaken-beam/beam.step", gf::mesh::Recipe{8, 2}, &error);
    gf::mesh::addGroupSets(mesh, setup, &error);
    gf::core::TimePoint t;
    t.time = 100;
    t.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    t.grid->DeepCopy(mesh.points.front().grid);
    for (const auto &[name, x, y] : {std::tuple{"DISP", 0.003, 0.001}, std::tuple{"DISPI", 0.0, 0.002}, std::tuple{"FORC", 0.0, 0.0}, std::tuple{"FORCI", 0.0, 0.0}}) {
        vtkNew<vtkDoubleArray> a;
        a->SetName(name);
        a->SetNumberOfComponents(3);
        a->SetNumberOfTuples(t.grid->GetNumberOfPoints());
        for (vtkIdType p = 0; p < a->GetNumberOfTuples(); ++p)
            a->SetTuple3(p, x, y, 0);
        t.grid->GetPointData()->AddArray(a);
    }
    gf::core::ResultsSeries out;
    out.points.push_back(t);
    QString note;
    const gf::core::TimeTable table = supportForces(setup, mesh, out, &note);
    CHECK(table.heads == QStringList({"frequency Hz", "force in Root N", "force passed on with damping N"}) && table.rows() == 1 && note.isEmpty());
    if (table.columns.size() != 3 || table.rows() != 1)
        return;
    // The root's 160 mm2 lie across x. Of (a, b cos - c sin) the most is worked out by the squares.
    auto most = [](double x, double y, double yi) {
        const double rr = x * x + y * y, ii = yi * yi, ri = y * yi;
        return std::sqrt((rr + ii) / 2 + std::hypot((rr - ii) / 2, ri));
    };
    const double thrown = 7.85e-9 * 32000 * std::pow(2 * std::numbers::pi * 100, 2);
    CHECK(std::abs(table.columns[1][0] / most(160 * 0.1 * 0.003, 160 * 0.05 * 0.001, 160 * 0.05 * 0.002) - 1) < 1e-6);
    CHECK(std::abs(table.columns[2][0] / most(thrown * 0.003, 10 + thrown * 0.001, thrown * 0.002) - 1) < 1e-4);

    // Its density by a file, three times the material's but for the half of the beam that has none there.
    const QString part = setup.assign.begin()->first;
    setup.mapped[part].density = "rho";
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    vtkNew<vtkDoubleArray> rho;
    rho->SetName(gf::core::kMappedDensity);
    double volumes[2] = {0, 0};
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        rho->InsertNextValue(c % 2 ? 3 * 7.85e-9 : NAN);
        double x[4][3];
        vtkNew<vtkIdList> ids;
        grid->GetCellPoints(c, ids);
        for (int k = 0; k < 4; ++k)
            grid->GetPoint(ids->GetId(k), x[k]);
        volumes[c % 2] += std::abs(vtkTetra::ComputeVolume(x[0], x[1], x[2], x[3]));
    }
    CHECK(std::abs(volumes[0] + volumes[1] - 32000) < 1);
    grid->GetCellData()->AddArray(rho);
    const gf::core::TimeTable heavier = supportForces(setup, mesh, out, &note);
    const double more = thrown * (volumes[0] + 3 * volumes[1]) / 32000;
    CHECK(heavier.rows() == 1 && std::abs(heavier.columns[2][0] / most(more * 0.003, 10 + more * 0.001, more * 0.002) - 1) < 1e-4);
}

CASE(what_a_shaken_part_feels_counts_its_floors_own_acceleration)
{
    // 100 Hz; two points, one still, one moved by 0.01 mm and a quarter of a cycle later 0.02.
    QString error;
    gf::core::Setup setup = beam({}, &error);
    gf::core::TimePoint t;
    t.time = 100;
    t.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    for (const auto &[name, y] : {std::pair{"DISP", 0.01}, std::pair{"DISPI", 0.02}}) {
        vtkNew<vtkDoubleArray> a;
        a->SetName(name);
        a->SetNumberOfComponents(3);
        a->SetNumberOfTuples(2);
        a->SetTuple3(0, 0, 0, 0), a->SetTuple3(1, 0, y, 0);
        t.grid->GetPointData()->AddArray(a);
    }
    gf::core::ResultsSeries series;
    series.points.push_back(t);
    const double ww = std::pow(2 * std::numbers::pi * 100, 2), g = 9806.65;
    CHECK(std::abs(largestAccelerations(series, setup).at(0) * g / (ww * std::hypot(0.01, 0.02)) - 1) < 1e-12);
    // On a floor shaken along y by 1000 mm/s2, and by 1000 along y a quarter of a cycle behind.
    gf::core::Load floor;
    floor.kind = gf::core::Load::Kind::Gravity;
    floor.vector.y = 1000;
    setup.steps[0].loads = {floor};
    CHECK(std::abs(largestAccelerations(series, setup).at(0) * g / std::hypot(ww * 0.01 + 1000, ww * 0.02) - 1) < 1e-12);
    setup.steps[0].loads[0].lag = 90;
    CHECK(std::abs(largestAccelerations(series, setup).at(0) * g / std::hypot(ww * 0.01, ww * 0.02 - 1000) - 1) < 1e-12);
    setup.steps[0].loads[0].group = "Beam";
    CHECK(largestAccelerations(series, setup).empty());
}

CASE(what_a_spectrum_sums_to_is_worked_out_by_hand)
{
    // MIL-STD-810's kind: up 3 dB an octave, flat, down. By hand: 0.01 (f / 20) to 80 Hz, 0.04 to
    // 350, 0.04 (350 / f)^2 to 2000. Its height 1 everywhere, then f squared, then at few points.
    const std::vector<std::array<double, 2>> spectrum{{20, 0.01}, {80, 0.04}, {350, 0.04}, {2000, 0.04 * 0.175 * 0.175}};
    const double level = 0.01 / 20 * (80 * 80 - 20 * 20) / 2 + 0.04 * 270 + 0.04 * 350 * 350 * (1 / 350.0 - 1 / 2000.0);
    CHECK(std::abs(underSpectrum({20, 100, 2000}, {1, 1, 1}, spectrum) / level - 1) < 1e-9);
    CHECK(std::abs(underSpectrum({5, 3000}, {1, 1}, spectrum) / level - 1) < 1e-9);  // nothing outside it
    const double steep = 0.01 / 20 * (std::pow(80, 4) - std::pow(20, 4)) / 4 + 0.04 * (std::pow(350, 3) - std::pow(80, 3)) / 3 + 0.04 * 350 * 350 * (2000 - 350.0);
    CHECK(std::abs(underSpectrum({10, 2000}, {100, 4e6}, spectrum) / steep - 1) < 1e-9);
    CHECK(std::abs(underSpectrum({20, 50, 50, 2000}, {1, 1, 1, 1}, spectrum) / level - 1) < 1e-9);  // one frequency twice
    CHECK(underSpectrum({20, 2000}, {0, 0}, spectrum) == 0);
}

CASE(a_part_that_does_not_give_feels_what_the_floor_does)
{
    // 0.01 g2/Hz over 1480 Hz, given on a shake of 2 g: the root of 14.8, and nothing moves.
    QString error;
    const gf::core::Setup s = beam({{"loads", QJsonArray{QJsonObject{{"gravity", QJsonObject{{"y", 2 * 9806.65}}},
                                                                    {"random", QJsonArray{QJsonArray{20, 0.01}, QJsonArray{1500, 0.01}}}}}}}, &error);
    CHECK(error.isEmpty());
    gf::core::ResultsSeries series;
    for (double hz : {20.0, 200.0, 1500.0}) {
        gf::core::TimePoint t;
        t.time = hz;
        t.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
        vtkNew<vtkPoints> at;
        at->InsertNextPoint(0, 0, 0);
        t.grid->SetPoints(at);
        for (const char *name : {"DISP", "DISPI"}) {
            vtkNew<vtkDoubleArray> still;
            still->SetName(name);
            still->SetNumberOfComponents(3);
            still->InsertNextTuple3(0, 0, 0);
            t.grid->GetPointData()->AddArray(still);
        }
        series.points.push_back(t);
    }
    const auto sizes = addRandom(series, s);
    CHECK(sizes && std::abs(sizes->acceleration - std::sqrt(14.8)) < 1e-9 && std::abs(sizes->floor - std::sqrt(14.8)) < 1e-9);
    CHECK(sizes && sizes->displacement == 0 && series.points.size() == 4 && series.points.back().name == "random, 1 sigma");
}

CASE(a_spectrum_is_the_floors_and_acts_alone)
{
    QString error;
    const auto floor = [&](const QJsonArray &rows, const QJsonObject &more = {}) {
        QJsonObject load{{"gravity", QJsonObject{{"y", 9806.65}}}, {"random", rows}};
        for (const QString &k : more.keys())
            load[k] = more[k];
        return beam({{"loads", QJsonArray{load}}}, &error);
    };
    const QJsonArray flat{QJsonArray{20, 0.01}, QJsonArray{1500, 0.01}};
    const gf::core::Setup s = floor(flat);
    CHECK(error.isEmpty() && s.steps[0].loads[0].spectrum == (std::vector<std::array<double, 2>>{{20, 0.01}, {1500, 0.01}}));
    floor(QJsonArray() << QJsonArray{20, 0.01});
    CHECK(error.contains("loads[0].random: two or more pairs"));
    floor(QJsonArray{QJsonArray{20, 0.01}, QJsonArray{20, 0.02}});
    CHECK(error.contains("each above the one before"));
    floor(QJsonArray{QJsonArray{20, 0.01}, QJsonArray{100, 0}});
    CHECK(error.contains("g2/Hz above 0"));
    floor(QJsonArray{QJsonArray{20, 0.01}, QJsonArray{2000, 0.01}});
    CHECK(error.contains("goes from 20 to 2000 Hz, and the step only from 20 to 1500"));
    floor(QJsonArray{QJsonArray{10, 0.01}, QJsonArray{1500, 0.01}});
    CHECK(error.contains("goes from 10 to 1500 Hz"));
    floor(flat, {{"lags by", 90}});
    CHECK(error.contains("neither lags nor"));
    beam({{"loads", QJsonArray{QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"y", 1}}}, {"random", flat}}}}}, &error);
    CHECK(error.contains("a spectrum is of what the part stands on"));
    beam({{"loads", QJsonArray{QJsonObject{{"gravity", QJsonObject{{"y", 1}}}, {"random", flat}}, QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"y", 1}}}}}}}, &error);
    CHECK(error.contains("shaken by that alone"));
}

CASE(a_study_is_shaken_and_its_range_and_damping_edited)
{
    QTemporaryDir dir;
    const QString study = dir.path() + "/beam";
    QString error;
    CHECK(gf::core::createStudy(study, QString(GF_EXAMPLES) + "/shaken-beam/beam.step", 8, &error));
    CHECK(gf::core::addFaceGroup(study, "Root", {1}, &error) && gf::core::addFaceGroup(study, "Tip", {2}, &error));
    // In place of the first step nothing was set in; one with a load is kept.
    CHECK(gf::core::addStep(study, "Shaken", &error, gf::core::kFrequencyResponse) && error.isEmpty());
    gf::core::Study s = gf::core::readStudy(study, &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 1 && s.setup.steps[0].response && s.setup.steps[0].response->damping == 0.02);
    CHECK(!gf::core::addStep(study, "Bent", &error, "buckle")
          && error == "a frequency response step is the last step of its study");
    const std::vector<gf::core::EditableField> fields = gf::core::editableFields(s, "step:0");
    QStringList names;
    for (const auto &f : fields)
        names << f.name;
    CHECK(names == QStringList({"from", "to", "damping", "modes", "points"}));
    CHECK(gf::core::editStudy(study, "step:0", {{"from", 20.0}, {"to", 1500.0}, {"damping", 0.05}, {"modes", 8.0}, {"points", std::nullopt}}, &error));
    CHECK(!gf::core::editStudy(study, "step:0", {{"damping", std::nullopt}}, &error) && error.contains("critical damping"));
    CHECK(!gf::core::editStudy(study, "step:0", {{"period", 1.0}}, &error) && error == "step:0 has no period to edit");
    s = gf::core::readStudy(study, &error);
    CHECK(s.setup.steps[0].response->damping == 0.05 && s.setup.steps[0].modes == 8);
    bool said = false;
    for (const gf::core::OutlineItem &item : gf::core::studyOutline(s))
        for (const gf::core::OutlineItem &child : item.children)
            said = said || child.detail == "frequency response, 20 to 1500 Hz, damping 0.05";
    CHECK(said);
    const QJsonObject behind{{"group", "Tip"}, {"force", QJsonObject{{"y", 10}}}, {"lags by", 90}};
    CHECK(!gf::core::addItem(study, "step:0", behind, &error).isEmpty());
    const gf::core::LoadChoice choice = gf::core::choiceOf(behind);
    CHECK(choice.lag == 90 && gf::core::entryOf(choice, &error) == behind);
    const QJsonObject level{{"group", "Tip"}, {"pressure", 3}, {"over frequency", QJsonArray{QJsonValue(QJsonArray{20, 1}), QJsonValue(QJsonArray{500, 0.2})}}};
    CHECK(gf::core::choiceOf(level).byFrequency && gf::core::entryOf(gf::core::choiceOf(level), &error) == level);
    CHECK(gf::core::addItem(study, "step:0", level, &error) == "load:0:1");
    said = false;
    for (const gf::core::OutlineItem &item : gf::core::studyOutline(gf::core::readStudy(study, &error)))
        for (const gf::core::OutlineItem &child : item.children)
            for (const gf::core::OutlineItem &load : child.children)
                said = said || load.detail == "3 MPa, times a share given from 20 to 500 Hz";
    CHECK(said && gf::core::removeItem(study, "load:0:1", &error));
    const QJsonObject off{{"group", "Tip"}, {"unbalance", QJsonObject{{"x", -5}}}, {"direction", "-x"}, {"lags by", 30}};
    const gf::core::LoadChoice round = gf::core::choiceOf(off);
    CHECK(round.kind == gf::core::LoadChoice::Kind::Unbalance && round.magnitude == 5 && gf::core::entryOf(round, &error) == off);
    CHECK(gf::core::addItem(study, "supports", off, &error).isEmpty() && error == "an unbalance is given in a step, not among the supports");
    CHECK(gf::core::addItem(study, "step:0", off, &error) == "load:0:1" && gf::core::editStudy(study, "load:0:1", {{"x", -7.0}}, &error));
    CHECK(gf::core::readStudy(study, &error).setup.steps[0].loads[1].vector.x == -7.0);
    said = false;
    for (const gf::core::OutlineItem &item : gf::core::studyOutline(gf::core::readStudy(study, &error)))
        for (const gf::core::OutlineItem &child : item.children)
            for (const gf::core::OutlineItem &load : child.children)
                said = said || (load.title == "Unbalance: Tip" && load.detail == "7 g mm about -x, 30 degrees behind");
    CHECK(said);
    said = false;
    for (const gf::core::OutlineItem &item : gf::core::studyOutline(gf::core::readStudy(study, &error)))
        for (const gf::core::OutlineItem &child : item.children)
            for (const gf::core::OutlineItem &load : child.children)
                said = said || (load.detail.contains("10") && load.detail.endsWith(" N, 90 degrees behind"));
    CHECK(said);
    CHECK(gf::core::setDampingOfMode(study, 0, 3, 0.1, &error) && gf::core::setDampingOfMode(study, 0, 2, 0.05, &error)
          && gf::core::setDampingOfMode(study, 0, 2, std::nullopt, &error));
    CHECK(gf::core::readStudy(study, &error).setup.steps[0].dampingByMode == (std::map<int, double>{{3, 0.1}}));
    CHECK(!gf::core::setDampingOfMode(study, 0, 99, 0.1, &error) && error.contains("mode 99"));
    said = false;
    for (const gf::core::OutlineItem &item : gf::core::studyOutline(gf::core::readStudy(study, &error)))
        for (const gf::core::OutlineItem &child : item.children)
            said = said || child.detail.contains(", mode 3 0.1");
    CHECK(said);
    CHECK(gf::core::setDampingOfMode(study, 0, 3, std::nullopt, &error) && !gf::core::readStudy(study, &error).setupJson["steps"].toArray()[0].toObject().contains("damping by mode"));
    // Damped as measured at two frequencies: the single modes' go, one share takes it back.
    CHECK(gf::core::setDampingOfMode(study, 0, 3, 0.1, &error) && gf::core::setDampingLaw(study, 0, 200, 0.02, 1300, 0.03, &error));
    gf::core::AnalysisStep now = gf::core::readStudy(study, &error).setup.steps[0];
    CHECK(now.dampingLaw && now.dampingByMode.empty() && std::abs(now.dampingLaw->share(200) - 0.02) < 1e-12 && std::abs(now.dampingLaw->share(1300) - 0.03) < 1e-12);
    CHECK(!gf::core::setDampingLaw(study, 0, 200, 0.01, 1300, 0.5, &error) && error.contains("the share can grow or fall by 6.5 times at the most"));
    CHECK(gf::core::editStudy(study, "step:0", {{"to", 900.0}}, &error) && gf::core::readStudy(study, &error).setup.steps[0].dampingLaw);
    CHECK(gf::core::editStudy(study, "step:0", {{"damping", 0.04}}, &error));
    now = gf::core::readStudy(study, &error).setup.steps[0];
    CHECK(!now.dampingLaw && now.response->damping == 0.04);
    CHECK(!gf::core::addStep(study, "Hot", &error, "heat") && error.contains("is the last step of its study"));
}

CASE(two_measured_dampings_give_one_of_mass_and_stiffness)
{
    QString error;
    // 2 % at 10 and at 40 Hz (Chopra's rule for two alike): mass z 2 a b / (a + b), stiffness 2 z / (a + b).
    const auto law = gf::core::dampingThrough(10, 0.02, 40, 0.02, &error);
    const double a = 2 * std::numbers::pi * 10, b = 4 * a;
    CHECK(law && std::abs(law->mass - 0.04 * a * b / (a + b)) < 1e-12 && std::abs(law->stiffness - 0.04 / (a + b)) < 1e-15);
    CHECK(law && law->share(20) < 0.02 && law->share(80) > 0.02 && law->share(5) > 0.02);
    // By the stiffness alone it grows with the frequency; told in either order.
    const auto stiff = gf::core::dampingThrough(40, 0.04, 10, 0.01, &error);
    CHECK(stiff && stiff->mass < 1e-9 && std::abs(stiff->stiffness - 0.02 / a) < 1e-12);
    CHECK(!gf::core::dampingThrough(10, 0.01, 40, 0.05, &error) && error.contains("from 10 to 40 Hz the share can grow or fall by 4 times"));
    CHECK(!gf::core::dampingThrough(10, 0.05, 40, 0.01, &error) && !gf::core::dampingThrough(10, 0.02, 10, 0.02, &error)
          && error.contains("two different frequencies"));
    CHECK(!gf::core::dampingThrough(10, 0, 40, 0.02, &error) && error.contains("above 0 and below 1"));
    // What it does to the modes far above is told.
    gf::core::AnalysisStep step;
    CHECK(dampingNotes({10, 40, 400}, step).isEmpty());
    step.dampingLaw = law;
    CHECK(dampingNotes({10, 40, 90}, step).isEmpty());
    const QStringList notes = dampingNotes({10, 40, 400, 800}, step);
    CHECK(notes.size() == 1 && notes[0].startsWith("by its mass and stiffness 2 of the 4 modes are damped by more than 10 % of critical, the most being mode 4, at 800 Hz, by 32 %"));
}

// The beam by hand, 200 x 10 x 16 mm, 10 N across its end: Euler-Bernoulli's
// clamped-free modes summed, each swinging as one mass on one spring.
struct Hand {
    double most = 0;  // the largest movement along it, mm
    double root = 0;  // the bending stress at its root, MPa
};
constexpr double kLength = 200, kArea = 160, kInertia = 16 * 1000 / 12.0, kYoung = 210000, kDensity = 7.85e-9;
constexpr double kBeta[] = {1.8751040687, 4.6940911330, 7.8547574382, 10.99554073};
double naturalByHand(int n)
{
    return std::pow(kBeta[n] / kLength, 2) * std::sqrt(kYoung * kInertia / (kDensity * kArea)) / (2 * std::numbers::pi);
}
// `second`: the second bending's damping, where it has its own.
Hand byHand(double hz, double damping, double second = 0)
{
    constexpr int along = 100;
    std::complex<double> u[along + 1] = {}, bend = 0;
    const double w = 2 * std::numbers::pi * hz;
    for (int n = 0; n < 4; ++n) {
        const double b = kBeta[n], own = 2 * std::numbers::pi * naturalByHand(n);
        const double sigma = (std::cosh(b) + std::cos(b)) / (std::sinh(b) + std::sin(b));
        auto shape = [&](double x) { return std::cosh(b * x) - std::cos(b * x) - sigma * (std::sinh(b * x) - std::sin(b * x)); };
        // Its mean square along the beam is 1, its curvature at the root 2 (b/L)^2.
        const std::complex<double> size = 10 * shape(1) / (kDensity * kArea * kLength * std::complex<double>(own * own - w * w, 2 * (n == 1 && second > 0 ? second : damping) * own * w));
        for (int k = 0; k <= along; ++k)
            u[k] += size * shape(double(k) / along);
        bend += size * 2.0 * std::pow(b / kLength, 2);
    }
    Hand h;
    for (const auto &each : u)
        h.most = std::max(h.most, std::abs(each));
    h.root = kYoung * 5 * std::abs(bend);
    return h;
}

// The force at the root, N, 10 N at the end: that, and w w - 2 i z w wn times the mass each
// mode throws, its mean along the beam 2 sigma / b.
double rootByHand(double hz, double damping)
{
    std::complex<double> sum = 10;
    const double w = 2 * std::numbers::pi * hz, mass = kDensity * kArea * kLength;
    for (int n = 0; n < 4; ++n) {
        const double b = kBeta[n], own = 2 * std::numbers::pi * naturalByHand(n);
        const double sigma = (std::cosh(b) + std::cos(b)) / (std::sinh(b) + std::sin(b));
        const double end = std::cosh(b) - std::cos(b) - sigma * (std::sinh(b) - std::sin(b));
        sum += std::complex<double>(w * w, -2 * damping * w * own) * mass * (2 * sigma / b) * 10.0 * end
               / (mass * std::complex<double>(own * own - w * w, 2 * damping * own * w));
    }
    return std::abs(sum);
}

// Hung free, 10 N across its end: how far that end goes, mm. It moves and turns as one
// piece, 1/m and 3/m at the end, and its free-free modes are 2 there.
double freeByHand(double hz, double damping)
{
    const double w = 2 * std::numbers::pi * hz, mass = kDensity * kArea * kLength;
    std::complex<double> u = -(1 + 3 / (1 + std::pow(10 / kLength, 2))) / (w * w);
    for (double b : {4.7300407, 7.8532046, 10.9956078, 14.1371655}) {
        const double own = std::pow(b / kLength, 2) * std::sqrt(kYoung * kInertia / (kDensity * kArea));
        u += 4.0 / std::complex<double>(own * own - w * w, 2 * damping * own * w);
    }
    return 10 / mass * std::abs(u);
}

int solveFree(const QString &gfStudy, const QString &examples, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    CHECK(QFile::copy(examples + "/shaken-beam/beam.step", out + "/beam.step"));
    QJsonObject study = example(), setup = study["setup"].toObject();
    setup.remove("supports");
    study["setup"] = setup;
    QFile file(out + "/study.json");
    CHECK(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000));
    const QString said = QString::fromUtf8(p.readAll());
    std::printf("%s\n", qPrintable(said));
    CHECK(p.exitCode() == 0 && said.contains("nothing holds the part: it moves as a whole besides swinging"));
    QFile report(out + "/steps/solve/runs/1/results/results.json"), csv(out + "/steps/solve/runs/1/results/over-frequency.csv");
    CHECK(report.open(QIODevice::ReadOnly) && csv.open(QIODevice::ReadOnly));
    const QJsonArray rings = QJsonDocument::fromJson(report.readAll()).object()["response"].toObject()["natural frequencies"].toArray();
    QString error;
    const gf::core::TimeTable table = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &error);
    CHECK(error.isEmpty() && table.rows() > 10 && rings.size() == 20);
    if (table.rows() < 10 || rings.size() < 7)
        return 1;
    CHECK(rings[5].toDouble() < 0.1 && std::abs(rings[6].toDouble() / 1329.2 - 1) < 0.015);
    int low = 0;
    double top = 0;
    for (size_t k = 0; k < table.rows(); ++k) {
        const double f = table.columns[0][k], solved = table.columns[1][k], by = freeByHand(f, 0.02);
        std::printf("free: %10.4g Hz %10.4g mm, by hand %10.4g\n", f, solved, by);
        if (f < 400) {
            ++low;
            CHECK(std::abs(solved / by - 1) < 0.01);
        }
        if (f > 1200)
            top = std::max(top, solved);
    }
    std::printf("free: at its first bending %g mm, by hand %g\n", top, freeByHand(1329.2, 0.02));
    CHECK(low > 3 && std::abs(top / freeByHand(1329.2, 0.02) - 1) < 0.03);
    return failures;
}

// On springs of 0.1 MPa/mm under all of it and pushed evenly from above, it is one mass on one
// spring: what the springs give, and what goes through with a damping of 5 % of critical.
int solveMounts(const QString &gfStudy, const QString &examples, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    CHECK(QFile::copy(examples + "/shaken-beam/beam.step", out + "/beam.step"));
    QJsonObject study = example(), setup = study["setup"].toObject(), groups = setup["groups"].toObject(), step = setup["steps"].toArray()[0].toObject();
    groups["Under"] = QJsonObject{{"faces", QJsonArray{3}}};
    groups["Over"] = QJsonObject{{"faces", QJsonArray{4}}};
    setup["groups"] = groups;
    setup["supports"] = QJsonArray{QJsonObject{{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 0.1}, {"stiffness along", 0.1}}}}};
    step["to"] = 1000, step["damping"] = 0.05;
    step["loads"] = QJsonArray{QJsonObject{{"group", "Over"}, {"force", QJsonObject{{"y", 10}}}}};
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    QFile file(out + "/study.json");
    CHECK(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000) && p.exitCode() == 0);
    std::printf("%s\n", p.readAll().constData());
    QFile csv(out + "/steps/solve/runs/1/results/over-frequency.csv");
    CHECK(csv.open(QIODevice::ReadOnly));
    QString error;
    const gf::core::TimeTable table = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &error);
    CHECK(table.heads.mid(3) == QStringList({"force in Under N", "force passed on with damping N", "largest acceleration g"}) && table.rows() > 20);
    if (table.columns.size() != 6)
        return 1;
    const double mass = kDensity * kArea * kLength, stiff = 0.1 * 16 * kLength, own = std::sqrt(stiff / mass);
    double apart = 0, through = 0;
    for (size_t k = 0; k < table.rows(); ++k) {
        const double w = 2 * std::numbers::pi * table.columns[0][k];
        const std::complex<double> u = 10 / mass / std::complex<double>(own * own - w * w, 2 * 0.05 * own * w);
        apart = std::max(apart, std::abs(table.columns[3][k] / (stiff * std::abs(u)) - 1));
        through = std::max(through, std::abs(table.columns[4][k] / std::abs(std::complex<double>(stiff, 2 * 0.05 * own * w * mass) * u) - 1));
    }
    std::printf("on springs: %g N in them and %g N passed on at 1000 Hz; at the most %g and %g off the answer by hand\n", table.columns[3].back(),
                table.columns[4].back(), apart, through);
    CHECK(apart < 1e-3 && through < 1e-3);
    // What it stands on shaken at 1 g instead: what the beam itself feels, by the same measure.
    step["loads"] = QJsonArray{QJsonObject{{"gravity", QJsonObject{{"y", 9806.65}}}}};
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    CHECK(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000) && p.exitCode() == 0);
    QFile again(out + "/steps/solve/runs/2/results/over-frequency.csv");
    CHECK(again.open(QIODevice::ReadOnly));
    const gf::core::TimeTable floor = gf::core::readTimeTable(QString::fromUtf8(again.readAll()), &error);
    CHECK(floor.heads.last() == "largest acceleration g" && floor.rows() > 20);
    double felt = 0, top = 0;
    for (size_t k = 0; k < floor.rows() && floor.columns.size() == 6; ++k) {
        const double r = 2 * std::numbers::pi * floor.columns[0][k] / own;
        const double by = std::abs(std::complex<double>(1, 2 * 0.05 * r) / std::complex<double>(1 - r * r, 2 * 0.05 * r));
        felt = std::max(felt, std::abs(floor.columns[5][k] / by - 1)), top = std::max(top, floor.columns[5][k]);
    }
    std::printf("its floor shaken at 1 g: it feels %g g at the most, %g g at 1000 Hz; at the most %g off the answer by hand\n", top, floor.columns.back().back(), felt);
    CHECK(felt < 0.02);
    return failures;
}

// The clamped beam's foot shaken at random, 0.01 g2/Hz from 100 to 400 Hz: its first bending all
// but alone. What that mode reaches at its natural frequency under 1 g is held to the answer by hand
// already; at random it is that times the root of the mode's own sum over the spectrum.
int solveRandom(const QString &gfStudy, const QString &examples, const QString &out)
{
    QString error;
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    CHECK(QFile::copy(examples + "/shaken-beam/beam.step", out + "/beam.step"));
    QJsonObject study = example(), setup = study["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
    step["from"] = 100, step["to"] = 400;
    step["loads"] = QJsonArray{QJsonObject{{"gravity", QJsonObject{{"y", 2 * 9806.65}}}, {"random", QJsonArray{QJsonArray{100, 0.01}, QJsonArray{400, 0.01}}}}};
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    QFile file(out + "/study.json");
    CHECK(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000) && p.exitCode() == 0);
    const QString said = QString::fromUtf8(p.readAll());
    std::printf("%s\n", qPrintable(said));
    CHECK(said.contains("shaken at random, 1 sigma: 1.732 g on the floor"));
    QFile report(out + "/steps/solve/runs/1/results/results.json");
    CHECK(report.open(QIODevice::ReadOnly));
    const QJsonObject response = QJsonDocument::fromJson(report.readAll()).object()["response"].toObject(), random = response["random, 1 sigma"].toObject();
    const double f = response["natural frequencies"].toArray()[0].toDouble(), b = kBeta[0], sigma = (std::cosh(b) + std::cos(b)) / (std::sinh(b) + std::sin(b));
    const double sway = 9806.65 * 2 * (2 * sigma / b) / std::pow(2 * std::numbers::pi * f, 2);  // the end's under 1 g, held still, by the mode alone
    double sum = 0, felt = 0;
    for (int k = 0; k < 300000; ++k) {
        const double r = (100 + (k + 0.5) * 0.001) / f;
        const std::complex<double> swing = 1.0 / std::complex<double>(1 - r * r, 2 * 0.02 * r);
        sum += 0.01 * 0.001 * std::norm(swing);
        felt += 0.01 * 0.001 * std::norm(1.0 + 4 * sigma / b * r * r * swing);  // with the floor's own
    }
    const double g = random["acceleration g"].toDouble();
    std::printf("at random: the end feels %g g, by hand %g\n", g, std::sqrt(felt));
    CHECK(std::abs(g / std::sqrt(felt) - 1) < 0.02);
    const double moved = random["displacement mm"].toDouble(), stressed = random["von Mises stress MPa"].toDouble();
    // The stress goes with the movement: as much of what 2 g reach at the natural frequency.
    const QJsonArray peaks = response["peaks"].toArray();
    const double share = std::sqrt(sum) * 2 * 0.02 / 2, stress = peaks[1].toObject()["most"].toDouble() * share;
    // Its fields can be read back, at the last of the file's times: every array is there for it too.
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName((out + "/steps/solve/runs/1/results/results.vtkhdf").toUtf8().constData());
    reader->UpdateInformation();
    int times = reader->GetNumberOfSteps(), wrong = 0;
    vtkNew<vtkCallbackCommand> heard;
    heard->SetClientData(&wrong);
    heard->SetCallback([](vtkObject *, unsigned long, void *data, void *) { ++*static_cast<int *>(data); });
    reader->AddObserver(vtkCommand::ErrorEvent, heard);
    reader->GetExecutive()->AddObserver(vtkCommand::ErrorEvent, heard);
    for (int k = 0; k < times && wrong == 0; ++k) {
        reader->SetStep(k);
        reader->Update();
    }
    std::printf("%d times read back, %d faults\n", times, wrong);
    CHECK(times == int(gf::core::readTimeTable([&] {
              QFile t(out + "/steps/solve/runs/1/results/over-frequency.csv");
              return t.open(QIODevice::ReadOnly) ? QString::fromUtf8(t.readAll()) : QString();
          }(), &error).rows()) + 1 && wrong == 0);
    std::printf("at random: %g mm, by hand %g; %g MPa, by its peak %g\n", moved, sway * std::sqrt(sum), stressed, stress);
    CHECK(std::abs(moved / (sway * std::sqrt(sum)) - 1) < 0.015 && std::abs(stressed / stress - 1) < 0.02);
    return failures;
}

int solveBeam(const QString &gfStudy, const QString &examples, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const QString &name : QDir(examples + "/shaken-beam").entryList(QDir::Files))
        CHECK(QFile::copy(examples + "/shaken-beam/" + name, out + "/" + name));
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000));
    const QString said = QString::fromUtf8(p.readAll());
    std::printf("%s\n", qPrintable(said));
    CHECK(p.exitCode() == 0);
    const QString results = out + "/steps/solve/runs/1/results/";
    QFile report(results + "results.json"), csv(results + "over-frequency.csv");
    CHECK(report.open(QIODevice::ReadOnly) && csv.open(QIODevice::ReadOnly));
    const QJsonObject response = QJsonDocument::fromJson(report.readAll()).object()["response"].toObject();
    QString error;
    const gf::core::TimeTable table = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &error);
    CHECK(error.isEmpty() && table.columns.size() == 5 && table.rows() > 30);
    if (table.columns.size() != 5 || table.rows() == 0)
        return 1;
    const QJsonArray rings = response["natural frequencies"].toArray();
    CHECK(rings.size() == 20);
    std::printf("natural: %g Hz, by hand %g; %g Hz, by hand %g\n", rings[0].toDouble(), naturalByHand(0), rings[2].toDouble(), naturalByHand(1));
    CHECK(std::abs(rings[0].toDouble() / naturalByHand(0) - 1) < 0.01 && std::abs(rings[2].toDouble() / naturalByHand(1) - 1) < 0.015);
    // The peak, where only the damping holds it.
    const QJsonObject most = response["peaks"].toArray()[0].toObject(), stress = response["peaks"].toArray()[1].toObject();
    const Hand h = byHand(naturalByHand(0), 0.02);
    std::printf("peak: %g mm at %g Hz, by hand %g; %g MPa, by hand %g\n", most["most"].toDouble(), most["at"].toDouble(), h.most,
                stress["most"].toDouble(), h.root);
    CHECK(std::abs(most["at"].toDouble() / rings[0].toDouble() - 1) < 1e-5 && std::abs(most["most"].toDouble() / h.most - 1) < 0.01);
    CHECK(std::abs(stress["most"].toDouble() / h.root - 1) < 0.04);
    // And away from it, each frequency taken against its own natural one.
    int held = 0;
    for (size_t k = 0; k < table.rows(); ++k) {
        const double f = table.columns[0][k], by = byHand(f, 0.02).most, off = table.columns[1][k] / by - 1;
        std::printf("%10.4g Hz %10.4g mm, by hand %10.4g (%+.1f %%)\n", f, table.columns[1][k], by, 100 * off);
        if (f < 180 || (f > 240 && f < 1000)) {
            ++held;
            CHECK(std::abs(off) < 0.03);
        }
    }
    CHECK(held > 15);
    // What the root holds it with, by hand: the push and all the beam throws about. The
    // modes leave the same 0.7 N of the push out everywhere, and it is told.
    CHECK(table.heads.mid(3) == QStringList({"force in Root N", "largest acceleration g"}));
    const double carried = response["peaks"].toArray()[2].toObject()["most"].toDouble();
    std::printf("the root holds %g N at %g Hz, by hand %g\n", carried, response["peaks"].toArray()[2].toObject()["at"].toDouble(), rootByHand(naturalByHand(0), 0.02));
    CHECK(std::abs(carried / rootByHand(naturalByHand(0), 0.02) - 1) < 0.01);
    for (size_t k = 0; k < table.rows(); ++k)
        if (const double f = table.columns[0][k], by = rootByHand(f, 0.02), off = table.columns[3][k] - by; f < 100 || (f > 350 && f < 500))  // where its own shear does not count
            CHECK(std::abs(off) < 0.8 && std::abs(off) > 0.6);
    CHECK(said.contains("the 20 modes leave out 0.72 N of the 10 N that push the part"));
    // Its base shaken at 1 g instead, told against the base: each bit of the beam
    // pulled by its own mass. A mode's mean along the beam is 2 sigma / beta.
    QJsonObject study = example(), setup = study["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
    step["loads"] = QJsonArray{QJsonObject{{"gravity", QJsonObject{{"y", 9810}}}}};
    step["to"] = 300;
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    QFile file(out + "/study.json");
    CHECK(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000) && p.exitCode() == 0);
    QFile second(out + "/steps/solve/runs/2/results/results.json");
    CHECK(second.open(QIODevice::ReadOnly));
    const double swung = QJsonDocument::fromJson(second.readAll()).object()["response"].toObject()["peaks"].toArray()[0].toObject()["most"].toDouble();
    const double b = kBeta[0], sigma = (std::cosh(b) + std::cos(b)) / (std::sinh(b) + std::sin(b)), own = 2 * std::numbers::pi * naturalByHand(0);
    const double shaken = 9810 * 2 * (2 * sigma / b) / (own * own * 2 * 0.02);
    std::printf("its base shaken at 1 g: %g mm, by hand %g\n", swung, shaken);
    CHECK(std::abs(swung / shaken - 1) < 0.01);
    // Both, 1 N at its end and the shaking a quarter of a cycle behind: neither
    // helps nor hinders the other, so their swings add as the sides of a square do.
    step["loads"] = QJsonArray{QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"y", 1}}}},
                               QJsonObject{{"gravity", QJsonObject{{"y", 9810}}}, {"lags by", 90}}};
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    CHECK(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000) && p.exitCode() == 0);
    QFile third(out + "/steps/solve/runs/3/results/results.json");
    CHECK(third.open(QIODevice::ReadOnly));
    const double both = QJsonDocument::fromJson(third.readAll()).object()["response"].toObject()["peaks"].toArray()[0].toObject()["most"].toDouble();
    std::printf("pushed too, a quarter of a cycle apart: %g mm, by hand %g (in step %g)\n", both, std::hypot(shaken, h.most / 10), shaken + h.most / 10);
    CHECK(std::abs(both / std::hypot(shaken, h.most / 10) - 1) < 0.01);
    // 5 g mm going round at its end: at each frequency the push along y that its pull
    // then is, for across its thin way the beam gives far more than the other. And 1 N
    // along y on the same faces, in step with it.
    step["loads"] = QJsonArray{QJsonObject{{"group", "Tip"}, {"unbalance", QJsonObject{{"x", 5}}}},
                               QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"y", 1}}}}};
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    CHECK(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000) && p.exitCode() == 0);
    QFile fourth(out + "/steps/solve/runs/4/results/over-frequency.csv");
    CHECK(fourth.open(QIODevice::ReadOnly));
    const gf::core::TimeTable round = gf::core::readTimeTable(QString::fromUtf8(fourth.readAll()), &error);
    const auto pull = [](double hz) { return 1 + 5e-6 * std::pow(2 * std::numbers::pi * hz, 2); };
    const int top = gf::core::largestRow(round, 1);
    CHECK(error.isEmpty() && top > 0);
    if (top > 0) {
        const double slow = byHand(round.columns[0][0], 0.02).most / 10 * pull(round.columns[0][0]), fast = h.most / 10 * pull(naturalByHand(0));
        std::printf("unbalanced, and 1 N: %g mm at %g Hz, by hand %g; %g mm at %g Hz, by hand %g\n", round.columns[1][0], round.columns[0][0], slow,
                    round.columns[1][size_t(top)], round.columns[0][size_t(top)], fast);
        CHECK(std::abs(round.columns[1][0] / slow - 1) < 0.015 && std::abs(round.columns[1][size_t(top)] / fast - 1) < 0.01);
    }
    // The second bending, ccx's third mode, damped five times as much as the others and
    // pushed half as hard, by a table from 600 to 1000 Hz: its height, each at its own
    // frequency, and the first's, below the table, left as it was.
    study = example();
    setup = study["setup"].toObject();
    step = setup["steps"].toArray()[0].toObject();
    step["damping by mode"] = QJsonArray{QJsonValue(QJsonArray{3, 0.1})};
    QJsonObject halved = step["loads"].toArray()[0].toObject();
    halved["over frequency"] = QJsonArray{QJsonValue(QJsonArray{600, 1}), QJsonValue(QJsonArray{1000, 0.5})};
    step["loads"] = QJsonArray{QJsonValue(halved)};
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    CHECK(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000) && p.exitCode() == 0);
    QFile fifth(out + "/steps/solve/runs/5/results/over-frequency.csv"), told(out + "/steps/solve/runs/5/results/results.json");
    CHECK(fifth.open(QIODevice::ReadOnly) && told.open(QIODevice::ReadOnly));
    CHECK(QJsonDocument::fromJson(told.readAll()).object()["response"].toObject()["damping by mode"].toArray() == (QJsonArray{QJsonValue(QJsonArray{3, 0.1})}));
    const gf::core::TimeTable damped = gf::core::readTimeTable(QString::fromUtf8(fifth.readAll()), &error);
    const auto highest = [](const gf::core::TimeTable &t, bool above) {
        double most = 0;
        for (size_t k = 0; k < t.rows(); ++k)
            if ((t.columns[0][k] > 1000) == above)
                most = std::max(most, t.columns[1][k]);
        return most;
    };
    const auto highestByHand = [](double second) {
        double most = 0;
        for (double f = 1001; f <= 1500; ++f)
            most = std::max(most, byHand(f, 0.02, second).most);
        return most;
    };
    std::printf("the second bending at 2 %%, and at 10 %% pushed half as hard: %g and %g mm, by hand %g and %g; the first %g and %g mm\n", highest(table, true),
                highest(damped, true), highestByHand(0), highestByHand(0.1) / 2, highest(table, false), highest(damped, false));
    CHECK(std::abs(highest(table, true) / highestByHand(0) - 1) < 0.04 && std::abs(highest(damped, true) / highestByHand(0.1) * 2 - 1) < 0.04);
    CHECK(std::abs(highest(damped, false) / highest(table, false) - 1) < 0.002);
    // Damped by its mass and stiffness, 2 % at the first bending and 10 % at the second.
    study = example();
    setup = study["setup"].toObject();
    step = setup["steps"].toArray()[0].toObject();
    const auto law = gf::core::dampingThrough(rings[0].toDouble(), 0.02, rings[2].toDouble(), 0.1, &error);
    CHECK(bool(law));
    step["damping"] = QJsonObject{{"mass", law->mass}, {"stiffness", law->stiffness}};
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    CHECK(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    p.start(gfStudy, {"run", out});
    CHECK(p.waitForFinished(500000) && p.exitCode() == 0);
    CHECK(p.readAll().contains("by its mass and stiffness"));
    QFile sixth(out + "/steps/solve/runs/6/results/over-frequency.csv"), of(out + "/steps/solve/runs/6/results/results.json");
    CHECK(sixth.open(QIODevice::ReadOnly) && of.open(QIODevice::ReadOnly));
    CHECK(QJsonDocument::fromJson(of.readAll()).object()["response"].toObject()["damping"].toObject()["mass"].toDouble() == law->mass);
    const gf::core::TimeTable both2 = gf::core::readTimeTable(QString::fromUtf8(sixth.readAll()), &error);
    std::printf("by mass %g and stiffness %g: the first %g mm, by hand %g; the second %g mm, by hand %g\n", law->mass, law->stiffness, highest(both2, false), h.most,
                highest(both2, true), highestByHand(0.1));
    CHECK(std::abs(highest(both2, false) / h.most - 1) < 0.01 && std::abs(highest(both2, true) / highestByHand(0.1) - 1) < 0.04);
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && QString(argv[1]) == "--beam")
        return solveBeam(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--free")
        return solveFree(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--random")
        return solveRandom(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--mounts")
        return solveMounts(argv[2], argv[3], argv[4]);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
