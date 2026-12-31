// GridForge's mesh through CalculiX and back: the box meshed by gf_mesh,
// solved by ccx 2.23 and read back by the .frd reader. Twice:
//   box-gfmesh  the mesh part written by GridForge, the deck around it by
//               hand (tension.inp);
//   box-setup   both written by GridForge from the study spec's example
//               set-up (tension.json): gf-study deck.
//   box-pressure, box-force   the same tension, by a pressure of -210 MPa
//               or a force of 126000 N on the pulled face instead of a
//               given displacement (the reaction then on the face held);
//   box-gravity the box hanging from its top under its own weight: the
//               reaction is the weight, rho g V = 7.9e-9 * 9810 * 6000 N;
//   box-plastic the box pulled 0.5 mm (stretch 1.05) in TenSense's measured
//               steel, past yield, in 50 increments: see its README.
//   box-foam    the box crushed 3 mm (stretch 0.7) in a hyperfoam, in 10
//               increments: see its README.
//   box-by-direction, box-by-direction-turned, ring-by-direction   wood-like stiffness by direction:
//               X upright, turned 30 degrees, and Y out from an axis (their README).
//   box-replace three steps, the second and third replacing what came
//               before: a force, a pressure, a smaller force (its README).
//   box-mortar  the same blocks pushed through hard (mortar) contact.
//   column-preload the column pressed with 5000 N first, then buckled on
//               that preload: the factors 5000 less.
//   box-tied    the same blocks, the contact tied, pulled apart.
//   column-buckle a 10 x 10 x 200 mm column fixed at its base, buckling
//               under a load on its top: Euler's, and the shapes by hand.
//   box-metres  box-force's study in m-N-s: the same part, read in mm,
//               meshed in mm and brought to metres; E 2.1e11 Pa; the same
//               126000 N, so 2.1e8 Pa and ux = 0.001 x metres.
//   box-contact two blocks side by side (twoboxes.step, meshed apart),
//               face-to-face contact between them, the far end pushed:
//               two lengths of steel and a contact spring in series.
// Uniaxial tension, so the answer is known by hand at every node
// (box-gfmesh/tension.inp says how), and all must give it.

#include "CellChecks.h"
#include "calculix/Limits.h"
#include "calculix/MaterialAxes.h"
#include "calculix/FrdToVtk.h"
#include "calculix/HeatFlow.h"
#include "calculix/InpSets.h"
#include "calculix/DeckWriter.h"
#include "calculix/InpWriter.h"
#include "core/StudyLengths.h"
#include "core/MaterialCard.h"
#include "core/Setup.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"

#include <map>
#include <array>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

#include <vtkIdList.h>
#include <vtkNew.h>
#include <vtkPointData.h>

#include <cmath>
#include <numeric>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <set>
#include <vector>

using namespace gf::calculix;
using gf::core::ResultsSeries;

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

struct Fixture {
    const char *dir, *job;
    bool fromSetup;        // the deck is GridForge's, from <job>.json
    bool uniaxial;         // every node as the tension's hand answer
    const char *held;      // the face whose reaction is summed
    int dof;               // 0, 1, 2
    double reaction;       // N
    int increments;        // in the .frd
    const char *geometry = "box.step";  // in fixtures/step
    int cells = 229, nodes = 508;       // quadratic tetrahedra and their nodes
    double volume = 6000;               // mm3
    int throughWall = 2;                // the recipe's elements through a thin wall
    double length = 1;                  // the study's length per mm: 0.001 in m-N-s
    double size = 5;                    // the recipe's largest element, mm
    bool curved = false;                // round faces: met to the elements' own accuracy
};
const double weight = 7.9e-9 * 9810 * 6000;
const Fixture fixtures[] = {
    {"box-gfmesh", "tension", false, true, "Face2", 0, 126000, 1},
    {"box-setup", "tension", true, true, "Face2", 0, 126000, 1},
    {"box-pressure", "pressure", true, true, "Face1", 0, -126000, 1},
    {"box-force", "force", true, true, "Face1", 0, -126000, 1},
    // The same in m-N-s (core/StudyLengths): 6e-6 m3.
    {"box-metres", "force", true, true, "Face1", 0, -126000, 1, "box.step", 229, 508, 6e-6, 2, 0.001},
    {"box-gravity", "gravity", true, false, "Face6", 2, weight, 1},
    {"box-plastic", "tension", true, false, "Face1", 0, 0, 50},
    // The foam's nominal stress by hand (README) on the box's 600 mm2.
    {"box-foam", "compression", true, false, "Face2", 0, -0.0702070912 * 600, 10},
    // Stiffness by direction (box-by-direction's README): 10 MPa on 600 mm2; held by springs all but
    // none, so nothing on its base; and a ring's cut face, holding the pressure on its bore
    // (1 MPa on 10 x 4 mm).
    {"box-by-direction", "pull", true, false, "Face1", 0, -6000, 1},
    {"box-by-direction-turned", "pull", true, false, "Face5", 2, 0, 1},
    {"ring-by-direction", "press", true, false, "Face5", 1, -40, 1, "quarter-ring.step", 432, 974, 300 * 3.14159265358979, 2, 1, 2, true},
    // The last step's force alone, on the face held.
    {"box-replace", "steps", true, false, "Face1", 0, -31500, 3},
    // Two blocks in series, a contact spring between them (README): the
    // pressed end's reaction.
    {"box-contact", "push", true, false, "Face8", 0, -21000, 1, "twoboxes.step", 51, 167, 2000},
    // A column buckling (README): no reaction asked for; the static
    // solution under the load, then three modes. Meshed at 5 mm without
    // the thin-wall rule, which would mesh the whole column at 3.3.
    // The same blocks tied, pulled apart: in tension through the contact.
    {"box-tied", "pull", true, false, "Face8", 0, 21000, 1, "twoboxes.step", 51, 167, 2000},
    // The same blocks pushed through hard (mortar) contact: no spring.
    {"box-mortar", "push", true, false, "Face8", 0, -22050, 1, "twoboxes.step", 51, 167, 2000},
    {"column-buckle", "buckle", true, false, "Face5", 2, 0, 4, "column.step", 844, 1859, 20000, 0},
    // The same column of wood lying across it (box-by-direction's README).
    {"column-by-direction", "buckle", true, false, "Face5", 2, 0, 4, "column.step", 844, 1859, 20000, 0},
    // The same column pressed with 5000 N, then buckled on that preload:
    // the static step's increment, then the buckling step's four.
    {"column-preload", "preload", true, false, "Face5", 2, 0, 5, "column.step", 844, 1859, 20000, 0},
    // The column's natural frequencies: six modes, no load.
    {"column-frequency", "ring", true, false, "Face5", 2, 0, 6, "column.step", 844, 1859, 20000, 0},
    // The column heated: temperatures alone, then between two walls.
    {"column-heat", "heat", true, false, "Face5", 2, 0, 1, "column.step", 844, 1859, 20000, 0},
    {"column-thermal-stress", "hot", true, false, "Face5", 2, 25200, 1, "column.step", 844, 1859, 20000, 0},
    // Its base hot at once: the temperatures as they rise, and the push on
    // two walls that hold it as they do. Four times kept.
    {"column-warming", "warming", true, false, "Face5", 2, 0, 4, "column.step", 844, 1859, 20000, 0},
    {"column-warming-stress", "warming", true, false, "Face5", 2, 0, 4, "column.step", 844, 1859, 20000, 0},
    // Its base warmed evenly, and a power made in it that comes and goes.
    {"column-ramped", "ramped", true, false, "Face5", 2, 0, 4, "column.step", 844, 1859, 20000, 0},
    {"column-cooling", "cooling", true, false, "Face5", 2, 0, 4, "column.step", 844, 1859, 20000, 0},
    {"column-settled", "settled", true, false, "Face5", 2, 0, 4, "column.step", 844, 1859, 20000, 0},
    {"column-radiating", "radiating", true, false, "Face5", 2, 0, 1, "column.step", 844, 1859, 20000, 0},
    {"column-dimming", "dimming", true, false, "Face5", 2, 0, 4, "column.step", 844, 1859, 20000, 0},
    {"column-heat-table", "heat", true, false, "Face5", 2, 0, 1, "column.step", 844, 1859, 20000, 0},
    {"column-stress-table", "hot", true, false, "Face5", 2, 0, 1, "column.step", 844, 1859, 20000, 0},
    {"column-pulsed", "pulsed", true, false, "Face5", 2, 0, 4, "column.step", 844, 1859, 20000, 0},
};
const Fixture *now = &fixtures[0];  // the fixture the case is run on
const char *dir = "box-gfmesh";

QString fixture(const char *file) { return QString(GF_FIXTURES) + "/calculix/" + dir + "/" + file; }
QString job(const char *ext) { return fixture((QString(now->job) + ext).toUtf8().constData()); }

ResultsSeries results()
{
    QString e;
    ResultsSeries r = toSeries(readFrd(job(".frd")), QString(now->job) + ".frd", &e);
    if (!e.isEmpty())
        std::printf("  (%s/%s.frd: %s)\n", dir, now->job, qPrintable(e));
    return r;
}

// The fixture's geometry meshed today as the fixture's was: quadratic, at
// 5 mm, the solids kept apart if its set-up has contact, and the mesh in
// the set-up's lengths.
ResultsSeries meshToday(QString *error)
{
    gf::mesh::Recipe recipe{now->size, 2};
    recipe.throughWall = now->throughWall;
    gf::core::Units units = gf::core::Units::MillimetreNewtonSecond;
    if (now->fromSetup) {
        QFile f(job(".json"));
        if (f.open(QIODevice::ReadOnly)) {
            const gf::core::Setup setup =
                gf::core::readSetup(QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject(), error);
            recipe.apart = !setup.contacts.empty();
            units = setup.units;
        }
    }
    ResultsSeries mesh = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/" + now->geometry, recipe, error);
    gf::core::toStudyLengths(mesh, units);
    return mesh;
}

QStringList fileLines(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split('\n') : QStringList();
}

} // namespace

CASE(ccx_took_the_mesh_as_written)
{
    const ResultsSeries s = results();
    CHECK(s.points.size() == static_cast<size_t>(now->increments));
    if (!QString(dir).startsWith("column-"))
        for (const gf::core::TimePoint &t : s.points)
            CHECK(t.name.isEmpty());  // an increment needs no name beyond its time
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    // The quadratic tetrahedra and nodes of mesh.inp (the box's 229 and
    // 508), in place.
    CHECK(g->GetNumberOfCells() == now->cells && g->GetNumberOfPoints() == now->nodes);
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        CHECK(g->GetCellType(c) == VTK_QUADRATIC_TETRA);
    // Summed by the elements' corners, straight between them: 0.021 % over on the
    // ring (by its curved sides the same mesh is within 1e-6 of its volume).
    CHECK(std::abs(gf::test::enclosedVolume(g) - now->volume) < (now->curved ? 3e-4 * now->volume : 1e-9 * std::pow(now->length, 3)));
    // Each node where GridForge put it, to the six digits the .frd keeps,
    // under the id the deck gave it.
    // The mesh ccx was given is the kept one, whatever this machine makes of the part today.
    std::map<long long, std::array<double, 3>> given;
    bool nodes = false;
    for (const QString &line : fileLines(fixture("mesh.inp"))) {
        if (line.startsWith('*')) {
            nodes = line.startsWith("*NODE", Qt::CaseInsensitive);
            continue;
        }
        if (const QStringList v = line.split(','); nodes && v.size() == 4)
            given[v[0].trimmed().toLongLong()] = {v[1].trimmed().toDouble(), v[2].trimmed().toDouble(), v[3].trimmed().toDouble()};
    }
    CHECK(vtkIdType(given.size()) == now->nodes);
    vtkDataArray *ids = g->GetPointData()->GetArray("node id");
    // The .frd keeps six digits (30 as 3.00000E+01, 197.5 as 1.97500E+02),
    // of the coordinate made a float first (frd.c), so 4.2452250637 is
    // written 4.24522: each coordinate to a unit in its own sixth digit.
    // One that is 0 but for rounding is as 0.
    double worst = 0;
    for (vtkIdType p = 0; ids && p < g->GetNumberOfPoints(); ++p) {
        const auto at = given.find(static_cast<long long>(ids->GetTuple1(p)));
        CHECK(at != given.end());
        if (at == given.end())
            return;
        const auto a = gf::test::point(g, p);
        const std::array<double, 3> &b = at->second;
        for (int d = 0; d < 3; ++d) {
            const double unit = std::abs(b[d]) < 1e-12 * now->length ? 1e-6 : std::pow(10.0, std::floor(std::log10(std::abs(b[d]))) - 5);
            worst = std::max(worst, std::abs(a[d] - b[d]) / unit);
        }
    }
    CHECK(ids && worst <= 1 + 1e-9);
}

CASE(every_node_moves_as_by_hand)
{
    if (!now->uniaxial)
        return;
    const ResultsSeries s = results();
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    vtkDataArray *u = g->GetPointData()->GetArray("DISP");
    CHECK(u);
    if (!u)
        return;
    // ux = 0.001 x, uy = -0.0003 y, uz = -0.0003 z; the .frd keeps six
    // digits (largest value 0.01, so 5e-8 at worst).
    double worst = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        worst = std::max({worst, std::abs(u->GetComponent(p, 0) - 0.001 * x[0]),
                          std::abs(u->GetComponent(p, 1) + 0.0003 * x[1]),
                          std::abs(u->GetComponent(p, 2) + 0.0003 * x[2])});
    }
    CHECK(worst < 5e-8 * now->length);
}

CASE(the_stress_is_210_in_x_and_nothing_else_everywhere)
{
    if (!now->uniaxial)
        return;
    // To 1e-4, as the other fixtures: ccx computes 210 at the integration
    // points and writes 209.998 at the nodes, extrapolated (bar-tension's
    // README).
    const ResultsSeries s = results();
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    vtkDataArray *stress = g->GetPointData()->GetArray("STRESS");
    CHECK(stress && stress->GetNumberOfComponents() == 6);
    if (!stress)
        return;
    double worstX = 0, worstOther = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        // 210 MPa, or 2.1e8 Pa in m-N-s: a stress goes as one over a length squared.
        worstX = std::max(worstX, std::abs(stress->GetComponent(p, 0) - 210 / (now->length * now->length)));
        for (int k = 1; k < 6; ++k)
            worstOther = std::max(worstOther, std::abs(stress->GetComponent(p, k)));
    }
    CHECK(worstX < 210e-4 / (now->length * now->length));
    CHECK(worstOther < 1e-3 / (now->length * now->length));
}

CASE(the_plastic_box_follows_the_measured_curve_everywhere)
{
    if (QString(dir) != "box-plastic")
        return;
    const ResultsSeries s = results();
    CHECK(s.points.size() == 50);
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.back().grid;
    vtkDataArray *stress = g->GetPointData()->GetArray("STRESS"), *pe = g->GetPointData()->GetArray("PE"),
                 *u = g->GetPointData()->GetArray("DISP");
    CHECK(stress && pe && u);
    if (!stress || !pe || !u)
        return;
    // TenSense's curve, true stress against true plastic strain, as the
    // deck included it.
    std::vector<std::pair<double, double>> curve;  // (plastic strain, stress)
    for (const QString &line : fileLines(fixture("materials/tensense-ro-plastic.inp"))) {
        const QStringList f = line.split(',');
        bool a = false, b = false;
        const double sigma = f.value(0).toDouble(&a), ep = f.value(1).toDouble(&b);
        if (f.size() == 2 && a && b)
            curve.push_back({ep, sigma});
    }
    auto H = [&](double ep) -> double {
        for (size_t k = 1; k < curve.size(); ++k)
            if (ep <= curve[k].first && curve[k].first > curve[k - 1].first)
                return curve[k - 1].second
                       + (ep - curve[k - 1].first) * (curve[k].second - curve[k - 1].second)
                             / (curve[k].first - curve[k - 1].first);
        return NAN;
    };
    double sMin = 1e300, sMax = -1e300, offCurve = 0, others = 0, pull = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const double sxx = stress->GetComponent(p, 0);
        sMin = std::min(sMin, sxx);
        sMax = std::max(sMax, sxx);
        offCurve = std::max(offCurve, std::abs(sxx - H(pe->GetTuple1(p))));
        for (int k = 1; k < 6; ++k)
            others = std::max(others, std::abs(stress->GetComponent(p, k)));
        pull = std::max(pull, std::abs(u->GetComponent(p, 0) - 0.05 * gf::test::point(g, p)[0]));
    }
    // Uniaxial and the same everywhere.
    CHECK(sMax - sMin < 1e-3 && others < 0.05);
    // The stretch: ux = 0.05 x at every node, to the .frd's six digits of
    // ux (5e-7 at 0.5) and of x (0.05 times 5e-6).
    CHECK(pull < 1e-6);
    if (pull >= 1e-6)
        std::printf("  (pull off by %.3g)\n", pull);
    // The measured curve honoured: at each node's plastic strain, the
    // stress is TenSense's (to the .frd's digits).
    CHECK(offCurve < 0.01);
    // Simo's hyperelastic-plastic model by hand (README): 432.1208 MPa.
    // ccx converges to 432.603 as its increments shrink (1000: 432.603;
    // here, 50: 432.635), 0.11 % above: not yet explained, so held to 0.2 %.
    CHECK(std::abs(sMax - 432.1208) < 0.002 * 432.1208);
    if (!(std::abs(sMax - 432.1208) < 0.002 * 432.1208) || offCurve >= 0.01)
        std::printf("  (sxx %.4f, off the curve by %.4f)\n", sMax, offCurve);
}

CASE(the_foam_block_is_crushed_as_by_hand)
{
    if (QString(dir) != "box-foam")
        return;
    // Uniaxial compression of a one-term hyperfoam (mu 0.164 MPa, alpha
    // 8.88, nu 0.1), the sides free: with no lateral stress the energy
    // gives l2 = l3 = l1^-nu, here 0.7^-0.1 = 1.0363112099, and the Cauchy
    // stress 2 mu / (alpha J) (l1^alpha - J^(-alpha beta)), J = l1 l2 l3:
    // sxx = -0.0653733270 MPa (worked in the README).
    const ResultsSeries s = results();
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.back().grid;
    vtkDataArray *stress = g->GetPointData()->GetArray("STRESS"), *u = g->GetPointData()->GetArray("DISP");
    CHECK(stress && u);
    if (!stress || !u)
        return;
    double worstX = 0, others = 0, moved = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        worstX = std::max(worstX, std::abs(stress->GetComponent(p, 0) + 0.0653733270));
        for (int k = 1; k < 6; ++k)
            others = std::max(others, std::abs(stress->GetComponent(p, k)));
        const auto x = gf::test::point(g, p);
        moved = std::max({moved, std::abs(u->GetComponent(p, 0) + 0.3 * x[0]),
                          std::abs(u->GetComponent(p, 1) - 0.0363112099 * x[1]),
                          std::abs(u->GetComponent(p, 2) - 0.0363112099 * x[2])});
    }
    // The stress to 1e-4 of itself, as the other fixtures: ccx writes it at
    // the nodes extrapolated from the integration points (6.3e-7 MPa off
    // here, 1e-5 of it). The displacements to the .frd's six digits: up
    // to 3 mm and positions up to 30 mm, 5e-6 and 0.036 times 5e-5.
    CHECK(worstX < 0.0653733270e-4 && others < 1e-7);
    CHECK(moved < 1e-5);
    if (worstX >= 0.0653733270e-4 || others >= 1e-7 || moved >= 1e-5)
        std::printf("  (sxx off by %.3g, others %.3g, moved off by %.3g)\n", worstX, others, moved);
}

CASE(a_foam_pressed_past_its_test_is_told)
{
    if (QString(dir) != "box-foam")
        return;
    // The same block: pressed by 30 % and widened by 3.631 %, the same everywhere.
    ResultsSeries s = results(), mesh;
    if (s.points.empty())
        return;
    mesh.points.push_back(s.points.front());
    gf::core::NamedSet all;
    all.name = "Foam part";
    all.nodes = false;
    for (vtkIdType c = 0; c < s.points.front().grid->GetNumberOfCells(); ++c)
        all.members.push_back(c);
    mesh.sets.push_back(all);
    gf::core::Setup setup;
    gf::core::Material foam;
    foam.name = "Foam";
    foam.hyperfoam = {{0.164, 8.88, 0.1}};
    setup.assign["Foam part"] = "Foam";
    auto told = [&](const QString &file, double pressed, double pulled, double nu) {
        foam.fittedTo = file;
        foam.testPressed = pressed;
        foam.testPulled = pulled;
        foam.hyperfoam[0].nu = nu;
        setup.materials = {foam};
        return foamNotes(setup, mesh, s);
    };
    const QStringList past = told("inputs/foam.csv", 0.2, 0, 0.1);
    CHECK(past.size() == 1 && past[0] == QString("Foam is pressed by up to 30.0 % (at time 1), and its test went to 20 %: %1 of its %1 elements are past "
                                                 "the test it was fitted to, where its stress is a guess").arg(all.members.size()));
    if (past.size() != 1)
        std::printf("  (%s)\n", qPrintable(past.join(" | ")));
    CHECK(told("inputs/foam.csv", 0.3, 0, 0.1).isEmpty());  // just as far; and its widening was in the test
    CHECK(told("", 0.2, 0, 0.1).isEmpty());                 // terms typed: no test to be past
    // Terms of a test said to widen by nothing: the block's sides go where it did not.
    const QStringList wide = told("inputs/foam.csv", 0.5, 0, 0);
    CHECK(wide.size() == 1 && wide[0].startsWith("Foam is pulled by up to 3.6 % (at time 1), and its test did not go that way"));
    CHECK(told("inputs/foam.csv", 0.5, 0.05, 0).isEmpty());
    // Turned a quarter round, whole: nothing is pressed or pulled.
    vtkUnstructuredGrid *g = s.points.back().grid;
    vtkDataArray *u = g->GetPointData()->GetArray("DISP");
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        u->SetComponent(p, 0, -x[1] - x[0]);
        u->SetComponent(p, 1, x[0] - x[1]);
        u->SetComponent(p, 2, 0);
    }
    s.points.erase(s.points.begin(), s.points.end() - 1);
    CHECK(told("inputs/foam.csv", 0, 0, 0).isEmpty());
}

CASE(a_block_strains_by_its_directions)
{
    const bool slant = QString(dir) == "box-by-direction-turned";
    if (!slant && QString(dir) != "box-by-direction")
        return;
    // Pulled along x by 10 MPa, the same everywhere. Upright, X along z and
    // Y along x: 10 / EY along x, and along the others the ratios' shares. Turned 30 degrees in
    // the plane, Lekhnitskii's: along x, 10 (c4 / EX + s4 / EY + s2 c2 (1 / GXY - 2 nXY / EX)),
    // and the block shears too, though nothing shears it.
    const double ex = 11000, ey = 900, nxy = 0.37, nxz = 0.47, nyz = 0.43, gxy = 700;
    const double c2 = 0.75, s2 = 0.25, sc = std::sqrt(c2 * s2), mixed = 1 / gxy - 2 * nxy / ex;
    double e[3][3] = {{10 / ey, 0, 0}, {0, -10 * nyz / ey, 0}, {0, 0, -10 * nxy / ex}};
    if (slant) {
        e[0][0] = 10 * (c2 * c2 / ex + s2 * s2 / ey + s2 * c2 * mixed);
        e[1][1] = 10 * (s2 * c2 * (1 / ex + 1 / ey - 1 / gxy) - nxy / ex * (c2 * c2 + s2 * s2));
        e[2][2] = -10 * (nxz / ex * c2 + nyz / ey * s2);
        e[0][1] = e[1][0] = 5 * sc * (2 * c2 / ex - 2 * s2 / ey - (c2 - s2) * mixed);
    }
    const ResultsSeries s = results();
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.back().grid;
    vtkDataArray *stress = g->GetPointData()->GetArray("STRESS"), *u = g->GetPointData()->GetArray("DISP");
    CHECK(stress && u);
    if (!stress || !u)
        return;
    // Between each node and the first: the strain times the way between, and, where
    // springs hold it, a turn about z found from the nodes themselves.
    const auto first = gf::test::point(g, 0);
    auto off = [&](vtkIdType p, int k) {
        const auto x = gf::test::point(g, p);
        double by = u->GetComponent(p, k) - u->GetComponent(0, k);
        for (int d = 0; d < 3; ++d)
            by -= e[k][d] * (x[d] - first[d]);
        return by;
    };
    double top = 0, bottom = 0, worst = 0, others = 0;
    for (vtkIdType p = 0; slant && p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        const double dx = x[0] - first[0], dy = x[1] - first[1];
        top += dx * off(p, 1) - dy * off(p, 0);
        bottom += dx * dx + dy * dy;
    }
    const double turn = slant ? top / bottom : 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        worst = std::max({worst, std::abs(off(p, 0) + turn * (x[1] - first[1])), std::abs(off(p, 1) - turn * (x[0] - first[0])), std::abs(off(p, 2))});
        others = std::max(others, std::abs(stress->GetComponent(p, 0) - 10));
        for (int k = 1; k < 6; ++k)
            others = std::max(others, std::abs(stress->GetComponent(p, k)));
    }
    CHECK(worst < 2e-6);    // of 0.1 mm, to the .frd's six digits
    CHECK(others < 10e-4);  // MPa
    if (worst >= 2e-6 || others >= 10e-4)
        std::printf("  (moved off by %.3g, stress by %.3g)\n", worst, others);
}

CASE(the_stress_is_told_in_the_materials_axes)
{
    const bool slant = QString(dir) == "box-by-direction-turned", ring = QString(dir) == "ring-by-direction";
    if (!slant && !ring && QString(dir) != "box-by-direction")
        return;
    // 10 MPa along x: with X 30 degrees off, 10 cos2 along X, 10 sin2 along Y, -10 sin cos of shear XY; with X
    // along z and Y along x, all of it along Y. In the ring X is z, Y out from the axis and Z round it: round,
    // 1.57 at the bore by hand and below that further out; out, -1 at the bore and 0 outside.
    ResultsSeries s = results();
    QFile f(job(".json"));
    QString error;
    const bool read = f.open(QIODevice::ReadOnly);
    gf::core::Setup setup = gf::core::readSetup(read ? QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject() : QJsonObject(), &error);
    CHECK(read && error.isEmpty() && !s.points.empty());
    if (s.points.empty())
        return;
    gf::calculix::addSets(s, gf::calculix::readInpSets(QString(GF_FIXTURES) + "/calculix/" + dir + "/mesh.inp"), "mesh.inp");
    vtkPointData *pd = s.points.back().grid->GetPointData();
    CHECK(gf::calculix::addMaterialStress(s, setup).isEmpty() && !pd->GetArray(gf::calculix::kMaterialStressName));  // nobody asked
    setup.steps.front().output << gf::core::kStressInMaterialAxes;
    CHECK(gf::calculix::addMaterialStress(s, setup).isEmpty());
    vtkDataArray *own = pd->GetArray(gf::calculix::kMaterialStressName);
    CHECK(own && own->GetNumberOfComponents() == 6);
    if (!own)
        return;
    double worst = 0, least = 1e9, most = -1e9, out = 0;
    for (vtkIdType p = 0; p < own->GetNumberOfTuples(); ++p) {
        double t[6];
        own->GetTuple(p, t);
        if (ring) {
            least = std::min(least, t[2]), most = std::max(most, t[2]), out = std::min(out, t[1]);
            worst = std::max(worst, std::abs(t[0] - pd->GetArray("STRESS")->GetComponent(p, 2)));
        } else {
            const double by[6] = {slant ? 7.5 : 0, slant ? 2.5 : 10, 0, slant ? -10 * std::sqrt(0.1875) : 0, 0, 0};
            for (int k = 0; k < 6; ++k)
                worst = std::max(worst, std::abs(t[k] - by[k]));
        }
    }
    CHECK(worst < 1e-3);
    CHECK(!ring || (most > 1.55 && most < 1.6 && least > 0 && out > -1.05 && out < -0.95));

    // Held against limits by hand: 7.5 along X, 2.5 along Y, 4.330 of shear. None given, none told.
    if (slant) {
        CHECK(gf::calculix::addLimitShares(s, setup).isEmpty() && !pd->GetArray(gf::calculix::kLimitShareName));
        gf::core::Setup held = setup;
        gf::core::Material *wood = nullptr;
        for (gf::core::Material &m : held.materials)
            if (m.name == held.assign.begin()->second)
                wood = &m;
        auto shareWith = [&](const std::map<QString, double> &limits, QString *said) {
            wood->limits = limits;
            *said = gf::calculix::addLimitShares(s, held).join("\n");
            double low = 1e9, high = -1e9;
            vtkDataArray *a = pd->GetArray(gf::calculix::kLimitShareName);
            for (vtkIdType p = 0; a && p < a->GetNumberOfTuples(); ++p)
                low = std::min(low, a->GetTuple1(p)), high = std::max(high, a->GetTuple1(p));
            return high - low < 1e-3 ? high : -1;
        };
        QString said;
        CHECK(std::abs(shareWith({{"X tension", 80}, {"Y tension", 5}, {"XY", 6}}, &said) - 4.3301 / 6) < 1e-3);
        CHECK(said.contains("Block comes to 0.722 of a limit of Wood: shear in XY, 4.33 of 6") && !said.contains("over") && said.contains("no limit is given: compression along X, compression along Y, tension along Z"));
        CHECK(std::abs(shareWith({{"X tension", 80}, {"Y tension", 2}, {"XY", 6}}, &said) - 1.25) < 1e-3);
        CHECK(said.contains("Block is over a limit of Wood, at 1.25 times it: tension along Y, 2.5 of 2"));
        wood->name = held.assign.begin()->second = "Mix 5%1";
        shareWith({{"Y tension", 2}}, &said);
        CHECK(said.contains("Block is over a limit of Mix 5%1, at 1.25 times it: tension along Y, 2.5 of 2, at ("));
        wood->name = held.assign.begin()->second = "Wood";
        // Pulled, so a compression's limit says nothing of it; one that is not reached at all.
        CHECK(std::abs(shareWith({{"X compression", 1}, {"X tension", 80}}, &said) - 7.5 / 80) < 1e-4);
        // A mode's stress has no size of its own.
        s.points.back().name = "20 Hz";
        pd->RemoveArray(gf::calculix::kLimitShareName);
        CHECK(gf::calculix::addLimitShares(s, held).join(" ").contains("limits is not looked at here") && !pd->GetArray(gf::calculix::kLimitShareName));
        s.points.back().name.clear();

        // Another material in some of it, turned the same: no share where the two meet, for the stress there is both's.
        gf::core::Material other = *wood;
        other.name = "Other", other.limits = {{"X tension", 10}};
        held.materials.push_back(other);
        held.orientations["Some"] = held.orientationOf(held.assign.begin()->first);
        held.assign = {{"Some", "Other"}, {"Rest", held.assign.begin()->second}};
        held.orientations["Rest"] = held.orientations["Some"];
        vtkUnstructuredGrid *g = s.points.back().grid;
        gf::core::NamedSet some{"Some", false, {}}, rest{"Rest", false, {}};
        std::vector<int> in(size_t(g->GetNumberOfPoints()), 0);
        for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
            (c % 2 ? some : rest).members.push_back(c);
            vtkNew<vtkIdList> ids;
            g->GetCellPoints(c, ids);
            for (vtkIdType k = 0; k < ids->GetNumberOfIds(); ++k)
                in[size_t(ids->GetId(k))] |= c % 2 ? 1 : 2;
        }
        const auto sets = s.sets;
        s.sets = {some, rest};
        gf::calculix::addMaterialStress(s, held);
        gf::calculix::addLimitShares(s, held);
        vtkDataArray *a = pd->GetArray(gf::calculix::kLimitShareName);
        bool each = a != nullptr;
        for (size_t p = 0; a && p < in.size(); ++p) {
            const double v = a->GetTuple1(vtkIdType(p));
            each = each && (in[p] == 3 ? std::isnan(v) : std::abs(v - (in[p] == 1 ? 0.75 : 7.5 / 80)) < 1e-3);
        }
        CHECK(each && std::count(in.begin(), in.end(), 3) > 0 && std::count(in.begin(), in.end(), 1) > 0 && std::count(in.begin(), in.end(), 2) > 0);
        s.sets = sets;
    }

    // Half of it another way: left out where the halves meet, and told.
    if (slant) {
        gf::core::Setup two = setup;
        two.assign["Half"] = "Wood";
        two.orientations["Half"] = gf::core::Orientation{{0, 0, 1}, {1, 0, 0}, {}};
        gf::core::NamedSet half{"Half", false, {}};
        vtkUnstructuredGrid *g = s.points.back().grid;
        std::vector<int> of(size_t(g->GetNumberOfPoints()), 0);
        for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
            const bool in = c % 2 == 0;
            if (in)
                half.members.push_back(c);
            vtkNew<vtkIdList> ids;
            g->GetCellPoints(c, ids);
            for (vtkIdType k = 0; k < ids->GetNumberOfIds(); ++k)
                of[size_t(ids->GetId(k))] |= in ? 1 : 2;
        }
        s.sets.push_back(half);
        // The set-up's groups come by name, Block before Half, so Half's stands in its elements.
        CHECK(gf::calculix::addMaterialStress(s, two).contains("averaged stress for both"));
        own = g->GetPointData()->GetArray(gf::calculix::kMaterialStressName);
        bool right = true;
        for (size_t p = 0; p < of.size(); ++p) {
            const double a = own->GetComponent(vtkIdType(p), 0);
            right = right && (of[p] == 3 ? std::isnan(a) : std::abs(a - (of[p] == 1 ? 0 : 7.5)) < 1e-3);
        }
        CHECK(right);
    }
}

CASE(a_ring_of_wood_round_its_pith_opens_as_lekhnitskii_says)
{
    if (QString(dir) != "ring-by-direction")
        return;
    // X along z, Y out from the axis, 1 MPa in the bore and no strain
    // along z. Lekhnitskii: out from the axis A r^(k-1) + B r^(-k-1), round it k times
    // the same with B's sign turned, k the root of the two compliances' ratio.
    const double srr = 1 / 900., stt = 1 / 500., szz = 1 / 11000., srt = -0.43 / 900, srz = -0.37 / 11000, stz = -0.47 / 11000;
    const double brr = srr - srz * srz / szz, btt = stt - stz * stz / szz, brt = srt - srz * stz / szz;
    const double k = std::sqrt(brr / btt), a = 10, b = 20;
    // Nothing at b: B = -A b^2k; -1 at a.
    const double A = -1 / (std::pow(a, k - 1) - std::pow(b, 2 * k) * std::pow(a, -k - 1)), B = -A * std::pow(b, 2 * k);
    const ResultsSeries s = results();
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.back().grid;
    vtkDataArray *stress = g->GetPointData()->GetArray("STRESS"), *u = g->GetPointData()->GetArray("DISP");
    CHECK(stress && u);
    if (!stress || !u)
        return;
    double moved = 0, most = 0, round = 0, along = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        const double r = std::hypot(x[0], x[1]), c = x[0] / r, n = x[1] / r;
        const double out = A * std::pow(r, k - 1) + B * std::pow(r, -k - 1), rnd = k * (A * std::pow(r, k - 1) - B * std::pow(r, -k - 1));
        const double by = r * (brt * out + btt * rnd);
        auto t = [&](int i) { return stress->GetComponent(p, i); };
        moved = std::max(moved, std::abs(u->GetComponent(p, 0) * c + u->GetComponent(p, 1) * n - by));
        most = std::max(most, by);
        round += std::pow(t(0) * n * n + t(1) * c * c - 2 * t(3) * n * c - rnd, 2);
        along += std::pow(t(2) + (srz * out + stz * rnd) / szz, 2);
    }
    const double n = double(g->GetNumberOfPoints());
    // On 432 elements: the movement within 0.2 % of the most (0.036 mm), the stresses
    // at the nodes, carried out from inside the elements, within 1 % of 1.57 and 2 % of 0.37 MPa.
    CHECK(most > 0.0359 && most < 0.0361 && moved < 0.002 * most);
    CHECK(std::sqrt(round / n) < 0.0157 && std::sqrt(along / n) < 0.0075);
    if (moved >= 0.002 * most)
        std::printf("  (moved off by %.3g of %.3g)\n", moved, most);
}

CASE(each_replacing_step_holds_its_own_load_alone)
{
    if (QString(dir) != "box-replace")
        return;
    // Pull: 126000 N on 600 mm2, 210 MPa. Press, replacing: -105 MPa of
    // pressure alone, 105 MPa (315 if the force stayed). Ease, replacing:
    // 31500 N alone, 52.5 MPa (157.5 if the pressure stayed). Each uniaxial,
    // so ux = s / E x and uy = -nu s / E y (E 210000, nu 0.3).
    const ResultsSeries s = results();
    CHECK(s.points.size() == 3);
    const double expected[3] = {210, 105, 52.5};
    for (size_t k = 0; k < std::min<size_t>(3, s.points.size()); ++k) {
        vtkUnstructuredGrid *g = s.points[k].grid;
        vtkDataArray *stress = g->GetPointData()->GetArray("STRESS"), *u = g->GetPointData()->GetArray("DISP");
        CHECK(stress && u);
        if (!stress || !u)
            return;
        const double e = expected[k] / 210000;
        double worstX = 0, others = 0, moved = 0;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            worstX = std::max(worstX, std::abs(stress->GetComponent(p, 0) - expected[k]));
            for (int c = 1; c < 6; ++c)
                others = std::max(others, std::abs(stress->GetComponent(p, c)));
            const auto x = gf::test::point(g, p);
            moved = std::max({moved, std::abs(u->GetComponent(p, 0) - e * x[0]),
                              std::abs(u->GetComponent(p, 1) + 0.3 * e * x[1]),
                              std::abs(u->GetComponent(p, 2) + 0.3 * e * x[2])});
        }
        // As the tension fixtures: the stress to 1e-4 of itself, the
        // movement to the .frd's six digits (5e-8 at 0.01 mm).
        CHECK(worstX < 1e-4 * expected[k] && others < 1e-3 && moved < 5e-8);
        if (!(worstX < 1e-4 * expected[k] && others < 1e-3 && moved < 5e-8))
            std::printf("  (step %zu: sxx off by %.3g, others %.3g, moved off by %.3g)\n", k + 1, worstX, others,
                        moved);
    }
}

CASE(the_blocks_in_contact_hold_as_two_lengths_and_a_spring_in_series)
{
    if (QString(dir) != "box-contact" && QString(dir) != "box-tied" && QString(dir) != "box-mortar")
        return;
    // 10 mm of steel, the contact, 10 mm more, pushed 0.021 mm (box-tied:
    // tied, and pulled): s = -+0.021 / (20 / 210000 + 1 / 210000) = -+210
    // MPa, uniaxial in each block. The contact gives by s / K = -+0.001 mm,
    // so the second block starts that much further on: ux = s / E x in
    // the first, s / E x + s / K in the second; uy = -nu s / E y, uz
    // likewise, in both.
    const bool pulled = QString(dir) == "box-tied";
    // Hard (box-mortar): no spring between the blocks, so s = -0.021 E / 20
    // = -220.5 MPa, and they meet without either going into the other.
    const bool hard = QString(dir) == "box-mortar";
    const ResultsSeries s = results();
    const InpSets sets = readInpSets(fixture("mesh.inp"));
    const InpSet *second = sets.find("Solid2", true);
    CHECK(s.points.size() == 1 && sets.ok() && second);
    if (s.points.empty() || !second)
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    vtkDataArray *stress = g->GetPointData()->GetArray("STRESS"), *u = g->GetPointData()->GetArray("DISP");
    vtkDataArray *ids = g->GetPointData()->GetArray("node id");
    CHECK(stress && u && ids);
    if (!stress || !u || !ids)
        return;
    const std::set<int> inSecond(second->ids.begin(), second->ids.end());
    const double sxx = hard ? -220.5 : pulled ? 210 : -210, e = sxx / 210000;
    const double gives = hard ? 0 : sxx / 210000;  // s / K, K = E here
    double worstX = 0, others = 0, moved = 0;
    int secondNodes = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        worstX = std::max(worstX, std::abs(stress->GetComponent(p, 0) - sxx));
        for (int c = 1; c < 6; ++c)
            others = std::max(others, std::abs(stress->GetComponent(p, c)));
        const bool two = inSecond.count(static_cast<int>(ids->GetTuple1(p))) > 0;
        secondNodes += two ? 1 : 0;
        const auto x = gf::test::point(g, p);
        moved = std::max({moved, std::abs(u->GetComponent(p, 0) - (e * x[0] + (two ? gives : 0))),
                          std::abs(u->GetComponent(p, 1) + 0.3 * e * x[1]),
                          std::abs(u->GetComponent(p, 2) + 0.3 * e * x[2])});
    }
    CHECK(secondNodes > 0 && secondNodes < g->GetNumberOfPoints());
    // The contact results, at the dependent side's nodes (Left contact,
    // Face2) and nowhere else: the pressure -s, the gap s / K (ccx's COPEN
    // is negative where the faces have gone into each other; tied and
    // pulled, they open, and the pressure is a pull). Read as the
    // .frd's CONTACT block, and as CPRESS and COPEN on their own.
    const InpSet *dependent = sets.find("Left_contact", true);
    vtkDataArray *pressure = g->GetPointData()->GetArray("CPRESS"), *gap = g->GetPointData()->GetArray("COPEN");
    vtkDataArray *contact = g->GetPointData()->GetArray("CONTACT");
    CHECK(dependent && pressure && gap && contact && contact->GetNumberOfComponents() == 6);
    if (dependent && pressure && gap) {
        const std::set<int> onDependent(dependent->ids.begin(), dependent->ids.end());
        double offPressure = 0, offGap = 0;
        int pressed = 0;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            const bool on = onDependent.count(static_cast<int>(ids->GetTuple1(p))) > 0;
            pressed += on ? 1 : 0;
            offPressure = std::max(offPressure, std::abs(pressure->GetTuple1(p) - (on ? -sxx : 0)));
            offGap = std::max(offGap, std::abs(gap->GetTuple1(p) - (on ? gives : 0)));
        }
        CHECK(pressed == 21 && offPressure < 1e-4 * 210 && offGap < 5e-9);
        if (!(offPressure < 1e-4 * 210 && offGap < 5e-9))
            std::printf("  (contact pressure off by %.3g, gap by %.3g)\n", offPressure, offGap);
    }
    // As the tension fixtures: the stress to 1e-4 of itself, the movement
    // to the .frd's six digits (5e-8 at 0.01 mm).
    CHECK(worstX < 1e-4 * 210 && others < 1e-3 && moved < 5e-8);
    if (!(worstX < 1e-4 * 210 && others < 1e-3 && moved < 5e-8))
        std::printf("  (sxx off by %.3g, others %.3g, moved off by %.3g)\n", worstX, others, moved);
}

CASE(the_column_buckles_as_euler_says)
{
    if (QString(dir) != "column-buckle")
        return;
    // A cantilever: P = pi^2 E I / (4 L^2) = 10794.88 N for 1 N on top
    // (E 210000, I = 10^4 / 12, L 200), in both directions of the square
    // section; the second mode 9 P by Euler, 95797.7 with the column's
    // shear taken in (Timoshenko, Cowper's k = 10 (1 + nu) / (12 + 11 nu)),
    // 1.4 % less. The 5 mm mesh is 0.17 % above Euler and comes down to
    // 0.05 % at 2 mm (README).
    const FrdFile frd = readFrd(job(".frd"));
    CHECK(frd.ok());
    std::vector<double> factors;
    for (const FrdDataset &d : frd.datasets)
        if (d.name == "DISP") {
            CHECK(d.analysisType == 4);  // ccx's buckling (frdheader.c)
            factors.push_back(d.value);
        }
    CHECK(factors.size() == 4);
    if (factors.size() != 4)
        return;
    const double pi = 3.14159265358979323846, E = 210000, I = 1e4 / 12, L = 200, nu = 0.3;
    const double euler = pi * pi * E * I / (4 * L * L);
    const double kGA = 10 * (1 + nu) / (12 + 11 * nu) * E / (2 * (1 + nu)) * 100;
    const double second = 9 * euler / (1 + 9 * euler / kGA);
    CHECK(factors[0] == 0);  // the static solution under the load
    CHECK(std::abs(factors[1] / euler - 1) < 0.0025);
    CHECK(std::abs(factors[2] / factors[1] - 1) < 1e-4);
    CHECK(std::abs(factors[3] / second - 1) < 0.0025);
    CHECK(factors[3] < 0.99 * 9 * euler);  // Euler alone is 1.4 % off here
    if (!(std::abs(factors[1] / euler - 1) < 0.0025 && std::abs(factors[3] / second - 1) < 0.0025))
        std::printf("  (factors %.7g %.7g %.7g; Euler %.7g, second with shear %.7g)\n", factors[1], factors[2],
                    factors[3], euler, second);
    // Each mode's shape along the column's corner edge: none at the base,
    // 1 - cos(pi z / 2L) for the first (0.2929 of the top's at half
    // height), 1 - cos(3 pi z / 2L) for the third (1.707), sideways.
    const ResultsSeries s = results();
    CHECK(s.points.size() == 4);
    if (s.points.size() != 4)
        return;
    // Each time point named for what it is (the .frd's ICTYPE 4).
    CHECK(s.points[0].name == "static, under the buckling load");
    CHECK(s.points[1].name == "buckling mode 1, factor 10813.54");
    CHECK(s.points[3].name == "buckling mode 3, factor 95786.14");
    vtkUnstructuredGrid *g = s.points[1].grid;
    vtkIdType base = -1, middle = -1, top = -1;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        if (std::abs(x[0]) > 1e-9 || std::abs(x[1]) > 1e-9)
            continue;
        base = std::abs(x[2]) < 1e-9 ? p : base;
        middle = std::abs(x[2] - 100) < 1e-9 ? p : middle;
        top = std::abs(x[2] - 200) < 1e-9 ? p : top;
    }
    CHECK(base >= 0 && middle >= 0 && top >= 0);
    if (base < 0 || middle < 0 || top < 0)
        return;
    for (const auto &[k, expected] : {std::pair{1, 1 - std::cos(pi / 4)}, std::pair{3, 1 - std::cos(3 * pi / 4)}}) {
        vtkDataArray *u = s.points[size_t(k)].grid->GetPointData()->GetArray("DISP");
        CHECK(u);
        if (!u)
            return;
        auto sideways = [&](vtkIdType p) { return std::hypot(u->GetComponent(p, 0), u->GetComponent(p, 1)); };
        CHECK(sideways(base) == 0 && sideways(top) > 0);
        const double ratio = sideways(middle) / sideways(top);
        CHECK(std::abs(ratio / expected - 1) < 0.01);
        if (!(std::abs(ratio / expected - 1) < 0.01))
            std::printf("  (mode %d: half height %.4g of the top, by hand %.4g)\n", k, ratio, expected);
    }
}

CASE(a_column_of_wood_across_its_length_gives_way_first_where_it_shears_most)
{
    if (QString(dir) != "column-by-direction")
        return;
    // X along x, Y along y, so Z up the column: E 500 both ways, 25.702 N by Euler; and
    // it bends toward y by the shear YZ, 35 MPa, toward x by XZ, 650. A beam with its shear taken
    // in (k = 5/6, solved on 300 pieces) gives way at 25.478 N toward y, then at 25.690 toward x.
    const FrdFile frd = readFrd(job(".frd"));
    const ResultsSeries s = results();
    CHECK(frd.ok() && frd.datasets.size() > 0 && s.points.size() == 4);
    if (s.points.size() != 4)
        return;
    std::vector<double> factors;
    for (const FrdDataset &d : frd.datasets)
        if (d.name == "DISP")
            factors.push_back(d.value);
    CHECK(factors.size() == 4 && std::abs(factors[1] / 25.478 - 1) < 0.0015 && std::abs(factors[2] / 25.690 - 1) < 0.0015);
    for (const int k : {1, 2}) {
        vtkUnstructuredGrid *g = s.points[size_t(k)].grid;
        vtkDataArray *u = g->GetPointData()->GetArray("DISP");
        CHECK(u);
        double most[2] = {0, 0};
        for (vtkIdType p = 0; u && p < g->GetNumberOfPoints(); ++p)
            for (int c : {0, 1})
                most[c] = std::max(most[c], std::abs(u->GetComponent(p, c)));
        CHECK(k == 1 ? most[1] > 20 * most[0] : most[0] > 20 * most[1]);
    }
}

CASE(the_column_rings_as_the_beam_formula_says)
{
    if (QString(dir) != "column-frequency")
        return;
    // A cantilever: f = b^2 / (2 pi) sqrt(E I / (rho A L^4)), b = 1.875104
    // for the first bending mode: 208.879 Hz (E 210000, rho 7.85e-9,
    // 10 x 10 x 200 mm), the same about both axes of the square section.
    // The second, b = 4.694091, is 1309.02 Hz by the formula, which leaves
    // out the column's shear and its sections' turning, so ccx is below.
    const ResultsSeries s = results();
    CHECK(s.points.size() == 6);
    if (s.points.size() != 6)
        return;
    const double pi = 3.14159265358979323846, E = 210000, I = 1e4 / 12, A = 100, L = 200, rho = 7.85e-9;
    auto beam = [&](double b) { return b * b / (2 * pi) * std::sqrt(E * I / (rho * A * L * L * L * L)); };
    const double first = beam(1.875104), second = beam(4.694091);
    CHECK(std::abs(s.points[0].time / first - 1) < 0.0025);
    CHECK(std::abs(s.points[1].time / s.points[0].time - 1) < 1e-4);
    CHECK(s.points[2].time < second && s.points[2].time > 0.985 * second);
    CHECK(s.points[0].name == "mode 1, 209.2576 Hz");
    CHECK(s.points[5].name == "mode 6, 3569.305 Hz");
}

// Heat along the column, 50 W/(m K), its base at 393.15 K (120 C) and a
// film of 1 mW/(mm2 K) to 293.15 K on its top: the bar and the film in
// series, q = 100 / (200 / 50 + 1 / 1) = 20 mW/mm2, so the top at 313.15 K
// (40 C), a straight line between, and 2000 mW in at the base.
CASE(the_heat_along_the_column_is_as_by_hand)
{
    if (QString(dir) != "column-heat")
        return;
    const ResultsSeries s = results();
    CHECK(s.points.size() == 1);
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    vtkDataArray *t = g->GetPointData()->GetArray("NDTEMP"), *q = g->GetPointData()->GetArray("FLUX"),
                 *in = g->GetPointData()->GetArray("RFL");
    CHECK(t && q && in);
    if (!t || !q || !in)
        return;
    double worstT = 0, worstQ = 0, base = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        worstT = std::max(worstT, std::abs(t->GetTuple1(p) - (393.15 - 0.4 * x[2])));
        worstQ = std::max({worstQ, std::abs(q->GetComponent(p, 0)), std::abs(q->GetComponent(p, 1)),
                           std::abs(q->GetComponent(p, 2) - 20)});
        if (std::abs(x[2]) < 1e-9)
            base += in->GetTuple1(p);
    }
    std::printf("  (temperature off by %.2g K, flux by %.2g, %.6g mW in)\n", worstT, worstQ, base);
    CHECK(worstT < 1e-3 && worstQ < 1e-3 && std::abs(base - 2000) < 0.1);
}

// 100 K hotter throughout, its ends held apart, its sides free: the stress
// along it -E alpha dT = -252 MPa everywhere and nothing else, its sides
// out by (1 + nu) alpha dT, 0.0156 mm at 10.
CASE(a_hot_column_between_walls_is_pressed_as_by_hand)
{
    if (QString(dir) != "column-thermal-stress")
        return;
    const ResultsSeries s = results();
    CHECK(s.points.size() == 1);
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    vtkDataArray *u = g->GetPointData()->GetArray("DISP"), *stress = g->GetPointData()->GetArray("STRESS");
    CHECK(u && stress);
    if (!u || !stress)
        return;
    double along = 0, other = 0, moved = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        for (int k = 0; k < 6; ++k)
            (k == 2 ? along : other) =
                std::max(k == 2 ? along : other, std::abs(stress->GetComponent(p, k) + (k == 2 ? 252 : 0)));
        moved = std::max({moved, std::abs(u->GetComponent(p, 0) - 0.00156 * x[0]),
                          std::abs(u->GetComponent(p, 1) - 0.00156 * x[1]), std::abs(u->GetComponent(p, 2))});
    }
    std::printf("  (stress along off by %.2g MPa, others %.2g, moved off by %.2g mm)\n", along, other, moved);
    CHECK(along < 252e-4 && other < 1e-3 && moved < 1e-7);
}

// A column at 293.15 K, its base at 393.15 from the first moment on, the rest
// insulated: at x from the base, after t,
// 100 (1 - sum 4 / ((2n+1) pi) sin(b x) exp(-b^2 a t)), b = (2n+1) pi / 2 / L,
// a = k / (rho c) = 50 / (7.85e-9 x 4.6e8) = 13.85 mm2/s.
double warmed(double x, double t)
{
    const double pi = 3.14159265358979323846, L = 200, a = 50 / (7.85e-9 * 4.6e8);
    double left = 0;
    for (int n = 0; n < 200; ++n) {
        const double b = (2 * n + 1) * pi / 2 / L;
        left += 4 / ((2 * n + 1) * pi) * std::sin(b * x) * std::exp(-b * b * a * t);
    }
    return 100 * (1 - left);
}

// The average of it along the column.
double warmedOnAverage(double t)
{
    double sum = 0;
    for (int k = 0; k < 2000; ++k)
        sum += warmed((k + 0.5) * 0.1, t) / 2000;
    return sum;
}

CASE(the_column_warms_as_the_series_says)
{
    if (!QString(dir).startsWith("column-warming"))
        return;
    const ResultsSeries s = results();
    CHECK(s.points.size() == 4);
    double worst = 0;
    for (size_t k = 0; k < s.points.size(); ++k) {
        CHECK(std::abs(s.points[k].time - 500 * double(k + 1)) < 1e-6);
        vtkUnstructuredGrid *g = s.points[k].grid;
        vtkDataArray *t = g->GetPointData()->GetArray("NDTEMP");
        CHECK(t);
        for (vtkIdType p = 0; t && p < g->GetNumberOfPoints(); ++p)
            worst = std::max(worst, std::abs(t->GetTuple1(p) - 293.15 - warmed(gf::test::point(g, p)[2], s.points[k].time)));
    }
    std::printf("  (off by %.2g K of 100)\n", worst);
    CHECK(worst < 0.5);  // steps of 20 s, true to the first order in them
}

// Its base by a table, 100 K in 2000 s and even: at x after t the rise is
// r t - sum 4 r / ((2n+1) pi b^2 a) sin(b x) (1 - exp(-b^2 a t)), r = 0.05 K/s.
CASE(a_base_warmed_by_a_table_is_followed_up_the_column)
{
    if (QString(dir) != "column-ramped")
        return;
    const double pi = 3.14159265358979323846, L = 200, a = 50 / (7.85e-9 * 4.6e8), r = 0.05;
    const ResultsSeries s = results();
    CHECK(s.points.size() == 4);
    double worst = 0;
    for (const gf::core::TimePoint &point : s.points) {
        vtkDataArray *t = point.grid->GetPointData()->GetArray("NDTEMP");
        for (vtkIdType p = 0; t && p < point.grid->GetNumberOfPoints(); ++p) {
            double rise = r * point.time;
            for (int n = 0; n < 100; ++n) {
                const double b = (2 * n + 1) * pi / 2 / L, slow = b * b * a;
                rise -= 4 * r / ((2 * n + 1) * pi * slow) * std::sin(b * gf::test::point(point.grid, p)[2])
                        * (1 - std::exp(-slow * point.time));
            }
            worst = std::max(worst, std::abs(t->GetTuple1(p) - 293.15 - rise));
        }
    }
    std::printf("  (off by %.2g K)\n", worst);
    CHECK(worst > 0 && worst < 0.3);
}

// Settled with 0.05 mW/mm3 made in it and its base held at 293.15 K, 20 K hotter
// at its top; then the heat stops: at x after t the rise is
// sum 2 q / (k L b^3) sin(b x) exp(-b^2 a t). ccx's time has the steady state's
// 2000 s before it.
CASE(a_column_cools_from_its_steady_state)
{
    if (QString(dir) != "column-cooling")
        return;
    const double pi = 3.14159265358979323846, L = 200, a = 50 / (7.85e-9 * 4.6e8);
    const ResultsSeries s = results();
    CHECK(s.points.size() == 4);  // the steady state itself is not kept
    double worst = 0;
    for (size_t k = 0; k < s.points.size(); ++k) {
        const double t = s.points[k].time - 2000;
        CHECK(std::abs(t - 500 * double(k + 1)) < 1e-6);
        vtkDataArray *temperature = s.points[k].grid->GetPointData()->GetArray("NDTEMP");
        for (vtkIdType p = 0; temperature && p < temperature->GetNumberOfTuples(); ++p) {
            double rise = 0;
            for (int n = 0; n < 50; ++n) {
                const double b = (2 * n + 1) * pi / 2 / L;
                rise += 2 * 0.05 / (50 * L * b * b * b) * std::sin(b * gf::test::point(s.points[k].grid, p)[2]) * std::exp(-b * b * a * t);
            }
            worst = std::max(worst, std::abs(temperature->GetTuple1(p) - 293.15 - rise));
        }
    }
    std::printf("  (off by %.2g K of 20)\n", worst);
    CHECK(worst > 0 && worst < 0.1);
}

// From its steady state with nothing changing after, though its loads are
// tables: 120 degrees C at its base and 40 at its top by the film, 5000 N down
// on it. Its top moves up 1.2e-5 x 60 x 200 and down 5000 x 200 / (210000 x 100),
// 0.09638 mm, and stays there. ccx refused such a step over time (its
// energies not asked for in the first), which only a solve could show.
CASE(what_has_settled_stays_as_it_is)
{
    if (QString(dir) != "column-settled")
        return;
    const ResultsSeries s = results();
    CHECK(s.points.size() == 4);
    for (const gf::core::TimePoint &point : s.points) {
        vtkDataArray *t = point.grid->GetPointData()->GetArray("NDTEMP"), *u = point.grid->GetPointData()->GetArray("DISP");
        CHECK(t && u);
        double off = 0, up = 0;
        int top = 0;
        for (vtkIdType p = 0; t && u && p < point.grid->GetNumberOfPoints(); ++p) {
            const double z = gf::test::point(point.grid, p)[2];
            off = std::max(off, std::abs(t->GetTuple1(p) - (393.15 - 0.4 * z)));
            if (std::abs(z - 200) < 1e-6)
                up += u->GetComponent(p, 2), ++top;
        }
        std::printf("  (%g s: %.2g K off, its top up by %.5f mm)\n", point.time - 2000, off, up / top);
        CHECK(off < 0.02 && std::abs(up / top - 0.09638) < 5e-4);
    }
}

// 1 mW/mm3 made in it, all of it radiated from its top: 200 mW/mm2 there, so
// 0.8 sigma (T^4 - 293.15^4) = 200, and z below it 1 / (2 x 50) (200^2 - z^2) more.
// ccx found 5883 K for the top's 1450 from a cold start.
CASE(a_column_radiates_all_the_heat_made_in_it)
{
    if (QString(dir) != "column-radiating")
        return;
    const double top = std::pow(200 / (0.8 * 5.670374419e-11) + std::pow(293.15, 4), 0.25);
    const ResultsSeries s = results();
    vtkDataArray *t = s.points.back().grid->GetPointData()->GetArray("NDTEMP");
    CHECK(t);
    double off = 0;
    std::vector<double> found;
    for (vtkIdType p = 0; t && p < t->GetNumberOfTuples(); ++p) {
        const double z = gf::test::point(s.points.back().grid, p)[2];
        off = std::max(off, std::abs(t->GetTuple1(p) - top - (200 * 200 - z * z) / 100));
        found.push_back(t->GetTuple1(p));
    }
    // And ours, by the temperatures found: as much out as in.
    QString error;
    QFile f(job(".json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const gf::core::Setup setup = gf::core::readSetup(QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject(), &error);
    const ResultsSeries mesh = meshToday(&error);
    CHECK(error.isEmpty() && !setup.steps.empty() && !mesh.points.empty()
          && mesh.points.front().grid->GetNumberOfPoints() == vtkIdType(found.size()));
    if (setup.steps.empty() || mesh.points.empty())
        return;
    const std::vector<double> in = gf::calculix::heatAtNodes(setup, setup.steps[0], mesh, found);
    const double left = std::accumulate(in.begin(), in.end(), 0.0);
    std::printf("  (off by %.2g K of %.6g, %.2g mW of 20000 left over)\n", off, top, left);
    CHECK(off < 0.02 && std::abs(left) < 2);
}

// Of one temperature throughout (it conducts so well), 1000 K at first, facing
// what is all but absolute zero: 1/T^3 = 1/1000^3 + 3 x 0.8 sigma A t / (rho c V).
CASE(a_glowing_column_dims_as_the_cube_says)
{
    if (QString(dir) != "column-dimming")
        return;
    const ResultsSeries s = results();
    CHECK(s.points.size() == 4);
    for (const gf::core::TimePoint &point : s.points) {
        const double rate = 3 * 0.8 * 5.670374419e-11 * 100 / (7.85e-9 * 4.6e8 * 20000);
        const double exact = std::pow(1e-9 + rate * point.time, -1.0 / 3);
        const double found = point.grid->GetPointData()->GetArray("NDTEMP")->GetRange(0)[1];
        std::printf("  (%g s: %.6g K, by hand %.6g)\n", point.time, found, exact);
        CHECK(std::abs(found - exact) < 0.3);
    }
}

// 1000 K to 300 K with a conductivity of 60 at 300 K falling evenly to 25 at
// 1000: what is the same all along is k dT/dz, so with r = T - 300,
// 60 r - 0.025 r^2 = 29750 (1 - z / 200).
CASE(a_conductivity_by_temperature_bends_the_profile)
{
    if (QString(dir) != "column-heat-table")
        return;
    const ResultsSeries s = results();
    vtkDataArray *t = s.points.back().grid->GetPointData()->GetArray("NDTEMP");
    double off = 0;
    for (vtkIdType p = 0; t && p < t->GetNumberOfTuples(); ++p) {
        const double c = 29750 * (1 - gf::test::point(s.points.back().grid, p)[2] / 200);
        off = std::max(off, std::abs(t->GetTuple1(p) - 300 - (60 - std::sqrt(3600 - 0.1 * c)) / 0.05));
    }
    std::printf("  (off by %.2g K of 700)\n", off);
    CHECK(t && off < 0.2);
}

// 593.15 K throughout, from 273.15, its ends held apart: 165000 MPa there, and
// an expansion of 1.5e-5 x 300 up from 20 degrees C and 1.2e-5 x 20 below it.
CASE(stiffness_and_expansion_by_temperature_give_the_hand_answer)
{
    if (QString(dir) != "column-stress-table")
        return;
    const ResultsSeries s = results();
    vtkDataArray *stress = s.points.back().grid->GetPointData()->GetArray("STRESS");
    CHECK(stress);
    double off = 0;
    for (vtkIdType p = 0; stress && p < stress->GetNumberOfTuples(); ++p)
        off = std::max(off, std::abs(stress->GetComponent(p, 2) + 165000 * (1.5e-5 * 300 + 1.2e-5 * 20)));
    std::printf("  (off by %.2g MPa of 782.1)\n", off);
    CHECK(off < 0.01);
}

// A power made evenly in it, none leaving: up to 5000 mW at 500 s and back to 0
// at 1000, 2.5e6 mJ in all, over rho c V = 72.22 J/K.
CASE(a_power_that_comes_and_goes_leaves_its_heat_behind)
{
    if (QString(dir) != "column-pulsed")
        return;
    const ResultsSeries s = results();
    CHECK(s.points.size() == 4);
    const double all = 2.5e6 / (7.85e-9 * 4.6e8 * 20000);
    for (size_t k = 0; k < s.points.size(); ++k) {
        vtkDataArray *t = s.points[k].grid->GetPointData()->GetArray("NDTEMP");
        CHECK(t && std::abs(t->GetRange(0)[0] - 293.15 - (k == 0 ? all / 2 : all)) < (k == 0 ? 0.7 : 0.05)
              && t->GetRange(0)[1] - t->GetRange(0)[0] < 0.01);
    }
}

// Its ends held apart, its sides free, unevenly warm: the push on each wall is
// E A alpha times the average rise, exactly (Betti: against an even pull along
// it), whatever the temperatures are along it.
CASE(a_warming_column_pushes_its_walls_by_its_average_rise)
{
    if (QString(dir) != "column-warming-stress")
        return;
    const ResultsSeries s = results();
    const InpSets sets = readInpSets(fixture("mesh.inp"));
    const InpSet *base = sets.find("Base", true);
    CHECK(s.points.size() == 4 && base);
    if (!base)
        return;
    QFile f(job(".json"));
    CHECK(f.open(QIODevice::ReadOnly));
    QString error;
    const gf::core::Setup setup =
        gf::core::readSetup(QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject(), &error);
    ResultsSeries named = s;
    gf::calculix::addSets(named, sets, "mesh.inp");
    const gf::core::TimeTable table = gf::calculix::heatOverTime(named, setup, named);
    const qsizetype average = table.heads.indexOf("average K"), stress = table.heads.indexOf("largest von Mises stress MPa");
    CHECK(table.rows() == 4 && average > 0 && stress > 0 && table.heads.contains("heat in at Base mW"));
    if (average < 0 || table.rows() != 4)
        return;
    CHECK(gf::calculix::heatBeyondItsBounds(table, setup).isEmpty());
    const std::set<int> held(base->ids.begin(), base->ids.end());
    double worst = 0, off = 0;
    for (size_t k = 0; k < s.points.size(); ++k) {
        vtkPointData *pd = s.points[k].grid->GetPointData();
        vtkDataArray *force = pd->GetArray("FORC"), *ids = pd->GetArray("node id");
        double push = 0;
        for (vtkIdType p = 0; p < ids->GetNumberOfTuples(); ++p)
            if (held.count(int(ids->GetTuple1(p))))
                push += force->GetComponent(p, 2);
        const double rise = table.columns[size_t(average)][k] - 293.15;
        worst = std::max(worst, std::abs(push / (210000 * 100 * 1.2e-5 * rise) - 1));
        off = std::max(off, std::abs(rise - warmedOnAverage(s.points[k].time)));
    }
    std::printf("  (the push off by %.2g of itself, the average rise by %.2g K)\n", worst, off);
    CHECK(worst < 1e-4 && off < 0.4);
}

// What cannot be is said: colder than all that is about, from too coarse a
// mesh for the change.
CASE(a_part_colder_than_all_about_it_is_told)
{
    if (QString(dir) != "column-warming")
        return;
    gf::core::Setup setup;
    gf::core::AnalysisStep step;
    step.kind = "heat";
    step.startTemperature = 293.15;
    gf::core::Load l;
    l.kind = gf::core::Load::Kind::Temperature;
    l.temperature = 393.15;
    step.loads = {l};
    setup.steps = {step};
    gf::core::TimeTable t{{"time s", "hottest K", "coldest K"}, {{1, 2}, {393.15, 393.15}, {279.15, 292.5}}};
    CHECK(gf::calculix::heatBeyondItsBounds(t, setup).startsWith("at 1 s it is 14 K colder than anything"));
    t.columns[2] = {292.5, 293.15};  // under a hundredth of the 100 between them
    CHECK(gf::calculix::heatBeyondItsBounds(t, setup).isEmpty());
    t.columns[1] = {396, 393.15};
    CHECK(gf::calculix::heatBeyondItsBounds(t, setup).contains("hotter"));
    l.kind = gf::core::Load::Kind::HeatSource;  // heat made in it: hotter is no wonder
    l.heat = 1;
    setup.steps[0].loads.push_back(l);
    CHECK(gf::calculix::heatBeyondItsBounds(t, setup).isEmpty());
}

CASE(a_preload_takes_its_share_of_the_buckling_load)
{
    if (QString(dir) != "column-preload")
        return;
    // Linear buckling: what buckles the column is the preload and the
    // factor times the step's own load together, so with 5000 N on it
    // first the factors for 1 N fall by 5000 from column-buckle's, on the
    // same mesh. ccx's are 1.2e-4 (first mode) and 3.1e-4 (third) of the
    // factor below that, not explained yet (README); held to 5e-4.
    QString error;
    const ResultsSeries plain = toSeries(readFrd(QString(GF_FIXTURES) + "/calculix/column-buckle/buckle.frd"),
                                         "buckle.frd", &error);
    const ResultsSeries s = results();
    CHECK(plain.points.size() == 4 && s.points.size() == 5);
    if (plain.points.size() != 4 || s.points.size() != 5)
        return;
    CHECK(s.points[0].name.isEmpty());  // the static step's increment
    CHECK(s.points[1].name == "static, under the buckling load");
    for (int k = 1; k <= 3; ++k) {
        const double expected = plain.points[size_t(k)].time - 5000, got = s.points[size_t(k + 1)].time;
        CHECK(std::abs(got - expected) < 5e-4 * plain.points[size_t(k)].time);
        if (!(std::abs(got - expected) < 5e-4 * plain.points[size_t(k)].time))
            std::printf("  (mode %d: %.7g, by hand %.7g)\n", k, got, expected);
    }
    CHECK(s.points[2].name == "buckling mode 1, factor 5812.243");
}

CASE(the_reaction_on_the_held_face_is_the_hand_answer)
{
    if (QString(dir) == "box-plastic" || QString(dir) == "column-buckle" || QString(dir) == "column-by-direction" || QString(dir) == "column-preload"
        || QString(dir) == "column-frequency" || QString(dir) == "column-heat"
        || QString(dir).startsWith("column-warming") || QString(dir) == "column-ramped" || QString(dir).endsWith("-table") || QString(dir) == "column-cooling" || QString(dir) == "column-radiating" || QString(dir) == "column-dimming" || QString(dir) == "column-settled" || QString(dir) == "column-pulsed")
        return;  // the plastic box's follows from its stress, checked above; buckling has none
    const ResultsSeries s = results();
    const InpSets sets = readInpSets(fixture("mesh.inp"));
    const InpSet *face2 = sets.find(now->held, true);
    CHECK(sets.ok() && face2);
    if (s.points.empty() || !face2)
        return;
    vtkUnstructuredGrid *g = s.points.back().grid;
    vtkDataArray *force = g->GetPointData()->GetArray("FORC");
    vtkDataArray *ids = g->GetPointData()->GetArray("node id");
    CHECK(force && ids);
    if (!force || !ids)
        return;
    std::vector<bool> on(static_cast<size_t>(ids->GetRange()[1]) + 1, false);
    for (int id : face2->ids)
        if (id >= 0 && static_cast<size_t>(id) < on.size())
            on[id] = true;
    double fx = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p)
        if (on[static_cast<size_t>(ids->GetTuple1(p))])
            fx += force->GetComponent(p, now->dof);
    if (QString(dir) == "box-gravity") {
        // ccx's FORC sums to zero over the model: at a held node it is the
        // reaction less the load put on that node itself. Gravity puts a
        // load on the held top face's nodes too, so it is added back: a
        // 10-node tetrahedron's consistent share of its weight W is -W/20
        // at each corner and W/5 at each middle node (downward, -z).
        const double rhoG = 7.9e-9 * 9810;
        for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
            vtkIdType n;
            const vtkIdType *pts;
            g->GetCellPoints(c, n, pts);
            const auto a = gf::test::point(g, pts[0]), b = gf::test::point(g, pts[1]),
                       d = gf::test::point(g, pts[2]), e = gf::test::point(g, pts[3]);
            const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {d[0] - a[0], d[1] - a[1], d[2] - a[2]},
                         w[3] = {e[0] - a[0], e[1] - a[1], e[2] - a[2]};
            const double volume = std::abs(u[0] * (v[1] * w[2] - v[2] * w[1]) - u[1] * (v[0] * w[2] - v[2] * w[0])
                                           + u[2] * (v[0] * w[1] - v[1] * w[0]))
                                  / 6;
            for (vtkIdType k = 0; k < n; ++k)
                if (on[static_cast<size_t>(ids->GetTuple1(pts[k]))])
                    fx -= (k < 4 ? rhoG * volume / 20 : -rhoG * volume / 5);  // the node's load is +W/20 or -W/5 in z
        }
    }
    // The .frd keeps six digits of each node's share.
    const double allowed = now->reaction == 0 ? 1e-3 : (now->curved ? 1e-3 : 1e-4) * std::abs(now->reaction);
    CHECK(std::abs(fx - now->reaction) < allowed);
    if (std::abs(fx - now->reaction) >= allowed)
        std::printf("  (%s: reaction %.9g, expected %.9g)\n", dir, fx, now->reaction);
}

// Where two files part beyond a number's last digits, and how often, so that a
// machine that meshes differently says how.
void sayWhereTheyPart(const char *what, const QStringList &today, const QStringList &kept)
{
    qsizetype lines = 0;
    for (qsizetype i = 1; i < std::min(today.size(), kept.size()); ++i)
        if (!gf::test::sameFileBody({"", today[i]}, {"", kept[i]}) && ++lines <= 3)
            std::printf("  the %s's line %lld differs:\n    today: %s\n    kept:  %s\n", what, static_cast<long long>(i + 1), qPrintable(today[i]), qPrintable(kept[i]));
    if (lines || today.size() != kept.size())
        std::printf("  %s, the %s: %lld lines differ of %lld, kept %lld\n", dir, what, static_cast<long long>(lines), static_cast<long long>(today.size()), static_cast<long long>(kept.size()));
}

CASE(the_committed_mesh_is_what_gridforge_writes_today)
{
    // mesh.inp is GridForge's own output, kept because ccx solved it. The
    // same geometry and recipe must still give it, line for line, all but
    // the first (the build that wrote it).
    // A round part's nodes are smoothed along its faces, by sines and roots that differ in their last
    // digits from one computer's library to the next: on Windows the ring's lie 5e-9 mm off, and some are
    // numbered otherwise (2026-12-30). There it is as many nodes and elements, filling the same part.
    QString error;
    ResultsSeries mesh = meshToday(&error);
    CHECK(error.isEmpty());
#ifdef __linux__
    const bool toTheLine = true;
#else
    const bool toTheLine = !now->curved;
#endif
    if (!toTheLine) {
        CHECK(!mesh.points.empty());
        if (mesh.points.empty())
            return;
        vtkUnstructuredGrid *g = mesh.points.front().grid;
        CHECK(g->GetNumberOfCells() == now->cells && g->GetNumberOfPoints() == now->nodes);
        CHECK(std::abs(gf::test::enclosedVolume(g) - now->volume) < 3e-4 * now->volume);
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            const auto a = gf::test::point(g, p);
            const double off = std::hypot(a[0], a[1]);
            CHECK(off > 10 - 1e-6 && off < 20 + 1e-6);  // the quarter ring's bore and outside
        }
        return;
    }
    if (now->fromSetup) {
        // Here the deck is GridForge's too, from the set-up beside it.
        QFile f(job(".json"));
        CHECK(f.open(QIODevice::ReadOnly));
        gf::core::Setup setup =
            gf::core::readSetup(QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject(), &error);
        CHECK(error.isEmpty() && gf::core::fillFromCards(setup, fixture(""), &error));
        CHECK(error.isEmpty() && gf::mesh::addGroupSets(mesh, setup, &error));
        const QStringList deck = analysisInp(setup, mesh, "mesh.inp", &error).split('\n'),
                          keptDeck = fileLines(job(".inp"));
        CHECK(gf::test::sameFileBody(deck, keptDeck));
        sayWhereTheyPart("deck", deck, keptDeck);
    }
    QStringList today = meshInp(mesh, &error).split('\n'), kept = fileLines(fixture("mesh.inp"));
    // The Netgen that meshed it is named; a newer pin that gives the same
    // mesh is said, not failed: the fixture keeps the name of the one that
    // made what ccx solved (tenet 10), and the nodes and elements below
    // must be the same.
    for (QStringList *lines : {&today, &kept})
        for (QString &line : *lines)
            if (line.startsWith("** mesher: Netgen ")) {
                if (lines == &kept && !today.contains(line))
                    std::printf("  (%s: made with %s)\n", dir, qPrintable(line.mid(11)));
                line = "** mesher: Netgen";
            }
    CHECK(today.size() == kept.size());
    CHECK(gf::test::sameFileBody(today, kept));
    sayWhereTheyPart("mesh", today, kept);
}

int main()
{
    for (const Fixture &f : fixtures) {
        now = &f;
        dir = f.dir;
        for (auto &[name, run] : cases()) {
            const int before = failures;
            run();
            std::printf("%s %s: %s\n", failures == before ? "PASS" : "FAIL", f.dir, name);
        }
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
