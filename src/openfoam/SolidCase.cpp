#include "openfoam/SolidCase.h"

#include "openfoam/PolyMeshWriter.h"

#include <array>
#include <cmath>
#include <set>

namespace gf::openfoam {

namespace {

using gf::core::Load;
using gf::core::Movement;
using gf::core::Setup;
using gf::core::Support;

// What one patch is given.
struct Condition {
    enum class Kind { Free, Fixed, Symmetry, Moved, Normal, Traction } kind = Kind::Free;
    QString group;                             // the group that set it (the first, for a traction)
    std::array<double, 3> value{0, 0, 0};      // Moved, Normal: the displacement, m; Traction: Pa
    double pressure = 0;                       // Traction: Pa, positive inward
};

bool whole(const Movement &m) { return m.x && m.y && m.z; }
bool none(const Movement &m) { return !m.x && !m.y && !m.z; }

QString vector(const std::array<double, 3> &v)
{
    return QString("(%1 %2 %3)").arg(foamNumber(v[0]), foamNumber(v[1]), foamNumber(v[2]));
}

// A face's area vector, by the sum of its fan's cross products.
std::array<double, 3> areaVector(const gf::core::PolyMesh &mesh, const std::vector<int> &face)
{
    std::array<double, 3> s{0, 0, 0};
    const auto &o = mesh.points[size_t(face[0])];
    for (size_t k = 1; k + 1 < face.size(); ++k) {
        const auto &a = mesh.points[size_t(face[k])], &b = mesh.points[size_t(face[k + 1])];
        const double u[3] = {a[0] - o[0], a[1] - o[1], a[2] - o[2]}, v[3] = {b[0] - o[0], b[1] - o[1], b[2] - o[2]};
        s[0] += 0.5 * (u[1] * v[2] - u[2] * v[1]);
        s[1] += 0.5 * (u[2] * v[0] - u[0] * v[2]);
        s[2] += 0.5 * (u[0] * v[1] - u[1] * v[0]);
    }
    return s;
}

// The axis (0, 1, 2) every face of `list` faces along, either way, or -1.
int axisOf(const gf::core::PolyMesh &mesh, const std::map<QString, const gf::core::PolyPatch *> &patches,
           const std::vector<QString> &list)
{
    int axis = -1;
    for (const QString &name : list) {
        const gf::core::PolyPatch &p = *patches.at(name);
        for (int f = p.start; f < p.start + p.size; ++f) {
            const auto a = areaVector(mesh, mesh.faces[size_t(f)]);
            const double length = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
            int along = -1;
            for (int k = 0; k < 3; ++k)
                if (length > 0 && std::abs(std::abs(a[size_t(k)]) / length - 1) < 1e-9)
                    along = k;
            if (along < 0 || (axis >= 0 && along != axis))
                return -1;
            axis = along;
        }
    }
    return axis;
}

// Given in exactly one direction, that one's index; else -1.
int onlyDirection(const Movement &m)
{
    const int given = int(bool(m.x)) + int(bool(m.y)) + int(bool(m.z));
    return given != 1 ? -1 : m.x ? 0 : m.y ? 1 : 2;
}

QString kindWord(Condition::Kind k)
{
    switch (k) {
    case Condition::Kind::Fixed: return "fixed";
    case Condition::Kind::Symmetry: return "held by symmetry";
    case Condition::Kind::Moved: return "moved";
    case Condition::Kind::Normal: return "moved along its normal";
    case Condition::Kind::Traction: return "loaded";
    case Condition::Kind::Free: break;
    }
    return "free";
}

} // namespace

SolidCase solidCase(const Setup &setup, const gf::core::PolyMesh &mesh, double tolerance, QString *error)
{
    SolidCase out;
    auto refuse = [&](const QString &why) {
        *error = why;
        return SolidCase{};
    };
    const QString solver = "OpenFOAM's solid solver (solidDisplacement)";

    // The analysis: one static step, small strains, no contact.
    if (setup.steps.size() != 1)
        return refuse(QString("%1 solves one static step; the set-up has %2").arg(solver).arg(setup.steps.size()));
    const gf::core::AnalysisStep &step = setup.steps.front();
    if (step.kind != "static")
        return refuse(QString("%1 solves a static step; \"%2\" is %3").arg(solver, step.name, step.kind));
    if (step.nonlinearGeometry.value_or(false))
        return refuse(QString("%1 is for small strains; step \"%2\" asks large displacements").arg(solver, step.name));
    if (!step.raw.isEmpty())
        return refuse(QString("step \"%1\" has keyword lines given by hand, which are CalculiX's").arg(step.name));
    if (const QString no = gf::core::materialNotTaken(setup, solver); !no.isEmpty())
        return refuse(no);
    if (!setup.contacts.empty())
        return refuse(QString("%1 has no contact; the set-up has %2").arg(solver).arg(setup.contacts.size()));

    // The material: one, linear elastic.
    std::set<QString> used;
    for (const auto &[group, material] : setup.assign)
        used.insert(material);
    if (used.empty() && setup.materials.size() == 1)
        used.insert(setup.materials.front().name);
    if (used.size() != 1)
        return refuse(QString("%1 here takes one material; the set-up uses %2").arg(solver).arg(used.size()));
    const gf::core::Material *material = setup.material(*used.begin());
    if (!material)
        return refuse(QString("no material \"%1\"").arg(*used.begin()));
    if (!material->plastic.isEmpty() || !material->hyperfoam.empty() || material->strike)
        return refuse(QString("%1 is linear elastic; \"%2\" is %3")
                          .arg(solver, material->name, !material->hyperfoam.empty() ? "a hyperfoam" : "plastic"));
    const auto value = [&](const char *key) -> std::optional<double> {
        const auto it = material->values.find(key);
        return it == material->values.end() ? std::nullopt : std::optional<double>(it->second);
    };
    if (!setup.mapped.empty())
        return refuse(QString("%1 takes a part the same throughout; the set-up has values place by place, which CalculiX takes").arg(solver));
    if (gf::core::byDirection(*material))
        return refuse(QString("%1 takes a stiffness the same all ways round; \"%2\" has one by direction, which CalculiX takes").arg(solver, material->name));
    const std::optional<double> youngs = value("YoungsModulus"), poisson = value("PoissonRatio");
    if (!youngs || !poisson)
        return refuse(QString("\"%1\" needs Young's modulus and Poisson's ratio").arg(material->name));

    // Units: SI in the case.
    const bool millimetres = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const double toMetres = millimetres ? 1e-3 : 1, toPascals = millimetres ? 1e6 : 1;
    // A density in t/mm3 (mm-N-s) is 1e12 kg/m3.
    const double toKilogramsPerCubicMetre = millimetres ? 1e12 : 1;

    // The patches, by name; each group's faces as patches.
    std::map<QString, const gf::core::PolyPatch *> patches;
    for (const gf::core::PolyPatch &p : mesh.patches)
        patches[p.name] = &p;
    auto patchesOf = [&](const QString &name, QString *why) {
        std::vector<QString> list;
        const gf::core::Group *g = setup.group(name);
        if (!g) {
            *why = QString("no group \"%1\"").arg(name);
            return list;
        }
        if (g->faces.empty()) {
            *why = QString("group \"%1\" is not of faces").arg(name);
            return list;
        }
        for (int f : g->faces) {
            const QString p = QString("Face%1").arg(f);
            if (!patches.count(p)) {
                *why = QString("face %1 of group \"%2\" is not on the outside of the mesh").arg(f).arg(name);
                return std::vector<QString>{};
            }
            list.push_back(p);
        }
        return list;
    };

    std::map<QString, Condition> conditions;
    for (const gf::core::PolyPatch &p : mesh.patches)
        conditions[p.name] = {};
    auto set = [&](const QString &patch, const Condition &c, QString *why) {
        Condition &now = conditions[patch];
        if (now.kind == Condition::Kind::Free) {
            now = c;
            return true;
        }
        if (now.kind == Condition::Kind::Traction && c.kind == Condition::Kind::Traction) {
            for (int k = 0; k < 3; ++k)
                now.value[size_t(k)] += c.value[size_t(k)];
            now.pressure += c.pressure;
            return true;
        }
        if (now.kind == c.kind && now.value == c.value)
            return true;
        *why = QString("face %1 is both %2 (group \"%3\") and %4 (group \"%5\")")
                   .arg(patch.mid(4), kindWord(now.kind), now.group, kindWord(c.kind), c.group);
        return false;
    };

    // Supports: from the start, then the step's own.
    std::vector<Support> supports = setup.supports;
    supports.insert(supports.end(), step.supports.begin(), step.supports.end());
    for (const Support &s : supports) {
        if (s.elastic)
            return refuse(QString("group \"%1\" rests on an elastic support, which %2 here does not take; CalculiX does").arg(s.group, solver));
        Condition c;
        c.group = s.group;
        if (s.fixed)
            c.kind = Condition::Kind::Fixed;
        else if (s.symmetry)
            c.kind = Condition::Kind::Symmetry;
        else if (whole(s.displacement)) {
            c.kind = Condition::Kind::Moved;
            c.value = {*s.displacement.x * toMetres, *s.displacement.y * toMetres, *s.displacement.z * toMetres};
        } else if (none(s.displacement))
            continue;
        QString why;
        const std::vector<QString> list = patchesOf(s.group, &why);
        if (list.empty())
            return refuse(why);
        if (!s.fixed && !s.symmetry && !whole(s.displacement)) {
            const int k = onlyDirection(s.displacement);
            if (k < 0 || axisOf(mesh, patches, list) != k)
                return refuse(QString("%1 here holds a face in all three directions, by symmetry, or along its "
                                      "normal alone where the face is flat and square to x, y or z; group \"%2\" "
                                      "is held otherwise")
                                  .arg(solver, s.group));
            c.kind = Condition::Kind::Normal;
            c.value = {0, 0, 0};
            c.value[size_t(k)] = (k == 0 ? *s.displacement.x : k == 1 ? *s.displacement.y : *s.displacement.z) * toMetres;
        }
        for (const QString &p : list)
            if (!set(p, c, &why))
                return refuse(why);
        out.said << QString("group \"%1\": %2").arg(s.group, kindWord(c.kind));
    }

    // Loads.
    for (const Load &l : step.loads) {
        if (l.kind == Load::Kind::Gravity)
            return refuse(QString("%1 here takes no gravity (step \"%2\")").arg(solver, step.name));
        if (l.kind == Load::Kind::Spin)
            return refuse(QString("%1 here takes no spin (step \"%2\")").arg(solver, step.name));
        if (l.kind == Load::Kind::Moment || l.at)
            return refuse(QString("%1 here takes no %2 (step \"%3\")")
                              .arg(solver, l.at ? "force through a point" : "moment", step.name));
        if (l.kind == Load::Kind::Unbalance)
            return refuse(QString("%1 here takes no unbalance (step \"%2\")").arg(solver, step.name));
        if (l.kind == Load::Kind::Bolt)
            return refuse(QString("%1 here tightens no bolts (step \"%2\")").arg(solver, step.name));
        QString why;
        const std::vector<QString> list = patchesOf(l.group, &why);
        if (list.empty())
            return refuse(why);
        Condition c;
        c.group = l.group;
        if (l.kind == Load::Kind::Displacement) {
            if (whole(l.displacement)) {
                c.kind = Condition::Kind::Moved;
                c.value = {*l.displacement.x * toMetres, *l.displacement.y * toMetres, *l.displacement.z * toMetres};
            } else {
                const int k = onlyDirection(l.displacement);
                if (k < 0 || axisOf(mesh, patches, list) != k)
                    return refuse(QString("%1 here moves a face in all three directions, or along its normal alone "
                                          "where the face is flat and square to x, y or z; group \"%2\" is moved "
                                          "otherwise")
                                      .arg(solver, l.group));
                c.kind = Condition::Kind::Normal;
                c.value[size_t(k)] =
                    (k == 0 ? *l.displacement.x : k == 1 ? *l.displacement.y : *l.displacement.z) * toMetres;
            }
            out.said << QString("group \"%1\": %2 by %3 m").arg(l.group, kindWord(c.kind), vector(c.value));
        } else if (l.kind == Load::Kind::Pressure) {
            c.kind = Condition::Kind::Traction;
            c.pressure = l.pressure * toPascals;
            out.said << QString("group \"%1\": a pressure of %2 Pa").arg(l.group, foamNumber(c.pressure));
        } else {
            // A total force, spread evenly over the group's area.
            double area = 0;
            for (const QString &p : list) {
                const gf::core::PolyPatch &patch = *patches[p];
                for (int f = patch.start; f < patch.start + patch.size; ++f) {
                    const auto a = areaVector(mesh, mesh.faces[size_t(f)]);
                    area += std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
                }
            }
            area *= toMetres * toMetres;
            if (!(area > 0))
                return refuse(QString("group \"%1\" has no area to spread its force over").arg(l.group));
            c.kind = Condition::Kind::Traction;
            c.value = {l.vector.x.value_or(0) / area, l.vector.y.value_or(0) / area, l.vector.z.value_or(0) / area};
            out.said << QString("group \"%1\": a force of (%2 %3 %4) N as a traction of %5 Pa over its %6 m2")
                            .arg(l.group, foamNumber(l.vector.x.value_or(0)), foamNumber(l.vector.y.value_or(0)),
                                 foamNumber(l.vector.z.value_or(0)), vector(c.value), foamNumber(area));
        }
        for (const QString &p : list)
            if (!set(p, c, &why))
                return refuse(why);
    }

    // The fields' boundary conditions.
    QString d, t;
    for (const gf::core::PolyPatch &p : mesh.patches) {
        const Condition &c = conditions[p.name];
        if (c.kind != Condition::Kind::Free && c.kind != Condition::Kind::Traction)
            out.held.insert(p.name);
        QString entry;
        switch (c.kind) {
        case Condition::Kind::Symmetry:
            out.patchTypes[p.name] = "symmetry";
            entry = "        type            symmetry;\n";
            break;
        case Condition::Kind::Fixed:
            entry = "        type            fixedValue;\n        value           uniform (0 0 0);\n";
            break;
        case Condition::Kind::Moved:
            entry = QString("        type            fixedValue;\n        value           uniform %1;\n").arg(vector(c.value));
            break;
        case Condition::Kind::Normal:
            // Its normal component set, sliding along itself: on a flat
            // face that is the movement given, with no shear on it.
            entry = QString("        type            fixedNormalSlip;\n        fixedValue      uniform %1;\n"
                            "        value           uniform (0 0 0);\n")
                        .arg(vector(c.value));
            break;
        case Condition::Kind::Free:
        case Condition::Kind::Traction:
            entry = QString("        type            tractionDisplacement;\n        traction        uniform %1;\n"
                            "        pressure        uniform %2;\n        value           uniform (0 0 0);\n")
                        .arg(vector(c.value), foamNumber(c.pressure));
            break;
        }
        d += QString("    %1\n    {\n%2    }\n").arg(p.name, entry);
        t += QString("    %1\n    {\n        type            %2;\n    }\n")
                 .arg(p.name, c.kind == Condition::Kind::Symmetry ? "symmetry" : "zeroGradient");
    }

    out.files["0/D"] = foamHeader("volVectorField", "0", "D")
                       + "dimensions      [0 1 0 0 0 0 0];\n\ninternalField   uniform (0 0 0);\n\nboundaryField\n{\n" + d
                       + "}\n";
    // The solver reads a temperature even with thermal stress off.
    out.files["0/T"] = foamHeader("volScalarField", "0", "T")
                       + "dimensions      [0 0 0 1 0 0 0];\n\ninternalField   uniform 300;\n\nboundaryField\n{\n" + t
                       + "}\n";
    const std::optional<double> density = value("Density");
    out.files["constant/physicalProperties"] =
        foamHeader("dictionary", "constant", "physicalProperties")
        + QString("// Material \"%1\". Its density changes nothing in a steady solve%2.\n"
                  "rho\n{\n    type            uniform;\n    value           %3;\n}\n\n"
                  "nu\n{\n    type            uniform;\n    value           %4;\n}\n\n"
                  "E\n{\n    type            uniform;\n    value           %5;\n}\n\n"
                  "// Read by the solver, unused with thermal stress off.\n"
                  "Cv\n{\n    type            uniform;\n    value           434;\n}\n\n"
                  "kappa\n{\n    type            uniform;\n    value           60.5;\n}\n\n"
                  "alphav\n{\n    type            uniform;\n    value           1.1e-05;\n}\n\n"
                  "planeStress     no;\nthermalStress   no;\n")
              .arg(gf::core::oneLine(material->name), density ? QString() : QString(" (none given: 1)"),
                   foamNumber(density ? *density * toKilogramsPerCubicMetre : 1), foamNumber(*poisson),
                   foamNumber(*youngs * toPascals));
    // One step, corrected until the displacement's initial residual is
    // under the tolerance (the module's PIMPLE "D"), at most nCorrectors.
    out.files["system/controlDict"] = foamHeader("dictionary", "system", "controlDict")
                                      + "solver          solidDisplacement;\n\nstartFrom       startTime;\nstartTime       0;\n"
                                        "stopAt          endTime;\nendTime         1;\ndeltaT          1;\n"
                                        "writeControl    timeStep;\nwriteInterval   1;\npurgeWrite      0;\n"
                                        "writeFormat     ascii;\nwritePrecision  17;\nwriteCompression off;\n"
                                        "timeFormat      general;\ntimePrecision   6;\nrunTimeModifiable false;\n";
    out.files["system/fvSchemes"] = foamHeader("dictionary", "system", "fvSchemes")
                                    + "d2dt2Schemes\n{\n    default         steadyState;\n}\n\n"
                                      "ddtSchemes\n{\n    default         Euler;\n}\n\n"
                                      "gradSchemes\n{\n    default         leastSquares;\n}\n\n"
                                      "divSchemes\n{\n    default         none;\n    div(sigmaD)     Gauss linear;\n}\n\n"
                                      "laplacianSchemes\n{\n    default         Gauss linear corrected;\n}\n\n"
                                      "interpolationSchemes\n{\n    default         linear;\n}\n\n"
                                      "snGradSchemes\n{\n    default         none;\n}\n";
    out.files["system/fvSolution"] = foamHeader("dictionary", "system", "fvSolution")
                                     + QString("solvers\n{\n    \"(D|e)\"\n    {\n        solver          GAMG;\n"
                                               "        tolerance       1e-12;\n        relTol          0.9;\n"
                                               "        smoother        GaussSeidel;\n    }\n}\n\n"
                                               "PIMPLE\n{\n    compactNormalStress yes;\n    nCorrectors     100000;\n"
                                               "    D               %1;\n}\n")
                                           .arg(foamNumber(tolerance));
    error->clear();
    return out;
}

} // namespace gf::openfoam
