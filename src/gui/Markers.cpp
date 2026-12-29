#include "gui/Markers.h"
#include "core/MaterialCard.h"

#include "core/LoadChoice.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"
#include "mesh/Surface.h"

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <algorithm>
#include <cmath>

namespace gf::gui {

namespace {

using Vec = std::array<double, 3>;

double dot(const Vec &a, const Vec &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

Vec axis(int a, double sign)
{
    Vec v{0, 0, 0};
    v[a] = sign;
    return v;
}

// A cone for a held direction: into the solid where the direction crosses
// the faces, else along it.
Marker held(int a, const Vec &centre, const Vec &normal, const QString &key)
{
    const double across = dot(axis(a, 1), normal);
    return {Marker::Shape::Cone, "support", key, centre, axis(a, across > 1e-9 ? -1 : 1), {}, false};
}

// An arrow along `d`: out of the faces from their centre when it points
// out of them, else ending on them.
Marker arrow(const QString &role, const Vec &d, const Vec &centre, const Vec &normal, const QString &key)
{
    return {Marker::Shape::Arrow, role, key, centre, d, {}, dot(d, normal) >= -1e-9};
}

} // namespace

std::vector<Marker> markersFor(const core::Study &study, int step, vtkPolyData *surface,
                               const std::function<std::optional<std::array<double, 3>>(int solid)> &solidCentre)
{
    std::vector<Marker> out;
    if (!surface || step < 0 || step >= int(study.setup.steps.size()))
        return out;
    const std::vector<core::Poling> &poling = study.setup.steps[size_t(step)].poling;
    for (size_t k = 0; solidCentre && k < poling.size(); ++k) {
        Vec v = poling[k].along;
        const double size = std::sqrt(dot(v, v));
        const core::Group *g = study.setup.group(poling[k].group);
        for (double &x : v)
            x /= size;
        for (int solid : g ? g->solids : std::vector<int>{})
            if (const auto at = solidCentre(solid))
                out.push_back({Marker::Shape::Arrow, "poling", QString("poling:%1:%2").arg(step).arg(k), *at, v, {}, true});
    }
    for (const auto &[group, grain] : study.setup.directions) {
        const core::Group *g = study.setup.group(group);
        const auto given = study.setup.assign.find(group);
        const core::Material *m = given == study.setup.assign.end() ? nullptr : study.setup.material(given->second);
        if (!g || !m || !solidCentre || !core::byDirection(*m, study.folder, study.setup.units))
            continue;
        const QString key = "material:" + m->name;
        for (int solid : g->solids) {
            const auto at = solidCentre(solid);
            // Of a log, on its pith the arrow; of a plank, through its middle.
            const auto axes = at ? core::grainAxes({grain.along, grain.across, {}}, *at) : std::nullopt;
            const double size = std::sqrt(dot(grain.along, grain.along));
            const Vec along{grain.along[0] / size, grain.along[1] / size, grain.along[2] / size};
            if (!at || (!grain.center && !axes))
                continue;
            if (!grain.center) {
                out.push_back({Marker::Shape::Arrow, "grain", key, *at, along, {}, true});
                out.push_back({Marker::Shape::Arrow, "across", key, *at, (*axes)[1], {}, true});
                continue;
            }
            const Vec from{(*at)[0] - (*grain.center)[0], (*at)[1] - (*grain.center)[1], (*at)[2] - (*grain.center)[2]};
            const double by = dot(from, along);
            const Vec on{(*grain.center)[0] + by * along[0], (*grain.center)[1] + by * along[1], (*grain.center)[2] + by * along[2]};
            out.push_back({Marker::Shape::Arrow, "grain", key, on, along, {}, true});
            out.push_back({Marker::Shape::Turn, "grain", key, on, along, {}, true});
        }
    }
    // What holds in the step, as the Steps dock shows it: set there or kept.
    for (const core::StepTable::Row &row : core::stepTable(study).rows) {
        if (step >= int(row.cells.size()) || row.cells[step].key.isEmpty())
            continue;
        const QString key = row.cells[step].key;
        const QJsonObject entry = core::itemEntry(study.setupJson, key);
        if (entry.contains("spin")) {
            // The axis as far as the part goes, and the turn at its end.
            const QJsonObject spin = entry["spin"].toObject(), along = spin["axis"].toObject(), on = spin["at"].toObject();
            Vec v{along["x"].toDouble(), along["y"].toDouble(), along["z"].toDouble()};
            const Vec p{on["x"].toDouble(), on["y"].toDouble(), on["z"].toDouble()};
            const double size = std::sqrt(dot(v, v));
            if (size == 0)
                continue;
            for (double &x : v)
                x /= size;
            double b[6], least = 1e300, most = -1e300;
            surface->GetBounds(b);
            for (int k = 0; k < 8; ++k) {
                const double here = dot({b[k & 1] - p[0], b[2 + ((k >> 1) & 1)] - p[1], b[4 + (k >> 2)] - p[2]}, v);
                least = std::min(least, here);
                most = std::max(most, here);
            }
            const Vec from{p[0] + least * v[0], p[1] + least * v[1], p[2] + least * v[2]};
            const Vec to{p[0] + most * v[0], p[1] + most * v[1], p[2] + most * v[2]};
            out.push_back({Marker::Shape::Line, "move", key, from, {}, to});
            out.push_back({Marker::Shape::Turn, "move", key, to, v, {}, true});
            continue;
        }
        const core::Group *g = study.setup.group(entry["group"].toString());
        if (!g || g->faces.empty())
            continue;  // gravity, or a group of solids: nothing to draw on a face
        // None of its faces seen: between two solids, or a hidden one's.
        vtkDataArray *seen = surface->GetCellData()->GetArray("face");
        bool any = false;
        for (vtkIdType c = 0; seen && !any && c < seen->GetNumberOfTuples(); ++c)
            any = std::find(g->faces.begin(), g->faces.end(), int(seen->GetComponent(c, 0))) != g->faces.end();
        if (!any)
            continue;
        const Vec centre = mesh::centreOf(surface, g->faces);
        const Vec normal = mesh::meanNormal(surface, g->faces);
        const core::LoadChoice c = core::choiceOf(entry, key.startsWith("support:"));
        switch (c.kind) {
        case core::LoadChoice::Kind::Fixed:
            for (int a = 0; a < 3; ++a)
                out.push_back(held(a, centre, normal, key));
            break;
        case core::LoadChoice::Kind::Elastic:  // across them too, though it gives
        case core::LoadChoice::Kind::Symmetry: {
            // Held across the faces: along the axis they face.
            int a = 0;
            for (int k = 1; k < 3; ++k)
                if (std::abs(normal[k]) > std::abs(normal[a]))
                    a = k;
            out.push_back(held(a, centre, normal, key));
            break;
        }
        case core::LoadChoice::Kind::Axes:
        case core::LoadChoice::Kind::Move: {
            // Each direction as given: held a cone, moved an arrow.
            const QJsonObject d = entry["displacement"].toObject();
            for (int a = 0; a < 3; ++a) {
                const QString name(QChar('x' + a));
                if (!d.contains(name))
                    continue;
                const double v = d[name].toDouble();
                if (v == 0)
                    out.push_back(held(a, centre, normal, key));
                else
                    out.push_back(arrow("move", axis(a, v > 0 ? 1 : -1), centre, normal, key));
            }
            break;
        }
        case core::LoadChoice::Kind::Unbalance:
        case core::LoadChoice::Kind::Moment:
        case core::LoadChoice::Kind::Force: {
            const bool turns = c.kind != core::LoadChoice::Kind::Force;
            const QJsonObject f = entry[c.kind == core::LoadChoice::Kind::Unbalance ? "unbalance" : turns ? "moment" : "force"].toObject();
            Vec v{f["x"].toDouble(), f["y"].toDouble(), f["z"].toDouble()};
            const double size = std::sqrt(dot(v, v));
            if (size == 0)
                break;
            for (double &x : v)
                x /= size;
            if (turns) {
                out.push_back({Marker::Shape::Turn, "moment", key, centre, v, {}, dot(v, normal) >= -1e-9});
            } else if (c.through) {
                // Its tip at the point, and a line there from the faces.
                const Vec point{c.at.x, c.at.y, c.at.z};
                out.push_back({Marker::Shape::Line, "force", key, centre, {}, point});
                out.push_back({Marker::Shape::Arrow, "force", key, point, v, {}, false});
            }
            else
                out.push_back(arrow("force", v, centre, normal, key));
            break;
        }
        // Heat in at the faces, as an arrow into them; out, away from them.
        // Held at a temperature or under a film it may go either way: an
        // arrow into them says where it is.
        case core::LoadChoice::Kind::Temperature:
        case core::LoadChoice::Kind::Film:
        case core::LoadChoice::Kind::Radiation:
        case core::LoadChoice::Kind::HeatFlux: {
            const double s = c.kind == core::LoadChoice::Kind::HeatFlux && c.magnitude < 0 ? 1 : -1;
            out.push_back(arrow("heat", {s * normal[0], s * normal[1], s * normal[2]}, centre, normal, key));
            break;
        }
        case core::LoadChoice::Kind::Bolt:
            break;  // round its shank, no one way to point: its faces and its row show it
        case core::LoadChoice::Kind::Pressure: {
            // Positive pushes into the faces.
            const double s = c.magnitude >= 0 ? -1 : 1;
            out.push_back(arrow("pressure", {s * normal[0], s * normal[1], s * normal[2]}, centre, normal, key));
            break;
        }
        }
    }
    return out;
}

int nearestEdge(const std::vector<std::array<double, 4>> &segments, const std::vector<int> &edgeOf, double x,
                double y, double within)
{
    int best = 0;
    double nearest = within;
    for (size_t i = 0; i < segments.size() && i < edgeOf.size(); ++i) {
        const auto &s = segments[i];
        // The distance to the segment: to its line within its length, to
        // its nearer end beyond.
        const double dx = s[2] - s[0], dy = s[3] - s[1];
        const double length2 = dx * dx + dy * dy;
        double t = length2 > 0 ? ((x - s[0]) * dx + (y - s[1]) * dy) / length2 : 0;
        t = std::clamp(t, 0.0, 1.0);
        const double d = std::hypot(x - (s[0] + t * dx), y - (s[1] + t * dy));
        if (d <= nearest) {
            nearest = d;
            best = edgeOf[i];
        }
    }
    return best;
}

} // namespace gf::gui
