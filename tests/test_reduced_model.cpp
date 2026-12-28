// A trained model run without Python (core/ReducedModel), against what the
// Python that trained it predicts (the example's own; fixtures/models/plate-hole/check.json:
// scikit-learn's processes and NumPy's sums, written by train.py --check).

#include "core/Convergence.h"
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

// A flow's: the pipe of examples/pipe-flow on a 4 mm mesh, trained by
// gridforge.surrogate on 40 OpenFOAM solves over its speed and viscosity
// (fixtures/models/pipe-flow/README.md). Known without the model: a flow goes
// by its Reynolds number, so twice the speed and the viscosity together give
// the same picture, twice as fast, and four times the pressure drop.
void a_flows_model_keeps_to_its_reynolds_number()
{
    QString error;
    const ReducedModel m = readReducedModel(QString(GF_FIXTURES) + "/models/pipe-flow", &error);
    CHECK(error.isEmpty() && m.fields.size() == 2 && m.numbers.size() == 2);
    const Prediction slow = predict(m, {{"speed", 6.0}, {"viscosity", 0.7}}, &error);
    const Prediction fast = predict(m, {{"speed", 12.0}, {"viscosity", 1.4}}, &error);
    CHECK(error.isEmpty() && slow.inside && fast.inside && slow.numbers.size() == 2);
    if (slow.numbers.size() != 2 || fast.numbers.size() != 2)
        return;
    CHECK(slow.numbers[0].name == "pressure drop" && slow.numbers[0].unit == "MPa" && slow.numbers[1].name == "force on Wall");
    for (int k = 0; k < 2; ++k)
        CHECK(near(fast.numbers[k].value, 4 * slow.numbers[k].value, 2e-3));
    for (const Prediction::Number &n : slow.numbers)
        CHECK(n.deviation > 0 && n.deviation < 0.01 * n.value);
    auto *a = slow.series.points[0].grid->GetPointData(), *b = fast.series.points[0].grid->GetPointData();
    CHECK(a->HasArray("speed") && a->HasArray("pressure") && !a->HasArray("STRESS"));
    // The speed at every node twice as large, within a five-hundredth of the greatest.
    double top = 0, off = 0;
    for (vtkIdType i = 0; i < a->GetNumberOfTuples(); ++i) {
        top = std::max(top, b->GetArray("speed")->GetTuple1(i));
        off = std::max(off, std::abs(b->GetArray("speed")->GetTuple1(i) - 2 * a->GetArray("speed")->GetTuple1(i)));
    }
    CHECK(top > 12 && off < 2e-3 * top);
    const QJsonObject r = predictionReport(m, slow);
    CHECK(r["show"].toString() == "speed");
    CHECK(predictedNumbers(r).value(0).startsWith("pressure drop ") && predictedNumbers(r)[0].contains(" MPa, give or take "));
    CHECK(predictionWords(r).value(2).startsWith("inside its range; its pressure drop was "));
    CHECK(measuredWords(m.json).endsWith("on 8 solves it had not seen"));
    // Outside: no give or take.
    CHECK(!predictedNumbers(predictionReport(m, predict(m, {{"speed", 60.0}}, &error)))[0].contains("give or take"));
    // Against its own solve.
    SweepTable t;
    t.parameters = {"speed (mm/s)", "viscosity (mm2/s)"};
    SweepTable::Case c;
    c.state = "solved";
    c.values = {6.0, 0.7};
    c.gave = {{"pressure drop (MPa)", slow.numbers[0].value / 1.01}};
    t.cases = {c};
    CHECK(againstSolve(r, t).contains("pressure drop") && againstSolve(r, t).endsWith("the prediction 1.00 % high"));
    t.cases[0].gave = {{"pressure drop (MPa)", slow.numbers[0].value}};
    CHECK(againstSolve(r, t).endsWith(" MPa, the prediction within 0.01 %"));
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
    // One of a value the study does not type, its material card's.
    const QString pipe = example + "/../pipe-flow";
    const QJsonObject flow = QJsonDocument::fromJson(bytes(pipe + "/study.json")).object();
    ReducedModel of;
    of.json["study fingerprint"] = studyFingerprint(pipe, flow);
    SweepParameter nu;
    nu.item = "material:Water";
    nu.field = "KinematicViscosity";
    of.parameters = {{"viscosity", "mm2/s", 0.5, 2, 1.005, nu, true}};
    Sweep typed;
    typed.parameters = {nu};
    CHECK(modelIsOf(of, flow, pipe) && modelIsOf(of, caseStudy(flow, typed, {1.5}, &error), pipe));
    of.parameters[0].fromCard = false;
    CHECK(!modelIsOf(of, flow, pipe));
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
    CHECK(againstSolve(r, t).contains("mm, the prediction within 0.01 %"));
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
    CHECK(in[1].startsWith("radius 2.2 mm, thickness 4.4 mm") && in[2].startsWith("inside its range; its peak von Mises stress was 0."));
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
    // A movement of one component was read as three, past its end (review 2026-12-28).
    for (const QString name : {"DISP", "STRESS"})
        CHECK(without([&](QJsonObject &o) {
                  QJsonArray fields = o["fields"].toArray();
                  for (qsizetype k = 0; k < fields.size(); ++k)
                      if (QJsonObject f = fields[k].toObject(); f["name"] == name) {
                          f["components"] = 1;
                          fields[k] = f;
                      }
                  o["fields"] = fields;
              }).contains(name + (name == "DISP" ? " has 3 components, not 1" : " has 6 components, not 1")));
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
    a_flows_model_keeps_to_its_reynolds_number();
    everything_it_gives_says_it_is_a_prediction();
    what_it_cannot_do_is_refused_by_name();
    it_is_asked_only_of_the_study_it_was_trained_on();
    its_prediction_is_set_against_its_own_solve_only();
    a_damaged_model_is_refused();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
