// Natural frequencies of a part already loaded (study spec 4.5): what is written
// for ccx, what is said of a part its loads have buckled, and, with "--solved
// GF_STUDY EXAMPLES OUT", a spinning and a pressed blade by the real ccx, held to
// beam theory.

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

const QString kBlade = QString(GF_EXAMPLES) + "/spinning-blade";

QJsonObject studyAt(const QString &folder)
{
    QFile f(folder + "/study.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
}

// The blade's study, its frequencies preloaded or not, another load before them.
QJsonObject blade(bool preload, const QJsonArray &loads = {})
{
    QJsonObject study = studyAt(kBlade), setup = study["setup"].toObject(), groups = setup["groups"].toObject();
    groups["Tip"] = QJsonObject{{"faces", QJsonArray{2}}};
    setup["groups"] = groups;
    QJsonArray steps = setup["steps"].toArray();
    QJsonObject first = steps[0].toObject(), last = steps[1].toObject();
    if (!loads.isEmpty())
        first["loads"] = loads;
    if (!preload)
        last.remove("preload");
    setup["steps"] = QJsonArray{first, last};
    study["setup"] = setup;
    return study;
}

CASE(the_loads_before_are_kept_when_asked_for)
{
    QString error;
    gf::core::ResultsSeries mesh;
    for (bool preload : {true, false}) {
        const gf::core::Setup setup = gf::core::readSetup(blade(preload)["setup"].toObject(), &error);
        CHECK(error.isEmpty());
        if (mesh.points.empty()) {
            mesh = gf::mesh::meshStep(kBlade + "/blade.step", gf::mesh::Recipe{12, 1}, &error);
            gf::mesh::addGroupSets(mesh, setup, &error);
        }
        const QString deck = analysisInp(setup, mesh, "mesh.inp", &error);
        CHECK(error.isEmpty() && deck.contains(preload ? "*STEP, PERTURBATION\n*FREQUENCY\n6\n" : "*STEP\n*FREQUENCY\n6\n"));
        CHECK(deck.contains(preload ? "with the stress the loads before it leave" : "loads are no part of it"));
        gf::core::Study study;
        study.setup = setup;
        QStringList kept;
        for (const auto &row : gf::core::stepTable(study).rows)
            if (row.cells.size() == 2 && !row.cells[1].key.isEmpty())
                kept << row.title;
        QStringList said;
        for (const auto &item : gf::core::studyOutline(study))
            for (const auto &step : item.children)
                said << step.title + ": " + step.detail;
        CHECK(said.contains(preload ? "Rings: natural frequencies, 6 modes, preloaded by the steps before" : "Rings: natural frequencies, 6 modes"));
        CHECK(kept.contains("Spin: Blade") == preload && kept.contains("Fixed: Root"));
    }
}

CASE(a_part_its_loads_have_buckled_is_told)
{
    QString error;
    const gf::core::Setup setup = gf::core::readSetup(blade(true)["setup"].toObject(), &error);
    // ccx 2.23's own words, of a blade pressed by 15000 N where it carries 10800.
    const QString head = "\n     E I G E N V A L U E   O U T P U T\n\n MODE NO    EIGENVALUE                       FREQUENCY   \n\n";
    const QString gone = "      1  -0.7569223E+06   0.0000000E+00   0.0000000E+00   0.8700128E+03\n"
                         "      2  -0.7568248E+06   0.0000000E+00   0.0000000E+00   0.8699568E+03\n";
    const QString there = "      3   0.5082757E+08   0.7129346E+04   0.1134671E+04   0.0000000E+00\n";
    CHECK(buckledNotes(head + gone + there, setup).join('\n').contains("without buckling: modes 1, 2 have no frequency, told as 0 Hz"));
    CHECK(buckledNotes(head + gone.section('\n', 0, 0) + "\n", setup).join('\n').contains("mode 1 has no frequency"));
    CHECK(buckledNotes(head + QString(there).replace("  3 ", "  1 "), setup).isEmpty());
    // Held nowhere and loaded by nothing, a mode near 0 is no buckling.
    CHECK(buckledNotes(head + gone, gf::core::readSetup(blade(false)["setup"].toObject(), &error)).isEmpty());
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

std::vector<double> frequencies(const QString &folder)
{
    QFile dat(folder + "/steps/solve/runs/1/work/job.dat");
    QString error;
    CHECK(dat.open(QIODevice::ReadOnly));
    std::vector<double> f = naturalFrequencies(QString::fromLatin1(dat.readAll()), &error);
    CHECK(error.isEmpty() && f.size() == 6);
    f.resize(6);
    return f;
}

int solved(const QString &gfStudy, const QString &examples, const QString &out)
{
    // A cantilever's first frequency, 1.8751^2 / (2 pi L^2) sqrt(E I / rho A), and
    // spinning at 100 turns a second with its root 50 mm from the axis: by Ritz's
    // method on the beam's equation, nine terms, across the plane it turns in and
    // in it, where the pull outward turns with it and gives back 100^2.
    const QString from = examples + "/spinning-blade";
    solve(gfStudy, from, "blade.step", out + "/still", blade(false));
    solve(gfStudy, from, "blade.step", out + "/spun", blade(true));
    const std::vector<double> still = frequencies(out + "/still"), spun = frequencies(out + "/spun");
    std::printf("still %g and %g Hz, by hand 208.88; spun %g and %g, by hand 222.36 and 243.81; their squares differ by %g, by hand 10000\n", still[0],
                still[1], spun[0], spun[1], spun[1] * spun[1] - spun[0] * spun[0]);
    CHECK(std::abs(still[0] / 208.88 - 1) < 0.003 && std::abs(still[1] / 208.88 - 1) < 0.003);
    CHECK(std::abs(spun[0] / 222.36 - 1) < 0.003 && std::abs(spun[1] / 243.81 - 1) < 0.003);
    CHECK(std::abs(spun[1] * spun[1] - spun[0] * spun[0] - 10000) < 100);
    // Pressed along by more than Euler's pi^2 E I / (4 L^2) = 10795 N.
    const Solved pressed = solve(gfStudy, from, "blade.step", out + "/pressed",
                                 blade(true, QJsonArray{QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"x", -15000}}}}}));
    QStringList notes;
    for (const QJsonValue &n : pressed.report["notes"].toArray())
        notes << n.toString();
    CHECK(frequencies(out + "/pressed")[0] == 0 && notes.join('\n').contains("modes 1, 2 have no frequency"));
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
