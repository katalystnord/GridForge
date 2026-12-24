// A trained model run without Python (core/ReducedModel), against what the
// Python that trained it predicts (the example's own; fixtures/models/plate-hole/check.json:
// scikit-learn's processes and NumPy's sums, written by train.py --check).

#include "core/ReducedModel.h"

#include "core/ResultsSeries.h"

#include <functional>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

#include <vtkDataArray.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <cstdio>

using namespace gf::core;

namespace {
int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

const QString example = QString(GF_EXAMPLES) + "/plate-hole-model";
const QString folder = example + "/model";

QByteArray bytes(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
void put(const QString &path, const QByteArray &b)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(b);
}
bool near(double a, double b, double share) { return std::abs(a - b) <= share * std::abs(b); }

void it_predicts_what_the_python_that_trained_it_does()
{
    QString error;
    const ReducedModel m = readReducedModel(folder, &error);
    CHECK(error.isEmpty() && m.parameters.size() == 2 && m.fields.size() == 2);
    const QJsonArray checks = QJsonDocument::fromJson(bytes(QString(GF_FIXTURES) + "/models/plate-hole/check.json")).array();
    CHECK(checks.size() == 3);
    for (const QJsonValue &v : checks) {
        const QJsonObject c = v.toObject();
        const Prediction p = predict(m, {{"radius", c["radius"].toDouble()}, {"thickness", c["thickness"].toDouble()},
                                         {"force", c["force"].toDouble()}}, &error);
        CHECK(error.isEmpty());
        // The arrays are kept in single precision.
        CHECK(near(p.peak, c["peak"].toDouble(), 1e-5));
        CHECK(near(p.peakDeviation, c["peak deviation"].toDouble(), 1e-3));
        CHECK(near(p.displacement, c["displacement"].toDouble(), 1e-5));
        CHECK(p.inside == (c["radius"].toDouble() <= 3.5));
        vtkDataArray *s = p.series.points[0].grid->GetPointData()->GetArray("STRESS");
        for (int k = 0; k < 6; ++k)
            CHECK(std::abs(s->GetComponent(100, k) - c["point 100"].toArray()[k].toDouble()) <= 1e-5 * p.peak);
    }
}

// Known without the model: twice the force is twice the stress and the
// displacement, twice the modulus half the displacement alone; and the
// plate has the size asked for.
void the_known_physics_is_exact()
{
    QString error;
    const ReducedModel m = readReducedModel(folder, &error);
    const Prediction one = predict(m, {{"radius", 2.0}, {"thickness", 6.0}}, &error);
    const Prediction two = predict(m, {{"radius", 2.0}, {"thickness", 6.0}, {"force", 5000.0}}, &error);
    const Prediction stiff = predict(m, {{"radius", 2.0}, {"thickness", 6.0}, {"Young's modulus", 420000.0}}, &error);
    CHECK(near(two.peak, 2 * one.peak, 1e-12) && near(two.displacement, 2 * one.displacement, 1e-12));
    CHECK(near(stiff.peak, one.peak, 1e-12) && near(stiff.displacement, one.displacement / 2, 1e-12));
    CHECK(one.inputs.at("force") == 2500);
    double box[6];
    one.series.points[0].grid->GetBounds(box);
    CHECK(near(box[1], 10, 1e-6) && near(box[3], 50, 1e-6) && near(box[5], 3, 1e-6));
    // The hole's own set of faces lies on its radius.
    double nearest = 1e9;
    auto *g = one.series.points[0].grid.Get();
    for (vtkIdType i = 0; i < g->GetNumberOfPoints(); ++i)
        nearest = std::min(nearest, std::hypot(g->GetPoint(i)[0], g->GetPoint(i)[1]));
    CHECK(near(nearest, 2.0, 1e-5));
}

void everything_it_gives_says_it_is_a_prediction()
{
    QString error;
    const ReducedModel m = readReducedModel(folder, &error);
    const Prediction in = predict(m, {}, &error);
    CHECK(in.inside && in.series.provenance[0].startsWith("PREDICTION, not solved"));
    CHECK(in.series.points[0].name == "prediction, not solved");
    QJsonObject r = predictionReport(m, in);
    CHECK(r["trust"].toString() == "surrogate" && r["prediction"].toObject()["inside"].toBool());
    CHECK(r["prediction"].toObject()["measured error"].toObject()["held out"].toObject()["cases"].toInt() == 24);
    const Prediction out = predict(m, {{"radius", 5.0}}, &error);
    CHECK(error.isEmpty() && !out.inside);
    CHECK(out.outside == QStringList{"radius 5 mm, trained over 1.5 to 3.5 mm"});
    CHECK(out.series.provenance.join('\n').contains("OUTSIDE the range it was trained over: radius 5 mm"));
    CHECK(!predictionReport(m, out)["prediction"].toObject()["inside"].toBool());
    // And in the file, as read back.
    QTemporaryDir dir;
    CHECK(writeVtkHdf(in.series, QDir(dir.path()).filePath("p.vtkhdf"), &error));
}

void what_it_cannot_do_is_refused_by_name()
{
    QString error;
    const ReducedModel m = readReducedModel(folder, &error);
    predict(m, {{"width", 3.0}}, &error);
    CHECK(error == "the model has no input \"width\"; it has radius, thickness, force, Young's modulus");
    predict(m, {{"force", -1.0}}, &error);
    CHECK(error == "force is above 0");
    // A hole wider than the plate: the mesh would turn inside out.
    predict(m, {{"radius", 12.0}}, &error);
    CHECK(error == "no such shape: radius 12 mm, trained over 1.5 to 3.5 mm");
    predict(m, {{"thickness", 0.0}}, &error);
    CHECK(error.startsWith("no such shape"));
}

// Of the study it was trained on, at any value of its own inputs; of any
// other, not: another part's peak would be nonsense that looks right.
void it_is_asked_only_of_the_study_it_was_trained_on()
{
    QString error;
    const ReducedModel m = readReducedModel(folder, &error, false);
    CHECK(error.isEmpty() && m.positions.empty() && m.parameters[0].where.constant == "r");
    const QJsonObject study = QJsonDocument::fromJson(bytes(example + "/study/study.json")).object();
    CHECK(modelIsOf(m, study, example + "/study"));
    Sweep s;
    s.parameters = {m.factors[0].where, m.factors[1].where};
    CHECK(modelIsOf(m, caseStudy(study, s, {900, 70000}, &error), example + "/study"));
    s.parameters = {m.factors[1].where};
    s.parameters[0].field = "PoissonRatio";
    const QJsonObject other = caseStudy(study, s, {0.4}, &error);
    CHECK(error.isEmpty() && !modelIsOf(m, other, example + "/study"));
    // The same words about another part's file.
    QTemporaryDir dir;
    put(QDir(dir.path()).filePath("platehole.step"), "another part");
    CHECK(!modelIsOf(m, study, dir.path()));
}

void its_prediction_is_set_against_its_own_solve_only()
{
    QString error;
    const ReducedModel m = readReducedModel(folder, &error);
    const std::map<QString, double> at{{"radius", 2.2}, {"thickness", 4.4}};
    const Sweep plan = solveInstead(m, folder, at, "../study", &error);
    CHECK(error.isEmpty() && plan.parameters.size() == 4 && sweepCases(plan).size() == 1);
    CHECK(sweepCases(plan)[0] == (std::vector<double>{2.2, 4.4, 2500, 210000}));
    CHECK(plan.parameters[0].script == folder + "/plate.geo");
    const Prediction p = predict(m, at, &error);
    const QJsonObject r = predictionReport(m, p);
    SweepTable t;
    t.parameters = {"radius", "thickness", "force (N)", "Young's modulus (MPa)"};
    SweepTable::Case c;
    c.values = sweepCases(plan)[0];
    c.state = "solved";
    c.gave = {{"largest von Mises stress (MPa)", p.peak / 0.99}, {"largest displacement (mm)", p.displacement}};
    t.cases = {c};
    CHECK(againstSolve(r, t).contains("MPa, the prediction 1.00 % low"));
    CHECK(againstSolve(r, t).contains("mm, the prediction 0.00 % "));
    t.cases[0].values[0] = 2.3;  // solved at another radius
    CHECK(againstSolve(r, t).isEmpty());
    t.cases[0].values[0] = 2.2;
    t.cases[0].state = "failed";
    CHECK(againstSolve(r, t).isEmpty());
    const QStringList in = predictionWords(r);
    CHECK(in[0] == "PREDICTION, not solved, by the model \"plate with a hole\"");
    // A model that says nothing of its error is not said to have none
    // (review 2026-12-23: "0.00 % off").
    QJsonObject unmeasured = r, inner = r["prediction"].toObject();
    inner["measured error"] = QJsonObject{};
    unmeasured["prediction"] = inner;
    CHECK(predictionWords(unmeasured)[2] == "inside its range; how far off it is was never measured");
    CHECK(in[1].startsWith("radius 2.2 mm, thickness 4.4 mm") && in[2].startsWith("inside its range; peak von Mises 0."));
    CHECK(predictionWords(predictionReport(m, predict(m, {{"radius", 5.0}}, &error)))[2]
          == "OUTSIDE its range: radius 5 mm, trained over 1.5 to 3.5 mm; how far off is not known");
}

void a_damaged_model_is_refused()
{
    QTemporaryDir dir;
    const QDir d(dir.path());
    for (const char *f : {"model.json", "mesh.vtu", "arrays.bin"})
        put(d.filePath(f), bytes(folder + "/" + f));
    QString error;
    readReducedModel(dir.path(), &error);
    CHECK(error.isEmpty());
    const QByteArray whole = bytes(folder + "/arrays.bin");
    put(d.filePath("arrays.bin"), whole.chopped(8));
    readReducedModel(dir.path(), &error);
    CHECK(error == "the model cannot be read: arrays.bin is shorter than model.json says");
    put(d.filePath("arrays.bin"), whole + "more");
    readReducedModel(dir.path(), &error);
    CHECK(error == "the model cannot be read: arrays.bin is longer than model.json says");
    // What is missing is said, not read as 0: a peak of 0 give or take 0
    // was predicted (review 2026-12-23).
    const QJsonObject good = QJsonDocument::fromJson(bytes(folder + "/model.json")).object();
    put(d.filePath("arrays.bin"), whole);
    auto without = [&](const std::function<void(QJsonObject &)> &change) {
        QJsonObject o = good;
        change(o);
        put(d.filePath("model.json"), QJsonDocument(o).toJson());
        readReducedModel(dir.path(), &error);
        return error;
    };
    CHECK(without([](QJsonObject &) {}).isEmpty());
    CHECK(without([](QJsonObject &o) { o.remove("peak scatter"); })
          == "the model cannot be read: model.json: no \"peak scatter\"");
    CHECK(without([](QJsonObject &o) { o["fields"] = QJsonArray{}; }).contains("DISP"));
    CHECK(without([](QJsonObject &o) {
              QJsonArray fields = o["fields"].toArray();
              QJsonObject f = fields[0].toObject();
              QJsonArray processes = f["processes"].toArray();
              QJsonObject p = processes[0].toObject();
              p.remove("variance");
              processes[0] = p;
              f["processes"] = processes;
              fields[0] = f;
              o["fields"] = fields;
          }).contains("\"variance\""));
    put(d.filePath("model.json"), "{}");
    readReducedModel(dir.path(), &error);
    CHECK(error.contains("\"format\""));
}
} // namespace

int main()
{
    it_predicts_what_the_python_that_trained_it_does();
    the_known_physics_is_exact();
    everything_it_gives_says_it_is_a_prediction();
    what_it_cannot_do_is_refused_by_name();
    it_is_asked_only_of_the_study_it_was_trained_on();
    its_prediction_is_set_against_its_own_solve_only();
    a_damaged_model_is_refused();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
