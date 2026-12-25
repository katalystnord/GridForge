#include "core/LoadChoice.h"

#include "core/Temperature.h"

#include <QJsonArray>

#include <algorithm>
#include <cmath>

namespace gf::core {

namespace {

const char *const axisName[3] = {"x", "y", "z"};

double at(const Vec3 &v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }

Vec3 scaled(const Vec3 &v, double s) { return {v.x * s, v.y * s, v.z * s}; }

double length(const Vec3 &v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// The axis a measured direction lies on, to rounding, and its sense: a
// face's normal or an edge as the geometry gives it is never exactly 1.
std::optional<std::pair<int, double>> onAxis(const Vec3 &u)
{
    constexpr double tolerance = 1e-9;
    for (int i = 0; i < 3; ++i) {
        const double a = at(u, i), b = at(u, (i + 1) % 3), c = at(u, (i + 2) % 3);
        if (std::abs(std::abs(a) - 1) <= tolerance && std::abs(b) <= tolerance && std::abs(c) <= tolerance)
            return std::pair{i, a > 0 ? 1.0 : -1.0};
    }
    return std::nullopt;
}

// What the direction is, in words for a refusal: "face 6's normal", "edge 14".
QString named(const Direction &d)
{
    return d.from == Direction::From::Normal ? QString("face %1's normal").arg(d.number)
                                             : QString("edge %1").arg(d.number);
}

// Free, held or moved, per direction; empty if every one is free.
QJsonObject perAxis(const AxisState (&axes)[3])
{
    QJsonObject o;
    for (int i = 0; i < 3; ++i) {
        if (axes[i].kind == AxisState::Kind::Held)
            o[axisName[i]] = 0;
        else if (axes[i].kind == AxisState::Kind::Value)
            o[axisName[i]] = axes[i].value;
    }
    return o;
}

// The components of a vector, those that are nothing (to rounding, against
// its size) left out.
QJsonObject components(const Vec3 &v)
{
    const double size = length(v);
    QJsonObject o;
    for (int i = 0; i < 3; ++i)
        if (std::abs(at(v, i)) > 1e-12 * size)
            o[axisName[i]] = at(v, i);
    return o;
}

Vec3 vectorOf(const QJsonObject &o) { return {o["x"].toDouble(), o["y"].toDouble(), o["z"].toDouble()}; }

} // namespace

namespace {

using Table = std::vector<std::array<double, 2>>;

QJsonValue written(double value, const Table &table, bool celsius)
{
    if (table.empty())
        return celsius ? toKelvin(value) : value;
    QJsonArray pairs;
    for (const auto &[time, v] : table)
        pairs.append(QJsonArray{time, celsius ? toKelvin(v) : v});
    return pairs;
}

double read(const QJsonValue &v, Table *table, bool celsius)
{
    for (const QJsonValue &pair : v.toArray())
        table->push_back({pair[0].toDouble(), celsius ? toCelsius(pair[1].toDouble()) : pair[1].toDouble()});
    const double first = v.isArray() ? v[0][1].toDouble() : v.toDouble();
    return celsius ? toCelsius(first) : first;
}

// The coldest given, in a table or alone.
double coldest(double value, const Table &table)
{
    double least = table.empty() ? value : table.front()[1];
    for (const auto &[time, v] : table)
        least = std::min(least, v);
    return least;
}

} // namespace

QJsonObject entryOf(const LoadChoice &c, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QJsonObject();
    };
    // A heat source without a group is in every solid.
    if (c.group.trimmed().isEmpty() && c.kind != LoadChoice::Kind::HeatSource)
        return fail("no group");
    QJsonObject e;
    if (!c.group.isEmpty())
        e["group"] = c.group;
    const double sense = c.direction.reversed ? -1 : 1;
    switch (c.kind) {
    case LoadChoice::Kind::Fixed:
        e["fixed"] = true;
        break;
    case LoadChoice::Kind::Symmetry:
        e["symmetry"] = true;
        break;
    case LoadChoice::Kind::Elastic:
        if (!(c.magnitude > 0))
            return fail("an elastic support needs a stiffness above 0");
        if (!(c.along >= 0))
            return fail("the stiffness along the faces is 0, sliding freely, or above");
        {
            QJsonObject springs{{"stiffness", c.magnitude}};
            if (c.pushesOnly)
                springs["pushes only"] = true;
            else if (c.along > 0)
                springs["stiffness along"] = c.along;
            e["elastic"] = springs;
        }
        break;
    case LoadChoice::Kind::Axes: {
        const QJsonObject d = perAxis(c.axes);
        if (d.isEmpty())
            return fail("every direction is free, so it holds nothing");
        if (d.size() == 3 && d["x"].toDouble() == 0 && d["y"].toDouble() == 0 && d["z"].toDouble() == 0)
            e["fixed"] = true;
        else
            e["displacement"] = d;
        break;
    }
    case LoadChoice::Kind::Move: {
        if (c.direction.from == Direction::From::Components) {
            const QJsonObject d = perAxis(c.axes);
            if (d.isEmpty())
                return fail("every direction is free, so nothing is moved");
            e["displacement"] = d;
            break;
        }
        int axis = c.direction.axis;
        double sign = sense;
        if (c.direction.from != Direction::From::Axis) {
            // A movement is written per axis (ccx's *BOUNDARY); one off the
            // axes needs a local system, not written in version 1.
            const auto on = onAxis(c.unit);
            if (!on)
                return fail(named(c.direction) + " is not along x, y or z; a movement along it is not "
                                                 "written yet, so give it by components");
            axis = on->first;
            sign *= on->second;
        }
        QJsonObject d;
        for (int i = 0; i < 3; ++i)
            if (i == axis)
                d[axisName[i]] = sign * c.magnitude;
            else if (c.othersHeld)
                d[axisName[i]] = 0;
        e["displacement"] = d;
        e["direction"] = directionText(c.direction);
        break;
    }
    case LoadChoice::Kind::Unbalance:
    case LoadChoice::Kind::Moment:
    case LoadChoice::Kind::Force: {
        const bool turns = c.kind != LoadChoice::Kind::Force, off = c.kind == LoadChoice::Kind::Unbalance;
        Vec3 v;
        if (c.direction.from == Direction::From::Components)
            v = c.components;
        else if (c.direction.from == Direction::From::Axis)
            v = scaled({c.direction.axis == 0 ? 1.0 : 0, c.direction.axis == 1 ? 1.0 : 0, c.direction.axis == 2 ? 1.0 : 0},
                       sense * c.magnitude);
        else
            v = scaled(c.unit, sense * c.magnitude);
        const QJsonObject f = components(v);
        if (f.isEmpty())
            return fail(off ? "an unbalance of 0 does nothing" : turns ? "a moment of 0 does nothing" : "a force of 0 does nothing");
        e[off ? "unbalance" : turns ? "moment" : "force"] = f;
        if (c.through && !turns)
            e["at"] = QJsonObject{{"x", c.at.x}, {"y", c.at.y}, {"z", c.at.z}};
        if (c.direction.from != Direction::From::Components)
            e["direction"] = directionText(c.direction);
        break;
    }
    case LoadChoice::Kind::Pressure:
        if (c.magnitude == 0)
            return fail("a pressure of 0 does nothing");
        e["pressure"] = c.magnitude;
        break;
    case LoadChoice::Kind::Bolt:
        if (!(c.magnitude > 0))
            return fail("a bolt is tightened to a force above 0");
        e["bolt"] = QJsonObject{{"force", c.magnitude}};
        break;
    case LoadChoice::Kind::Temperature:
        if (const double least = coldest(c.magnitude, c.magnitudes); !(toKelvin(least) > 0))
            return fail(QString("%1 degrees C is below absolute zero").arg(least));
        e["temperature"] = written(c.magnitude, c.magnitudes, true);
        break;
    case LoadChoice::Kind::HeatFlux:
        if (c.magnitude == 0 && c.magnitudes.empty())
            return fail("a heat flux of 0 does nothing: a face without one is insulated already");
        e["heat flux"] = written(c.magnitude, c.magnitudes, false);
        break;
    case LoadChoice::Kind::Film:
        if (c.magnitudes.empty() && !(c.magnitude > 0))
            return fail("a film's coefficient is above 0");
        if (const double least = coldest(c.around, c.arounds); !(toKelvin(least) > 0))
            return fail(QString("%1 degrees C is below absolute zero").arg(least));
        e["film"] = QJsonObject{{"coefficient", written(c.magnitude, c.magnitudes, false)},
                                {"temperature", written(c.around, c.arounds, true)}};
        break;
    case LoadChoice::Kind::Radiation:
        if (!(c.magnitude > 0 && c.magnitude <= 1))
            return fail("an emissivity is above 0, up to 1");
        if (const double least = coldest(c.around, c.arounds); !c.closed && !(toKelvin(least) > 0))
            return fail(QString("%1 degrees C is below absolute zero").arg(least));
        if (c.closed && c.cavity.trimmed().isEmpty())
            return fail("the cavity has no name");
        {
            QJsonObject radiation{{"emissivity", c.magnitude}};
            if (!c.cavity.trimmed().isEmpty())
                radiation["cavity"] = c.cavity.trimmed();
            if (!c.closed)
                radiation["temperature"] = written(c.around, c.arounds, true);
            e["radiation"] = radiation;
        }
        break;
    case LoadChoice::Kind::HeatSource: {
        if (c.magnitude == 0 && c.magnitudes.empty())
            return fail("a heat source of 0 does nothing");
        const QJsonValue heat = written(c.magnitude, c.magnitudes, false);
        e["heat source"] = c.total ? QJsonValue(QJsonObject{{"power", heat}}) : heat;
        break;
    }
    }
    const bool pushes = c.kind == LoadChoice::Kind::Force || c.kind == LoadChoice::Kind::Moment || c.kind == LoadChoice::Kind::Pressure;
    const bool shared = !c.shares.empty() && pushes;
    if ((pushes || c.kind == LoadChoice::Kind::Unbalance) && c.lag != 0)
        e["lags by"] = c.lag;
    if (shared)
        e[c.byFrequency ? "over frequency" : "over time"] = written(0, c.shares, false);
    if (c.repeats && ((shared && !c.byFrequency) || !c.magnitudes.empty() || !c.arounds.empty()))
        e["repeats"] = true;
    if (error)
        error->clear();
    return e;
}

LoadChoice carried(LoadChoice c, bool shaken)
{
    // Its group, kind, size and direction go along; its tables and its lag are of the step it leaves.
    c.shares.clear();
    c.byFrequency = c.repeats = false;
    c.lag = 0;
    if ((shaken && (c.kind == LoadChoice::Kind::Move || c.kind == LoadChoice::Kind::Bolt)) || (!shaken && c.kind == LoadChoice::Kind::Unbalance))
        c.kind = LoadChoice::Kind::Force;
    return c;
}

LoadChoice choiceOf(const QJsonObject &e, bool support)
{
    LoadChoice c;
    c.group = e["group"].toString();
    c.repeats = e["repeats"].toBool();
    c.lag = e["lags by"].toDouble();
    c.byFrequency = e.contains("over frequency");
    read(e[c.byFrequency ? "over frequency" : "over time"], &c.shares, false);
    const std::optional<Direction> direction = parseDirection(e["direction"].toString());
    if (direction)
        c.direction = *direction;
    auto axesOf = [&](const QJsonObject &d) {
        for (int i = 0; i < 3; ++i) {
            if (!d.contains(axisName[i]))
                c.axes[i] = {AxisState::Kind::Free, 0};
            else if (d[axisName[i]].toDouble() == 0)
                c.axes[i] = {AxisState::Kind::Held, 0};
            else
                c.axes[i] = {AxisState::Kind::Value, d[axisName[i]].toDouble()};
        }
    };
    if (e["fixed"].toBool()) {
        c.kind = LoadChoice::Kind::Fixed;
    } else if (e["symmetry"].toBool()) {
        c.kind = LoadChoice::Kind::Symmetry;
    } else if (e.contains("elastic")) {
        c.kind = LoadChoice::Kind::Elastic;
        c.magnitude = e["elastic"].toObject()["stiffness"].toDouble();
        c.pushesOnly = e["elastic"].toObject()["pushes only"].toBool();
        c.along = e["elastic"].toObject()["stiffness along"].toDouble();
    } else if (e.contains("pressure")) {
        c.kind = LoadChoice::Kind::Pressure;
        c.magnitude = e["pressure"].toDouble();
    } else if (e.contains("bolt")) {
        c.kind = LoadChoice::Kind::Bolt;
        c.magnitude = e["bolt"].toObject()["force"].toDouble();
    } else if (e.contains("temperature")) {
        c.kind = LoadChoice::Kind::Temperature;
        c.magnitude = read(e["temperature"], &c.magnitudes, true);
    } else if (e.contains("heat flux")) {
        c.kind = LoadChoice::Kind::HeatFlux;
        c.magnitude = read(e["heat flux"], &c.magnitudes, false);
    } else if (e.contains("film")) {
        c.kind = LoadChoice::Kind::Film;
        c.magnitude = read(e["film"].toObject()["coefficient"], &c.magnitudes, false);
        c.around = read(e["film"].toObject()["temperature"], &c.arounds, true);
    } else if (e.contains("radiation")) {
        c.kind = LoadChoice::Kind::Radiation;
        c.magnitude = e["radiation"].toObject()["emissivity"].toDouble();
        c.cavity = e["radiation"].toObject()["cavity"].toString();
        c.closed = !c.cavity.isEmpty() && !e["radiation"].toObject().contains("temperature");
        if (!c.closed)
            c.around = read(e["radiation"].toObject()["temperature"], &c.arounds, true);
    } else if (e.contains("heat source")) {
        c.kind = LoadChoice::Kind::HeatSource;
        c.total = e["heat source"].isObject();
        c.magnitude = read(c.total ? e["heat source"].toObject()["power"] : e["heat source"], &c.magnitudes, false);
    } else if (e.contains("force") || e.contains("moment") || e.contains("unbalance")) {
        const bool off = e.contains("unbalance"), turns = off || e.contains("moment");
        c.kind = off ? LoadChoice::Kind::Unbalance : turns ? LoadChoice::Kind::Moment : LoadChoice::Kind::Force;
        const Vec3 v = vectorOf(e[off ? "unbalance" : turns ? "moment" : "force"].toObject());
        c.through = !turns && e.contains("at");
        c.at = vectorOf(e["at"].toObject());
        if (c.direction.from == Direction::From::Axis) {
            c.magnitude = std::abs(at(v, c.direction.axis));
        } else if (c.direction.from != Direction::From::Components) {
            c.magnitude = length(v);
            if (c.magnitude > 0)
                c.unit = scaled(v, (c.direction.reversed ? -1 : 1) / c.magnitude);
        } else {
            c.components = v;
        }
    } else if (support) {
        c.kind = LoadChoice::Kind::Axes;
        axesOf(e["displacement"].toObject());
    } else {
        c.kind = LoadChoice::Kind::Move;
        const QJsonObject d = e["displacement"].toObject();
        axesOf(d);
        // One direction moved, the others all free or all held: a movement
        // in a direction (the dogbone's pull: x 1.5, y 0, z 0).
        int moved = -1, held = 0, free = 0;
        for (int i = 0; i < 3; ++i) {
            if (c.axes[i].kind == AxisState::Kind::Value)
                moved = moved == -1 ? i : 3;
            held += c.axes[i].kind == AxisState::Kind::Held;
            free += c.axes[i].kind == AxisState::Kind::Free;
        }
        if (moved >= 0 && moved < 3 && (held == 2 || free == 2)) {
            const double value = c.axes[moved].value;
            c.magnitude = std::abs(value);
            c.othersHeld = held == 2;
            if (c.direction.from == Direction::From::Components || c.direction.from == Direction::From::Axis) {
                c.direction.from = Direction::From::Axis;
                c.direction.axis = moved;
                c.direction.reversed = value < 0;
            } else {
                Vec3 u;
                (moved == 0 ? u.x : moved == 1 ? u.y : u.z) = (value < 0 ? -1 : 1) * (c.direction.reversed ? -1 : 1);
                c.unit = u;
            }
        } else {
            c.direction = Direction{};
        }
    }
    return c;
}

} // namespace gf::core
