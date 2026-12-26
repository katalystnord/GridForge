// The Gmsh toolkit run as a user runs it (gf-study mesh --mesher gmsh),
// with Gmsh itself: what is outside the job does not reach the mesh.
// Skipped where Gmsh is not installed.
//
// Gmsh reads a .gmshrc from its home (GMSH_HOME, else HOME) at every start,
// batch runs too: "Mesh.ScalingFactor = 1000;" there made the 10 x 20 x 30
// mm box 1000 times larger, and the job ended well (review 2026-11-28).

#include "core/MeshRun.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <vtkHDFReader.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkMath.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <map>
#include <cstdio>
#include <functional>
#include <vector>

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

bool gmshHere()
{
    return !QStandardPaths::findExecutable("gmsh").isEmpty() || qEnvironmentVariableIsSet("GF_GMSH");
}

} // namespace

CASE(gmshs_own_settings_files_do_not_change_the_mesh)
{
    QTemporaryDir dir;
    // A home whose settings scale every mesh, for each place Gmsh looks.
    const QString home = QDir(dir.path()).filePath("home");
    QDir().mkpath(home);
    for (const char *name : {".gmshrc", ".gmsh-options"}) {
        QFile rc(QDir(home).filePath(name));
        CHECK(rc.open(QIODevice::WriteOnly));
        rc.write("Mesh.ScalingFactor = 1000;\nMesh.SubdivisionAlgorithm = 2;\n");
    }
    QProcess study;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("HOME", home);
    env.insert("GMSH_HOME", home);
    study.setProcessEnvironment(env);
    const QString out = QDir(dir.path()).filePath("out");
    study.start(GF_STUDY, {"mesh", QString(GF_FIXTURES) + "/step/box.step", "--size", "10", "--mesher", "gmsh",
                           "-o", out});
    CHECK(study.waitForFinished(120000) && study.exitCode() == 0);
    if (study.exitCode() != 0)
        std::printf("  (%s)\n", study.readAllStandardError().constData());

    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(QDir(out).filePath("box.vtkhdf").toUtf8().constData());
    reader->Update();
    auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    auto *model = c ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(0, 0)) : nullptr;
    CHECK(model);
    if (!model)
        return;
    double b[6];
    model->GetBounds(b);
    std::printf("  (bounds x %g to %g, y %g to %g, z %g to %g; %lld cells, first a VTK type %d)\n", b[0], b[1], b[2],
                b[3], b[4], b[5], static_cast<long long>(model->GetNumberOfCells()), model->GetCellType(0));
    // The box as it is: 10 x 20 x 30 mm at the origin, in tetrahedra.
    CHECK(b[0] == 0 && b[1] == 10 && b[2] == 0 && b[3] == 20 && b[4] == 0 && b[5] == 30);
    CHECK(model->GetCellType(0) == 10);  // VTK_TETRA, not subdivided into hexahedra
}

// A study's regions of space and a group of solids' size, meshed by Gmsh
// (added 2026-12-11; refused before): the box (10 x 20 x 30 mm) at 5, a
// ball at its middle of radius 3 at 0.75, and a slab 4 deep at its z = 0
// end at 1, as test_mesher's case for GridForge's own mesher. Through the
// mesh worker, as gf-study run and the window mesh a step.
CASE(gmsh_meshes_a_studys_regions_at_their_own_size)
{
    if (!gmshHere()) {
        std::printf("  (skipped: no gmsh)\n");
        return;
    }
    QTemporaryDir dir;
    const QString out = QDir(dir.path()).filePath("mesh.vtu");
    QProcess worker;
    worker.start(GF_STUDY, {"mesh-worker", QString(GF_FIXTURES) + "/step/box.step", "--recipe",
                            R"({"maxSize": 5, "order": 1, "toolkit": "gmsh", "regions": [)"
                            R"({"ball": [5, 10, 15, 3], "size": 0.75}, {"box": [0, 0, 0, 10, 20, 4], "size": 1}]})",
                            "-o", out});
    CHECK(worker.waitForFinished(300000) && worker.exitCode() == 0);
    if (worker.exitCode() != 0)
        std::printf("  (%s)\n", worker.readAllStandardError().constData());
    QString error;
    const gf::core::ResultsSeries s = gf::core::readMeshFile(out, &error);
    CHECK(!s.points.empty());
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    auto meanEdge = [&](const std::function<bool(const double *)> &where, int *count) {
        double sum = 0;
        int n = 0;
        for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
            vtkIdType np;
            const vtkIdType *pts;
            g->GetCellPoints(c, np, pts);
            double p[4][3], mid[3] = {0, 0, 0};
            for (int k = 0; k < 4; ++k) {
                g->GetPoint(pts[k], p[k]);
                for (int d = 0; d < 3; ++d)
                    mid[d] += p[k][d] / 4;
            }
            if (!where(mid))
                continue;
            for (int a = 0; a < 4; ++a)
                for (int b = a + 1; b < 4; ++b)
                    sum += std::sqrt(vtkMath::Distance2BetweenPoints(p[a], p[b])) / 6;
            ++n;
        }
        *count = n;
        return n ? sum / n : 0.0;
    };
    int inBall = 0, inSlab = 0, far = 0;
    const double ball = meanEdge([](const double *m) {
        return (m[0] - 5) * (m[0] - 5) + (m[1] - 10) * (m[1] - 10) + (m[2] - 15) * (m[2] - 15) < 2.5 * 2.5;
    }, &inBall);
    const double slab = meanEdge([](const double *m) { return m[2] < 3.5; }, &inSlab);
    const double rest = meanEdge([](const double *m) { return m[2] > 25; }, &far);
    std::printf("  (Gmsh's mean edge: ball %.3f over %d, slab %.3f over %d, far end %.3f over %d)\n", ball, inBall, slab,
                inSlab, rest, far);
    // Calibrated by Gmsh itself (2026-12-11): the whole box at 0.75 gave
    // a mean edge of 0.984, so the ball's own is held within a tenth of
    // that (it was 1.017; without the regions, the box's 5 throughout).
    CHECK(inBall > 100 && ball < 0.984 * 1.1);
    CHECK(inSlab > 500 && slab < 1.0 * 1.35);
    CHECK(far > 0 && rest > 3);
    // Said as GridForge's own mesher says them.
    CHECK(s.provenance.contains("finer regions: a ball at (5, 10, 15) of radius 3 at 0.75, a box from (0, 0, 0) to "
                                "(10, 20, 4) at 1"));
}

// As fine round a hole as GridForge's own mesher, half its radius: with no
// size from the curve the edge had 7 nodes, and the peak stress there was
// the mesh's (review 2026-12-26).
// No thin walls, whose own sizes hid it.
CASE(gmsh_meshes_a_hole_as_fine_as_gridforge)
{
    std::map<QString, int> round;
    for (const char *mesher : {"gmsh", "netgen"}) {
        QTemporaryDir dir;
        const QString out = QDir(dir.path()).filePath("mesh.vtu");
        QProcess worker;
        worker.start(GF_STUDY, {"mesh-worker", QString(GF_FIXTURES) + "/step/boxhole.step", "--recipe",
                                QString(R"({"maxSize": 5, "order": 1, "throughWall": 0%1})")
                                    .arg(QString(mesher) == "gmsh" ? R"(, "toolkit": "gmsh")" : ""),
                                "-o", out});
        CHECK(worker.waitForFinished(300000) && worker.exitCode() == 0);
        QString error;
        const gf::core::ResultsSeries s = gf::core::readMeshFile(out, &error);
        CHECK(!s.points.empty());
        if (s.points.empty())
            return;
        vtkUnstructuredGrid *g = s.points.front().grid;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            double x[3];
            g->GetPoint(p, x);
            round[mesher] += std::abs(std::hypot(x[0] - 5, x[1] - 10) - 2) < 1e-6 && std::abs(x[2]) < 1e-6;
        }
    }
    std::printf("  (round the hole: Gmsh %d nodes, GridForge %d)\n", round["gmsh"], round["netgen"]);
    CHECK(round["gmsh"] >= 12 && std::abs(round["gmsh"] - round["netgen"]) <= 2);
}

// Review 2026-11-28: a Stop that came as Gmsh's last run ended was lost;
// gf-gmsh named and wrote the mesh, and ended 0 with it offered.
CASE(a_cancel_as_gmsh_ends_is_a_cancel_and_offers_no_mesh)
{
    QTemporaryDir dir;
    QProcess study;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString real = qEnvironmentVariableIsSet("GF_GMSH") ? qEnvironmentVariable("GF_GMSH")
                                                               : QStandardPaths::findExecutable("gmsh");
    env.insert("GF_TEST_REAL_GMSH", real);
    env.insert("GF_GMSH", QString(GF_FIXTURES) + "/gmsh/stop-as-it-ends/gmsh");
    study.setProcessEnvironment(env);
    const QString out = QDir(dir.path()).filePath("out");
    study.start(GF_STUDY, {"mesh", QString(GF_FIXTURES) + "/step/box.step", "--size", "10", "--mesher", "gmsh",
                           "-o", out});
    CHECK(study.waitForFinished(120000));
    const QString said = QString::fromUtf8(study.readAllStandardOutput() + study.readAllStandardError());
    CHECK(study.exitCode() != 0);
    CHECK(said.contains("cancelled: "));
    CHECK(!QFile::exists(QDir(out).filePath("box.vtkhdf")));
    if (study.exitCode() == 0 || !said.contains("cancelled: "))
        std::printf("  (exit %d: %s)\n", study.exitCode(), qPrintable(said.right(300)));
}

// Review 2026-11-28: deck without -o wrote the deck beside the set-up but
// the Gmsh job into the folder the command was run from.
CASE(the_mesh_job_of_a_deck_is_kept_beside_the_deck)
{
    QTemporaryDir setupDir, elsewhere;
    const QString setup = QDir(setupDir.path()).filePath("tension.json");
    CHECK(QFile::copy(QString(GF_FIXTURES) + "/calculix/box-setup/tension.json", setup));
    QProcess study;
    study.setWorkingDirectory(elsewhere.path());
    study.start(GF_STUDY, {"deck", setup, QString(GF_FIXTURES) + "/step/box.step", "--size", "10", "--mesher", "gmsh"});
    CHECK(study.waitForFinished(120000) && study.exitCode() == 0);
    if (study.exitCode() != 0)
        std::printf("  (%s)\n", study.readAllStandardError().constData());
    CHECK(QFile::exists(QDir(setupDir.path()).filePath("tension.inp")));
    CHECK(QDir(QDir(setupDir.path()).filePath("mesh-job")).exists());
    CHECK(QDir(elsewhere.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());  // nothing left here
}

int main()
{
    if (!gmshHere()) {
        std::printf("SKIP Gmsh is not installed\n");
        return 77;  // ctest's word for not run (SKIP_RETURN_CODE)
    }
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
