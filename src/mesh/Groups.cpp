#include "mesh/Groups.h"

#include "mesh/Surface.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <set>
#include <vector>

namespace gf::mesh {

namespace {

const gf::core::NamedSet *find(const gf::core::ResultsSeries &mesh, const QString &name, bool nodes)
{
    for (const gf::core::NamedSet &s : mesh.sets)
        if (s.name == name && s.nodes == nodes)
            return &s;
    return nullptr;
}

int count(const gf::core::ResultsSeries &mesh, const char *prefix)
{
    int n = 0;
    while (find(mesh, QString("%1%2").arg(prefix).arg(n + 1), true))
        ++n;
    return n;
}

} // namespace

QString faceChange(const gf::core::Group &group, const gf::core::ResultsSeries &mesh, gf::core::Units units)
{
    const QString length = units == gf::core::Units::MetreNewtonSecond ? "m" : "mm";
    for (const auto &[f, was] : group.signatures) {
        // A mesh that does not measure its faces (one from Gmsh) has
        // nothing to compare: nothing is said, and nothing guessed.
        const auto now = faceSignature(mesh, f);
        if (now && !gf::core::sameFace(was, *now))
            return QString("group \"%1\": face %2 is not the face the group was made on: it was %3, and is now %4; "
                           "pick the group's faces again, or keep them as they are now")
                .arg(group.name)
                .arg(f)
                .arg(gf::core::describeFace(was, length), gf::core::describeFace(*now, length));
    }
    return {};
}

FaceFollowing followFaces(const gf::core::Group &group, const gf::core::ResultsSeries &mesh)
{
    FaceFollowing out;
    const int faces = count(mesh, "Face");
    std::vector<std::optional<gf::core::FaceSignature>> now(size_t(faces) + 1);
    for (int g = 1; g <= faces; ++g)
        now[size_t(g)] = faceSignature(mesh, g);
    for (const auto &[f, was] : group.signatures) {
        if (f >= 1 && f <= faces && now[size_t(f)] && gf::core::sameFace(was, *now[size_t(f)]))
            continue;  // still the face it was
        if (f >= 1 && f <= faces && !now[size_t(f)])
            continue;  // a mesh that does not measure its faces: nothing to say
        std::vector<int> matches;
        for (int g = 1; g <= faces; ++g)
            if (now[size_t(g)] && gf::core::sameFace(was, *now[size_t(g)]))
                matches.push_back(g);
        if (matches.size() == 1)
            out.moved[f] = matches.front();
        else
            out.lost.push_back(f);
    }
    return out;
}

namespace {

// Every node of the face is the solid's.
bool bounds(const gf::core::NamedSet &face, const std::set<vtkIdType> &solid)
{
    return !face.members.empty()
           && std::all_of(face.members.begin(), face.members.end(), [&](vtkIdType p) { return solid.count(p) > 0; });
}

} // namespace

std::vector<int> solidsOfFace(const gf::core::ResultsSeries &mesh, int face)
{
    std::vector<int> out;
    const gf::core::NamedSet *f = find(mesh, QString("Face%1").arg(face), true);
    for (int v = 1; f; ++v) {
        const gf::core::NamedSet *s = find(mesh, QString("Solid%1").arg(v), true);
        if (!s)
            break;
        if (bounds(*f, {s->members.begin(), s->members.end()}))
            out.push_back(v);
    }
    return out;
}

std::vector<int> facesOfSolid(const gf::core::ResultsSeries &mesh, int solid)
{
    std::vector<int> out;
    const gf::core::NamedSet *s = find(mesh, QString("Solid%1").arg(solid), true);
    if (!s)
        return out;
    const std::set<vtkIdType> nodes(s->members.begin(), s->members.end());
    for (int n = 1; const gf::core::NamedSet *f = find(mesh, QString("Face%1").arg(n), true); ++n)
        if (bounds(*f, nodes))
            out.push_back(n);
    return out;
}

bool addGroupSets(gf::core::ResultsSeries &mesh, const gf::core::Setup &setup, QString *error)
{
    const int faces = count(mesh, "Face"), solids = count(mesh, "Solid");
    std::vector<gf::core::NamedSet> added;
    for (const gf::core::Group &group : setup.groups) {
        if (const QString changed = faceChange(group, mesh, setup.units); !changed.isEmpty()) {
            if (error)
                *error = changed;
            return false;
        }
        // Lists sorted once, not trees: a solid's half million nodes took
        // most of an Apply's hold on the window (2026-12-24).
        std::vector<vtkIdType> nodes, elements;
        auto take = [](std::vector<vtkIdType> &all, const std::vector<vtkIdType> &more) {
            all.insert(all.end(), more.begin(), more.end());
        };
        auto once = [](std::vector<vtkIdType> &all) {
            if (!std::is_sorted(all.begin(), all.end()))
                std::sort(all.begin(), all.end());
            all.erase(std::unique(all.begin(), all.end()), all.end());
        };
        for (int f : group.faces) {
            if (f > faces) {
                if (error)
                    *error = QString("group \"%1\": face %2; the geometry has %3").arg(group.name).arg(f).arg(faces);
                return false;
            }
            const gf::core::NamedSet *s = find(mesh, QString("Face%1").arg(f), true);
            take(nodes, s->members);
        }
        for (int v : group.solids) {
            if (v > solids) {
                if (error)
                    *error = QString("group \"%1\": solid %2; the geometry has %3").arg(group.name).arg(v).arg(solids);
                return false;
            }
            const gf::core::NamedSet *n = find(mesh, QString("Solid%1").arg(v), true);
            const gf::core::NamedSet *e = find(mesh, QString("Solid%1").arg(v), false);
            take(nodes, n->members);
            if (e)
                take(elements, e->members);
        }
        once(nodes);
        once(elements);
        added.push_back({group.name, true, std::move(nodes)});
        if (!group.solids.empty())
            added.push_back({group.name, false, std::move(elements)});
    }
    mesh.sets.insert(mesh.sets.end(), std::make_move_iterator(added.begin()), std::make_move_iterator(added.end()));
    if (error)
        error->clear();
    return true;
}

} // namespace gf::mesh
