#include "core/Setup.h"

#include "core/Ceramic.h"
#include "core/JsonNumber.h"

#include <tuple>
#include <cmath>
#include <numbers>
#include <functional>
#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>
#include <map>
#include <set>


namespace gf::core {

QString nameKey(const QString &name)
{
    QString out = name.toUpper();
    for (QChar &c : out)
        if (!c.isLetterOrNumber() && c != '-' && c != '.')
            c = '_';
    return out;
}

QString oneLine(const QString &text)
{
    QString out = text;
    for (QChar &c : out)
        if (c.category() == QChar::Other_Control || c == QChar::LineSeparator || c == QChar::ParagraphSeparator)
            c = ' ';
    return out;
}

const Group *Setup::group(const QString &name) const
{
    for (const Group &g : groups)
        if (g.name == name)
            return &g;
    return nullptr;
}

Orientation Setup::orientationOf(const QString &group) const
{
    const auto said = orientations.find(group);
    return said == orientations.end() ? Orientation{} : said->second;
}

const Material *Setup::material(const QString &name) const
{
    for (const Material &m : materials)
        if (m.name == name)
            return &m;
    return nullptr;
}

namespace {

// A fault found while reading: what, and where.
struct Fault {
    QString text;
};

[[noreturn]] void fault(const QString &where, const QString &what) { throw Fault{where + ": " + what}; }

// An object of the words it may have, and no other: "support" for
// "supports" left the supports out of the deck, without a word (review
// 2026-12-26).
QJsonObject only(const QJsonValue &v, const QString &where, const QStringList &words)
{
    if (!v.isObject())
        fault(where, "not an object of " + words.join(", "));
    const QJsonObject o = v.toObject();
    for (const QString &key : o.keys())
        if (!words.contains(key))
            fault((where.isEmpty() ? QString() : where + ".") + key, "not a word here; those are " + words.join(", "));
    return o;
}

// Yes or no, and not "true" in quotes or 1, which read as no.
bool flag(const QJsonObject &o, const char *key, const QString &where)
{
    if (o.contains(key) && !o[key].isBool())
        fault((where.isEmpty() ? QString() : where + ".") + key, "true or false");
    return o[key].toBool();
}

// A name goes into decks and cases: one line of it.
void nameable(const QString &name, const QString &where)
{
    if (name != oneLine(name))
        fault(where, "a name is one line of text; this one has a line end or another control character in it");
}

std::vector<int> numbers(const QJsonValue &v, const QString &where, const char *what)
{
    std::vector<int> out;
    if (!v.isUndefined() && !v.isArray())
        fault(where, QString("its %1s are a list of numbers").arg(what));
    for (const QJsonValue &n : v.toArray()) {
        if (!n.isDouble() || n.toDouble() != std::floor(n.toDouble()))
            fault(where, QString("a %1 number is not a whole number").arg(what));
        const std::optional<int> k = wholeNumber(n, 1);
        if (!k)
            fault(where, QString(n.toDouble() < 1 ? "%1 %2; %1s are numbered from 1"
                                                  : "%1 %2; %1s are numbered from 1 to %3")
                             .arg(what)
                             .arg(QString::number(n.toDouble()))
                             .arg(INT_MAX));
        out.push_back(*k);
    }
    return out;
}

// Each face's signature when the group was made (study spec 4.2), by face
// number, for the group's own faces only.
std::map<int, FaceSignature> signatures(const QJsonValue &v, const Group &group, const QString &where)
{
    if (!v.isObject())
        fault(where, "not an object of faces");
    std::map<int, FaceSignature> out;
    const QJsonObject o = v.toObject();
    for (auto it = o.begin(); it != o.end(); ++it) {
        bool number = false;
        const int face = it.key().toInt(&number);
        if (!number)
            fault(where, QString("\"%1\" is not a face number").arg(it.key()));
        if (std::find(group.faces.begin(), group.faces.end(), face) == group.faces.end())
            fault(where, QString("face %1 is not in the group").arg(face));
        const QString at = where + "." + it.key();
        const QJsonObject s = it.value().toObject();
        FaceSignature f;
        if (!s["kind"].isString() || s["kind"].toString().isEmpty())
            fault(at + ".kind", "missing");
        f.kind = s["kind"].toString();
        if (!s["area"].isDouble() || s["area"].toDouble() <= 0)
            fault(at + ".area", "not a number above 0");
        f.area = s["area"].toDouble();
        const QJsonArray c = s["centre"].toArray();
        if (c.size() != 3 || !c[0].isDouble() || !c[1].isDouble() || !c[2].isDouble())
            fault(at + ".centre", "not three numbers");
        f.centre = {c[0].toDouble(), c[1].toDouble(), c[2].toDouble()};
        out[face] = f;
    }
    return out;
}

Movement movement(const QJsonValue &v, const QString &where)
{
    Movement m;
    const QJsonObject o = v.toObject();
    // A number alone, or a list, was no movement at all (review 2026-12-26).
    if (!v.isObject() || o.isEmpty())
        fault(where, "an object of x, y and z, one or more of them, as {\"y\": -1000}");
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (!it.value().isDouble())
            fault(where + "." + it.key(), "not a number");
        const double x = it.value().toDouble();
        if (it.key() == "x")
            m.x = x;
        else if (it.key() == "y")
            m.y = x;
        else if (it.key() == "z")
            m.z = x;
        else
            fault(where, QString("\"%1\" is not x, y or z").arg(it.key()));
    }
    return m;
}

// How a displacement or force was given (study spec 4.6). One along an
// axis is checked against its numbers here; a face's normal or an edge
// needs the geometry, and is measured where the window makes it.
Direction direction(const Load &load, const QJsonValue &v, const QString &where)
{
    if (load.kind != Load::Kind::Displacement && load.kind != Load::Kind::Force
        && load.kind != Load::Kind::Moment && load.kind != Load::Kind::Unbalance)
        fault(where, "a direction is for a displacement, a force, a moment or an unbalance");
    const std::optional<Direction> d = parseDirection(v.toString());
    if (!d)
        fault(where + ".direction",
              QString("\"%1\" is not +x, -x, +y, -y, +z, -z, \"outward normal of face <n>\", \"inward normal of "
                      "face <n>\", \"along edge <n>\" or \"against edge <n>\"")
                  .arg(v.toString()));
    if (d->from == Direction::From::Axis) {
        const bool displacement = load.kind == Load::Kind::Displacement;
        const Movement &m = displacement ? load.displacement : load.vector;
        const QString what = displacement ? "displacement" : load.kind == Load::Kind::Moment ? "moment" : load.kind == Load::Kind::Unbalance ? "unbalance" : "force";
        const std::optional<double> parts[3] = {m.x, m.y, m.z};
        const QString says = directionText(*d);
        for (int i = 0; i < 3; ++i)
            if (i != d->axis && parts[i] && *parts[i] != 0)
                fault(where, QString("says %1, but its %2 has %3 %4").arg(says, what, QChar('x' + i)).arg(*parts[i]));
        const std::optional<double> along = parts[d->axis];
        if (!along)
            fault(where, QString("says %1, but its %2 gives no %3").arg(says, what, QChar('x' + d->axis)));
        if (*along * (d->reversed ? -1 : 1) < 0)
            fault(where, QString("says %1, but its %2's %3 is %4").arg(says, what, QChar('x' + d->axis)).arg(*along));
    }
    return *d;
}

// A temperature in kelvin, above absolute zero.
double plain(const QJsonValue &v, const QString &where)
{
    if (!v.isDouble())
        fault(where, "not a number");
    return v.toDouble();
}

double kelvins(const QJsonValue &v, const QString &where)
{
    if (!v.isDouble())
        fault(where, "a temperature in kelvin");
    if (!(v.toDouble() > 0) || !std::isfinite(v.toDouble()))
        fault(where, QString("%1; a temperature in kelvin, above 0").arg(v.toDouble()));
    return v.toDouble();
}

// An "over time" of an inlet or a load: how much of it there is at each time,
// [[0, 0], [0.5, 1]], and whether it "repeats". Each share is given to `check`.
ShareOverTime readShare(const QJsonObject &o, const QString &at, const char *nothing,
                        const std::function<void(double, const QString &)> &check)
{
    const QString here = at + ".over time";
    const QString wants = "pairs of a time in seconds and the share of the value there, [[0, 0], [0.5, 1]]";
    const QJsonArray pairs = o["over time"].toArray();
    if (pairs.size() < 2)
        fault(here, "two or more " + wants);
    ShareOverTime out;
    double most = 0;
    for (qsizetype n = 0; n < pairs.size(); ++n) {
        const QJsonArray pair = pairs[n].toArray();
        const QString where = here + QString("[%1]").arg(n);
        if (pair.size() != 2 || !pair[0].isDouble() || !pair[1].isDouble())
            fault(where, "not a pair of numbers; " + wants);
        const double time = pair[0].toDouble(), share = pair[1].toDouble();
        if (n == 0 ? time != 0 : !(time > out.points.back()[0]))
            fault(where, n == 0 ? "the first time is to be 0" : "each time is to be after the one before");
        check(share, where);
        most = std::max(most, std::abs(share));
        out.points.push_back({time, share});
    }
    if (most == 0)
        fault(here, nothing);
    if (o.contains("repeats") && !o["repeats"].isBool())
        fault(at + ".repeats", "true or false");
    out.repeats = o["repeats"].toBool();
    if (out.repeats && out.points.front()[1] != out.points.back()[1])
        fault(here, "what repeats is to end as it begins, or it would jump");
    return out;
}

// A rise and fall within one step would be stepped over, unseen.
void seenBySteps(const ShareOverTime &table, double timeStep, const QString &where)
{
    const auto &p = table.points;
    for (size_t a = 1; a + 1 < p.size();) {
        size_t b = a;
        while (b + 1 < p.size() && p[b + 1][1] == p[a][1])
            ++b;
        if (b + 1 < p.size() && (p[a][1] - p[a - 1][1]) * (p[b + 1][1] - p[b][1]) < 0
            && p[b + 1][0] - p[a - 1][0] < timeStep)
            fault(where, QString("it turns at %1 s and is back by %2 s, within one time step of %3 s; take shorter ones")
                             .arg(p[a][0]).arg(p[b + 1][0]).arg(timeStep));
        a = b + 1;
    }
}

// A heat load's value, one or, in a step over time, a table of them:
// [[0, 293.15], [60, 393.15]], times in seconds. The first is returned.
double valueOrTable(const QJsonValue &v, const QString &where, const QJsonObject &load, const std::optional<OverTime> &over,
                    ShareOverTime *table, const std::function<double(const QJsonValue &, const QString &)> &one)
{
    if (!v.isArray())
        return one(v, where);
    if (!over)
        fault(where, "a table, and the step is steady; give it an \"over time\" too");
    const QString wants = "pairs of a time in seconds and the value there, [[0, 300], [60, 400]]";
    const QJsonArray pairs = v.toArray();
    if (pairs.size() < 2)
        fault(where, "two or more " + wants);
    for (qsizetype n = 0; n < pairs.size(); ++n) {
        const QString here = where + QString("[%1]").arg(n);
        const QJsonArray pair = pairs[n].toArray();
        if (pair.size() != 2 || !pair[0].isDouble())
            fault(here, "not a pair of numbers; " + wants);
        const double time = pair[0].toDouble();
        if (n == 0 ? time != 0 : !(time > table->points.back()[0]))
            fault(here, n == 0 ? "the first time is to be 0" : "each time is to be after the one before");
        table->points.push_back({time, one(pair[1], here)});
    }
    table->repeats = load["repeats"].toBool();
    if (table->repeats && table->points.front()[1] != table->points.back()[1])
        fault(where, "what repeats is to end as it begins, or it would jump");
    seenBySteps(*table, over->timeStep, where);
    return table->points.front()[1];
}

void needGroup(const Setup &s, const QString &name, const QString &where)
{
    if (!s.group(name))
        fault(where, QString("no group \"%1\"").arg(name));
}

Support support(const Setup &s, const QJsonValue &v, const QString &where)
{
    const QJsonObject o = only(v, where, {"group", "fixed", "symmetry", "displacement", "direction", "elastic"});
    Support out;
    out.group = o["group"].toString();
    needGroup(s, out.group, where);
    out.fixed = flag(o, "fixed", where);
    out.symmetry = flag(o, "symmetry", where);
    if (int(out.fixed) + int(out.symmetry) + int(o.contains("displacement")) > 1)
        fault(where, "says more than one of fixed, symmetry and a displacement");
    if (o.contains("displacement"))
        out.displacement = movement(o["displacement"], where + ".displacement");
    if (o.contains("elastic")) {
        if (out.fixed || out.symmetry || o.contains("displacement"))
            fault(where, "\"elastic\" stands alone: what is held as well does not give");
        only(o["elastic"], where + ".elastic", {"stiffness", "stiffness along", "pushes only"});
        out.elastic = o["elastic"].toObject()["stiffness"].toDouble();
        if (!(*out.elastic > 0) || !std::isfinite(*out.elastic))
            fault(where + ".elastic.stiffness", "a number above 0, the pressure that moves the faces by one length");
        const QJsonValue pushes = o["elastic"].toObject().value("pushes only");
        if (!pushes.isUndefined() && !pushes.isBool())
            fault(where + ".elastic.pushes only", "true or false");
        out.pushesOnly = pushes.toBool();
        const QJsonValue along = o["elastic"].toObject().value("stiffness along");
        if (!along.isUndefined() && !(along.isDouble() && std::isfinite(along.toDouble()) && along.toDouble() >= 0))
            fault(where + ".elastic.stiffness along", "a number, 0 or above: the shear that slides the faces by one length");
        out.elasticAlong = along.toDouble();
        if (out.pushesOnly && out.elasticAlong > 0)
            fault(where + ".elastic", "faces that may lift off cannot be kept from sliding too: ccx's springs along them would hold on where they have lifted off. "
                                      "Give the one or the other");
    } else if (!out.fixed && !out.symmetry && !o.contains("displacement")) {
        fault(where, "says neither fixed, symmetry, elastic nor a displacement");
    }
    return out;
}

// A material's "hyperfoam" (study spec 4.3): 1 to 3 terms, each with its
// mu, alpha and nu. Its stiffness is all in them, so it takes no elastic
// values and no plastic block; a density may be given.
std::vector<FoamTerm> foamTerms(const QJsonObject &m, const QString &where)
{
    const QString at = where + ".hyperfoam";
    if (!m["hyperfoam"].isArray())
        fault(at, "a list of terms, each with mu, alpha and nu");
    const QJsonArray terms = m["hyperfoam"].toArray();
    if (terms.size() < 1 || terms.size() > 3)
        fault(at, QString("1 to 3 terms, not %1").arg(terms.size()));
    std::vector<FoamTerm> out;
    double shear = 0;
    for (int i = 0; i < terms.size(); ++i) {
        const QString here = QString("%1[%2]").arg(at).arg(i);
        if (!terms[i].isObject())
            fault(at, "a list of terms, each with mu, alpha and nu");
        const QJsonObject t = terms[i].toObject();
        auto value = [&](const char *key) {
            if (!t.contains(key))
                fault(here, QString("no %1").arg(key));
            if (!t[key].isDouble())
                fault(here + "." + key, "not a number");
            return t[key].toDouble();
        };
        FoamTerm term{value("mu"), value("alpha"), value("nu")};
        if (term.alpha == 0)
            fault(here + ".alpha", "0, and alpha divides the energy; it cannot be 0");
        if (!(term.nu > -1 && term.nu < 0.5))
            fault(here + ".nu", QString("%1; a Poisson's ratio lies above -1 and below 0.5").arg(term.nu));
        shear += term.mu;
        out.push_back(term);
    }
    // At small strains the energy's shear modulus is the sum of the mu.
    if (!(shear > 0))
        fault(at, QString("the terms' mu add up to %1, the foam's initial shear modulus; it must be above 0")
                      .arg(shear));
    for (const char *key : {"YoungsModulus", "PoissonRatio"})
        if (m["values"].toObject().contains(key))
            fault(where + ".values." + key, "a foam's stiffness is in its hyperfoam terms");
    if (m.contains("plastic"))
        fault(where, "a hyperfoam takes no plastic block");
    return out;
}

// A flow step's inlets, outlets, symmetry planes and iterations (study
// spec 4.10), each face given one condition at most.
// How long, how fine and what is kept of a step over time: its duration, its
// longest step and the seconds between the times kept (study spec 4.10, 4.11).
OverTime readOverTime(const QJsonObject &st, const QString &at, const QString &whose, const QStringList &more = {})
{
    if (!st["over time"].isObject())
        fault(at, "not an object: {\"duration\": 10, \"time step\": 0.05}, in seconds");
    const QJsonObject o = st["over time"].toObject();
    const QStringList words = QStringList{"duration", "time step", "keep every"} + more;
    for (const QString &key : o.keys())
        if (!words.contains(key))
            fault(at + "." + key, QString("not a word of a %1 over time's; those are ").arg(whose) + words.join(", "));
    auto above = [&](const char *key, const char *what) {
        if (!o.contains(key))
            fault(at + "." + key, QString("not given; ") + what);
        const double v = o[key].toDouble();
        if (!o[key].isDouble() || !(v > 0) || !std::isfinite(v))
            fault(at + "." + key, o[key].toVariant().toString() + "; " + what);
        return v;
    };
    OverTime t;
    t.duration = above("duration", "how long, in seconds, above 0");
    t.timeStep = above("time step", "the longest step in time, in seconds, above 0");
    if (t.timeStep > t.duration)
        fault(at + ".time step", "longer than the duration");
    if (more.contains("largest Courant number") && o.contains("largest Courant number"))
        t.largestCourant = above("largest Courant number", "how many cells the fluid may cross in a step, above 0");
    if (o.contains("keep every")) {
        t.keepEvery = above("keep every", "the seconds between the times kept, above 0");
        const double times = t.duration / t.keepEvery;
        if (times < 1 - 1e-6 || std::abs(times - std::round(times)) > 1e-6 * times)
            fault(at + ".keep every", QString("%1 s does not divide the duration, %2 s, into whole parts, so its end would not be kept")
                                          .arg(t.keepEvery)
                                          .arg(t.duration));
    } else {
        // Twenty times, or as many as there are steps.
        t.keepEvery = t.duration / std::clamp(std::floor(t.duration / t.timeStep + 1e-9), 1.0, 20.0);
    }
    return t;
}

void readFlow(const Setup &s, const QJsonObject &st, const QString &where, AnalysisStep &step)
{
    if (st.contains("loads"))
        fault(where + ".loads", "a flow step takes none; its inlets and outlets drive it");
    if (st.contains("supports"))
        fault(where + ".supports",
              "a flow step takes none; every face not an inlet, outlet or symmetry plane is a wall");
    auto faces = [&](const QString &name, const QString &at, const char *what) {
        needGroup(s, name, at);
        const Group *g = s.group(name);
        if (g->faces.empty())
            fault(at, QString("%1 is a group of faces; group \"%2\" has none").arg(what, name));
        return g;
    };
    std::map<int, QString> taken;  // face -> what it is, in words
    auto take = [&](const Group *g, const QString &role) {
        const QString said = QString("the %1 \"%2\"").arg(role, g->name);
        for (int f : g->faces) {
            const auto [at, fresh] = taken.emplace(f, said);
            if (!fresh)
                fault(where, QString("face %1 is in %2 and in %3; a face takes one condition")
                                 .arg(f)
                                 .arg(at->second, said));
        }
    };
    if (st.contains("turbulence")) {
        step.turbulence = st["turbulence"].toString();
        if (step.turbulence != kOmegaSst)
            fault(where + ".turbulence", QString("\"%1\" is not a turbulence model here; \"%2\" is, and absent is "
                                                 "laminar").arg(st["turbulence"].toVariant().toString(), kOmegaSst));
    }
    const QString speedWants = "a speed above 0, into the fluid across the face";
    const QJsonArray inlets = st["inlets"].toArray();
    for (int k = 0; k < inlets.size(); ++k) {
        const QString at = where + QString(".inlets[%1]").arg(k);
        const QJsonObject o = only(inlets[k], at, {"group", "speed", "total pressure", "profile", "turbulence intensity", "viscosity ratio",
                                               "over time", "repeats"});
        Inlet inlet{o["group"].toString(), 0};
        const Group *g = faces(inlet.group, at, "an inlet");
        if (o.contains("total pressure")) {
            if (o.contains("speed"))
                fault(at, "a speed or a total pressure, not both");
            if (!o["total pressure"].isDouble())
                fault(at + ".total pressure", "not a number");
            if (!step.turbulence.isEmpty())
                fault(at + ".total pressure", "a turbulent flow needs its inlet's speed, which its turbulence is given by");
            inlet.totalPressure = o["total pressure"].toDouble();
        } else {
            if (!o.contains("speed"))
                fault(at + ".speed", "not given; " + speedWants + ", or a \"total pressure\"");
            if (!o["speed"].isDouble() || !(o["speed"].toDouble() > 0) || !std::isfinite(o["speed"].toDouble()))
                fault(at + ".speed", o["speed"].toVariant().toString() + "; " + speedWants);
            inlet.speed = o["speed"].toDouble();
        }
        if (o.contains("profile")) {
            const QString profile = o["profile"].toString();
            if (profile != "uniform" && profile != "fully developed")
                fault(at + ".profile", o["profile"].toVariant().toString() + "; uniform or fully developed");
            inlet.developed = profile == "fully developed";
            if (inlet.developed && inlet.totalPressure)
                fault(at + ".profile", "a speed's; from a total pressure the solve says how it is spread");
            if (inlet.developed && !step.turbulence.isEmpty())
                fault(at + ".profile", "a fully developed inlet is a laminar one here; a turbulent flow's is uniform");
        }
        if (o.contains("repeats") && !o.contains("over time"))
            fault(at + ".repeats", "nothing to repeat: the inlet has no \"over time\"");
        if (o.contains("over time")) {
            const QString here = at + ".over time";
            if (!st.contains("over time"))
                fault(here, "the flow is steady; give its step an \"over time\" too");
            inlet.share = readShare(o, at, "0 all the time: nothing would flow", [&](double share, const QString &where) {
                if (share < 0 && !inlet.totalPressure)
                    fault(where, QString("%1; an inlet's speed is into the fluid, never below 0").arg(share));
            });
        }
        for (const auto &[key, into, wants] :
             {std::tuple{"turbulence intensity", &inlet.turbulenceIntensity, "above 0 and at most 1 (0.05: 5 %)"},
              std::tuple{"viscosity ratio", &inlet.viscosityRatio, "above 0 (absent: 10)"}}) {
            if (!o.contains(key))
                continue;
            const double v = o[key].toDouble(-1);
            if (step.turbulence.isEmpty())
                fault(at + "." + key, "a laminar flow has none; the step names no turbulence model");
            if (!(v > 0) || !std::isfinite(v) || (into == &inlet.turbulenceIntensity && v > 1))
                fault(at + "." + key, o[key].toVariant().toString() + "; a number " + wants);
            *into = v;
        }
        take(g, "inlet");
        step.inlets.push_back(inlet);
    }
    const QJsonArray outlets = st["outlets"].toArray();
    for (int k = 0; k < outlets.size(); ++k) {
        const QString at = where + QString(".outlets[%1]").arg(k);
        const QJsonObject o = only(outlets[k], at, {"group", "pressure"});
        Outlet outlet{o["group"].toString(), 0};
        const Group *g = faces(outlet.group, at, "an outlet");
        if (o.contains("pressure")) {
            if (!o["pressure"].isDouble())
                fault(at + ".pressure", "not a number");
            outlet.pressure = o["pressure"].toDouble();
        }
        take(g, "outlet");
        step.outlets.push_back(outlet);
    }
    const QJsonArray symmetry = st["symmetry"].toArray();
    for (int k = 0; k < symmetry.size(); ++k) {
        const QString name = only(symmetry[k], where + QString(".symmetry[%1]").arg(k), {"group"})["group"].toString();
        take(faces(name, where + QString(".symmetry[%1]").arg(k), "a symmetry plane"), "symmetry plane");
        step.symmetryPlanes << name;
    }
    if (st.contains("over time")) {
        const QString at = where + ".over time";
        if (st.contains("iterations"))
            fault(where + ".iterations", "a steady flow's; one over time ends with its duration");
        OverTime t = readOverTime(st, at, "flow", {"largest Courant number", "starts from"});
        const QJsonObject o = st["over time"].toObject();
        if (o.contains("starts from")) {
            const QString from = o["starts from"].toString();
            if (from != "rest" && from != "steady flow")
                fault(at + ".starts from", o["starts from"].toVariant().toString() + "; rest or steady flow");
            t.fromSteady = from == "steady flow";
            if (t.fromSteady && !step.inlets.empty()
                && std::all_of(step.inlets.begin(), step.inlets.end(),
                               [](const Inlet &i) { return !i.share.points.empty() && i.share.points.front()[1] == 0; }))
                fault(at + ".starts from", "every inlet starts at a share of 0, so the steady flow of that moment is rest");
        }
        step.overTime = t;
    }
    // Inlets and outlets may come after the step, as a buckling step's
    // load may: the case refuses a flow without them.
    if (st.contains("iterations")) {
        const std::optional<int> n = wholeNumber(st["iterations"], 1);
        if (!n)
            fault(where + ".iterations",
                  st["iterations"].toVariant().toString() + "; the most iterations, a whole number, 1 or more");
        step.iterations = *n;
    }
    if (st.contains("start")) {
        const QString at = where + ".start";
        if (step.overTime)
            fault(at, "only a steady flow is begun from another's answer; one over time has \"starts from\"");
        const QJsonObject o = only(st["start"], at, {"folder", "from", "scale", "sha256"});
        FlowStart start{o["folder"].toString(), o["from"].toString(), o["scale"].toDouble(1), o["sha256"].toString()};
        static const QRegularExpression name("^[A-Za-z0-9_-]+$");
        if (!name.match(start.folder).hasMatch())
            fault(at + ".folder", "a folder in the study's own, a name of letters, digits, - and _");
        if (start.from.isEmpty() || start.sha256.isEmpty())
            fault(at, "\"from\", whose flow it is, and \"sha256\", the hash of its fields");
        if (!std::isfinite(start.scale) || start.scale <= 0)
            fault(at + ".scale", "a number above 0");
        step.start = start;
    }
}

// An electric field step (study spec 4.16) or an electric current one (4.17):
// the groups of faces held at a potential, each face at one.
void readElectric(const Setup &s, const QJsonObject &st, const QString &where, AnalysisStep &step)
{
    const QString an = withArticle(step.kind) + " step";
    const bool current = takesCurrent(step);
    if (st.contains("loads"))
        fault(where + ".loads", an + " takes none; its potentials drive it");
    if (st.contains("supports"))
        fault(where + ".supports", an + " takes none; nothing moves in it");
    for (const QString &key : st.keys())
        if (!QStringList{"name", "kind", "output", "potentials"}.contains(key))
            fault(where + "." + key, an + " has none");
    std::map<int, QString> taken;  // face -> the group that holds it
    const QJsonArray list = st["potentials"].toArray();
    for (int k = 0; k < list.size(); ++k) {
        const QString at = where + QString(".potentials[%1]").arg(k);
        const QJsonObject o = current ? only(list[k], at, {"group", "potential", "current"}) : only(list[k], at, {"group", "potential"});
        const QString name = o["group"].toString();
        needGroup(s, name, at);
        if (s.group(name)->faces.empty())
            fault(at, QString("a potential is on a group of faces; group \"%1\" has none").arg(name));
        const bool amps = o.contains("current");
        if (amps && o.contains("potential"))
            fault(at, "a potential and a current; one settles the other");
        if (amps && (!o["current"].isDouble() || !std::isfinite(o["current"].toDouble()) || o["current"].toDouble() == 0))
            fault(at + ".current", "not a number other than 0, in amperes");
        if (!amps && (!o["potential"].isDouble() || !std::isfinite(o["potential"].toDouble())))
            fault(at + ".potential", "not a number, in volts");
        for (int f : s.group(name)->faces)
            if (const auto [had, fresh] = taken.emplace(f, name); !fresh)
                fault(at, QString("face %1 is in \"%2\" and in \"%3\"; a face has one potential").arg(f).arg(had->second, name));
        step.potentials.push_back({name, o["potential"].toDouble(), amps ? std::optional<double>(o["current"].toDouble()) : std::nullopt, false});
    }
    for (const QJsonValue &v : st["output"].toArray())
        step.output << v.toString();
}

// An acoustic resonance step (study spec 4.18): how many resonances, and the
// groups of faces open to the air.
void readAcoustic(const Setup &s, const QJsonObject &st, const QString &where, AnalysisStep &step)
{
    for (const QString &key : st.keys())
        if (!QStringList{"name", "kind", "output", "modes", "openings"}.contains(key))
            fault(where + "." + key, "an acoustic resonance step has none");
    step.modes = 10;
    if (st.contains("modes")) {
        const std::optional<int> n = wholeNumber(st["modes"], 1);
        if (!n)
            fault(where + ".modes", st["modes"].toVariant().toString() + "; an acoustic resonance step finds 1 or more modes, a whole number");
        step.modes = *n;
    }
    std::map<int, QString> taken;  // face -> the group that opens it
    const QJsonArray list = st["openings"].toArray();
    for (int k = 0; k < list.size(); ++k) {
        const QString at = where + QString(".openings[%1]").arg(k);
        const QString name = only(list[k], at, {"group"})["group"].toString();
        needGroup(s, name, at);
        if (s.group(name)->faces.empty())
            fault(at, QString("an opening is a group of faces; group \"%1\" has none").arg(name));
        for (int f : s.group(name)->faces)
            if (const auto [had, fresh] = taken.emplace(f, name); !fresh)
                fault(at, QString("face %1 is in \"%2\" and in \"%3\"; it is one opening's").arg(f).arg(had->second, name));
        step.open << name;
    }
    for (const QJsonValue &v : st["output"].toArray())
        step.output << v.toString();
}

// A step of piezoelectric ceramic (study spec 4.20): its electrodes, which way it is
// poled, and for one that is still, what presses it.
void readPiezo(const Setup &s, const QJsonObject &st, const QString &where, AnalysisStep &step)
{
    const bool rings = step.kind == kPiezoResonance;
    const QString a = "a " + step.kind + " step";
    for (const QString &key : st.keys())
        if (!QStringList{"name", "kind", "output", "potentials", "poling", rings ? "modes" : "loads"}.contains(key))
            fault(where + "." + key, key == "supports" ? a + " has none of its own; give them in \"supports\""
                                     : key == "loads"  ? a + " takes none; what a part rings at goes by no load"
                                                       : a + " has none");
    if (rings) {
        step.modes = 10;
        if (st.contains("modes")) {
            const std::optional<int> n = wholeNumber(st["modes"], 1);
            if (!n)
                fault(where + ".modes", st["modes"].toVariant().toString() + "; " + a + " finds 1 or more modes, a whole number");
            step.modes = *n;
        }
    }
    std::map<int, QString> taken;  // face -> the electrode it is
    const QJsonArray potentials = st["potentials"].toArray();
    for (int k = 0; k < potentials.size(); ++k) {
        const QString at = where + QString(".potentials[%1]").arg(k);
        const QJsonObject o = only(potentials[k], at, {"group", "potential", "unconnected"});
        Potential p;
        p.group = o["group"].toString();
        needGroup(s, p.group, at);
        if (s.group(p.group)->faces.empty())
            fault(at, QString("an electrode is a group of faces; group \"%1\" has none").arg(p.group));
        p.unconnected = flag(o, "unconnected", at);
        if (p.unconnected && o.contains("potential"))
            fault(at, "unconnected and at a potential; it is one of them");
        if (!p.unconnected && (!o["potential"].isDouble() || !std::isfinite(o["potential"].toDouble())))
            fault(at + ".potential", "not a number, in volts; or \"unconnected\": true");
        p.volts = o["potential"].toDouble();
        if (rings && p.volts != 0)
            fault(at + ".potential", QString("%1 V; what a part rings at goes by no voltage: 0 where the electrodes are joined, or \"unconnected\": true").arg(p.volts));
        for (int f : s.group(p.group)->faces)
            if (const auto [had, fresh] = taken.emplace(f, p.group); !fresh)
                fault(at, QString("face %1 is in \"%2\" and in \"%3\"; it is one electrode's").arg(f).arg(had->second, p.group));
        step.potentials.push_back(p);
    }
    std::map<int, QString> poled;  // solid -> the group that poles it
    const QJsonArray poling = st["poling"].toArray();
    for (int k = 0; k < poling.size(); ++k) {
        const QString at = where + QString(".poling[%1]").arg(k);
        const QJsonObject o = only(poling[k], at, {"group", "along", "direction"});
        Poling p;
        p.group = o["group"].toString();
        needGroup(s, p.group, at);
        if (s.group(p.group)->solids.empty())
            fault(at, QString("solids are poled; group \"%1\" has none").arg(p.group));
        for (int solid : s.group(p.group)->solids)
            if (const auto [had, fresh] = poled.emplace(solid, p.group); !fresh)
                fault(at, QString("solid %1 is poled in \"%2\" already").arg(solid).arg(had->second));
        const Movement m = movement(o["along"], at + ".along");
        p.along = {m.x.value_or(0), m.y.value_or(0), m.z.value_or(0)};
        if (p.along == std::array<double, 3>{})
            fault(at + ".along", "which way it is poled, {\"z\": 1}");
        if (o.contains("direction")) {
            Load as;  // checked against its numbers as a force's is
            as.kind = Load::Kind::Force;
            as.vector = m;
            p.direction = direction(as, o["direction"], at);
        }
        step.poling.push_back(p);
    }
    const QJsonArray loads = st["loads"].toArray();
    for (int k = 0; k < loads.size(); ++k) {
        const QString at = where + QString(".loads[%1]").arg(k);
        const QJsonObject l = only(loads[k], at, {"group", "force", "pressure", "direction"});
        Load load;
        load.group = l["group"].toString();
        needGroup(s, load.group, at);
        if (s.group(load.group)->faces.empty())
            fault(at, QString("a load is on a group of faces; group \"%1\" has none").arg(load.group));
        if (l.contains("force") == l.contains("pressure"))
            fault(at, a + "'s load is a force or a pressure");
        if (l.contains("force")) {
            load.kind = Load::Kind::Force;
            load.vector = movement(l["force"], at + ".force");
            if (l.contains("direction"))
                load.direction = direction(load, l["direction"], at);
        } else {
            load.kind = Load::Kind::Pressure;
            load.pressure = plain(l["pressure"], at + ".pressure");
            if (l.contains("direction"))
                fault(at + ".direction", "a pressure has none; it is square to its faces");
        }
        step.loads.push_back(load);
    }
    for (const QJsonValue &v : st["output"].toArray())
        step.output << v.toString();
}

Setup read(const QJsonObject &o)
{
    Setup s;
    only(o, "", {"format", "version", "written by", "geometry", "units", "groups", "materials", "assign", "orientations", "mapped", "supports",
                 "steps", "contact", "quick look"});
    if (o.contains("quick look") && o["quick look"].toString().isEmpty())
        fault("quick look", "words saying how the study was made coarse");
    s.quickLook = o["quick look"].toString();
    for (const char *key : {"groups", "materials", "assign", "orientations", "mapped"})
        if (o.contains(key) && !o[key].isObject())
            fault(key, "not an object, by name");
    if (!o.contains("units"))
        fault("units", "missing; mm-N-s or m-N-s");
    const QString units = o["units"].toString();
    if (units == "mm-N-s")
        s.units = Units::MillimetreNewtonSecond;
    else if (units == "m-N-s")
        s.units = Units::MetreNewtonSecond;
    else
        fault("units", QString("\"%1\" is not one of mm-N-s, m-N-s").arg(units));

    const QJsonObject groups = o["groups"].toObject();
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        const QString where = "groups." + it.key();
        nameable(it.key(), "groups");
        const QJsonObject g = only(it.value(), where, {"faces", "solids", "signatures"});
        Group group{it.key(), numbers(g["faces"], where, "face"), numbers(g["solids"], where, "solid"), {}};
        if (group.faces.empty() && group.solids.empty())
            fault(where, "names no faces or solids");
        if (g.contains("signatures"))
            group.signatures = signatures(g["signatures"], group, where + ".signatures");
        s.groups.push_back(group);
    }

    // Names a solver would take for one (nameKey), and names the mesh's
    // and the deck's own sets and interactions already have.
    auto oneName = [](const QString &section, const QStringList &names) {
        std::map<QString, QString> seen;  // key -> name
        for (const QString &name : names) {
            const auto [at, fresh] = seen.emplace(nameKey(name), name);
            if (!fresh)
                fault(section, QString("\"%1\" and \"%2\" are one name to a solver, which tells names apart by "
                                       "letters, digits, - and . only, not by case; name one otherwise")
                                   .arg(std::min(at->second, name), std::max(at->second, name)));
        }
    };
    {
        QStringList names;
        for (const Group &g : s.groups)
            names << g.name;
        oneName("groups", names);
        static const QRegularExpression own("^(FACE|SOLID)([0-9]+)$");
        for (const Group &g : s.groups) {
            const QString key = nameKey(g.name);
            const QRegularExpressionMatch m = own.match(key);
            const QString whose = m.hasMatch() ? QString("for %1 %2").arg(m.captured(1).toLower(), m.captured(2))
                                  : key == "NALL" ? QString("of every node")
                                  : key == "EALL" ? QString("of every element")
                                                  : QString();
            if (!whose.isEmpty())
                fault("groups." + g.name,
                      QString("the mesh's own set %1 has this name; name the group otherwise").arg(whose));
        }
    }

    const QJsonObject materials = o["materials"].toObject();
    for (auto it = materials.begin(); it != materials.end(); ++it) {
        const QString where = "materials." + it.key();
        nameable(it.key(), "materials");
        const QJsonObject m =
            only(it.value(), where, {"card", "plastic", "values", "source", "hyperfoam", "fitted to", "johnson cook",
                                     "tearing", "parents", "library", "ceramic", "by density", "limits", "shrinkage", "swelling", "law"});
        for (const char *key : {"card", "plastic"})
            if (m.contains(key) && !m[key].isString())
                fault(where + "." + key, "the name of a file in the study");
        if (m.contains("values") && !m["values"].isObject())
            fault(where + ".values", "not an object of values, by name");
        Material material{it.key(), m["card"].toString(), m["plastic"].toString(), {}};
        const QJsonObject values = m["values"].toObject();
        for (auto v = values.begin(); v != values.end(); ++v) {
            // Only what a material takes: a key misspelt was passed over,
            // and a card's value used in its place (review 2026-11-28).
            if (!QStringList{"YoungsModulus", "PoissonRatio", "Density", "KinematicViscosity", "ThermalConductivity",
                             "ThermalExpansionCoefficient", "SpecificHeat", "RelativePermittivity", "ElectricalConductivity", "SpeedOfSound", "RelativePermeability"}
                     .contains(v.key())
                && !valuesByDirection().contains(v.key()))
                fault(where + ".values." + v.key(),
                      "not one of YoungsModulus, PoissonRatio, Density, KinematicViscosity, ThermalConductivity, "
                      "ThermalExpansionCoefficient, SpecificHeat, RelativePermittivity, ElectricalConductivity, SpeedOfSound, RelativePermeability, "
                      "or, by direction, " + valuesByDirection().join(", "));
            if (v.value().isArray()) {
                const QString here = where + ".values." + v.key();
                if (!valuesByTemperature().contains(v.key()))
                    fault(here, "not a number; by temperature go " + valuesByTemperature().join(", "));
                std::vector<std::array<double, 2>> table;
                for (const QJsonValue &row : v.value().toArray()) {
                    const QJsonArray pair = row.toArray();
                    if (pair.size() != 2 || !pair[0].isDouble() || !pair[1].isDouble())
                        fault(here, "rows of a temperature in kelvin and the value there");
                    const double t = pair[0].toDouble(), value = pair[1].toDouble();
                    if (!(t > 0) || (!table.empty() && !(t > table.back()[0])))
                        fault(here, QString("the temperatures are in kelvin, each above the one before; %1 is not").arg(t));
                    if (v.key() != "ThermalExpansionCoefficient" && !(value > 0))
                        fault(here, QString("%1 at %2 K; it is above 0").arg(value).arg(t));
                    table.push_back({t, value});
                }
                if (table.size() < 2)
                    fault(here, "a table has two rows or more");
                material.values[v.key()] = valueAt(table, 293.15);
                material.byTemperature[v.key()] = table;
                continue;
            }
            if (!v.value().isDouble())
                fault(where + ".values." + v.key(), "not a number");
            if (v.key() == "KinematicViscosity" && !(v.value().toDouble() > 0))
                fault(where + ".values." + v.key(),
                      QString::number(v.value().toDouble()) + "; a viscosity is above 0");
            if (const double nu = v.value().toDouble(); v.key() == "PoissonRatio" && !(nu > -1 && nu < 0.5))
                fault(where + ".values." + v.key(),
                      QString("%1; a Poisson's ratio lies above -1 and below 0.5").arg(nu));
            if ((v.key() == "Density" || v.key() == "ThermalConductivity" || v.key() == "SpecificHeat" || v.key() == "ElectricalConductivity" || v.key() == "SpeedOfSound" || v.key() == "RelativePermeability")
                && !(v.value().toDouble() > 0))
                fault(where + ".values." + v.key(), QString::number(v.value().toDouble()) + "; it is above 0");
            if (v.key() == "RelativePermittivity" && !(v.value().toDouble() >= 1))
                fault(where + ".values." + v.key(),
                      QString::number(v.value().toDouble()) + "; a relative permittivity is 1 (empty space) or above");
            if (v.key() == "YoungsModulus" && !(v.value().toDouble() > 0))
                fault(where + ".values." + v.key(),
                      QString::number(v.value().toDouble()) + "; a Young's modulus is above 0");
            material.values[v.key()] = v.value().toDouble();
        }
        if (byDirection(material)) {
            for (const char *key : {"YoungsModulus", "PoissonRatio"})
                if (material.values.count(key))
                    fault(where + ".values." + key, "and a stiffness by direction (" + valuesByDirection().filter(QString(key).left(5)).first()
                                                        + " and the rest); it is the same all ways round, or not");
            if (!material.plastic.isEmpty())
                fault(where, "its stiffness goes by direction, and a plastic curve is one metal's, the same all ways round");
            for (const char *key : {"hyperfoam", "johnson cook"})
                if (m.contains(key))
                    fault(where + "." + key, "beside a stiffness by direction; a material has one of them");
            // Those given are held against each other here; with a card's, when solved.
            QString why;
            if (std::all_of(valuesByDirection().begin(), valuesByDirection().end(), [&](const QString &k) { return material.values.count(k) > 0; })
                && !nineValues(material, &why))
                fault(where + ".values", why);
        }
        // Where the values came from, in a job's resolved set-up.
        const QJsonObject source = m["source"].toObject();
        for (auto v = source.begin(); v != source.end(); ++v)
            material.source[v.key()] = v.value().toString();
        if (m.contains("hyperfoam"))
            material.hyperfoam = foamTerms(m, where);
        if (m.contains("fitted to")) {
            const QJsonObject o = m["fitted to"].toObject();
            if (material.hyperfoam.empty())
                fault(where + ".fitted to", "only a hyperfoam's terms are fitted to a curve");
            material.fittedTo = o["file"].toString();
            material.fittedHow = o["how"].toString();
            for (const auto &[key, to] : {std::pair{"pressed by", &material.testPressed}, std::pair{"pulled by", &material.testPulled}}) {
                *to = o[key].toDouble(0);
                if ((o.contains(key) && !o[key].isDouble()) || !(*to >= 0) || (to == &material.testPressed && *to >= 1))
                    fault(where + ".fitted to." + key, "how far the test went, a part of 1 from 0");
            }
            if (material.fittedTo.isEmpty())
                fault(where + ".fitted to", "no file: {\"file\": \"inputs/foam.csv\", \"how\": \"2 terms, within 1 %\"}");
        }
        if (m.contains("johnson cook")) {
            const QString at = where + ".johnson cook";
            const QJsonObject o = m["johnson cook"].toObject();
            for (const QString &key : o.keys())
                if (!QStringList{"A", "B", "n", "C", "reference rate"}.contains(key))
                    fault(at + "." + key, "not one of A, B, n, C, reference rate");
            auto value = [&](const char *key, bool above, std::optional<double> without = {}) {
                if (!o.contains(key) && without)
                    return *without;
                const double v = o[key].toDouble(-1);
                if (!(above ? v > 0 : v >= 0) || !std::isfinite(v))
                    fault(at + "." + key, above ? "a number above 0" : "a number, 0 or above");
                return v;
            };
            material.strike = StrikeLaw{value("A", true), value("B", false), value("n", true), value("C", false), value("reference rate", true, 1.0)};
            if (!material.plastic.isEmpty())
                fault(at, "and a plastic curve; a material yields by one of them");
            if (!material.hyperfoam.empty())
                fault(at, "a hyperfoam does not yield");
        }
        if (m.contains("tearing")) {
            const QString at = where + ".tearing";
            const QJsonObject o = m["tearing"].toObject();
            for (const QString &key : o.keys())
                if (!QStringList{"D1", "D2", "D3", "D4", "reference rate"}.contains(key))
                    fault(at + "." + key, "not one of D1, D2, D3, D4, reference rate");
            auto value = [&](const char *key, std::optional<double> without) {
                if (!o.contains(key) && without)
                    return *without;
                if (!o[key].isDouble() || !std::isfinite(o[key].toDouble()))
                    fault(at + "." + key, "a number");
                return o[key].toDouble();
            };
            const TearLaw law{value("D1", {}), value("D2", {}), value("D3", 0.0), value("D4", 0.0),
                              value("reference rate", material.strike ? material.strike->rate : 1.0)};
            if (law.d4 < 0)
                fault(at + ".D4", "0 or above");
            if (!(law.rate > 0))
                fault(at + ".reference rate", "above 0");
            if (!(strainAtTearing(law, 1 / 3.0) > 0))
                fault(at, QString("pulled, it would tear at a plastic strain of %1; that is above 0 (D1 + D2 exp(D3 / 3))").arg(strainAtTearing(law, 1 / 3.0)));
            if (material.plastic.isEmpty() && !material.strike)
                fault(at, "a metal tears where it has yielded far enough: it needs a plastic curve or Johnson-Cook's law as well");
            material.tears = law;
        }
        if (m.contains("ceramic")) {
            material.ceramic = m["ceramic"].toString();
            if (!ceramic(material.ceramic)) {
                QStringList known;
                for (const Ceramic &c : ceramics())
                    known << c.name;
                fault(where + ".ceramic", QString("\"%1\" is not one of %2").arg(material.ceramic, known.join(", ")));
            }
            for (const char *key : {"card", "plastic", "hyperfoam", "johnson cook", "tearing"})
                if (m.contains(key))
                    fault(where + "." + key, "a ceramic's numbers are all its own; take this out, or \"ceramic\"");
            if (!values.isEmpty())
                fault(where + ".values", "a ceramic's numbers are all its own; take these out, or \"ceramic\"");
        }
        // Stiffness against density (spec 4.3, "By density").
        if (m.contains("by density")) {
            const QString at = where + ".by density";
            const QStringList stiffness = QStringList{"YoungsModulus", "PoissonRatio"} + valuesByDirection();
            const QJsonObject tables = only(m["by density"], at, stiffness);
            for (auto t = tables.begin(); t != tables.end(); ++t) {
                const QString here = at + "." + t.key();
                std::vector<std::array<double, 2>> table;
                for (const QJsonValue &row : t.value().toArray()) {
                    const QJsonArray pair = row.toArray();
                    if (pair.size() != 2 || !pair[0].isDouble() || !pair[1].isDouble())
                        fault(here, "rows of a density and the value there, in the study's units: [[3e-10, 700], [4e-10, 1200]]");
                    const double density = pair[0].toDouble(), value = pair[1].toDouble();
                    if (!(density > 0) || (!table.empty() && !(density > table.back()[0])))
                        fault(here, QString("the densities are above 0, each above the one before; %1 is not").arg(density));
                    if (!t.key().startsWith("PoissonRatio") && !(value > 0))
                        fault(here, QString("%1 at %2; it is above 0").arg(value).arg(density));
                    if (t.key() == "PoissonRatio" && !(value > -1 && value < 0.5))
                        fault(here, QString("%1; a Poisson's ratio lies above -1 and below 0.5").arg(value));
                    table.push_back({density, value});
                }
                if (table.size() < 2)
                    fault(here, "a table has two rows or more");
                material.byDensity[t.key()] = table;
            }
            for (const char *key : {"plastic", "hyperfoam", "johnson cook", "tearing", "ceramic"})
                if (m.contains(key))
                    fault(at, QString("beside \"%1\"; only a linear stiffness goes by density").arg(key));
        }
        // What it takes along its own axes (spec 4.3, "Limits").
        if (m.contains("limits")) {
            const QString at = where + ".limits";
            const QJsonObject limits = only(m["limits"], at, {"X", "Y", "Z", "XY", "XZ", "YZ"});
            auto take = [&](const QString &here, const QString &key, const QJsonValue &v) {
                if (!v.isDouble() || !(v.toDouble() > 0))
                    fault(here, "a stress above 0, in the study's units; a compression too is given without a sign");
                material.limits[key] = v.toDouble();
            };
            for (auto l = limits.begin(); l != limits.end(); ++l) {
                const QString here = at + "." + l.key();
                if (l.key().size() == 2) {
                    take(here, limitKey(l.key(), false), l.value());
                    continue;
                }
                const QJsonObject both = only(l.value(), here, {"tension", "compression"});
                for (auto b = both.begin(); b != both.end(); ++b)
                    take(here + "." + b.key(), limitKey(l.key(), b.key() == "compression"), b.value());
            }
        }
        // Stress it has before any load (spec 4.3, "Shrinkage").
        if (m.contains("shrinkage")) {
            const QString at = where + ".shrinkage";
            const QJsonObject given = only(m["shrinkage"], at, {"X", "Y", "Z"});
            std::array<double, 3> by{};
            for (auto g = given.begin(); g != given.end(); ++g) {
                if (!g.value().isDouble() || !(std::abs(g.value().toDouble()) < 0.5))
                    fault(at + "." + g.key(), "a part of its length, below a half: 0.01 is 1 % shorter, -0.01 is 1 % longer");
                by[size_t(g.key()[0].unicode() - 'X')] = g.value().toDouble();
            }
            if (by == std::array<double, 3>{})
                fault(at, "how much shorter it would be along its X, Y or Z, one or more of them");
            if (m.contains("ceramic"))
                fault(at, "beside \"ceramic\"; a ceramic's step takes none");
            material.shrinkage = by;
        }
        // Water drawn in by fixed charges (spec 4.3, "Swelling").
        if (m.contains("swelling")) {
            const QString at = where + ".swelling";
            const QJsonObject given = only(m["swelling"], at, {"fixed charge", "water", "bath", "temperature"});
            Swelling s;
            auto number = [&](const char *key, double *into, double above, double below, const char *what) {
                const QJsonValue v = given[key];
                if (!v.isDouble() || !(v.toDouble() > above) || !(v.toDouble() < below))
                    fault(at + "." + key, what);
                *into = v.toDouble();
            };
            number("fixed charge", &s.charge, 0, 1e5, "mol/m3 (mmol per liter) of the water in it, above 0: some 50 to 300 in cartilage");
            number("water", &s.water, 0, 1, "the water's share of its volume before it swells, between 0 and 1");
            number("bath", &s.bath, 0, 1e5, "the osmolarity around it, mol/m3 (mmol per liter) with both ions counted, above 0: 300 in the body");
            if (given.contains("temperature"))
                number("temperature", &s.temperature, 0, 1e4, "in kelvin, above 0");
            if (m.contains("ceramic") || m.contains("shrinkage"))
                fault(at, m.contains("ceramic") ? "beside \"ceramic\"; a ceramic takes no water" : "beside \"shrinkage\"; a material has the one or the other");
            material.swelling = s;
        }
        if (m.contains("law")) {
            if (m["law"] != QJsonValue("neo-Hookean"))
                fault(where + ".law", "\"neo-Hookean\", or left out for a straight line from stress to strain");
            for (const char *other : {"hyperfoam", "ceramic", "plastic", "johnson cook"})
                if (m.contains(other))
                    fault(where + ".law", QString("beside \"%1\"; a material has the one or the other").arg(other));
            material.neoHookean = true;
        }
        // The cards the card inherits from (spec 4.3).
        if (m.contains("parents")) {
            if (!m["parents"].isArray() || material.card.isEmpty())
                fault(where + ".parents", "a list of the cards that \"card\" inherits from");
            for (const QJsonValue &p : m["parents"].toArray()) {
                if (p.toString().isEmpty())
                    fault(where + ".parents", "a list of card files");
                material.parents << p.toString();
            }
        }
        // The library card the study's copy came from (spec 4.3).
        if (m.contains("library")) {
            material.library = m["library"].toString();
            if (material.card.isEmpty())
                fault(where + ".library", "a link to a library card needs the study's copy of it (\"card\")");
            else if (material.library.section(':', 0, 0).isEmpty() || material.library.section(':', 1).isEmpty())
                fault(where + ".library", QString("\"%1\" is not <library>:<card>").arg(material.library));
        }
        s.materials.push_back(material);
    }
    {
        QStringList names;
        for (const Material &m : s.materials)
            names << m.name;
        oneName("materials", names);
        static const QRegularExpression interaction("^CONTACT[0-9]+$");
        for (const Material &m : s.materials)
            if (interaction.match(nameKey(m.name)).hasMatch())
                fault("materials." + m.name,
                      "a contact pair's interaction has this name in a deck; name the material otherwise");
    }

    const QJsonObject assign = o["assign"].toObject();
    std::map<int, QString> solidOwner;
    for (auto it = assign.begin(); it != assign.end(); ++it) {
        const Group *g = s.group(it.key());
        if (!g)
            fault("assign", QString("no group \"%1\"").arg(it.key()));
        if (g->solids.empty())
            fault("assign", QString("group \"%1\" holds no solids").arg(it.key()));
        const QString material = it.value().toString();
        if (!s.material(material))
            fault("assign", QString("no material \"%1\"").arg(material));
        for (int solid : g->solids) {
            const auto [at, fresh] = solidOwner.emplace(solid, it.key());
            if (!fresh)
                fault("assign", QString("solid %1 is in \"%2\" and \"%3\", both given a material")
                                    .arg(solid)
                                    .arg(std::min(at->second, it.key()), std::max(at->second, it.key())));
        }
        s.assign[it.key()] = material;
    }
    // How a material is turned in a part, where somebody says so.
    const QJsonObject turned = o["orientations"].toObject();
    for (auto it = turned.begin(); it != turned.end(); ++it) {
        const QString at = "orientations." + it.key();
        const Group *g = s.group(it.key());
        if (!g)
            fault("orientations", QString("no group \"%1\"").arg(it.key()));
        if (g->solids.empty())
            fault("orientations", QString("group \"%1\" holds no solids").arg(it.key()));
        const QJsonObject d = only(it.value(), at, {"X", "Y", "center"});
        auto vector = [&](const char *key) {
            const Movement m = movement(d[key], at + "." + key);
            return std::array<double, 3>{m.x.value_or(0), m.y.value_or(0), m.z.value_or(0)};
        };
        auto pointing = [&](const char *key) {
            const std::array<double, 3> v = vector(key);
            if (v == std::array<double, 3>{})
                fault(at + "." + key, "0 long; it points somewhere, {\"x\": 1}");
            return v;
        };
        if (d.contains("Y") && d.contains("center"))
            fault(at, "\"Y\", which way the material's Y points, or \"center\", a point on the line it points out from; not both");
        // What is not said goes along the model's axis most square to what is.
        std::optional<Orientation> now;
        if (d.contains("X"))
            now = turnedX(now, pointing("X"));
        if (d.contains("Y")) {
            const std::array<double, 3> y = pointing("Y");
            if (now && !orientationAxes({now->x, y, {}}, {}))
                fault(at + ".Y", "the same way as X; it is made square to it, and cannot be");
            now = turnedY(now, y);
        }
        Orientation one = now.value_or(Orientation{});
        if (d.contains("center"))
            one.center = vector("center");
        s.orientations[it.key()] = one;
    }
    // Values place by place, from a file.
    const QJsonObject files = o["mapped"].toObject();
    for (auto it = files.begin(); it != files.end(); ++it) {
        const QString at = "mapped." + it.key();
        const Group *g = s.group(it.key());
        if (!g)
            fault("mapped", QString("no group \"%1\"").arg(it.key()));
        if (g->solids.empty())
            fault("mapped", QString("group \"%1\" holds no solids").arg(it.key()));
        const QJsonObject d = only(it.value(), at, {"file", "length", "X", "Y", "density", "density unit", "notes"});
        auto names = [&](const char *key) {  // one array of three numbers, or three of one
            QStringList out;
            if (d[key].isArray())
                for (const QJsonValue &v : d[key].toArray())
                    out << v.toString();
            else if (d.contains(key))
                out << d[key].toString();
            if (d.contains(key) && ((out.size() != 1 && out.size() != 3) || out.contains(QString())))
                fault(at + "." + key, "the file's name for the direction, or its three names for the direction's x, y and z");
            return out;
        };
        for (const char *key : {"file", "length", "density", "density unit"})
            if (d.contains(key) && d[key].toString().isEmpty())
                fault(at + "." + key, "a word or a name, in quotes");
        Mapped one{d["file"].toString(), d["length"].toString(), names("X"), names("Y"), d["density"].toString(), d["density unit"].toString(), {}};
        for (const QJsonValue &note : d["notes"].toArray())
            one.notes << note.toString();
        if (one.file.isEmpty())
            fault(at + ".file", "not given: a .vti or .vtu file in the study");
        if (metresIn(one.length) == 0)
            fault(at + ".length", "what the file's lengths are in: mm, m or um. The file does not say");
        if (one.density.isEmpty() != one.densityUnit.isEmpty() || (!one.density.isEmpty() && kilogramsPerCubicMetreIn(one.densityUnit) == 0))
            fault(at + ".density", "the file's name for it, with \"density unit\": kg/m^3, g/cm^3 or t/mm^3");
        if (one.x.isEmpty() && one.y.isEmpty() && one.density.isEmpty())
            fault(at, "nothing is taken from the file: name what it calls \"X\", \"Y\" or \"density\"");
        s.mapped[it.key()] = one;
    }

    for (const char *key : {"supports", "steps"})
        if (o.contains(key) && !o[key].isArray())
            fault(key, "not a list");
    const QJsonArray supports = o["supports"].toArray();
    for (int i = 0; i < supports.size(); ++i)
        s.supports.push_back(support(s, supports[i], QString("supports[%1]").arg(i)));

    const QJsonArray steps = o["steps"].toArray();
    if (steps.isEmpty())
        fault("steps", "none; a study needs at least one");
    for (int i = 0; i < steps.size(); ++i) {
        const QString where = QString("steps[%1]").arg(i);
        const QJsonObject st = steps[i].toObject();
        // A word misread is a load lost: "load" for "loads", or one load not
        // in a list (review 2026-12-23).
        static const QStringList words{"name", "kind", "supports", "loads", "output", "raw", "replace", "increments",
                                       "nonlinear geometry", "modes", "preload", "start temperature", "inlets", "outlets",
                                       "symmetry", "iterations", "turbulence", "over time", "from", "to", "damping", "damping by mode", "points", "moving", "potentials", "openings", "poling", "start"};
        for (const QString &key : st.keys())
            if (!words.contains(key))
                fault(where + "." + key, "not a word of a step's; those are " + words.join(", "));
        for (const char *key : {"supports", "loads", "output", "raw", "inlets", "outlets", "symmetry", "moving", "potentials", "openings", "poling"})
            if (st.contains(key) && !st[key].isArray())
                fault(where + "." + key, "not a list");
        AnalysisStep step;
        step.name = st["name"].toString(QString("Step %1").arg(i + 1));
        nameable(step.name, where + ".name");
        for (const char *key : {"replace", "nonlinear geometry", "preload"})
            flag(st, key, where);
        if (st.contains("kind") && !st["kind"].isString())
            fault(where + ".kind", "not a word");
        step.kind = st["kind"].toString("static");
        if (step.kind != "static" && step.kind != "buckle" && step.kind != "frequency" && step.kind != "flow"
            && step.kind != kFrequencyResponse && step.kind != kResponseOverTime && step.kind != kImpact && !byOpenCfs(step) && !isHeat(step))
            fault(where, QString("kind \"%1\" is not written yet; static, buckle, frequency, frequency response, response over time, impact, flow, heat, "
                                 "thermal stress, electric field, electric current, magnetic field, acoustic resonance, piezoelectric and piezoelectric resonance are")
                             .arg(step.kind));
        const bool heat = step.kind == "heat", thermal = step.kind == "thermal stress";
        // Checked alone only: what a heat step leaves behind for a step
        // after it, or takes from one before, is not.
        if (i > 0 && (heat || thermal || isHeat(s.steps.front())))
            fault(where, QString("a %1 step is the only step of its set-up")
                             .arg(heat || thermal ? step.kind : s.steps.front().kind));
        const bool response = step.kind == kFrequencyResponse, swings = step.kind == kResponseOverTime, impact = step.kind == kImpact;
        if (i > 0 && (impact || s.steps.front().kind == kImpact))
            fault(where, "an impact step is the only step of its set-up");
        if (!impact && !swings && st.contains("moving"))
            fault(where + ".moving", "only an impact step or a response over time has parts that move as it starts");
        if (impact) {
            // ccx's *DYNAMIC, EXPLICIT (2.23, checked): it finds its own time step.
            for (const char *key : {"increments", "nonlinear geometry", "replace"})
                if (st.contains(key))
                    fault(where + "." + key, "an impact step has none: large movements are always on, and the solver finds its own steps in time");
            if (!st.contains("over time"))
                fault(where + ".over time", "not given: how long to follow it, {\"duration\": 0.0002}, in seconds");
            if (st["over time"].toObject().contains("time step"))
                fault(where + ".over time.time step", "an impact step has none: the solver finds it, from the smallest element and the contact");
            QJsonObject timed = st, over = st["over time"].toObject();
            if (over["duration"].isDouble())
                over["time step"] = over["duration"].toDouble() / 40;  // forty times kept, if not said
            timed["over time"] = over;
            const double every = over["keep every"].toDouble();
            step.overTime = readOverTime(timed, where + ".over time", step.kind);
            step.overTime->timeStep = 0;
            step.overTime->keepEvery = every > 0 ? every : step.overTime->duration / 40;
            if (step.overTime->duration / step.overTime->keepEvery > 1000.5)
                fault(where + ".over time.keep every", "more than 1000 times to keep; keep fewer");
            if (!st["supports"].toArray().isEmpty())
                fault(where + ".supports", "an impact step has none of its own; give them in \"supports\"");
        }
        {
            std::map<int, QString> taken;
            for (const QJsonValue &v : st["moving"].toArray()) {
                const QString at = where + QString(".moving[%1]").arg(step.moving.size());
                const QJsonObject o = v.toObject();
                for (const QString &key : o.keys())
                    if (key != "group" && key != "velocity")
                        fault(at + "." + key, "not a word of a moving part's; those are group and velocity");
                const QString name = o["group"].toString();
                needGroup(s, name, at);
                if (s.group(name)->solids.empty())
                    fault(at, QString("solids move; group \"%1\" has none").arg(name));
                if (!o["velocity"].isObject())
                    fault(at + ".velocity", "how fast, in lengths per second: {\"x\": -1000}");
                const Movement m = movement(o["velocity"], at + ".velocity");
                const Moving part{name, {m.x.value_or(0), m.y.value_or(0), m.z.value_or(0)}};
                if (part.velocity == std::array<double, 3>{})
                    fault(at + ".velocity", "0: it does not move; leave it out");
                for (int solid : s.group(name)->solids)
                    if (const auto [had, fresh] = taken.emplace(solid, name); !fresh)
                        fault(at, QString("solid %1 moves in \"%2\" already").arg(solid).arg(had->second));
                step.moving.push_back(part);
            }
        }
        if (i > 0 && ofModes(s.steps.back()))
            fault(where, QString("a %1 step is the last step").arg(s.steps.back().kind));
        // About the part as the static steps before it leave it (4.12), never beside them.
        if (i > 0 && ofModes(step) && !st["preload"].toBool())
            fault(where, QString("a %1 step after others is about the part as their loads leave it: give it \"preload\": true").arg(step.kind));
        for (const char *key : {"from", "to", "points"})
            if (!response && st.contains(key) && (step.kind != "frequency" || QString(key) == "points"))
                fault(where + "." + key, QString(key) == "points" ? "only a frequency response step has it"
                                                                  : "only a frequency or a frequency response step has it");
        if (!response && !swings && st.contains("damping"))
            fault(where + ".damping", "only a frequency response or a response over time has it");
        if ((response || swings) && st["damping"].isObject()) {
            const QJsonObject law = st["damping"].toObject();
            for (const QString &key : law.keys())
                if (key != "mass" && key != "stiffness")
                    fault(where + ".damping." + key, "not one of mass (1/s), stiffness (s)");
            const double a = law["mass"].toDouble(law.contains("mass") ? -1 : 0), b = law["stiffness"].toDouble(law.contains("stiffness") ? -1 : 0);
            if (!(a >= 0) || !(b >= 0) || a + b == 0)
                fault(where + ".damping", "by the mass, 1/s, and the stiffness, s, neither below 0 nor both 0: {\"mass\": 20, \"stiffness\": 1e-5}");
            step.dampingLaw = DampingLaw{a, b};
            if (st.contains("damping by mode"))
                fault(where + ".damping by mode", "the step is damped by its mass and stiffness, which say it for every mode");
        }
        if (swings) {
            // ccx's *MODAL DYNAMIC on the part's modes (2.23, checked).
            if (!st.contains("over time"))
                fault(where + ".over time", "not given: {\"duration\": 0.1, \"time step\": 0.0001}, in seconds");
            step.overTime = readOverTime(st, where + ".over time", step.kind);
            const double z = step.dampingLaw ? 0 : st["damping"].toDouble(-1);
            if (!(z >= 0 && z < 1))
                fault(where + ".damping", "a share of critical damping, from 0 (none: it swings on) to below 1 (2 % is 0.02)");
            step.damping = z;
            step.modes = 20;
        }
        if (swings)
            for (const char *key : {"increments", "nonlinear geometry", "replace"})
                if (st.contains(key))
                    fault(where + "." + key, "a response over time has none; it is linear, from the part at rest");
        if (response) {
            // ccx's *STEADY STATE DYNAMICS on the part's modes (2.23, checked).
            auto number = [&](const char *key) {
                if (!st[key].isDouble() || !std::isfinite(st[key].toDouble()) || st[key].toDouble() <= 0)
                    fault(where + "." + key, QString(key) == "damping"
                                                 ? "a share of critical damping above 0 and below 1; without any, the part swings "
                                                   "without end at its natural frequencies"
                                                 : "not a frequency above 0, in Hz");
                return st[key].toDouble();
            };
            step.response = ResponseRange{number("from"), number("to"), step.dampingLaw ? 0 : number("damping")};
            if (!(step.response->to > step.response->from))
                fault(where + ".to", QString("%1 Hz is not above the %2 Hz it starts from").arg(step.response->to).arg(step.response->from));
            if (!(step.response->damping < 1))
                fault(where + ".damping", QString("%1; it is a share of critical damping, below 1 (2 % is 0.02)").arg(step.response->damping));
            if (st.contains("points")) {
                const std::optional<int> n = wholeNumber(st["points"], 3);
                if (!n || *n > 1000)
                    fault(where + ".points", "a whole number from 3 to 1000: the frequencies from one natural frequency to the next, both counted");
                step.response->points = *n;
            }
            step.modes = 20;
            for (const char *key : {"increments", "nonlinear geometry", "replace"})
                if (st.contains(key))
                    fault(where + "." + key, "a frequency response step has none; it is linear, about the part at rest");
        }
        if (st.contains("start temperature")) {
            if (!heat && !thermal)
                fault(where + ".start temperature", "only a heat or a thermal stress step has one");
            step.startTemperature = kelvins(st["start temperature"], where + ".start temperature");
        }
        // A flow is the whole of its set-up: the fluid's own, not a stage
        // of a part's loading.
        if (i > 0 && (step.kind == "flow" || s.steps.front().kind == "flow"))
            fault(where, "a flow step is the only step of its set-up");
        if (i > 0 && (byOpenCfs(step) || byOpenCfs(s.steps.front())))
        {
            const QString kind = byOpenCfs(step) ? step.kind : s.steps.front().kind;
            fault(where, withArticle(kind) + " step is the only step of its set-up");
        }
        if (step.kind == kAcousticResonance) {
            readAcoustic(s, st, where, step);
            s.steps.push_back(step);
            continue;
        }
        if (st.contains("openings"))
            fault(where + ".openings", "only an acoustic resonance step has them");
        if (isPiezo(step)) {
            readPiezo(s, st, where, step);
            s.steps.push_back(step);
            continue;
        }
        if (st.contains("poling"))
            fault(where + ".poling", "only a piezoelectric step has it");
        if (isElectric(step)) {
            readElectric(s, st, where, step);
            s.steps.push_back(step);
            continue;
        }
        if (st.contains("potentials"))
            fault(where + ".potentials", "only an electric field, electric current, magnetic field or piezoelectric step has them");
        if (step.kind != "flow")
            for (const char *key : {"inlets", "outlets", "symmetry", "iterations", "turbulence", "start"})
                if (st.contains(key))
                    fault(where + "." + key, "only a flow step has them");
        if (step.kind != "flow" && !heat && !thermal && !swings && !impact && st.contains("over time"))
            fault(where + ".over time", "only a flow, a heat, a thermal stress or an impact step or a response over time has it");
        if (step.kind == "flow") {
            readFlow(s, st, where, step);
            s.steps.push_back(step);
            continue;
        }
        const bool buckle = step.kind == "buckle";
        const bool frequency = step.kind == "frequency";
        if (frequency)
            step.modes = 10;  // as FreeCAD's
        if (st.contains("modes")) {
            if (!buckle && !frequency && !ofModes(step))
                fault(where + ".modes", "only a buckling, a frequency or a frequency response step or a response over time has modes");
            const std::optional<int> n = wholeNumber(st["modes"], 1);
            if (!n)
                fault(where + ".modes", st["modes"].toVariant().toString()
                                            + QString("; a %1 step finds 1 or more modes, a whole number")
                                                  .arg(buckle ? QString("buckling") : step.kind));
            step.modes = *n;
        }
        if (st.contains("damping by mode")) {
            const QString at = where + ".damping by mode";
            if (!ofModes(step))
                fault(at, "only a frequency response or a response over time has it");
            const QJsonArray rows = st["damping by mode"].toArray();
            if (rows.isEmpty())
                fault(at, "rows of a mode, counted from 1, and its damping: [[3, 0.05]]");
            for (const QJsonValue &r : rows) {
                const QJsonArray row = r.toArray();
                const std::optional<int> mode = row.size() == 2 ? wholeNumber(row[0], 1) : std::nullopt;
                if (!mode)
                    fault(at, "rows of a mode, counted from 1, and its damping: [[3, 0.05]]");
                if (*mode > step.modes)
                    fault(at, QString("mode %1, and the step is made of %2").arg(*mode).arg(step.modes));
                const double z = row[1].toDouble(-1);
                if (!(z < 1 && (z > 0 || (z == 0 && swings))))
                    fault(at, QString(swings ? "mode %1: a share of critical damping, from 0 to below 1 (2 % is 0.02)"
                                             : "mode %1: a share of critical damping, above 0 and below 1 (2 % is 0.02)").arg(*mode));
                if (!step.dampingByMode.emplace(*mode, z).second)
                    fault(at, QString("mode %1 is there twice").arg(*mode));
            }
        }
        if (st.contains("preload")) {
            if (!buckle && !frequency && !ofModes(step))
                fault(where + ".preload", "only a buckling, a frequency or a frequency response step or a response over time takes a preload");
            step.preload = st["preload"].toBool();
            if (step.preload && i == 0)
                fault(where + ".preload", QString("the loads of the steps before a %1 step; this one is the first")
                                              .arg(buckle ? QString("buckling") : step.kind));
            if (step.preload && !buckle && !st["supports"].toArray().isEmpty())
                fault(where + ".supports", "a preloaded part held anew is not checked yet; give its supports before the loads");
        }
        if (buckle) {
            // ccx's *BUCKLE (checked in 2.23): the factors the step's own
            // loads are multiplied by to buckle; the supports hold as in
            // any step, earlier loads are no part of it.
            if (st.contains("increments"))
                fault(where + ".increments", "a buckling step has none; ccx finds its factors in one go");
            if (st["nonlinear geometry"].toBool())
                fault(where + ".nonlinear geometry", "a buckling step is linear; large displacements cannot be on");
            if (st["replace"].toBool())
                fault(where + ".replace", "a buckling step takes only its own loads already");
            if (i + 1 < steps.size())
                fault(where, "a buckling step is the last step; after one, ccx keeps its loads and drops those "
                             "before it");
        }
        if (frequency) {
            // Which of the modes found to keep.
            const std::pair<const char *, std::optional<double> *> ends[] = {{"from", &step.lowestFrequency}, {"to", &step.highestFrequency}};
            for (const auto &[key, end] : ends) {
                if (!st.contains(key))
                    continue;
                if (!st[key].isDouble() || !std::isfinite(st[key].toDouble()) || st[key].toDouble() <= 0)
                    fault(where + "." + key, "not a frequency above 0, in Hz");
                *end = st[key].toDouble();
            }
            if (step.lowestFrequency && step.highestFrequency && !(*step.highestFrequency > *step.lowestFrequency))
                fault(where + ".to", QString("%1 Hz is not above the %2 Hz it starts from").arg(*step.highestFrequency).arg(*step.lowestFrequency));
            // ccx's *FREQUENCY (checked in 2.23): the supports hold, in the
            // step or before it; a load in either leaves every frequency as
            // it was, so one set here would be lost without a word.
            if (!st["loads"].toArray().isEmpty())
                fault(where + ".loads",
                      "a frequency step takes none; with \"preload\" the loads of the steps before it change its frequencies");
            if (st.contains("increments"))
                fault(where + ".increments", "a frequency step has none; ccx finds its frequencies in one go");
            if (st["nonlinear geometry"].toBool())
                fault(where + ".nonlinear geometry", "a frequency step is linear; large displacements cannot be on");
            if (st["replace"].toBool())
                fault(where + ".replace", "a frequency step takes no earlier load already");
            if (i + 1 < steps.size())
                fault(where, "a frequency step is the last step");
        }
        if (heat || thermal) {
            // Linear, no large displacements; steady in one increment, or
            // over time by steps of its own.
            if (st.contains("increments"))
                fault(where + ".increments",
                      QString("a %1 step has none; it is steady, or has an \"over time\"").arg(step.kind));
            if (st.contains("over time")) {
                step.overTime = readOverTime(st, where + ".over time", step.kind, {"starts from"});
                const QJsonValue from = st["over time"].toObject().value("starts from");
                if (!from.isUndefined() && from != "start temperature" && from != "steady heat")
                    fault(where + ".over time.starts from", from.toVariant().toString() + "; start temperature or steady heat");
                step.overTime->fromSteady = from == "steady heat";
            }
            if (st["nonlinear geometry"].toBool())
                fault(where + ".nonlinear geometry",
                      QString("with a %1 step, large displacements are not checked yet").arg(step.kind));
            if (st["replace"].toBool())
                fault(where + ".replace", QString("a %1 step has no step before it to replace").arg(step.kind));
        }
        if (heat && !st["supports"].toArray().isEmpty())
            fault(where + ".supports", "a heat step finds temperatures only; a thermal stress step takes supports");
        if (st.contains("nonlinear geometry"))
            step.nonlinearGeometry = st["nonlinear geometry"].toBool();
        step.replace = st["replace"].toBool();
        if (st.contains("increments")) {
            const QJsonObject inc = only(st["increments"], where + ".increments", {"initial", "period", "min", "max"});
            const QString at = where + ".increments";
            auto number = [&](const char *key) -> std::optional<double> {
                if (!inc.contains(key))
                    return std::nullopt;
                if (!inc[key].isDouble() || inc[key].toDouble() <= 0)
                    fault(at + "." + key, "not a number above 0");
                return inc[key].toDouble();
            };
            step.increments = {number("initial"), number("period"), number("min"), number("max")};
            const double period = step.increments.period.value_or(1);
            if (step.increments.initial && *step.increments.initial > period)
                fault(at, QString("the initial increment %1 is longer than the period %2")
                              .arg(*step.increments.initial)
                              .arg(period));
        }
        const QJsonArray stepSupports = st["supports"].toArray();
        for (int k = 0; k < stepSupports.size(); ++k) {
            if (stepSupports[k].toObject().contains("elastic"))
                fault(where + QString(".supports[%1].elastic").arg(k), "an elastic support is there from the start, in every step: give it in \"supports\"");
            step.supports.push_back(support(s, stepSupports[k].toObject(), where + QString(".supports[%1]").arg(k)));
        }
        const QJsonArray loads = st["loads"].toArray();
        for (int k = 0; k < loads.size(); ++k) {
            const QString at = where + QString(".loads[%1]").arg(k);
            const QJsonObject l = only(loads[k], at, {"group", "displacement", "force", "pressure", "gravity",
                                                      "temperature", "heat flux", "film", "heat source", "direction",
                                                      "moment", "spin", "bolt", "unbalance", "radiation", "at",
                                                      "lags by", "over frequency", "over time", "repeats", "random"});
            Load load;
            int kinds = 0;
            for (const char *key : {"displacement", "force", "moment", "pressure", "gravity", "spin", "bolt", "unbalance", "temperature", "heat flux", "film",
                                    "heat source", "radiation"})
                kinds += l.contains(key) ? 1 : 0;
            const QString all = "displacement, force, moment, pressure, gravity, spin, bolt, unbalance, temperature, heat flux, film, heat source or radiation";
            if (kinds == 0)
                fault(at, "says none of " + all);
            if (kinds > 1)
                fault(at, "says more than one of " + all);
            load.group = l["group"].toString();
            if (load.group.isEmpty() && !l.contains("gravity") && !l.contains("spin") && !l.contains("heat source"))
                fault(at, "no group");
            if (!load.group.isEmpty())
                needGroup(s, load.group, at);
            const Group *g = load.group.isEmpty() ? nullptr : s.group(load.group);
            if (l.contains("unbalance") && !response)
                fault(at, QString("an unbalance is a frequency response's: a %1 step has no frequency for it to go round at").arg(step.kind));
            if (response && !l.contains("force") && !l.contains("moment") && !l.contains("pressure") && !l.contains("gravity") && !l.contains("unbalance"))
                fault(at, "a frequency response takes a force, a moment, a pressure, an unbalance or gravity (the acceleration of what the part stands on)");
            if (swings && !l.contains("force") && !l.contains("moment") && !l.contains("pressure") && !l.contains("gravity"))
                fault(at, "a response over time takes a force, a moment, a pressure or gravity (the acceleration of what the part stands on)");
            if (impact && !l.contains("force") && !l.contains("moment") && !l.contains("pressure") && !l.contains("gravity"))
                fault(at, "an impact step takes a force, a moment, a pressure or gravity");
            if (l.contains("lags by")) {
                if (!response)
                    fault(at + ".lags by", QString("a %1 step's load has none; a frequency response's has").arg(step.kind));
                if (!l["lags by"].isDouble() || !std::isfinite(l["lags by"].toDouble()))
                    fault(at + ".lags by", "a number of degrees: a quarter of the cycle is 90");
                load.lag = l["lags by"].toDouble();
            }
            if (l.contains("over frequency")) {
                const QString here = at + ".over frequency";
                if (!response)
                    fault(here, QString("a %1 step's load has none; a frequency response's has").arg(step.kind));
                if (l.contains("unbalance"))
                    fault(here, "an unbalance grows with the square of the speed by itself");
                const QString wants = "pairs of a frequency in Hz, each above the one before, and the share of the load there: [[20, 1], [500, 0.2]]";
                const QJsonArray rows = l["over frequency"].toArray();
                double most = 0;
                for (const QJsonValue &r : rows) {
                    const QJsonArray row = r.toArray();
                    if (row.size() != 2 || !row[0].isDouble() || !row[1].isDouble() || !std::isfinite(row[0].toDouble()) || !std::isfinite(row[1].toDouble())
                        || !(row[0].toDouble() > (load.share.points.empty() ? 0 : load.share.points.back()[0])))
                        fault(here, wants);
                    most = std::max(most, std::abs(row[1].toDouble()));
                    load.share.points.push_back({row[0].toDouble(), row[1].toDouble()});
                }
                if (rows.size() < 2)
                    fault(here, "two or more " + wants);
                if (most == 0)
                    fault(here, "0 at every frequency: nothing would act");
            }
            if (l.contains("random")) {
                const QString here = at + ".random";
                if (!response || !l.contains("gravity"))
                    fault(here, "a spectrum is of what the part stands on: gravity in a frequency response");
                if (!load.group.isEmpty())
                    fault(here, "what the part stands on shakes all of it: take the group away");
                if (load.lag != 0 || !load.share.points.empty())
                    fault(here, "shaken at random it neither lags nor follows a table of shares");
                if (st["loads"].toArray().size() != 1)
                    fault(here, "a part shaken at random is shaken by that alone: take the step's other loads away");
                const QString wants = "pairs of a frequency in Hz, each above the one before, and g2/Hz above 0 there: [[20, 0.01], [80, 0.04]]";
                for (const QJsonValue &r : l["random"].toArray()) {
                    const QJsonArray row = r.toArray();
                    const double hz = row[0].toDouble(), level = row[1].toDouble();
                    if (row.size() != 2 || !(hz > (load.spectrum.empty() ? 0 : load.spectrum.back()[0])) || !(level > 0) || !std::isfinite(hz) || !std::isfinite(level))
                        fault(here, wants);
                    load.spectrum.push_back({hz, level});
                }
                if (load.spectrum.size() < 2)
                    fault(here, "two or more " + wants);
                if (load.spectrum.front()[0] < step.response->from * (1 - 1e-9) || load.spectrum.back()[0] > step.response->to * (1 + 1e-9))
                    fault(here, QString("goes from %1 to %2 Hz, and the step only from %3 to %4").arg(load.spectrum.front()[0]).arg(load.spectrum.back()[0])
                                    .arg(step.response->from).arg(step.response->to));
            }
            if (l.contains("over time")) {
                if (!swings && !impact)
                    fault(at + ".over time", QString("a %1 step's load has none; a response over time's or an impact's has").arg(step.kind));
                load.share = readShare(l, at, "0 all the time: nothing would act", [](double, const QString &) {});
                if (swings)
                    seenBySteps(load.share, fittedSteps(*step.overTime).length, at + ".over time");
            }
            if (l.contains("displacement")) {
                load.displacement = movement(l["displacement"], at + ".displacement");
            } else if (l.contains("moment")) {
                if (g->faces.empty())
                    fault(at, QString("a moment turns faces; group \"%1\" has none").arg(load.group));
                load.kind = Load::Kind::Moment;
                load.vector = movement(l["moment"], at + ".moment");
                if (load.vector.x.value_or(0) == 0 && load.vector.y.value_or(0) == 0 && load.vector.z.value_or(0) == 0)
                    fault(at + ".moment", "0: nothing is turned");
            } else if (l.contains("unbalance")) {
                if (g->faces.empty())
                    fault(at, QString("an unbalance pulls at faces; group \"%1\" has none").arg(load.group));
                load.kind = Load::Kind::Unbalance;
                load.vector = movement(l["unbalance"], at + ".unbalance");
                if (load.vector.x.value_or(0) == 0 && load.vector.y.value_or(0) == 0 && load.vector.z.value_or(0) == 0)
                    fault(at + ".unbalance", "0: nothing is off the axis");
            } else if (l.contains("force") || l.contains("pressure")) {
                const bool force = l.contains("force");
                if (g->faces.empty())
                    fault(at, QString("a %1 acts on faces; group \"%2\" has none")
                                  .arg(force ? "force" : "pressure", load.group));
                load.kind = force ? Load::Kind::Force : Load::Kind::Pressure;
                if (force)
                    load.vector = movement(l["force"], at + ".force");
                if (force && l.contains("at")) {
                    const Movement p = movement(l["at"], at + ".at");
                    if (!p.x || !p.y || !p.z)
                        fault(at + ".at", "the point the force acts through needs x, y and z");
                    load.at = {*p.x, *p.y, *p.z};
                }
                if (!force && !l["pressure"].isDouble())
                    fault(at + ".pressure", "not a number");
                load.pressure = l["pressure"].toDouble();
            } else if (l.contains("temperature") || l.contains("heat flux") || l.contains("film")
                       || l.contains("radiation")) {
                const char *what = l.contains("temperature") ? "temperature" : l.contains("film") ? "film"
                                   : l.contains("radiation") ? "radiation" : "heat flux";
                if (g->faces.empty())
                    fault(at, QString("%1 is on faces; group \"%2\" has none")
                                  .arg(l.contains("radiation") ? QString("radiation") : QString("a ") + what, load.group));
                if (l.contains("temperature")) {
                    load.kind = Load::Kind::Temperature;
                    load.temperature = valueOrTable(l["temperature"], at + ".temperature", l, step.overTime, &load.temperatures, kelvins);
                } else if (l.contains("film")) {
                    const QJsonObject film = only(l["film"], at + ".film", {"coefficient", "temperature"});
                    load.kind = Load::Kind::Film;
                    const bool changes = film["coefficient"].isArray();  // it may be off for a while
                    load.heat = valueOrTable(film["coefficient"], at + ".film.coefficient", l, step.overTime, &load.heats,
                                             [changes](const QJsonValue &v, const QString &here) {
                                                 const double h = v.toDouble(-1);
                                                 if (!(h > 0 || (changes && h == 0)) || !std::isfinite(h))
                                                     fault(here, changes ? "a heat per area and kelvin, 0 or above"
                                                                         : "a heat per area and kelvin, above 0");
                                                 return h;
                                             });
                    load.temperature =
                        valueOrTable(film["temperature"], at + ".film.temperature", l, step.overTime, &load.temperatures, kelvins);
                } else if (l.contains("radiation")) {
                    const QJsonObject radiation = l["radiation"].toObject();
                    load.kind = Load::Kind::Radiation;
                    load.heat = radiation["emissivity"].toDouble(-1);
                    if (!(load.heat > 0 && load.heat <= 1))
                        fault(at + ".radiation.emissivity", "a number above 0, up to 1");
                    if (radiation.contains("cavity")) {
                        load.cavity = radiation["cavity"].toString().trimmed();
                        if (load.cavity.isEmpty())
                            fault(at + ".radiation.cavity", "a name, the same for all faces that see each other");
                        load.closed = !radiation.contains("temperature");
                        // ccx: an amplitude "has no effect on ... cavity radiation".
                        if (radiation["temperature"].isArray())
                            fault(at + ".radiation.temperature", "one temperature: what is around an open cavity cannot change over time");
                        for (const Load &other : step.loads)
                            if (other.cavity == load.cavity
                                && (other.closed != load.closed
                                    || (!load.closed && other.temperature != radiation["temperature"].toDouble())))
                                fault(at + ".radiation", QString("cavity \"%1\" is %2 in \"%3\"; its faces are all closed in, or all "
                                                                 "open to one temperature")
                                                             .arg(load.cavity,
                                                                  other.closed ? QString("closed") : QString("open to %1 K").arg(other.temperature),
                                                                  other.group));
                    }
                    if (!load.closed)
                        load.temperature = valueOrTable(radiation["temperature"], at + ".radiation.temperature", l, step.overTime,
                                                        &load.temperatures, kelvins);
                } else {
                    load.kind = Load::Kind::HeatFlux;
                    load.heat = valueOrTable(l["heat flux"], at + ".heat flux", l, step.overTime, &load.heats, plain);
                }
            } else if (l.contains("heat source")) {
                if (g && g->solids.empty())
                    fault(at, QString("a heat source is in solids; group \"%1\" has none").arg(load.group));
                QJsonValue source = l["heat source"];
                load.total = source.isObject();
                if (load.total)
                    source = source.toObject().size() == 1 ? source.toObject()["power"] : QJsonValue();
                if (!source.isDouble() && !source.isArray())
                    fault(at + ".heat source", "a number, per volume, or {\"power\": the heat in all}");
                load.kind = Load::Kind::HeatSource;
                load.heat = valueOrTable(source, at + ".heat source", l, step.overTime, &load.heats, plain);
            } else if (l.contains("spin")) {
                if (g && g->solids.empty())
                    fault(at, QString("solids spin; group \"%1\" has none").arg(load.group));
                if (step.kind == "buckle")
                    fault(at, "a buckling step's factor is of the loads, and a spin's grow with its speed squared: not offered yet");
                const QJsonObject spin = l["spin"].toObject();
                load.kind = Load::Kind::Spin;
                load.rpm = spin["rpm"].toDouble();
                if (!(load.rpm > 0) || !std::isfinite(load.rpm))
                    fault(at + ".spin.rpm", "turns a minute, above 0 (either way round pulls the same)");
                load.vector = movement(spin["axis"], at + ".spin.axis");
                if (load.vector.x.value_or(0) == 0 && load.vector.y.value_or(0) == 0 && load.vector.z.value_or(0) == 0)
                    fault(at + ".spin.axis", "x, y and z along the axis, not all 0");
                // {} is the origin, as nothing said is.
                const QJsonValue through = spin["at"];
                const Movement on = through.isUndefined() || (through.isObject() && through.toObject().isEmpty()) ? Movement{} : movement(through, at + ".spin.at");
                load.at = {on.x.value_or(0), on.y.value_or(0), on.z.value_or(0)};
                // One spin a solid. ccx would add a second one's pull.
                auto spins = [&](const Load &other, const QString &where) {
                    if (other.kind != Load::Kind::Spin)
                        return;
                    bool shared = other.group.isEmpty() || !g;
                    if (!shared)
                        for (int solid : s.group(other.group)->solids)
                            shared = shared || std::count(g->solids.begin(), g->solids.end(), solid) > 0;
                    if (shared)
                        fault(at, QString("%1 spins %2 already").arg(other.group.isEmpty() ? QString("every solid") : "\"" + other.group + "\"", where));
                };
                for (const Load &other : step.loads)
                    spins(other, "in this step");
                if (!step.replace)
                    for (auto before = s.steps.rbegin(); before != s.steps.rend(); ++before) {
                        for (const Load &other : before->loads)
                            if (other.group != load.group)
                                spins(other, "from step " + before->name + " on");
                        if (before->replace)
                            break;
                    }
            } else if (l.contains("bolt")) {
                // Tightened together, first; every later step holds the length
                // each then has (calculix/BoltCut).
                if (g->faces.empty())
                    fault(at, QString("a bolt is tightened by the round face of its shank; group \"%1\" has no faces").arg(load.group));
                if (step.kind != "static" || i > 0)
                    fault(at, i > 0 ? QString("bolts are tightened in the first step; the steps after it hold the length they then have")
                                    : QString("a %1 step tightens no bolts; a static step does").arg(step.kind));
                load.kind = Load::Kind::Bolt;
                load.force = l["bolt"].toObject()["force"].toDouble();
                if (!(load.force > 0) || !std::isfinite(load.force))
                    fault(at + ".bolt.force", "a force above 0, what each bolt is tightened to");
                for (const Load &other : step.loads)
                    if (other.kind == Load::Kind::Bolt)
                        for (int f : s.group(other.group)->faces)
                            if (std::count(g->faces.begin(), g->faces.end(), f))
                                fault(at, QString("face %1 is a bolt in \"%2\" already").arg(f).arg(other.group));
            } else {
                if (g && g->solids.empty())
                    fault(at, QString("gravity acts on solids; group \"%1\" has none").arg(load.group));
                load.kind = Load::Kind::Gravity;
                load.vector = movement(l["gravity"], at + ".gravity");
            }
            if (l.contains("at") && load.kind != Load::Kind::Force)
                fault(at + ".at", "a point to act through is for a force");
            if (l.contains("direction"))
                load.direction = direction(load, l["direction"], at);
            if (l.contains("repeats")) {
                if (!l["repeats"].isBool())
                    fault(at + ".repeats", "true or false");
                if (load.temperatures.points.empty() && load.heats.points.empty() && load.share.points.empty())
                    fault(at + ".repeats", "nothing to repeat: the load has no table over time");
            }
            if (isHeat(load.kind) && !heat && !thermal)
                fault(at, "heat, which a heat or a thermal stress step takes, not a " + step.kind + " step");
            if (heat && !isHeat(load.kind))
                fault(at, "a heat step finds temperatures only; a thermal stress step takes forces and movements");
            // A face held at two temperatures: ccx takes the last without a word.
            if (load.kind == Load::Kind::Temperature)
                for (const Load &other : step.loads)
                    if (other.kind == Load::Kind::Temperature)
                        for (int f : s.group(other.group)->faces)
                            if (std::count(g->faces.begin(), g->faces.end(), f))
                                fault(at, QString("face %1 is held at a temperature in \"%2\" already")
                                              .arg(f)
                                              .arg(other.group));
            // Two films on a face, or radiation twice: the same, the last alone.
            if (load.kind == Load::Kind::Film || load.kind == Load::Kind::Radiation)
                for (const Load &other : step.loads)
                    if (other.kind == load.kind)
                        for (int f : s.group(other.group)->faces)
                            if (std::count(g->faces.begin(), g->faces.end(), f))
                                fault(at, QString("face %1 %2 in \"%3\" already")
                                              .arg(f)
                                              .arg(load.kind == Load::Kind::Film ? "has a film" : "radiates", other.group));
            step.loads.push_back(load);
        }
        if (isHeat(step) && step.overTime && step.overTime->fromSteady) {
            const AnalysisStep first = loadsAt(step, 0);
            if (std::none_of(first.loads.begin(), first.loads.end(), [](const Load &l) {
                    return l.kind == Load::Kind::Temperature || (l.kind == Load::Kind::Radiation && !l.closed)
                           || (l.kind == Load::Kind::Film && l.heat > 0);
                }))
                fault(where + ".over time.starts from",
                      "nothing sets the temperature in the first moment, so it has no steady state; hold a face at one, "
                      "or give it a film or radiation");
        }
        for (const QJsonValue &v : st["output"].toArray())
            step.output << v.toString();
        for (const QJsonValue &v : st["raw"].toArray())
            step.raw << v.toString();
        s.steps.push_back(step);
    }

    if (tightensBolts(s))
        for (const AnalysisStep &step : s.steps)
            if (step.kind == "frequency" && !step.preload)
                fault("steps", QString("step \"%1\": bolts are tightened before it, so its frequencies are of the tightened part: set its "
                                       "\"preload\"").arg(step.name));
            else if (step.kind != "static" && step.kind != "frequency" && !ofModes(step))
                fault("steps", QString("step \"%1\": a %2 step with tightened bolts is not checked yet; static and frequency steps are, and what "
                                       "shakes the part").arg(step.name, step.kind));

    if (o.contains("contact")) {
        if (!o["contact"].isArray())
            fault("contact", "a list of pairs, each between two groups of faces");
        const QJsonArray pairs = o["contact"].toArray();
        for (int i = 0; i < pairs.size(); ++i) {
            const QString where = QString("contact[%1]").arg(i);
            const QJsonObject c = only(pairs[i], where, {"between", "method", "stiffness", "tied", "friction",
                                                         "stick slope", "conductance"});
            const QJsonArray between = c["between"].toArray();
            if (between.size() != 2 || !between[0].isString() || !between[1].isString())
                fault(where + ".between", "two groups of faces, the dependent first");
            Contact contact{between[0].toString(), between[1].toString(), 0, {}, {}};
            for (const QString &name : {contact.dependent, contact.independent}) {
                const Group *g = s.group(name);
                if (!g)
                    fault(where + ".between", QString("no group \"%1\"").arg(name));
                if (g->faces.empty())
                    fault(where + ".between", QString("contact is between faces; group \"%1\" has none").arg(name));
            }
            if (contact.dependent == contact.independent)
                fault(where + ".between", QString("\"%1\" twice; contact is between two groups").arg(contact.dependent));
            if (c.contains("method")) {
                const QString method = c["method"].toString();
                if (method != "face to face" && method != "mortar")
                    fault(where + ".method",
                          QString("\"%1\" is not one of face to face, mortar").arg(c["method"].toVariant().toString()));
                contact.mortar = method == "mortar";
            }
            // ccx takes one kind of contact in a deck (its *CONTACT PAIR).
            if (!s.contacts.empty() && s.contacts.front().mortar != contact.mortar)
                fault(where + ".method", QString("%1, where contact 1 is %2; ccx takes one kind of contact in a deck")
                                             .arg(contact.mortar ? "mortar" : "face to face",
                                                  s.contacts.front().mortar ? "mortar" : "face to face"));
            const QString perOverclosure = "the contact pressure per length of overclosure, above 0";
            // A heat step moves nothing: what holds the faces apart means nothing to it.
            // An impact's is worked out from the mesh where none is given.
            const bool moves = std::any_of(s.steps.begin(), s.steps.end(), [](const AnalysisStep &st) { return st.kind != "heat" && st.kind != kImpact; });
            if (!c.contains("stiffness") && !contact.mortar && moves)
                fault(where + ".stiffness", "none; " + perOverclosure);
            if (c.contains("stiffness") && (!c["stiffness"].isDouble() || !(c["stiffness"].toDouble() > 0)))
                fault(where + ".stiffness", c["stiffness"].toVariant().toString() + "; " + perOverclosure);
            contact.stiffness = c["stiffness"].toDouble(0);
            if (contact.mortar && c["tied"].toBool())
                fault(where + ".tied", "ccx ties faces face to face only, not by mortar");
            if (contact.mortar && c.contains("friction"))
                fault(where + ".friction", "with mortar contact, not checked yet");
            if (c.contains("tied")) {
                if (!c["tied"].isBool())
                    fault(where + ".tied", "true or false");
                contact.tied = c["tied"].toBool();
            }
            if (contact.tied && c.contains("friction"))
                fault(where + ".friction", "tied faces do not slide; a friction coefficient means nothing to them");
            // An impact's are joined node by node (ccx's *TIE): no stiffness, no slope.
            if (contact.tied && !c.contains("stick slope") && s.steps.front().kind != kImpact)
                fault(where + ".stick slope", "none; tied faces need it (ccx stops without it), the shear stress per "
                                              "length of slip");
            if (c.contains("friction")) {
                if (!c["friction"].isDouble() || !(c["friction"].toDouble() > 0))
                    fault(where + ".friction", c["friction"].toVariant().toString()
                                                   + "; a friction coefficient above 0, or none for frictionless");
                contact.friction = c["friction"].toDouble();
            }
            if (c.contains("stick slope")) {
                if (!contact.friction && !contact.tied)
                    fault(where + ".stick slope", "given without friction");
                if (!c["stick slope"].isDouble() || !(c["stick slope"].toDouble() > 0))
                    fault(where + ".stick slope",
                          c["stick slope"].toVariant().toString() + "; a stress per length of slip, above 0");
                contact.stickSlope = c["stick slope"].toDouble();
            }
            if (c.contains("conductance")) {
                if (!c["conductance"].isDouble() || !(c["conductance"].toDouble() > 0))
                    fault(where + ".conductance", c["conductance"].toVariant().toString()
                                                      + "; the heat passed per area and per degree between the faces, above 0");
                contact.conductance = c["conductance"].toDouble();
            }
            s.contacts.push_back(contact);
        }
    }
    if (s.steps.front().kind == kImpact) {
        for (size_t i = 0; i < s.contacts.size(); ++i)
            if (s.contacts[i].mortar)
                fault(QString("contact[%1]").arg(i), "mortar contact in an impact step is not checked yet; face to face, free to part or tied, is");
        for (size_t i = 0; i < s.supports.size(); ++i) {
            const Support &held = s.supports[i];
            for (const std::optional<double> &by : {held.displacement.x, held.displacement.y, held.displacement.z})
                if (!held.fixed && !held.symmetry && by.value_or(0) != 0)
                    fault(QString("supports[%1]").arg(i), "moved; an impact step takes supports that hold still. Give the part a velocity instead");
        }
    }
    if (s.steps.front().kind == "flow") {
        if (!s.supports.empty())
            fault("supports", "a flow takes none; every face not an inlet, outlet or symmetry plane is a wall");
        if (o.contains("contact"))
            fault("contact", "a flow takes none");
    }
    return s;
}

} // namespace

std::vector<std::array<double, 2>> unrolled(const ShareOverTime &share, double until)
{
    std::vector<std::array<double, 2>> out = share.points;
    if (!share.repeats || out.empty())
        return out;
    // The first point of each round is the last of the one before.
    const double length = share.points.back()[0];
    for (int round = 1; out.back()[0] < until; ++round)
        for (size_t n = 1; n < share.points.size(); ++n)
            out.push_back({round * length + share.points[n][0], share.points[n][1]});
    return out;
}

std::array<double, 2> spanOf(const ShareOverTime &table, double value)
{
    std::array<double, 2> out{value, value};
    for (const auto &[time, v] : table.points)
        out = {std::min(out[0], v), std::max(out[1], v)};
    return out;
}

double valueOverTime(const ShareOverTime &table, double time, double without)
{
    if (table.points.empty())
        return without;
    const std::vector<std::array<double, 2>> all = unrolled(table, time);
    for (size_t k = 1; k < all.size(); ++k)
        if (time <= all[k][0])
            return all[k - 1][1] + (all[k][1] - all[k - 1][1]) * (time - all[k - 1][0]) / (all[k][0] - all[k - 1][0]);
    return all.back()[1];
}

double DampingLaw::share(double hertz) const
{
    const double w = 2 * std::numbers::pi * hertz;
    return mass / (2 * w) + stiffness * w / 2;
}

std::optional<DampingLaw> dampingThrough(double hertz, double share, double otherHertz, double otherShare, QString *error)
{
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return std::nullopt;
    };
    if (!(hertz > 0) || !(otherHertz > 0) || hertz == otherHertz)
        return refuse("two different frequencies above 0, in Hz");
    for (double z : {share, otherShare})
        if (!(z > 0 && z < 1))
            return refuse("a share of critical damping above 0 and below 1 at each (2 % is 0.02)");
    const double a = 2 * std::numbers::pi * hertz, b = 2 * std::numbers::pi * otherHertz, d = b * b - a * a;
    const DampingLaw law{2 * a * b * (share * b - otherShare * a) / d, 2 * (otherShare * b - share * a) / d};
    // Right at the edge one of the two is 0, but for the last digit.
    const double least = -1e-12;
    if (law.mass < least * a || law.stiffness < least / a)
        return refuse(QString("no mass and stiffness damp so: from %1 to %2 Hz the share can grow or fall by %3 times at the most")
                          .arg(std::min(hertz, otherHertz)).arg(std::max(hertz, otherHertz))
                          .arg(std::max(hertz, otherHertz) / std::min(hertz, otherHertz), 0, 'g', 3));
    return DampingLaw{std::max(0.0, law.mass), std::max(0.0, law.stiffness)};
}

double strainAtTearing(const TearLaw &law, double triaxiality) { return law.d1 + law.d2 * std::exp(law.d3 * triaxiality); }

bool ofModes(const AnalysisStep &step) { return step.kind == kFrequencyResponse || step.kind == kResponseOverTime; }

FittedSteps fittedSteps(const OverTime &over)
{
    FittedSteps out;
    out.perKept = std::max(1, int(std::ceil(over.keepEvery / over.timeStep * (1 - 1e-9))));
    out.length = over.keepEvery / out.perKept;
    return out;
}

AnalysisStep loadsAt(const AnalysisStep &step, double time)
{
    auto at = [time](const ShareOverTime &table, double value) { return valueOverTime(table, time, value); };
    AnalysisStep out = step;
    for (Load &l : out.loads) {
        l.temperature = at(l.temperatures, l.temperature);
        l.heat = at(l.heats, l.heat);
        l.temperatures = l.heats = {};
    }
    return out;
}

bool isHeat(const AnalysisStep &step) { return step.kind == "heat" || step.kind == "thermal stress"; }

bool setsTemperature(const AnalysisStep &step)
{
    return std::any_of(step.loads.begin(), step.loads.end(), [](const Load &l) {
        // A closed cavity passes heat on between its faces and sets no level.
        return l.kind == Load::Kind::Temperature || l.kind == Load::Kind::Film || (l.kind == Load::Kind::Radiation && !l.closed);
    });
}

bool tightensBolts(const Setup &setup)
{
    return !setup.steps.empty()
           && std::any_of(setup.steps.front().loads.begin(), setup.steps.front().loads.end(),
                          [](const Load &l) { return l.kind == Load::Kind::Bolt; });
}

QString conductanceUnit(Units units)
{
    return units == Units::MetreNewtonSecond ? "W/(m^2 K)" : "mW/(mm^2 K)";
}

QString unitsName(Units units)
{
    return units == Units::MetreNewtonSecond ? "m-N-s" : "mm-N-s";
}

QString unitsLine(const QString &name)
{
    if (name == "mm-N-s")
        return "units: mm-N-s (lengths in mm, forces in N, times in s, stresses and pressures in MPa, temperatures in K, "
               "heat flows in mW)";
    if (name == "m-N-s")
        return "units: m-N-s (lengths in m, forces in N, times in s, stresses and pressures in Pa, temperatures in K, "
               "heat flows in W)";
    return {};
}

bool hasHeat(const AnalysisStep &step)
{
    return setsTemperature(step)
           || (step.overTime
               && std::any_of(step.loads.begin(), step.loads.end(), [](const Load &l) { return isHeat(l.kind); }));
}

bool isHeat(Load::Kind kind)
{
    return kind == Load::Kind::Temperature || kind == Load::Kind::HeatFlux || kind == Load::Kind::Film
           || kind == Load::Kind::HeatSource || kind == Load::Kind::Radiation;
}

QStringList valuesByTemperature()
{
    return {"YoungsModulus", "ThermalConductivity", "ThermalExpansionCoefficient", "SpecificHeat"};
}

double valueAt(const std::vector<std::array<double, 2>> &table, double kelvin)
{
    if (kelvin <= table.front()[0])
        return table.front()[1];
    for (size_t k = 1; k < table.size(); ++k)
        if (kelvin <= table[k][0])
            return table[k - 1][1]
                   + (table[k][1] - table[k - 1][1]) * (kelvin - table[k - 1][0]) / (table[k][0] - table[k - 1][0]);
    return table.back()[1];
}

double stefanBoltzmann(Units units) { return units == Units::MetreNewtonSecond ? 5.670374419e-8 : 5.670374419e-11; }

Setup readSetup(const QJsonObject &setup, QString *error)
{
    try {
        Setup s = read(setup);
        if (error)
            error->clear();
        return s;
    } catch (const Fault &f) {
        if (error)
            *error = f.text;
        return {};
    }
}

QString regionProblem(const QString &shape, const std::vector<double> &at, double size)
{
    auto finite = [&] { return std::all_of(at.begin(), at.end(), [](double x) { return std::isfinite(x); }); };
    if (shape == "ball" && !(at.size() == 4 && finite() && at[3] > 0))
        return "a ball is 4 numbers, its centre x, y, z and its radius above 0";
    if (shape == "box" && !(at.size() == 6 && finite() && at[0] < at[3] && at[1] < at[4] && at[2] < at[5]))
        return "a box is 6 numbers, its corners x0, y0, z0 and x1, y1, z1, each first below its second";
    if (shape != "ball" && shape != "box")
        return "a region is a \"box\" or a \"ball\", with a \"size\"";
    if (std::isnan(size))
        return "its size is not given; a size is above 0";
    if (!(size > 0) || !std::isfinite(size))
        return QString("its size is %1; a size is above 0").arg(size);
    return {};
}

QJsonObject meshParameters(const QJsonObject &given, const Setup &setup, QString *error)
{
    if (error)
        error->clear();
    // Contact needs a surface on each side, so the solids are kept apart,
    // unless the mesh step says otherwise (and the deck then refuses).
    QJsonObject out = given;
    // Its own words only, and numbers where it takes numbers: "Order" and
    // "finer": "2" were passed over (review 2026-12-26).
    static const QStringList known{"maxSize", "order", "throughWall", "finer", "apart", "elements", "hexCore",
                                   "hexCoreRoom", "faceSizes", "solidSizes", "sizeFrom", "sizeFromScale", "targetError",
                                   "regions", "around", "inside", "refine", "layers", "finiteVolume", "film"};
    for (const QString &key : given.keys()) {
        QString why;
        const QJsonValue v = given.value(key);
        if (!known.contains(key))
            why = "not a word of a mesh's; those are " + known.join(", ");
        else if (QStringList{"maxSize", "finer", "hexCore", "hexCoreRoom", "targetError"}.contains(key)
                 && !(v.isDouble() && std::isfinite(v.toDouble()) && v.toDouble() > 0))
            why = v.toVariant().toString() + "; a number above 0";
        else if (key == "apart" && !v.isBool())
            why = "true or false";
        else if ((key == "refine" || key == "layers" || key == "inside" || key == "film") && !v.isObject())
            why = "not an object";
        if (!why.isEmpty()) {
            if (error)
                *error = QString("the mesh's %1: %2").arg(key, why);
            return {};
        }
    }
    // Whole numbers the mesher takes, refused when not one: an order of
    // 2.5 was read as the default (review 2026-11-28).
    if (given.contains("order") && !wholeNumber(given.value("order"), 1, 2)) {
        if (error)
            *error = QString("the mesh's order: %1; 1 (straight edges) or 2 (curved)")
                         .arg(given.value("order").toVariant().toString());
        return {};
    }
    if (given.contains("throughWall") && !wholeNumber(given.value("throughWall"), 0)) {
        if (error)
            *error = QString("the mesh's throughWall: %1; a whole number of elements, 0 or more")
                         .arg(QString::number(given.value("throughWall").toDouble()));
        return {};
    }
    if (!setup.contacts.empty() && !out.contains("apart"))
        out["apart"] = true;
    if (given.contains("regions")) {
        auto fail = [&](const QString &why) {
            if (error)
                *error = "the mesh's regions: " + why;
            return QJsonObject();
        };
        if (!given.value("regions").isArray())
            return fail("a list of regions");
        const QJsonArray regions = given.value("regions").toArray();
        for (qsizetype i = 0; i < regions.size(); ++i) {
            const QJsonObject r = regions[i].toObject();
            const bool box = r.contains("box"), ball = r.contains("ball");
            const QString shape = box == ball ? QString() : box ? "box" : "ball";
            std::vector<double> at;
            for (const QJsonValue &x : r.value(shape).toArray())
                at.push_back(x.isDouble() ? x.toDouble() : NAN);
            const double size = r.value("size").isDouble() ? r.value("size").toDouble() : NAN;
            if (const QString why = regionProblem(shape, at, size); !why.isEmpty())
                return fail(QString("region %1: %2").arg(i + 1).arg(why));
        }
    }
    // The fluid around the part (mesh::Recipe::around): a box by its
    // corners, as a region's.
    if (given.contains("around")) {
        std::vector<double> at;
        for (const QJsonValue &x : given.value("around").toArray())
            at.push_back(x.isDouble() ? x.toDouble() : NAN);
        if (!given.value("around").isArray() || !regionProblem("box", at, 1).isEmpty()) {
            if (error)
                *error = "the mesh's around: " + regionProblem("box", {}, 1);
            return {};
        }
    }
    // The fluid inside the part (mesh::Recipe::insideWet).
    if (given.contains("inside")) {
        auto fail = [&](const QString &why) {
            if (error)
                *error = "the mesh's inside: " + why;
            return QJsonObject();
        };
        auto face = [](const QJsonValue &v) { return v.isDouble() && v.toDouble() >= 1 && v.toDouble() == v.toInt(); };
        const QJsonObject inside = given.value("inside").toObject();
        for (const QString &key : inside.keys())
            if (key != "wet" && key != "openings")
                return fail(QString("unknown %1; it takes wet and openings").arg(key));
        if (!face(inside.value("wet")))
            return fail("wet is the number of a face the fluid touches");
        const QJsonArray openings = inside.value("openings").toArray();
        if (openings.isEmpty() || !std::all_of(openings.begin(), openings.end(), face))
            return fail("openings are the numbers of the flat faces around the openings, one or more");
        if (given.contains("around"))
            return fail("the fluid is inside the part or around it, not both");
    }
    if (given.contains("refine")) {
        auto fail = [&](const QString &why) {
            if (error)
                *error = "the mesh's refine: " + why;
            return QJsonObject();
        };
        std::map<int, double> sizes, solidSizes;
        const QJsonObject refine = given.value("refine").toObject();
        for (auto it = refine.begin(); it != refine.end(); ++it) {
            const Group *g = setup.group(it.key());
            if (!g)
                return fail(QString("no group \"%1\"").arg(it.key()));
            const double size = it.value().toDouble();
            if (!(size > 0))
                return fail(QString("\"%1\" asks a size of %2; a size is above 0").arg(it.key(), it.value().toVariant().toString()));
            // A group of faces sizes its faces; a group of solids, the
            // whole of each solid.
            for (int f : g->faces) {
                auto [at, added] = sizes.emplace(f, size);
                if (!added)
                    at->second = std::min(at->second, size);
            }
            for (int s : g->solids) {
                auto [at, added] = solidSizes.emplace(s, size);
                if (!added)
                    at->second = std::min(at->second, size);
            }
        }
        out.remove("refine");
        QJsonArray faceSizes, solidSizesOut;
        for (const auto &[f, size] : sizes)
            faceSizes.append(QJsonArray{f, size});
        for (const auto &[s, size] : solidSizes)
            solidSizesOut.append(QJsonArray{s, size});
        if (!faceSizes.isEmpty())
            out["faceSizes"] = faceSizes;
        if (!solidSizesOut.isEmpty())
            out["solidSizes"] = solidSizesOut;
    }
    if (given.contains("layers")) {
        // Wall layers (mesh/Layers): the groups' faces, every value said.
        auto fail = [&](const QString &why) {
            if (error)
                *error = "the mesh's layers: " + why;
            return QJsonObject();
        };
        const QJsonObject layers = given.value("layers").toObject();
        std::set<int> walls;
        for (const QJsonValue &v : layers.value("on").toArray()) {
            const Group *g = setup.group(v.toString());
            if (!g)
                return fail(QString("no group \"%1\"").arg(v.toString()));
            if (g->faces.empty())
                return fail(QString("\"%1\" is a group of solids; layers go on faces").arg(v.toString()));
            walls.insert(g->faces.begin(), g->faces.end());
        }
        if (walls.empty())
            return fail("\"on\" names the groups of faces that get them");
        const double first = layers.value("firstThickness").toDouble(-1);
        if (!(first > 0))
            return fail("firstThickness, the layer on the wall, above 0");
        const QJsonValue countValue = layers.value("count");
        if (layers.contains("count") && !wholeNumber(countValue, 1))
            return fail(QString("count is a whole number of layers, 1 or more; not %1")
                            .arg(QString::number(countValue.toDouble())));
        const int count = layers.contains("count") ? countValue.toInt() : 3;
        const double growth = layers.value("growth").toDouble(1.2);
        if (!(growth > 0))
            return fail(QString("growth, each layer over the one before, above 0; not %1").arg(QString::number(growth)));
        if (given.value("order").toInt(1) != 1)
            return fail(QString("wall layers go on straight-edged tetrahedra; the mesh's order is %1, layers need 1")
                            .arg(given.value("order").toInt()));
        if (given.contains("elements") && given.value("elements").toString() != "tetrahedra")
            return fail(QString("wall layers go on tetrahedra; the mesh asks %1").arg(given.value("elements").toString()));
        QJsonArray wallList;
        for (int f : walls)
            wallList.append(f);
        out["layers"] = QJsonObject{{"walls", wallList}, {"count", count}, {"firstThickness", first}, {"growth", growth}};
        // A core of cubes leaves the layers their room.
        if (given.contains("hexCore") && !given.contains("hexCoreRoom")) {
            double total = 0, layer = first;
            for (int k = 0; k < count; ++k, layer *= growth)
                total += layer;
            out["hexCoreRoom"] = total;
        }
    }
    if (given.contains("film")) {
        // A thin film (mesh/ThinFilm): its layers, from the side a group is on.
        auto fail = [&](const QString &why) {
            if (error)
                *error = "the mesh's film: " + why;
            return QJsonObject();
        };
        const QJsonObject film = given.value("film").toObject();
        for (const QString &key : film.keys())
            if (!QStringList{"layers", "from", "thickness", "surface", "uneven"}.contains(key))
                return fail(QString("unknown %1; it takes layers, from, thickness, surface and uneven").arg(key));
        if (film.contains("uneven") && !(film.value("uneven").toDouble(-1) >= 0 && film.value("uneven").toDouble() <= 1))
            return fail("uneven is the share of its thickness the film is off flat by, from 0 to 1: 0.02 lets it wrinkle");
        if (film.contains("thickness") && !(film.value("thickness").toDouble(-1) > 0))
            return fail("thickness, of a geometry that is a surface alone, is a number above 0");
        if (film.contains("surface") && (!film.contains("thickness") || !QStringList{"middle", "front", "back"}.contains(film.value("surface").toString())))
            return fail("surface, beside thickness, says where the surface lies in the film: \"middle\", or the film all to its \"front\" or \"back\"");
        if (film.contains("layers") && !film.value("layers").isArray())
            return fail("layers is a list, one for each layer");
        const QJsonArray layers = film.value("layers").toArray();
        int open = 0;
        for (qsizetype k = 0; k < layers.size(); ++k) {
            const QJsonObject layer = layers[k].toObject();
            if (!layers[k].isObject())
                return fail(QString("layer %1: not an object").arg(k + 1));
            for (const QString &key : layer.keys())
                if (key != "thickness" && key != "elements")
                    return fail(QString("layer %1: unknown %2; it takes thickness and elements").arg(k + 1).arg(key));
            if (layer.contains("thickness") && !(layer.value("thickness").toDouble(-1) > 0))
                return fail(QString("layer %1: thickness is a number above 0").arg(k + 1));
            if (layer.contains("elements") && !wholeNumber(layer.value("elements"), 1))
                return fail(QString("layer %1: elements is a whole number through it, 1 or more").arg(k + 1));
            open += !layer.contains("thickness");
        }
        if (open > 1)
            return fail(QString("%1 layers have no thickness; one at most, which takes what the others leave").arg(open));
        if (given.value("order").toInt(2) != 2)
            return fail("its prisms are of order 2; those of order 1 cannot bend");
        if (given.value("elements").toString("tetrahedra") != "tetrahedra")
            return fail("it makes its own elements, prisms; take \"elements\" out");
        for (const char *with : {"layers", "hexCore", "around", "inside", "finiteVolume", "sizeFrom"})
            if (given.contains(with))
                return fail(QString("not together with %1").arg(with));
        if (!setup.contacts.empty() || given.value("apart").toBool())
            return fail("one solid alone; not with contact yet");
        QJsonObject resolved = film;
        if (film.contains("from")) {
            const Group *g = setup.group(film.value("from").toString());
            if (!g)
                return fail(QString("from names the group on the side the first layer is on; no group \"%1\"")
                                .arg(film.value("from").toVariant().toString()));
            if (g->faces.empty())
                return fail(QString("\"%1\" is a group of solids; from is a group of faces").arg(g->name));
            resolved["from"] = g->faces.front();
        }
        out["film"] = resolved;
        out["order"] = 2;
    }
    if (given.contains("finiteVolume")) {
        // A finite-volume case mesh beside the mesh (study spec, the mesh
        // step's parameters): kept as given, refused where it cannot be made.
        auto fail = [&](const QString &why) {
            if (error)
                *error = "the mesh's finiteVolume: " + why;
            return QJsonObject();
        };
        const QString kind = given.value("finiteVolume").toString();
        if (kind != "dual" && kind != "cells")
            return fail(QString("\"%1\"; \"dual\" (a polyhedron for each node) or \"cells\" (the mesh's own cells)")
                            .arg(given.value("finiteVolume").toVariant().toString()));
        if (given.value("order").toInt(1) != 1)
            return fail(QString("a finite-volume mesh is of straight-edged cells; the mesh's order is %1, it needs 1")
                            .arg(given.value("order").toInt()));
        if (kind == "dual" && given.contains("elements") && given.value("elements").toString() != "tetrahedra")
            return fail(QString("the dual is made of tetrahedra; the mesh asks %1 (\"cells\" takes them)")
                            .arg(given.value("elements").toString()));
        if (kind == "dual" && given.contains("hexCore"))
            return fail("the dual is made of tetrahedra; a core of cubes is for \"cells\"");
    }
    // The study's lengths to the geometry's millimetres, which the meshers
    // work in (core/StudyLengths): 0.005 m is 5 mm. Multiplied by 1000,
    // not divided by 0.001, so that a size given in whole millimetres
    // arrives as one.
    if (setup.units == Units::MetreNewtonSecond) {
        const double toGeometry = 1000;
        for (const char *key : {"maxSize", "hexCore", "hexCoreRoom"})
            if (out.contains(key))
                out[key] = out.value(key).toDouble() * toGeometry;
        if (out.contains("layers")) {
            QJsonObject layers = out.value("layers").toObject();
            layers["firstThickness"] = layers.value("firstThickness").toDouble() * toGeometry;
            out["layers"] = layers;
        }
        if (out.contains("film")) {
            QJsonObject film = out.value("film").toObject();
            if (film.contains("thickness"))
                film["thickness"] = film.value("thickness").toDouble() * toGeometry;
            QJsonArray layers;
            for (const QJsonValue &v : film.value("layers").toArray()) {
                QJsonObject layer = v.toObject();
                if (layer.contains("thickness"))
                    layer["thickness"] = layer.value("thickness").toDouble() * toGeometry;
                layers.append(layer);
            }
            if (film.contains("layers"))
                film["layers"] = layers;
            out["film"] = film;
        }
        // Results to size by are in the study's lengths too.
        if (out.contains("sizeFrom"))
            out["sizeFromScale"] = toGeometry;
        if (out.contains("regions")) {
            QJsonArray scaled;
            for (const QJsonValue &v : out.value("regions").toArray()) {
                QJsonObject r = v.toObject();
                const QString shape = r.contains("box") ? "box" : "ball";
                QJsonArray at;
                for (const QJsonValue &x : r.value(shape).toArray())
                    at.append(x.toDouble() * toGeometry);
                r[shape] = at;
                r["size"] = r.value("size").toDouble() * toGeometry;
                scaled.append(r);
            }
            out["regions"] = scaled;
        }
        if (out.contains("around")) {
            QJsonArray at;
            for (const QJsonValue &x : out.value("around").toArray())
                at.append(x.toDouble() * toGeometry);
            out["around"] = at;
        }
        for (const char *key : {"faceSizes", "solidSizes"})
            if (out.contains(key)) {
                QJsonArray scaled;
                for (const QJsonValue &pair : out.value(key).toArray())
                    scaled.append(QJsonArray{pair.toArray().at(0), pair.toArray().at(1).toDouble() * toGeometry});
                out[key] = scaled;
            }
    }
    return out;
}

bool isElectric(const AnalysisStep &step) { return step.kind == kElectricField || takesCurrent(step); }

bool isElectric(const Setup &setup) { return !setup.steps.empty() && isElectric(setup.steps.front()); }

bool isAcoustic(const Setup &setup) { return !setup.steps.empty() && setup.steps.front().kind == kAcousticResonance; }

QString withArticle(const QString &kind) { return (QString("aeiou").contains(kind.left(1)) ? "an " : "a ") + kind; }

bool isMagnetic(const Setup &setup) { return !setup.steps.empty() && setup.steps.front().kind == kMagneticField; }

bool takesCurrent(const AnalysisStep &step) { return step.kind == kElectricCurrent || step.kind == kMagneticField; }

bool isPiezo(const AnalysisStep &step) { return step.kind == kPiezo || step.kind == kPiezoResonance; }

bool isPiezo(const Setup &setup) { return !setup.steps.empty() && isPiezo(setup.steps.front()); }

bool byOpenCfs(const AnalysisStep &step) { return isElectric(step) || isPiezo(step) || step.kind == kAcousticResonance; }

bool byOpenCfs(const Setup &setup) { return !setup.steps.empty() && byOpenCfs(setup.steps.front()); }

bool electricDriven(const AnalysisStep &step)
{
    const Potential *first = nullptr;
    bool differ = false, amps = false;
    for (const Potential &p : step.potentials) {
        amps = amps || p.amps;
        if (p.amps)
            continue;
        differ = differ || (first && p.volts != first->volts);
        first = first ? first : &p;
    }
    return differ || (first && amps);
}

const Material *shrinks(const Setup &setup)
{
    for (const auto &[group, name] : setup.assign)
        if (const Material *m = setup.material(name); m && m->shrinkage)
            return m;
    return nullptr;
}

const Material *swells(const Setup &setup)
{
    for (const auto &[group, name] : setup.assign)
        if (const Material *m = setup.material(name); m && m->swelling)
            return m;
    return nullptr;
}

double Swelling::pressure(double volume) const
{
    constexpr double kGas = 8.314462618;  // J/(mol K)
    // The charges stay with the solid, and the water around them is what the volume grew by more.
    const double now = water * charge / (volume - 1 + water);
    return kGas * temperature * (std::sqrt(now * now + bath * bath) - bath);
}

QString materialNotTaken(const Setup &setup, const QString &solver, const QStringList &takes)
{
    for (const auto &[group, name] : setup.assign) {
        const Material *m = setup.material(name);
        if (!m)
            continue;
        if (m->shrinkage && !takes.contains("shrinkage"))
            return QString("material %1 shrinks, which %2 here does not take; CalculiX does").arg(name, solver);
        if (m->swelling && !takes.contains("swelling"))
            return QString("material %1 swells, which %2 here does not take; FEBio does").arg(name, solver);
        if (m->neoHookean && !takes.contains("law"))
            return QString("material %1 is neo-Hookean, which %2 here does not take; FEBio does").arg(name, solver);
    }
    return {};
}

bool loadsSet(const Setup &setup)
{
    if (!setup.steps.empty() && setup.steps.front().kind == "static" && (shrinks(setup) || swells(setup)))
        return true;  // what the shrinkage or the water does to it
    for (const AnalysisStep &step : setup.steps)
        if (!step.loads.empty() || !step.potentials.empty() || step.kind == "frequency")
            return true;
    return false;
}

QString limitKey(const QString &way, bool pressed)
{
    return way.size() > 1 ? way : way + (pressed ? " compression" : " tension");
}

QJsonObject swellingJson(const Swelling &s)
{
    return {{"fixed charge", s.charge}, {"water", s.water}, {"bath", s.bath}, {"temperature", s.temperature}};
}

QJsonObject limitsJson(const std::map<QString, double> &limits)
{
    QJsonObject out;
    for (const auto &[key, value] : limits) {
        const QStringList way = key.split(' ');
        if (way.size() == 1) {
            out[key] = value;
            continue;
        }
        QJsonObject both = out[way[0]].toObject();
        both[way[1]] = value;
        out[way[0]] = both;
    }
    return out;
}

bool hasLimits(const Setup &setup)
{
    return std::any_of(setup.assign.begin(), setup.assign.end(), [&](const auto &given) {
        const Material *m = setup.material(given.second);
        return m && !m->limits.empty();
    });
}

QString limitsNotLookedAt(const Setup &setup)
{
    return hasLimits(setup) ? QString("how near the parts come to their materials' limits is not looked at here: that is done after a static or a "
                                      "thermal stress step solved by CalculiX")
                            : QString();
}

double valueAtDensity(const Material &m, const QString &key, double density)
{
    const auto table = m.byDensity.find(key);
    if (table == m.byDensity.end())
        return m.values.at(key);
    const auto &rows = table->second;
    if (density <= rows.front()[0])
        return rows.front()[1];
    for (size_t k = 1; k < rows.size(); ++k)
        if (density <= rows[k][0])
            return rows[k - 1][1] + (rows[k][1] - rows[k - 1][1]) * (density - rows[k - 1][0]) / (rows[k][0] - rows[k - 1][0]);
    return rows.back()[1];
}

QStringList materialGroupsOf(const Setup &setup, const QString &group)
{
    QStringList out;
    const Group *g = setup.group(group);
    for (const auto &[name, material] : setup.assign)
        if (const Group *other = setup.group(name); g && other
            && std::any_of(g->solids.begin(), g->solids.end(), [&](int v) { return std::count(other->solids.begin(), other->solids.end(), v) > 0; }))
            out << name;
    return out;
}

} // namespace gf::core
