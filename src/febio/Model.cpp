#include "febio/Model.h"

#include "calculix/DeckWriter.h"
#include "calculix/InpWriter.h"
#include "core/ApplicationInfo.h"

#include <vtkCellType.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <utility>

namespace gf::febio {

namespace {

using gf::core::Load;

struct Fault {
    QString text;
};
[[noreturn]] void fault(const QString &text) { throw Fault{text}; }

QString number(double x) { return QString::number(x, 'g', 17); }

// What the study calls something, in an XML comment: no two hyphens together.
QString said(const QString &name) { return gf::core::oneLine(name).replace("--", "- -").toHtmlEscaped(); }

const char *typeOf(int cell)
{
    switch (cell) {
    case VTK_TETRA: return "tet4";
    case VTK_QUADRATIC_TETRA: return "tet10";
    case VTK_HEXAHEDRON: return "hex8";
    case VTK_QUADRATIC_HEXAHEDRON: return "hex20";
    case VTK_WEDGE: return "penta6";
    case VTK_QUADRATIC_WEDGE: return "penta15";  // 21 points: its "PENTA15G8" bends too far, and its stress at the nodes means nothing (docs/febio.md)
    }
    return nullptr;
}

// How much of something there is over the analysis: (time, share), straight between and held after.
struct Curve {
    std::vector<std::array<double, 2>> points;
};

Model write(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh)
{
    if (mesh.points.empty() || !mesh.points.front().grid)
        fault("no mesh");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    if (setup.steps.empty())
        fault("the set-up has no step");
    if (!setup.contacts.empty())
        fault("the set-up has contact, which FEBio here does not take yet; CalculiX does");
    if (!setup.mapped.empty())
        fault("the set-up has values place by place, which FEBio here does not take; CalculiX does");
    if (const QString no = gf::core::materialNotTaken(setup, "FEBio", {"swelling", "law"}); !no.isEmpty())
        fault(no);
    Model out;

    // The materials, and the cells each group of solids has.
    std::map<int, QString> materialOf;
    for (const auto &[group, material] : setup.assign)
        if (const gf::core::Group *g = setup.group(group))
            for (int solid : g->solids)
                materialOf[solid] = material;
    std::vector<int> byCell(size_t(grid->GetNumberOfCells()), -1);
    for (int solid = 1;; ++solid) {
        const auto set = std::find_if(mesh.sets.begin(), mesh.sets.end(), [&](const gf::core::NamedSet &s) {
            return !s.nodes && s.name == QString("Solid%1").arg(solid);
        });
        if (set == mesh.sets.end())
            break;
        if (!materialOf.count(solid))
            fault(QString("solid %1 has no material").arg(solid));
        for (size_t m = 0; m < setup.materials.size(); ++m)
            if (setup.materials[m].name == materialOf[solid])
                for (vtkIdType c : set->members)
                    byCell[size_t(c)] = int(m);
    }
    const bool millimeters = setup.units == gf::core::Units::MillimetreNewtonSecond;
    const double toStress = millimeters ? 1e-6 : 1;  // from Pa
    const gf::core::Material *wet = nullptr;
    QString materials;
    std::map<int, int> written;  // the material's number here
    for (size_t k = 0; k < setup.materials.size(); ++k) {
        if (std::find(byCell.begin(), byCell.end(), int(k)) == byCell.end())
            continue;
        const gf::core::Material &m = setup.materials[k];
        auto refuse = [&](const QString &what) { fault(QString("material %1 %2, which FEBio here does not take yet; CalculiX does").arg(m.name, what)); };
        if (!m.hyperfoam.empty())
            refuse("is a foam");
        if (!m.plastic.isEmpty() || m.strike)
            refuse("has a plastic curve");
        if (!m.ceramic.isEmpty())
            fault(QString("material %1 is a ceramic under a voltage, which openCFS solves").arg(m.name));
        if (gf::core::byDirection(m))
            refuse("has a stiffness that goes by direction");
        for (const char *key : {"YoungsModulus", "PoissonRatio"})
            if (!m.values.count(key))
                fault(QString("material %1: no %2, neither in the study nor in a card").arg(m.name, key));
        const int number_ = int(written.size()) + 1;
        written[int(k)] = number_;
        const QString law = m.neoHookean ? "neo-Hookean" : "isotropic elastic";
        const QString elastic = QString("<density>%1</density><E>%2</E><v>%3</v>")
                                    .arg(number(m.values.count("Density") ? m.values.at("Density") : 1),
                                         number(m.values.at("YoungsModulus")), number(m.values.at("PoissonRatio")));
        materials += QString("  <!-- %1 -->\n  <material id=\"%2\" name=\"m%2\" type=\"%3\">").arg(said(m.name)).arg(number_).arg(m.swelling ? "solid mixture" : law);
        if (const auto &s = m.swelling) {
            if (wet && wet->swelling->temperature != s->temperature)
                fault(QString("materials %1 and %2 swell at two temperatures; FEBio takes one").arg(wet->name, m.name));
            wet = &m;
            materials += QString("\n    <solid type=\"%1\">%2</solid>\n    <solid type=\"Donnan equilibrium\"><density>1</density><phiw0>%3</phiw0>"
                                 "<cF0 lc=\"1\">%4</cF0><bosm>%5</bosm><Phi>1</Phi></solid>\n  ")
                             .arg(law, elastic, number(s->water), number(s->charge), number(s->bath));
        } else {
            materials += elastic;
        }
        materials += "</material>\n";
    }
    if (std::find(byCell.begin(), byCell.end(), -1) != byCell.end())
        fault("some elements of the mesh have no material");

    // The steps, one after the other.
    std::vector<Curve> curves;
    auto curve = [&curves](std::vector<std::array<double, 2>> points) {  // its number, from 1
        curves.push_back({std::move(points)});
        return int(curves.size());
    };
    if (wet) {
        out.swollen = 1;
        curve({{0, 0}, {1, 1}});
        out.notes << "what swells does so first, with no load, over a time of 1; a face a step moves is held still until then";
    }
    double time = out.swollen;
    std::vector<std::array<double, 2>> spans;
    std::vector<std::array<double, 3>> increments;  // the first, the least and the most, of each step
    for (const gf::core::AnalysisStep &step : setup.steps) {
        const QString where = "step " + step.name + ": ";
        if (step.kind != "static")
            fault(where + QString("a %1 step, which FEBio here does not take; it solves static ones").arg(step.kind));
        if (step.replace)
            fault(where + "it takes earlier loads away, which FEBio here does not do yet; CalculiX does");
        if (!step.raw.isEmpty())
            fault(where + "it has keyword lines given by hand, which are CalculiX's");
        for (const QString &o : step.output)
            if (!QStringList{"displacement", "stress", "reaction"}.contains(o))
                out.notes << where + QString("output \"%1\" is not given by FEBio here").arg(o);
        const double period = step.increments.period.value_or(1);
        const double most = step.increments.max.value_or(period / 10), first = std::min(step.increments.initial.value_or(period / 10), most);
        increments.push_back({first, step.increments.min.value_or(first * 1e-4), most});
        spans.push_back({time, time + period});
        time += period;
        out.ends.push_back(time);
        if (!step.nonlinearGeometry.value_or(true))
            out.notes << where + "it asks for small movement alone; FEBio always follows large movement, which is the same where the movement is small";
    }

    // What is held or moved: for each group and direction, where it is at each step's end.
    std::map<QString, QString> sets;  // each group of points used, by its name here
    QString nodeSets, surfaces, boundary, loads, meshData;
    auto nodesOf = [&](const QString &group) {
        if (const auto at = sets.find(group); at != sets.end())
            return at->second;
        const auto set = std::find_if(mesh.sets.begin(), mesh.sets.end(), [&](const gf::core::NamedSet &s) { return s.nodes && s.name == group; });
        if (set == mesh.sets.end() || set->members.empty())
            fault(QString("group \"%1\" is not in the mesh").arg(group));
        const QString name = QString("n%1").arg(sets.size() + 1);
        QStringList ids;
        for (vtkIdType p : set->members)
            ids << QString::number(p + 1);
        nodeSets += QString("  <!-- %1 -->\n  <NodeSet name=\"%2\">%3</NodeSet>\n").arg(said(group), name, ids.join(','));
        return sets[group] = name;
    };
    std::map<std::pair<QString, int>, std::vector<double>> moved;  // (group, direction) -> at each step's end
    const size_t steps = setup.steps.size();
    auto hold = [&](const QString &group, int d, double by, size_t from) {
        auto [at, fresh] = moved.insert({{group, d}, std::vector<double>(steps, 0)});
        if (fresh && from > 0)
            fault(QString("step %1: \"%2\" is held or moved from this step on, having been free before, which FEBio here does not do yet; CalculiX does")
                      .arg(setup.steps[from].name, group));
        for (size_t k = from; k < steps; ++k)
            at->second[k] = by;
    };
    auto support = [&](const gf::core::Support &s, size_t from) {
        if (s.elastic)
            fault(QString("group \"%1\" rests on an elastic support, which FEBio here does not take yet; CalculiX does").arg(s.group));
        if (s.symmetry) {
            const int axis = gf::calculix::planeAxisOf(mesh, s.group);
            if (axis < 0)
                fault(QString("group \"%1\" is not a plane normal to x, y or z, which symmetry needs").arg(s.group));
            hold(s.group, axis, 0, from);
            return;
        }
        const std::optional<double> by[3] = {s.displacement.x, s.displacement.y, s.displacement.z};
        for (int d = 0; d < 3; ++d)
            if (s.fixed || by[d])
                hold(s.group, d, s.fixed ? 0 : *by[d], from);
    };
    for (const gf::core::Support &s : setup.supports)
        support(s, 0);

    int surfaceCount = 0, mapCount = 0;
    for (size_t k = 0; k < steps; ++k) {
        const gf::core::AnalysisStep &step = setup.steps[k];
        for (const gf::core::Support &s : step.supports)
            support(s, k);
        for (const Load &l : step.loads) {
            const QString where = QString("step %1: ").arg(step.name);
            QString error;
            if (l.kind == Load::Kind::Displacement) {
                const std::optional<double> by[3] = {l.displacement.x, l.displacement.y, l.displacement.z};
                for (int d = 0; d < 3; ++d)
                    if (by[d])
                        hold(l.group, d, *by[d], k);
                continue;
            }
            if (!l.share.points.empty())
                fault(where + "a load that comes and goes by a table, which a static step does not take");
            // A later force, pressure or gravity on the same group takes the earlier one's place, as in CalculiX.
            std::vector<std::array<double, 2>> shares{{spans[k][0], 0}, {spans[k][1], 1}};
            for (size_t j = k + 1; j < steps; ++j)
                if (std::any_of(setup.steps[j].loads.begin(), setup.steps[j].loads.end(), [&](const Load &m) { return m.group == l.group && m.kind == l.kind; }))
                    fault(QString("step %1: \"%2\" is loaded again the same way, which FEBio here does not do yet; CalculiX does").arg(setup.steps[j].name, l.group));
            const int lc = curve(shares);
            if (l.kind == Load::Kind::Pressure) {
                const std::vector<gf::calculix::Side> sides = gf::calculix::sidesOf(setup, mesh, l.group, &error);
                if (!error.isEmpty())
                    fault(where + error);
                const QString name = QString("s%1").arg(++surfaceCount);
                surfaces += QString("  <!-- %1 -->\n  <Surface name=\"%2\">\n").arg(said(l.group), name);
                int id = 0;
                for (const gf::calculix::Side &side : sides) {
                    QStringList ids;
                    for (const auto *nodes : {&side.corners, &side.middles})
                        for (vtkIdType p : *nodes)
                            ids << QString::number(p + 1);
                    surfaces += QString("    <%1%2 id=\"%3\">%4</%1%2>\n").arg(side.corners.size() == 3 ? "tri" : "quad").arg(ids.size()).arg(++id).arg(ids.join(','));
                }
                surfaces += "  </Surface>\n";
                loads += QString("  <surface_load name=\"p%1\" surface=\"%2\" type=\"pressure\"><pressure lc=\"%3\">%4</pressure>"
                                 "<linear>0</linear><symmetric_stiffness>1</symmetric_stiffness></surface_load>\n")
                             .arg(surfaceCount).arg(name).arg(lc).arg(number(l.pressure));
                continue;
            }
            if (l.kind != Load::Kind::Force && l.kind != Load::Kind::Moment && l.kind != Load::Kind::Gravity)
                fault(where + (l.kind == Load::Kind::Bolt   ? QString("it tightens bolts")
                               : l.kind == Load::Kind::Spin ? QString("it has a spin")
                                                            : QString("it has a load of another kind of step"))
                      + ", which FEBio here does not take; CalculiX does");
            const auto forces = gf::calculix::forcesOf(setup, mesh, l, &error);
            if (!error.isEmpty())
                fault(where + error);
            const QString name = QString("f%1").arg(++mapCount);
            QStringList ids;
            QString rows;
            int at = 0;
            for (const auto &[p, f] : forces) {
                ids << QString::number(p + 1);
                rows += QString("    <node lid=\"%1\">%2,%3,%4</node>\n").arg(++at).arg(number(f[0]), number(f[1]), number(f[2]));
            }
            nodeSets += QString("  <!-- where %1 acts -->\n  <NodeSet name=\"%2\">%3</NodeSet>\n").arg(l.group.isEmpty() ? "the gravity" : said(l.group), name, ids.join(','));
            meshData += QString("  <NodeData name=\"%1v\" node_set=\"%1\" data_type=\"vec3\">\n%2  </NodeData>\n").arg(name, rows);
            loads += QString("  <nodal_load name=\"%1\" node_set=\"%1\" type=\"nodal_force\"><value lc=\"%2\" type=\"map\">%1v</value></nodal_load>\n").arg(name).arg(lc);
        }
    }
    if (loads.isEmpty() && !wet && std::all_of(moved.begin(), moved.end(), [](const auto &m) {
            return std::all_of(m.second.begin(), m.second.end(), [](double by) { return by == 0; });
        }))
        fault("nothing loads the part");

    int conditions = 0;
    for (const auto &[key, by] : moved) {
        const QString set = nodesOf(key.first);
        const char axis = char('x' + key.second);
        const QString name = QString("b%1").arg(++conditions);
        if (std::all_of(by.begin(), by.end(), [](double v) { return v == 0; })) {
            // Moved by 0 rather than its "zero displacement", of which FEBio tells no reaction.
            boundary += QString("  <bc name=\"%1\" node_set=\"%2\" type=\"prescribed displacement\"><dof>%3</dof><value>0</value><relative>0</relative></bc>\n")
                            .arg(name, set).arg(axis);
            continue;
        }
        std::vector<std::array<double, 2>> points{{0, 0}};
        if (spans.front()[0] > 0)
            points.push_back({spans.front()[0], 0});
        for (size_t k = 0; k < steps; ++k)
            points.push_back({spans[k][1], by[k]});
        boundary += QString("  <bc name=\"%1\" node_set=\"%2\" type=\"prescribed displacement\"><dof>%3</dof><value lc=\"%4\">1</value><relative>0</relative></bc>\n")
                        .arg(name, set).arg(axis).arg(curve(points));
    }

    // How it goes: no longer than each step's longest, and stopping at the end of each.
    std::vector<std::array<double, 2>> longest{{0, wet ? 0.1 : increments.front()[2]}};  // FEBio takes no curve of one point
    if (wet)
        longest.push_back({1, 0.1});
    for (size_t k = 0; k < steps; ++k)
        longest.push_back({spans[k][1], increments[k][2]});
    const double first = wet ? 0.1 : increments.front()[0];
    double least = 1e300;
    for (const auto &i : increments)
        least = std::min(least, i[1]);
    const int mostCurve = int(curves.size()) + 1;

    // The cells, a domain for each material and kind of element.
    QString elements, domains;
    int element = 0, domain = 0;
    std::map<std::pair<int, int>, std::vector<vtkIdType>> parts;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
        parts[{byCell[size_t(c)], grid->GetCellType(c)}].push_back(c);
    for (const auto &[key, cells] : parts) {
        const char *type = typeOf(key.second);
        const std::vector<int> *order = gf::calculix::ccxOrder(key.second);
        if (!type || !order)
            fault(QString("the mesh has elements FEBio here does not take (VTK type %1)").arg(key.second));
        const QString name = QString("d%1").arg(++domain);
        elements += QString("  <Elements type=\"%1\" name=\"%2\">\n").arg(type, name);
        for (vtkIdType c : cells) {
            vtkIdType n;
            const vtkIdType *pts;
            grid->GetCellPoints(c, n, pts);
            elements += QString("    <elem id=\"%1\">").arg(++element);
            for (vtkIdType k = 0; k < n; ++k)
                elements += (k ? "," : "") + QString::number(pts[(*order)[size_t(k)]] + 1);
            elements += "</elem>\n";
        }
        elements += "  </Elements>\n";
        domains += QString("  <SolidDomain name=\"%1\" mat=\"m%2\"/>\n").arg(name).arg(written[key.first]);
        out.domains.push_back(cells);
    }
    QString nodes;
    for (vtkIdType p = 0; p < grid->GetNumberOfPoints(); ++p) {
        double x[3];
        grid->GetPoint(p, x);
        nodes += QString("    <node id=\"%1\">%2,%3,%4</node>\n").arg(p + 1).arg(number(x[0]), number(x[1]), number(x[2]));
    }

    QString &t = out.text;
    t += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    t += QString("<!-- written by %1 %2 (build %3); units %4 -->\n")
             .arg(gf::core::applicationName(), gf::core::applicationVersion(), said(gf::core::applicationBuild()), gf::core::unitsName(setup.units));
    t += "<febio_spec version=\"4.0\">\n<Module type=\"solid\"/>\n<Control>\n  <analysis>STATIC</analysis>\n";
    t += QString("  <time_steps>%1</time_steps>\n  <step_size>%2</step_size>\n  <plot_zero_state>0</plot_zero_state>\n")
             .arg(std::max(1, int(std::ceil(time / first - 1e-9)))).arg(number(first));
    t += QString("  <time_stepper type=\"default\"><max_retries>10</max_retries><opt_iter>12</opt_iter><dtmin>%1</dtmin><dtmax lc=\"%2\">1</dtmax>"
                 "<aggressiveness>0</aggressiveness></time_stepper>\n").arg(number(least)).arg(mostCurve);
    t += "  <solver type=\"solid\"><symmetric_stiffness>symmetric</symmetric_stiffness><dtol>1e-6</dtol><etol>1e-6</etol><rtol>0</rtol><max_refs>25</max_refs>"
         "<qn_method type=\"BFGS\"><max_ups>0</max_ups></qn_method></solver>\n</Control>\n";
    if (wet)
        t += QString("<Globals><Constants><T>%1</T><R>%2</R><Fc>0</Fc></Constants></Globals>\n").arg(number(wet->swelling->temperature), number(8.314462618 * toStress));
    t += "<Material>\n" + materials + "</Material>\n<Mesh>\n  <Nodes name=\"all\">\n" + nodes + "  </Nodes>\n" + elements + nodeSets + surfaces
         + "</Mesh>\n<MeshDomains>\n" + domains + "</MeshDomains>\n";
    if (!meshData.isEmpty())
        t += "<MeshData>\n" + meshData + "</MeshData>\n";
    if (!boundary.isEmpty())
        t += "<Boundary>\n" + boundary + "</Boundary>\n";
    if (!loads.isEmpty())
        t += "<Loads>\n" + loads + "</Loads>\n";
    t += "<LoadData>\n";
    curves.push_back({longest});
    for (size_t k = 0; k < curves.size(); ++k) {
        // The last is the longest step allowed up to each point, which FEBio then stops at.
        t += QString("  <load_controller id=\"%1\" name=\"c%1\" type=\"loadcurve\"><interpolate>%2</interpolate><extend>CONSTANT</extend><points>")
                 .arg(k + 1).arg(int(k) + 1 == mostCurve ? "STEP" : "LINEAR");
        for (const auto &[x, y] : curves[k].points)
            t += QString("<pt>%1,%2</pt>").arg(number(x), number(y));
        t += "</points></load_controller>\n";
    }
    t += "</LoadData>\n<Output><plotfile type=\"febio\"><var type=\"displacement\"/><var type=\"nodal stress\"/><var type=\"reaction forces\"/>"
         "</plotfile></Output>\n</febio_spec>\n";
    return out;
}

} // namespace

Model febioModel(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error)
{
    try {
        return write(setup, mesh);
    } catch (const Fault &f) {
        *error = f.text;
        return {};
    }
}

} // namespace gf::febio
