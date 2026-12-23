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
QString surfaceValue(const QString &name, const QStringList &patches, const QString &operation, const QString &field)
{
    return QString("    %1\n    {\n        type            surfaceFieldValue;\n"
                   "        libs            (\"libfieldFunctionObjects.so\");\n"
                   "        writeControl    timeStep;\n        writeInterval   1;\n        writeFields     false;\n"
                   "        patches         (%2);\n        operation       %3;\n        fields          (%4);\n    }\n")
        .arg(name, patches.join(' '), operation, field);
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

FlowCase flowCase(const gf::core::Setup &setup, const gf::core::PolyMesh &mesh, QString *error)
{
    FlowCase out;
    auto refuse = [&](const QString &why) {
        *error = why;
        return FlowCase{};
    };
    const QString solver = "OpenFOAM's incompressible solver (incompressibleFluid)";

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

    // Each patch's condition: inlet, outlet, symmetry, else wall.
    std::map<QString, QString> velocity, pressure;  // patch -> its entry
    for (const gf::core::Inlet &in : step.inlets) {
        const gf::core::Group *g = setup.group(in.group);
        if (!g)
            return refuse(QString("no group \"%1\"").arg(in.group));
        const double speed = in.speed * toMetres;
        for (int f : g->faces) {
            velocity[patchOf(f)] = QString("        type            flowRateInletVelocity;\n"
                                           "        meanVelocity    %1;\n        value           uniform (0 0 0);\n")
                                       .arg(foamNumber(speed));
            pressure[patchOf(f)] = "        type            zeroGradient;\n";
            out.inlets << patchOf(f);
        }
        out.said << QString("%1: an inlet, the fluid coming in at %2 m/s along each face's normal")
                        .arg(in.group, foamNumber(speed));
    }
    for (const gf::core::Outlet &o : step.outlets) {
        const gf::core::Group *g = setup.group(o.group);
        if (!g)
            return refuse(QString("no group \"%1\"").arg(o.group));
        const double kinematic = o.pressure * toPascals / out.density;
        for (int f : g->faces) {
            velocity[patchOf(f)] = "        type            zeroGradient;\n";
            pressure[patchOf(f)] =
                QString("        type            fixedValue;\n        value           uniform %1;\n").arg(foamNumber(kinematic));
            out.outlets << patchOf(f);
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
            out.patchTypes[patchOf(f)] = "symmetry";
        }
        out.said << QString("%1: a plane of symmetry, the fluid sliding along it").arg(name);
    }
    QString u, p;
    for (const gf::core::PolyPatch &patch : mesh.patches) {
        if (!velocity.count(patch.name)) {
            velocity[patch.name] = "        type            noSlip;\n";
            pressure[patch.name] = "        type            zeroGradient;\n";
            out.patchTypes[patch.name] = "wall";
            out.walls << patch.name;
        }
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
        forces += forceOn(out.forces.back().function, patches, out.density);
    }

    out.files["0/U"] = foamHeader("volVectorField", "0", "U")
                       + "dimensions      [0 1 -1 0 0 0 0];\n\ninternalField   uniform (0 0 0);\n\nboundaryField\n{\n" + u
                       + "}\n";
    out.files["0/p"] = foamHeader("volScalarField", "0", "p",
                                  "the pressure over the density, m^2/s^2, as the incompressible solver takes it")
                       + "dimensions      [0 2 -2 0 0 0 0];\n\ninternalField   uniform 0;\n\nboundaryField\n{\n" + p
                       + "}\n";
    out.files["constant/physicalProperties"] =
        foamHeader("dictionary", "constant", "physicalProperties")
        + QString("// Fluid \"%1\"; its density, %2 kg/m^3, is GridForge's, not the solver's.\n"
                  "viscosityModel  constant;\nnu              %3;\n")
              .arg(fluid->name, foamNumber(out.density), foamNumber(*nu * toSquareMetres));
    out.files["constant/momentumTransport"] =
        foamHeader("dictionary", "constant", "momentumTransport") + "simulationType  laminar;\n";
    out.files["system/controlDict"] =
        foamHeader("dictionary", "system", "controlDict")
        + QString("solver          incompressibleFluid;\n\nstartFrom       startTime;\nstartTime       0;\n"
                  "stopAt          endTime;\nendTime         %1;\ndeltaT          1;\n"
                  "writeControl    timeStep;\nwriteInterval   %1;\npurgeWrite      0;\n"
                  "writeFormat     ascii;\nwritePrecision  17;\nwriteCompression off;\n"
                  "timeFormat      general;\ntimePrecision   6;\nrunTimeModifiable false;\n\n"
                  "functions\n{\n%2%3%4%5%6}\n")
              .arg(step.iterations)
              .arg(surfaceValue("inletPressure", out.inlets, "areaAverage", "p"),
                   surfaceValue("outletPressure", out.outlets, "areaAverage", "p"),
                   surfaceValue("inletFlowRate", out.inlets, "sum", "phi"),
                   surfaceValue("outletFlowRate", out.outlets, "sum", "phi"), forces);
    out.files["system/fvSchemes"] = foamHeader("dictionary", "system", "fvSchemes")
                                    + "ddtSchemes\n{\n    default         steadyState;\n}\n\n"
                                      // linearUpwind's gradient by least squares: on the
                                      // polyhedral dual's skewed cells Gauss linear's put
                                      // the pipe's pressure gradient 1.4 % over
                                      // Hagen-Poiseuille, least squares 0.3 % under
                                      // (0.7 mm, Re 100; 2026-12-13).
                                      "gradSchemes\n{\n    default         Gauss linear;\n    grad(U)         leastSquares;\n}\n\n"
                                      "divSchemes\n{\n    default         none;\n"
                                      "    div(phi,U)      bounded Gauss linearUpwind grad(U);\n"
                                      "    div((nuEff*dev2(T(grad(U))))) Gauss linear;\n}\n\n"
                                      "laplacianSchemes\n{\n    default         Gauss linear corrected;\n}\n\n"
                                      "interpolationSchemes\n{\n    default         linear;\n}\n\n"
                                      "snGradSchemes\n{\n    default         corrected;\n}\n";
    out.files["system/fvSolution"] =
        foamHeader("dictionary", "system", "fvSolution")
        + QString("solvers\n{\n    p\n    {\n        solver          GAMG;\n        tolerance       1e-08;\n"
                  "        relTol          0.05;\n        smoother        GaussSeidel;\n    }\n\n"
                  "    U\n    {\n        solver          smoothSolver;\n        smoother        symGaussSeidel;\n"
                  "        tolerance       1e-09;\n        relTol          0.1;\n    }\n}\n\n"
                  "SIMPLE\n{\n    nNonOrthogonalCorrectors 1;\n    consistent      yes;\n\n"
                  "    residualControl\n    {\n        p               %1;\n        U               %2;\n    }\n}\n\n"
                  "relaxationFactors\n{\n    equations\n    {\n        U               0.9;\n"
                  "        \".*\"            0.9;\n    }\n}\n")
              .arg(foamNumber(kFlowPressureResidual), foamNumber(kFlowVelocityResidual));
    error->clear();
    return out;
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
        if (words.size() != 13)  // the time, two forces and two moments
            continue;
        ForceValue v;
        bool ok = false, all = true;
        v.time = words[0].toDouble(&ok), all = all && ok;
        for (int k = 0; k < 3; ++k) {
            v.pressure[k] = words[1 + k].toDouble(&ok), all = all && ok;
            v.friction[k] = words[4 + k].toDouble(&ok), all = all && ok;
        }
        if (all)
            out.push_back(v);
    }
    return out;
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
