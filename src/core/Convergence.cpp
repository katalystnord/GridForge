#include "core/Convergence.h"
#include "core/Hdf5.h"

#include <QJsonDocument>
#include <QFile>
#include <QDir>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QFileInfo>

#include <vtkDataAssembly.h>
#include <vtkDataArray.h>
#include <vtkHDFReader.h>
#include <vtkInformation.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkStreamingDemandDrivenPipeline.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <string>
#include <cmath>

namespace gf::core {

Convergence convergence(double coarse, double medium, double fine, double rCoarse, double rFine)
{
    Convergence c;
    if (!(std::min(rCoarse, rFine) >= kLeastRatio)) {
        c.kind = Convergence::Kind::TooAlike;
        return c;
    }
    const double finer = medium - fine;      // f2 - f1
    const double coarser = coarse - medium;  // f3 - f2
    // Differences below what single precision results keep are none.
    const double scale = std::max({std::abs(coarse), std::abs(medium), std::abs(fine)});
    const double none = 1e-6 * scale;
    if (std::abs(finer) <= none && std::abs(coarser) <= none) {
        c.kind = Convergence::Kind::Unchanged;
        return c;
    }
    if (std::abs(coarser) <= none) {
        // The coarse two agree and the fine one moved: no order to find.
        c.kind = std::abs(finer) < 0.005 * scale ? Convergence::Kind::Scattered : Convergence::Kind::Diverging;
        c.ratio = INFINITY;
        return c;
    }
    c.ratio = finer / coarser;
    const double small = 0.005 * scale;
    const bool scattered = std::abs(finer) < small && std::abs(coarser) < small;
    const bool even = std::abs(rCoarse - rFine) <= 1e-12 * rFine;
    // With unequal ratios a value that converges may move more at the larger
    // one (1.3, then 1.5: first order gives 1.11); the order below says.
    if (c.ratio <= -1 || (even && c.ratio >= 1)) {
        c.kind = scattered ? Convergence::Kind::Scattered : Convergence::Kind::Diverging;
        return c;
    }
    if (c.ratio < 0) {
        c.kind = Convergence::Kind::Oscillating;
        return c;
    }
    c.kind = Convergence::Kind::Converging;
    if (std::abs(finer) <= none) {
        // Settled already on the medium mesh.
        c.order = INFINITY;
        c.extrapolated = fine;
        c.band = 0;
        return c;
    }
    const double steps = coarser / finer;  // 1 / R, above 1
    if (even) {
        c.order = std::log(steps) / std::log(rFine);
    } else {
        // f = f0 + C h^p for h = 1, rFine, rFine rCoarse: the steps' ratio
        // as a function of p rises from ln rCoarse / ln rFine (p -> 0).
        auto stepsAt = [&](double p) {
            const double a = std::pow(rFine, p);
            return a * (std::pow(rCoarse, p) - 1) / (a - 1);
        };
        double lo = 1e-9, hi = 10;
        if (steps <= stepsAt(lo)) {
            c.kind = scattered     ? Convergence::Kind::Scattered
                     : steps <= 1 ? Convergence::Kind::Diverging
                                  : Convergence::Kind::Climbing;
            return c;
        }
        if (steps >= stepsAt(hi)) {
            c.kind = Convergence::Kind::Irregular;
            return c;
        }
        for (int i = 0; i < 200; ++i) {
            const double mid = (lo + hi) / 2;
            (stepsAt(mid) < steps ? lo : hi) = mid;
        }
        c.order = (lo + hi) / 2;
    }
    if (!(c.order > 0 && c.order <= 10)) {
        c.kind = Convergence::Kind::Irregular;
        return c;
    }
    if (c.order < kLeastOrder) {
        c.kind = scattered ? Convergence::Kind::Scattered : Convergence::Kind::Climbing;
        return c;
    }
    const double rp = std::pow(rFine, c.order);
    c.extrapolated = fine + (fine - medium) / (rp - 1);
    c.band = 1.25 * std::abs(finer / fine) / (rp - 1);
    c.held = c.order > kMostOrder;
    if (c.held) {
        c.extrapolated = fine + (fine - medium) / (rFine * rFine - 1);
        c.band = 3 * std::abs(finer / fine) / (rFine * rFine - 1);
    }
    return c;
}

double refinementRatio(double coarseElements, double fineElements)
{
    return std::cbrt(fineElements / coarseElements);
}

QString convergenceWords(const QString &quantity, const QString &unit, double coarse, double medium, double fine,
                         double rCoarse, double rFine, bool ofAFlow)
{
    auto v = [&](double x) { return QString::number(x, 'g', 5); };
    auto pct = [](double x) { return QString::number(100 * x, 'g', 2) + " %"; };
    const QString head = QString("%1: %2 %3 on the finest mesh; ").arg(quantity, v(fine), unit);
    const QString three = QString("(%1, %2, %3 %4)").arg(v(coarse), v(medium), v(fine), unit);
    const QString finestTwo = pct(std::abs((medium - fine) / fine));
    const Convergence c = convergence(coarse, medium, fine, rCoarse, rFine);
    switch (c.kind) {
    case Convergence::Kind::TooAlike:
        return head + QString("the check cannot tell: the three meshes are too alike (element sizes' ratios %1 and %2, "
                              "where %3 is the least). Something other than the largest element sets their sizes, as "
                              "wall layers and a solve's own error do")
                          .arg(QString::number(rCoarse, 'f', 2), QString::number(rFine, 'f', 2))
                          .arg(kLeastRatio);
    case Convergence::Kind::Unchanged:
        return head + "the same on all three meshes";
    case Convergence::Kind::Scattered:
        return head + QString("it moves by %1 at most between the meshes %2, with no steady trend to extrapolate")
                          .arg(pct(std::max(std::abs(medium - fine), std::abs(coarse - medium)) / std::abs(fine)), three);
    case Convergence::Kind::Oscillating:
        return head + QString("oscillating %1: no order to extrapolate with; the finest two differ by %2")
                          .arg(three, finestTwo);
    case Convergence::Kind::Irregular:
        return head + QString("settling %1, but not at a steady rate: no order to extrapolate with; the finest "
                              "two differ by %2")
                          .arg(three, finestTwo);
    case Convergence::Kind::Climbing:
    case Convergence::Kind::Diverging: {
        const QString moves =
            c.kind == Convergence::Kind::Diverging
                ? "it moves more with each finer mesh " + three
                : QString("it hardly slows with each finer mesh %1; order %2, under %3)")
                      .arg(three.chopped(1))
                      .arg(QString::number(c.order, 'f', c.order >= 0.45 ? 2 : 1))
                      .arg(kLeastOrder);
        if (ofAFlow)
            return head + QString("NOT converging: %1. The meshes are still too coarse to tell where it settles: "
                                  "start from a finer one")
                              .arg(moves);
        // Three values cannot tell these two apart: a round hole's peak,
        // its meshes too coarse, moved 0.6 % and then 3.3 % towards the
        // hand answer (examples/first-study).
        return head + QString("NOT converging: %1. Either the meshes are still "
                              "too coarse where it peaks, as round a hole or a fillet: mesh finer there (Refine by "
                              "Error does). Or it peaks at a sharp corner, or at a load or support on an edge or a "
                              "point, and grows without end: read the result away from there, or round the corner")
                          .arg(moves);
    }
    case Convergence::Kind::Converging:
        if (std::isinf(c.order))
            return head + "converged: the medium and finest meshes agree";
        if (c.held)
            return head + QString("it moves less with each finer mesh %1, but faster than the elements converge (order "
                                  "%2), so the rate is not to be trusted: taken as order 2, the finest mesh is within "
                                  "%3 of the answer (grid convergence index, factor of safety 3)")
                              .arg(three, QString::number(c.order, 'f', 1), pct(c.band));
        return head + QString("converging (order %1), %2 %3 at zero element size, the finest mesh within %4 of it "
                              "(grid convergence index)")
                          .arg(QString::number(c.order, 'f', 1), v(c.extrapolated), unit, pct(c.band));
    }
    return head;
}

ResultPeaks resultPeaks(const QString &path)
{
    ResultPeaks peaks;
    if (!QFileInfo(path).isFile()) {
        peaks.error = "cannot read " + path;
        return peaks;
    }
    const auto hdf5 = lockHdf5();  // held until the reader is gone (core/Hdf5.h)
    const LeftOpenClosed closing(path);  // what the reader leaves open, once it is gone
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(path.toUtf8().constData());
    reader->UpdateInformation();
    // The last time point; a file of one may report none (VTK 9.5), and
    // then the one it holds is read.
    vtkInformation *info = reader->GetOutputInformation(0);
    if (info->Has(vtkStreamingDemandDrivenPipeline::TIME_STEPS())) {
        const int n = info->Length(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
        if (n > 0)
            reader->UpdateTimeStep(info->Get(vtkStreamingDemandDrivenPipeline::TIME_STEPS())[n - 1]);
        else
            reader->Update();
    } else {
        reader->Update();
    }
    // The Model block (/<root>/Model, as core::writeVtkHdf puts it).
    auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    vtkDataAssembly *a = c ? c->GetDataAssembly() : nullptr;
    const int node = a ? a->GetFirstNodeByPath((std::string("/") + a->GetRootNodeName() + "/Model").c_str()) : -1;
    const std::vector<unsigned int> sets = node < 0 ? std::vector<unsigned int>{} : a->GetDataSetIndices(node, false);
    auto *g = sets.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(sets[0], 0)) : nullptr;
    if (!g) {
        peaks.error = path + ": no Model block (not a GridForge results file)";
        return peaks;
    }
    vtkPointData *pd = g->GetPointData();
    for (const char *name : {"DISP", "U", "displacement"}) {
        vtkDataArray *d = pd->GetArray(name);
        if (!d || d->GetNumberOfComponents() != 3)
            continue;
        for (vtkIdType i = 0; i < d->GetNumberOfTuples(); ++i) {
            const double *v = d->GetTuple3(i);
            peaks.displacement = std::max(peaks.displacement, std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
        }
        break;
    }
    if (vtkDataArray *m = pd->GetArray("von Mises stress (derived)"))
        if (const double most = m->GetRange(0)[1]; m->GetRange(0)[0] <= most)  // else NaN throughout: its step gave none
            peaks.vonMises = most;
    if (vtkDataArray *t = pd->GetArray("NDTEMP")) {
        const double *range = t->GetRange(0);
        if (range[0] <= range[1])
            peaks.temperatures = range[1] - range[0];
    }
    return peaks;
}

QJsonObject finerStudy(QJsonObject study, double by)
{
    if (by == 1)
        return study;
    // A turbulent flow's layers stay as they are: the wall law holds at a
    // certain first thickness, and the meshes are compared by the same law.
    bool turbulent = false;
    for (const QJsonValue &s : study["setup"].toObject()["steps"].toArray())
        turbulent = turbulent || s.toObject().contains("turbulence");
    QJsonArray steps = study["steps"].toArray();
    for (int k = 0; k < steps.size(); ++k) {
        QJsonObject step = steps[k].toObject();
        if (step["kind"].toString() != "mesh")
            continue;
        QJsonObject p = step["parameters"].toObject();
        p["finer"] = p.value("finer").toDouble(1) * by;
        if (QJsonObject layers = p.value("layers").toObject(); !turbulent && layers.contains("firstThickness")) {
            layers["firstThickness"] = layers["firstThickness"].toDouble() / by;
            p["layers"] = layers;
        }
        step["parameters"] = p;
        steps[k] = step;
    }
    study["steps"] = steps;
    return study;
}

std::vector<FlowValue> flowValues(const QJsonObject &results, QString *error)
{
    error->clear();
    const QJsonObject flow = results["flow"].toObject();
    if (flow.isEmpty()) {
        *error = "the results are not a flow's";
        return {};
    }
    // Over time it is what it is at its end, not converged to anything.
    if (!flow.contains("over time") && !flow["converged"].toBool()) {
        *error = "the flow had not converged when its iterations ran out; what it lacks would be taken for the mesh's";
        return {};
    }
    std::vector<FlowValue> out;
    // Driven by its pressures, the drop is all but given: what comes is the answer.
    if (flow["driven by pressure"].toBool())
        out.push_back({"flow rate", flow["flow unit"].toString(), flow["inflow"].toDouble()});
    out.push_back({"pressure drop", flow["pressure unit"].toString(), flow["pressure drop"].toDouble()});
    for (const QJsonValue &v : flow["forces"].toArray()) {
        const QJsonArray f = v["force"].toArray();
        out.push_back({"force on " + v["on"].toString(), flow["force unit"].toString(),
                       std::hypot(f.at(0).toDouble(), f.at(1).toDouble(), f.at(2).toDouble())});
    }
    return out;
}

QString wallDistanceWords(const QJsonObject &results)
{
    auto n = [](const QJsonValue &v) { return QString::number(v.toDouble(), 'g', 3); };
    QStringList each;
    for (const QJsonValue &w : results["flow"].toObject()["y+"].toArray())
        each << QString("%1 on %2 (%3 to %4)").arg(n(w["average"]), w["on"].toString(), n(w["least"]), n(w["most"]));
    return each.isEmpty() ? QString() : "y+ " + each.join(", ");
}

QString meshCheckFolder(const QString &studyFolder)
{
    return QDir::cleanPath(QFileInfo(studyFolder).absoluteFilePath()) + "-mesh-check";
}

QString studyFingerprint(const QString &folder, const QJsonObject &study)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QJsonDocument(QJsonObject{{"setup", study.value("setup")}, {"steps", study.value("steps")}})
                     .toJson(QJsonDocument::Compact));
    QStringList files;
    for (const QJsonValue &step : study.value("steps").toArray())
        files << step.toObject().value("file").toString();
    const QJsonObject materials = study.value("setup").toObject().value("materials").toObject();
    for (const QString &name : materials.keys()) {
        for (const char *key : {"card", "plastic"})
            files << materials.value(name).toObject().value(key).toString();
        for (const QJsonValue &parent : materials.value(name).toObject().value("parents").toArray())
            files << parent.toString();
    }
    const QJsonObject mapped = study.value("setup").toObject().value("mapped").toObject();
    for (const QString &group : mapped.keys())
        files << mapped.value(group).toObject().value("file").toString();
    for (const QString &name : files) {
        QFile f(QDir(folder).filePath(name));
        if (name.isEmpty() || !f.open(QIODevice::ReadOnly))
            continue;
        hash.addData(name.toUtf8());
        hash.addData(&f);
    }
    return QString::fromLatin1(hash.result().toHex());
}

MeshCheck readMeshCheck(const QString &studyFolder)
{
    MeshCheck check;
    auto read = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    };
    const QJsonObject report = read(QDir(meshCheckFolder(studyFolder)).filePath("convergence.json"));
    const QJsonObject words = report.value("verdicts").toObject(), settles = report.value("settles").toObject();
    for (const QString &quantity : words.keys())
        check.verdicts.push_back({words.value(quantity).toString(), settles.value(quantity).toBool()});
    const QString of = report.value("fingerprint").toString();
    check.current =
        !of.isEmpty() && of == studyFingerprint(studyFolder, read(QDir(studyFolder).filePath("study.json")));
    return check;
}

} // namespace gf::core
