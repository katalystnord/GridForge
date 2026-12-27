#include "core/QuickLook.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QStringList>

#include <algorithm>

namespace gf::core {

namespace {

constexpr double kCoarser = 2;

// The solve to look at, and its mesh; both null when there is none. The first:
// a mesh sized by a solve's error comes after that solve.
std::pair<const StudyStep *, const StudyStep *> looked(const Study &study)
{
    for (const StudyStep *solve : study.stepsOf("solve")) {
        const auto on = solve->inputs.find("mesh");
        if (solve->by != "calculix" || on == solve->inputs.end() || on->second.isEmpty())
            continue;
        const StudyStep *mesh = study.step(on->second.front().section('.', 0, 0));
        if (mesh && mesh->kind == "mesh")
            return {solve, mesh};
    }
    return {};
}

} // namespace

QString whyNoQuickLook(const Study &study)
{
    if (!study.setup.quickLook.isEmpty())
        return "this study is one already";
    if (study.setup.steps.empty())
        return "the study has no step to solve";
    const QStringList strength{"static", "thermal stress", "frequency", "buckle", kFrequencyResponse, kResponseOverTime};
    for (const AnalysisStep &s : study.setup.steps)
        if (!strength.contains(s.kind))
            return QString("a quick look is at a part's strength and vibration, and %1 is a step of another kind (%2)").arg(s.name, s.kind);
    if (!looked(study).first)
        return "a quick look is solved by CalculiX on a coarser mesh, and the study has no CalculiX solve on a mesh it makes itself";
    return {};
}

QJsonObject quickLookStudy(const QJsonObject &given, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QJsonObject();
    };
    // Its files were found when the study was read; here only its steps count.
    Study study;
    QString why;
    study.setup = readSetup(given["setup"].toObject(), &why);
    if (!why.isEmpty())
        return fail(why);
    const QJsonArray steps = given["steps"].toArray();
    for (const QJsonValue &v : steps) {
        const QJsonObject s = v.toObject();
        StudyStep step;
        step.id = s["id"].toString();
        step.kind = s["kind"].toString();
        step.by = s["by"].isObject() ? s["by"].toObject()["toolkit"].toString() : s["by"].toString();
        const QJsonObject inputs = s["inputs"].toObject();
        for (auto it = inputs.begin(); it != inputs.end(); ++it)
            step.inputs[it.key()] = it->isArray() ? QStringList{it->toArray().first().toString()} : QStringList{it->toString()};
        study.steps.push_back(step);
    }
    if (why = whyNoQuickLook(study); !why.isEmpty())
        return fail(why);
    const auto [solve, mesh] = looked(study);

    QJsonArray kept;
    const QString geometry = mesh->inputs.count("geometry") ? mesh->inputs.at("geometry").value(0).section('.', 0, 0) : QString();
    for (const QJsonValue &v : steps) {
        QJsonObject s = v.toObject();
        const QString id = s["id"].toString();
        if (id == mesh->id) {
            QJsonObject p = s["parameters"].toObject();
            p["maxSize"] = p["maxSize"].toDouble() * kCoarser;
            p["order"] = 2;
            p["throughWall"] = std::max(0, p["throughWall"].toInt(2) - 1);
            if (p.contains("refine")) {
                QJsonObject sizes = p["refine"].toObject();
                for (const QString &group : sizes.keys())
                    sizes[group] = sizes[group].toDouble() * kCoarser;
                p["refine"] = sizes;
            }
            if (p.contains("regions")) {
                QJsonArray regions;
                for (const QJsonValue &r : p["regions"].toArray()) {
                    QJsonObject one = r.toObject();
                    one["size"] = one["size"].toDouble() * kCoarser;
                    regions.append(one);
                }
                p["regions"] = regions;
            }
            s["parameters"] = p;
        } else if (id != solve->id && id != geometry) {
            continue;
        }
        kept.append(s);
    }
    QJsonObject out = given, setup = given["setup"].toObject();
    setup["quick look"] = "elements twice as large as the study's own";
    out["setup"] = setup;
    out["steps"] = kept;
    if (error)
        error->clear();
    return out;
}

QString quickLookFolder(const QString &studyFolder)
{
    return QDir::cleanPath(QFileInfo(studyFolder).absoluteFilePath()) + "-look";
}

QString quickLookWords(const QString &how)
{
    return "QUICK LOOK, not the study's own solve: " + how + "; a peak in the stress may read low";
}

} // namespace gf::core
