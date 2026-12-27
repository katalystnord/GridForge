// openCFS behind the toolkit door (opencfs/ElectricCase, the adapter
// gf-opencfs): an electric field step (study spec 4.16) as its input, what it
// cannot do refused by name, and the field, energy and charges from a
// potential known by hand: two slabs between plates, exact on any mesh. An
// electric current step (4.17) the same way, the slabs two metals in a row; an
// acoustic resonance step (4.18) with the shapes of a box, known by hand.
//
//   test_opencfs                       the cases below
//   test_opencfs --solve GF_STUDY EXAMPLES FOLDER
//                                      examples/spherical-capacitor solved
//                                      through the toolkit (77: no openCFS)

#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/StudyEdit.h"
#include "core/Toolkit.h"
#include "mesh/Boundary.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"
#include "opencfs/AcousticCase.h"
#include "opencfs/ElectricCase.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

#include <vtkCell.h>
#include <vtkDataArray.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <numbers>
#include <cstdio>
#include <functional>
#include <vector>

namespace {

using namespace gf::core;
using namespace gf::opencfs;

int failures = 0;
#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            ++failures;                                                           \
        }                                                                         \
    } while (0)

std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> list;
    return list;
}
struct Register {
    Register(const char *name, std::function<void()> f) { cases().emplace_back(name, std::move(f)); }
};
#define CASE(name)                         \
    void name();                           \
    Register register_##name(#name, name); \
    void name()

bool near(double a, double b, double share = 1e-9) { return std::abs(a - b) <= share * std::abs(b); }

bool near_(double a, double b) { return near(a, b, 1e-6); }

// Two 10 mm cubes side by side along x, joined: plates 10 x 10 mm at x = 0
// and 20, vacuum to x = 10 and a relative permittivity of 4 beyond.
struct Slabs {
    ResultsSeries mesh;
    Setup setup;
};
Slabs slabs(int order, const QByteArray &potentials = R"([{"group": "Left", "potential": 1000}, {"group": "Right", "potential": 0}])",
            const QByteArray &filling = R"({"RelativePermittivity": 4})", const QByteArray &kind = "electric field",
            const QByteArray &first = R"({"RelativePermittivity": 1})")
{
    Slabs out;
    QString error;
    out.mesh = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/twoboxes.step", {5, order}, &error);
    CHECK(error.isEmpty());
    vtkUnstructuredGrid *grid = out.mesh.points.front().grid;
    // The faces at either end, and the solid each belongs to, by where they are.
    int left = 0, right = 0, side = 0;
    for (const gf::mesh::OutsideFace &f : gf::mesh::outsideFaces(out.mesh, &error).faces) {
        bool l = true, r = true;
        for (vtkIdType p : f.corners) {
            l = l && std::abs(grid->GetPoint(p)[0]) < 1e-6;
            r = r && std::abs(grid->GetPoint(p)[0] - 20) < 1e-6;
        }
        (l ? left : r ? right : side) = f.face;
    }
    CHECK(left && right && side);
    const int near = gf::mesh::solidsOfFace(out.mesh, left).at(0), far = gf::mesh::solidsOfFace(out.mesh, right).at(0);
    CHECK(near != far);
    const QString text = QString(R"({"units": "mm-N-s", "groups": {"Near": {"solids": [%1]}, "Far": {"solids": [%2]},
        "Left": {"faces": [%3]}, "Right": {"faces": [%4]}, "Side": {"faces": [%5]}},
        "materials": {"Vacuum": {"values": %9}, "Glass -- hard": {"values": %6}},
        "assign": {"Near": "Vacuum", "Far": "Glass -- hard"},
        "steps": [{"name": "Charged", "kind": "%8", "potentials": %7}]})")
                             .arg(near).arg(far).arg(left).arg(right).arg(side).arg(QString(filling), QString(potentials), QString(kind), QString(first));
    out.setup = readSetup(QJsonDocument::fromJson(text.toUtf8()).object(), &error);
    if (!error.isEmpty())
        std::printf("  %s\n", qPrintable(error));
    CHECK(error.isEmpty());
    CHECK(gf::mesh::addGroupSets(out.mesh, out.setup, &error));
    return out;
}

// The two boxes as a space: 20 x 10 x 10 mm.
Slabs space(const QByteArray &openings = "[]", const QByteArray &near = R"({"SpeedOfSound": 343})", const QByteArray &far = R"({"SpeedOfSound": 343})")
{
    Slabs s = slabs(2);
    QString error;
    AnalysisStep step;
    step.name = "Ringing -- twice";
    step.kind = kAcousticResonance;
    step.modes = 3;
    for (const QJsonValue &v : QJsonDocument::fromJson(openings).array())
        step.open << v.toString();
    s.setup.steps = {step};
    if (near == far)
        for (auto &[group, name] : s.setup.assign)
            name = "Vacuum";  // one fluid in both
    for (auto &m : s.setup.materials) {
        m.values.clear();
        const QJsonObject given = QJsonDocument::fromJson(m.name == "Vacuum" ? near : far).object();
        for (const QString &k : given.keys())
            m.values[k] = given[k].toDouble();
    }
    return s;
}

} // namespace

// The box rings at c/2 x sqrt((l/20)^2 + (m/10)^2 + (n/10)^2) per mm, its
// pressure a cosine along each side. Given those shapes at the nodes and a
// 0 Hz one, out of order: the 0 Hz one left out, the lowest first, each largest
// made 1, and each frequency found again from its shape alone.
CASE(a_box_of_airs_shapes_give_back_their_frequencies)
{
    const Slabs s = space();
    QString error;
    const AcousticCase made = acousticCase(s.setup, s.mesh, &error);
    CHECK(made.ok() && error.isEmpty() && made.closed == 1);
    CHECK(made.input.contains("<numModes>4</numModes>") && !made.input.contains("soundSoft") && !made.input.contains("Ringing -- twice"));
    CHECK(made.materials.contains(QString::number(343.0 * 343.0)));
    vtkUnstructuredGrid *grid = s.mesh.points.front().grid;
    // Five elements to a wavelength, by the longest edge there is.
    double longest = 0;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
        for (int a = 0; a < 4; ++a)
            for (int b = 0; b < a; ++b) {
                double x[3], y[3];
                grid->GetPoint(grid->GetCell(c)->GetPointId(a), x);
                grid->GetPoint(grid->GetCell(c)->GetPointId(b), y);
                longest = std::max(longest, std::hypot(x[0] - y[0], x[1] - y[1], x[2] - y[2]));
            }
    CHECK(near(made.resolved, 343 / (5 * longest * 1e-3)));
    const double pi = std::numbers::pi, second = 343 / 0.02, first = 343 / 0.04;
    std::vector<std::vector<double>> shapes(3);
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p) {
        const double x = grid->GetPoint(p)[0];
        shapes[0].push_back(-0.02 * std::cos(2 * pi * x / 20));
        shapes[1].push_back(7);
        shapes[2].push_back(-5 * std::cos(pi * x / 20));
    }
    std::vector<Resonance> found;
    const ResultsSeries r = acousticResults(s.mesh, made, 2, {second, -1e-9, first}, shapes, 1e-3, &found, &error);
    CHECK(error.isEmpty() && r.points.size() == 2 && found.size() == 2);
    if (found.size() != 2) {
        std::printf("  %s\n", qPrintable(error));
        return;
    }
    CHECK(found[0].frequency == first && found[1].frequency == second);
    std::printf("  from their shapes: %.6g Hz for %.6g, %.6g for %.6g\n", found[0].checked, first, found[1].checked, second);
    // A cosine followed by 5 mm elements bends a little too much: never lower,
    // and higher the fewer elements there are to its wave (8 here, then 4).
    CHECK(near(found[0].checked, first, 2e-3) && near(found[1].checked, second, 3e-2));
    CHECK(found[0].checked > first && found[1].checked > second);
    CHECK(r.points[0].name == "mode 1, 8575 Hz" && r.points[0].time == first);
    vtkDataArray *pressure = r.points[0].grid->GetPointData()->GetArray("sound pressure");
    double range[2] = {0, 0};
    if (pressure)
        pressure->GetRange(range);
    CHECK(pressure && near(range[1], 1) && near(range[0], -1));
    // A space that is closed must have its 0 Hz: without it, something is amiss.
    acousticResults(s.mesh, made, 2, {second, first}, {shapes[0], shapes[2]}, 1e-3, &found, &error);
    CHECK(error.startsWith("openCFS gave no resonance at 0 Hz"));
}

// One space open at an end has no 0 Hz resonance; two fluids that meet need
// their densities, in kg/m3 in the case whatever the study's units.
CASE(openings_and_two_fluids_are_written_as_openCFS_takes_them)
{
    QString error;
    const Slabs open = space(R"(["Left"])");
    AcousticCase made = acousticCase(open.setup, open.mesh, &error);
    CHECK(made.ok() && made.closed == 0 && made.input.contains("<numModes>3</numModes>"));
    CHECK(made.input.section("<bcsAndLoads>", 1).section("</bcsAndLoads>", 0, 0).contains("<soundSoft name=\"e1\"/>")
          && made.input.section("<surfRegionList>", 1).section("</surfRegionList>", 0, 0).contains("<surfRegion name=\"e1\"/>"));
    const Slabs bare = space("[]", R"({"SpeedOfSound": 343, "Density": 1.2e-12})", R"({"SpeedOfSound": 1482})");
    CHECK(!acousticCase(bare.setup, bare.mesh, &error).ok()
          && error == "\"Glass -- hard\" needs its density: where two fluids meet, the sound that passes goes by it");
    const Slabs two = space("[]", R"({"SpeedOfSound": 343, "Density": 1.2e-12})", R"({"SpeedOfSound": 1482, "Density": 998e-12})");
    made = acousticCase(two.setup, two.mesh, &error);
    CHECK(made.ok() && made.regions == 2);
    double lightest = 1e9, heaviest = 0;
    for (double d : made.density) {
        lightest = std::min(lightest, d);
        heaviest = std::max(heaviest, d);
    }
    CHECK(near(lightest, 1.2) && near(heaviest, 998));
    const Slabs none = space("[]", "{}", "{}");
    CHECK(!acousticCase(none.setup, none.mesh, &error).ok()
          && error == QString("\"Vacuum\" needs its speed of sound, in m/s, for an acoustic resonance: 343 in air at 20 \u00b0C"));
}

// By hand: 1000 V over 10 mm at a relative 1 and 10 mm at 4 is a field of
// 1000 / (10 + 10/4) = 80 V/mm in the first, 20 in the second; the plates hold
// e0 x 80000 V/m x 1e-4 m2, and the capacitance is that over 1000 V.
CASE(two_slabs_between_plates_give_the_hand_answer)
{
    for (int order : {1, 2}) {
        const Slabs s = slabs(order);
        QString error;
        const ElectricCase made = electricCase(s.setup, s.mesh, &error);
        CHECK(made.ok() && error.isEmpty());
        if (!made.ok()) {
            std::printf("  %s\n", qPrintable(error));
            return;
        }
        vtkUnstructuredGrid *grid = s.mesh.points.front().grid;
        std::vector<double> potential;
        for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p) {
            const double x = grid->GetPoint(p)[0];
            potential.push_back(x < 10 ? 1000 - 80 * x : 200 - 20 * (x - 10));
        }
        ElectricAnswers a;
        const ResultsSeries r = electricResults(s.mesh, made, potential, 1e-3, &a, &error);
        CHECK(error.isEmpty() && r.points.size() == 1);
        const double charge = kVacuumPermittivity * 80000 * 1e-4;
        CHECK(a.charges.size() == 2 && near(a.charges[0], charge, 1e-7) && near(a.charges[1], -charge, 1e-7));
        CHECK(near(a.energy, 0.5 * charge * 1000, 1e-7));
        CHECK(a.capacitance && near(*a.capacitance, charge / 1000, 1e-7));
        CHECK(a.largest.size() == 2 && a.largest[0].material == "Glass -- hard" && near(a.largest[0].field, 20000, 1e-6)
              && a.largest[1].material == "Vacuum" && near(a.largest[1].field, 80000, 1e-6));
        vtkDataArray *field = r.points[0].grid->GetPointData()->GetArray("electric field");
        vtkDataArray *size = r.points[0].grid->GetPointData()->GetArray("field strength");
        CHECK(field && size && r.points[0].grid->GetPointData()->GetArray("potential"));
        for (vtkIdType p = 0; field && size && p < grid->GetNumberOfPoints(); ++p) {
            const double x = grid->GetPoint(p)[0];
            if (std::abs(x - 10) < 1e-6)
                continue;  // both sides' mean
            CHECK(near(field->GetComponent(p, 0), x < 10 ? 80 : 20, 1e-6) && std::abs(field->GetComponent(p, 1)) < 1e-6);
            CHECK(near(size->GetComponent(p, 0), x < 10 ? 80 : 20, 1e-6));
        }
        CHECK(r.sets.size() == s.mesh.sets.size());
    }
}

// By hand: 10 mm each of 1e6 and 4e6 S/m over 1e-4 m2 in a row are 1e-4 and
// 0.25e-4 ohm. 50 A through them drops 5 and 1.25 mV; the current density is
// 0.5 A/mm2 everywhere, and the heat I2R = 0.3125 W, 0.25 and 0.0625 mW/mm3.
// Given the amperes, openCFS solves 1 V above ground: 8000 A, scaled.
CASE(a_current_through_two_metals_in_a_row_gives_the_hand_answer)
{
    const QByteArray poor = R"({"ElectricalConductivity": 1e6})", far = R"({"ElectricalConductivity": 4e6})";
    for (int order : {1, 2}) {
        const Slabs s = slabs(order, R"([{"group": "Left", "current": 50}, {"group": "Right", "potential": 2}])", far, "electric current", poor);
        QString error;
        const ElectricCase made = electricCase(s.setup, s.mesh, &error);
        CHECK(made.ok() && made.conducts && error.isEmpty());
        if (!made.ok()) {
            std::printf("  %s\n", qPrintable(error));
            return;
        }
        CHECK(made.input.contains("<potential name=\"e1\" value=\"3\"/>") && made.input.contains("<potential name=\"e2\" value=\"2\"/>"));
        CHECK(made.input.contains("<elecConduction>") && made.input.contains("elecPower") && !made.input.contains("electrostatic"));
        CHECK(made.materials.contains("<elecConduction><electricConductivity><linear><isotropic><real>4000000<"));
        vtkUnstructuredGrid *grid = s.mesh.points.front().grid;
        std::vector<double> trial;  // 0.8 V over the first, 0.2 V over the second
        for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p) {
            const double x = grid->GetPoint(p)[0];
            trial.push_back(x < 10 ? 3 - 0.08 * x : 2.2 - 0.02 * (x - 10));
        }
        ElectricAnswers a;
        const ResultsSeries r = electricResults(s.mesh, made, trial, 1e-3, &a, &error);
        CHECK(error.isEmpty() && r.points.size() == 1);
        if (r.points.empty())
            return;
        CHECK(near_(a.scale, 50 / 8000.0) && a.charges.size() == 2 && near_(a.charges[0], 50) && near_(a.charges[1], -50));
        CHECK(a.volts.size() == 2 && near_(a.volts[0], 2.00625) && a.volts[1] == 2);
        CHECK(near_(a.energy, 0.3125) && a.resistance && near_(*a.resistance, 1.25e-4) && !a.capacitance);
        CHECK(a.largest.size() == 2 && near_(a.largest[0].field, 5e5) && near_(a.largest[1].field, 5e5));
        vtkPointData *at = r.points[0].grid->GetPointData();
        vtkDataArray *volts = at->GetArray("potential"), *density = at->GetArray("current density"), *heat = at->GetArray("heat made");
        CHECK(volts && density && heat && !at->GetArray("electric field"));
        for (vtkIdType p = 0; volts && density && heat && p < grid->GetNumberOfPoints(); ++p) {
            const double x = grid->GetPoint(p)[0];
            CHECK(near_(volts->GetComponent(p, 0), x < 10 ? 2.00625 - 0.0005 * x : 2.00125 - 0.000125 * (x - 10)));
            CHECK(near_(density->GetComponent(p, 0), 0.5) && std::abs(density->GetComponent(p, 1)) < 1e-6);
            if (std::abs(x - 10) > 1e-6)
                CHECK(near_(heat->GetComponent(p, 0), x < 10 ? 0.25 : 0.0625));
        }
        // Out of the part instead: every sign turned, the heat the same.
        Slabs back = s;
        back.setup.steps[0].potentials[0].amps = -50;
        const ElectricCase turned = electricCase(back.setup, back.mesh, &error);
        electricResults(back.mesh, turned, trial, 1e-3, &a, &error);
        CHECK(near_(a.charges[0], -50) && near_(a.volts[0], 1.99375) && near_(a.energy, 0.3125) && a.largest[0].field > 0);
    }
}

CASE(a_current_without_one_answer_is_refused)
{
    const QByteArray metal = R"({"ElectricalConductivity": 1e6})";
    auto why = [&](const QByteArray &potentials, const QByteArray &far) {
        const Slabs s = slabs(1, potentials, far, "electric current", metal);
        QString error;
        CHECK(!electricCase(s.setup, s.mesh, &error).ok());
        return error;
    };
    CHECK(why(R"([{"group": "Left", "current": 5}])", metal)
          == "step Charged: the current into \"Left\" has nowhere to go; hold other faces at a potential, 0 V for ground");
    CHECK(why(R"([{"group": "Left", "current": 5}, {"group": "Right", "current": -5}])", metal).contains("are both given a current"));
    CHECK(why(R"([{"group": "Left", "current": 5}, {"group": "Right", "potential": 0}, {"group": "Side", "potential": 1}])", metal)
              .contains("every other group is held at one potential"));
    CHECK(why(R"([{"group": "Left", "potential": 5}, {"group": "Right", "potential": 5}])", metal).contains("at 5 V, so no current runs"));
    CHECK(why(R"([{"group": "Left", "current": 5}, {"group": "Right", "potential": 0}])", R"({"RelativePermittivity": 4})")
          == "\"Glass -- hard\" needs its electrical conductivity, in S/m, for an electric current");
}

CASE(the_case_is_what_opencfs_reads)
{
    const Slabs s = slabs(2);
    QString error;
    const ElectricCase made = electricCase(s.setup, s.mesh, &error);
    CHECK(made.regions == 2 && made.electrodes.size() == 2 && !made.electrodes[0].nodes.empty());
    // In meters, each group by a name of its own, the study's in comments.
    CHECK(made.mesh.startsWith("$MeshFormat\n2.2 0 8\n") && made.mesh.contains("2 3 \"e1\"\n2 4 \"e2\"\n3 1 \"r1\"\n3 2 \"r2\"\n"));
    CHECK(made.mesh.contains("0.02") && made.mesh.endsWith("$EndElements\n"));
    CHECK(made.input.contains("<potential name=\"e1\" value=\"1000\"/>") && made.input.contains("<potential name=\"e2\" value=\"0\"/>"));
    CHECK(made.materials.contains("3.5416751275") || made.materials.contains("3.54167512752"));  // 4 e0, times 1e-11
    // Two hyphens would end a comment.
    CHECK(!made.input.contains("Glass --") && !made.materials.contains("Glass --") && made.materials.contains("Glass"));
}

CASE(what_has_no_one_answer_is_refused)
{
    auto why = [](const Slabs &s) {
        QString error;
        CHECK(!electricCase(s.setup, s.mesh, &error).ok());
        return error;
    };
    CHECK(why(slabs(1, "[]")) == "step Charged: nothing is held at a potential");
    CHECK(why(slabs(1, R"([{"group": "Left", "potential": 5}, {"group": "Right", "potential": 5}])"))
          == "step Charged: everything held is at 5 V, so there is no field; hold some faces at another potential");
    CHECK(why(slabs(1, R"([{"group": "Left", "potential": 5}, {"group": "Right", "potential": 1}])", R"({"Density": 1e-9})"))
          == "\"Glass -- hard\" needs its relative permittivity for an electric field: 1 in empty space, 1.0006 in air");
    // The side's faces share an edge with the right plate's or the left's.
    CHECK(why(slabs(1, R"([{"group": "Left", "potential": 5}, {"group": "Right", "potential": 1}, {"group": "Side", "potential": 3}])"))
              .contains("touch, at"));
    Slabs loose = slabs(1);
    loose.setup.assign.erase("Far");
    CHECK(why(loose) == "a solid has no material; what fills it decides its field, air as well");
}

CASE(a_results_file_that_is_not_there_is_said)
{
    const Slabs s = slabs(1);
    QString error;
    CHECK(readPotential("/nowhere/job.cfs", s.mesh, 1e-3, &error).empty() && error == "/nowhere/job.cfs: not an HDF5 file, or none");
}

namespace {

// 4 pi e0 / (1/a - 1/b), an eighth of it modeled: a = 10 mm, b = 20 mm.
// An organ pipe, 1 m of air closed at one end (examples/organ-pipe): odd
// multiples of c / 4L. The same with its mouth closed: multiples of c / 2L,
// the one at 0 Hz left out.
int soundsAsByHand(const QJsonObject &results, bool open)
{
    CHECK(results["warnings"].toArray().isEmpty());
    const QJsonArray modes = results["modes"].toArray();
    CHECK(modes.size() == 6 && results["time point names"].toArray().size() == 6);
    for (int k = 0; k < modes.size(); ++k) {
        const double hand = open ? 343.0 / 4 * (2 * k + 1) : 343.0 / 2 * (k + 1), got = modes[k].toObject()["frequency"].toDouble();
        std::printf("%s, resonance %d: %.6g Hz, by hand %.6g: %+.4f %%\n", open ? "open at one end" : "closed", k + 1, got, hand, 100 * (got / hand - 1));
        CHECK(near(got, hand, 1e-3));
    }
    return failures == 0 ? 0 : 1;
}

int solveExample(const QString &gfStudy, const QString &examples, const QString &folder)
{
    const std::optional<QString> cfs = namedProgram("cfs");
    if (!cfs || cfs->isEmpty()) {
        std::printf("no openCFS (GF_CFS): skipped\n");
        return 77;
    }
    const bool bar = QDir(examples).dirName() == "copper-busbar", pipe = QDir(examples).dirName().startsWith("organ-pipe");
    const bool shut = QDir(folder).dirName().endsWith("closed");  // its mouth closed
    QDir(folder).removeRecursively();
    QDir().mkpath(folder);
    for (const char *f : {"study.json", bar ? "bar.step" : pipe ? "pipe.step" : "gap.step"})
        CHECK(QFile::copy(examples + "/" + f, folder + "/" + f));
    if (shut) {
        QString error;
        CHECK(removeItem(folder, "opening:0:0", &error) && error.isEmpty());
    }
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", folder});
    CHECK(run.waitForFinished(300000) && run.exitCode() == 0);
    const QString said = QString::fromUtf8(run.readAll());
    std::printf("%s", qPrintable(said));
    QString report;
    const QDir runs(folder + "/steps/solve/runs");
    for (const QString &r : runs.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        report = runs.filePath(r + "/results/results.json");
    QFile file(report);
    CHECK(file.open(QIODevice::ReadOnly));
    const QJsonObject results = QJsonDocument::fromJson(file.readAll()).object();
    if (pipe)
        return soundsAsByHand(results, !shut);
    CHECK(results["warnings"].toArray().isEmpty());
    if (bar) {
        // A quarter ring, 10 to 30 mm from its axis and 5 mm thick, carrying
        // 100 A round it: R = (pi/2) / (s t ln(b/a)); the current density goes
        // with one over the distance from the axis, I / (t a ln(b/a)) within.
        const QJsonObject current = results["current"].toObject();
        const double s = 59.59e6, t = 0.005, ln3 = std::log(3.0), R = std::acos(0.0) / (s * t * ln3);
        const double got = current["resistance ohm"].toDouble(), power = current["power W"].toDouble();
        const double most = current["largest"].toArray()[0].toObject()["current density A/m2"].toDouble(), inner = 100 / (t * 0.01 * ln3);
        std::printf("resistance %.6g ohm, by hand %.6g: %+.4f %%\n", got, R, 100 * (got / R - 1));
        std::printf("heat %.6g W, by hand %.6g: %+.4f %%\n", power, 1e4 * R, 100 * (power / (1e4 * R) - 1));
        std::printf("largest current density %.6g A/m2, by hand %.6g: %+.2f %%\n", most, inner, 100 * (most / inner - 1));
        CHECK(near(got, R, 1e-3) && near(power, 1e4 * R, 1e-3) && near(most, inner, 0.03));
        const QJsonArray held = current["held"].toArray();
        CHECK(held.size() == 2);
        for (const QJsonValue &h : held)
            CHECK(near(std::abs(h["current A"].toDouble()), 100, 2e-3));
        return failures == 0 ? 0 : 1;
    }
    const QJsonObject electric = results["electric"].toObject();
    const double pi = std::acos(-1.0), whole = 4 * pi * kVacuumPermittivity / (1 / 0.01 - 1 / 0.02);
    const double got = 8 * electric["capacitance F"].toDouble();
    std::printf("capacitance %.6g F, by hand %.6g F: %+.4f %%\n", got, whole, 100 * (got / whole - 1));
    CHECK(near(got, whole, 1e-3));
    const QJsonArray held = electric["held"].toArray();
    CHECK(held.size() == 2);
    for (const QJsonValue &h : held)
        CHECK(near(8 * std::abs(h["charge C"].toDouble()), whole * 1000, 2e-3));
    // The field at the inner sphere: V b / (a (b - a)) = 1000 x 20 / (10 x 10) = 200 V/mm.
    const double most = electric["largest"].toArray()[0].toObject()["field V/m"].toDouble();
    std::printf("largest field %.6g V/m, by hand 200000: %+.2f %%\n", most, 100 * (most / 2e5 - 1));
    CHECK(near(most, 2e5, 0.03));
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc == 5 && QString(argv[1]) == "--solve")
        return solveExample(argv[2], argv[3], argv[4]);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
