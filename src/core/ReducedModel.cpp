#include "core/ReducedModel.h"

#include "core/Setup.h"
#include "core/ApplicationInfo.h"
#include "core/Convergence.h"
#include "core/MeshRun.h"
#include "core/Stress.h"
#include "core/StudyEdit.h"

#include <vtkCell.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkStringArray.h>
#include <vtkUnstructuredGrid.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QtEndian>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace gf::core {

namespace {

struct Fault {
    QString text;
};
[[noreturn]] void fault(const QString &text) { throw Fault{text}; }

std::vector<double> numbers(const QJsonValue &v, const QString &what, size_t count)
{
    std::vector<double> out;
    for (const QJsonValue &n : v.toArray()) {
        if (!n.isDouble())
            fault(what + ": not a list of numbers");
        out.push_back(n.toDouble());
    }
    if (out.size() != count)
        fault(QString("%1: %2 numbers, not %3").arg(what).arg(count).arg(out.size()));
    return out;
}

// The factor of K = variance exp(...) + noise, and the weights.
void prepare(ReducedModel::Process &p, const std::vector<std::vector<double>> &x)
{
    const size_t n = x.size();
    p.factor.assign(n, std::vector<double>(n, 0));
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j <= i; ++j) {
            double d = 0;
            for (size_t k = 0; k < p.lengths.size(); ++k)
                d += std::pow((x[i][k] - x[j][k]) / p.lengths[k], 2);
            double v = p.variance * std::exp(-d / 2) + (i == j ? p.noise + 1e-10 : 0);  // 1e-10: scikit-learn's own
            for (size_t k = 0; k < j; ++k)
                v -= p.factor[i][k] * p.factor[j][k];
            if (i == j) {
                if (!(v > 0))
                    fault("a process whose cases cannot be told apart");
                p.factor[i][i] = std::sqrt(v);
            } else {
                p.factor[i][j] = v / p.factor[j][j];
            }
        }
    std::vector<double> y = p.targets;
    for (size_t i = 0; i < n; ++i) {
        for (size_t k = 0; k < i; ++k)
            y[i] -= p.factor[i][k] * y[k];
        y[i] /= p.factor[i][i];
    }
    for (size_t i = n; i-- > 0;) {
        for (size_t k = i + 1; k < n; ++k)
            y[i] -= p.factor[k][i] * y[k];
        y[i] /= p.factor[i][i];
    }
    p.weights = y;
}

// How much of its shape, and one standard deviation.
std::pair<double, double> ask(const ReducedModel::Process &p, const std::vector<std::vector<double>> &x,
                              const std::vector<double> &at)
{
    double mean = 0, held = 0;
    std::vector<double> v(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        double d = 0;
        for (size_t k = 0; k < p.lengths.size(); ++k)
            d += std::pow((x[i][k] - at[k]) / p.lengths[k], 2);
        const double k = p.variance * std::exp(-d / 2);
        mean += k * p.weights[i];
        v[i] = k;
        for (size_t j = 0; j < i; ++j)
            v[i] -= p.factor[i][j] * v[j];
        v[i] /= p.factor[i][i];
        held += v[i] * v[i];
    }
    return {mean * p.scale, std::sqrt(std::max(0.0, p.variance + p.noise - held)) * std::abs(p.scale)};
}

QString words(double v, const QString &unit)
{
    return QString::number(v, 'g', 6) + (unit.isEmpty() ? QString() : " " + unit);
}

SweepParameter whereOf(const QJsonObject &input)
{
    const QJsonObject o = input["study"].toObject();
    SweepParameter p;
    p.name = input["name"].toString();
    p.item = o["item"].toString();
    p.field = o["field"].toString();
    p.geometry = o["geometry"].toString();
    p.script = o["script"].toString();
    p.constant = o["constant"].toString();
    return p;
}

double misesOf(const double s[6])
{
    return vonMises(SymmetricTensor{s[0], s[1], s[2], s[3], s[4], s[5]});
}

} // namespace

ReducedModel readReducedModel(const QString &folder, QString *error, bool fields)
{
    try {
        if (error)
            error->clear();
        const QDir dir(folder);
        QFile f(dir.filePath("model.json"));
        if (!f.open(QIODevice::ReadOnly))
            fault("no model.json in " + folder);
        ReducedModel m;
        m.json = QJsonDocument::fromJson(f.readAll()).object();
        const QJsonObject &o = m.json;
        if (o["format"].toString() != "gridforge-reduced-model")
            fault("model.json: its \"format\" is not \"gridforge-reduced-model\"");
        if (o["version"].toString().section('.', 0, 0) != "1")
            fault(QString("model.json: version \"%1\"; this program reads 1.x").arg(o["version"].toString()));
        m.name = o["name"].toString();
        for (const QJsonValue &v : o["parameters"].toArray()) {
            const QJsonObject p = v.toObject();
            const std::vector<double> range = numbers(p["range"], "parameters.range", 2);
            if (!(range[0] < range[1]))
                fault("parameters: a range from low to high");
            m.parameters.push_back({p["name"].toString(), p["unit"].toString(), range[0], range[1], p["usual"].toDouble(),
                                    whereOf(p), p["study"].toObject()["from card"].toBool()});
        }
        for (const QJsonValue &v : o["factors"].toArray()) {
            const QJsonObject p = v.toObject();
            m.factors.push_back({p["name"].toString(), p["unit"].toString(), p["usual"].toDouble(), whereOf(p)});
        }
        if (m.parameters.empty())
            fault("model.json: no parameters");
        for (const QJsonValue &c : o["cases"].toArray())
            m.cases.push_back(numbers(c, "cases", m.parameters.size()));
        if (m.cases.empty())
            fault("model.json: no cases it was trained on");
        // A number the prediction or its uncertainty is made of: missing,
        // it is said, never read as 0.
        auto needed = [](const QJsonObject &of, const QString &where, const char *key) {
            if (!of[key].isDouble())
                fault(QString("%1: no \"%2\"").arg(where, key));
            return of[key].toDouble();
        };
        m.peakScatter = needed(o, "model.json", "peak scatter");

        if (!fields)
            return m;
        QString why;
        m.mesh = readMeshFile(dir.filePath("mesh.vtu"), &why);
        if (!why.isEmpty() || m.mesh.points.empty())
            fault("mesh.vtu: " + why);
        const size_t n = size_t(m.mesh.points.front().grid->GetNumberOfPoints());
        QFile b(dir.filePath("arrays.bin"));
        if (!b.open(QIODevice::ReadOnly))
            fault("no arrays.bin in " + folder);
        const QByteArray bytes = b.readAll();
        size_t next = 0;
        auto take = [&](size_t count) {
            if ((next + count) * 4 > size_t(bytes.size()))
                fault("arrays.bin is shorter than model.json says");
            std::vector<float> out(count);
            for (float &v : out) {
                const quint32 raw = qFromLittleEndian<quint32>(bytes.constData() + 4 * next++);
                std::memcpy(&v, &raw, 4);
            }
            return out;
        };
        for (size_t k = 0; k <= m.parameters.size(); ++k)
            m.positions.push_back(take(3 * n));
        // A part's fields, or a flow's.
        QStringList given;
        for (const QJsonValue &v : o["fields"].toArray())
            given << v.toObject()["name"].toString();
        for (const char *name : given.contains("velocity") ? std::array{"velocity", "pressure"} : std::array{"DISP", "STRESS"})
            if (!given.contains(name))
                fault(QString("model.json: no field %1").arg(name));
        auto process = [&](const QJsonObject &r, const QString &where) {
            ReducedModel::Process p;
            p.variance = needed(r, where, "variance");
            p.noise = needed(r, where, "noise");
            p.scale = needed(r, where, "scale");
            p.lengths = numbers(r["lengths"], "lengths", m.parameters.size());
            p.targets = numbers(r["targets"], "targets", m.cases.size());
            prepare(p, m.cases);
            return p;
        };
        for (const QJsonValue &v : o["numbers"].toArray()) {
            const QJsonObject q = v.toObject();
            m.numbers.push_back({q["name"].toString(), q["unit"].toString(), needed(q, "numbers", "mean"),
                                 process(q["process"].toObject(), "numbers.process")});
        }
        for (const QJsonValue &v : o["fields"].toArray()) {
            const QJsonObject q = v.toObject();
            ReducedModel::Field field;
            field.name = q["name"].toString();
            field.unit = q["unit"].toString(field.name == "DISP" ? "mm" : field.name == "STRESS" ? "MPa" : "");
            field.components = q["components"].toInt();
            if (field.components < 1 || field.components > 9)
                fault("fields: 1 to 9 components");
            // Read by their components when it predicts.
            for (const auto &[known, has] : {std::pair{"DISP", 3}, std::pair{"velocity", 3}, std::pair{"STRESS", 6}})
                if (field.name == known && field.components != has)
                    fault(QString("fields: %1 has %2 components, not %3").arg(field.name).arg(has).arg(field.components));
            field.constant = q["constant"].toDouble(1);
            const QJsonObject powers = q["powers"].toObject();
            for (auto it = powers.begin(); it != powers.end(); ++it)
                field.powers[it.key()] = it.value().toDouble();
            field.mean = take(n * size_t(field.components));
            for (const QJsonValue &g : q["processes"].toArray()) {
                field.processes.push_back(process(g.toObject(), "fields.processes"));
                field.shapes.push_back(take(field.mean.size()));
            }
            m.fields.push_back(std::move(field));
        }
        if (next * 4 != size_t(bytes.size()))
            fault("arrays.bin is longer than model.json says");
        return m;
    } catch (const Fault &f) {
        if (error)
            *error = QString("the model cannot be read: %1").arg(f.text);
        return {};
    }
}

Prediction predict(const ReducedModel &model, const std::map<QString, double> &inputs, QString *error)
{
    try {
        if (error)
            error->clear();
        Prediction out;
        out.inside = true;
        std::vector<double> at, raw;
        QStringList names;
        for (const ReducedModel::Parameter &p : model.parameters) {
            const auto given = inputs.find(p.name);
            const double v = given == inputs.end() ? p.usual : given->second;
            if (!std::isfinite(v))
                fault(p.name + " is not a number");
            names << p.name;
            out.inputs[p.name] = v;
            raw.push_back(v);
            at.push_back((v - p.from) / (p.to - p.from));
            if (v < p.from || v > p.to) {
                out.inside = false;
                out.outside << QString("%1 %2, trained over %3 to %4").arg(p.name, words(v, p.unit), words(p.from, {}),
                                                                          words(p.to, p.unit));
            }
        }
        for (const ReducedModel::Factor &f : model.factors) {
            const auto given = inputs.find(f.name);
            const double v = given == inputs.end() ? f.usual : given->second;
            if (!(v > 0) || !std::isfinite(v))
                fault(f.name + " is above 0");
            names << f.name;
            out.inputs[f.name] = v;
        }
        for (const auto &[name, v] : inputs)
            if (!names.contains(name))
                fault(QString("the model has no input \"%1\"; it has %2").arg(name, names.join(", ")));

        auto *reference = model.mesh.points.front().grid.Get();
        const vtkIdType n = reference->GetNumberOfPoints();
        vtkNew<vtkUnstructuredGrid> grid;
        grid->CopyStructure(reference);
        vtkNew<vtkPoints> points;
        points->SetDataTypeToDouble();
        points->SetNumberOfPoints(n);
        for (vtkIdType i = 0; i < n; ++i) {
            double x[3];
            for (int c = 0; c < 3; ++c) {
                x[c] = model.positions[0][size_t(3 * i + c)];
                for (size_t k = 0; k < raw.size(); ++k)
                    x[c] += raw[k] * model.positions[k + 1][size_t(3 * i + c)];
            }
            points->SetPoint(i, x);
        }
        grid->SetPoints(points);
        // Each element still the right way out, as on the reference: its
        // first four corners' volume of one sign.
        for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
            vtkIdType count = 0;
            const vtkIdType *ids = nullptr;
            grid->GetCellPoints(c, count, ids);
            if (count < 4)
                continue;
            auto volume = [&](vtkUnstructuredGrid *g) {
                double p[4][3];
                for (int k = 0; k < 4; ++k)
                    g->GetPoint(ids[k], p[k]);
                double a[3], b[3], d[3];
                for (int k = 0; k < 3; ++k)
                    a[k] = p[1][k] - p[0][k], b[k] = p[2][k] - p[0][k], d[k] = p[3][k] - p[0][k];
                return a[0] * (b[1] * d[2] - b[2] * d[1]) - a[1] * (b[0] * d[2] - b[2] * d[0])
                       + a[2] * (b[0] * d[1] - b[1] * d[0]);
            };
            if (!(volume(grid) * volume(reference) > 0))
                fault("no such shape: " + (out.outside.isEmpty() ? QString("the model's mesh turns inside out")
                                                                 : out.outside.join("; ")));
        }

        vtkSmartPointer<vtkDoubleArray> stress;
        std::vector<double> deviation(size_t(n), 0.0);  // of the von Mises stress
        for (const ReducedModel::Field &f : model.fields) {
            double scale = f.constant;
            for (const auto &[name, power] : f.powers) {
                const auto it = out.inputs.find(name);
                if (it == out.inputs.end())
                    fault(QString("model.json: %1 goes by \"%2\", which is no input").arg(f.name, name));
                scale *= std::pow(it->second, power);
            }
            std::vector<double> value(f.mean.begin(), f.mean.end());
            std::vector<double> spread;
            for (size_t k = 0; k < f.shapes.size(); ++k) {
                const auto [much, sure] = ask(f.processes[k], model.cases, at);
                spread.push_back(sure);
                for (size_t i = 0; i < value.size(); ++i)
                    value[i] += much * f.shapes[k][i];
            }
            vtkNew<vtkDoubleArray> array;
            array->SetName(f.name.toUtf8().constData());
            array->SetNumberOfComponents(f.components);
            array->SetNumberOfTuples(n);
            for (size_t i = 0; i < value.size(); ++i)
                array->SetValue(vtkIdType(i), value[i] * scale);
            grid->GetPointData()->AddArray(array);
            if (f.name == "STRESS" && f.components == 6) {
                stress = array;
                // How the von Mises stress moves with each shape there.
                for (vtkIdType i = 0; i < n; ++i) {
                    const double *s = &value[size_t(6 * i)];
                    const double now = misesOf(s);
                    double sum = 0;
                    for (size_t k = 0; k < f.shapes.size(); ++k) {
                        constexpr double h = 1e-6;
                        double moved[6];
                        for (int c = 0; c < 6; ++c)
                            moved[c] = s[c] + h * f.shapes[k][size_t(6 * i + c)];
                        sum += std::pow((misesOf(moved) - now) / h * spread[k], 2);
                    }
                    deviation[size_t(i)] = scale * std::sqrt(sum + std::pow(model.peakScatter * now, 2));
                }
            }
        }
        if (stress) {
            addDerivedStresses(grid, stress);
            vtkNew<vtkDoubleArray> d;
            d->SetName("von Mises stress, standard deviation (predicted)");
            d->SetNumberOfTuples(n);
            vtkDataArray *m = grid->GetPointData()->GetArray(kVonMisesName);
            for (vtkIdType i = 0; i < n; ++i) {
                d->SetValue(i, deviation[size_t(i)]);
                if (m->GetTuple1(i) > out.peak) {
                    out.peak = m->GetTuple1(i);
                    out.peakDeviation = deviation[size_t(i)];
                }
            }
            grid->GetPointData()->AddArray(d);
        }
        if (vtkDataArray *u = grid->GetPointData()->GetArray("DISP"))
            for (vtkIdType i = 0; i < n; ++i) {
                const double *v = u->GetTuple3(i);
                out.displacement = std::max(out.displacement, std::hypot(v[0], v[1], v[2]));
            }
        // A flow's speed, as its solver's results have it.
        if (vtkDataArray *u = grid->GetPointData()->GetArray("velocity"); u && u->GetNumberOfComponents() == 3) {
            vtkNew<vtkDoubleArray> speed;
            speed->SetName("speed");
            speed->SetNumberOfTuples(n);
            for (vtkIdType i = 0; i < n; ++i) {
                const double *v = u->GetTuple3(i);
                speed->SetValue(i, std::hypot(v[0], v[1], v[2]));
            }
            grid->GetPointData()->AddArray(speed);
        }
        auto unitOf = [&](const char *field) {
            for (const ReducedModel::Field &f : model.fields)
                if (f.name == field)
                    return f.unit;
            return QString();
        };
        if (stress)
            out.numbers = {{"largest von Mises stress", unitOf("STRESS"), out.peak, out.peakDeviation},
                           {"largest displacement", unitOf("DISP"), out.displacement, -1}};
        for (const ReducedModel::Number &q : model.numbers) {
            const auto [much, sure] = ask(q.process, model.cases, at);
            out.numbers.push_back({q.name, q.unit, q.mean + much, sure});
        }
        QStringList given;
        for (const QString &name : names) {
            QString unit;
            for (const auto &p : model.parameters)
                unit = p.name == name ? p.unit : unit;
            for (const auto &p : model.factors)
                unit = p.name == name ? p.unit : unit;
            given << name + " " + words(out.inputs[name], unit);
        }
        out.series.sets = model.mesh.sets;
        out.series.provenance << "PREDICTION, not solved: by the model \"" + model.name + "\""
                              << "at: " + given.join(", ")
                              << (out.inside ? QString("inside the range it was trained over")
                                             : "OUTSIDE the range it was trained over: " + out.outside.join("; "))
                              << "trained on: " + model.json["trained on"].toString()
                              << QString("predicted by: %1 %2 (build %3)")
                                     .arg(applicationName(), applicationVersion(), applicationBuild());
        // A model trained before 2026-12-25 does not say.
        if (const QString units = unitsLine(model.json["units"].toString()); !units.isEmpty())
            out.series.provenance << units;
        vtkNew<vtkStringArray> provenance;
        provenance->SetName("provenance");
        for (const QString &line : out.series.provenance)
            provenance->InsertNextValue(line.toStdString());
        grid->GetFieldData()->AddArray(provenance);
        out.series.points.push_back({1.0, grid.GetPointer(), "prediction, not solved"});
        return out;
    } catch (const Fault &f) {
        if (error)
            *error = f.text;
        return {};
    }
}

QJsonObject predictionReport(const ReducedModel &model, const Prediction &p)
{
    QJsonObject inputs, ranges;
    for (const auto &[name, v] : p.inputs)
        inputs[name] = v;
    for (const ReducedModel::Parameter &q : model.parameters)
        ranges[q.name] = QJsonArray{q.from, q.to};
    QJsonArray numbers;
    for (const Prediction::Number &q : p.numbers) {
        QJsonObject one{{"name", q.name}, {"unit", q.unit}, {"value", q.value}};
        if (q.deviation >= 0)
            one["standard deviation"] = q.deviation;
        numbers.append(one);
    }
    QJsonObject report{{"format", "gridforge-results"},
            {"version", "1.0"},
            {"trust", "surrogate"},
            {"solver", "prediction by " + model.name},
            {"files", QJsonArray{"results/results.vtkhdf"}},
            {"time points", QJsonArray{1.0}},
            {"provenance", QJsonArray::fromStringList(p.series.provenance)},
            {"time point names", QJsonArray{"prediction, not solved"}},
            {"notes", QJsonArray::fromStringList(p.outside)},
            {"prediction", QJsonObject{{"inputs", inputs},
                                       {"inside", p.inside},
                                       {"trained over", ranges},
                                       {"trained on", model.json["trained on"]},
                                       {"measured error", model.json["measured error"]},
                                       {"judged by", model.json["judged by"].toString("peak von Mises")},
                                       {"numbers", numbers}}}};
    if (!unitsLine(model.json["units"].toString()).isEmpty())
        report["units"] = model.json["units"];
    // Shown first, as a flow's solved results are.
    if (p.series.points.front().grid->GetPointData()->HasArray("speed"))
        report["show"] = "speed";
    return report;
}

namespace {

// A prediction's numbers; those of a report made before they were a list.
QJsonArray numbersOf(const QJsonObject &prediction)
{
    if (prediction.contains("numbers"))
        return prediction["numbers"].toArray();
    return {QJsonObject{{"name", "largest von Mises stress"}, {"unit", "MPa"},
                        {"value", prediction["largest von Mises stress"]},
                        {"standard deviation", prediction["its standard deviation"]}},
            QJsonObject{{"name", "largest displacement"}, {"unit", "mm"}, {"value", prediction["largest displacement"]}}};
}

} // namespace

QStringList predictedNumbers(const QJsonObject &report)
{
    const QJsonObject p = report["prediction"].toObject();
    QStringList out;
    for (const QJsonValue &v : numbersOf(p)) {
        const QJsonObject q = v.toObject();
        const bool known = p["inside"].toBool() && q["standard deviation"].isDouble();
        out << QString("%1 %2%3").arg(q["name"].toString(), words(q["value"].toDouble(), q["unit"].toString()),
                                      known ? ", give or take " + QString::number(2 * q["standard deviation"].toDouble(), 'g', 2)
                                            : QString());
    }
    return out;
}

QString measuredWords(const QJsonObject &of)
{
    const QJsonObject held = of["measured error"].toObject()["held out"].toObject();
    const QString by = of["judged by"].toString("peak von Mises");
    const QJsonValue mean = held[by + ", mean %"], worst = held[by + ", worst %"];
    if (!mean.isDouble() || held["cases"].toInt() < 1)
        return {};
    auto percent = [](double v) {
        return v < 0.01 ? QString("under 0.01") : QString::number(QString::number(v, 'g', 2).toDouble());
    };
    return QString("its %1 was %2 % off on average%3, on %4 solves it had not seen")
        .arg(by == "peak von Mises" ? by + " stress" : by, percent(mean.toDouble()),
             worst.isDouble() ? QString(", %1 % at worst").arg(percent(worst.toDouble())) : QString())
        .arg(held["cases"].toInt());
}

bool modelIsOf(const ReducedModel &model, const QJsonObject &study, const QString &studyFolder)
{
    Sweep usual;
    std::vector<double> values;
    auto add = [&](const SweepParameter &where, double v) {
        if (!where.item.isEmpty()) {
            usual.parameters.push_back(where);
            values.push_back(v);
        }
    };
    for (const auto &p : model.parameters)
        if (!p.fromCard)
            add(p.where, p.usual);
    for (const auto &f : model.factors)
        add(f.where, f.usual);
    QString error;
    QJsonObject as = caseStudy(study, usual, values, &error);
    for (const auto &p : model.parameters)
        if (p.fromCard && error.isEmpty())  // as it was: none typed
            as = withEdit(as, p.where.item, {{p.where.field, std::nullopt}}, &error);
    const QString trained = model.json["study fingerprint"].toString();
    return error.isEmpty() && !trained.isEmpty() && studyFingerprint(studyFolder, as) == trained;
}

Sweep solveInstead(const ReducedModel &model, const QString &modelFolder, const std::map<QString, double> &inputs,
                   const QString &study, QString *error)
{
    error->clear();
    Sweep s;
    s.cases = Sweep::Cases::Listed;
    s.study = study;
    auto add = [&](SweepParameter where, double usual) {
        if (where.item.isEmpty() && where.constant.isEmpty())
            *error = QString("the model does not say what \"%1\" is in the study").arg(where.name);
        if (!where.script.isEmpty())
            where.script = QDir(modelFolder).absoluteFilePath(where.script);
        const auto given = inputs.find(where.name);
        where.values = {given == inputs.end() ? usual : given->second};
        s.parameters.push_back(where);
    };
    for (const auto &p : model.parameters)
        add(p.where, p.usual);
    for (const auto &f : model.factors)
        add(f.where, f.usual);
    return s;
}

QStringList predictionWords(const QJsonObject &report)
{
    const QJsonObject p = report["prediction"].toObject();
    QString at, by = report["solver"].toString();
    for (const QJsonValue &line : report["provenance"].toArray())
        if (line.toString().startsWith("at: "))
            at = line.toString().mid(4);
    by.remove("prediction by ");
    QStringList lines{"PREDICTION, not solved, by the model \"" + by + "\"", at};
    if (!p["inside"].toBool()) {
        QStringList out;
        for (const QJsonValue &n : report["notes"].toArray())
            out << n.toString();
        return lines << "OUTSIDE its range: " + out.join("; ") + "; how far off is not known";
    }
    const QString measured = measuredWords(p);
    return lines << "inside its range; " + (measured.isEmpty() ? "how far off it is was never measured" : measured);
}

QString againstSolve(const QJsonObject &report, const SweepTable &solved)
{
    const QJsonObject p = report["prediction"].toObject(), inputs = p["inputs"].toObject();
    static const QRegularExpression unit(" \\(([^()]+)\\)$");
    if (solved.cases.size() != 1 || solved.cases[0].state != "solved" || solved.parameters.size() != inputs.size())
        return {};
    const SweepTable::Case &c = solved.cases[0];
    for (int k = 0; k < solved.parameters.size(); ++k) {
        const QJsonValue v = inputs[QString(solved.parameters[k]).remove(unit)];
        if (!v.isDouble() || std::abs(v.toDouble() - c.values[size_t(k)]) > 1e-9 * std::abs(c.values[size_t(k)]))
            return {};
    }
    QStringList words;
    for (const QJsonValue &v : numbersOf(p))
        for (const auto &[quantity, value] : c.gave)
            if (const QString name = v["name"].toString(); QString(quantity).remove(unit) == name && value != 0) {
                const double off = 100 * (v["value"].toDouble() / value - 1);
                words << QString("%1 %2 %3, the prediction %4")
                             .arg(name, QString::number(value, 'g', 5), unit.match(quantity).captured(1),
                                  std::abs(off) < 0.01 ? QString("within 0.01 %")
                                                       : QString("%1 % %2").arg(QString::number(std::abs(off), 'f', 2),
                                                                                off < 0 ? "low" : "high"));
            }
    return words.isEmpty() ? QString() : "Solved: " + words.join("; ");
}

} // namespace gf::core
