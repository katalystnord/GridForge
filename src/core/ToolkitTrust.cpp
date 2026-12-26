#include "core/ToolkitTrust.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace gf::core {

namespace {

constexpr auto trustFormat = "gridforge-trusted-toolkits";

bool within(const QString &path, const QString &folder)
{
    return QDir::cleanPath(path).startsWith(QDir::cleanPath(folder) + "/");
}

// One file into the hash: its name, its length and its bytes, so that no
// two lists of files give the same.
bool add(QCryptographicHash &h, const QString &name, const QString &path)
{
    const QByteArray n = name.toUtf8();
    h.addData(QByteArray::number(n.size()) + ":" + n);
    const QFileInfo info(path);
    if (info.isSymLink())
        h.addData("link:" + info.symLinkTarget().toUtf8() + "\n");
    if (info.isDir())
        return info.isSymLink();  // a linked folder: what is in it is not known
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    h.addData(QByteArray::number(f.size()) + ":");
    return h.addData(&f);
}

QJsonObject trusted()
{
    QFile f(trustedToolkitsFile());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    return o["format"].toString() == trustFormat ? o["toolkits"].toObject() : QJsonObject();
}

} // namespace

QString toolkitContents(const Toolkit &t, const QString &studyFolder)
{
    const QDir folder(t.folder);
    QStringList files;
    // Links are listed, and not followed into.
    for (QDirIterator it(t.folder, QDir::Files | QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
         it.hasNext();) {
        const QFileInfo info(it.next());
        if (info.isDir() && !info.isSymLink())
            continue;
        if (info.isDir())
            return {};  // a linked folder could be anything tomorrow
        files << folder.relativeFilePath(info.filePath());
    }
    files.sort();
    QCryptographicHash h(QCryptographicHash::Sha256);
    for (const QString &f : files)
        if (!add(h, f, folder.filePath(f)))
            return {};
    // The programs it starts from elsewhere in the study ("../../run"): its
    // command's, and those it requires, which are asked their version as a
    // study is opened.
    std::vector<std::pair<QString, QString>> programs{{"command", commandFor(t, {}).value(0)}};
    for (const ToolkitRequirement &r : t.requirements)
        for (const QStringList &names : {r.oneOf, r.places})
            for (const QString &name : names)
                if (name.contains('/') || name.contains('\\'))
                    programs.push_back({"requires " + name, folder.absoluteFilePath(name)});
    for (const auto &[as, program] : programs) {
        const QString whole = QDir::cleanPath(QFileInfo(program).absoluteFilePath());
        if (QFileInfo(whole).isFile() && within(whole, QFileInfo(studyFolder).absoluteFilePath())
            && !within(whole, t.folder) && !add(h, as, whole))
            return {};
    }
    return QString::fromLatin1(h.result().toHex());
}

QString trustedToolkitsFile()
{
    const QString named = qEnvironmentVariable("GF_TRUSTED_TOOLKITS");
    return named.isEmpty() ? QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
                                 .filePath("GridForge/trusted-toolkits.json")
                           : named;
}

void holdUntrusted(ToolkitSet &set, const QString &studyFolder)
{
    const QString own = QDir(QFileInfo(studyFolder).absoluteFilePath()).filePath("toolkits");
    QJsonObject allowed;
    bool read = false;
    for (Toolkit &t : set.toolkits) {
        if (!within(QFileInfo(t.folder).absoluteFilePath(), own))
            continue;
        if (!read)
            allowed = trusted(), read = true;
        const QString contents = toolkitContents(t, studyFolder);
        t.held = contents.isEmpty() || !allowed.contains(contents);
        t.contents = contents;
    }
}

std::vector<Toolkit> heldToolkits(const ToolkitSet &set)
{
    std::vector<Toolkit> held;
    for (const Toolkit &t : set.toolkits)
        if (t.held)
            held.push_back(t);
    return held;
}

static bool allow(const QString &contents, const QString &name, const QString &folder, QString *error);

bool trustToolkit(const Toolkit &t, const QString &studyFolder, QString *error)
{
    const QString contents = toolkitContents(t, studyFolder);
    if (contents.isEmpty()) {
        if (error)
            *error = QString("%1 cannot be allowed: a file in %2 cannot be read, or a folder in it is a link").arg(t.name, t.folder);
        return false;
    }
    return allow(contents, t.name, t.folder, error);
}

static QString scriptContents(const QByteArray &script)
{
    return "script:" + QString::fromLatin1(QCryptographicHash::hash(script, QCryptographicHash::Sha256).toHex());
}

bool scriptTrusted(const QByteArray &script) { return trusted().contains(scriptContents(script)); }

bool trustScript(const QByteArray &script, const QString &path, QString *error)
{
    return allow(scriptContents(script), QFileInfo(path).fileName(), QFileInfo(path).absolutePath(), error);
}

static bool allow(const QString &contents, const QString &name, const QString &folder, QString *error)
{
    QJsonObject toolkits = trusted();
    toolkits[contents] = QJsonObject{{"name", name},
                                     {"folder", folder},
                                     {"allowed", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    const QString path = trustedToolkitsFile();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    const QByteArray text = QJsonDocument(QJsonObject{{"format", trustFormat}, {"version", "1.0"}, {"toolkits", toolkits}}).toJson();
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size() || !f.commit()) {
        if (error)
            *error = QString("cannot write %1").arg(path);
        return false;
    }
    if (error)
        error->clear();
    return true;
}

QString heldWords(const Toolkit &t)
{
    return QString("the study brings its own toolkit, %1 (%2), and it has not been allowed to run: "
                   "gf-study trust STUDY allows it, if you trust who made the study")
        .arg(t.name, QDir::toNativeSeparators(t.folder));
}

} // namespace gf::core
