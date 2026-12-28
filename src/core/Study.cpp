#include "core/Study.h"
#include "core/FieldCompare.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QJsonDocument>

#include <algorithm>

namespace gf::core {

const StudyStep *Study::step(const QString &id) const
{
    for (const StudyStep &s : steps)
        if (s.id == id)
            return &s;
    return nullptr;
}

std::vector<const StudyStep *> Study::stepsOf(const QString &kind) const
{
    std::vector<const StudyStep *> out;
    for (const StudyStep &s : steps)
        if (s.kind == kind)
            out.push_back(&s);
    return out;
}

namespace {

struct Fault {
    QString text;
};
[[noreturn]] void fault(const QString &text) { throw Fault{text}; }

// What each kind of step gives (study spec, 2.1).
QStringList outputsOf(const QString &kind)
{
    if (kind == "input")
        return {"file"};
    if (kind == "mesh")
        return {"mesh"};
    if (kind == "compare")
        return {"comparison"};
    return {"results"};  // solve, derive
}

Study fromJson(const QJsonObject &o, const QString &folder);

Study read(const QString &path)
{
    const QFileInfo info(path);
    const QString file = info.isDir() ? QDir(path).filePath("study.json") : path;
    // A study is its folder, and its file has one name: given another, the
    // mesh check and refining went on with study.json (review 2026-12-26).
    if (info.isFile() && info.fileName() != "study.json")
        fault(QString("%1 is not a study's file, which is study.json in the study's folder").arg(path));
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        fault("no study.json in " + (info.isDir() ? path : info.absolutePath()));
    QJsonParseError parse;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll(), &parse).object();
    if (parse.error != QJsonParseError::NoError)
        fault(QString("study.json: %1 at byte %2").arg(parse.errorString()).arg(parse.offset));
    return fromJson(o, QFileInfo(file).absolutePath());
}

Study fromJson(const QJsonObject &o, const QString &folder)
{
    if (o["format"].toString() != "gridforge-study")
        fault(QString("study.json: not a GridForge study (its format is \"%1\")").arg(o["format"].toString()));
    // Read, not passed over (review 2026-11-28): a study of a later
    // version may mean what this program would read otherwise.
    if (!o["version"].toString().startsWith("1."))
        fault(QString("study.json: version %1 is not one this application reads (1.x)").arg(o["version"].toString()));

    Study study;
    study.folder = folder;
    const QJsonArray steps = o["steps"].toArray();
    for (int i = 0; i < steps.size(); ++i) {
        const QString where = QString("steps[%1]").arg(i);
        const QJsonObject s = steps[i].toObject();
        StudyStep step;
        step.id = s["id"].toString();
        if (step.id.isEmpty())
            fault(where + ": no id");
        // It names the step's folder (steps/<id>/runs) and its links
        // ("<id>.<output>"): a name, never a path.
        static const QRegularExpression name("^[A-Za-z0-9_-]+$");
        if (!name.match(step.id).hasMatch())
            fault(QString("%1: the id \"%2\" is a name of letters, digits, - and _ (it names the step's folder)")
                      .arg(where, step.id));
        if (study.step(step.id))
            fault(QString("%1: the id \"%2\" is used twice").arg(where, step.id));
        step.kind = s["kind"].toString();
        if (!QStringList{"input", "mesh", "solve", "derive", "compare"}.contains(step.kind))
            fault(QString("%1: kind \"%2\" is not input, mesh, solve, derive or compare").arg(where, step.kind));
        step.by = s["by"].isObject() ? s["by"].toObject()["toolkit"].toString() : s["by"].toString();
        step.file = s["file"].toString();
        // A study's files live in its folder (spec section 1).
        if (!step.file.isEmpty()) {
            const QString clean = QDir::cleanPath(step.file);
            if (QDir::isAbsolutePath(step.file) || clean == ".." || clean.startsWith("../"))
                fault(QString("%1.file: \"%2\" is outside the study's folder; a study's files live in it")
                          .arg(where, step.file));
            step.file = clean;
        }
        if (step.kind == "input" && !QFileInfo(QDir(study.folder).filePath(step.file)).isFile())
            fault(QString("%1: no file %2 in the study's folder").arg(where, step.file));
        step.parameters = s["parameters"].toObject();
        const QJsonObject inputs = s["inputs"].toObject();
        for (auto it = inputs.begin(); it != inputs.end(); ++it) {
            const QString at = QString("%1.inputs.%2").arg(where, it.key());
            // It names a folder in a derive step's job.
            if (!name.match(it.key()).hasMatch())
                fault(QString("%1.inputs: \"%2\" is a name of letters, digits, - and _").arg(where, it.key()));
            QStringList links;
            if (it.value().isArray())
                for (const QJsonValue &v : it.value().toArray())
                    links << v.toString();
            else
                links << it.value().toString();
            for (const QString &link : links) {
                const QString from = link.section('.', 0, 0), output = link.section('.', 1);
                const StudyStep *source = study.step(from);
                if (!source) {
                    bool later = false;
                    for (int k = i + 1; k < steps.size(); ++k)
                        later = later || steps[k].toObject()["id"].toString() == from;
                    if (later)
                        fault(QString("%1: step \"%2\" comes after it; steps are listed in the order "
                                      "they can run")
                                  .arg(at, from));
                    fault(QString("%1: no step \"%2\"").arg(at, from));
                }
                if (!outputsOf(source->kind).contains(output))
                    fault(QString("%1: step \"%2\" has no output \"%3\" (it gives: %4)")
                              .arg(at, from, output, outputsOf(source->kind).join(", ")));
            }
            step.inputs[it.key()] = links;
        }
        study.steps.push_back(step);
    }

    study.setupJson = o["setup"].toObject();
    QString error;
    study.setup = readSetup(study.setupJson, &error);
    if (!error.isEmpty())
        fault("setup." + error);

    // A comparison with a test (kind "compare"): a solve's results, a
    // test's curve, the group the force acts on, the gauge, the share.
    for (size_t i = 0; i < study.steps.size(); ++i) {
        const StudyStep &c = study.steps[i];
        if (c.kind != "compare")
            continue;
        const QString where = QString("steps[%1]").arg(i);
        auto linked = [&](const QString &input) -> const StudyStep * {
            const auto it = c.inputs.find(input);
            if (it == c.inputs.end() || it->second.size() != 1)
                fault(QString("%1.inputs.%2: a comparison takes one %2").arg(where, input));
            return study.step(it->second.front().section('.', 0, 0));
        };
        const StudyStep *results = linked("results"), *measured = linked("measured");
        if (results->kind != "solve")
            fault(QString("%1.inputs.results: a comparison takes a solve's results, and %2 is a %3 step")
                      .arg(where, results->id, results->kind));
        const bool field = measured->file.endsWith(".vtu", Qt::CaseInsensitive);
        if (measured->kind != "input" || (!field && !measured->file.endsWith(".vtp", Qt::CaseInsensitive)))
            fault(QString("%1.inputs.measured: a comparison takes a test's curve (.vtp) or a field a camera measured (.vtu), and %2's file is %3")
                      .arg(where, measured->id, QFileInfo(measured->file).fileName()));
        if (c.parameters.contains("modelShare") && !(c.parameters["modelShare"].toInt(0) >= 1))
            fault(QString("%1.parameters.modelShare: the model's share is 1 or more (a quarter by symmetry: 4)")
                      .arg(where));
        if (field) {
            if (const QString why = fieldComparisonFault(study, c); !why.isEmpty())
                fault(where + "." + why);
            continue;
        }
        const QString group = c.parameters["forceOn"].toString();
        const Group *g = study.setup.group(group);
        if (!g)
            fault(QString("%1.parameters.forceOn: no group \"%2\"").arg(where, group));
        if (g->faces.empty())
            fault(QString("%1.parameters.forceOn: the force acts on a group of faces; %2 is solids").arg(where, group));
        const QJsonArray gauge = c.parameters["gauge"].toArray();
        bool points = gauge.size() == 2;
        for (const QJsonValue &p : gauge)
            points = points && p.toArray().size() == 3 && p.toArray().at(0).isDouble() && p.toArray().at(1).isDouble()
                     && p.toArray().at(2).isDouble();
        if (!points)
            fault(QString("%1.parameters.gauge: the extensometer's two points, each [x, y, z]").arg(where));
        if (c.parameters.contains("strainZero") && !c.parameters["strainZero"].isDouble())
            fault(QString("%1.parameters.strainZero: a strain, where on the test's own the test begins").arg(where));
    }

    // A mesh sized by a solve's stress error (mesh/ResultsSizes): one
    // solve's results, a target, GridForge's mesher, and a solve that asks
    // for the error on elements ccx estimates it for.
    for (size_t i = 0; i < study.steps.size(); ++i) {
        const StudyStep &m = study.steps[i];
        if (m.kind != "mesh")
            continue;
        const QString where = QString("steps[%1]").arg(i);
        const auto from = m.inputs.find("sizeFrom");
        if (from == m.inputs.end()) {
            if (m.parameters.contains("targetError"))
                fault(QString("%1.parameters.targetError: only with inputs.sizeFrom, the solve whose error sizes "
                              "the mesh")
                          .arg(where));
            continue;
        }
        if (from->second.size() != 1)
            fault(QString("%1.inputs.sizeFrom: one solve's results").arg(where));
        const StudyStep *solve = study.step(from->second.front().section('.', 0, 0));
        if (solve->kind != "solve")
            fault(QString("%1.inputs.sizeFrom: a mesh is sized by a solve's results, and %2 is a %3 step")
                      .arg(where, solve->id, solve->kind));
        if (!(m.parameters["targetError"].toDouble(0) > 0))
            fault(QString("%1.parameters.targetError: the stress error to bring each node under, in percent, "
                          "above 0")
                      .arg(where));
        if (m.by != "gridforge")
            fault(QString("%1.inputs.sizeFrom: GridForge's mesher sizes by a solve's error; %2 is not given it")
                      .arg(where, m.by == "gmsh" ? QString("Gmsh") : m.by));
        bool asked = false;
        for (const AnalysisStep &a : study.setup.steps)
            asked = asked || a.output.contains("stress error");
        if (!asked)
            fault(QString("%1.inputs.sizeFrom: the set-up's steps ask no \"stress error\"; add it to a step's "
                          "output")
                      .arg(where));
        const auto meshed = solve->inputs.find("mesh");
        const StudyStep *mesh = meshed == solve->inputs.end() || meshed->second.empty()
                                    ? nullptr
                                    : study.step(meshed->second.front().section('.', 0, 0));
        if (mesh && mesh->kind == "mesh" && mesh->parameters["order"].toInt(1) == 1
            && mesh->parameters["elements"].toString("tetrahedra") == "tetrahedra")
            fault(QString("%1.inputs.sizeFrom: %2 is meshed by %3 at order 1, and ccx estimates no stress error "
                          "for linear tetrahedra; mesh it at order 2")
                      .arg(where, solve->id, mesh->id));
    }
    return study;
}

} // namespace

QString nextRunFolder(const Study &study, const QString &stepId)
{
    const QDir runs(QDir(study.folder).filePath("steps/" + stepId + "/runs"));
    int highest = 0;
    for (const QString &name : runs.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        highest = std::max(highest, name.toInt());
    const QString next = runs.filePath(QString::number(highest + 1));
    QDir().mkpath(next);
    return next;
}

Study readStudyJson(const QJsonObject &study, const QString &folder, QString *error)
{
    try {
        Study s = fromJson(study, QFileInfo(folder).absoluteFilePath());
        if (error)
            error->clear();
        return s;
    } catch (const Fault &f) {
        if (error)
            *error = f.text;
        return {};
    }
}

Study readStudy(const QString &path, QString *error)
{
    try {
        Study s = read(path);
        if (error)
            error->clear();
        return s;
    } catch (const Fault &f) {
        if (error)
            *error = f.text;
        return {};
    }
}

} // namespace gf::core
