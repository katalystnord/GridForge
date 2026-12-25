// Moments on faces, and forces through a point off them (study spec 4.6): what
// the nodes are given adds up to them exactly, whatever the elements and the
// faces; what the set-up takes and refuses; the steps after. With "--solved
// GF_STUDY EXAMPLES OUT" the real ccx turns and bends a round shaft, held to the
// answers by hand up to its loaded end.

#include "calculix/DeckWriter.h"
#include "core/LoadChoice.h"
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
#include <map>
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

const QString kShaft = QString(GF_EXAMPLES) + "/turned-shaft";

QJsonObject studyAt(const QString &folder)
{
    QFile f(folder + "/study.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
}

// The shaft's set-up with these loads, a step each list.
QJsonObject withLoads(const std::vector<QJsonArray> &loads, const QJsonObject &inEach = {})
{
    QJsonObject setup = studyAt(kShaft)["setup"].toObject();
    QJsonArray steps;
    for (size_t k = 0; k < loads.size(); ++k) {
        QJsonObject step{{"name", QString("S%1").arg(k + 1)}, {"kind", "static"}, {"loads", loads[k]}, {"output", QJsonArray{"stress"}}};
        for (const QString &name : inEach.keys())
            step[name] = inEach[name];
        steps.append(step);
    }
    setup["steps"] = steps;
    return setup;
}

QJsonObject xyz(double x, double y, double z) { return {{"x", x}, {"y", y}, {"z", z}}; }
QJsonObject moment(const QString &group, double x, double y, double z) { return {{"group", group}, {"moment", xyz(x, y, z)}}; }
QJsonObject through(const QString &group, const QJsonObject &force, double x, double y, double z)
{
    return {{"group", group}, {"force", force}, {"at", xyz(x, y, z)}};
}

struct Shaft {
    gf::core::ResultsSeries mesh;
    std::map<long long, std::array<double, 3>> at;
};

const Shaft &shaft(int order)
{
    static std::map<int, Shaft> made;
    Shaft &s = made[order];
    if (s.mesh.points.empty()) {
        QString error;
        const gf::core::Setup setup = gf::core::readSetup(studyAt(kShaft)["setup"].toObject(), &error);
        s.mesh = gf::mesh::meshStep(kShaft + "/shaft.step", gf::mesh::Recipe{6, order}, &error);
        gf::mesh::addGroupSets(s.mesh, setup, &error);
        CHECK(error.isEmpty());
        vtkUnstructuredGrid *g = s.mesh.points[0].grid;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p)
            g->GetPoint(p, s.at[static_cast<long long>(g->GetPointData()->GetArray("node id")->GetTuple1(p))].data());
    }
    return s;
}

QString deckOf(const QJsonObject &setup, int order = 2)
{
    QString error;
    const gf::core::Setup s = gf::core::readSetup(setup, &error);
    CHECK(error.isEmpty());
    const QString deck = analysisInp(s, shaft(order).mesh, "mesh.inp", &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  %s\n", qPrintable(error));
    return deck;
}

using Forces = std::map<std::pair<long long, int>, double>;

// What each node has at the end of each step, as ccx takes its *CLOADs: one
// step's added up, a later step's in place of an earlier one's.
std::vector<Forces> forces(const QString &deck)
{
    std::vector<Forces> out;
    Forces now;
    for (const QString &step : deck.split("*STEP").mid(1)) {
        Forces here;
        bool in = false;
        for (const QString &line : step.split('\n')) {
            if (line.startsWith("**"))
                continue;
            if (line.startsWith('*')) {
                in = line.startsWith("*CLOAD");
                if (in && line.contains("OP=NEW"))
                    now.clear();
                continue;
            }
            const QStringList p = line.split(',');
            if (in && p.size() == 3)
                here[{p[0].toLongLong(), p[1].trimmed().toInt()}] += p[2].toDouble();
        }
        for (const auto &[at, f] : here)
            now[at] = f;
        out.push_back(now);
    }
    return out;
}

// Their sum, and their moment about a point.
std::array<double, 6> sum(const Forces &f, int order, std::array<double, 3> about)
{
    std::array<double, 6> s{};
    for (const auto &[at, v] : f) {
        const std::array<double, 3> x = shaft(order).at.at(at.first);
        const size_t d = size_t(at.second - 1), e = (d + 1) % 3, g = (d + 2) % 3;
        s[d] += v;
        s[3 + e] += (x[g] - about[g]) * v;  // r x F
        s[3 + g] -= (x[e] - about[e]) * v;
    }
    return s;
}

bool same(const std::array<double, 6> &a, const std::array<double, 6> &b, double off)
{
    for (size_t k = 0; k < 6; ++k)
        if (!(std::abs(a[k] - b[k]) <= off))
            return false;
    return true;
}

CASE(the_nodes_forces_add_up_to_the_moment_and_to_no_force)
{
    for (int order : {1, 2})
        for (const char *group : {"End", "Side"}) {
            const std::vector<Forces> f = forces(deckOf(withLoads({QJsonArray{moment(group, 3e5, -2e5, 1e5)}}), order));
            CHECK(f.size() == 1 && f[0].size() > 30);
            // About anywhere: a moment alone is the same about every point.
            CHECK(same(sum(f[0], order, {0, 0, 0}), {0, 0, 0, 3e5, -2e5, 1e5}, 0.05));
            CHECK(same(sum(f[0], order, {40, -70, 900}), {0, 0, 0, 3e5, -2e5, 1e5}, 0.05));
        }
}

CASE(a_force_through_a_point_turns_the_faces_about_their_middle)
{
    for (int order : {1, 2})
        for (const char *group : {"End", "Side"}) {
            const std::vector<Forces> f = forces(deckOf(withLoads({QJsonArray{through(group, {{"y", 40}, {"z", -500}}, 130, 80, -20)}}), order));
            // About the point itself there is the force and nothing more.
            CHECK(same(sum(f[0], order, {130, 80, -20}), {0, 40, -500, 0, 0, 0}, 0.05));
        }
    // Through the middle of the end: as spread evenly.
    const Forces even = forces(deckOf(withLoads({QJsonArray{QJsonObject{{"group", "End"}, {"force", xyz(0, 0, -500)}}}})))[0];
    const Forces middle = forces(deckOf(withLoads({QJsonArray{through("End", {{"z", -500}}, 100, 0, 0)}})))[0];
    double most = 0, off = 0;
    for (const auto &[at, v] : middle) {
        const auto was = even.find(at);
        off = std::max(off, std::abs(v - (was == even.end() ? 0 : was->second)));
        most = std::max(most, std::abs(v));
    }
    CHECK(most > 5 && off < 1e-3 * most);
}

CASE(a_later_step_changes_the_force_or_the_moment_alone)
{
    const QJsonObject side{{"group", "End"}, {"force", QJsonObject{{"y", 60}}}};
    const std::vector<Forces> f = forces(deckOf(withLoads({
        QJsonArray{moment("End", 1000, 0, 0), side},
        QJsonArray{moment("End", 0, 2000, 0)},
        QJsonArray{through("End", {{"z", -500}}, 130, 80, 0)},
        QJsonArray{side},
    })));
    CHECK(f.size() == 4);
    // An even force on this mesh acts 0.0015 mm off the middle: 0.09 N mm.
    const std::array<double, 3> middle{100, 0, 0};
    CHECK(same(sum(f[0], 2, middle), {0, 60, 0, 1000, 0, 0}, 0.2));
    CHECK(same(sum(f[1], 2, middle), {0, 60, 0, 0, 2000, 0}, 0.2));
    // (30, 80, 0) x (0, 0, -500), and the moment before it. The force along y is over.
    CHECK(same(sum(f[2], 2, middle), {0, 0, -500, -40000, 2000 + 15000, 0}, 0.05));
    CHECK(same(sum(f[3], 2, middle), {0, 60, 0, 0, 2000, 0}, 0.2));
}

CASE(it_may_swing_too)
{
    const QJsonArray table{QJsonArray{0, 0}, QJsonArray{0.001, 1}, QJsonArray{0.002, 0}};
    QJsonObject turned = moment("End", 1000, 0, 0);
    turned["over time"] = table;
    QJsonObject setup = withLoads({QJsonArray{turned}}, {{"kind", "response over time"}, {"modes", 5}, {"damping", 0.02},
                                                         {"over time", QJsonObject{{"duration", 0.01}, {"time step", 0.0001}}},
                                                         {"output", QJsonArray{"displacement"}}});
    QJsonObject materials = setup["materials"].toObject(), steel = materials["Steel"].toObject(), values = steel["values"].toObject();
    values["Density"] = 7.85e-9;
    steel["values"] = values;
    materials["Steel"] = steel;
    setup["materials"] = materials;
    const QString deck = deckOf(setup);
    CHECK(deck.contains("*CLOAD, AMPLITUDE=L1\n"));
    CHECK(same(sum(forces(deck).back(), 2, {0, 0, 0}), {0, 0, 0, 1000, 0, 0}, 0.001));
}

CASE(what_turns_nothing_is_refused)
{
    auto refused = [](const QJsonObject &load) {
        QString error;
        gf::core::readSetup(withLoads({QJsonArray{load}}), &error);
        return error;
    };
    CHECK(refused(moment("End", 1, 0, 0)).isEmpty());
    CHECK(refused(moment("End", 0, 0, 0)).contains("nothing is turned"));
    CHECK(refused(moment("Shaft", 1, 0, 0)).contains("a moment turns faces; group \"Shaft\" has none"));
    CHECK(refused({{"group", "End"}, {"force", QJsonObject{{"z", 1}}}, {"at", QJsonObject{{"x", 1}}}}).contains("needs x, y and z"));
    CHECK(refused({{"group", "End"}, {"pressure", 1}, {"at", xyz(1, 2, 3)}}).contains("a point to act through is for a force"));
    QJsonObject wrong = moment("End", 0, 5, 0);
    wrong["direction"] = "+x";
    CHECK(refused(wrong).contains("says +x, but its moment has y 5"));
}

CASE(a_moment_and_a_point_are_given_and_changed_in_a_study)
{
    using gf::core::LoadChoice;
    QString error;
    LoadChoice c;
    c.kind = LoadChoice::Kind::Moment;
    c.group = "End";
    c.direction.from = gf::core::Direction::From::Axis;
    c.direction.axis = 0;
    c.direction.reversed = true;
    CHECK(gf::core::entryOf(c, &error).isEmpty() && error == "a moment of 0 does nothing");
    c.magnitude = 250;
    QJsonObject entry = gf::core::entryOf(c, &error);
    CHECK(entry == QJsonObject({{"group", "End"}, {"moment", QJsonObject{{"x", -250}}}, {"direction", "-x"}}));
    LoadChoice back = gf::core::choiceOf(entry);
    CHECK(back.kind == LoadChoice::Kind::Moment && back.magnitude == 250 && back.direction.reversed && !back.through);
    c.kind = LoadChoice::Kind::Force;
    c.through = true;
    c.at = {1, 2, 3};
    entry = gf::core::entryOf(c, &error);
    CHECK(entry["at"].toObject() == xyz(1, 2, 3) && entry["force"].toObject() == QJsonObject({{"x", -250}}));
    back = gf::core::choiceOf(entry);
    CHECK(back.through && back.at.x == 1 && back.at.y == 2 && back.at.z == 3);

    QTemporaryDir dir;
    const QString study = dir.path() + "/shaft";
    CHECK(QDir().mkpath(study) && QFile::copy(kShaft + "/study.json", study + "/study.json")
          && QFile::copy(kShaft + "/shaft.step", study + "/shaft.step"));
    CHECK(gf::core::editStudy(study, "load:0:0", {{"x", 7000.0}}, &error) && error.isEmpty());
    CHECK(gf::core::editStudy(study, "load:1:0", {{"at:y", 90.0}, {"z", -400.0}}, &error) && error.isEmpty());
    CHECK(!gf::core::editStudy(study, "load:1:0", {{"at:y", std::nullopt}}, &error) && error.contains("needs x, y and z"));
    const gf::core::Study read = gf::core::readStudy(study, &error);
    CHECK(read.setup.steps[0].loads[0].vector.x == 7000);
    CHECK(read.setup.steps[1].loads[0].at == (std::array<double, 3>{130, 90, 0}) && read.setup.steps[1].loads[0].vector.z == -400);
    CHECK(gf::core::editableFields(read, "load:1:0").size() == 6);
    QStringList words;
    std::function<void(const gf::core::OutlineItem &)> walk = [&](const gf::core::OutlineItem &i) {
        words << i.title + ": " + i.detail;
        for (const auto &child : i.children)
            walk(child);
    };
    for (const auto &i : gf::core::studyOutline(read))
        walk(i);
    CHECK(words.contains("Moment: End: 7000 N mm about +x"));
    CHECK(words.contains("Force: End: 400 N along -z, through x 130, y 90, z 0"));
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
    constexpr double pi = std::numbers::pi, r = 10, L = 100, E = 210000, G = E / 2.6, J = pi * r * r * r * r / 2, I = J / 2;
    Solved s = solve(gfStudy, examples + "/turned-shaft", "shaft.step", out + "/shaft", studyAt(examples + "/turned-shaft"));
    const double T[2] = {1e5, -500 * 80}, F[2] = {0, -500};
    for (int k = 0; k < 2; ++k) {
        vtkUnstructuredGrid *g = s.at(k + 1);
        vtkDataArray *stress = g->GetPointData()->GetArray("STRESS"), *u = g->GetPointData()->GetArray("DISP");
        CHECK(stress && u);
        if (!stress || !u)
            return 1;
        double bent = 0, sheared = 0, edge = 0, near = 1e300;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            double x[3], t[6], d[3];
            g->GetPoint(p, x);
            stress->GetTuple(p, t);  // xx yy zz xy yz zx
            u->GetTuple(p, d);
            // Past the root's hold, the loaded end with it. The force's own
            // shear, up to 1.4 of its mean 1.6 MPa, is not in this theory.
            if (x[0] >= 20) {
                bent = std::max(bent, std::abs(t[0] - F[k] * (x[0] - 130) * x[2] / I));
                sheared = std::max({sheared, std::abs(t[3] + T[k] * x[2] / J), std::abs(t[5] - T[k] * x[1] / J)});
            }
            if (const double off = std::hypot(x[0] - L, x[1] - r, x[2]); off < near) {
                near = off;
                edge = d[2];
            }
        }
        const double hand = T[k] * L / (G * J) * r + F[k] * L * L * L / (3 * E * I) + F[k] * 30 * L * L / (2 * E * I);
        std::printf("step %d: the end's edge moves %g mm, by hand %g; bending stress off by %g MPa at most, shear by %g, of %g and %g\n", k + 1,
                    edge, hand, bent, sheared, std::abs(F[k]) * 110 * r / I, std::abs(T[k]) * r / J);
        CHECK(near < 0.01 && std::abs(edge / hand - 1) < 0.003);
        CHECK(bent < 2 && sheared < (k == 0 ? 1.5 : 3.5));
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
