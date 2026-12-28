#include "core/Sweep.h"

#include "core/DrawnPart.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>
#include <set>

namespace gf::core {

namespace {

struct Fault {
    QString text;
};
[[noreturn]] void fault(const QString &text) { throw Fault{text}; }

// The most cases a plan may ask: a slip in "steps" fills a disk.
constexpr double kMost = 10000;

double numberAt(const QJsonObject &o, const char *key, const QString &where)
{
    const QJsonValue v = o[key];
    if (!v.isDouble() || !std::isfinite(v.toDouble()))
        fault(QString("%1: \"%2\" is not a number").arg(where, key));
    return v.toDouble();
}

SweepParameter readParameter(const QJsonObject &o, const QString &where, bool sampled)
{
    SweepParameter p;
    p.name = o["name"].toString().trimmed();
    if (p.name.isEmpty())
        fault(where + ": no \"name\"");
    const QString who = QString("parameter \"%1\"").arg(p.name);
    static const std::set<QString> known{"name",   "item", "field", "geometry", "script",
                                         "constant", "values", "from",  "to",       "steps"};
    for (const QString &key : o.keys())
        if (!known.count(key))
            fault(QString("%1: \"%2\" is not known").arg(who, key));
    p.item = o["item"].toString(), p.field = o["field"].toString();
    p.geometry = o["geometry"].toString(), p.script = o["script"].toString(), p.constant = o["constant"].toString();
    const bool value = !p.item.isEmpty() && !p.field.isEmpty();
    const bool drawn = !p.geometry.isEmpty() && !p.script.isEmpty() && !p.constant.isEmpty();
    if (value == drawn || (value && o.contains("geometry")) || (drawn && o.contains("item")))
        fault(who + ": says an \"item\" and its \"field\", or a \"geometry\", its \"script\" and a \"constant\"");
    if (o.contains("values")) {
        if (sampled)
            fault(who + ": sampled cases take a range, \"from\" and \"to\", not \"values\"");
        if (o.contains("from") || o.contains("to") || o.contains("steps"))
            fault(who + ": \"values\", or \"from\", \"to\" and \"steps\", not both");
        for (const QJsonValue &v : o["values"].toArray()) {
            if (!v.isDouble())
                fault(who + ": \"values\" is a list of numbers");
            p.values.push_back(v.toDouble());
        }
        if (p.values.empty())
            fault(who + ": \"values\" is a list of numbers");
        return p;
    }
    p.from = numberAt(o, "from", who), p.to = numberAt(o, "to", who);
    if (!(p.from < p.to))
        fault(who + ": \"from\" is not below \"to\"");
    if (sampled) {
        if (o.contains("steps"))
            fault(who + ": sampled cases take no \"steps\"");
        return p;
    }
    const double steps = numberAt(o, "steps", who);
    if (steps < 2 || steps > kMost || steps != std::floor(steps))
        fault(who + ": \"steps\" is how many values, 2 or more");
    for (int k = 0; k < int(steps); ++k)
        p.values.push_back(k + 1 == int(steps) ? p.to : p.from + (p.to - p.from) * k / (steps - 1));
    return p;
}

} // namespace

Sweep readSweep(const QJsonObject &plan, QString *error)
{
    try {
        if (error)
            error->clear();
        if (plan["format"].toString() != "gridforge-parameter-study")
            fault("not a parameter study: its \"format\" is not \"gridforge-parameter-study\"");
        if (plan["version"].toString().section('.', 0, 0) != "1")
            fault(QString("version \"%1\"; this program reads 1.x").arg(plan["version"].toString()));
        Sweep s;
        s.study = plan["study"].toString();
        if (s.study.isEmpty())
            fault("no \"study\", the folder of the study to vary");
        const QJsonValue cases = plan.contains("cases") ? plan["cases"] : QJsonValue("all");
        if (cases == QJsonValue("all")) {
            s.cases = Sweep::Cases::All;
        } else if (cases == QJsonValue("listed")) {
            s.cases = Sweep::Cases::Listed;
        } else if (cases.isObject() && cases.toObject().contains("sample")) {
            s.cases = Sweep::Cases::Sample;
            const double n = numberAt(cases.toObject(), "sample", "cases");
            if (n < 1 || n > kMost || n != std::floor(n))
                fault(QString("cases: \"sample\" is how many, from 1 to %1").arg(kMost));
            s.sample = int(n);
            if (cases.toObject().contains("seed")) {
                const double seed = numberAt(cases.toObject(), "seed", "cases");
                if (seed < 0 || seed > 1e15 || seed != std::floor(seed))
                    fault("cases: \"seed\" is a whole number, 0 or more");
                s.seed = quint64(seed);
            }
        } else {
            fault("\"cases\" is \"all\", \"listed\" or {\"sample\": how many}");
        }
        if (plan.contains("start")) {
            const QString start = plan["start"].toString();
            if (start != "nearest" && start != "still")
                fault("\"start\" is \"nearest\", a steady flow begun from its nearest solved case, or \"still\", each from still fluid");
            s.nearest = start == "nearest";
        }
        std::set<QString> names, targets;
        const QJsonArray parameters = plan["parameters"].toArray();
        for (int i = 0; i < parameters.size(); ++i) {
            const SweepParameter p = readParameter(parameters[i].toObject(), QString("parameters[%1]").arg(i),
                                                   s.cases == Sweep::Cases::Sample);
            if (!names.insert(p.name).second)
                fault(QString("two parameters are named \"%1\"").arg(p.name));
            if (!targets.insert(p.item + '\n' + p.field + '\n' + p.geometry + '\n' + p.constant).second)
                fault(QString("parameter \"%1\" sets what one before it does").arg(p.name));
            s.parameters.push_back(p);
        }
        if (s.parameters.empty())
            fault("no \"parameters\"");
        double count = 1;
        for (const SweepParameter &p : s.parameters) {
            count *= double(p.values.size());
            if (s.cases == Sweep::Cases::Listed && p.values.size() != s.parameters.front().values.size())
                fault(QString("listed cases take one value of each parameter: \"%1\" has %2, \"%3\" has %4")
                          .arg(s.parameters.front().name)
                          .arg(s.parameters.front().values.size())
                          .arg(p.name)
                          .arg(p.values.size()));
        }
        if (s.cases == Sweep::Cases::All && count > kMost)
            fault(QString("%1 combinations; at most %2").arg(count, 0, 'g', 12).arg(kMost));
        return s;
    } catch (const Fault &f) {
        if (error)
            *error = f.text;
        return {};
    }
}

QStringList planScripts(const QString &planPath, QString *error)
{
    QFile file(planPath);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = "cannot read " + planPath;
        return {};
    }
    const Sweep sweep = readSweep(QJsonDocument::fromJson(file.readAll()).object(), error);
    QStringList scripts;
    if (error->isEmpty())
        for (const SweepParameter &p : sweep.parameters)
            if (const QString s = QFileInfo(planPath).absoluteDir().absoluteFilePath(p.script);
                !p.script.isEmpty() && !isFreeCadFile(s) && !scripts.contains(s))
                scripts << s;
    return scripts;
}

SweepStarts sweepStarts(const std::vector<std::vector<double>> &cases)
{
    SweepStarts out;
    const size_t n = cases.size();
    if (n == 0)
        return out;
    std::vector<std::vector<double>> at(cases);
    for (size_t p = 0; p < cases.front().size(); ++p) {
        double lo = INFINITY, hi = -INFINITY;
        for (const auto &c : cases)
            lo = std::min(lo, c[p]), hi = std::max(hi, c[p]);
        for (auto &c : at)
            c[p] = hi > lo ? (c[p] - lo) / (hi - lo) : 0.5;
    }
    auto apart = [](const std::vector<double> &a, const std::vector<double> &b) {
        double d = 0;
        for (size_t p = 0; p < a.size(); ++p)
            d += (a[p] - b[p]) * (a[p] - b[p]);
        // To nine places: the same on every computer, and equal ones equal.
        return std::round(d * 1e9) / 1e9;
    };
    out.from.assign(n, -1);
    std::vector<double> nearest(n, INFINITY);
    std::vector<bool> taken(n, false);
    auto take = [&](size_t k) {
        taken[k] = true;
        out.order.push_back(int(k));
        for (size_t j = 0; j < n; ++j)
            nearest[j] = std::min(nearest[j], apart(at[j], at[k]));
    };
    const std::vector<double> middle(cases.front().size(), 0.5);
    size_t first = 0;
    for (size_t k = 1; k < n; ++k)
        if (apart(at[k], middle) < apart(at[first], middle))
            first = k;
    take(first);
    size_t before = 1;  // how many a case may be begun from
    while (out.order.size() < n) {
        if (out.order.size() == 2 * before)
            before *= 2;
        size_t far = n;
        for (size_t k = 0; k < n; ++k)
            if (!taken[k] && (far == n || nearest[k] > nearest[far]))
                far = k;
        int from = out.order.front();
        for (size_t j = 1; j < before; ++j)
            if (const int k = out.order[j]; apart(at[size_t(k)], at[far]) < apart(at[size_t(from)], at[far]))
                from = k;
        out.from[far] = from;
        take(far);
    }
    return out;
}

double speedRatio(const Setup &to, const Setup &from)
{
    if (to.steps.empty() || from.steps.empty() || to.steps.front().inlets.size() != from.steps.front().inlets.size())
        return 1;
    double ratio = 0;
    for (size_t k = 0; k < to.steps.front().inlets.size(); ++k) {
        const Inlet &a = to.steps.front().inlets[k], &b = from.steps.front().inlets[k];
        if (a.totalPressure || b.totalPressure || !(a.speed > 0) || !(b.speed > 0))
            return 1;
        const double r = a.speed / b.speed;
        if (ratio != 0 && std::abs(r - ratio) > 1e-9 * ratio)
            return 1;
        ratio = ratio == 0 ? r : ratio;
    }
    return ratio > 0 ? ratio : 1;
}

std::vector<std::vector<double>> sweepCases(const Sweep &sweep)
{
    std::vector<std::vector<double>> out;
    const size_t n = sweep.parameters.size();
    if (n == 0)
        return out;
    if (sweep.cases == Sweep::Cases::Sample) {
        // The engine's own numbers only: the standard's distributions and
        // shuffle differ from one library to the next.
        std::mt19937_64 random(sweep.seed);
        const size_t cases = size_t(sweep.sample);
        out.assign(cases, std::vector<double>(n));
        for (size_t p = 0; p < n; ++p) {
            std::vector<size_t> part(cases);
            for (size_t k = 0; k < cases; ++k)
                part[k] = k;
            for (size_t k = cases; k > 1; --k)
                std::swap(part[k - 1], part[size_t(random() % k)]);
            const SweepParameter &of = sweep.parameters[p];
            for (size_t k = 0; k < cases; ++k) {
                const double within = double(random() >> 11) / 9007199254740992.0;  // 0 to 1, 53 bits
                out[k][p] = of.from + (of.to - of.from) * (double(part[k]) + within) / double(cases);
            }
        }
        return out;
    }
    if (sweep.cases == Sweep::Cases::Listed) {
        for (size_t k = 0; k < sweep.parameters.front().values.size(); ++k) {
            std::vector<double> one;
            for (const SweepParameter &p : sweep.parameters)
                one.push_back(p.values[k]);
            out.push_back(one);
        }
        return out;
    }
    std::vector<size_t> at(n, 0);
    for (;;) {
        std::vector<double> one;
        for (size_t p = 0; p < n; ++p)
            one.push_back(sweep.parameters[p].values[at[p]]);
        out.push_back(one);
        size_t p = n;
        while (p > 0 && ++at[p - 1] == sweep.parameters[p - 1].values.size())
            at[--p] = 0;
        if (p == 0)
            return out;
    }
}

QJsonObject caseStudy(const QJsonObject &study, const Sweep &sweep, const std::vector<double> &values, QString *error)
{
    QJsonObject out = study;
    for (size_t p = 0; p < sweep.parameters.size(); ++p) {
        const SweepParameter &of = sweep.parameters[p];
        if (of.item.isEmpty())
            continue;
        QString why;
        out = withEdit(out, of.item, {{of.field, values.at(p)}}, &why);
        if (out.isEmpty()) {
            if (error)
                *error = QString("parameter \"%1\": %2").arg(of.name, why);
            return {};
        }
    }
    if (error)
        error->clear();
    return out;
}

QJsonObject sweepJson(const Sweep &sweep)
{
    QJsonArray parameters;
    for (const SweepParameter &p : sweep.parameters) {
        QJsonObject o{{"name", p.name}};
        if (!p.item.isEmpty()) {
            o["item"] = p.item;
            o["field"] = p.field;
        } else {
            o["geometry"] = p.geometry;
            o["script"] = p.script;
            o["constant"] = p.constant;
        }
        if (sweep.cases == Sweep::Cases::Sample) {
            o["from"] = p.from;
            o["to"] = p.to;
        } else {
            QJsonArray values;
            for (double v : p.values)
                values.append(v);
            o["values"] = values;
        }
        parameters.append(o);
    }
    QJsonValue cases = sweep.cases == Sweep::Cases::All ? "all" : "listed";
    if (sweep.cases == Sweep::Cases::Sample)
        cases = QJsonObject{{"sample", sweep.sample}, {"seed", qint64(sweep.seed)}};
    QJsonObject out{{"format", "gridforge-parameter-study"},
                    {"version", "1.0"},
                    {"study", sweep.study},
                    {"parameters", parameters},
                    {"cases", cases}};
    if (!sweep.nearest)
        out["start"] = "still";
    return out;
}

std::vector<Variable> studyVariables(const Study &study)
{
    std::vector<Variable> out;
    const std::function<void(const OutlineItem &)> list = [&](const OutlineItem &item) {
        if (!item.key.isEmpty())
            for (const EditableField &f : editableFields(study, item.key))
                if (const auto now = f.value ? f.value : f.inherited; f.choices.isEmpty() && now)
                    out.push_back({item.key, f.name, item.title, f.label, f.unit, *now, !f.value});
        for (const OutlineItem &child : item.children)
            list(child);
    };
    for (const OutlineItem &item : studyOutline(study))
        list(item);
    return out;
}

std::vector<ScriptConstant> scriptConstants(const QString &script)
{
    // Its comments out, its strings kept (one may hold "//").
    QString text;
    bool quoted = false;
    for (qsizetype i = 0; i < script.size(); ++i) {
        const QStringView rest = QStringView(script).mid(i);
        if (!quoted && rest.startsWith(QLatin1String("//"))) {
            i = script.indexOf('\n', i);
            if (i < 0)
                break;
        } else if (!quoted && rest.startsWith(QLatin1String("/*"))) {
            i = script.indexOf("*/", i + 2);
            if (i < 0)
                break;
            ++i;
            continue;
        }
        if (script[i] == '"')
            quoted = !quoted;
        text += script[i];
    }
    std::vector<ScriptConstant> out;
    static const QRegularExpression opening("\\bDefineConstant\\s*\\[");
    static const QRegularExpression one("^\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*(?:=\\s*(.*))?$",
                                        QRegularExpression::DotMatchesEverythingOption);
    for (auto it = opening.globalMatch(text); it.hasNext();) {
        // Its entries: the commas not inside braces, brackets or a string.
        int depth = 0;
        bool string = false;
        QString entry;
        auto take = [&] {
            const auto m = one.match(entry);
            entry.clear();
            if (!m.hasMatch())
                return;
            QString value = m.captured(2).trimmed();
            if (value.startsWith('{'))
                value = value.mid(1).section(',', 0, 0).remove('}').trimmed();
            ScriptConstant c{m.captured(1)};
            const double v = value.toDouble(&c.number);
            c.value = c.number ? v : 0;
            out.push_back(c);
        };
        for (qsizetype i = it.next().capturedEnd(); i < text.size(); ++i) {
            const QChar ch = text[i];
            if (ch == '"')
                string = !string;
            if (!string && depth == 0 && (ch == ',' || ch == ']')) {
                take();
                if (ch == ']')
                    break;
                continue;
            }
            if (!string)
                depth += ch == '{' || ch == '[' || ch == '(' ? 1 : ch == '}' || ch == ']' || ch == ')' ? -1 : 0;
            entry += ch;
        }
    }
    return out;
}

bool readValues(const QString &typed, bool sampled, SweepParameter *into, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    static const QRegularExpression range("^\\s*(\\S+)\\s+to\\s+(\\S+?)(?:\\s+in\\s+(\\S+))?\\s*$");
    into->values.clear();
    into->from = into->to = 0;
    if (typed.trimmed().isEmpty())
        return fail(sampled ? "no range yet: 1000 to 3000" : "no values yet: 1000, 2000 or 1000 to 3000 in 5");
    if (const auto m = range.match(typed); m.hasMatch()) {
        bool a = false, b = false, n = false;
        const double from = m.captured(1).toDouble(&a), to = m.captured(2).toDouble(&b);
        if (!a || !b || !std::isfinite(from) || !std::isfinite(to))
            return fail(QString("\"%1\" is not two numbers").arg(typed.trimmed()));
        if (!(from < to))
            return fail(QString("%1 is not below %2").arg(tableNumber(from), tableNumber(to)));
        const int steps = m.captured(3).toInt(&n);
        if (sampled) {
            if (!m.captured(3).isEmpty())
                return fail("sampled cases are spread over the range; leave out \"in\"");
            into->from = from;
            into->to = to;
            return true;
        }
        if (m.captured(3).isEmpty())
            return fail(QString("in how many values? %1 to %2 in 5").arg(tableNumber(from), tableNumber(to)));
        if (!n || steps < 2 || steps > kMost)
            return fail(QString("\"in %1\": how many values, 2 or more").arg(m.captured(3)));
        for (int k = 0; k < steps; ++k)
            into->values.push_back(k + 1 == steps ? to : from + (to - from) * k / (steps - 1));
        return true;
    }
    if (sampled)
        return fail("sampled cases take a range: 1000 to 3000");
    // "0,5" is a half in most of Europe, and was solved at 0 and at 5
    // (review 2026-12-26).
    static const QRegularExpression either("\\d,\\d\\S*");
    if (const auto m = either.match(typed); m.hasMatch())
        return fail(QString("\"%1\" can be one number or two: write a decimal with a point (0.5), and a space after each "
                            "comma between values (1, 2)").arg(typed.trimmed()));
    static const QRegularExpression between("[,;\\s]+");
    for (const QString &v : typed.split(between, Qt::SkipEmptyParts)) {
        bool ok = false;
        into->values.push_back(v.toDouble(&ok));
        if (!ok || !std::isfinite(into->values.back())) {
            into->values.clear();
            return fail(QString("\"%1\" is not a number").arg(v));
        }
    }
    return into->values.empty() ? fail("no values yet") : true;
}

QString sweepFolder(const QString &studyFolder)
{
    return QDir::cleanPath(QFileInfo(studyFolder).absoluteFilePath()) + "-sweep";
}

SweepTable readSweepTable(const QString &folder)
{
    SweepTable t;
    QFile f(QDir(folder).filePath("sweep.json"));
    if (!f.open(QIODevice::ReadOnly))
        return t;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    t.plan = o["plan"].toObject();
    t.fingerprint = o["fingerprint"].toString();
    const QJsonObject units = o["units"].toObject();
    QStringList names;
    for (const QJsonValue &p : t.plan["parameters"].toArray()) {
        names << p.toObject()["name"].toString();
        const QString unit = units[names.back()].toString();
        t.parameters << (unit.isEmpty() ? names.back() : QString("%1 (%2)").arg(names.back(), unit));
    }
    for (const QJsonValue &v : o["cases"].toArray()) {
        const QJsonObject c = v.toObject();
        SweepTable::Case one;
        one.number = c["case"].toInt();
        one.folder = QDir(folder).filePath(c["folder"].toString());
        for (const QString &n : names)
            one.values.push_back(c["parameters"].toObject()[n].toDouble());
        one.state = c["state"].toString();
        one.why = c["why"].toString();
        const QJsonObject results = c["results"].toObject();
        for (auto r = results.begin(); r != results.end(); ++r) {
            const QString q = QString("%1 (%2)").arg(r.key(), r.value().toObject()["unit"].toString());
            if (!t.quantities.contains(q))
                t.quantities << q;
            one.gave[q] = r.value().toObject()["value"].toDouble();
        }
        t.cases.push_back(one);
    }
    return t;
}

std::vector<SweepSeries> sweepSeries(const SweepTable &table, int parameter, const QString &quantity)
{
    std::vector<SweepSeries> out;
    if (parameter < 0 || parameter >= table.parameters.size())
        return out;
    const bool all = table.plan["cases"] == QJsonValue("all") || !table.plan.contains("cases");
    std::map<std::vector<double>, size_t> lines;  // the others' values -> its line
    for (const SweepTable::Case &c : table.cases) {
        const auto y = c.gave.find(quantity);
        if (y == c.gave.end() || parameter >= int(c.values.size()))
            continue;
        std::vector<double> others;
        if (all) {
            others = c.values;
            others.erase(others.begin() + parameter);
        }
        const auto [at, fresh] = lines.emplace(others, out.size());
        if (fresh) {
            QStringList words;
            for (int p = 0; all && p < int(c.values.size()); ++p)
                if (p != parameter) {
                    // Its unit, from "force (N)".
                    static const QRegularExpression unit("\\(([^()]+)\\)$");
                    const QString u = unit.match(table.parameters[p]).captured(1);
                    words << QString::number(c.values[p], 'g', 6) + (u.isEmpty() ? QString() : " " + u);
                }
            out.push_back({words.join(", "), {}, all});
        }
        out[at->second].points.push_back({c.values[parameter], y->second, c.number});
    }
    for (SweepSeries &s : out)
        std::stable_sort(s.points.begin(), s.points.end(), [](const auto &a, const auto &b) { return a.x < b.x; });
    return out;
}

QString tableNumber(double v)
{
    const bool whole = v == std::floor(v) && std::abs(v) < 1e15;
    return whole ? QString::number(v, 'f', 0) : QString::number(v, 'g', QLocale::FloatingPointShortest);
}

QString csvLine(const QStringList &fields)
{
    QStringList out;
    for (QString f : fields) {
        if (f.contains(',') || f.contains('"') || f.contains('\n') || f.contains('\r'))
            f = '"' + f.replace("\"", "\"\"") + '"';
        out << f;
    }
    return out.join(',') + "\n";
}

} // namespace gf::core
