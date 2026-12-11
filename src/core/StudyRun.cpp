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
    QJsonObject who{{"toolkit", toolkit.id}, {"version", toolkit.toolkitVersion}};
    QJsonObject programs;
    for (const auto &[program, version] : programVersions(toolkit))
        programs[program] = version.isNull() ? QJsonValue(QJsonValue::Null) : QJsonValue(version);
    if (!programs.isEmpty())
        who["programs"] = programs;
    return who;
}

HashCache::HashCache(const QString &studyFolder) : m_folder(QFileInfo(studyFolder).absoluteFilePath())
{
    QFile f(QDir(m_folder).filePath("steps/hashes.json"));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (o["format"].toString() == "gridforge-hashes")
            m_files = o["files"].toObject();
    }
}

namespace {

QJsonObject stamp(const QFileInfo &info)
{
    return {{"size", static_cast<double>(info.size())},
            {"modified", static_cast<double>(info.lastModified().toMSecsSinceEpoch())}};
}

} // namespace

QString HashCache::of(const QString &path)
{
    const QFileInfo info(path);
    const QString key = QDir(m_folder).relativeFilePath(info.absoluteFilePath());
    const QJsonObject kept = m_files[key].toObject();
    const QJsonObject now = stamp(info);
    if (info.isFile() && kept["size"] == now["size"] && kept["modified"] == now["modified"]
        && !kept["sha256"].toString().isEmpty())
        return kept["sha256"].toString();
    return again(path);
}

QString HashCache::again(const QString &path)
{
    const QFileInfo info(path);
    const QString key = QDir(m_folder).relativeFilePath(info.absoluteFilePath());
    const QString hash = sha256Of(path);
    if (hash.isEmpty()) {
        if (m_files.contains(key)) {
            m_files.remove(key);
            m_changed = true;
        }
        return {};
    }
    QJsonObject entry = stamp(info);
    entry["sha256"] = hash;
    if (m_files[key].toObject() != entry) {
        m_files[key] = entry;
        m_changed = true;
    }
    return hash;
}

QStringList HashCache::files() const
{
    QStringList out;
    for (auto it = m_files.begin(); it != m_files.end(); ++it)
        out << QDir(m_folder).filePath(it.key());
    return out;
}

bool HashCache::save(QString *error)
{
    if (!m_changed)
        return true;
    QDir().mkpath(QDir(m_folder).filePath("steps"));
    QSaveFile f(QDir(m_folder).filePath("steps/hashes.json"));
    const QJsonObject o{{"format", "gridforge-hashes"}, {"version", "1.0"}, {"files", m_files}};
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0 || !f.commit()) {
        if (error)
            *error = "cannot write " + f.fileName();
        return false;
    }
    m_changed = false;
    return true;
}

StudyCheck checkStudy(const Study &study, QString *error)
{
    StudyCheck check;
    HashCache hashes(study.folder);
    const QDir root(study.folder);
    // Every file kept, hashed again: one whose bytes changed under the
    // size and time kept with it.
    QFile kept(root.filePath("steps/hashes.json"));
    QJsonObject before;
    if (kept.open(QIODevice::ReadOnly))
        before = QJsonDocument::fromJson(kept.readAll()).object()["files"].toObject();
    for (const QString &file : hashes.files()) {
        const QString key = root.relativeFilePath(file);
        const QJsonObject was = before[key].toObject();
        const QJsonObject now = stamp(QFileInfo(file));
        const QString hash = hashes.again(file);
        ++check.files;
        if (!hash.isEmpty() && was["size"] == now["size"] && was["modified"] == now["modified"]
            && was["sha256"].toString() != hash)
            check.changed << key;
    }
    // Every run's outputs against its record.
    for (const StudyStep &step : study.steps) {
        const QDir runs(root.filePath("steps/" + step.id + "/runs"));
        for (const QString &n : runs.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            QFile f(runs.filePath(n + "/run.json"));
            if (!f.open(QIODevice::ReadOnly))
                continue;
            const QJsonObject outputs = QJsonDocument::fromJson(f.readAll()).object()["outputs"].toObject();
            for (auto it = outputs.begin(); it != outputs.end(); ++it) {
                const QString file = runs.filePath(n + "/" + it.value().toObject()["file"].toString());
                ++check.files;
                if (hashes.again(file) != it.value().toObject()["sha256"].toString())
                    check.outputs << root.relativeFilePath(file);
            }
        }
    }
    check.changed.sort();
    check.outputs.sort();
    hashes.save(error);
    return check;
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
        // A run that did not repeat its last run's bytes (2.3): kept, said,
        // never linked; the run before it stays the step's.
        if (json["repeated"].toObject()["same"] == QJsonValue(false))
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

QJsonObject fingerprint(const Study &study, const StudyStep &step, const QJsonObject &who, QString *why,
                        HashCache *hashes)
{
    auto hashOf = [&](const QString &file) { return hashes ? hashes->of(file) : sha256Of(file); };
    QJsonObject inputs;
    for (const auto &[name, links] : step.inputs) {
        QJsonArray each;
        for (const QString &link : links) {
            const QString file = linkedFile(study, link, why);
            if (file.isEmpty())
                return {};
            const QString hash = hashOf(file);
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
                    files[f] = hashOf(QDir(study.folder).filePath(f));
        out["files"] = files;
    }
    if (why)
        why->clear();
    return out;
}

QStringList stepsTaken(const StudyStep &step)
{
    QStringList out;
    for (const auto &[name, links] : step.inputs)
        for (const QString &link : links)
            if (const QString id = link.section('.', 0, 0); !out.contains(id))
                out << id;
    return out;
}

std::vector<const StudyStep *> readySteps(const Study &study, const QSet<QString> &done,
                                          const QSet<QString> &started)
{
    std::vector<const StudyStep *> out;
    for (const StudyStep &s : study.steps) {
        if (started.contains(s.id))
            continue;
        bool ready = true;
        for (const QString &id : stepsTaken(s))
            ready = ready && done.contains(id);
        if (ready)
            out.push_back(&s);
    }
    return out;
}

QStringList stepsAfter(const Study &study, const QString &failed)
{
    // Links name earlier steps only (Study.h): one pass in the file's order.
    QSet<QString> stopped{failed};
    QStringList out;
    for (const StudyStep &s : study.steps)
        for (const QString &id : stepsTaken(s))
            if (stopped.contains(id) && !stopped.contains(s.id)) {
                stopped.insert(s.id);
                out << s.id;
            }
    return out;
}

bool outOfDate(const Study &study, const StudyStep &step, const QJsonObject &fingerprintNow, QString *note)
{
    if (note)
        note->clear();
    const RunRecord last = latestRun(study, step.id);
    if (last.run == 0 || fingerprintNow.isEmpty())
        return true;
    const QJsonObject then = last.json["fingerprint"].toObject();
    // A program not found here now: taken as it was when run, and said.
    QJsonObject now = fingerprintNow, who = now["who"].toObject(), programs = who["programs"].toObject();
    const QJsonObject thenPrograms = then["who"].toObject()["programs"].toObject();
    QStringList unchecked;
    for (auto it = programs.begin(); it != programs.end(); ++it)
        if (it.value().isNull() && thenPrograms[it.key()].isString()) {
            unchecked << QString("%1 is not found here, so its version (%2 when run) is not checked")
                             .arg(it.key(), thenPrograms[it.key()].toString());
            programs[it.key()] = thenPrograms[it.key()];
        }
    if (!programs.isEmpty()) {
        who["programs"] = programs;
        now["who"] = who;
    }
    const bool out = then != now;
    if (note && !out)
        *note = unchecked.join("; ");
    return out;
}

bool writeRunRecord(const QString &folder, const StudyStep &step, const QJsonObject &fingerprint,
                    const std::map<QString, QString> &outputs, double seconds, QString *error, HashCache *hashes,
                    const QJsonObject &extra)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    QJsonObject made;
    for (const auto &[name, file] : outputs) {
        // Hashed as written (5.4), and kept so.
        const QString hash = hashes ? hashes->again(QDir(folder).filePath(file)) : sha256Of(QDir(folder).filePath(file));
        if (hash.isEmpty())
            return fail(QString("the step %1 made no %2 (%3)").arg(step.id, name, QDir(folder).filePath(file)));
        made[name] = QJsonObject{{"file", file}, {"sha256", hash}};
    }
    QJsonObject record{{"format", "gridforge-run"},
                             {"version", "1.0"},
                             {"step", step.id},
                             {"run", QDir(folder).dirName().toInt()},
                             {"fingerprint", fingerprint},
                             {"outputs", made},
                             {"seconds", seconds},
                             {"finished", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        record[it.key()] = it.value();
    QSaveFile f(QDir(folder).filePath("run.json"));
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(record).toJson()) < 0 || !f.commit())
        return fail("cannot write " + f.fileName());
    if (error)
        error->clear();
    return true;
}

} // namespace gf::core
