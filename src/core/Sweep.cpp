#include "core/Sweep.h"

#include "core/StudyEdit.h"

#include <QJsonArray>
#include <QLocale>

#include <algorithm>
#include <cmath>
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
