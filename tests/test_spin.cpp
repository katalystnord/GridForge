// Solids turning at a steady speed about an axis (study spec 4.6): the deck's
// cards from step to step, what the set-up takes and refuses, and, with "--solved
// GF_STUDY EXAMPLES OUT", a disk with a hole spun by the real ccx and held to the
// answer by hand.

#include "calculix/DeckWriter.h"
#include "core/Setup.h"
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

const QString kDisk = QString(GF_EXAMPLES) + "/spinning-disk";

QJsonObject studyAt(const QString &folder)
{
    QFile f(folder + "/study.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
}

QJsonObject spin(double rpm, const QJsonObject &axis, const QJsonObject &at = {}, const QString &group = "Disk")
{
    QJsonObject o{{"spin", QJsonObject{{"rpm", rpm}, {"axis", axis}, {"at", at}}}};
    if (!group.isEmpty())
        o["group"] = group;
    return o;
}

QJsonObject withSteps(const std::vector<QJsonArray> &loads, const QJsonObject &last = {})
{
    QJsonObject setup = studyAt(kDisk)["setup"].toObject();
    QJsonArray steps;
    for (size_t k = 0; k < loads.size(); ++k) {
        QJsonObject step{{"name", QString("S%1").arg(k + 1)}, {"kind", "static"}, {"loads", loads[k]}, {"output", QJsonArray{"stress"}}};
        if (k + 1 == loads.size())
            for (const QString &name : last.keys())
                step[name] = last[name];
        steps.append(step);
    }
    setup["steps"] = steps;
    return setup;
}

QString refused(const QJsonObject &setup)
{
    QString error;
    gf::core::readSetup(setup, &error);
    return error;
}

QString deckOf(const QJsonObject &json, QString *error)
{
    const gf::core::Setup setup = gf::core::readSetup(json, error);
    CHECK(error->isEmpty());
    static gf::core::ResultsSeries mesh;
    if (mesh.points.empty()) {
        mesh = gf::mesh::meshStep(kDisk + "/disk.step", gf::mesh::Recipe{12, 1}, error);
        gf::mesh::addGroupSets(mesh, setup, error);
    }
    return analysisInp(setup, mesh, "mesh.inp", error);
}

const QJsonObject kZ{{"z", 2}};  // any length

CASE(a_speed_is_written_as_its_square_about_its_axis)
{
    QString error;
    QString deck = deckOf(withSteps({QJsonArray{spin(3000, kZ, {{"x", 1}, {"y", 2}})}, QJsonArray{spin(6000, kZ, {{"x", 1}, {"y", 2}})}}), &error);
    CHECK(error.isEmpty());
    // 3000 a minute is 100 pi a second, squared 98696.044.
    const QRegularExpression card("Disk, CENTRIF, ([0-9.eE+]+), 1, 2, 0, 0, 0, 1\n", QRegularExpression::CaseInsensitiveOption);
    std::vector<double> squares;
    for (auto it = card.globalMatch(deck); it.hasNext();)
        squares.push_back(it.next().captured(1).toDouble());
    CHECK(squares.size() == 2 && std::abs(squares[0] - 98696.044) < 0.01 && std::abs(squares[1] - 4 * 98696.044) < 0.04);
    CHECK(deck.count("CENTRIF") == 2);
    // About another axis: the first stopped, which ccx would add.
    deck = deckOf(withSteps({QJsonArray{spin(3000, kZ)}, QJsonArray{spin(3000, {{"x", 1}})}}), &error);
    const QString second = deck.section("** step S2\n", 1);
    CHECK(second.contains(", CENTRIF, 0, 0, 0, 0, 0, 0, 1\n") && second.count("CENTRIF") == 2);
    // Not in a step that replaces what came before, where nothing is left of it.
    deck = deckOf(withSteps({QJsonArray{spin(3000, kZ)}, QJsonArray{spin(3000, {{"x", 1}})}}, {{"replace", true}}), &error);
    CHECK(deck.section("** step S2\n", 1).count("CENTRIF") == 1);
    deck = deckOf(withSteps({QJsonArray{spin(3000, kZ, {}, "")}}), &error);
    CHECK(deck.contains("EALL, CENTRIF, "));
}

CASE(what_cannot_spin_is_refused)
{
    CHECK(refused(withSteps({QJsonArray{spin(1, kZ)}})).isEmpty());
    CHECK(refused(withSteps({QJsonArray{spin(0, kZ)}})).contains("turns a minute, above 0"));
    CHECK(refused(withSteps({QJsonArray{spin(5, {{"z", 0}})}})).contains("not all 0"));
    CHECK(refused(withSteps({QJsonArray{spin(5, kZ, {}, "Bottom")}})).contains("solids spin; group \"Bottom\" has none"));
    CHECK(refused(withSteps({QJsonArray{spin(5, kZ), spin(5, kZ, {}, "")}})).contains("\"Disk\" spins in this step already"));
    CHECK(refused(withSteps({QJsonArray{spin(5, kZ)}, QJsonArray{spin(5, kZ, {}, "")}})).contains("\"Disk\" spins from step S1 on already"));
    CHECK(refused(withSteps({QJsonArray{spin(5, kZ)}, QJsonArray{spin(5, kZ, {}, "")}}, {{"replace", true}})).isEmpty());
    CHECK(refused(withSteps({QJsonArray{spin(5, kZ)}}, {{"kind", "buckle"}, {"modes", 1}})).contains("speed squared"));
    QJsonObject setup = withSteps({QJsonArray{spin(5, kZ)}});
    setup["materials"] = QJsonObject{{"Steel", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 1}, {"PoissonRatio", 0.3}}}}}};
    QString error;
    deckOf(setup, &error);
    CHECK(error.contains("a spin, but material Steel has no Density"));
}

CASE(a_spin_is_told_and_changed_in_a_study)
{
    QString error;
    QTemporaryDir dir;
    const QString study = dir.path() + "/disk";
    CHECK(QDir().mkpath(study) && QFile::copy(kDisk + "/study.json", study + "/study.json") && QFile::copy(kDisk + "/disk.step", study + "/disk.step"));
    CHECK(gf::core::addItem(study, "supports", spin(5, kZ), &error).isEmpty() && error.contains("a spin is given in a step"));
    CHECK(gf::core::editStudy(study, "load:0:0", {{"rpm", 700.0}}, &error) && error.isEmpty());
    const gf::core::Study read = gf::core::readStudy(study, &error);
    CHECK(read.setup.steps[0].loads[0].rpm == 700);
    QStringList words;
    std::function<void(const gf::core::OutlineItem &)> walk = [&](const gf::core::OutlineItem &i) {
        words << i.title + ": " + i.detail;
        for (const auto &child : i.children)
            walk(child);
    };
    for (const auto &i : gf::core::studyOutline(read))
        walk(i);
    CHECK(words.contains("Spin: Disk: 700 rpm about (0, 0, 1) through (0, 0, 0)"));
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

int solved(const QString &gfStudy, const QString &examples, const QString &out)
{
    // A thin disk of radius b with a hole of radius a (Timoshenko and Goodier,
    // Theory of Elasticity, rotating disks): the stress round it, and how far it grows.
    constexpr double a = 20, b = 100, E = 210000, nu = 0.3, rho = 7.85e-9;
    Solved s = solve(gfStudy, examples + "/spinning-disk", "disk.step", out + "/disk", studyAt(examples + "/spinning-disk"));
    for (int k : {1, 2}) {
        const double omega = 5000 * k * std::numbers::pi / 30, q = rho * omega * omega * (3 + nu) / 8;
        auto round = [&](double r) { return q * (a * a + b * b + a * a * b * b / (r * r) - (1 + 3 * nu) / (3 + nu) * r * r); };
        auto across = [&](double r) { return q * (a * a + b * b - a * a * b * b / (r * r) - r * r); };
        vtkUnstructuredGrid *g = s.at(k);
        vtkDataArray *stress = g->GetPointData()->GetArray("STRESS"), *u = g->GetPointData()->GetArray("DISP");
        CHECK(stress && u);
        if (!stress || !u)
            return 1;
        double off = 0, least = 1e300, most = 0;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            double x[3], t[6], d[3];
            g->GetPoint(p, x);
            stress->GetTuple(p, t);  // xx yy zz xy yz zx
            u->GetTuple(p, d);
            const double r = std::hypot(x[0], x[1]), c = x[0] / r, n = x[1] / r;
            const double hoop = n * n * t[0] + c * c * t[1] - 2 * n * c * t[3], radial = c * c * t[0] + n * n * t[1] + 2 * n * c * t[3];
            off = std::max({off, std::abs(hoop - round(r)), std::abs(radial - across(r))});
            if (std::abs(r - b) < 1e-3) {
                least = std::min(least, c * d[0] + n * d[1]);
                most = std::max(most, c * d[0] + n * d[1]);
            }
        }
        const double grown = round(b) * b / E;
        std::printf("%d rpm: %g MPa round its hole by hand, no stress further off than %g; its rim grows %g to %g mm, by hand %g\n", 5000 * k,
                    round(a), off, least, most, grown);
        CHECK(off < 0.02 * round(a));
        CHECK(std::abs(least / grown - 1) < 0.005 && std::abs(most / grown - 1) < 0.005);
    }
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
