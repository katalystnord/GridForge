#include "core/Toolkit.h"
#include "core/ProcessTree.h"

#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>

namespace gf::core {

namespace {

QStringList strings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &e : v.toArray())
        out << e.toString();
    return out;
}

const QStringList kStages{"mesh", "solve", "derive"};
const QStringList kTrust{"solved", "surrogate", "derived"};

// A program: in the toolkit's folder when it is there, else on PATH.
QString locate(const QString &folder, const QString &program)
{
    const bool isPath = program.contains('/') || program.contains('\\');
    if (!isPath)
        if (const QString here = programIn(folder, program); !here.isEmpty())
            return here;
    if (isPath) {
        // Without its extension here too: "../../run" is run.exe on Windows.
        const QFileInfo f(QDir(folder).absoluteFilePath(program));
        return programIn(QDir::cleanPath(f.absolutePath()), f.fileName());
    }
    return QStandardPaths::findExecutable(program);
}

// A required program: where GF_<PROGRAM> names it (namedProgram, as the
// adapters read it too), else as locate finds it.
QString locateRequired(const QString &folder, const QString &program)
{
    if (const std::optional<QString> named = namedProgram(program))
        return *named;
    return locate(folder, program);
}

// GF_<PROGRAM>, the variable that names a program.
QString variableFor(const QString &program)
{
    QString variable = "GF_" + program.toUpper();
    for (QChar &c : variable)
        if (!c.isLetterOrNumber())
            c = '_';
    return variable;
}

// By version: a run of digits counts as its number, so 9 is before 14.
bool earlier(const QString &a, const QString &b)
{
    qsizetype i = 0, j = 0;
    auto number = [](const QString &s, qsizetype &k) {
        const qsizetype from = k;
        while (k < s.size() && s[k].isDigit())
            ++k;
        return s.mid(from, k - from).toLongLong();
    };
    while (i < a.size() && j < b.size()) {
        if (a[i].isDigit() && b[j].isDigit()) {
            const qlonglong x = number(a, i), y = number(b, j);
            if (x != y)
                return x < y;
        } else if (a[i] != b[j]) {
            return a[i] < b[j];
        } else {
            ++i, ++j;
        }
    }
    return a.size() - i < b.size() - j;
}

// A requirement met by its places alone: none of its programs named or
// found otherwise. One named, but not there, stays missing.
QString onlyInPlaces(const Toolkit &t, const ToolkitRequirement &r)
{
    for (const QString &p : r.oneOf)
        if (namedProgram(p) || !locate(t.folder, p).isEmpty())
            return {};
    return programInPlaces(r.places);
}

} // namespace

QString programInPlaces(const QStringList &places)
{
    for (const QString &place : places) {
        // One component at a time, every match kept.
        const QStringList parts = (place.startsWith("~/") ? QDir::homePath() + place.mid(1) : place).split('/');
        QStringList found{parts.value(0)};
        for (qsizetype k = 1; k < parts.size(); ++k) {
            QStringList next;
            for (const QString &at : found) {
                if (!parts[k].contains('*')) {
                    if (QFileInfo::exists(at + "/" + parts[k]))
                        next << at + "/" + parts[k];
                    continue;
                }
                for (const QString &name : QDir(at + "/").entryList({parts[k]}, QDir::AllEntries | QDir::NoDotAndDotDot))
                    next << at + "/" + name;
            }
            found = next;
        }
        std::sort(found.begin(), found.end(), earlier);
        for (qsizetype k = found.size() - 1; k >= 0; --k)
            if (const QFileInfo f(found[k]); f.isFile() && f.isExecutable())
                return f.absoluteFilePath();
    }
    return {};
}

std::map<QString, QString> namedByPlaces(const Toolkit &t)
{
    std::map<QString, QString> out;
    for (const ToolkitRequirement &r : t.requirements)
        if (const QString found = onlyInPlaces(t, r); !found.isEmpty())
            out[variableFor(QFileInfo(found).completeBaseName())] = found;
    return out;
}

std::optional<QString> namedProgram(const QString &program)
{
    const QString variable = variableFor(program);
    if (!qEnvironmentVariableIsSet(variable.toLocal8Bit().constData()))
        return std::nullopt;
    const QString named = qEnvironmentVariable(variable.toLocal8Bit().constData());
    if (!named.contains('/') && !named.contains('\\'))
        return QStandardPaths::findExecutable(named);
    const QFileInfo file(named);
    return file.isFile() && file.isExecutable() ? file.absoluteFilePath() : QString();
}

QString pathWith(const QString &folder, const QString &path)
{
    if (path.isEmpty())
        return folder;
    if (path.split(QDir::listSeparator()).value(0) == folder)
        return path;
    return folder + QDir::listSeparator() + path;
}

QString programIn(const QString &folder, const QString &name)
{
    return QStandardPaths::findExecutable(name, {folder});
}

Toolkit readToolkit(const QString &folder, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return Toolkit{};
    };
    const QString path = QDir(folder).absoluteFilePath("toolkit.json");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return fail(path + ": cannot be read");
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (!doc.isObject())
        return fail(path + ": not JSON (" + pe.errorString() + ")");
    const QJsonObject o = doc.object();
    if (o.value("format").toString() != "gridforge-toolkit")
        return fail(path + ": not a toolkit manifest (format is not \"gridforge-toolkit\")");
    if (!o.value("version").toString().startsWith("1."))
        return fail(path + ": manifest version " + o.value("version").toString()
                    + " is not one this application reads (1.x)");

    Toolkit t;
    t.folder = QFileInfo(folder).absoluteFilePath();
    t.id = o.value("id").toString();
    static const QRegularExpression idRe("^[a-z0-9][a-z0-9-]*$");
    if (!idRe.match(t.id).hasMatch())
        return fail(path + ": id \"" + t.id + "\" must be lowercase letters, digits and hyphens");
    const QString who = "toolkit \"" + t.id + "\" (" + path + ")";
    t.name = o.value("name").toString(t.id);
    t.toolkitVersion = o.value("toolkit_version").toString();
    t.licence = o.value("licence").toString();
    t.homepage = o.value("homepage").toString();
    t.notices = strings(o.value("notices"));

    for (const QJsonValue &sv : o.value("stages").toArray()) {
        const QJsonObject so = sv.toObject();
        ToolkitStage s{so.value("stage").toString(), strings(so.value("kinds")),
                       strings(so.value("features")), so.value("trust").toString(),
                       so.value("repeatable").toBool(false)};
        if (!kStages.contains(s.stage))
            return fail(who + ": stage \"" + s.stage + "\" is not one of " + kStages.join(", "));
        if (!kTrust.contains(s.trust))
            return fail(who + ": trust \"" + s.trust + "\" is not one of " + kTrust.join(", "));
        if (s.kinds.isEmpty())
            return fail(who + ": its " + s.stage + " stage names no kinds");
        t.stages.push_back(s);
    }
    if (t.stages.empty())
        return fail(who + ": it declares no stages");

    t.command = strings(o.value("command"));
    if (t.command.isEmpty() || t.command.front().isEmpty())
        return fail(who + ": no command to run");
    if (!t.command.contains("{job}"))
        return fail(who + ": its command never names the job folder ({job})");
    for (qsizetype k = 0; k < t.command.size(); ++k) {
        const QString &word = t.command[k];
        if (word.contains("{python}") && (k > 0 || word != "{python}"))
            return fail(who + ": {python} is the first word of a command, alone");
        // What the user allows is what the folder holds (core/ToolkitTrust):
        // nothing outside it is named by way of it.
        if (word.contains("{toolkit}")
            && (!word.startsWith("{toolkit}/") || word.contains('\\') || word.split('/').contains("..")))
            return fail(who + ": " + word + " does not name a file in the toolkit's folder");
    }
    // Python is a program it needs, as any other, its version asked.
    if (t.command.front() == "{python}")
        t.requirements.push_back({{"python3", "python"}, {}, {"--version"}, "Python ([0-9][0-9.]*)"});

    for (const QJsonValue &rv : o.value("requires").toArray()) {
        const QJsonObject ro = rv.toObject();
        ToolkitRequirement r;
        if (ro.contains("program"))
            r.oneOf << ro.value("program").toString();
        r.oneOf << strings(ro.value("one_of"));
        r.places = strings(ro.value("places"));
        if (ro.contains("version")) {
            const QJsonObject v = ro.value("version").toObject();
            r.versionArguments = strings(v.value("arguments"));
            r.versionPattern = v.value("pattern").toString();
            if (!QRegularExpression(r.versionPattern).isValid() || QRegularExpression(r.versionPattern).captureCount() < 1)
                return fail(who + ": the version pattern of " + r.oneOf.join(" or ")
                            + " is not a pattern with a group for the version: " + r.versionPattern);
        }
        if (!r.oneOf.isEmpty())
            t.requirements.push_back(r);
    }
    for (const QJsonValue &iv : o.value("install").toArray()) {
        const QJsonObject io = iv.toObject();
        const ToolkitInstall i{io.value("platform").toString(), io.value("name").toString(), io.value("url").toString(),
                               io.value("sha256").toString(), io.value("bytes").toInteger(), io.value("note").toString()};
        static const QRegularExpression sum("^[0-9a-f]{64}$");
        if (!i.url.startsWith("https://"))
            return fail(who + ": what it installs is fetched over https only, not from " + i.url);
        if (!sum.match(i.sha256).hasMatch() || i.bytes <= 0)
            return fail(who + ": what it installs is named with its sha256 and its bytes");
        t.installs.push_back(i);
    }
    return t;
}

ToolkitSet findToolkits(const QStringList &folders)
{
    ToolkitSet set;
    for (const QString &root : folders) {
        const QDir dir(root);
        for (const QString &sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QString folder = dir.absoluteFilePath(sub);
            if (!QFileInfo::exists(QDir(folder).absoluteFilePath("toolkit.json")))
                continue;
            QString err;
            Toolkit t = readToolkit(folder, &err);
            if (t.id.isEmpty()) {
                set.problems << err;
                continue;
            }
            auto same = std::find_if(set.toolkits.begin(), set.toolkits.end(),
                                     [&](const Toolkit &k) { return k.id == t.id; });
            if (same != set.toolkits.end()) {
                set.notes << "toolkit \"" + t.id + "\" in " + t.folder + " is used instead of the one in "
                                 + same->folder;
                *same = std::move(t);
            } else {
                set.toolkits.push_back(std::move(t));
            }
        }
    }
    return set;
}

const Toolkit *ToolkitSet::find(const QString &id) const
{
    for (const Toolkit &t : toolkits)
        if (t.id == id)
            return &t;
    return nullptr;
}

std::vector<Offer> ToolkitSet::offers(const QString &stage, const QString &kind,
                                      const QStringList &features) const
{
    std::vector<Offer> out;
    for (const Toolkit &t : toolkits) {
        const ToolkitStage *withStage = nullptr;
        const ToolkitStage *withKind = nullptr;
        for (const ToolkitStage &s : t.stages) {
            if (s.stage != stage)
                continue;
            withStage = &s;
            if (s.kinds.contains(kind))
                withKind = &s;
        }
        if (!withStage)
            continue;  // not a toolkit for this stage at all
        Offer o{&t, false, {}, {}};
        if (!withKind) {
            o.why = t.name + " does not do " + kind;
        } else {
            QStringList lacking;
            for (const QString &f : features)
                if (!withKind->features.contains(f))
                    lacking << f;
            if (!lacking.isEmpty()) {
                o.why = t.name + ": no " + lacking.join(", no ");
            } else {
                o.can = true;
                o.trust = withKind->trust;
            }
        }
        out.push_back(o);
    }
    return out;
}

Availability availability(const Toolkit &t)
{
    Availability a;
    const bool python = t.command.front() == "{python}";
    if (python ? pythonProgram().isEmpty() : locate(t.folder, t.command.front()).isEmpty())
        a.missing << (python ? QStringLiteral("Python 3") : t.command.front());
    for (const ToolkitRequirement &r : t.requirements) {
        if (python && r.oneOf == QStringList{"python3", "python"})
            continue;  // said above
        bool any = false;
        for (const QString &p : r.oneOf)
            any = any || !locateRequired(t.folder, p).isEmpty();
        any = any || !onlyInPlaces(t, r).isEmpty();
        if (!any)
            a.missing << r.oneOf.join(" or ");
    }
    a.ready = a.missing.isEmpty();
    return a;
}

const Toolkit *readyToolkit(const ToolkitSet &set, const QString &stage, const QString &kind, QString *why)
{
    QStringList reasons;
    for (const Offer &o : set.offers(stage, kind, {})) {
        if (!o.can) {
            reasons << QString("%1: %2").arg(o.toolkit->name, o.why);
            continue;
        }
        const Availability a = availability(*o.toolkit);
        if (a.ready)
            return o.toolkit;
        reasons << QString("%1: missing %2").arg(o.toolkit->name, a.missing.join(", "));
    }
    if (why)
        *why = QString("no %1 toolkit for %2 is ready%3%4")
                   .arg(stage, kind, reasons.isEmpty() ? "" : "; ", reasons.join("; "));
    return nullptr;
}

const Toolkit *namedToolkit(const ToolkitSet &set, const QString &id, const QString &stage, const QString &kind, QString *why)
{
    if (id.isEmpty())
        return readyToolkit(set, stage, kind, why);
    QString said = QString("the toolkit %1 does not %2 %3").arg(id, stage, kind);
    for (const Offer &o : set.offers(stage, kind, {})) {
        if (o.toolkit->id != id)
            continue;
        const Availability a = availability(*o.toolkit);
        if (o.can && a.ready)
            return o.toolkit;
        said = o.can ? QString("%1 cannot %2 here: not found: %3").arg(o.toolkit->name, stage, a.missing.join(", "))
                     : QString("%1: %2").arg(o.toolkit->name, o.why);
    }
    if (why)
        *why = said;
    return nullptr;
}

std::map<QString, QString> programVersions(const Toolkit &t)
{
    // Asked once per program found and process: ccx from a Flatpak takes
    // a second to start.
    static std::map<QString, QString> asked;
    std::map<QString, QString> out;
    if (t.held)
        return out;
    for (const ToolkitRequirement &r : t.requirements) {
        if (r.versionArguments.isEmpty() && r.versionPattern.isEmpty())
            continue;
        QString found, name = r.oneOf.value(0);
        if (t.command.front() == "{python}" && r.oneOf == QStringList{"python3", "python"})
            found = pythonProgram();
        for (const QString &p : r.oneOf)
            if (found.isEmpty()) {
                found = locateRequired(t.folder, p);
                if (!found.isEmpty())
                    name = p;
            }
        if (found.isEmpty())
            if (found = onlyInPlaces(t, r); !found.isEmpty())
                name = QFileInfo(found).completeBaseName();
        if (found.isEmpty()) {
            out[name] = QString();
            continue;
        }
        const QString key = found + "\n" + r.versionArguments.join("\n") + "\n" + r.versionPattern;
        if (!asked.count(key)) {
            QProcess p;
            p.setProcessChannelMode(QProcess::MergedChannels);
            endsWithThisProcess(p);  // a probe that hangs ends with its asker
            p.setStandardInputFile(QProcess::nullDevice());  // FEBio tells its version and then waits for a command
            p.start(found, r.versionArguments);
            QString said;
            if (p.waitForFinished(60000))
                said = QString::fromLocal8Bit(p.readAll());
            else
                stopAndWait(p, 0);
            const QRegularExpressionMatch m = QRegularExpression(r.versionPattern).match(said);
            asked[key] = m.hasMatch() && !m.captured(1).isEmpty() ? m.captured(1) : QStringLiteral("unknown");
        }
        out[name] = asked[key];
    }
    return out;
}

QStringList commandFor(const Toolkit &t, const QString &jobFolder)
{
    QStringList argv;
    for (const QString &arg : t.command)
        argv << (arg == "{job}" ? jobFolder : arg.startsWith("{toolkit}/") ? t.folder + arg.mid(9) : arg);
    if (argv.front() == "{python}") {
        if (const QString python = pythonProgram(); !python.isEmpty())
            argv.front() = python;
        return argv;
    }
    if (const QString found = locate(t.folder, argv.front()); !found.isEmpty())
        argv.front() = found;
    return argv;
}

QProcessEnvironment environmentFor(const Toolkit &t)
{
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    // A program found where its installer put it, told to the adapter.
    for (const auto &[variable, program] : namedByPlaces(t))
        e.insert(variable, program);
    // Python leaves no __pycache__ in the toolkit's folder, which is what a
    // study's own was allowed by (core/ToolkitTrust).
    e.insert("PYTHONDONTWRITEBYTECODE", "1");
    if (t.command.value(0) == "{python}") {
        // GridForge's own module (python/gridforge) found, and what a script
        // prints read back as it was written, on Windows too.
        e.insert("PYTHONPATH", pathWith(pythonLibraryFolder(), e.value("PYTHONPATH")));
        e.insert("PYTHONIOENCODING", "utf-8");
    }
    return e;
}

// The Python a toolkit's "{python}" stands for: GF_PYTHON3 or GF_PYTHON
// names one (that of a venv holding what the toolkit imports), else the one
// on PATH. On Windows a python3 in WindowsApps may be only the Store's
// offer to install one: any other comes first.
QString pythonProgram()
{
    for (const char *name : {"python3", "python"})
        if (const std::optional<QString> named = namedProgram(name))
            return *named;
    QString last;
    for (const char *name : {"python3", "python"}) {
        const QString found = QStandardPaths::findExecutable(name);
        if (!found.isEmpty() && !found.contains("WindowsApps", Qt::CaseInsensitive))
            return found;
        if (last.isEmpty())
            last = found;
    }
    return last;
}

QString pythonLibraryFolder()
{
    const QString installed = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../lib/gridforge/python");
    return QFileInfo(installed).isDir() ? installed : QStringLiteral(GF_BUILT_PYTHON);
}

QStringList studyToolkitFolders(const QString &programDir, const QString &compiled, const QString &studyFolder)
{
    return shippedToolkitFolders(programDir, compiled)
           << QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("GridForge/toolkits")
           << QDir(studyFolder).filePath("toolkits");
}

QStringList shippedToolkitFolders(const QString &programDir, const QString &compiled)
{
    QStringList out;
    const QString installed = QDir::cleanPath(programDir + "/../lib/gridforge/toolkits");
    if (QFileInfo(installed).isDir())
        out << installed;
    else if (QFileInfo(compiled).isDir())
        out << compiled;
    return out;
}

} // namespace gf::core
