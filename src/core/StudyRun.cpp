#include "core/StudyRun.h"

#include "core/ApplicationInfo.h"
#include "core/Setup.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

namespace gf::core {

QString outputFile(const QString &kind, const QString &output)
{
    if (kind == "mesh" && output == "mesh")
        return QStringLiteral("mesh.vtu");
    if (kind == "solve" && output == "results")
        return QStringLiteral("results/results.vtkhdf");
    return {};
}

QString sha256Of(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f))
        return {};
    return QString::fromLatin1(h.result().toHex());
}

QJsonObject gridforgeWho()
{
    return {{"program", applicationName()}, {"version", applicationVersion()}, {"build", applicationBuild()}};
}

QJsonObject toolkitWho(const Toolkit &toolkit)
{
    return {{"toolkit", toolkit.id}, {"version", toolkit.toolkitVersion}};
}

QString RunRecord::output(const QString &name) const
{
    const QString file = json["outputs"].toObject()[name].toObject()["file"].toString();
    return file.isEmpty() || folder.isEmpty() ? QString() : QDir(folder).filePath(file);
}

RunRecord latestRun(const Study &study, const QString &stepId)
{
    const QDir runs(QDir(study.folder).filePath("steps/" + stepId + "/runs"));
    RunRecord best;
    for (const QString &name : runs.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        const int n = name.toInt(&number);
        if (!number || n <= best.run)
            continue;
        QFile f(runs.filePath(name + "/run.json"));
        if (!f.open(QIODevice::ReadOnly))
            continue;  // a run that did not finish
        const QJsonObject json = QJsonDocument::fromJson(f.readAll()).object();
        if (json["format"].toString() != "gridforge-run")
            continue;
        best = {n, runs.filePath(name), json};
    }
    return best;
}

QString linkedFile(const Study &study, const QString &link, QString *why)
{
    const QString id = link.section('.', 0, 0), output = link.section('.', 1);
    const StudyStep *from = study.step(id);
    if (!from) {
        if (why)
            *why = QString("%1: no step %2").arg(link, id);
        return {};
    }
    if (from->kind == "input")
        return QDir(study.folder).filePath(from->file);
    const QString file = latestRun(study, id).output(output);
    if (file.isEmpty() && why)
        *why = QString("%1: the step %2 has not run").arg(link, id);
    return file;
}

QJsonObject fingerprint(const Study &study, const StudyStep &step, const QJsonObject &who, QString *why)
{
    QJsonObject inputs;
    for (const auto &[name, links] : step.inputs) {
        QJsonArray each;
        for (const QString &link : links) {
            const QString file = linkedFile(study, link, why);
            if (file.isEmpty())
                return {};
            const QString hash = sha256Of(file);
            if (hash.isEmpty()) {
                if (why)
                    *why = QString("%1: cannot read %2").arg(link, file);
                return {};
            }
            each.append(QJsonObject{{"link", link}, {"sha256", hash}});
        }
        inputs[name] = each;
    }
    QJsonObject out{{"inputs", inputs}, {"by", step.by}, {"who", who}};
    if (step.kind == "mesh") {
        // As the mesher takes them: a refined group's faces, the sizes in
        // the geometry's millimetres (so the study's lengths count).
        QString error;
        const QJsonObject parameters = meshParameters(step.parameters, study.setup, &error);
        if (!error.isEmpty()) {
            if (why)
                *why = error;
            return {};
        }
        out["parameters"] = parameters;
    } else {
        out["parameters"] = step.parameters;
    }
    if (step.kind == "solve") {
        // The set-up as written, and every file of the study it reads.
        out["setup"] = study.setupJson;
        QJsonObject files;
        for (const Material &m : study.setup.materials)
            for (const QString &f : {m.card, m.plastic})
                if (!f.isEmpty())
                    files[f] = sha256Of(QDir(study.folder).filePath(f));
        out["files"] = files;
    }
    if (why)
        why->clear();
    return out;
}

bool outOfDate(const Study &study, const StudyStep &step, const QJsonObject &fingerprintNow)
{
    const RunRecord last = latestRun(study, step.id);
    return last.run == 0 || fingerprintNow.isEmpty() || last.json["fingerprint"].toObject() != fingerprintNow;
}

bool writeRunRecord(const QString &folder, const StudyStep &step, const QJsonObject &fingerprint,
                    const std::map<QString, QString> &outputs, double seconds, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    QJsonObject made;
    for (const auto &[name, file] : outputs) {
        const QString hash = sha256Of(QDir(folder).filePath(file));
        if (hash.isEmpty())
            return fail(QString("the step %1 made no %2 (%3)").arg(step.id, name, QDir(folder).filePath(file)));
        made[name] = QJsonObject{{"file", file}, {"sha256", hash}};
    }
    const QJsonObject record{{"format", "gridforge-run"},
                             {"version", "1.0"},
                             {"step", step.id},
                             {"run", QDir(folder).dirName().toInt()},
                             {"fingerprint", fingerprint},
                             {"outputs", made},
                             {"seconds", seconds},
                             {"finished", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    QSaveFile f(QDir(folder).filePath("run.json"));
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(record).toJson()) < 0 || !f.commit())
        return fail("cannot write " + f.fileName());
    if (error)
        error->clear();
    return true;
}

} // namespace gf::core
