#include "openfoam/FlowCase.h"

#include "openfoam/InletProfile.h"
#include "openfoam/PolyMeshWriter.h"

#include <QRegularExpression>

#include <algorithm>
#include <optional>
#include <set>

namespace gf::openfoam {

namespace {

// A face's patch, as mesh/Dual names it.
QString patchOf(int face) { return QString("Face%1").arg(face); }

// A function object averaging or summing `field` over `patches`, each
// iteration (surfaceFieldValue, as caseDicts/functions/surfaceFieldValue
// writes it).
QString surfaceValue(const QString &name, const QStringList &patches, const QString &operation, const QString &field,
                     Line line)
{
    return QString("    %1\n    {\n        type            surfaceFieldValue;\n"
                   "        libs            (\"libfieldFunctionObjects.so\");\n"
                   "        writeControl    timeStep;\n        writeInterval   1;\n        writeFields     false;\n"
                   "%2 (%3);\n        operation       %4;\n        fields          (%5);\n    }\n")
        .arg(name, line == Line::OpenCfd ? "        regionType      patch;\n        names          " : "        patches        ",
             patches.join(' '), operation, field);
}

// The force on `patches`, every iteration, in newtons: `forces`, as
// caseDicts/functions/forces/forcesIncompressible sets it up.
QString forceOn(const QString &name, const QStringList &patches, double density)
{
    return QString("    %1\n    {\n        type            forces;\n"
                   "        libs            (\"libforces.so\");\n"
                   "        writeControl    timeStep;\n        writeInterval   1;\n"
                   "        patches         (%2);\n        rho             rhoInf;\n"
                   "        rhoInf          %3;\n        CofR            (0 0 0);\n    }\n")
        .arg(name, patches.join(' '), foamNumber(density));
}

// A face's area along its normal, out of the fluid for a boundary face.
std::array<double, 3> outward(const gf::core::PolyMesh &mesh, int face)
{
    const std::vector<int> &loop = mesh.faces[size_t(face)];
    const std::array<double, 3> &o = mesh.points[size_t(loop[0])];
    std::array<double, 3> area{};
    for (size_t n = 1; n + 1 < loop.size(); ++n) {
        const std::array<double, 3> &a = mesh.points[size_t(loop[n])], &b = mesh.points[size_t(loop[n + 1])];
        for (size_t d = 0; d < 3; ++d) {
            const size_t e = (d + 1) % 3, h = (d + 2) % 3;
            area[d] += 0.5 * ((a[e] - o[e]) * (b[h] - o[h]) - (a[h] - o[h]) * (b[e] - o[e]));
        }
    }
    return area;
}

// The mean of a face's corners.
std::array<double, 3> middle(const gf::core::PolyMesh &mesh, int face)
{
    const std::vector<int> &loop = mesh.faces[size_t(face)];
    std::array<double, 3> c{};
    for (int p : loop)
        for (size_t d = 0; d < 3; ++d)
            c[d] += mesh.points[size_t(p)][d] / double(loop.size());
    return c;
}

} // namespace

FlowCase flowCase(const gf::core::Setup &setup, const gf::core::PolyMesh &mesh, QString *error, Line line)
{
    FlowCase out;
    const bool openCfd = line == Line::OpenCfd;
    if (openCfd)
        out.solver = setup.steps.size() == 1 && setup.steps.front().overTime ? "pimpleFoam" : "simpleFoam", out.forceFile = "force.dat";
    auto refuse = [&](const QString &why) {
        *error = why;
        return FlowCase{};
    };
    const QString solver = QString("OpenFOAM's incompressible solver (%1)").arg(out.solver);

    // The analysis: one flow step.
    if (setup.steps.size() != 1)
        return refuse(QString("%1 solves one flow step; the set-up has %2").arg(solver).arg(setup.steps.size()));
    const gf::core::AnalysisStep &step = setup.steps.front();
    if (step.kind != "flow")
        return refuse(QString("%1 solves a flow step; \"%2\" is %3").arg(solver, step.name, step.kind));
    if (step.inlets.empty())
        return refuse(QString("%1 needs an inlet; the step has none").arg(solver));
    if (step.outlets.empty())
        return refuse(QString("%1 needs an outlet; the step has none").arg(solver));

    // The fluid: one material, its viscosity and density.
    std::set<QString> used;
    for (const auto &[group, material] : setup.assign)
        used.insert(material);
    if (used.empty() && setup.materials.size() == 1)
        used.insert(setup.materials.front().name);
    if (used.size() != 1)
        return refuse(QString("%1 here takes one fluid; the set-up uses %2 materials").arg(solver).arg(used.size()));
    const gf::core::Material *fluid = setup.material(*used.begin());
    if (!fluid)
        return refuse(QString("no material \"%1\"").arg(*used.begin()));
    const auto value = [&](const char *key) -> std::optional<double> {
        const auto it = fluid->values.find(key);
        return it == fluid->values.end() ? std::nullopt : std::optional<double>(it->second);
    };
    const std::optional<double> nu = value("KinematicViscosity"), rho = value("Density");
    if (!nu)
        return refuse(QString("\"%1\" needs its kinematic viscosity (KinematicViscosity) for a flow").arg(fluid->name));
    if (!rho || !(*rho > 0))
        return refuse(QString("\"%1\" needs its density, which gives the pressure back from the solver's pressure "
                              "over density")
                          .arg(fluid->name));

    const std::optional<gf::core::OverTime> &over = step.overTime;
    if (over) {
        // As long as asked at most, and a whole number to each time kept.
        out.timeStep = over->keepEvery / std::ceil(over->keepEvery / over->timeStep - 1e-9);
        out.said << QString("over time, from " + QString(over->fromSteady ? "the steady flow of its first moment" : "rest") + ": %1 s, %2 of at most %3 s, the first a tenth of it, kept every %4 s")
                        .arg(foamNumber(over->duration),
                             over->largestCourant ? QString("in steps cut to a Courant number of about %1,")
                                                        .arg(foamNumber(*over->largestCourant))
                                                  : QString("in steps"),
                             foamNumber(out.timeStep), foamNumber(over->keepEvery));
    }

    // Units: SI in the case.
    const bool millimetres = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const double toMetres = millimetres ? 1e-3 : 1, toPascals = millimetres ? 1e6 : 1;
    const double toSquareMetres = toMetres * toMetres, toKilogramsPerCubicMetre = millimetres ? 1e12 : 1;
    out.density = *rho * toKilogramsPerCubicMetre;

    // A turbulence model's own: k, omega and the eddy viscosity nut. At an
    // inlet from its intensity I and viscosity ratio r, k = 3/2 (U I)^2 and
    // omega = k / (r nu); the fluid starts as the first inlet's.
    out.turbulence = step.turbulence;
    const bool turbulent = !step.turbulence.isEmpty();
    const double nuSi = *nu * toSquareMetres;
    if (turbulent)
        out.velocityResidual = kTurbulentVelocityResidual;
    std::map<QString, QString> kinetic, rate, eddy;  // patch -> its entry
    double k0 = 0, omega0 = 0;
    auto uniform = [](const char *type, double v) {
        return QString("        type            %1;\n        value           uniform %2;\n").arg(type, foamNumber(v));
    };
    auto returning = [](double v) {
        return QString("        type            inletOutlet;\n        inletValue      uniform %1;\n"
                       "        value           uniform %1;\n").arg(foamNumber(v));
    };

    // The pressure solved about: the outlets' own, or halfway between the
    // least and the most of them.
    double least = INFINITY, most = -INFINITY;
    for (const gf::core::Outlet &o : step.outlets) {
        least = std::min(least, o.pressure * toPascals / out.density);
        most = std::max(most, o.pressure * toPascals / out.density);
    }
    out.referencePressure = least > most ? 0 : least == most ? least : least + (most - least) / 2;

    // Each patch's condition: inlet, outlet, symmetry, else wall.
    std::map<QString, QString> velocity, pressure;  // patch -> its entry
    // An inlet's share over time as OpenFOAM's table of (time value) pairs,
    // times `scale` and `more` added; straight between them, as ours.
    auto tableOf = [&](const gf::core::Inlet &in, double scale, double more) {
        QString pairs = "table\n        (\n";
        for (const auto &[time, share] : gf::core::unrolled(in.share, over->duration))
            pairs += QString("            (%1 %2)\n").arg(foamNumber(time), foamNumber(share * scale + more));
        return pairs + "        )";
    };
    // What comes in with an inlet that varies: `value` times its share to a
    // power. The swirls keep their size, which the duct before the inlet
    // sets, and are the same part of the speed: k goes with the speed
    // squared, omega with the speed. In ten straight pieces between the
    // points; never under a hundredth of the speed, as k over omega has to be
    // a number.
    auto following = [&](const gf::core::Inlet &in, double value, int power) {
        const auto points = gf::core::unrolled(in.share, over->duration);
        auto at = [&](double share) { return foamNumber(value * std::pow(std::max(share, 0.01), power)); };
        QString pairs;
        for (size_t n = 0; n < points.size(); ++n) {
            const int pieces = n > 0 && points[n][1] != points[n - 1][1] ? 10 : 1;
            for (int k = 1; k <= pieces; ++k) {
                const double part = double(k) / pieces;
                const auto &from = points[n > 0 ? n - 1 : 0];
                pairs += QString("            (%1 %2)\n").arg(foamNumber(k == pieces ? points[n][0] : from[0] + part * (points[n][0] - from[0])),
                                                             at(k == pieces ? points[n][1] : from[1] + part * (points[n][1] - from[1])));
            }
        }
        return QString("        type            uniformFixedValue;\n        uniformValue    table\n        (\n%1        );\n"
                       "        value           uniform %2;\n").arg(pairs, at(points.front()[1]));
    };
    auto sayShare = [&](const gf::core::Inlet &in) {
        if (!in.share.points.empty())
            out.said << QString("%1: that times a share given at %2 times, up to %3 s, %4")
                            .arg(in.group).arg(in.share.points.size())
                            .arg(foamNumber(in.share.points.back()[0]), in.share.repeats ? "again and again" : "and held from there");
    };
    for (const gf::core::Inlet &in : step.inlets) {
        const gf::core::Group *g = setup.group(in.group);
        if (!g)
            return refuse(QString("no group \"%1\"").arg(in.group));
        if (in.totalPressure) {
            // From still fluid at p0: the pressure on the face p0 less half
            // the speed squared, the velocity free along the normal.
            const double kinematic = *in.totalPressure * toPascals / out.density;
            for (int f : g->faces) {
                velocity[patchOf(f)] = "        type            pressureInletOutletVelocity;\n"
                                       "        value           uniform (0 0 0);\n";
                if (!in.share.points.empty())
                    pressure[patchOf(f)] = QString("        type            uniformTotalPressure;\n        p0              %1;\n"
                                                   "        value           uniform %2;\n")
                                               .arg(tableOf(in, kinematic, -out.referencePressure),
                                                    foamNumber(kinematic * in.share.points.front()[1] - out.referencePressure));
                else
                    pressure[patchOf(f)] = QString("        type            totalPressure;\n        p0              uniform %1;\n"
                                               "        value           uniform %1;\n")
                                           .arg(foamNumber(kinematic - out.referencePressure));
                out.inlets << patchOf(f);
            }
            out.said << QString("%1: an inlet, from still fluid at a total pressure of %2 Pa (%3 m^2/s^2 over the density)")
                            .arg(in.group, foamNumber(*in.totalPressure * toPascals), foamNumber(kinematic));
            sayShare(in);
            continue;
        }
        const double speed = in.speed * toMetres;
        // Shut (firstMoment), its swirls are next to none: k over omega has to be a number.
        const double k = 1.5 * std::pow(std::max(speed, 1e-6) * in.turbulenceIntensity, 2), omega = k / (in.viscosityRatio * nuSi);
        if (k0 == 0)
            k0 = k, omega0 = omega;
        for (int f : g->faces) {
            // OpenCFD's flowRateInletVelocity takes no mean speed; its
            // surfaceNormalFixedValue is along the normal out of the fluid.
            velocity[patchOf(f)] = (openCfd ? QString("        type            surfaceNormalFixedValue;\n"
                                                      "        refValue        uniform -%1;\n")
                                                  + (in.share.points.empty() ? QString() : "        ramp            " + tableOf(in, 1, 0) + ";\n")
                                            : QString("        type            flowRateInletVelocity;\n"
                                                      "        meanVelocity    %1;\n"))
                                           .arg(openCfd || in.share.points.empty() ? foamNumber(speed) : tableOf(in, speed, 0))
                                       + "        value           uniform (0 0 0);\n";
            pressure[patchOf(f)] = "        type            zeroGradient;\n";
            out.inlets << patchOf(f);
            kinetic[patchOf(f)] = in.share.points.empty() ? uniform("fixedValue", k) : following(in, k, 2);
            rate[patchOf(f)] = in.share.points.empty() ? uniform("fixedValue", omega) : following(in, omega, 1);
            eddy[patchOf(f)] = uniform("calculated", 0);
        }
        out.said << QString("%1: an inlet, the fluid coming in at %2 m/s along each face's normal")
                        .arg(in.group, foamNumber(speed));
        sayShare(in);
        if (turbulent)
            out.said << QString("%1: its turbulence %2 % of the speed, its eddy viscosity %3 times the fluid's (k %4 m^2/s^2, "
                                "omega %5 1/s)")
                            .arg(in.group, foamNumber(100 * in.turbulenceIntensity), foamNumber(in.viscosityRatio))
                            .arg(k, 0, 'g', 4).arg(omega, 0, 'g', 4);
    }
    for (const gf::core::Outlet &o : step.outlets) {
        const gf::core::Group *g = setup.group(o.group);
        if (!g)
            return refuse(QString("no group \"%1\"").arg(o.group));
        const double kinematic = o.pressure * toPascals / out.density;
        for (int f : g->faces) {
            velocity[patchOf(f)] = "        type            zeroGradient;\n";
            pressure[patchOf(f)] =
                QString("        type            fixedValue;\n        value           uniform %1;\n")
                    .arg(foamNumber(kinematic - out.referencePressure));
            out.outlets << patchOf(f);
            kinetic[patchOf(f)] = returning(k0);
            rate[patchOf(f)] = returning(omega0);
            eddy[patchOf(f)] = uniform("calculated", 0);
        }
        out.said << QString("%1: an outlet, at %2 Pa (%3 m^2/s^2 over the density)")
                        .arg(o.group, foamNumber(o.pressure * toPascals), foamNumber(kinematic));
    }
    for (const QString &name : step.symmetryPlanes) {
        const gf::core::Group *g = setup.group(name);
        if (!g)
            return refuse(QString("no group \"%1\"").arg(name));
        for (int f : g->faces) {
            velocity[patchOf(f)] = pressure[patchOf(f)] = "        type            symmetry;\n";
            kinetic[patchOf(f)] = rate[patchOf(f)] = eddy[patchOf(f)] = velocity[patchOf(f)];
            out.patchTypes[patchOf(f)] = "symmetry";
        }
        out.said << QString("%1: a plane of symmetry, the fluid sliding along it").arg(name);
    }
    // An inlet as a long duct of its shape gives it: a speed for each face,
    // into the fluid, 0 at the walls beside it.
    for (const gf::core::Inlet &in : step.inlets) {
        if (!in.developed)
            continue;
        QStringList patches, walls;
        for (int f : setup.group(in.group)->faces)
            patches << patchOf(f);
        for (const gf::core::PolyPatch &patch : mesh.patches)
            if (!velocity.count(patch.name))
                walls << patch.name;
        QString why;
        const std::map<QString, std::vector<double>> shares = developedProfile(mesh, patches, walls, &why);
        if (!why.isEmpty())
            return refuse(QString("%1: %2").arg(in.group, why));
        for (const gf::core::PolyPatch &patch : mesh.patches) {
            const auto it = shares.find(patch.name);
            if (it == shares.end())
                continue;
            const bool varies = !in.share.points.empty();
            QString list = QString("%1\n(\n").arg(patch.size), centres = list, along = list;
            for (int f = 0; f < patch.size; ++f) {
                std::array<double, 3> n = outward(mesh, patch.start + f);
                const double size = std::hypot(n[0], n[1], n[2]);
                for (double &x : n)
                    x *= size > 0 ? -it->second[size_t(f)] * in.speed * toMetres / size : 0;
                along += foamNumber(-it->second[size_t(f)] * in.speed * toMetres) + '\n';
                const std::array<double, 3> c = middle(mesh, patch.start + f);
                centres += QString("(%1 %2 %3)\n").arg(foamNumber(c[0] * toMetres), foamNumber(c[1] * toMetres), foamNumber(c[2] * toMetres));
                list += QString("(%1 %2 %3)\n").arg(foamNumber(n[0]), foamNumber(n[1]), foamNumber(n[2]));
            }
            if (!varies)
                velocity[patch.name] = "        type            fixedValue;\n        value           nonuniform List<vector>\n" + list + ");\n";
            else if (openCfd)
                velocity[patch.name] = "        type            surfaceNormalFixedValue;\n        refValue        nonuniform List<scalar>\n" + along
                                       + ");\n        ramp            " + tableOf(in, 1, 0) + ";\n        value           uniform (0 0 0);\n";
            else {
                // The Foundation has no such ramp: its mapped condition, a
                // field at each time, straight between them, each face taking
                // the nearest of the points given, its own middle.
                const QString data = "constant/boundaryData/" + patch.name + '/';
                velocity[patch.name] = "        type            timeVaryingMappedFixedValue;\n        mapMethod       nearest;\n"
                                       "        value           uniform (0 0 0);\n";
                out.files[data + "points"] = centres + ")\n";
                for (const auto &[time, share] : gf::core::unrolled(in.share, over->duration)) {
                    QString field = QString("%1\n(\n").arg(patch.size);
                    for (int f = 0; f < patch.size; ++f) {
                        std::array<double, 3> n = outward(mesh, patch.start + f);
                        const double size = std::hypot(n[0], n[1], n[2]);
                        for (double &x : n)
                            x *= size > 0 ? -share * it->second[size_t(f)] * in.speed * toMetres / size : 0;
                        field += QString("(%1 %2 %3)\n").arg(foamNumber(n[0]), foamNumber(n[1]), foamNumber(n[2]));
                    }
                    out.files[data + foamNumber(time) + "/U"] = field + ")\n";
                }
            }
        }
        out.said << QString("%1: that is its mean speed, spread as fully developed laminar flow is over an inlet of its shape")
                        .arg(in.group);
    }
    QString u, p, k, omega, nut;
    for (const gf::core::PolyPatch &patch : mesh.patches) {
        if (!velocity.count(patch.name)) {
            velocity[patch.name] = "        type            noSlip;\n";
            pressure[patch.name] = "        type            zeroGradient;\n";
            out.patchTypes[patch.name] = "wall";
            out.walls << patch.name;
            // Spalding's law for the eddy viscosity: one curve from the wall
            // out, so the first cell may be thin or thick (drivaerFastback).
            kinetic[patch.name] = uniform("kqRWallFunction", k0);
            rate[patch.name] = uniform("omegaWallFunction", omega0);
            eddy[patch.name] = uniform("nutUSpaldingWallFunction", 0);
        }
        for (auto &[into, from] : {std::pair{&k, &kinetic}, std::pair{&omega, &rate}, std::pair{&nut, &eddy}})
            *into += QString("    %1\n    {\n%2    }\n").arg(patch.name, (*from)[patch.name]);
        u += QString("    %1\n    {\n%2    }\n").arg(patch.name, velocity[patch.name]);
        p += QString("    %1\n    {\n%2    }\n").arg(patch.name, pressure[patch.name]);
    }
    for (const QStringList *list : {&out.inlets, &out.outlets})
        for (const QString &name : *list)
            if (std::none_of(mesh.patches.begin(), mesh.patches.end(),
                             [&](const gf::core::PolyPatch &x) { return x.name == name; }))
                return refuse(QString("the mesh has no patch %1, which the set-up names").arg(name));
    out.inlets.sort();
    out.outlets.sort();
    if (!out.walls.isEmpty())
        out.said << QString("every other face a wall, the fluid still on it (%1)").arg(out.walls.join(", "));

    // The Reynolds number: of an inlet its walls touch, by its hydraulic
    // diameter; where they touch none, of the walls as a body in the stream.
    {
        using Edge = std::pair<int, int>;
        std::set<Edge> wallEdges;
        std::array<double, 3> low{INFINITY, INFINITY, INFINITY}, high{-INFINITY, -INFINITY, -INFINITY};
        auto edges = [&](const QString &patch, auto &&each) {
            for (const gf::core::PolyPatch &x : mesh.patches)
                if (x.name == patch)
                    for (int f = x.start; f < x.start + x.size; ++f)
                        for (size_t n = 0; n < mesh.faces[size_t(f)].size(); ++n) {
                            const std::vector<int> &loop = mesh.faces[size_t(f)];
                            each(loop, n, Edge(std::minmax(loop[n], loop[(n + 1) % loop.size()])));
                        }
        };
        for (const QString &wall : out.walls)
            edges(wall, [&](const std::vector<int> &loop, size_t n, const Edge &e) {
                wallEdges.insert(e);
                for (int d = 0; d < 3; ++d) {
                    low[d] = std::min(low[d], mesh.points[size_t(loop[n])][d]);
                    high[d] = std::max(high[d], mesh.points[size_t(loop[n])][d]);
                }
            });
        bool touched = false;
        double fastest = 0;
        for (const gf::core::Inlet &in : step.inlets) {
            double area = 0, wetted = 0;
            for (int f : setup.group(in.group)->faces)
                edges(patchOf(f), [&](const std::vector<int> &loop, size_t n, const Edge &e) {
                    const std::array<double, 3> &a = mesh.points[size_t(e.first)], &b = mesh.points[size_t(e.second)];
                    if (wallEdges.count(e))
                        wetted += std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
                    if (n == 0 || n + 1 >= loop.size())
                        return;
                    const std::array<double, 3> &o = mesh.points[size_t(loop[0])], &p = mesh.points[size_t(loop[n])],
                                                &q = mesh.points[size_t(loop[n + 1])];
                    std::array<double, 3> c;
                    for (int d = 0; d < 3; ++d) {
                        const int i = (d + 1) % 3, j = (d + 2) % 3;
                        c[d] = (p[i] - o[i]) * (q[j] - o[j]) - (p[j] - o[j]) * (q[i] - o[i]);
                    }
                    area += 0.5 * std::hypot(c[0], c[1], c[2]);
                });
            fastest = std::max(fastest, in.speed * toMetres);
            if (wetted > 0) {
                touched = true;
                out.reynolds = std::max(out.reynolds, in.speed * toMetres * 4 * area / wetted * toMetres / nuSi);
            }
        }
        if (!touched && !out.walls.isEmpty()) {
            out.body = true;
            out.reynolds = fastest * std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]}) * toMetres / nuSi;
        }
        if (out.reynolds > 0)
            out.said << QString("Reynolds number about %1, by %2")
                            .arg(QString::number(out.reynolds, 'g', 3),
                                 out.body ? QString("the largest extent of the walls in the stream")
                                          : QString("the inlet's hydraulic diameter"));
    }

    // The force on each group whose faces are all walls. A face with no
    // patch has no fluid on it (a block's underside, on the ground): no
    // force there, and none lost for the rest.
    auto wet = [&](int f) {
        return std::any_of(mesh.patches.begin(), mesh.patches.end(),
                           [&](const gf::core::PolyPatch &x) { return x.name == patchOf(f); });
    };
    QString forces;
    for (const gf::core::Group &g : setup.groups) {
        QStringList patches;
        for (int f : g.faces)
            if (out.walls.contains(patchOf(f)))
                patches << patchOf(f);
        if (patches.isEmpty() || patches.size() != std::count_if(g.faces.begin(), g.faces.end(), wet))
            continue;
        out.forces.push_back({g.name, QString("force%1").arg(out.forces.size() + 1)});
        // What the pressure solved about does to it: that times the area,
        // out of the fluid.
        for (const gf::core::PolyPatch &x : mesh.patches) {
            if (!patches.contains(x.name))
                continue;
            for (int k = x.start; k < x.start + x.size; ++k) {
                const std::array<double, 3> area = outward(mesh, k);
                for (size_t d = 0; d < 3; ++d)
                    out.forces.back().reference[d] += area[d] * toMetres * toMetres * out.referencePressure * out.density;
            }
        }
        forces += forceOn(out.forces.back().function, patches, out.density);
    }

    out.files["0/U"] = foamHeader("volVectorField", "0", "U")
                       + "dimensions      [0 1 -1 0 0 0 0];\n\ninternalField   uniform (0 0 0);\n\nboundaryField\n{\n" + u
                       + "}\n";
    out.files["0/p"] = foamHeader("volScalarField", "0", "p",
                                  QString("the pressure over the density, m^2/s^2, as the incompressible solver takes it, "
                                          "less %1 (added to the results)")
                                      .arg(foamNumber(out.referencePressure)))
                       + "dimensions      [0 2 -2 0 0 0 0];\n\ninternalField   uniform 0;\n\nboundaryField\n{\n" + p
                       + "}\n";
    const QString properties = openCfd ? "transportProperties" : "physicalProperties";
    out.files["constant/" + properties] =
        foamHeader("dictionary", "constant", properties)
        + QString("// Fluid \"%1\"; its density, %2 kg/m^3, is GridForge's, not the solver's.\n"
                  "%4\nnu              %3;\n")
              .arg(gf::core::oneLine(fluid->name), foamNumber(out.density), foamNumber(*nu * toSquareMetres),
                   openCfd ? "transportModel  Newtonian;" : "viscosityModel  constant;");
    const QString transport = openCfd ? "turbulenceProperties" : "momentumTransport";
    out.files["constant/" + transport] =
        foamHeader("dictionary", "constant", transport)
        + (turbulent ? QString("simulationType  RAS;\n\nRAS\n{\n    %1kOmegaSST;\n    turbulence      on;\n}\n")
                           .arg(openCfd ? "RASModel        " : "model           ")
                     : QString("simulationType  laminar;\n"));
    if (turbulent) {
        auto field = [](const char *name, const QString &dimensions, double v, const QString &patches) {
            return foamHeader("volScalarField", "0", name)
                   + QString("dimensions      %1;\n\ninternalField   uniform %2;\n\nboundaryField\n{\n%3}\n")
                         .arg(dimensions, foamNumber(v), patches);
        };
        out.files["0/k"] = field("k", "[0 2 -2 0 0 0 0]", k0, k);
        out.files["0/omega"] = field("omega", "[0 0 -1 0 0 0 0]", omega0, omega);
        out.files["0/nut"] = field("nut", "[0 2 -1 0 0 0 0]", 0, nut);
        // How the mesh fits the wall function, at the end.
        forces += "    yPlus\n    {\n        type            yPlus;\n"
                  "        libs            (\"libfieldFunctionObjects.so\");\n"
                  "        writeControl    writeTime;\n    }\n";
        out.said << QString("turbulent, by %1; the flow at the walls by Spalding's law").arg(step.turbulence);
    }
    out.files["system/controlDict"] =
        foamHeader("dictionary", "system", "controlDict")
        + (openCfd ? "application     " + out.solver + ";\n\n" : "solver          incompressibleFluid;\n\n")
        // Over time the first step is a tenth of the rest, growing from there:
        // a flow set off at once was half a step late for good (a pipe from
        // rest). The step is cut by its Courant number only if that is asked,
        // and always so that the times kept are landed on.
        + (over ? QString("startFrom       startTime;\nstartTime       0;\n"
                          "stopAt          endTime;\nendTime         %1;\ndeltaT          %2;\n"
                          "writeControl    adjustableRunTime;\nwriteInterval   %3;\npurgeWrite      0;\n"
                          "adjustTimeStep  yes;\nmaxCo           %4;\nmaxDeltaT       %5;\n"
                          "timeFormat      general;\ntimePrecision   10;\n")
                      .arg(foamNumber(over->duration), foamNumber(out.timeStep / 10), foamNumber(over->keepEvery),
                           foamNumber(over->largestCourant.value_or(1e6)), foamNumber(out.timeStep))
                : QString("startFrom       startTime;\nstartTime       0;\n"
                          "stopAt          endTime;\nendTime         %1;\ndeltaT          1;\n"
                          "writeControl    timeStep;\nwriteInterval   %1;\npurgeWrite      0;\n"
                          "timeFormat      general;\ntimePrecision   6;\n")
                      .arg(step.iterations))
        + QString("writeFormat     ascii;\nwritePrecision  17;\nwriteCompression off;\nrunTimeModifiable false;\n\n"
                  "functions\n{\n%1%2%3%4%5}\n")
              .arg(surfaceValue("inletPressure", out.inlets, "areaAverage", "p", line),
                   surfaceValue("outletPressure", out.outlets, "areaAverage", "p", line),
                   surfaceValue("inletFlowRate", out.inlets, "sum", "phi", line),
                   surfaceValue("outletFlowRate", out.outlets, "sum", "phi", line), forces);
    out.files["system/fvSchemes"] = foamHeader("dictionary", "system", "fvSchemes")
                                    // Over time the turbulence is solved first order in
                                    // time, and the correction for skewed cells limited in
                                    // it. Second order and unlimited, omega ran away inside
                                    // a square cylinder's wake at the start, unsaid
                                    // (18169 cells, 2026-12-24); either alone stopped it.
                                    + QString("ddtSchemes\n{\n    default         %1;\n%2}\n\n")
                                          .arg(over ? "backward" : "steadyState",
                                               over && turbulent ? "    ddt(k)          Euler;\n    ddt(omega)      Euler;\n" : "")
                                      // linearUpwind's gradient by least squares: on the
                                      // polyhedral dual's skewed cells Gauss linear's put
                                      // the pipe's pressure gradient 1.4 % over
                                      // Hagen-Poiseuille, least squares 0.3 % under
                                      // (0.7 mm, Re 100; 2026-12-13).
                                      // Turbulent, the convection's limited: unlimited it
                                      // blew up in 15 iterations on wall cells 300 times as
                                      // wide as thick (a pipe at Re 1e5; 2026-12-23). Not
                                      // grad(U) itself, which the turbulence model makes its
                                      // k from: limited too, the wall's friction there came
                                      // out 14 % lower, and converged.
                                      + QString("gradSchemes\n{\n    default         Gauss linear;\n    grad(U)         leastSquares;\n%1}\n\n")
                                            .arg(turbulent ? "    limited         cellLimited leastSquares 1;\n" : "")
                                      + "divSchemes\n{\n    default         none;\n"
                                      + QString("    div(phi,U)      %1Gauss linearUpwind %2;\n").arg(over ? "" : "bounded ", turbulent ? "limited" : "grad(U)")
                                      + (turbulent ? QString("    div(phi,k)      %1Gauss limitedLinear 1;\n"
                                                             "    div(phi,omega)  %1Gauss limitedLinear 1;\n").arg(over ? "" : "bounded ")
                                                   : QString())
                                      + "    div((nuEff*dev2(T(grad(U))))) Gauss linear;\n}\n\n"
                                      "laplacianSchemes\n{\n    default         Gauss linear corrected;\n"
                                      + (over && turbulent ? "    laplacian(DkEff,k) Gauss linear limited corrected 0.33;\n"
                                                             "    laplacian(DomegaEff,omega) Gauss linear limited corrected 0.33;\n"
                                                           : "")
                                      + "}\n\n"
                                      "interpolationSchemes\n{\n    default         linear;\n}\n\n"
                                      "snGradSchemes\n{\n    default         corrected;\n}\n"
                                    + (turbulent ? "\nwallDist\n{\n    method          meshWave;\n}\n" : "");
    out.files["system/fvSolution"] =
        foamHeader("dictionary", "system", "fvSolution")
        + QString("solvers\n{\n    p\n    {\n        solver          GAMG;\n        tolerance       1e-08;\n"
                  "        relTol          0.05;\n        smoother        %3;\n    }\n\n"
                  "    %4\n    {\n        solver          smoothSolver;\n        smoother        symGaussSeidel;\n"
                  "        tolerance       1e-09;\n        relTol          0.1;\n    }\n}\n\n"
                  "SIMPLE\n{\n    nNonOrthogonalCorrectors 1;\n    consistent      yes;\n\n"
                  "    residualControl\n    {\n        p               %1;\n        U               %2;\n%5    }\n}\n\n"
                  "relaxationFactors\n{\n    equations\n    {\n        U               %7;\n"
                  "        \".*\"            %6;\n    }\n}\n")
              .arg(foamNumber(out.pressureResidual), foamNumber(out.velocityResidual),
                   turbulent ? "DICGaussSeidel" : "GaussSeidel", turbulent ? "\"(U|k|omega)\"" : "U",
                   turbulent ? QString("        \"(k|omega)\"     %1;\n").arg(foamNumber(kTurbulenceResidual)) : QString(),
                   turbulent ? "0.5" : "0.9", turbulent ? "0.7" : "0.9");
    if (over)
        // Solved to its end at every step: what is left over in one is in
        // the next. No relaxation: it is a wrong answer in time (a pipe from
        // rest 10 % behind with 0.9). Each step is gone over again until it
        // starts from what it ends in: one pass carries the fluid with the
        // last step's flow, first order in time whatever the scheme, and a
        // cylinder's lift comes out a quarter over (docs/flow-over-time.md).
        // Each OpenFOAM has its own name for the control, and passes over the
        // other's in silence: every step then took all 20. The turbulence is
        // solved in every pass, not the last alone as OpenFOAM would: else
        // each step has the last one's eddy viscosity.
        out.files["system/fvSolution"] =
            foamHeader("dictionary", "system", "fvSolution")
            + "solvers\n{\n    \"p.*\"\n    {\n        solver          GAMG;\n        tolerance       1e-08;\n"
              "        relTol          0.01;\n        smoother        " + (turbulent ? "DICGaussSeidel" : "GaussSeidel") + ";\n    }\n\n"
              "    " + (turbulent ? "\"(U|k|omega).*\"" : "\"U.*\"") + "\n    {\n        solver          smoothSolver;\n        smoother        symGaussSeidel;\n"
              "        tolerance       1e-09;\n        relTol          0.1;\n    }\n}\n\n"
              "PIMPLE\n{\n    nOuterCorrectors 20;\n    nCorrectors     2;\n    nNonOrthogonalCorrectors 1;\n"
            + (turbulent ? "    turbOnFinalIterOnly no;\n" : "") + "\n    "
            + QString(openCfd ? "residualControl" : "outerCorrectorResidualControl")
            + "\n    {\n        U\n        {\n            tolerance       0.001;\n"
              "            relTol          0;\n        }\n        p\n        {\n            tolerance       0.01;\n"
              "            relTol          0;\n        }\n    }\n}\n\n"
              "relaxationFactors\n{\n    equations\n    {\n        \".*\"            1;\n    }\n}\n";
    error->clear();
    return out;
}

QString reynoldsWords(const FlowCase &flow)
{
    if (!flow.turbulence.isEmpty() || !(flow.reynolds > (flow.body ? kLaminarBody : kLaminarChannel)))
        return {};
    return QString("solved as laminar at a Reynolds number of about %1, where %2. The pressure drop and the friction can be "
                   "many times too small: choose the turbulence model in the flow step's Properties")
        .arg(QString::number(flow.reynolds, 'g', 3),
             flow.body ? QString("the stream behind a body sheds eddies (from about %1 for a sphere, less for a cylinder)")
                             .arg(kLaminarBody)
                       : QString("a pipe's flow turns turbulent (from about %1)").arg(kLaminarChannel));
}

QString speedWords(const FlowCase &flow, double fastest)
{
    // A gas, told by its density. Mach 0.3 in air is about 100 m/s, where
    // its density has changed by some 5 %.
    if (flow.density >= 50 || !(fastest > 100))
        return {};
    return QString("the fluid reaches %1 m/s, and it is solved as incompressible: a gas changes its density by more than about "
                   "5 % above Mach 0.3 (about 100 m/s in air), which is left out here")
        .arg(QString::number(fastest, 'g', 3));
}

std::vector<std::pair<double, double>> surfaceValues(const QByteArray &text)
{
    std::vector<std::pair<double, double>> out;
    for (const QByteArray &line : text.split('\n')) {
        const QByteArray t = line.trimmed();
        if (t.isEmpty() || t.startsWith('#'))
            continue;
        const QList<QByteArray> words = t.simplified().split(' ');
        bool a = false, b = false;
        const double time = words.value(0).toDouble(&a), value = words.value(1).toDouble(&b);
        if (a && b)
            out.emplace_back(time, value);
    }
    return out;
}

std::vector<ForceValue> forceValues(const QByteArray &text)
{
    std::vector<ForceValue> out;
    for (QByteArray line : text.split('\n')) {
        if (line.trimmed().startsWith('#'))
            continue;
        // "138 ((px py pz) (vx vy vz)) ((...) (...))": the numbers in order.
        line.replace('(', ' ').replace(')', ' ');
        const QList<QByteArray> words = line.simplified().split(' ');
        // The time, two forces and two moments; or, OpenCFD's, the time, the
        // whole force and its two parts.
        if (words.size() != 13 && words.size() != 10)
            continue;
        const int from = words.size() == 10 ? 4 : 1;
        ForceValue v;
        bool ok = false, all = true;
        v.time = words[0].toDouble(&ok), all = all && ok;
        for (int k = 0; k < 3; ++k) {
            v.pressure[k] = words[from + k].toDouble(&ok), all = all && ok;
            v.friction[k] = words[from + 3 + k].toDouble(&ok), all = all && ok;
        }
        if (all)
            out.push_back(v);
    }
    return out;
}

std::vector<WallDistance> wallDistances(const QByteArray &text, bool overTime)
{
    std::vector<WallDistance> out;
    std::vector<int> times;  // how many each patch's average is the mean of
    double last = -1;
    for (const QByteArray &line : text.split('\n')) {
        const QList<QByteArray> words = line.simplified().split(' ');
        if (words.size() != 5 || words[0].startsWith('#'))
            continue;
        bool a = false, b = false, c = false, d = false;
        const double time = words[0].toDouble(&a);
        const WallDistance w{QString::fromUtf8(words[1]), words[2].toDouble(&b), words[3].toDouble(&c), words[4].toDouble(&d)};
        if (!a || !b || !c || !d)
            continue;
        if (overTime) {
            const auto had = std::find_if(out.begin(), out.end(), [&](const WallDistance &x) { return x.patch == w.patch; });
            if (!(time > 0))
                continue;
            if (had == out.end()) {
                out.push_back(w);
                times.push_back(1);
                continue;
            }
            int &n = times[size_t(had - out.begin())];
            had->least = std::min(had->least, w.least);
            had->most = std::max(had->most, w.most);
            had->average += (w.average - had->average) / ++n;
            continue;
        }
        if (time != last)
            out.clear();
        last = time;
        out.push_back(w);
    }
    return out;
}

double omegaOverItsSources(const FieldFile &omega, const QStringList &walls, const QStringList &inlets)
{
    auto largest = [](const std::vector<double> &x) {
        double most = 0;
        for (const double v : x)
            most = std::isfinite(v) ? std::max(most, v) : INFINITY;
        return most;
    };
    double source = 0;
    for (const QString &patch : walls + inlets)
        if (const auto it = omega.patches.find(patch); it != omega.patches.end())
            source = std::max(source, largest(it->second.data));
    return source > 0 ? largest(omega.internal.data) / source : 0;
}

WallWords wallWords(const std::vector<WallDistance> &walls)
{
    if (walls.empty())
        return {};
    // The wall that fits worst speaks for the mesh: one too coarse, else one
    // between the two ways, else the one furthest out.
    auto rank = [](const WallDistance &w) {
        const double y = w.average;
        return y > kWallLawTo ? 2 : y > kResolvedTo && y < kWallLawFrom ? 1 : 0;
    };
    const WallDistance &w = *std::max_element(walls.begin(), walls.end(), [&](const WallDistance &a, const WallDistance &b) {
        return std::pair(rank(a), a.average) < std::pair(rank(b), b.average);
    });
    auto n = [](double x) { return QString::number(x, 'g', 3); };
    WallWords out;
    out.text = QString("the mesh at the walls: y+ %1 on average on %2 (%3 to %4), ").arg(n(w.average), w.patch, n(w.least), n(w.most));
    // Right on average, and past the law in places, those where the flow is
    // fastest along its wall (review 2026-12-26).
    const WallDistance &past = *std::max_element(walls.begin(), walls.end(), [](const WallDistance &a, const WallDistance &b) { return a.most < b.most; });
    const bool inPlaces = rank(w) == 0 && past.most > kWallLawTo;
    out.warning = rank(w) > 0 || inPlaces;
    if (w.average <= kResolvedTo)
        out.text += "fine enough to resolve the flow at the wall";
    else if (w.average < kWallLawFrom)
        out.text += QString("too coarse to resolve the flow at the wall (%1 or less) and too fine for the wall law (%2 to %3): "
                            "the friction may come out %4, as it does in a straight pipe; a first layer about %5 times as "
                            "thick suits the wall law")
                        .arg(n(kResolvedTo), n(kWallLawFrom), n(kWallLawTo),
                             w.average < 5 ? QString("up to 10 % low") : QString("up to 30 % high"),
                             QString::number(40 / w.average, 'g', 2));
    else if (w.average <= kWallLawTo)
        out.text += QString("right for the wall law, which stands in for the flow closest to the wall (%1 to %2)")
                        .arg(n(kWallLawFrom), n(kWallLawTo));
    else
        out.text += QString("too coarse, over the %1 the wall law holds to: the friction and the drag are not to be trusted; "
                            "add wall layers, or a thinner first one").arg(n(kWallLawTo));
    if (inPlaces)
        out.text += QString("; but %1 has places over %2, up to %3, where the friction is not to be trusted: a thinner first layer, "
                            "or smaller elements there, mend it").arg(past.patch, n(kWallLawTo), n(past.most));
    return out;
}

bool settled(const FlowProgress &p, const FlowCase &c, double moved)
{
    return !c.turbulence.isEmpty() && p.iterations >= 100 && moved <= kSettledMove
           && p.velocity <= 10 * c.velocityResidual && p.pressure <= 10 * c.pressureResidual
           && p.turbulence <= 10 * kTurbulenceResidual;
}

gf::core::Setup firstMoment(gf::core::Setup setup)
{
    gf::core::AnalysisStep &step = setup.steps.front();
    step.overTime.reset();
    for (gf::core::Inlet &in : step.inlets) {
        const double share = in.share.points.empty() ? 1 : in.share.points.front()[1];
        in.speed *= share;
        in.viscosityRatio *= std::max(share, 0.01);  // its swirls keep their size (flowCase)
        if (in.totalPressure)
            *in.totalPressure *= share;
        in.share = {};
    }
    return setup;
}

QString signalWords(const QString &log, bool flow)
{
    if (log.contains("sigFpe::sigHandler") || log.contains("Floating point exception"))
        return flow ? "the numbers grew without end, as they do where the mesh is too coarse or uneven for the flow, or the flow "
                      "too fast to be laminar: try a finer mesh, wall layers, or the turbulence model"
                    : "the numbers grew without end: try a finer or a more even mesh";
    if (log.contains("sigSegv::sigHandler") || log.contains("Segmentation fault"))
        return "OpenFOAM itself crashed (a memory fault), which says nothing of the study: run it again";
    return {};
}

qsizetype listedInside(const QString &field)
{
    static const QRegularExpression list("\\ninternalField\\s+nonuniform\\s+List<\\w+>\\s*(\\d+)");
    const QRegularExpressionMatch m = list.match(field);
    return m.hasMatch() ? m.captured(1).toLongLong() : 0;
}

int powerOfSpeed(const QString &field)
{
    return field == "p" || field == "k" ? 2 : 1;
}

QString timesFactor(const QString &field, double factor)
{
    if (factor == 1)
        return field;
    const QByteArray in = field.toUtf8();
    QByteArray out;
    out.reserve(in.size() + in.size() / 4);
    // The numbers after "uniform", and those within a list's brackets (its
    // length, before them, is not one of its values).
    static const QRegularExpression values("\\buniform\\s+|\\bnonuniform\\s+List<\\w+>\\s*\\d*\\s*");
    qsizetype done = 0;
    const QString latin = QString::fromLatin1(in);  // a character a byte
    for (auto it = values.globalMatch(latin); it.hasNext();) {
        const qsizetype from = it.next().capturedEnd();
        if (from < done)
            continue;
        out += in.mid(done, from - done);
        qsizetype at = from;
        int depth = 0;
        while (at < in.size()) {
            const char c = in[at];
            if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.') {
                const qsizetype begin = at;
                while (at < in.size() && (std::isdigit(static_cast<unsigned char>(in[at])) || std::strchr("+-.eE", in[at])))
                    ++at;
                out += QByteArray::number(in.mid(begin, at - begin).toDouble() * factor, 'g', 17);
                continue;
            }
            if (c == ';' && depth == 0)
                break;
            depth += c == '(' ? 1 : c == ')' ? -1 : 0;
            out += c;
            ++at;
        }
        done = at;
    }
    return QString::fromUtf8(out + in.mid(done));
}

QString startingFrom(const QString &file, const QString &solved)
{
    // From the word to the first semicolon: a list of numbers has none.
    auto inside = [](const QString &text) {
        const qsizetype from = text.indexOf("\ninternalField");
        return std::pair{from, from < 0 ? -1 : text.indexOf(';', from)};
    };
    const auto [a, b] = inside(file);
    const auto [c, d] = inside(solved);
    if (b < 0 || d < 0)
        return {};
    return file.left(a) + solved.mid(c, d - c) + file.mid(b);
}

void followFlow(FlowProgress &p, const QString &lines)
{
    static const QRegularExpression time("^Time = ([0-9.e+-]+)s?$");
    static const QRegularExpression courant("^Courant Number mean: \\S+ max: (\\S+)");
    // The Foundation's words, and OpenCFD's with a small n.
    static const QRegularExpression unsettled("^PIMPLE: [Nn]ot converged within");
    static const QRegularExpression residual("Solving for (Ux|Uy|Uz|p|k|omega), Initial residual = ([^,]+),");
    static const QRegularExpression converged("SIMPLE solution converged in ([0-9]+) iterations");
    for (const QString &line : lines.split('\n')) {
        if (const QRegularExpressionMatch m = courant.match(line); m.hasMatch()) {
            p.courant = std::max(p.courant, m.captured(1).toDouble());
            continue;
        }
        if (unsettled.match(line).hasMatch()) {
            ++p.unsettled;
            continue;
        }
        if (const QRegularExpressionMatch m = time.match(line.trimmed()); m.hasMatch()) {
            p.time = m.captured(1).toDouble();
            ++p.iterations;
            p.velocity = p.turbulence = 0;
            p.pressureSeen = false;
            continue;
        }
        if (const QRegularExpressionMatch m = residual.match(line); m.hasMatch()) {
            const double r = m.captured(2).toDouble();
            if (m.captured(1) == "p") {
                if (!p.pressureSeen)
                    p.pressure = r;
                p.pressureSeen = true;
            } else if (m.captured(1) == "k" || m.captured(1) == "omega")
                p.turbulence = std::max(p.turbulence, r);
            else
                p.velocity = std::max(p.velocity, r);
            continue;
        }
        if (const QRegularExpressionMatch m = converged.match(line); m.hasMatch()) {
            p.converged = true;
            p.convergedAt = m.captured(1).toInt();
        }
    }
}

} // namespace gf::openfoam
