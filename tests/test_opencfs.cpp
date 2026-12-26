// openCFS behind the toolkit door (opencfs/ElectricCase, the adapter
// gf-opencfs): an electric field step (study spec 4.16) as its input, what it
// cannot do refused by name, and the field, energy and charges from a
// potential known by hand: two slabs between plates, exact on any mesh.
//
//   test_opencfs                       the cases below
//   test_opencfs --solve GF_STUDY EXAMPLES FOLDER
//                                      examples/spherical-capacitor solved
//                                      through the toolkit (77: no openCFS)

#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/Toolkit.h"
#include "mesh/Boundary.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"
#include "opencfs/ElectricCase.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

#include <vtkDataArray.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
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

// Two 10 mm cubes side by side along x, joined: plates 10 x 10 mm at x = 0
// and 20, vacuum to x = 10 and a relative permittivity of 4 beyond.
struct Slabs {
    ResultsSeries mesh;
    Setup setup;
};
Slabs slabs(int order, const QByteArray &potentials = R"([{"group": "Left", "potential": 1000}, {"group": "Right", "potential": 0}])",
            const QByteArray &filling = R"({"RelativePermittivity": 4})")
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
        "materials": {"Vacuum": {"values": {"RelativePermittivity": 1}}, "Glass -- hard": {"values": %6}},
        "assign": {"Near": "Vacuum", "Far": "Glass -- hard"},
        "steps": [{"name": "Charged", "kind": "electric field", "potentials": %7}]})")
                             .arg(near).arg(far).arg(left).arg(right).arg(side).arg(QString(filling), QString(potentials));
    out.setup = readSetup(QJsonDocument::fromJson(text.toUtf8()).object(), &error);
    if (!error.isEmpty())
        std::printf("  %s\n", qPrintable(error));
    CHECK(error.isEmpty());
    CHECK(gf::mesh::addGroupSets(out.mesh, out.setup, &error));
    return out;
}

} // namespace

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
int solveExample(const QString &gfStudy, const QString &examples, const QString &folder)
{
    const std::optional<QString> cfs = namedProgram("cfs");
    if (!cfs || cfs->isEmpty()) {
        std::printf("no openCFS (GF_CFS): skipped\n");
        return 77;
    }
    QDir(folder).removeRecursively();
    QDir().mkpath(folder);
    const QString from = examples + "/spherical-capacitor/";
    for (const char *f : {"study.json", "gap.step"})
        CHECK(QFile::copy(from + f, folder + "/" + f));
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
    const QJsonObject electric = QJsonDocument::fromJson(file.readAll()).object()["electric"].toObject();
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
