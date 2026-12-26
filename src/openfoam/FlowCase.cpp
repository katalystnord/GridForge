#include "openfoam/FlowCase.h"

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

} // namespace

FlowCase flowCase(const gf::core::Setup &setup, const gf::core::PolyMesh &mesh, QString *error, Line line)
{
    FlowCase out;
    const bool openCfd = line == Line::OpenCfd;
    if (openCfd)
        out.solver = "simpleFoam", out.forceFile = "force.dat";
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

    // Each patch's condition: inlet, outlet, symmetry, else wall.
    std::map<QString, QString> velocity, pressure;  // patch -> its entry
    for (const gf::core::Inlet &in : step.inlets) {
        const gf::core::Group *g = setup.group(in.group);
        if (!g)
            return refuse(QString("no group \"%1\"").arg(in.group));
        const double speed = in.speed * toMetres;
        const double k = 1.5 * std::pow(speed * in.turbulenceIntensity, 2), omega = k / (in.viscosityRatio * nuSi);
        if (k0 == 0)
            k0 = k, omega0 = omega;
        for (int f : g->faces) {
            // OpenCFD's flowRateInletVelocity takes no mean speed; its
            // surfaceNormalFixedValue is along the normal out of the fluid.
            velocity[patchOf(f)] = (openCfd ? QString("        type            surfaceNormalFixedValue;\n"
                                                      "        refValue        uniform -%1;\n")
                                            : QString("        type            flowRateInletVelocity;\n"
                                                      "        meanVelocity    %1;\n"))
                                           .arg(foamNumber(speed))
                                       + "        value           uniform (0 0 0);\n";
            pressure[patchOf(f)] = "        type            zeroGradient;\n";
            out.inlets << patchOf(f);
            kinetic[patchOf(f)] = uniform("fixedValue", k);
            rate[patchOf(f)] = uniform("fixedValue", omega);
            eddy[patchOf(f)] = uniform("calculated", 0);
        }
        out.said << QString("%1: an inlet, the fluid coming in at %2 m/s along each face's normal")
                        .arg(in.group, foamNumber(speed));
        if (turbulent)
            out.said << QString("%1: its turbulence %2 % of the speed, its eddy viscosity %3 times the fluid's (k %4 m^2/s^2, "
                                "omega %5 1/s)")
                            .arg(in.group, foamNumber(100 * in.turbulenceIntensity), foamNumber(in.viscosityRatio))
                            .arg(k, 0, 'g', 4).arg(omega, 0, 'g', 4);
    }
    // The pressure solved about: the outlets' own, or halfway between the
    // least and the most of them.
    double least = INFINITY, most = -INFINITY;
    for (const gf::core::Outlet &o : step.outlets) {
        least = std::min(least, o.pressure * toPascals / out.density);
        most = std::max(most, o.pressure * toPascals / out.density);
    }
    out.referencePressure = least > most ? 0 : least == most ? least : least + (most - least) / 2;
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
                const std::vector<int> &loop = mesh.faces[size_t(k)];
                const std::array<double, 3> &o = mesh.points[size_t(loop[0])];
                for (size_t n = 1; n + 1 < loop.size(); ++n) {
                    const std::array<double, 3> &a = mesh.points[size_t(loop[n])], &b = mesh.points[size_t(loop[n + 1])];
                    for (int d = 0; d < 3; ++d) {
                        const int e = (d + 1) % 3, h = (d + 2) % 3;
                        out.forces.back().reference[d] += 0.5 * ((a[e] - o[e]) * (b[h] - o[h]) - (a[h] - o[h]) * (b[e] - o[e]))
                                                          * toMetres * toMetres * out.referencePressure * out.density;
                    }
                }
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
        + (openCfd ? "application     simpleFoam;\n\n" : "solver          incompressibleFluid;\n\n")
        + QString("startFrom       startTime;\nstartTime       0;\n"
                  "stopAt          endTime;\nendTime         %1;\ndeltaT          1;\n"
                  "writeControl    timeStep;\nwriteInterval   %1;\npurgeWrite      0;\n"
                  "writeFormat     ascii;\nwritePrecision  17;\nwriteCompression off;\n"
                  "timeFormat      general;\ntimePrecision   6;\nrunTimeModifiable false;\n\n"
                  "functions\n{\n%2%3%4%5%6}\n")
              .arg(step.iterations)
              .arg(surfaceValue("inletPressure", out.inlets, "areaAverage", "p", line),
                   surfaceValue("outletPressure", out.outlets, "areaAverage", "p", line),
                   surfaceValue("inletFlowRate", out.inlets, "sum", "phi", line),
                   surfaceValue("outletFlowRate", out.outlets, "sum", "phi", line), forces);
    out.files["system/fvSchemes"] = foamHeader("dictionary", "system", "fvSchemes")
                                    + "ddtSchemes\n{\n    default         steadyState;\n}\n\n"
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
                                      + QString("    div(phi,U)      bounded Gauss linearUpwind %1;\n").arg(turbulent ? "limited" : "grad(U)")
                                      + QString(turbulent ? "    div(phi,k)      bounded Gauss limitedLinear 1;\n"
                                                            "    div(phi,omega)  bounded Gauss limitedLinear 1;\n"
                                                          : "")
                                      + "    div((nuEff*dev2(T(grad(U))))) Gauss linear;\n}\n\n"
                                      "laplacianSchemes\n{\n    default         Gauss linear corrected;\n}\n\n"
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

std::vector<WallDistance> wallDistances(const QByteArray &text)
{
    std::vector<WallDistance> out;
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
        if (time != last)
            out.clear();
        last = time;
        out.push_back(w);
    }
    return out;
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
    out.warning = rank(w) > 0;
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
    return out;
}

bool settled(const FlowProgress &p, const FlowCase &c, double moved)
{
    return !c.turbulence.isEmpty() && p.iterations >= 100 && moved <= kSettledMove
           && p.velocity <= 10 * c.velocityResidual && p.pressure <= 10 * c.pressureResidual;
}

void followFlow(FlowProgress &p, const QString &lines)
{
    static const QRegularExpression time("^Time = ([0-9.e+-]+)s?$");
    static const QRegularExpression residual("Solving for (Ux|Uy|Uz|p), Initial residual = ([^,]+),");
    static const QRegularExpression converged("SIMPLE solution converged in ([0-9]+) iterations");
    for (const QString &line : lines.split('\n')) {
        if (time.match(line.trimmed()).hasMatch()) {
            ++p.iterations;
            p.velocity = 0;
            p.pressureSeen = false;
            continue;
        }
        if (const QRegularExpressionMatch m = residual.match(line); m.hasMatch()) {
            const double r = m.captured(2).toDouble();
            if (m.captured(1) == "p") {
                if (!p.pressureSeen)
                    p.pressure = r;
                p.pressureSeen = true;
            } else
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
