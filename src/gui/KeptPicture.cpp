#include "gui/KeptPicture.h"

#include "core/ApplicationInfo.h"
#include "core/FileWrite.h"
#include "core/Study.h"
#include "gui/Legend.h"
#include "gui/ResultsFile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QRegularExpression>

#include <vtkCamera.h>
#include <vtkNew.h>

#include <algorithm>
#include <cmath>

namespace gf::gui {

namespace {

const char *grounds[] = {"as the view", "white", "none"};

QJsonArray numbers(const std::array<double, 3> &a) { return {a[0], a[1], a[2]}; }

QJsonObject toJson(const KeptPicture &p)
{
    QJsonObject eye{{"position", numbers(p.position)}, {"focus", numbers(p.focus)}, {"up", numbers(p.up)}, {"angle", p.angle}};
    if (p.parallel)
        eye["parallelScale"] = *p.parallel;
    QJsonObject colors{{"over", p.over == KeptPicture::Set ? QJsonValue(QJsonArray{p.from, p.to})
                                                           : QJsonValue(p.over == KeptPicture::ThisTime ? "this time point" : "all time points")},
                       {"bands", p.bands},
                       {"map", p.map.isEmpty() ? usualColorMap(p.field) : p.map}};
    QJsonObject out{{"name", p.name},
                    {"results", p.results},
                    {"field", p.field},
                    {"timePoint", p.k < 0 ? QJsonValue("last") : QJsonValue(p.k + 1)},
                    {"deform", p.deform},
                    {"colors", colors},
                    {"eye", eye},
                    {"size", QJsonArray{p.ask.size.width(), p.ask.size.height()}},
                    {"textScale", p.ask.textScale},
                    {"dpi", p.ask.dpi},
                    {"seenAspect", p.ask.seenAspect},
                    {"background", grounds[p.ask.ground]},
                    {"words", p.ask.caption}};
    if (p.slice.shown)
        out["slice"] = QJsonObject{{"across", QString(QChar('x' + p.slice.axis))}, {"at", p.slice.fraction}, {"arrows", p.slice.arrows}};
    return out;
}

// Reads what toJson writes; what is wrong with it is thrown by name.
struct Reader {
    QJsonObject o;
    QString where;
    [[noreturn]] void wrong(const QString &what) const { throw QString("%1: %2").arg(where, what); }
    double number(const char *key) const
    {
        const QJsonValue v = o[QLatin1String(key)];
        if (!v.isDouble())
            wrong(QString("\"%1\" is a number").arg(key));
        return v.toDouble();
    }
    QString words(const char *key) const
    {
        const QString v = o[QLatin1String(key)].toString();
        if (v.isEmpty())
            wrong(QString("\"%1\" is missing").arg(key));
        return v;
    }
    std::vector<double> list(const char *key, int count) const
    {
        const QJsonArray a = o[QLatin1String(key)].toArray();
        std::vector<double> out;
        for (const QJsonValue &v : a)
            if (v.isDouble())
                out.push_back(v.toDouble());
        if (a.size() != count || int(out.size()) != count)
            wrong(QString("\"%1\" is %2 numbers").arg(key).arg(count));
        return out;
    }
    Reader in(const char *key) const { return {o[QLatin1String(key)].toObject(), where + ", " + key}; }
};

// A picture's file is <name>.png: no folders in it.
bool fitName(const QString &name)
{
    static const QRegularExpression unfit(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
    return !name.isEmpty() && !name.startsWith('.') && !name.contains(unfit);
}

const QRegularExpression &resultsForm()
{
    static const QRegularExpression form(QStringLiteral(R"(^steps/([^/\\]+)/runs/\*/results/([^/\\]+)$)"));
    return form;
}

KeptPicture fromJson(const QJsonObject &o)
{
    const Reader r{o, o["name"].toString().isEmpty() ? QString("a picture") : o["name"].toString()};
    KeptPicture p;
    p.name = r.words("name");
    if (!fitName(p.name))
        r.wrong("its name is a file's, without a folder");
    p.results = r.words("results");
    if (!resultsForm().match(p.results).hasMatch() || p.results.contains(".."))
        r.wrong("\"results\" is steps/STEP/runs/*/results/FILE");
    p.field = r.words("field");
    if (o["timePoint"].toString() != "last") {
        const double k = r.number("timePoint");
        if (k < 1 || k != std::floor(k) || k > 1e9)
            r.wrong("\"timePoint\" is 1 or more, or \"last\"");
        p.k = int(k) - 1;
    }
    p.deform = r.number("deform");
    const Reader colors = r.in("colors"), eye = r.in("eye");
    if (colors.o["over"].isArray()) {
        const std::vector<double> ends = colors.list("over", 2);
        p.over = KeptPicture::Set, p.from = ends[0], p.to = ends[1];
    } else {
        p.over = colors.words("over") == "this time point" ? KeptPicture::ThisTime : KeptPicture::AllTimes;
    }
    p.bands = colors.o["bands"].toBool();
    // Kept before there was a choice: the one there was.
    p.map = colors.o["map"].toString(QString::fromLatin1(colorMaps().front().key));
    if (!colorMap(p.map))
        colors.wrong(QString("no color map is called \"%1\"").arg(p.map));
    for (const auto &[key, to] : {std::pair{"position", &p.position}, std::pair{"focus", &p.focus}, std::pair{"up", &p.up}}) {
        const std::vector<double> v = eye.list(key, 3);
        std::copy(v.begin(), v.end(), to->begin());
    }
    p.angle = eye.number("angle");
    if (eye.o.contains("parallelScale"))
        p.parallel = eye.number("parallelScale");
    const std::vector<double> size = r.list("size", 2);
    if (size[0] < 16 || size[1] < 16 || size[0] > 16384 || size[1] > 16384)
        r.wrong("\"size\" is from 16 to 16384 pixels each way");
    p.ask.size = {int(size[0]), int(size[1])};
    p.ask.textScale = r.number("textScale");
    p.ask.dpi = int(r.number("dpi"));
    p.ask.seenAspect = r.number("seenAspect");
    const auto ground = std::find(std::begin(grounds), std::end(grounds), r.words("background"));
    if (ground == std::end(grounds))
        r.wrong("\"background\" is \"as the view\", \"white\" or \"none\"");
    p.ask.ground = PictureAsk::Ground(ground - std::begin(grounds));
    p.ask.caption = o["words"].toBool(true);
    if (o.contains("slice")) {
        const Reader slice = r.in("slice");
        const int axis = int(QStringList{"x", "y", "z"}.indexOf(slice.words("across")));
        if (axis < 0)
            slice.wrong("\"across\" is x, y or z");
        p.slice = {true, axis, slice.number("at"), slice.o["arrows"].toBool()};
    }
    return p;
}

QString fileOf(const QString &studyFolder) { return QDir(studyFolder).filePath("pictures.json"); }

} // namespace

void setEye(KeptPicture &p, vtkCamera *camera)
{
    camera->GetPosition(p.position.data());
    camera->GetFocalPoint(p.focus.data());
    camera->GetViewUp(p.up.data());
    p.angle = camera->GetViewAngle();
    p.parallel.reset();
    if (camera->GetParallelProjection())
        p.parallel = camera->GetParallelScale();
}

void placeEye(vtkCamera *camera, const KeptPicture &p)
{
    camera->SetPosition(p.position.data());
    camera->SetFocalPoint(p.focus.data());
    camera->SetViewUp(p.up.data());
    camera->SetViewAngle(p.angle);
    camera->SetParallelProjection(p.parallel.has_value());
    if (p.parallel)
        camera->SetParallelScale(*p.parallel);
}

QString resultsOf(const QString &studyFolder, const QString &file)
{
    static const QRegularExpression run(QStringLiteral(R"(^(steps/[^/]+/runs/)\d+(/results/[^/]+)$)"));
    const QRegularExpressionMatch m = run.match(QDir::fromNativeSeparators(QDir(studyFolder).relativeFilePath(file)));
    return m.hasMatch() ? m.captured(1) + '*' + m.captured(2) : QString();
}

QString latestOf(const QString &studyFolder, const QString &results)
{
    const QDir runs(QDir(studyFolder).filePath(results.section("/*/", 0, 0)));
    const QString file = results.section("/*/", 1);
    int best = 0;
    for (const QString &n : runs.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (QFileInfo(runs.filePath(n + '/' + file)).isFile())
            best = std::max(best, n.toInt());
    return best ? runs.filePath(QString::number(best) + '/' + file) : QString();
}

std::vector<KeptPicture> keptPictures(const QString &studyFolder, QString *error)
{
    error->clear();
    QFile f(fileOf(studyFolder));
    if (!f.exists())
        return {};
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QString("pictures.json: %1").arg(f.errorString());
        return {};
    }
    QJsonParseError parsed;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parsed);
    std::vector<KeptPicture> out;
    try {
        if (doc.object()["format"].toString() != "gridforge-pictures")
            throw parsed.error ? parsed.errorString() : QString("not a list of kept pictures");
        if (doc.object()["version"].toString().section('.', 0, 0) != "1")
            throw QString("made by a later GridForge (version %1)").arg(doc.object()["version"].toString());
        for (const QJsonValue &v : doc.object()["pictures"].toArray())
            out.push_back(fromJson(v.toObject()));
    } catch (const QString &why) {
        *error = "pictures.json: " + why;
        return {};
    }
    return out;
}

bool keepPicture(const QString &studyFolder, const KeptPicture &picture, QString *error)
{
    std::vector<KeptPicture> all = keptPictures(studyFolder, error);
    if (!error->isEmpty())
        return false;
    if (!fitName(picture.name) || picture.results.isEmpty()) {
        *error = picture.results.isEmpty() ? "what it shows is no run of this study" : "its name is no file's name";
        return false;
    }
    const auto same = std::find_if(all.begin(), all.end(), [&](const KeptPicture &p) { return p.name == picture.name; });
    same != all.end() ? void(*same = picture) : all.push_back(picture);
    QJsonArray list;
    for (const KeptPicture &p : all)
        list.append(toJson(p));
    return core::replaceFile(fileOf(studyFolder),
                             QJsonDocument(QJsonObject{{"format", "gridforge-pictures"}, {"version", "1.0"}, {"pictures", list}}).toJson(), error);
}

ColorScale colorsOver(const ResultsFrame &frame, KeptPicture::Over over, double from, double to, bool bands, const QString &map)
{
    std::pair<double, double> r = over == KeptPicture::Set        ? std::pair{from, to}
                                  : over == KeptPicture::ThisTime ? frame.range
                                                                  : frame.overall;
    if (r.second <= r.first)
        r.second = r.first + 1e-12;
    const ColorMap *colors = colorMap(map.isEmpty() ? usualColorMap(frame.field) : map);
    return {r.first, r.second, bands ? 10 : 0, colors, colors && colors->diverging && signedField(frame.field)};
}

FrameWords frameWords(const ResultsFile &results, const ResultsFrame &frame, const ColorScale &scale, core::Units units, QString *timePoint)
{
    const auto tr = [](const char *words) { return QObject::tr(words); };
    FrameWords out;
    const QString field = frame.field;
    const double deform = frame.deform;
    out.scale = scale;

    // The field in words, its unit on a line of its own (gui/Legend).
    const LegendTitle title = legendTitle(field, units);
    out.title = title.unit.isEmpty() ? title.name : title.name + "\n" + title.unit;
    // Said beside the increment, so an exaggerated shape is never taken
    // for the real one (tenet 9).
    const QString name = results.name(frame.k);
    const QString shape = shapeWords(results.canDeform() && frame.moves, deform, name.contains("mode"));
    QString point;
    if (name.isEmpty() && (results.hasVelocity() || results.overTime()))
        point = flowTimeWords(results.overTime(), results.time(frame.k), int(frame.k), int(results.timeCount()))
                + (results.canDeform() && frame.moves ? ", " + shape : QString());
    else if (name.isEmpty())
        point = tr("increment %1 of %2, time %3, %4").arg(frame.k + 1).arg(results.timeCount()).arg(results.time(frame.k)).arg(shape);
    else
        point = tr("%1 (%2 of %3), %4").arg(name).arg(frame.k + 1).arg(results.timeCount()).arg(shape);
    if (timePoint)
        *timePoint = point;
    // The view says what it shows (tenet 9): the step, run and solver,
    // the increment and the shape's scale.
    const QStringList predicted = results.prediction();
    QString source =
        predicted.isEmpty() ? resultsSource(results.path(), results.solver(), results.trust()) : predicted.join("\n");
    if (!results.quickLook().isEmpty())
        source.prepend(tr("QUICK LOOK: %1").arg(results.quickLook()) + "\n");
    const QString when = predicted.isEmpty() ? point.trimmed() : shape;
    // And how the values were made (David, 2026-12-14: with the other
    // notes, not under the bar), split at its semicolons where narrow.
    const QString note = legendNoteLine(title.name, legendNote(field, results.provenance()));
    // A flow's slice: where it lies and the arrows' scale.
    const QString sliced = sliceWords(frame, units);
    // What the colors leave out, where they are not over all there is.
    const QString beyond = frame.held ? beyondWords(frame.range, scale, title.unit) : QString();
    out.caption = (source.isEmpty() ? QString() : source + "\n") + when
                            + (frame.held ? QString() : "\n" + tr("No %1 here: its step was not asked for it").arg(title.name))
                            + (beyond.isEmpty() ? QString() : "\n" + beyond)
                            + (sliced.isEmpty() ? QString() : "\n" + sliced)
                            + (note.isEmpty() ? QString() : "\n" + note);
    out.warns = !predicted.isEmpty() || !results.quickLook().isEmpty();
    if (frame.held)
        out.labels = scale.bands > 0 ? bandLabels(scale) : legendLabels(scale.lo, scale.hi);
    return out;
}

QMap<QString, QString> aboutPicture(const QString &studyFolder, const QString &results, const QString &caption)
{
    const QDir study(studyFolder);
    return {{"Software", core::applicationName() + ' ' + core::applicationVersion() + ", build " + core::applicationBuild()},
            {"Title", study.dirName()},
            {"Description", caption},
            {"Source", study.dirName() + '/' + study.relativeFilePath(results)}};
}

std::vector<Drawn> drawKept(const QString &studyFolder, const QString &folder, QString *error)
{
    const std::vector<KeptPicture> kept = keptPictures(studyFolder, error);
    if (!error->isEmpty())
        return {};
    const core::Study study = core::readStudy(studyFolder, error);
    if (!error->isEmpty())
        return {};
    if (!QDir().mkpath(folder)) {
        *error = "cannot make the folder " + folder;
        return {};
    }
    std::vector<Drawn> out;
    std::map<QString, std::unique_ptr<ResultsFile>> open;
    PictureMaker maker;
    for (const KeptPicture &p : kept) {
        Drawn d{p.name, {}, {}, {}};
        const QString file = latestOf(studyFolder, p.results);
        std::unique_ptr<ResultsFile> &results = open[p.results];
        if (file.isEmpty()) {
            d.error = QString("%1 has no results yet: run the study first").arg(p.results.section('/', 1, 1));
        } else if (!results) {
            results = std::make_unique<ResultsFile>();
            if (!results->open(file, &d.error))
                results.reset();
        }
        if (d.error.isEmpty() && !results->fields().contains(p.field))
            d.error = QString("its results have no %1 now").arg(p.field);
        if (d.error.isEmpty() && p.k >= results->timeCount())
            d.error = QString("it shows time point %1, and there are %2 now").arg(p.k + 1).arg(results->timeCount());
        if (d.error.isEmpty()) {
            const ResultsFrame frame = results->frame(p.k < 0 ? results->timeCount() - 1 : p.k, p.field, p.deform, p.slice);
            const FrameWords words = frameWords(*results, frame, colorsOver(frame, p.over, p.from, p.to, p.bands, p.map), study.setup.units);
            vtkNew<vtkCamera> eye;
            placeEye(eye, p);
            const QString to = QDir(folder).filePath(p.name + ".png");
            const QImage image = maker.draw(frame, words, eye, p.ask, &d.error);
            if (!image.isNull() && savePng(image, aboutPicture(studyFolder, file, words.caption), to, &d.error))
                d.file = to;
            d.of = words.caption.section('\n', 0, 0);
        }
        out.push_back(d);
    }
    return out;
}

} // namespace gf::gui
