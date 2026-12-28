// A hyperfoam fitted to a measured compression test (core/FoamFit, docs/foams.md): the stress held to
// the hand answer ccx itself was held to (fixtures/calculix/box-foam), a known foam's own
// curve giving back its terms, and what is no such curve refused.

#include "core/FoamFit.h"
#include "core/Study.h"
#include "core/StudyEdit.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>
#include <functional>

using namespace gf::core;

namespace {

int failures = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

// Pressed step by step to `most`; `scatter` of the stress, up and down by turns.
std::vector<std::array<double, 2>> curveOf(const std::vector<FoamTerm> &terms, double most, double scatter = 0)
{
    std::vector<std::array<double, 2>> rows{{0, 0}};
    for (int i = 1; i <= 60; ++i) {
        const double strain = most * i / 60;
        rows.push_back({strain, -foamStress(terms, 1 - strain) * (1 + (i % 2 ? scatter : -scatter))});
    }
    return rows;
}

const std::vector<FoamTerm> kFoam{{0.164, 8.88, 0}, {2.3e-5, -4.8, 0}};

void the_stress_is_the_one_ccx_gave()
{
    CHECK(std::abs(foamStress({{0.164, 8.88, 0.1}}, 0.7) + 0.0702070912) < 1e-9);
    CHECK(std::abs(foamStress({{0.164, 8.88, 0.1}}, 1)) < 1e-15);
    // Small strains: Young's modulus is 2 mu (1 + nu).
    CHECK(std::abs(foamStress({{0.164, 8.88, 0.1}}, 1 - 1e-6) / -1e-6 / (2 * 0.164 * 1.1) - 1) < 1e-4);
}

void a_known_foams_curve_gives_back_its_terms()
{
    QString error;
    for (int terms : {0, 2}) {
        const auto fit = fitFoam(curveOf(kFoam, 0.8), 0, terms, &error);
        CHECK(fit && fit->terms.size() == 2 && fit->worst < 1e-5 && std::abs(fit->least - 0.2) < 1e-12);
        if (fit && fit->terms.size() == 2)
            for (size_t i : {size_t(0), size_t(1)})
                CHECK(std::abs(fit->terms[i].mu / kFoam[i].mu - 1) < 1e-4 && std::abs(fit->terms[i].alpha / kFoam[i].alpha - 1) < 1e-4);
    }
    // At the edge of what is tried too: 0.084 came back, the step never narrowed (review 2026-12-28).
    const auto edge = fitFoam(curveOf({{0.1, 0.06, 0}}, 0.6), 0, 1, &error);
    CHECK(edge && std::abs(edge->terms[0].alpha - 0.06) < 1e-4);
    // One of one term needs no more, and is found with its own widening.
    const auto one = fitFoam(curveOf({{0.164, 8.88, 0.1}}, 0.6), 0.1, 0, &error);
    CHECK(one && one->terms.size() == 1 && std::abs(one->terms[0].alpha - 8.88) < 1e-3 && one->terms[0].nu == 0.1);
}

void scatter_is_told_and_no_term_softens()
{
    QString error;
    const auto fit = fitFoam(curveOf(kFoam, 0.8, 0.05), 0, 0, &error);
    CHECK(fit && std::abs(fit->mean - 0.05) < 0.003 && std::abs(fit->terms[0].mu / 0.164 - 1) < 0.05);
    CHECK(fit && foamFitWords(*fit).contains("5 % in the mean") && foamFitWords(*fit).contains("pressed by up to 80 %"));
    // A curve that gives way, as a crushable foam's: followed as well as may be, never by a mu below 0.
    std::vector<std::array<double, 2>> soft;
    for (int i = 1; i <= 40; ++i)
        soft.push_back({0.02 * i, i < 6 ? 0.1 * i : 0.5 - 0.004 * (i - 5)});
    const auto poor = fitFoam(soft, 0, 3, &error);
    CHECK(poor && poor->worst > 0.05);
    for (const FoamTerm &t : poor ? poor->terms : std::vector<FoamTerm>())
        CHECK(t.mu > 0);
}

void either_sign_is_read()
{
    QString error;
    std::vector<std::array<double, 2>> rows = curveOf(kFoam, 0.8);
    const auto above = fitFoam(rows, 0, 2, &error);
    for (auto &[strain, stress] : rows)
        strain = -strain, stress = -stress;
    const auto below = fitFoam(rows, 0, 2, &error);
    CHECK(above && below && above->terms[0].mu == below->terms[0].mu && above->terms[1].alpha == below->terms[1].alpha);
    // Pressed and pulled in one curve.
    rows.push_back({0.1, foamStress(kFoam, 1.1)});
    const auto both = fitFoam(rows, 0, 2, &error);
    CHECK(both && both->most == 1.1 && both->worst < 1e-5 && foamFitWords(*both).contains("pulled by up to 10 %"));
}

void what_is_no_such_curve_is_refused()
{
    auto why = [](const std::vector<std::array<double, 2>> &rows, double nu = 0, int terms = 0) {
        QString error;
        CHECK(!fitFoam(rows, nu, terms, &error));
        return error;
    };
    CHECK(why({{10, 0.1}, {20, 0.2}, {30, 0.3}, {40, 0.5}}).contains("parts of 1"));
    CHECK(why({{0.1, 0.1}, {0.2, 0.2}}).contains("3 at least"));
    CHECK(why({{0.1, 0.1}, {0.2, -0.2}, {0.3, 0.3}, {0.4, 0.4}}).contains("a foam pressed pushes back"));
    CHECK(why({{0.1, 0.1}, {0.2, 0.2}, {0.3, 0.3}, {0.4, 0.4}}, 0.5).contains("Poisson's ratio"));
    CHECK(why({{0.1, 0.1}, {0.2, 0.2}, {0.3, 0.3}, {0.4, 0.4}}, 0, 4).contains("1 to 3 terms"));
}

void the_study_keeps_the_curve_until_a_term_is_changed()
{
    QTemporaryDir dir;
    QString error;
    const QString study = dir.filePath("study"), curve = dir.filePath("test.csv");
    CHECK(createStudy(study, QString(GF_EXAMPLES) + "/colliding-bars/bars.step", 10, &error));
    QFile f(curve);
    CHECK(f.open(QIODevice::WriteOnly) && f.write("strain,stress\n0.1,0.02\n") > 0);
    f.close();
    const FoamFit fit = *fitFoam(curveOf(kFoam, 0.8), 0, 2, &error);
    CHECK(addFoamMaterial(study, "Foam", kFoam, &error, curve, &fit));
    Study s = readStudy(study, &error);
    const Material *foam = s.setup.material("Foam");
    CHECK(foam && foam->fittedTo == "inputs/test.csv" && foam->fittedHow == foamFitWords(fit) && std::abs(foam->testPressed - 0.8) < 1e-12 && foam->testPulled == 0 && QFile::exists(study + "/inputs/test.csv"));
    // Its density is no term.
    CHECK(editStudy(study, "material:Foam", {{"Density", 5e-11}, {"mu1", 0.164}}, &error));
    s = readStudy(study, &error);
    CHECK(s.setup.material("Foam") && !s.setup.material("Foam")->fittedTo.isEmpty());
    CHECK(editStudy(study, "material:Foam", {{"mu1", 0.2}}, &error));
    s = readStudy(study, &error);
    CHECK(s.setup.material("Foam") && s.setup.material("Foam")->fittedTo.isEmpty());
}

// The 10 x 20 x 30 mm box of fixtures/calculix/box-foam, pressed by 30 % by the real ccx through
// gf-study, its terms of a test that went to 20 %: told, and by how much.
int pressed(const QString &gfStudy, const QString &fixtures, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out + "/inputs");
    CHECK(QFile::copy(fixtures + "/step/box.step", out + "/box.step"));
    QFile from(fixtures + "/calculix/box-foam/compression.json"), to(out + "/study.json"), curve(out + "/inputs/foam.csv");
    CHECK(from.open(QIODevice::ReadOnly) && to.open(QIODevice::WriteOnly) && curve.open(QIODevice::WriteOnly) && curve.write("0.2,0.02\n") > 0);
    QJsonObject setup = QJsonDocument::fromJson(from.readAll()).object()["setup"].toObject(), materials = setup["materials"].toObject(),
                foam = materials["Foam"].toObject();
    foam["fitted to"] = QJsonObject{{"file", "inputs/foam.csv"}, {"how", "1 term, within 1 %"}, {"pressed by", 0.2}, {"pulled by", 0}};
    materials["Foam"] = foam;
    setup["materials"] = materials;
    QJsonObject step = setup["steps"].toArray()[0].toObject();
    step["output"] = QJsonArray{"displacement", "stress"};  // no strain asked for
    setup["steps"] = QJsonArray{step};
    QFile sample(QString(GF_EXAMPLES) + "/colliding-bars/study.json");
    CHECK(sample.open(QIODevice::ReadOnly));
    QJsonObject study = QJsonDocument::fromJson(QString::fromUtf8(sample.readAll()).replace("bars.step", "box.step").toUtf8()).object();
    study["setup"] = setup;
    CHECK(to.write(QJsonDocument(study).toJson()) > 0);
    to.close(), curve.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    CHECK(run.waitForFinished(300000) && run.exitCode() == 0);
    const QByteArray said = run.readAll();
    CHECK(said.contains("Foam is pressed by up to 30.0 % (at time 1), and its test went to 20 %"));
    if (failures)
        std::printf("%s\n", said.constData());
    return failures;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc == 5 && QString(argv[1]) == "--pressed")
        return pressed(argv[2], argv[3], argv[4]) ? 1 : 0;
    for (const auto &[name, run] : {std::pair<const char *, std::function<void()>>
             {"the_stress_is_the_one_ccx_gave", the_stress_is_the_one_ccx_gave},
             {"a_known_foams_curve_gives_back_its_terms", a_known_foams_curve_gives_back_its_terms},
             {"scatter_is_told_and_no_term_softens", scatter_is_told_and_no_term_softens},
             {"either_sign_is_read", either_sign_is_read},
             {"what_is_no_such_curve_is_refused", what_is_no_such_curve_is_refused},
             {"the_study_keeps_the_curve_until_a_term_is_changed", the_study_keeps_the_curve_until_a_term_is_changed}}) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "ok  " : "FAIL", name);
    }
    return failures ? 1 : 0;
}
