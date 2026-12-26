// A loaded part shaken (study spec 4.12, 4.13): a frequency response or a response over
// time after static steps, about the part as their loads leave it. With "--solved
// GF_STUDY EXAMPLES OUT", a pulled beam shaken and shocked by the real ccx, held to the
// beam's equation; with "--joint", a bolted joint, held to a steady pull.

#include "calculix/FrequencyResponse.h"
#include "calculix/DeckWriter.h"
#include "core/Setup.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"
#include "core/TimeTable.h"
#include "core/LoadChoice.h"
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

#include <vtkDataArray.h>
#include <vtkHDFReader.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkSmartPointer.h>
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

QJsonObject example(const char *name)
{
    QFile f(QString(GF_EXAMPLES) + "/" + name + "/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    return QJsonDocument::fromJson(f.readAll()).object();
}

QJsonObject pulled(double by) { return QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"x", by}}}}; }

// An example's study with its one step shaking the part as the loads leave it.
QJsonObject loaded(const char *name, const QJsonArray &loads, const QJsonObject &changed = {})
{
    QJsonObject study = example(name), setup = study["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
    step["preload"] = true;
    for (const QString &key : changed.keys())
        changed[key].isNull() ? step.remove(key) : void(step[key] = changed[key]);
    setup["steps"] = QJsonArray{QJsonObject{{"name", "Pull"}, {"kind", "static"}, {"loads", loads}, {"output", QJsonArray{"displacement", "stress"}}}, step};
    study["setup"] = setup;
    return study;
}

CASE(what_shakes_a_part_follows_static_steps_as_their_loads_leave_it)
{
    QString error;
    for (const char *name : {"shaken-beam", "shocked-beam"}) {
        auto read = [&](const QJsonObject &study) { return gf::core::readSetup(study["setup"].toObject(), &error); };
        const gf::core::Setup s = read(loaded(name, {pulled(20000)}));
        CHECK(error.isEmpty() && s.steps.size() == 2 && s.steps[1].preload);
        read(loaded(name, {pulled(20000)}, {{"preload", QJsonValue()}}));
        CHECK(error.contains("steps[1]: a ") && error.contains("give it \"preload\": true"));
        read(loaded(name, {pulled(20000)}, {{"supports", QJsonArray{QJsonObject{{"group", "Tip"}, {"fixed", true}}}}}));
        CHECK(error.contains("steps[1].supports: a preloaded part held anew is not checked yet"));
        // First, it has nothing before it.
        QJsonObject setup = loaded(name, {pulled(20000)})["setup"].toObject();
        const QJsonArray steps = setup["steps"].toArray();
        setup["steps"] = QJsonArray{steps[1]};
        gf::core::readSetup(setup, &error);
        CHECK(error.contains("steps[0].preload: the loads of the steps before"));
        setup["steps"] = QJsonArray{steps[0], steps[1], QJsonObject{{"name", "After"}, {"kind", "static"}}};
        gf::core::readSetup(setup, &error);
        CHECK(error.contains("steps[2]: a ") && error.contains("is the last step"));
    }
}

CASE(both_of_its_steps_are_about_the_loaded_part)
{
    QString error;
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/shaken-beam/beam.step", gf::mesh::Recipe{8, 2}, &error);
    gf::mesh::addGroupSets(mesh, gf::core::readSetup(example("shaken-beam")["setup"].toObject(), &error), &error);
    for (const char *name : {"shaken-beam", "shocked-beam"}) {
        gf::core::Setup s = gf::core::readSetup(loaded(name, {pulled(20000)})["setup"].toObject(), &error);
        const QString deck = analysisInp(s, mesh, "mesh.inp", &error);
        CHECK(error.isEmpty() && deck.count("*STEP") == 3 && deck.count("*STEP, PERTURBATION") == 2 && deck.indexOf("*STATIC") < deck.indexOf("*FREQUENCY"));
        s.steps[1].preload = false;
        s.steps.erase(s.steps.begin());
        CHECK(!analysisInp(s, mesh, "mesh.inp", &error).contains("PERTURBATION") && error.isEmpty());
        CHECK(needsRepairs(s).isEmpty());
        // Parts in contact: what presses them together first, and a ccx that does it right.
        gf::core::Contact c;
        c.dependent = "Tip";
        c.independent = "Root";
        c.stiffness = 1e6;
        s.contacts.push_back(c);
        CHECK(analysisInp(s, mesh, "mesh.inp", &error).isEmpty() && error.contains("of parts in contact needs a static step before it"));
        CHECK(needsRepairs(s).startsWith("step " + s.steps.back().name + ": shaking parts in contact"));
        s = gf::core::readSetup(loaded(name, {pulled(20000)})["setup"].toObject(), &error);
        s.contacts.push_back(c);
        CHECK(analysisInp(s, mesh, "mesh.inp", &error).contains("*CONTACT PAIR") && error.isEmpty());
        s.contacts[0].mortar = true;
        CHECK(analysisInp(s, mesh, "mesh.inp", &error).isEmpty() && error.contains("with mortar contact cannot be"));
        s.steps.pop_back();
        CHECK(needsRepairs(s).isEmpty());
    }
}

CASE(only_the_swing_is_kept_and_its_times_are_from_its_start)
{
    FrdFile frd;
    for (const auto &[kind, value] : {std::pair{0, 1.0}, {2, 296.1}, {2, 395.7}, {1, 1.0004}, {1, 1.0008}, {1, 1.001}}) {
        FrdDataset d;
        d.analysisType = kind;
        d.value = value;
        frd.datasets.push_back(d);
    }
    keepWhatFollowsTheModes(frd);
    CHECK(frd.datasets.size() == 3 && frd.datasets[0].value == 1.0004);
    keepWhatFollowsTheModes(frd);  // none to follow: all of it
    CHECK(frd.datasets.size() == 3);
    gf::core::ResultsSeries series;
    series.points.resize(3);
    gf::core::OverTime over;
    over.duration = 0.001;
    over.timeStep = 0.0001;
    over.keepEvery = 0.0004;
    timesFromTheShaking(series, over);
    CHECK(std::abs(series.points[0].time - 0.0004) < 1e-12 && std::abs(series.points[1].time - 0.0008) < 1e-12 && series.points[2].time == 0.001);
}

CASE(a_study_gets_loads_before_its_shaking_or_shaking_after_its_loads)
{
    using namespace gf::core;
    QTemporaryDir dir;
    const QString study = dir.path() + "/beam";
    QString error;
    CHECK(createStudy(study, QString(GF_EXAMPLES) + "/shaken-beam/beam.step", 8, &error));
    CHECK(addFaceGroup(study, "Root", {1}, &error) && addFaceGroup(study, "Tip", {2}, &error));
    CHECK(addItem(study, "step:0", pulled(20000), &error) == "load:0:0");
    // After loads, about the part as they leave it.
    CHECK(!addStep(study, "Load", &error, kFrequencyResponse) || error.isEmpty());
    Study s = readStudy(study, &error);
    if (s.setup.steps.size() == 1) {  // "Load" is the first step's own name
        CHECK(error.isEmpty() && addStep(study, "Shaken", &error, kFrequencyResponse));
        s = readStudy(study, &error);
    }
    CHECK(error.isEmpty() && s.setup.steps.size() == 2 && s.setup.steps[1].response && s.setup.steps[1].preload && s.setup.steps[0].loads.size() == 1);
    QStringList details;
    for (const OutlineItem &item : studyOutline(s))
        for (const OutlineItem &child : item.children)
            details << child.detail;
    CHECK(details.join('\n').contains("frequency response, 10 to 1000 Hz, damping 0.02, preloaded by the steps before"));
    // The loads' step gone, nothing is before it.
    CHECK(deleteStep(study, 0, &error));
    s = readStudy(study, &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 1 && !s.setup.steps[0].preload && !s.setupJson["steps"].toArray()[0].toObject().contains("preload"));
    // A static step added goes before it.
    CHECK(addStep(study, "Pull", &error, "static"));
    s = readStudy(study, &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 2 && s.setup.steps[0].name == "Pull" && s.setup.steps[1].preload);
    CHECK(!addStep(study, "Pull", &error, "static") && error == "there is a step named Pull already");
    CHECK(!addStep(study, "Rings", &error, "frequency") && error == "a frequency response step is the last step of its study");
    // With parts that touch too.
    CHECK(addItem(study, "step:0", pulled(20000), &error) == "load:0:0");
    Contact c;
    c.dependent = "Tip";
    c.independent = "Root";
    c.stiffness = 1e6;
    CHECK(addContact(study, c, &error));
    CHECK(addStep(study, "More", &error, "static"));
    s = readStudy(study, &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 3 && s.setup.steps[1].name == "More" && s.setup.steps[2].preload);
}

CASE(a_load_taken_to_another_step_leaves_its_tables_behind)
{
    using namespace gf::core;
    LoadChoice c;
    c.kind = LoadChoice::Kind::Unbalance;
    c.magnitude = 5;
    c.lag = 90;
    c.shares = {{20, 1}, {500, 2}};
    c.byFrequency = true;
    LoadChoice now = carried(c, false);
    CHECK(now.kind == LoadChoice::Kind::Force && now.magnitude == 5 && now.lag == 0 && now.shares.empty() && !now.byFrequency);
    CHECK(carried(c, true).kind == LoadChoice::Kind::Unbalance);
    c.kind = LoadChoice::Kind::Move;
    CHECK(carried(c, true).kind == LoadChoice::Kind::Force && carried(c, false).kind == LoadChoice::Kind::Move);
}

// The beam by hand, 200 x 10 x 16 mm, pulled along: Euler-Bernoulli's clamped-free
// modes as they are without the pull, coupled by it (the pull times the slopes'
// products), and made single again by Jacobi's rotations.
constexpr double kLength = 200, kArea = 160, kInertia = 16 * 1000 / 12.0, kYoung = 210000, kDensity = 7.85e-9;
constexpr int kModes = 6;
struct Mode {
    double w = 0, tip = 0, mean = 0;  // rad/s; its size at the end, and on average, its mean square 1
};
std::vector<Mode> modesByHand(double pull)
{
    const double beta[kModes] = {1.8751040687, 4.6940911330, 7.8547574382, 10.9955407349, 14.1371683910, 17.2787595321};
    double k[kModes][kModes] = {}, v[kModes][kModes] = {}, tip[kModes], mean[kModes];
    const double mass = kDensity * kArea;
    auto slope = [&](int n, double x) {
        const double b = beta[n], sigma = (std::cosh(b) + std::cos(b)) / (std::sinh(b) + std::sin(b));
        return b / kLength * (std::sinh(b * x) + std::sin(b * x) - sigma * (std::cosh(b * x) - std::cos(b * x)));
    };
    for (int i = 0; i < kModes; ++i) {
        const double b = beta[i], sigma = (std::cosh(b) + std::cos(b)) / (std::sinh(b) + std::sin(b));
        tip[i] = i % 2 == 0 ? 2 : -2;
        mean[i] = 2 * sigma / b;
        v[i][i] = 1;
        for (int j = 0; j < kModes; ++j) {
            constexpr int n = 2000;  // Simpson's rule
            double sum = 0;
            for (int q = 0; q <= n; ++q)
                sum += (q == 0 || q == n ? 1 : q % 2 ? 4 : 2) * slope(i, double(q) / n) * slope(j, double(q) / n);
            k[i][j] = pull / mass * sum / (3 * n) + (i == j ? std::pow(b / kLength, 4) * kYoung * kInertia / mass : 0);
        }
    }
    for (int sweep = 0; sweep < 50; ++sweep)
        for (int p = 0; p < kModes; ++p)
            for (int q = p + 1; q < kModes; ++q) {
                const double angle = 0.5 * std::atan2(2 * k[p][q], k[q][q] - k[p][p]), c = std::cos(angle), s = std::sin(angle);
                for (int r = 0; r < kModes; ++r) {
                    const double a = k[r][p], b = k[r][q];
                    k[r][p] = c * a - s * b, k[r][q] = s * a + c * b;
                }
                for (int r = 0; r < kModes; ++r) {
                    const double a = k[p][r], b = k[q][r];
                    k[p][r] = c * a - s * b, k[q][r] = s * a + c * b;
                    const double e = v[r][p], f = v[r][q];
                    v[r][p] = c * e - s * f, v[r][q] = s * e + c * f;
                }
            }
    std::vector<Mode> out(kModes);
    for (int n = 0; n < kModes; ++n) {
        out[size_t(n)].w = std::sqrt(k[n][n]);
        for (int r = 0; r < kModes; ++r) {
            out[size_t(n)].tip += v[r][n] * tip[r];
            out[size_t(n)].mean += v[r][n] * mean[r];
        }
    }
    std::sort(out.begin(), out.end(), [](const Mode &a, const Mode &b) { return a.w < b.w; });
    return out;
}
double swingByHand(const std::vector<Mode> &modes, double push, double hz, double damping)
{
    const double w = 2 * std::numbers::pi * hz;
    std::complex<double> sum = 0;
    for (const Mode &m : modes)
        sum += push * m.tip * m.tip / (kDensity * kArea * kLength * std::complex<double>(m.w * m.w - w * w, 2 * damping * m.w * w));
    return std::abs(sum);
}

int solvePulled(const QString &gfStudy, const QString &examples, const QString &out)
{
    // Weight added to the pull bends the beam but does not make it stiffer: were any of
    // it left in the shaking, the swing would show it: ccx lets a gravity before a swing
    // over time swing it again, unless it is ended (2026-12-26); in z, for one the way of the
    // shock's own is replaced by that. And a beam on springs at its end,
    // shaken alone and after a pull too small to tell.
    QJsonObject resting = example("shaken-beam"), barely = loaded("shaken-beam", {pulled(0.001)});
    for (QJsonObject *study : {&resting, &barely}) {
        QJsonObject setup = (*study)["setup"].toObject();
        QJsonArray supports = setup["supports"].toArray();
        supports.append(QJsonObject{{"group", "Tip"}, {"elastic", QJsonObject{{"stiffness", 1}}}});
        setup["supports"] = supports;
        (*study)["setup"] = setup;
    }
    const std::vector<std::pair<QString, QJsonObject>> studies{
        {"pulled", loaded("shaken-beam", {pulled(20000), QJsonObject{{"gravity", QJsonObject{{"y", 490500}}}}})},
        {"shocked", loaded("shocked-beam", {pulled(20000), QJsonObject{{"gravity", QJsonObject{{"z", 490500}}}}})}, {"resting", resting}, {"barely", barely}};
    std::vector<QProcess> runs(studies.size());
    for (size_t k = 0; k < studies.size(); ++k) {
        const QString folder = out + "/" + studies[k].first;
        QDir(folder).removeRecursively();
        QDir().mkpath(folder);
        QFile file(folder + "/study.json");
        CHECK(QFile::copy(examples + "/shaken-beam/beam.step", folder + "/beam.step") && file.open(QIODevice::WriteOnly)
              && file.write(QJsonDocument(studies[k].second).toJson()) > 0);
        file.close();
        runs[k].setProcessChannelMode(QProcess::MergedChannels);
        runs[k].start(gfStudy, {"run", folder});
    }
    std::vector<gf::core::TimeTable> tables;
    std::vector<QJsonObject> reports;
    for (size_t k = 0; k < studies.size(); ++k) {
        CHECK(runs[k].waitForFinished(500000) && runs[k].exitCode() == 0);
        const QString results = out + "/" + studies[k].first + "/steps/solve/runs/1/results/";
        QFile json(results + "results.json"), csv(results + (k == 1 ? "over-time.csv" : "over-frequency.csv"));
        if (!json.open(QIODevice::ReadOnly) || !csv.open(QIODevice::ReadOnly)) {
            std::printf("%s\n", runs[k].readAll().constData());
            CHECK(!"solved");
            return 1;
        }
        QString error;
        reports.push_back(QJsonDocument::fromJson(json.readAll()).object());
        tables.push_back(gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &error));
        CHECK(error.isEmpty() && tables.back().rows() > 30);
    }
    const std::vector<Mode> free = modesByHand(0), tight = modesByHand(20000);
    const double first = tight[0].w / (2 * std::numbers::pi);
    const QJsonObject response = reports[0]["response"].toObject(), peak = response["peaks"].toArray()[0].toObject();
    std::printf("pulled: rings at %g Hz, by hand %g (unpulled %g)\n", response["natural frequencies"].toArray()[0].toDouble(), first, free[0].w / (2 * std::numbers::pi));
    CHECK(std::abs(response["natural frequencies"].toArray()[0].toDouble() / first - 1) < 0.01);
    std::printf("its peak: %g mm, by hand %g (unpulled %g)\n", peak["most"].toDouble(), swingByHand(tight, 10, first, 0.02),
                swingByHand(free, 10, free[0].w / (2 * std::numbers::pi), 0.02));
    CHECK(std::abs(peak["most"].toDouble() / swingByHand(tight, 10, first, 0.02) - 1) < 0.01);
    CHECK(tables[0].columns[0][0] == 20 && std::abs(tables[0].columns[1][0] / swingByHand(tight, 10, 20, 0.02) - 1) < 0.01);
    // The swing's forces alone, not the pull: 10 N shakes it, 20000 N pulled.
    CHECK(reports[0]["notes"].toArray().size() == 2
          && reports[0]["notes"].toArray()[0].toString().contains("of the 10 N that push the part")
          && reports[0]["notes"].toArray()[1].toString().contains("what is told is the swing alone"));
    const QJsonObject held = response["peaks"].toArray()[2].toObject();
    std::printf("its root holds %g N\n", held["most"].toDouble());
    CHECK(held["quantity"] == "force in Root" && held["most"].toDouble() > 300 && held["most"].toDouble() < 450);

    const gf::core::TimeTable &t = tables[1];
    CHECK(t.rows() == 75 && std::abs(t.columns[0][0] - 0.0004) < 1e-12 && std::abs(t.columns[0].back() - 0.03) < 1e-12);
    QString error;
    const gf::core::ShareOverTime share = gf::core::readSetup(example("shocked-beam")["setup"].toObject(), &error).steps[0].loads[0].share;
    constexpr double dt = 1e-6;
    std::vector<double> hand(size_t(std::lround(0.03 / dt)) + 1);
    for (const Mode &m : tight) {
        double q = 0, v = 0;
        for (size_t k = 1; k < hand.size(); ++k) {
            v += dt * (147150 * gf::core::valueOverTime(share, double(k - 1) * dt, 1) * m.mean - 2 * 0.02 * m.w * v - m.w * m.w * q);
            q += dt * v;
            hand[k] += m.tip * q;
        }
    }
    double most = 0, solved = 0, off = 0;
    for (size_t k = 0; k < t.rows(); ++k) {
        const double h = std::abs(hand[size_t(std::lround(t.columns[0][k] / dt))]);
        most = std::max(most, h), solved = std::max(solved, t.columns[1][k]), off = std::max(off, std::abs(t.columns[1][k] - h));
    }
    std::printf("pulled and shocked: %g mm, by hand %g, never further off than %g\n", solved, most, off);
    CHECK(std::abs(solved / most - 1) < 0.01 && off < 0.02 * most);

    double apart = 0;
    CHECK(tables[2].rows() == tables[3].rows());
    for (size_t k = 0; k < std::min(tables[2].rows(), tables[3].rows()); ++k)
        apart = std::max(apart, std::abs(tables[3].columns[1][k] / tables[2].columns[1][k] - 1));
    std::printf("on springs: rings at %g Hz, after a pull of nothing %g; the swings apart by %g of them at the most\n", reports[2]["response"].toObject()["natural frequencies"].toArray()[0].toDouble(),
                reports[3]["response"].toObject()["natural frequencies"].toArray()[0].toDouble(), apart);
    CHECK(apart < 1e-3);
    return failures == 0 ? 0 : 1;
}

// Two plates and a bolt, held by contact alone, tightened; then 20 N, shaking them far
// below their first natural frequency (20 kHz) and put on and left to settle, both of
// which must move them as a steady 20 N does. That is taken between two steady pulls:
// the parts settle by some 4e-6 mm in the step after the tightening, whatever its load.
// The released ccx moves them a 55th of it, without a word (tools/ccx-patches).
int solveJoint(const QString &gfStudy, const QString &examples, const QString &out)
{
    const QJsonObject joint = example("bolted-joint");
    const QJsonObject tighten = joint["setup"].toObject()["steps"].toArray()[0].toObject();
    auto pull = [](const char *name, double by) {
        return QJsonObject{{"name", name}, {"kind", "static"}, {"output", QJsonArray{"displacement"}},
                           {"loads", QJsonArray{QJsonObject{{"group", "Upper edge"}, {"force", QJsonObject{{"z", by}}}}}}};
    };
    QJsonObject shaken = pull("Shaken", 20), settling = shaken;
    for (QJsonObject *s : {&shaken, &settling})
        (*s)["preload"] = true, (*s)["modes"] = 30;
    shaken["kind"] = "frequency response", shaken["from"] = 5, shaken["to"] = 500, shaken["damping"] = 0.02;
    settling["kind"] = "response over time", settling["damping"] = 0.3;
    settling["over time"] = QJsonObject{{"duration", 0.002}, {"time step", 5e-6}, {"keep every", 0.0001}};
    const std::vector<std::pair<QString, QJsonArray>> studies{
        {"steady", {tighten, pull("Pull", 20), pull("Pull more", 40)}}, {"shaken", {tighten, shaken}}, {"settling", {tighten, settling}}};
    std::vector<QProcess> runs(studies.size());
    for (size_t k = 0; k < studies.size(); ++k) {
        const QString folder = out + "/" + studies[k].first;
        QDir(folder).removeRecursively();
        QDir().mkpath(folder);
        QJsonObject study = joint, setup = study["setup"].toObject(), materials = setup["materials"].toObject();
        materials["Steel"] = QJsonObject{{"values", QJsonObject{{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"Density", 7.85e-9}}}};
        setup["materials"] = materials;
        setup["steps"] = studies[k].second;
        study["setup"] = setup;
        QFile file(folder + "/study.json");
        CHECK(QFile::copy(examples + "/bolted-joint/joint.step", folder + "/joint.step") && file.open(QIODevice::WriteOnly)
              && file.write(QJsonDocument(study).toJson()) > 0);
        file.close();
        runs[k].setProcessChannelMode(QProcess::MergedChannels);
        runs[k].start(gfStudy, {"run", folder});
    }
    double moved[3] = {};
    for (size_t k = 0; k < studies.size(); ++k) {
        const bool ended = runs[k].waitForFinished(500000) && runs[k].exitCode() == 0;
        const QString results = out + "/" + studies[k].first + "/steps/solve/runs/1/results/";
        CHECK(ended);
        if (!ended) {
            std::printf("%s\n", runs[k].readAll().constData());
            return 1;
        }
        QFile json(results + "results.json");
        CHECK(json.open(QIODevice::ReadOnly));
        const QJsonObject report = QJsonDocument::fromJson(json.readAll()).object();
        CHECK(report["solver"].toString().endsWith("with GridForge's repairs"));
        CHECK(report["bolts"][0]["steps"].toArray().size() == (k == 0 ? 3 : 1));
        if (k == 0) {
            auto reader = vtkSmartPointer<vtkHDFReader>::New();
            reader->SetFileName((results + "results.vtkhdf").toUtf8().constData());
            reader->UpdateInformation();
            std::vector<std::array<double, 3>> at[2];
            for (int s = 0; s < 2; ++s) {
                reader->UpdateTimeStep(2 + s);
                auto *parts = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
                auto *grid = parts ? vtkUnstructuredGrid::SafeDownCast(parts->GetPartition(0, 0)) : nullptr;
                vtkDataArray *u = grid ? grid->GetPointData()->GetArray("DISP") : nullptr;
                CHECK(u);
                for (vtkIdType p = 0; u && p < u->GetNumberOfTuples(); ++p)
                    at[s].push_back({u->GetComponent(p, 0), u->GetComponent(p, 1), u->GetComponent(p, 2)});
            }
            for (size_t p = 0; p < std::min(at[0].size(), at[1].size()); ++p)
                moved[0] = std::max(moved[0], std::hypot(at[1][p][0] - at[0][p][0], at[1][p][1] - at[0][p][1], at[1][p][2] - at[0][p][2]));
            continue;
        }
        QFile csv(results + (k == 1 ? "over-frequency.csv" : "over-time.csv"));
        QString error;
        CHECK(csv.open(QIODevice::ReadOnly));
        const gf::core::TimeTable t = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &error);
        CHECK(error.isEmpty() && t.rows() > 5);
        if (t.rows())
            moved[k] = k == 1 ? t.columns[1].front() : t.columns[1].back();
        CHECK(report["notes"].toVariant().toStringList().join(' ').contains("taken to stay so"));
    }
    std::printf("a bolted joint under 20 N: steady %g mm, shaken slowly %g, settled %g\n", moved[0], moved[1], moved[2]);
    // 30 modes lack a little of it, never more: 6 % here, 4 with 100.
    CHECK(moved[1] < moved[0] && moved[1] > 0.92 * moved[0]);
    CHECK(std::abs(moved[2] / moved[1] - 1) < 1e-3);
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && QString(argv[1]) == "--solved")
        return solvePulled(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--joint")
        return solveJoint(argv[2], argv[3], argv[4]);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
