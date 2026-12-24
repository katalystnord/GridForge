#include "core/DrawnPart.h"

#include "core/ProcessTree.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace gf::core {

namespace {

// Run by freecadcmd. A line on its input, "3", asks for what job-3.json
// beside it says; the answer goes into answer-3.json, for freecadcmd ends
// with 0 whatever its script did, and a line says that it is there. It ends
// with its input. One process for many cases: before its first document
// FreeCAD reads all its materials, which can take seconds, and a document
// after that opens in hundredths of one.
// A value that cannot be built leaves a feature Invalid with its former
// shape (FreeCAD 26.3), so every object's state is looked at.
const char *const kScript = R"py(
import json, os, sys
import FreeCAD
Q = FreeCAD.Units.Quantity

class Said(Exception):
    pass

def do(job, answer):
    doc = FreeCAD.openDocument(job["file"], True)

    def number(v):
        """A value and its unit, or None: a number, a length, an angle."""
        if isinstance(v, bool):
            return None
        if isinstance(v, (int, float)):
            return float(v), ""
        if isinstance(v, Q):
            if v.Unit == FreeCAD.Units.Length:
                return v.Value, "mm"
            if v.Unit == FreeCAD.Units.Angle:
                return v.Value, "deg"
            if v.Unit == FreeCAD.Units.Unit():
                return v.Value, ""
        return None

    def typed(v, unit):
        return Q(repr(v) + " " + unit) if unit else v

    found = {}  # its name: (read, write, whole numbers only)

    def cell(o, at, alias):
        said = o.getContents(at).lstrip("'")
        if said.startswith("="):
            try:
                Q(said[1:])
            except Exception:
                return  # worked out from others
        def write(v, unit):
            o.set(at, "=" + repr(v) + " " + unit if unit else repr(v))
        found[o.Name + "." + alias] = (lambda: o.get(alias), write, False)

    def value(o, name):
        whole = o.getTypeIdOfProperty(name).startswith("App::PropertyInteger")
        def write(v, unit):
            setattr(o, name, int(v) if whole else typed(v, unit))
        found[o.Name + "." + name] = (lambda: getattr(o, name), write, whole)

    def constraint(o, name):
        found[o.Name + ".Constraints." + name] = (
            lambda: o.getDatum(name), lambda v, unit: o.setDatum(name, typed(v, unit)), False)

    for o in doc.Objects:
        ruled = {e[0].lstrip(".") for e in getattr(o, "ExpressionEngine", [])}
        if o.TypeId == "Spreadsheet::Sheet":
            for at in o.getUsedCells():
                alias = o.getAlias(at)
                if alias:
                    cell(o, at, alias)
        elif o.TypeId == "App::VarSet":
            for name in o.PropertiesList:
                kind = o.getTypeIdOfProperty(name)
                if name not in ruled and kind.startswith(("App::PropertyInteger", "App::PropertyFloat",
                        "App::PropertyLength", "App::PropertyDistance", "App::PropertyAngle",
                        "App::PropertyQuantity")) and not kind.endswith("List"):
                    value(o, name)
        elif o.TypeId.startswith("Sketcher::SketchObject"):
            for c in o.Constraints:
                if (c.Name and c.Driving and "Constraints." + c.Name not in ruled
                        and c.Type in ("Distance", "DistanceX", "DistanceY", "Radius", "Diameter", "Angle")):
                    constraint(o, c.Name)

    if "step" not in job:
        answer["dimensions"] = []
        for name, (read, write, whole) in found.items():
            now = number(read())
            if now:
                answer["dimensions"].append({"name": name, "value": now[0], "unit": now[1]})
    else:
        units = {}
        for name, v in job["values"].items():
            now = number(found[name][0]()) if name in found else None
            if not now:
                raise Said("it has no dimension %s that can be set" % name)
            if found[name][2] and v != int(v):
                raise Said("%s is a whole number, not %r" % (name, v))
            units[name] = now[1]
            found[name][1](v, now[1])
        doc.recompute()
        for o in doc.Objects:
            if not o.isValid():
                raise Said("%s could not be built with these values: %s" % (o.Label, o.getStatusString().splitlines()[0]))
        for name, v in job["values"].items():
            now = number(found[name][0]())
            if not now or now[1] != units[name] or abs(now[0] - v) > 1e-9 * max(1, abs(v)):
                raise Said("%s was set to %r and is %r" % (name, v, now and now[0]))
        import Import, Part
        parts = []
        for o in doc.RootObjects:
            if o.Visibility:
                shape = Part.getShape(o)
                if not shape.isNull() and shape.Solids:
                    if not shape.isValid():
                        raise Said("%s is not a sound shape with these values" % o.Label)
                    parts.append(o)
        if not parts:
            raise Said("it shows no solid")
        if len(parts) > 1:
            raise Said("it shows %d parts (%s): hide all but the one the study is of, and save it"
                       % (len(parts), ", ".join(o.Label for o in parts)))
        Import.export(parts, job["step"])
here = os.path.dirname(os.path.abspath(__file__))
for asked in iter(sys.stdin.readline, ""):
    asked = asked.strip()
    if not asked:
        continue
    answer = {"by": "FreeCAD " + ".".join(FreeCAD.Version()[:3])}
    try:
        with open(os.path.join(here, "job-%s.json" % asked), encoding="utf-8") as f:
            job = json.load(f)
        do(job, answer)
    except Said as e:
        answer["error"] = str(e)
    except Exception as e:
        answer["error"] = "%s: %s" % (type(e).__name__, e)
    for name in list(FreeCAD.listDocuments()):
        FreeCAD.closeDocument(name)
    with open(os.path.join(here, "answer-%s.json" % asked), "w", encoding="utf-8") as f:
        json.dump(answer, f)
    print("\ngridforge: answered " + asked, flush=True)
os._exit(0)
)py";

bool isFlatpak(const QStringList &command)
{
    return QFileInfo(command.value(0)).fileName() == "flatpak";
}

} // namespace

bool isFreeCadFile(const QString &file)
{
    return QFileInfo(file).suffix().compare("FCStd", Qt::CaseInsensitive) == 0;
}

QStringList freeCadCommand()
{
    if (const QString named = qEnvironmentVariable("GF_FREECADCMD"); !named.isEmpty())
        return {named};
    for (const char *name : {"freecadcmd", "FreeCADCmd", "freecad.cmd"})
        if (const QString found = QStandardPaths::findExecutable(name); !found.isEmpty())
            return {found};
#ifdef Q_OS_WIN
    const QDir programs(qEnvironmentVariable("ProgramFiles", "C:/Program Files"));
    for (const QString &folder : programs.entryList({"FreeCAD*"}, QDir::Dirs, QDir::Name | QDir::Reversed))
        if (const QString found = programs.filePath(folder + "/bin/freecadcmd.exe"); QFile::exists(found))
            return {found};
#else
    if (const QString flatpak = QStandardPaths::findExecutable("flatpak"); !flatpak.isEmpty())
        for (const QString &of : {QDir::homePath() + "/.local/share/flatpak", QString("/var/lib/flatpak")})
            if (QFile::exists(of + "/app/org.freecad.FreeCAD/current"))
                return {flatpak, "run", "--command=freecadcmd", "org.freecad.FreeCAD"};
#endif
    return {};
}

struct PartDrawer::Running {
    QTemporaryDir work;
    QProcess freecad;
    int asked = 0;
    ~Running()
    {
        freecad.closeWriteChannel();
        if (freecad.state() != QProcess::NotRunning && !freecad.waitForFinished(5000)) {
            freecad.kill();
            freecad.waitForFinished(5000);
        }
    }
};

PartDrawer::PartDrawer() = default;
PartDrawer::~PartDrawer() = default;

void PartDrawer::willReach(const QString &folder)
{
    // A Flatpak has a /tmp of its own, and is given a folder as it starts.
    const QString path = QDir(folder).absolutePath() + "/";
    for (const QString &given : m_folders)
        if (path.startsWith(given + "/"))
            return;
    m_folders << QDir(folder).absolutePath();
    if (isFlatpak(freeCadCommand()) && !path.startsWith(QDir::homePath() + "/"))
        m_running.reset();
}

QJsonObject PartDrawer::ask(const QJsonObject &job, QString *error)
{
    const QString name = QFileInfo(job["file"].toString()).fileName();
    willReach(QFileInfo(job["file"].toString()).absolutePath());
    if (job.contains("step"))
        willReach(QFileInfo(job["step"].toString()).absolutePath());
    auto write = [&](const QString &file, const QByteArray &bytes) {
        QFile f(m_running->work.filePath(file));
        if (f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size())
            return true;
        *error = "cannot write " + f.fileName();
        return false;
    };
    if (!m_running || m_running->freecad.state() != QProcess::Running) {
        QStringList command = freeCadCommand();
        if (command.isEmpty()) {
            *error = QString("%1 needs FreeCAD, and none was found (freecadcmd on PATH, or GF_FREECADCMD)").arg(name);
            return {};
        }
        m_running = std::make_unique<Running>();
        const QString script = "gridforge_draw.py";
        if (!write(script, kScript))
            return {};
        if (isFlatpak(command))
            for (const QString &folder : m_folders + QStringList{m_running->work.path()})
                command.insert(2, "--filesystem=" + folder);
        QProcess &run = m_running->freecad;
        endsWithThisProcess(run);
        run.setProcessChannelMode(QProcess::MergedChannels);
        run.start(command.first(), command.mid(1) + QStringList{m_running->work.filePath(script)});
        if (!run.waitForStarted()) {
            *error = "cannot start " + command.first();
            m_running.reset();
            return {};
        }
    }
    QProcess &run = m_running->freecad;
    const QString number = QString::number(++m_running->asked);
    if (!write("job-" + number + ".json", QJsonDocument(job).toJson()))
        return {};
    run.write(number.toLatin1() + "\n");
    const QByteArray done = "gridforge: answered " + number.toLatin1();
    QByteArray said;
    QElapsedTimer since;
    since.start();
    while (!said.contains(done) && since.elapsed() < 300000 && run.state() == QProcess::Running) {
        run.waitForReadyRead(1000);
        said += run.readAll();
    }
    said += run.readAll();
    QFile f(m_running->work.filePath("answer-" + number + ".json"));
    if (!said.contains(done) || !f.open(QIODevice::ReadOnly)) {
        *error = run.state() == QProcess::Running
                     ? QString("FreeCAD was not done with %1 in five minutes").arg(name)
                     : QString("FreeCAD, on %1, ended without an answer: %2").arg(name, QString::fromUtf8(said).trimmed().right(300));
        run.kill();
        m_running.reset();  // started anew for the next
        return {};
    }
    const QJsonObject answer = QJsonDocument::fromJson(f.readAll()).object();
    if (answer.contains("error"))
        *error = QString("FreeCAD, on %1: %2").arg(name, answer["error"].toString());
    return answer;
}

std::vector<ScriptConstant> PartDrawer::dimensionsOf(const QString &file, QString *error)
{
    error->clear();
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = "cannot read " + file;
        return {};
    }
    if (!isFreeCadFile(file))
        return scriptConstants(QString::fromUtf8(f.readAll()));
    f.close();
    const QJsonObject answer = ask({{"file", QFileInfo(file).absoluteFilePath()}}, error);
    std::vector<ScriptConstant> out;
    for (const QJsonValue &v : answer["dimensions"].toArray())
        out.push_back({v["name"].toString(), v["value"].toDouble(), true, v["unit"].toString()});
    return out;
}

bool PartDrawer::draw(const QString &file, const std::map<QString, double> &values, const QString &step, QString *error,
              QString *by)
{
    error->clear();
    QFile::remove(step);
    if (isFreeCadFile(file)) {
        QJsonObject set;
        for (const auto &[name, v] : values)
            set[name] = v;
        const QJsonObject answer = ask({{"file", QFileInfo(file).absoluteFilePath()},
                                               {"step", QFileInfo(step).absoluteFilePath()},
                                               {"values", set}},
                                              error);
        if (by)
            *by = answer["by"].toString();
        if (error->isEmpty() && !QFile::exists(step))
            *error = "FreeCAD wrote no " + step;
        return error->isEmpty();
    }
    QString gmsh = qEnvironmentVariable("GF_GMSH");
    if (gmsh.isEmpty())
        gmsh = QStandardPaths::findExecutable("gmsh");
    if (gmsh.isEmpty()) {
        *error = QFileInfo(file).fileName() + " needs Gmsh to draw it, and there is none on PATH";
        return false;
    }
    QStringList arguments{file, "-0", "-o", step};
    for (const auto &[name, v] : values)
        arguments << "-setnumber" << name << tableNumber(v);
    QProcess draw;
    endsWithThisProcess(draw);
    draw.setProcessChannelMode(QProcess::MergedChannels);
    draw.start(gmsh, arguments);
    if (!draw.waitForFinished(120000) || draw.exitCode() != 0 || !QFile::exists(step)) {
        *error = "Gmsh did not draw the geometry: " + QString::fromUtf8(draw.readAll()).trimmed().right(300);
        return false;
    }
    return true;
}

} // namespace gf::core
