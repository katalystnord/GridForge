// What the faces of a cavity see of each other (calculix/ViewFactors): read as
// ccx writes it, fitted, written back. And, with "--ball GF_STUDY EXAMPLES OUT",
// the ball in a sphere solved by the real ccx, against its exact answer.

#include "calculix/DeckWriter.h"
#include "calculix/ViewFactors.h"
#include "core/Setup.h"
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
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <utility>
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

// Three long walls of a duct, 3, 4 and 5 across: what each sees of the others
// follows from the widths alone (F12 = (A1 + A2 - A3) / (2 A1)).
const std::vector<CavityFace> duct{{1, 1, 1, 3}, {2, 1, 1, 4}, {3, 1, 1, 5}};

double heatBetween(const ViewFactors &v, const std::vector<CavityFace> &f, size_t lower)
{
    // The three pairs in the file's order: 2-1, 3-1, 3-2, then their mirrors.
    static const size_t i[3] = {1, 2, 2}, j[3] = {0, 0, 1};
    return f[i[lower]].area * v.others[lower] - f[j[lower]].area * v.others[v.others.size() / 2 + lower];
}

} // namespace

CASE(a_closed_duct_is_fitted_to_what_its_widths_say)
{
    // Seen badly: rows short of 1, no two sides alike.
    ViewFactors v{QByteArray(80, ' '), {0, 0, 0}, {0.2, 0.5, 0.45, 0.4, 0.5, 0.8}, {0.1, 0, 0.05}};
    const std::vector<FittedViews> fitted = fitViewFactors(v, duct, {true});
    CHECK(fitted.size() == 1 && fitted[0].fits && fitted[0].rounds > 1 && fitted[0].seen < 1);
    const double want[6] = {1. / 4, 2. / 5, 3. / 5, 1. / 3, 2. / 3, 3. / 4};
    for (int k = 0; k < 6; ++k)
        CHECK(std::abs(v.others[size_t(k)] - want[k]) < 1e-6);
    CHECK(v.beyond == std::vector<double>({0, 0, 0}));
}

CASE(an_open_cavity_is_only_made_alike_both_ways)
{
    ViewFactors v{QByteArray(80, ' '), {0, 0, 0}, {0.2, 0.3, 0.4, 0.3, 0.5, 0.5}, {0, 0, 0}};
    const std::vector<FittedViews> fitted = fitViewFactors(v, duct, {false});
    CHECK(fitted[0].fits && fitted[0].rounds == 0);
    for (size_t k = 0; k < 3; ++k)
        CHECK(std::abs(heatBetween(v, duct, k)) < 1e-12);
    CHECK(std::abs(v.others[0] - (4 * 0.2 + 3 * 0.3) / 2 / 4) < 1e-12);
    // What is left is what is around it.
    CHECK(std::abs(v.beyond[0] - (1 - v.others[3] - v.others[4])) < 1e-12 && v.beyond[0] > 0.1);
}

CASE(a_face_larger_than_all_it_sees_cannot_close_a_cavity)
{
    const std::vector<CavityFace> two{{1, 1, 1, 10}, {2, 1, 1, 1}};
    ViewFactors v{QByteArray(80, ' '), {0, 0}, {0.9, 0.1}, {0.1, 0.9}};
    CHECK(!fitViewFactors(v, two, {true})[0].fits);
}

CASE(two_cavities_are_fitted_each_by_itself_and_read_back_as_written)
{
    // The duct's walls with an open pair's between them, as elements come.
    const std::vector<CavityFace> faces{{1, 1, 1, 3}, {2, 1, 2, 1}, {3, 1, 1, 4}, {4, 1, 2, 1}, {5, 1, 1, 5}};
    // Pairs in the file's order: 3-1, 5-1, 4-2, 5-3.
    ViewFactors v{QByteArray("Version 2.23").leftJustified(80), {0, 0, 0, 0, 0}, {0.2, 0.5, 0.3, 0.45, 0.4, 0.5, 0.1, 0.8}, {0, 0, 0, 0, 0}};
    CHECK(fitViewFactors(v, faces, {true, false})[0].fits);
    CHECK(std::abs(v.others[0] - 0.25) < 1e-6 && std::abs(v.others[2] - 0.2) < 1e-12 && std::abs(v.others[3] - 0.6) < 1e-6);
    CHECK(v.beyond[0] == 0 && std::abs(v.beyond[1] - 0.8) < 1e-12);
    QTemporaryDir dir;
    QString error;
    CHECK(writeViewFactors(v, dir.filePath("job.vwf"), &error) && error.isEmpty());
    CHECK(QFile(dir.filePath("job.vwf")).size() == 88 + 48 + 72 + 48);
    const ViewFactors back = readViewFactors(dir.filePath("job.vwf"), faces, &error);
    CHECK(error.isEmpty() && back.version == v.version && back.self == v.self && back.others == v.others && back.beyond == v.beyond);
    // Not as many faces: refused, not read askew.
    readViewFactors(dir.filePath("job.vwf"), duct, &error);
    CHECK(error.endsWith("not ccx's view factors of 3 faces"));
}

CASE(a_ball_in_a_sphere_is_a_closed_cavity_and_starts_near_its_answer)
{
    QFile f(QString(GF_EXAMPLES) + "/ball-in-sphere/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    QString error;
    QJsonObject json = QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject();
    gf::core::Setup setup = gf::core::readSetup(json, &error);
    CHECK(error.isEmpty());
    gf::mesh::Recipe recipe{7, 2};
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/ball-in-sphere/ball.step", recipe, &error);
    gf::mesh::addGroupSets(mesh, setup, &error);
    CHECK(error.isEmpty());
    const std::vector<CavityFace> faces = cavityFaces(setup, mesh);
    double area = 0;
    for (const CavityFace &one : faces)
        area += one.area;
    CHECK(std::abs(area / (4 * std::numbers::pi * (100 + 400)) - 1) < 1e-3);
    CHECK(std::is_sorted(faces.begin(), faces.end(), [](const CavityFace &a, const CavityFace &b) {
        return std::pair(a.element, a.side) < std::pair(b.element, b.side);
    }));
    const std::vector<Cavity> found = cavities(setup, mesh);
    CHECK(found.size() == 1 && found[0].name == "Between" && found[0].closed && found[0].openEdges == 0);
    // 200 W made in it: 1412.9 K (1/e1 + (A1/A2)(1/e2 - 1) by hand). ccx finds
    // that from anywhere between 0.7 and 1.5 times it.
    setup.steps[0].loads[0].heat = 200000;
    const std::vector<double> starts = balancedSolids(setup, setup.steps[0], mesh);
    CHECK(starts.size() == size_t(mesh.points.front().grid->GetNumberOfPoints()));
    const auto [least, most] = std::minmax_element(starts.begin(), starts.end());
    CHECK(*least == 300 && std::abs(*most / 1412.9 - 1) < 0.1);
    // Cooled by a film instead, held nowhere: the heat has to find its way out
    // through the shell, 2000 mW / (4 pi 26^2 mm^2 x 0.01) over its 300 K.
    gf::core::Load film = setup.steps[0].loads.back();
    film.kind = gf::core::Load::Kind::Film;
    film.heat = 0.01;
    setup.steps[0].loads[0].heat = 2000;
    setup.steps[0].loads.back() = film;
    const std::vector<double> cooled = balancedSolids(setup, setup.steps[0], mesh);
    CHECK(!cooled.empty() && std::abs(*std::min_element(cooled.begin(), cooled.end()) - 323.5) < 1);
    CHECK(!cooled.empty() && std::abs(*std::max_element(cooled.begin(), cooled.end()) / 474.6 - 1) < 0.1);
    // Nothing held, and the cavity shut: nothing to settle at.
    setup.steps[0].loads.pop_back();
    CHECK(balancedSolids(setup, setup.steps[0], mesh).empty());
}

namespace {

int solveBall(const QString &study, const QString &examples, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *f : {"ball.step", "study.json"})
        QFile::copy(examples + "/ball-in-sphere/" + f, out + "/" + f);
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.setWorkingDirectory(out);
    p.start(study, {"run", "."});
    p.waitForFinished(600000);
    std::printf("%s", p.readAllStandardOutput().constData());
    CHECK(p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0);
    const QString run = out + "/steps/solve/runs/1/";
    QFile json(run + "results/results.json");
    CHECK(json.open(QIODevice::ReadOnly));
    const QJsonObject heat = QJsonDocument::fromJson(json.readAll()).object()["heat"].toObject();
    // What is made in the ball is what it gives off, what the shell takes in,
    // and what goes out through the shell.
    const QJsonArray among = heat["cavities"].toArray();
    CHECK(among.size() == 2);
    for (const QJsonValue &v : among)
        CHECK(std::abs(v["heat in"].toDouble() / (v["group"] == "Shell inside" ? 2000 : -2000) - 1) < 1e-3);
    CHECK(std::abs(heat["held"][0]["heat in"].toDouble() / -2000 - 1) < 1e-3);
    // The ball: by hand, with what the shell's wall takes to pass it on.
    QFile frd(run + "work/job.frd");
    CHECK(frd.open(QIODevice::ReadOnly));
    double hottest = 0;
    bool temperatures = false;
    while (!frd.atEnd()) {
        const QByteArray line = frd.readLine();
        if (line.startsWith(" -4"))
            temperatures = line.contains("NDTEMP");
        else if (line.startsWith(" -1") && temperatures)
            hottest = std::max(hottest, line.mid(13, 12).trimmed().toDouble());
    }
    const double pi = std::numbers::pi, shell = 300 + 2000 / (4 * pi * 50) * (1. / 20 - 1. / 26);
    const double surface = std::pow(std::pow(shell, 4) + 2000 / (400 * pi) / 5.670374419e-11 * (1 / 0.8 + 0.25 * (1 / 0.6 - 1)), 0.25);
    const double middle = surface + 2000 / (8 * pi * 50 * 10);  // Q / (8 pi k R)
    std::printf("  (the ball's middle at %.2f K, by hand %.2f)\n", hottest, middle);
    CHECK(std::abs(hottest - middle) < 0.2);
    CHECK(!QFile::exists(run + "work/job.vwf"));
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && QString(argv[1]) == "--ball")
        return solveBall(argv[2], argv[3], argv[4]);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
