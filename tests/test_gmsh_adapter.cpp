// The Gmsh toolkit run as a user runs it (gf-study mesh --mesher gmsh),
// with Gmsh itself: what is outside the job does not reach the mesh.
// Skipped where Gmsh is not installed.
//
// Gmsh reads a .gmshrc from its home (GMSH_HOME, else HOME) at every start,
// batch runs too: "Mesh.ScalingFactor = 1000;" there made the 10 x 20 x 30
// mm box 1000 times larger, and the job ended well (review 2026-11-28).

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <vtkHDFReader.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkUnstructuredGrid.h>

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
        return 0;
    }
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
