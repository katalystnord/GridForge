#include "core/TestCurve.h"
#include "core/Hdf5.h"
#include "core/ResultsSeries.h"

#include "core/Study.h"
#include "core/FileWrite.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <QFileInfo>

#include <vtkDataArray.h>
#include <vtkDataAssembly.h>
#include <vtkFieldData.h>
#include <vtkHDFReader.h>
#include <vtkInformation.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkStreamingDemandDrivenPipeline.h>
#include <vtkUnstructuredGrid.h>
#include <vtkXMLPolyDataReader.h>

#include <cmath>
#include <string>

namespace gf::core {

TestCurve readTenSenseCurve(const QString &path, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return TestCurve{};
    };
    if (error)
        error->clear();
    vtkNew<vtkXMLPolyDataReader> reader;
    if (!QFileInfo(path).isFile() || !reader->CanReadFile(path.toUtf8().constData()))
        return fail("cannot read " + path + " as a TenSense curve (.vtp)");
    reader->SetFileName(path.toUtf8().constData());
    reader->Update();
    vtkPointData *pd = reader->GetOutput()->GetPointData();
    vtkDataArray *strain = pd->GetArray("strain"), *force = pd->GetArray("force_N");
    if (!strain || !force)
        return fail(path + ": no \"strain\" and \"force_N\" (not a TenSense analysed curve)");
    TestCurve c;
    for (vtkIdType i = 0; i < strain->GetNumberOfTuples(); ++i) {
        c.strain.push_back(strain->GetTuple1(i));
        c.force.push_back(force->GetTuple1(i));
    }
    c.source = "measured: " + QFileInfo(path).fileName() + " (TenSense's analysed curve)";
    return c;
}

std::optional<double> tenSenseStrainZero(const QString &path)
{
    vtkNew<vtkXMLPolyDataReader> reader;
    if (!QFileInfo(path).isFile() || !reader->CanReadFile(path.toUtf8().constData()))
        return std::nullopt;
    reader->SetFileName(path.toUtf8().constData());
    reader->Update();
    vtkFieldData *said = reader->GetOutput()->GetFieldData();
    const QFileInfo curve(path);
    for (const QString &name : {curve.completeBaseName() + ".json", QString("results.json")}) {
        QFile f(curve.dir().filePath(name));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        const QJsonValue zero = o.value("strain_origin");
        if (o.value("format").toString() != "tensense-results" || !zero.isDouble())
            continue;
        // The same test's: each result it determined is in the curve's file
        // (as <id>_<unit>, to 8 digits; TenSense's exports spec, section 3).
        int alike = 0, unlike = 0;
        for (const QJsonValue &v : o.value("results").toArray()) {
            const QJsonObject r = v.toObject();
            if (r.value("status").toString() != "determined")
                continue;
            QString id = r.value("id").toString();
            id.replace(QRegularExpression("[^A-Za-z0-9_.]"), "_");
            vtkDataArray *there = said ? said->GetArray((id + "_" + r.value("unit").toString()).toUtf8().constData()) : nullptr;
            const double value = r.value("value").toDouble();
            const bool same = there && there->GetNumberOfTuples() == 1 && std::abs(there->GetTuple1(0) - value) <= 1e-6 * std::abs(value);
            ++(same ? alike : unlike);
        }
        if (alike > 0 && unlike == 0)
            return zero.toDouble();
    }
    return std::nullopt;
}

void countFrom(TestCurve &curve, std::optional<double> zero)
{
    if (!zero) {
        curve.source += ", its strains as they were read";
        return;
    }
    for (double &e : curve.strain)
        e -= *zero;
    curve.source += QString(", its strains counted from %1 %, where its elastic line has no force").arg(100 * *zero, 0, 'g', 4);
}

namespace {

// A block of the results file at the reader's current time: /<root>/<path>.
vtkUnstructuredGrid *block(vtkHDFReader *reader, const std::string &path)
{
    auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    vtkDataAssembly *a = c ? c->GetDataAssembly() : nullptr;
    if (!a)
        return nullptr;
    const int node = a->GetFirstNodeByPath(("/" + std::string(a->GetRootNodeName()) + "/" + path).c_str());
    const std::vector<unsigned int> sets = node < 0 ? std::vector<unsigned int>{} : a->GetDataSetIndices(node, false);
    return sets.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(sets[0], 0)) : nullptr;
}

vtkDataArray *named(vtkPointData *pd, std::initializer_list<const char *> names)
{
    for (const char *n : names)
        if (vtkDataArray *d = pd->GetArray(n); d && d->GetNumberOfComponents() == 3)
            return d;
    return nullptr;
}

// Where a point of the part sits: its cell, and the weights of the cell's
// points there.
struct Probe {
    std::vector<vtkIdType> points;
    std::vector<double> weights;
};

} // namespace

TestCurve predictedCurve(const QString &resultsPath, const QString &group, const std::array<double, 3> &a,
                         const std::array<double, 3> &b, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return TestCurve{};
    };
    if (error)
        error->clear();
    if (!QFileInfo(resultsPath).isFile())
        return fail("cannot read " + resultsPath);
    const auto hdf5 = lockHdf5();  // held until the reader is gone (core/Hdf5.h)
    const LeftOpenClosed closing(resultsPath);  // what the reader leaves open, once it is gone
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(resultsPath.toUtf8().constData());
    reader->UpdateInformation();
    std::vector<double> times;
    vtkInformation *info = reader->GetOutputInformation(0);
    if (info->Has(vtkStreamingDemandDrivenPipeline::TIME_STEPS())) {
        const double *t = info->Get(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
        times.assign(t, t + info->Length(vtkStreamingDemandDrivenPipeline::TIME_STEPS()));
    }
    const bool timed = !times.empty();
    if (!timed)
        times.push_back(0);  // a file of one time point may report none (VTK 9.5)

    // The set by its own name, or as the deck names it (spaces and commas
    // to "_", as calculix's inpName does).
    const QString deckName = QString(group).replace(' ', '_').replace(',', '_');
    const double length = std::sqrt((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1])
                                    + (b[2] - a[2]) * (b[2] - a[2]));
    if (!(length > 0))
        return fail("the extensometer's two points are the same point");
    const double along[3] = {(b[0] - a[0]) / length, (b[1] - a[1]) / length, (b[2] - a[2]) / length};

    TestCurve curve;
    curve.strain.push_back(0);
    curve.force.push_back(0);
    Probe probes[2];
    for (size_t k = 0; k < times.size(); ++k) {
        if (timed)
            reader->UpdateTimeStep(times[k]);
        else
            reader->Update();
        vtkUnstructuredGrid *model = block(reader, "Model");
        auto *collection = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
        vtkUnstructuredGrid *set = setBlock(collection, true, group);
        if (!set)
            set = setBlock(collection, true, deckName);
        if (!model)
            return fail(resultsPath + ": no Model block (not a GridForge results file)");
        if (!set)
            return fail(QString("no node set \"%1\" in the results").arg(group));
        vtkDataArray *u = named(model->GetPointData(), {"DISP", "U", "displacement"});
        vtkDataArray *rf = named(set->GetPointData(), {"FORC", "RF", "reaction"});
        if (!u)
            return fail("the results hold no displacements");
        if (!rf)
            return fail("the results hold no reactions; ask the step for its \"reaction\" output");
        if (rf->GetNumberOfTuples() > 0 && std::isnan(rf->GetComponent(0, 0)))
            return fail(QString("time point %1 of the results holds no reactions; ask every step for its \"reaction\" output").arg(k + 1));
        if (k == 0) {
            // The gauge points found once, in the part as it was made.
            const std::array<double, 3> *at[2] = {&a, &b};
            for (int p = 0; p < 2; ++p) {
                double x[3] = {(*at[p])[0], (*at[p])[1], (*at[p])[2]}, pcoords[3];
                std::vector<double> weights(model->GetMaxCellSize());
                int sub = 0;
                const vtkIdType cell = model->FindCell(x, nullptr, -1, 1e-9, sub, pcoords, weights.data());
                if (cell < 0)
                    return fail(QString("the extensometer's point (%1, %2, %3) is outside the part")
                                    .arg(x[0]).arg(x[1]).arg(x[2]));
                vtkCell *c = model->GetCell(cell);
                for (vtkIdType i = 0; i < c->GetNumberOfPoints(); ++i) {
                    probes[p].points.push_back(c->GetPointId(i));
                    probes[p].weights.push_back(weights[i]);
                }
            }
        }
        double moved[2][3] = {};
        for (int p = 0; p < 2; ++p)
            for (size_t i = 0; i < probes[p].points.size(); ++i)
                for (int d = 0; d < 3; ++d)
                    moved[p][d] += probes[p].weights[i] * u->GetComponent(probes[p].points[i], d);
        double now = 0;
        for (int d = 0; d < 3; ++d) {
            const double span = b[d] + moved[1][d] - a[d] - moved[0][d];
            now += span * span;
        }
        double force = 0;
        for (vtkIdType i = 0; i < rf->GetNumberOfTuples(); ++i)
            for (int d = 0; d < 3; ++d)
                force += rf->GetComponent(i, d) * along[d];
        curve.strain.push_back(std::sqrt(now) / length - 1);
        curve.force.push_back(std::abs(force));
    }
    curve.source = QString("predicted: %1, the force on %2, an extensometer of %3 from (%4, %5, %6)")
                       .arg(QFileInfo(resultsPath).fileName(), group)
                       .arg(length)
                       .arg(a[0])
                       .arg(a[1])
                       .arg(a[2]);
    return curve;
}

CurveComparison compareCurves(const TestCurve &measured, const TestCurve &predicted)
{
    CurveComparison out;
    for (size_t k = 0; k < predicted.strain.size(); ++k) {
        const double e = predicted.strain[k];
        if (!(e > 0))
            continue;  // the zero point: nothing to compare
        bool found = false;
        for (size_t i = 1; i < measured.strain.size(); ++i) {
            const double s0 = measured.strain[i - 1], s1 = measured.strain[i];
            if (s0 < e && s1 >= e) {
                const double t = (e - s0) / (s1 - s0);
                out.points.push_back(
                    {e, predicted.force[k], measured.force[i - 1] + t * (measured.force[i] - measured.force[i - 1])});
                found = true;
                break;
            }
        }
        out.outside += found ? 0 : 1;
    }
    return out;
}

QString comparisonWords(const CurveComparison &c)
{
    auto pct = [](double x) { return QString::number(100 * x, 'g', 3) + " %"; };
    QString words;
    if (c.points.empty()) {
        words = "predicted against measured: no predicted point inside the measured strains";
    } else {
        const CurveComparison::Point *worst = &c.points.front();
        double mean = 0;
        for (const auto &p : c.points) {
            mean += std::abs(p.difference()) / c.points.size();
            if (std::abs(p.difference()) > std::abs(worst->difference()))
                worst = &p;
        }
        words = QString("predicted against measured, at %1 from %2 to %3: at most %4 apart (%5, at %6), %7 "
                        "on average")
                    .arg(c.points.size() == 1 ? QString("1 strain") : QString("%1 strains").arg(c.points.size()))
                    .arg(pct(c.points.front().strain), pct(c.points.back().strain), pct(std::abs(worst->difference())),
                         worst->difference() < 0 ? "under" : "over", pct(worst->strain), pct(mean));
    }
    if (c.outside > 0)
        words += QString("; %1 predicted %2 beyond the measured strains, not compared")
                     .arg(c.outside)
                     .arg(c.outside == 1 ? "point" : "points");
    return words;
}

QByteArray comparisonCsv(const TestCurve &measured, const TestCurve &predicted, const CurveComparison &c)
{
    QByteArray text = "# " + measured.source.toUtf8() + "\n# " + predicted.source.toUtf8()
                      + "\nstrain,predicted force (N),measured force (N),difference\n";
    for (const auto &p : c.points)
        text += QString("%1,%2,%3,%4\n")
                    .arg(p.strain, 0, 'g', 8)
                    .arg(p.predicted, 0, 'g', 8)
                    .arg(p.measured, 0, 'g', 8)
                    .arg(p.difference(), 0, 'g', 6)
                    .toUtf8();
    return text;
}

ComparisonRun runComparison(const Study &study, const StudyStep &step, const QString &results, int run,
                            QString *error)
{
    ComparisonRun out;
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return ComparisonRun{};
    };
    const auto measured = step.inputs.find("measured");
    const StudyStep *test =
        measured == step.inputs.end() ? nullptr : study.step(measured->second.value(0).section('.', 0, 0));
    if (!test)
        return fail(QString("comparison %1 has no test's curve").arg(step.id));
    const QJsonArray gauge = step.parameters["gauge"].toArray();
    std::array<double, 3> a{}, b{};
    for (int d = 0; d < 3; ++d) {
        a[d] = gauge[0].toArray()[d].toDouble();
        b[d] = gauge[1].toArray()[d].toDouble();
    }
    QString why;
    out.measured = readTenSenseCurve(QDir(study.folder).filePath(test->file), &why);
    const QJsonValue zero = step.parameters["strainZero"];
    if (why.isEmpty())
        countFrom(out.measured, zero.isDouble() ? std::optional(zero.toDouble()) : std::nullopt);
    if (why.isEmpty())
        out.predicted = predictedCurve(results, step.parameters["forceOn"].toString(), a, b, &why);
    if (!why.isEmpty())
        return fail(why);
    const int share = step.parameters["modelShare"].toInt(1);
    if (share > 1) {
        for (double &f : out.predicted.force)
            f *= share;
        out.predicted.source += QString(", its force times %1 (the model is 1/%1 of the test piece)").arg(share);
    }
    out.comparison = compareCurves(out.measured, out.predicted);
    out.words = comparisonWords(out.comparison);
    const QString folder = QDir(study.folder).filePath(QString("steps/%1/runs/%2").arg(step.id).arg(run));
    QDir().mkpath(folder);
    QSaveFile csv(QDir(folder).filePath("compare.csv"));
    if (!csv.open(QIODevice::WriteOnly) || !gf::core::writeAll(csv, comparisonCsv(out.measured, out.predicted, out.comparison))
        || !csv.commit())
        return fail("cannot write " + csv.fileName());
    out.csv = csv.fileName();
    if (error)
        error->clear();
    return out;
}

} // namespace gf::core
