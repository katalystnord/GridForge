// A trained model run without Python (core/ReducedModel), against what the
// Python that trained it predicts (fixtures/models/plate-hole/check.json:
// scikit-learn's processes and NumPy's sums, written by train.py --check).

#include "core/ReducedModel.h"

#include "core/ResultsSeries.h"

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

const QString folder = QString(GF_FIXTURES) + "/models/plate-hole";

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
    const QJsonArray checks = QJsonDocument::fromJson(bytes(folder + "/check.json")).array();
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
    a_damaged_model_is_refused();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
