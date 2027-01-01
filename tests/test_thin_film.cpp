// Thin films (mesh/ThinFilm): a film known as one, meshed with a layer of
// 15-node prisms, each part's volume known by hand (fixtures/step/README.md).

#include "CellChecks.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"
#include "mesh/ThinFilm.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTextStream>

#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkHDFReader.h>
#include <vtkPartitionedDataSetCollection.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <set>
#include <vector>

using namespace gf::mesh;
using namespace gf::test;
using gf::core::NamedSet;
using gf::core::ResultsSeries;

namespace {
int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                                  \
    void name();                                    \
    static Register reg_##name(#name, name);        \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

constexpr double pi = std::numbers::pi;

ResultsSeries film(const char *file, double size, FilmRecipe layers = {}, QString *error = nullptr, double finer = 1)
{
    Recipe r;
    r.maxSize = size;
    r.order = 2;
    r.finer = finer;
    r.film = std::move(layers);
    QString e;
    ResultsSeries s = meshStep(QString(GF_FIXTURES) + "/step/" + file, r, &e);
    if (!e.isEmpty())
        std::printf("  (%s: %s)\n", file, qPrintable(e));
    if (error)
        *error = e;
    return s;
}
vtkUnstructuredGrid *grid(const ResultsSeries &s) { return s.points.empty() ? nullptr : s.points.front().grid.Get(); }
const NamedSet *setOf(const ResultsSeries &s, const QString &name, bool nodes)
{
    for (const NamedSet &n : s.sets)
        if (n.name == name && n.nodes == nodes)
            return &n;
    return nullptr;
}
bool near(double a, double b, double relative) { return std::abs(a - b) <= relative * std::abs(b); }

// The volume by the elements' own shape functions, VTK's (3 x 3 points
// through it are exact for a quadratic wedge's straight sides).
double volumeOf(vtkUnstructuredGrid *g, const std::vector<vtkIdType> &cells)
{
    const double t[3][2] = {{1 / 6., 1 / 6.}, {2 / 3., 1 / 6.}, {1 / 6., 2 / 3.}};
    const double z[3] = {0.5 - std::sqrt(0.15), 0.5, 0.5 + std::sqrt(0.15)}, w[3] = {5 / 18., 8 / 18., 5 / 18.};
    double all = 0;
    for (vtkIdType c : cells) {
        vtkCell *cell = g->GetCell(c);
        std::vector<double> d(size_t(3 * cell->GetNumberOfPoints()));
        for (const auto &uv : t)
            for (int k = 0; k < 3; ++k) {
                const double at[3] = {uv[0], uv[1], z[k]};
                cell->InterpolateDerivs(at, d.data());
                double j[3][3] = {};
                const size_t n = size_t(cell->GetNumberOfPoints());
                for (size_t i = 0; i < n; ++i) {
                    const auto x = point(g, cell->GetPointId(int(i)));
                    for (size_t a = 0; a < 3; ++a)
                        for (size_t b = 0; b < 3; ++b)
                            j[a][b] += d[a * n + i] * x[b];
                }
                const double det = j[0][0] * (j[1][1] * j[2][2] - j[1][2] * j[2][1])
                                   - j[0][1] * (j[1][0] * j[2][2] - j[1][2] * j[2][0])
                                   + j[0][2] * (j[1][0] * j[2][1] - j[1][1] * j[2][0]);
                all += det * w[k] / 6;
            }
    }
    return all;
}
std::vector<vtkIdType> everyCell(vtkUnstructuredGrid *g)
{
    std::vector<vtkIdType> all;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        all.push_back(c);
    return all;
}

// What holds of every film's mesh: prisms only, none folded, its volume,
// every outside side on a face of the geometry, no two nodes in one place.
void sound(const ResultsSeries &s, double volume, double within)
{
    vtkUnstructuredGrid *g = grid(s);
    CHECK(g);
    if (!g)
        return;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        if (g->GetCellType(c) != VTK_QUADRATIC_WEDGE) {
            CHECK(!"a cell that is no 15-node prism");
            break;
        }
    const Quality q = measure(g);
    CHECK(q.inverted == 0 && q.folded == 0 && q.wedges == g->GetNumberOfCells());
    const double v = volumeOf(g, everyCell(g));
    std::printf("  %lld prisms, %lld nodes, volume %.9g of %.9g, lean %.3g\n", (long long)g->GetNumberOfCells(),
                (long long)g->GetNumberOfPoints(), v, volume, q.maxLean);
    CHECK(near(v, volume, within));
    std::map<gf::core::SideKey, int> times;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        for (int f = 0; f < 5; ++f) {
            vtkCell *face = g->GetCell(c)->GetFace(f);
            std::vector<vtkIdType> corners;
            for (int k = 0; k < (face->GetNumberOfPoints() == 6 ? 3 : 4); ++k)
                corners.push_back(face->GetPointId(k));
            ++times[gf::core::sideKey(corners)];
        }
    const auto said = gf::core::sideFaces(g);
    size_t outside = 0, unsaid = 0;
    for (const auto &[key, n] : times) {
        CHECK(n <= 2);
        if (n == 1) {
            ++outside;
            unsaid += !said.count(key);
        }
    }
    CHECK(unsaid == 0 && said.size() == outside);
    std::set<std::array<double, 3>> places;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p)
        places.insert(point(g, p));
    CHECK(places.size() == size_t(g->GetNumberOfPoints()));
}

CASE(a_flat_film_is_one_layer_of_wide_prisms)
{
    QElapsedTimer clock;
    clock.start();
    const ResultsSeries s = film("film.step", 1);
    CHECK(clock.elapsed() < 5000);
    sound(s, 20, 1e-9);
    if (!grid(s))
        return;
    CHECK(misplacedCells(grid(s)) == 0);
    // 400 mm2 in triangles of about 1 mm: hundreds, not the millions a
    // size of a third of the thickness asks.
    CHECK(grid(s)->GetNumberOfCells() > 500 && grid(s)->GetNumberOfCells() < 2500);
}

CASE(a_hole_a_roll_and_a_bend_are_followed)
{
    sound(film("film-hole.step", 1), 0.05 * (400 - 4 * pi), 1e-5);
    sound(film("film-roll.step", 2), 20 * pi * (5.05 * 5.05 - 25), 2e-4);
    sound(film("film-bend.step", 1), 8 * (2 + pi / 4 * (1.21 - 1)), 2e-4);
}

CASE(a_rolled_films_nodes_are_on_both_its_sides)
{
    const ResultsSeries s = film("film-roll.step", 2);
    if (!grid(s))
        { CHECK(!"no mesh"); return; }
    for (vtkIdType p = 0; p < grid(s)->GetNumberOfPoints(); ++p) {
        const auto x = point(grid(s), p);
        const double r = std::hypot(x[0], x[1]);
        if (!(std::abs(r - 5) < 1e-9 || std::abs(r - 5.05) < 1e-9 || std::abs(r - 5.025) < 1e-9)) {
            std::printf("  at radius %.12g\n", r);
            { CHECK(!"a node on neither side nor half way"); return; }
        }
    }
}

CASE(a_curved_film_is_fine_enough_to_bend)
{
    // The root of 5 x 0.05 is 0.5: 628 mm2 in triangles of it, not of 2.
    const ResultsSeries s = film("film-roll.step", 2);
    CHECK(grid(s) && grid(s)->GetNumberOfCells() > 4000 && grid(s)->GetNumberOfCells() < 12000);
    CHECK(s.provenance.join("\n").contains("curved: ") && s.provenance.join("\n").contains("at 0.50"));
    CHECK(!film("film.step", 2).provenance.join("\n").contains("curved: "));
}

CASE(every_face_has_its_nodes_and_keeps_its_number)
{
    // The same faces as the tetrahedra's mesh has, by place and number.
    for (const char *file : {"film-hole.step", "film-bend.step"}) {
        const ResultsSeries s = film(file, 2);
        Recipe plain;
        plain.maxSize = 2;
        plain.order = 1;
        plain.throughWall = 0;
        const ResultsSeries t = meshStep(QString(GF_FIXTURES) + "/step/" + file, plain, nullptr);
        if (!grid(s) || !grid(t))
            { CHECK(!"no mesh"); return; }
        for (const char *field : {"face area", "face centre", "face thickness", "edge ends", "edge straight",
                                  "solid volume"}) {
            vtkDataArray *a = grid(s)->GetFieldData()->GetArray(field), *b = grid(t)->GetFieldData()->GetArray(field);
            CHECK(a && b && a->GetNumberOfTuples() == b->GetNumberOfTuples());
        }
        for (int f = 1;; ++f) {
            const NamedSet *a = setOf(s, QString("Face%1").arg(f), true), *b = setOf(t, QString("Face%1").arg(f), true);
            CHECK(!a == !b);
            if (!a || !b)
                break;
            double lo[2][3], hi[2][3];
            for (int k = 0; k < 2; ++k) {
                for (int d = 0; d < 3; ++d)
                    lo[k][d] = 1e30, hi[k][d] = -1e30;
                for (vtkIdType p : (k ? b : a)->members)
                    for (int d = 0; d < 3; ++d) {
                        const double x = point(grid(k ? t : s), p)[size_t(d)];
                        lo[k][d] = std::min(lo[k][d], x);
                        hi[k][d] = std::max(hi[k][d], x);
                    }
            }
            for (int d = 0; d < 3; ++d)
                CHECK(std::abs(lo[0][d] - lo[1][d]) < 0.05 && std::abs(hi[0][d] - hi[1][d]) < 0.05);
        }
    }
}

CASE(each_layer_is_a_solid_of_its_own)
{
    // A skin of 0.01 on each side, two elements through the core.
    const ResultsSeries s = film("film.step", 2, FilmRecipe{{{0.01, 1}, {0, 2}, {0.01, 1}}, 0});
    sound(s, 20, 1e-9);
    const double volumes[3] = {4, 12, 4};
    for (int k = 0; k < 3; ++k) {
        const NamedSet *cells = setOf(s, QString("Solid%1").arg(k + 1), false);
        CHECK(cells && setOf(s, QString("Solid%1").arg(k + 1), true));
        if (cells)
            CHECK(near(volumeOf(grid(s), cells->members), volumes[k], 1e-9));
    }
    CHECK(!setOf(s, "Solid4", false));
    if (const auto *v = grid(s) ? grid(s)->GetFieldData()->GetArray("solid volume") : nullptr)
        CHECK(v->GetNumberOfTuples() == 3 && near(const_cast<vtkDataArray *>(v)->GetComponent(1, 0), 12, 1e-6));
}

CASE(a_surface_alone_is_a_film_once_it_has_a_thickness)
{
    for (const auto &[where, low, high] : {std::tuple{"middle", -0.025, 0.025}, {"front", 0.0, 0.05}, {"back", -0.05, 0.0}}) {
        const ResultsSeries s = film("surface.step", 2, FilmRecipe{{}, 0, 0.05, where});
        sound(s, 20, 1e-6);
        if (!grid(s))
            continue;
        double b[6];
        grid(s)->GetBounds(b);
        CHECK(std::abs(b[4] - low) < 1e-9 && std::abs(b[5] - high) < 1e-9);
        // Face 1 is the file's own: where it was, or half the thickness back.
        const NamedSet *own = setOf(s, "Face1", true);
        CHECK(own && !own->members.empty());
        const double z = QString(where) == "middle" ? -0.025 : 0;
        for (vtkIdType p : own->members)
            CHECK(std::abs(point(grid(s), p)[2] - z) < 1e-9);
        CHECK(s.provenance.join("\n").contains("surface alone"));
    }
    // Three faces, each by itself in the file; film-bend's film.
    const ResultsSeries bent = film("surface-bend.step", 1, FilmRecipe{{{0.02, 1}, {0, 1}}, 0, 0.1});
    sound(bent, 17.319469, 2e-5);
    CHECK(setOf(bent, "Face14", true) && !setOf(bent, "Face15", true) &&  // 2 x 3 and a rim of 8
          setOf(bent, "Solid2", false));
    QString error;
    CHECK(film("surface.step", 2, {}, &error).points.empty() && error.contains("thickness"));
    CHECK(film("film.step", 2, FilmRecipe{{}, 0, 0.1}, &error).points.empty() && error.contains("already"));
    // A quarter turn of radius 1.05 cannot be 3 thick about its middle.
    CHECK(film("surface-bend.step", 1, FilmRecipe{{}, 0, 3}, &error).points.empty() && !error.isEmpty());
}

CASE(layers_start_from_the_side_asked)
{
    for (const int from : {5, 6}) {  // gmsh's box: 5 is z = 0, 6 is z = 0.05
        const ResultsSeries s = film("film.step", 4, FilmRecipe{{{0.01, 1}, {0.04, 1}}, from});
        const NamedSet *first = setOf(s, "Solid1", true), *face = setOf(s, QString("Face%1").arg(from), true);
        CHECK(first && face);
        if (!first || !face)
            continue;
        const std::set<vtkIdType> in(first->members.begin(), first->members.end());
        bool all = !face->members.empty();
        for (vtkIdType p : face->members)
            all = all && in.count(p);
        CHECK(all);
    }
}

CASE(finer_is_finer_both_ways)
{
    const ResultsSeries a = film("film.step", 2), b = film("film.step", 2, {}, nullptr, 2);
    if (!grid(a) || !grid(b))
        { CHECK(!"no mesh"); return; }
    const double ratio = double(grid(b)->GetNumberOfCells()) / double(grid(a)->GetNumberOfCells());
    std::printf("  %.2f times as many\n", ratio);
    CHECK(ratio > 6 && ratio < 10);  // four along the film, two through it
}

CASE(what_is_no_film_is_said_so_with_the_reason)
{
    const struct {
        const char *file, *words;
    } no[] = {{"film-taper.step", "thickness"}, {"film-fold.step", "sharp"}, {"box.step", "wide"},
              {"ball.step", "no film"}, {"twoboxes.step", "one solid"}};
    for (const auto &[file, words] : no) {
        QString error;
        const ResultsSeries s = film(file, 2, {}, &error);
        CHECK(s.points.empty() && error.contains(words) && error.contains(file));
    }
}

CASE(layers_that_do_not_make_up_the_thickness_are_refused)
{
    QString error;
    CHECK(film("film.step", 4, FilmRecipe{{{0.01, 1}, {0.03, 1}}, 0}, &error).points.empty());
    CHECK(error.contains("0.04") && error.contains("0.05"));
    CHECK(film("film.step", 4, FilmRecipe{{{0.03, 1}, {0, 1}, {0.03, 1}}, 0}, &error).points.empty());
    CHECK(film("film.step", 4, FilmRecipe{{{0, 1}, {0, 1}}, 0}, &error).points.empty());
    CHECK(film("film.step", 4, FilmRecipe{{{0.05, 0}}, 0}, &error).points.empty());
    CHECK(film("film.step", 4, FilmRecipe{{}, 1}, &error).points.empty());  // a face of the rim
    CHECK(error.contains("face 1"));
}

CASE(the_levels_are_the_layers)
{
    QString e;
    const FilmLevels l = filmLevels({{0.01, 1}, {0, 2}, {0.01, 1}}, 0.05, 1, &e);
    CHECK(e.isEmpty() && l.at.size() == 5 && (l.layerOf == std::vector<int>{0, 1, 1, 2}));
    const double want[] = {0, 0.2, 0.5, 0.8, 1};
    for (size_t k = 0; k < l.at.size() && k < 5; ++k)
        CHECK(std::abs(l.at[k] - want[k]) < 1e-12);
    CHECK(filmLevels({}, 0.05, 1.5, &e).layerOf.size() == 2);
}

CASE(a_film_goes_to_a_recipe_and_back)
{
    Recipe r;
    r.maxSize = 1;
    r.order = 2;
    r.film = FilmRecipe{{{0.01, 1}, {0, 2}}, 6, 0.05, "back", 0.02};
    const Recipe back = recipeFrom(recipeJson(r));
    CHECK(back.film == r.film && back.order == 2);
    CHECK(!recipeFrom(QJsonObject{{"maxSize", 1}}).film);
    // A film's elements are quadratic unless said otherwise, which is refused.
    CHECK(recipeFrom(QJsonObject{{"maxSize", 1}, {"film", QJsonObject{}}}).order == 2);
    QString error;
    r.order = 1;
    meshStep(QString(GF_FIXTURES) + "/step/film.step", r, &error);
    CHECK(error.contains("order"));
}

// As high as asked at its highest, as thick as before everywhere, and its edges where they were.
CASE(an_uneven_film_is_as_thick_as_it_was)
{
    FilmRecipe r;
    r.uneven = 0.1;
    const ResultsSeries flat = film("film.step", 2), a = film("film.step", 2, r), b = film("film.step", 2, r);
    if (!grid(flat) || !grid(a) || !grid(b) || grid(a)->GetNumberOfPoints() != grid(flat)->GetNumberOfPoints())
        { CHECK(!"no such mesh"); return; }
    double most = 0, aside = 0, again = 0, thick = 0;
    for (vtkIdType p = 0; p < grid(a)->GetNumberOfPoints(); ++p) {
        const auto x = point(grid(flat), p), y = point(grid(a), p), z = point(grid(b), p);
        most = std::max(most, std::abs(y[2] - x[2]));
        aside = std::max({aside, std::abs(y[0] - x[0]), std::abs(y[1] - x[1])});
        again = std::max(again, std::abs(y[2] - z[2]));
    }
    for (vtkIdType c = 0; c < grid(a)->GetNumberOfCells(); ++c)
        for (int k = 0; k < 3; ++k)
            thick = std::max(thick, std::abs(point(grid(a), grid(a)->GetCell(c)->GetPointId(k + 3))[2] - point(grid(a), grid(a)->GetCell(c)->GetPointId(k))[2] - 0.05));
    CHECK(std::abs(most - 0.005) < 1e-12 && aside < 1e-12 && again == 0 && thick < 1e-12);
}

CASE(the_same_film_gives_the_same_mesh)
{
    const ResultsSeries a = film("film-bend.step", 1), b = film("film-bend.step", 1);
    if (!grid(a) || !grid(b) || grid(a)->GetNumberOfPoints() != grid(b)->GetNumberOfPoints())
        { CHECK(!"not the same"); return; }
    for (vtkIdType p = 0; p < grid(a)->GetNumberOfPoints(); ++p)
        if (point(grid(a), p) != point(grid(b), p))
            { CHECK(!"a node moved"); return; }
}

// The flat film solved by the real ccx through gf-study: its nodes' places
// and movements, from ccx's own .frd. Empty if it did not run.
struct Moved {
    std::vector<std::array<double, 3>> at, by;
};
Moved solved(const QString &gfStudy, const QString &folder, double size, const QJsonObject &film, const QJsonObject &materials,
             const QJsonObject &assign, const QJsonArray &supports, const QJsonObject &step, const QJsonObject &orientations = {},
             const char *part = "film.step", const QJsonObject &named = {})
{
    QDir(folder).removeRecursively();
    QDir().mkpath(folder);
    Moved out;
    QFile::copy(QString(GF_FIXTURES) + "/step/" + part, folder + "/film.step");
    QJsonObject setup{{"units", "mm-N-s"},
                      {"groups", QJsonObject{{"First", QJsonObject{{"solids", QJsonArray{1}}}},
                                             {"Second", QJsonObject{{"solids", QJsonArray{2}}}},
                                             {"Rim", QJsonObject{{"faces", QJsonArray{1, 2, 3, 4}}}},
                                             {"Low X", QJsonObject{{"faces", QJsonArray{1}}}},
                                             {"Low Y", QJsonObject{{"faces", QJsonArray{3}}}},
                                             {"Bottom", QJsonObject{{"faces", QJsonArray{5}}}},
                                             {"Top", QJsonObject{{"faces", QJsonArray{6}}}}}},
                      {"materials", materials}, {"assign", assign}, {"supports", supports}, {"steps", QJsonArray{step}}};
    if (!named.isEmpty())
        setup["groups"] = named;
    else if (QString(part) != "film.step")
        setup["groups"] = QJsonObject{{"First", QJsonObject{{"solids", QJsonArray{1}}}}};
    else if (film["layers"].toArray().size() < 2) {
        QJsonObject groups = setup["groups"].toObject();
        groups.remove("Second");
        setup["groups"] = groups;
    }
    if (!orientations.isEmpty())
        setup["orientations"] = orientations;
    const QJsonObject study{
        {"format", "gridforge-study"}, {"version", "1.0"}, {"setup", setup},
        {"steps", QJsonArray{QJsonObject{{"id", "part"}, {"kind", "input"}, {"file", "film.step"}},
                             QJsonObject{{"id", "mesh"}, {"kind", "mesh"}, {"by", "gridforge"}, {"inputs", QJsonObject{{"geometry", "part.file"}}},
                                         {"parameters", QJsonObject{{"maxSize", size}, {"film", film}}}},
                             QJsonObject{{"id", "solve"}, {"kind", "solve"}, {"by", QJsonObject{{"toolkit", "calculix"}}},
                                         {"inputs", QJsonObject{{"mesh", "mesh.mesh"}}},
                                         {"parameters", QJsonObject{{"kind", "structural.static"}}}}}}};
    QFile to(folder + "/study.json");
    if (!to.open(QIODevice::WriteOnly) || to.write(QJsonDocument(study).toJson()) <= 0)
        return out;
    to.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", folder});
    if (!run.waitForFinished(300000) || run.exitCode() != 0) {
        std::printf("%s\n", run.readAll().constData());
        return out;
    }
    QFile frd(folder + "/steps/solve/runs/1/work/job.frd");
    if (!frd.open(QIODevice::ReadOnly | QIODevice::Text))
        return out;
    std::vector<std::array<double, 3>> *into = nullptr;
    while (!frd.atEnd()) {
        const QByteArray line = frd.readLine();
        if (line.startsWith("    2C"))
            into = &out.at;
        else if (line.startsWith(" -4")) {
            into = line.contains("DISP") ? &out.by : nullptr;
            if (into)
                into->clear();  // the last increment's
        } else if (line.startsWith(" -3"))
            into = nullptr;
        else if (into && line.startsWith(" -1"))
            into->push_back({line.mid(13, 12).toDouble(), line.mid(25, 12).toDouble(), line.mid(37, 12).toDouble()});
    }
    return out;
}

// The curvatures of w = (a x^2 + b y^2) / 2 + c x y + d x + e y + f through
// the underside's nodes, by least squares.
std::array<double, 3> curvature(const Moved &m)
{
    double a[6][7] = {};
    for (size_t k = 0; k < m.at.size() && k < m.by.size(); ++k) {
        const auto [x, y, z] = m.at[k];
        if (std::abs(z) > 1e-9 || x < 2 || y < 2 || x > 18 || y > 18)  // clear of the edges, where theory ends
            continue;
        const double r[7] = {x * x / 2, y * y / 2, x * y, x, y, 1, m.by[k][2]};
        for (int i = 0; i < 6; ++i)
            for (int j = 0; j < 7; ++j)
                a[i][j] += r[i] * r[j];
    }
    for (int i = 0; i < 6; ++i) {
        int p = i;
        for (int j = i; j < 6; ++j)
            if (std::abs(a[j][i]) > std::abs(a[p][i]))
                p = j;
        std::swap(a[i], a[p]);
        for (int j = 0; j < 6; ++j)
            if (const double f = a[j][i] / a[i][i]; j != i)
                for (int k = i; k < 7; ++k)
                    a[j][k] -= f * a[i][k];
    }
    return {a[0][6] / a[0][0], a[1][6] / a[1][1], a[2][6] / a[2][2]};
}

// What the results hold for the film's two sides, one prism after another: its middle as it was made, its stress at
// its first side and at its far one (X, Y, through, XY, Y-through, X-through).
struct OfPrism {
    double x = 0, y = 0, z = 0;
    double first[6] = {}, far[6] = {};
};
std::vector<OfPrism> layered(const QString &folder)
{
    std::vector<OfPrism> out;
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName((folder + "/steps/solve/runs/1/results/results.vtkhdf").toLocal8Bit().constData());
    reader->UpdateInformation();
    reader->SetStep(reader->GetNumberOfSteps() - 1);
    reader->Update();
    vtkUnstructuredGrid *grid = gf::core::modelBlock(vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0)));
    vtkDataArray *first = grid ? grid->GetCellData()->GetArray("STRESS in the film, first side (derived)") : nullptr;
    vtkDataArray *far = grid ? grid->GetCellData()->GetArray("STRESS in the film, far side (derived)") : nullptr;
    CHECK(first && far);
    for (vtkIdType c = 0; first && far && c < grid->GetNumberOfCells(); ++c) {
        OfPrism p;
        for (int k = 0; k < 6; ++k) {
            const double *at = grid->GetPoint(grid->GetCell(c)->GetPointId(k));
            p.x += at[0] / 6, p.y += at[1] / 6, p.z += at[2] / 6;
        }
        first->GetTuple(c, p.first), far->GetTuple(c, p.far);
        out.push_back(p);
    }
    return out;
}

// Laminate theory, the two layers alike in stiffness: at a height z from the middle the film shrinks by
// e (t / h - z 6 t (h - t) / h^3), and the skin is stressed by what it wanted more.
void layersCurled(const QString &folder, double t, double h)
{
    double off = 0;
    const double most = 4000 / 0.91 * (1e-5 + 0.3 * 4e-6);
    for (const OfPrism &p : layered(folder)) {
        if (p.x < 2 || p.y < 2 || p.x > 18 || p.y > 18)
            continue;
        const bool skin = p.z < t;
        for (bool far : {false, true}) {
            const double z = (skin ? (far ? t : 0) : (far ? h : t)) - h / 2, share = (skin ? 1 : 0) - t / h + z * 6 * t * (h - t) / (h * h * h);
            const double *s = far ? p.far : p.first;
            off = std::max({off, std::abs(s[0] - 4000 / 0.91 * share * (1e-5 + 0.3 * 4e-6)), std::abs(s[1] - 4000 / 0.91 * share * (4e-6 + 0.3 * 1e-5)),
                            std::abs(s[2]), std::abs(s[3]), std::abs(s[4]), std::abs(s[5])});
        }
    }
    std::printf("  curled, by layer: within %.4f of the most the skin could hold\n", off / most);
    CHECK(off < 0.01 * most);
}

void layersSheared(const QString &folder, double q, double h)
{
    double off = 0, through = 0, mean = 0, n = 0;
    for (const OfPrism &p : layered(folder)) {
        if (p.x < 2 || p.y < 2 || p.x > 16 || p.y > 18)
            continue;
        const double *s = p.z < h / 2 ? p.far : p.first;  // at the border
        off = std::max({off, std::abs(std::abs(s[5]) / (1.5 * q * (20 - p.x) / h) - 1),
                        std::abs((p.z < h / 2 ? p.first : p.far)[5]) / (1.5 * q * (20 - p.x) / h)});
        through = std::max(through, std::abs(s[2] + q / 2)), mean += s[2], ++n;
    }
    std::printf("  sheared between its layers: within %.3f of a beam's; pressed there by %.4f of the pressure on average (a half by hand), within %.3f\n", off, -mean / n / q, through / q);
    CHECK(off < 0.05 && near(-mean / n, q / 2, 0.01) && through < 0.5 * q);
}

// Rolled by most of a radian, the stress through the film is still none: its axes went with it.
// Through the border the skin's pull, by the film's curve, as the skin of a balloon presses: N / R.
void layersRolled(const QString &folder, double t, double radius)
{
    double pull = 0, by = 0, off = 0;
    const std::vector<OfPrism> all = layered(folder);
    auto inside = [](const OfPrism &p) { return p.x > 3 && p.y > 3 && p.x < 17 && p.y < 17; };
    for (const OfPrism &p : all)
        if (inside(p) && p.z < t)
            by += (p.first[0] + p.far[0]) / 2 * t / radius, pull += 1;
    by /= pull;
    for (const OfPrism &p : all)
        if (inside(p))
            off = std::max(off, std::abs((p.z < t ? p.far : p.first)[2] / by - 1));
    std::printf("  rolled, between its layers: pulled apart by %.5f MPa by hand, within %.3f of it\n", by, off);
    CHECK(off < 0.05);
    double most = 0, through = 0;
    for (const OfPrism &p : layered(folder))
        if (p.x > 2 && p.y > 2 && p.x < 18 && p.y < 18)
            for (const double *s : {p.first, p.far})
                most = std::max(most, std::abs(s[0])), through = std::max({through, std::abs(s[2]), std::abs(s[5])});
    std::printf("  rolled, by layer: %.3f MPa along it, %.3f of that through it\n", most, through / most);
    CHECK(most > 1 && through < 0.02 * most);
}

int films(const QString &gfStudy, const QString &out)
{
    const QJsonObject plain{{"values", QJsonObject{{"YoungsModulus", 4000}, {"PoissonRatio", 0.3}}}};
    auto shrinking = [&](double x, double y) {
        QJsonObject m = plain;
        m["shrinkage"] = QJsonObject{{"X", x}, {"Y", y}};
        return m;
    };
    const QJsonArray output{"displacement"}, byLayer{"displacement", "stress by layer"};
    // All but floating: quarter of a film, cut on two planes of symmetry,
    // on springs too soft to matter (the film's own D / L^4 is 3e-7).
    const QJsonArray floating{QJsonObject{{"group", "Low X"}, {"symmetry", true}}, QJsonObject{{"group", "Low Y"}, {"symmetry", true}},
                              QJsonObject{{"group", "Bottom"}, {"elastic", QJsonObject{{"stiffness", 1e-11}}}}};
    const QJsonObject skin{{"layers", QJsonArray{QJsonObject{{"thickness", 0.01}}, QJsonObject{}}}};
    const double t = 0.01, h = 0.05;

    // A square plate held round its rim under pressure (Timoshenko and
    // Woinowsky-Krieger, table 35): 0.00126532 q a^4 / D, D = E h^3 / (12 (1 - nu^2)).
    const Moved pressed = solved(gfStudy, out + "/pressed", 0.5, {}, {{"Film", plain}}, {{"First", "Film"}},
                                 {QJsonObject{{"group", "Rim"}, {"fixed", true}}},
                                 {{"name", "Press"}, {"kind", "static"}, {"output", output},
                                  {"loads", QJsonArray{QJsonObject{{"group", "Top"}, {"pressure", 1e-6}}}}});
    double most = 0;
    for (const auto &u : pressed.by)
        most = std::max(most, std::abs(u[2]));
    const double plate = 0.00126532e-6 * std::pow(20, 4) / (4000 * h * h * h / 12 / 0.91);
    std::printf("  pressed: %.4f of plate theory\n", most / plate);
    CHECK(most / plate > 0.975 && most / plate < 1.002);

    // A skin that shrinks on a core of the same stiffness: in each of its
    // directions the film curls by 6 e t (h - t) / h^3, whatever Poisson's ratio.
    const double k = 6 * t * (h - t) / (h * h * h);
    const Moved curled = solved(gfStudy, out + "/curled", 1, skin, {{"Skin", shrinking(1e-5, 4e-6)}, {"Core", plain}},
                                {{"First", "Skin"}, {"Second", "Core"}}, floating,
                                {{"name", "Curl"}, {"kind", "static"}, {"nonlinear geometry", false}, {"output", byLayer}});
    const auto c = curvature(curled);
    std::printf("  curled: %.4f along X and %.4f along Y of laminate theory, twist %.2g of it\n", c[0] / (k * 1e-5), c[1] / (k * 4e-6), c[2] / (k * 1e-5));
    // The skin is the underside (face 5, the lower number): it shrinks, and
    // the film's edges go down.
    CHECK(near(-c[0], k * 1e-5, 0.01) && near(-c[1], k * 4e-6, 0.01) && std::abs(c[2]) < 0.01 * k * 1e-5);

    layersCurled(out + "/curled", t, h);

    // Two like layers, one on the other, held along one edge and pressed: the shear between them is 1.5 q (L - x) / h,
    // and none at the faces (a beam's, no Poisson's ratio).
    const QJsonObject halves{{"layers", QJsonArray{QJsonObject{{"thickness", h / 2}}, QJsonObject{}}}};
    const QJsonObject beam{{"values", QJsonObject{{"YoungsModulus", 4000}, {"PoissonRatio", 0}}}};
    solved(gfStudy, out + "/sheared", 0.5, halves, {{"Beam", beam}}, {{"First", "Beam"}, {"Second", "Beam"}},
           {QJsonObject{{"group", "Low X"}, {"fixed", true}}},
           {{"name", "Press"}, {"kind", "static"}, {"nonlinear geometry", false}, {"output", byLayer},
            {"loads", QJsonArray{QJsonObject{{"group", "Top"}, {"pressure", 1e-6}}}}});
    layersSheared(out + "/sheared", 1e-6, h);

    // Turned, X and Y change places.
    const Moved turned = solved(gfStudy, out + "/turned", 1, skin, {{"Skin", shrinking(1e-5, 4e-6)}, {"Core", plain}},
                                {{"First", "Skin"}, {"Second", "Core"}}, floating,
                                {{"name", "Curl"}, {"kind", "static"}, {"nonlinear geometry", false}, {"output", output}},
                                {{"First", QJsonObject{{"X", QJsonObject{{"y", 1}}}, {"Y", QJsonObject{{"x", 1}}}}}});
    const auto d = curvature(turned);
    CHECK(near(-d[0], k * 4e-6, 0.01) && near(-d[1], k * 1e-5, 0.01));

    // Shrinking 0.2 % along X alone it rolls into an arc of radius 1 / (k e)
    // = 26.0 mm, held along one edge: the far edge at R sin(L / R), R (1 - cos(L / R)) down.
    const double e = 0.002, radius = 1 / (k * e), turn = 20 / radius;
    const Moved rolled = solved(gfStudy, out + "/rolled", 1, skin, {{"Skin", shrinking(e, 0)}, {"Core", plain}},
                                {{"First", "Skin"}, {"Second", "Core"}},
                                {QJsonObject{{"group", "Low X"}, {"displacement", QJsonObject{{"x", 0}, {"z", 0}}}},
                                 QJsonObject{{"group", "Low Y"}, {"symmetry", true}}},
                                {{"name", "Roll"}, {"kind", "static"}, {"output", byLayer}});
    layersRolled(out + "/rolled", t, radius);
    double x = 0, z = 0, base = 0;
    int ends = 0, starts = 0;
    for (size_t n = 0; n < rolled.at.size() && n < rolled.by.size(); ++n) {
        if (std::abs(rolled.at[n][0] - 20) < 1e-6)
            x += rolled.at[n][0] + rolled.by[n][0], z += rolled.by[n][2], ++ends;
        if (std::abs(rolled.at[n][0]) < 1e-6)
            base += rolled.by[n][2], ++starts;
    }
    const double across = x / std::max(ends, 1), down = base / std::max(starts, 1) - z / std::max(ends, 1);
    std::printf("  rolled: the edge at %.3f (%.3f by hand), %.3f down (%.3f)\n", across, radius * std::sin(turn), down, radius * (1 - std::cos(turn)));
    CHECK(near(across, radius * std::sin(turn), 0.01) && near(down, radius * (1 - std::cos(turn)), 0.01));

    // The tube rings oval, free in the air: Rayleigh's sqrt(36/5 E h^2 / (12 rho R^4)) / 2 pi.
    QJsonObject weighed{{"values", QJsonObject{{"YoungsModulus", 4000}, {"PoissonRatio", 0}, {"Density", 1.4e-9}}}};
    solved(gfStudy, out + "/ringing", 2, {}, {{"Film", weighed}}, {{"First", "Film"}}, {},
           {{"name", "Ring"}, {"kind", "frequency"}, {"modes", 8}, {"output", output}}, {}, "film-roll.step");
    const double rings = std::sqrt(7.2 * 4000 * h * h / (12 * 1.4e-9 * std::pow(5.025, 4))) / (2 * pi);
    QFile dat(out + "/ringing/steps/solve/runs/1/work/job.dat");
    double oval = 0;
    if (dat.open(QIODevice::ReadOnly | QIODevice::Text))
        while (!dat.atEnd() && oval == 0) {
            const QStringList f = QString::fromUtf8(dat.readLine()).simplified().split(' ');
            if (f.size() == 5 && f[0] == "7")
                oval = f[3].toDouble();
        }
    std::printf("  ringing: %.2f Hz (%.2f by Rayleigh)\n", oval, rings);
    CHECK(near(oval, rings, 0.01));
    return failures;
}
// A sheet stretched 5 % between two grips, which keep it from narrowing there: in between it is pressed across, a
// seven-hundredth of the pull, and wrinkles. Bending against the pull gives the wave 2 sqrt(pi) (B / T)^(1/4) sqrt(L)
// (Cerda and Mahadevan 2003): k^4 B = T (pi / L)^2, B the sheet's stiffness in bending, T its pull for each length.
int wrinkles(const QString &gfStudy, const QString &out)
{
    const double e = 0.05, h = 0.05, length = 250, E = 1000, nu = 0.45;
    const QJsonObject sheet{{"values", QJsonObject{{"YoungsModulus", E}, {"PoissonRatio", nu}}}};
    const QJsonObject groups{{"First", QJsonObject{{"solids", QJsonArray{1}}}}, {"Low X", QJsonObject{{"faces", QJsonArray{1}}}},
                             {"Grip", QJsonObject{{"faces", QJsonArray{2}}}}, {"Low Y", QJsonObject{{"faces", QJsonArray{3}}}}};
    const Moved m = solved(gfStudy, out, 3, {{"uneven", 0.2}}, {{"Sheet", sheet}}, {{"First", "Sheet"}},
                           {QJsonObject{{"group", "Low X"}, {"symmetry", true}}, QJsonObject{{"group", "Low Y"}, {"symmetry", true}}},
                           {{"name", "Stretch"}, {"kind", "static"}, {"nonlinear geometry", true}, {"output", QJsonArray{"displacement"}},
                            {"increments", QJsonObject{{"initial", 0.005}, {"max", 0.025}, {"min", 1e-7}}},
                            {"loads", QJsonArray{QJsonObject{{"group", "Grip"}, {"displacement", QJsonObject{{"x", e * length / 2}, {"y", 0}, {"z", 0}}}}}}},
                           {}, "film-sheet.step", groups);
    // Across its middle: the wave nearest to it, by least squares.
    std::vector<std::array<double, 2>> line;
    double low = 1e9, high = -1e9;
    for (size_t k = 0; k < m.at.size() && k < m.by.size(); ++k)
        if (std::abs(m.at[k][0]) < 1e-6 && m.at[k][1] < 40) {
            line.push_back({m.at[k][1] + m.by[k][1], m.by[k][2]});
            low = std::min(low, m.by[k][2]), high = std::max(high, m.by[k][2]);
        }
    double wave = 0, least = 1e99;
    for (double w = 6; w < 40; w += 0.1) {
        double n = 0, c = 0, cc = 0, z = 0, cz = 0, zz = 0;
        for (const auto &[y, up] : line) {
            const double k = std::cos(2 * pi * y / w);
            ++n, c += k, cc += k * k, z += up, cz += k * up, zz += up * up;
        }
        const double b = (n * cz - c * z) / (n * cc - c * c), a = (z - b * c) / n, left = zz - a * z - b * cz;
        if (left < least)
            least = left, wave = w;
    }
    const double by = 2 * std::sqrt(pi) * std::pow(h * h / (12 * (1 - nu * nu) * e), 0.25) * std::sqrt(length);
    std::printf("  wrinkled: waves of %.1f mm (%.1f by the law), %.2f mm from crest to trough\n", wave, by, high - low);
    CHECK(line.size() > 20 && near(wave, by, 0.15) && high - low > 5 * h);
    return failures;
}
} // namespace

int main(int argc, char **argv)
{
    if (argc == 4 && QString(argv[1]) == "--solved")
        return films(argv[2], argv[3]) ? 1 : 0;
    if (argc == 4 && QString(argv[1]) == "--wrinkled")
        return wrinkles(argv[2], argv[3]) ? 1 : 0;
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
