#include "core/DrawnPart.h"

#include "core/ProcessTree.h"

#include <QDir>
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

// Run by freecadcmd. What it is to do stands beside it in job.json, and its
// answer goes there too: freecadcmd ends with 0 whatever its script did.
// A value that cannot be built leaves a feature Invalid with its former
// shape (FreeCAD 26.3), so every object's state is looked at.
const char *const kScript = R"py(
import json, os
here = os.path.dirname(os.path.abspath(__file__))
job = json.load(open(os.path.join(here, "job.json"), encoding="utf-8"))
answer = {}

class Said(Exception):
    pass

try:
    import FreeCAD
    Q = FreeCAD.Units.Quantity
    answer["by"] = "FreeCAD " + ".".join(FreeCAD.Version()[:3])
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
except Said as e:
    answer["error"] = str(e)
except Exception as e:
    answer["error"] = "%s: %s" % (type(e).__name__, e)
with open(os.path.join(here, "answer.json"), "w", encoding="utf-8") as f:
    json.dump(answer, f)
os._exit(0)
)py";

bool isFlatpak(const QStringList &command)
{
    return QFileInfo(command.value(0)).fileName() == "flatpak";
}

QJsonObject askFreeCad(QJsonObject job, QString *error)
{
    const QString name = QFileInfo(job["file"].toString()).fileName();
    QStringList command = freeCadCommand();
    if (command.isEmpty()) {
        *error = QString("%1 needs FreeCAD, and none was found (freecadcmd on PATH, or GF_FREECADCMD)").arg(name);
        return {};
    }
    const QTemporaryDir work;
    const QDir at(work.path());
    for (const auto &[file, bytes] : {std::pair{QString("gridforge_draw.py"), QByteArray(kScript)},
                                      std::pair{QString("job.json"), QJsonDocument(job).toJson()}}) {
        QFile f(at.filePath(file));
        if (!work.isValid() || !f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()) {
            *error = "cannot write " + f.fileName();
            return {};
        }
    }
    if (isFlatpak(command)) {
        // A Flatpak has a /tmp of its own: it is given these folders.
        QStringList folders{at.absolutePath(), QFileInfo(job["file"].toString()).absolutePath()};
        if (job.contains("step"))
            folders << QFileInfo(job["step"].toString()).absolutePath();
        for (const QString &folder : folders)
            command.insert(2, "--filesystem=" + folder);
    }
    QProcess run;
    endsWithThisProcess(run);
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.setStandardInputFile(QProcess::nullDevice());
    run.start(command.first(), command.mid(1) + QStringList{at.filePath("gridforge_draw.py")});
    const bool ended = run.waitForFinished(300000);
    QFile f(at.filePath("answer.json"));
    if (!f.open(QIODevice::ReadOnly)) {
        *error = ended ? "FreeCAD gave no answer: " + QString::fromUtf8(run.readAll()).trimmed().right(300)
                 : run.error() == QProcess::FailedToStart ? "cannot start " + command.first()
                                                          : QString("FreeCAD was not done in five minutes");
        return {};
    }
    const QJsonObject answer = QJsonDocument::fromJson(f.readAll()).object();
    if (answer.contains("error"))
        *error = QString("FreeCAD, on %1: %2").arg(name, answer["error"].toString());
    return answer;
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

std::vector<ScriptConstant> dimensionsOf(const QString &file, QString *error)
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
    const QJsonObject answer = askFreeCad({{"file", QFileInfo(file).absoluteFilePath()}}, error);
    std::vector<ScriptConstant> out;
    for (const QJsonValue &v : answer["dimensions"].toArray())
        out.push_back({v["name"].toString(), v["value"].toDouble(), true, v["unit"].toString()});
    return out;
}

bool drawPart(const QString &file, const std::map<QString, double> &values, const QString &step, QString *error,
              QString *by)
{
    error->clear();
    QFile::remove(step);
    if (isFreeCadFile(file)) {
        QJsonObject set;
        for (const auto &[name, v] : values)
            set[name] = v;
        const QJsonObject answer = askFreeCad({{"file", QFileInfo(file).absoluteFilePath()},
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
