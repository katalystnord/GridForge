#include "core/Refine.h"

#include "core/Convergence.h"

#include <QJsonArray>
#include <QSet>

#include <cmath>

namespace gf::core {

namespace {

QString n(double x, int digits) { return QString::number(x, 'g', digits); }

} // namespace

QString whyNotRefined(const Setup &setup)
{
    if (setup.steps.empty())
        return {};
    const AnalysisStep &last = setup.steps.back();
    if (last.overTime && (last.kind == "thermal stress" || last.kind == kResponseOverTime || last.kind == kImpact))
        return QString("refining goes by the stress at the end, and in %1, over time, it is largest somewhere on the way there")
            .arg(last.name);
    if (last.kind == "static" || last.kind == "thermal stress")
        return {};
    return QString("refining goes by the stress, and the study's last step, %1 (%2), gives none to go by")
        .arg(last.name, last.kind);
}

QJsonObject withStressError(QJsonObject study)
{
    QJsonObject setup = study.value("setup").toObject();
    QJsonArray steps = setup.value("steps").toArray();
    bool changed = false;
    for (int i = 0; i < steps.size(); ++i) {
        QJsonObject step = steps.at(i).toObject();
        QJsonArray output = step.value("output").toArray();
        if (!output.contains("stress") || output.contains("stress error"))
            continue;
        output.append("stress error");
        step["output"] = output;
        steps[i] = step;
        changed = true;
    }
    if (!changed)
        return study;
    setup["steps"] = steps;
    study["setup"] = setup;
    return study;
}

QJsonObject withRefinePass(const QJsonObject &study, const QString &solveId, double target, QString *meshId,
                           QString *newSolveId, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QJsonObject();
    };
    if (error)
        error->clear();
    if (!(target > 0))
        return fail(QString("the target error is a percentage above 0; not %1").arg(n(target, 6)));
    QJsonArray steps = study["steps"].toArray();
    QSet<QString> ids;
    QJsonObject solve, mesh;
    for (const QJsonValue &v : steps)
        ids.insert(v.toObject()["id"].toString());
    for (const QJsonValue &v : steps)
        if (v.toObject()["id"].toString() == solveId)
            solve = v.toObject();
    if (solve.isEmpty())
        return fail("the study has no step " + solveId);
    if (solve["kind"].toString() != "solve")
        return fail(QString("%1 is a %2 step; a pass starts from a solve").arg(solveId, solve["kind"].toString()));
    // The solve's mesh: its input "mesh", a link "step.mesh".
    const QJsonValue link = solve["inputs"].toObject()["mesh"];
    const QString meshLink = link.isArray() ? link.toArray().at(0).toString() : link.toString();
    const QString solvedMesh = meshLink.section('.', 0, 0);
    for (const QJsonValue &v : steps)
        if (v.toObject()["id"].toString() == solvedMesh)
            mesh = v.toObject();
    if (mesh.isEmpty() || mesh["kind"].toString() != "mesh")
        return fail(QString("%1's mesh (%2) is not a mesh step of the study").arg(solveId, meshLink));
    int k = 1;
    while (ids.contains(QString("refine-%1").arg(k)) || ids.contains(QString("refine-%1-solve").arg(k)))
        ++k;
    const QString newMesh = QString("refine-%1").arg(k), newSolve = newMesh + "-solve";

    QJsonObject parameters = mesh["parameters"].toObject();
    parameters["targetError"] = target;
    QJsonObject refined{{"id", newMesh},
                        {"kind", "mesh"},
                        {"by", mesh["by"]},
                        {"inputs", QJsonObject{{"geometry", mesh["inputs"].toObject()["geometry"]},
                                               {"sizeFrom", solveId + ".results"}}},
                        {"parameters", parameters}};
    QJsonObject solved = solve;
    solved["id"] = newSolve;
    QJsonObject inputs = solve["inputs"].toObject();
    inputs["mesh"] = newMesh + ".mesh";
    solved["inputs"] = inputs;
    steps.append(refined);
    steps.append(solved);
    QJsonObject out = study;
    out["steps"] = steps;
    if (meshId)
        *meshId = newMesh;
    if (newSolveId)
        *newSolveId = newSolve;
    return out;
}

RefineVerdict refineVerdict(const std::vector<RefinePass> &passes, double target, double settle, int most,
                            const QString &stressUnit)
{
    if (passes.empty())
        return {true, "no solve yet"};
    const RefinePass &last = passes.back();
    if (last.over == 0)
        return {false, QString("every node's error is under %1 % (%2 % at most)")
                           .arg(n(target, 3), n(last.largestError, 3))};
    const int made = int(passes.size()) - 1;
    QString moved;
    if (passes.size() >= 2) {
        const double before = passes[passes.size() - 2].peak;
        const double change = before != 0 ? std::abs(last.peak - before) / std::abs(before) : INFINITY;
        if (change <= settle)
            return {false, QString("the peak settled: %1 %2, %3 % from the pass before")
                               .arg(n(last.peak, 5), stressUnit, n(100 * change, 2))};
        moved = QString("the peak %1moved %2 % (%3 to %4 %5)")
                    .arg(made >= most ? "still " : "")
                    .arg(n(100 * change, 2), n(before, 5), n(last.peak, 5), stressUnit);
    }
    if (made >= most)
        return {false, QString("%1 %2 made, the most asked%3")
                           .arg(made)
                           .arg(made == 1 ? "pass" : "passes")
                           .arg(moved.isEmpty() ? QString() : "; " + moved)};
    return {true, moved.isEmpty() ? QString("%1 nodes over %2 %").arg(last.over).arg(n(target, 3)) : moved};
}

QStringList refineSummary(const std::vector<RefinePass> &passes, double target, const QString &stressUnit)
{
    QStringList lines;
    for (const RefinePass &p : passes)
        lines << QString("%1: %2 nodes, peak %3 %4, %5 over %6 % (%7 % at most)")
                     .arg(p.solve)
                     .arg(p.nodes)
                     .arg(n(p.peak, 5), stressUnit)
                     .arg(p.over == 1 ? QString("1 node") : QString("%1 nodes").arg(p.over))
                     .arg(n(target, 3), n(p.largestError, 3));
    if (passes.size() >= 3) {
        const RefinePass &c = passes[passes.size() - 3], &m = passes[passes.size() - 2], &f = passes.back();
        // The meshes' sizes from their node counts over the same part
        // (core/Convergence: h as (volume / count)^(1/3)).
        lines << convergenceWords("peak von Mises stress", stressUnit, c.peak, m.peak, f.peak,
                                  refinementRatio(double(c.nodes), double(m.nodes)),
                                  refinementRatio(double(m.nodes), double(f.nodes)));
    }
    return lines;
}

} // namespace gf::core
