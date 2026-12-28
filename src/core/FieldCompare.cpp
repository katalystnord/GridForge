#include "core/FieldCompare.h"
#include "core/Hdf5.h"
#include "core/ResultsSeries.h"
#include "core/Study.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>

#include <vtkCell.h>
#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkGenericCell.h>
#include <vtkHDFReader.h>
#include <vtkInformation.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkStaticCellLocator.h>
#include <vtkStreamingDemandDrivenPipeline.h>
#include <vtkStringArray.h>
#include <vtkUnsignedCharArray.h>
#include <vtkXMLUnstructuredGridReader.h>
#include <vtkXMLUnstructuredGridWriter.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace gf::core {

namespace {

constexpr double nothing = std::numeric_limits<double>::quiet_NaN();

double dot(const Place &a, const Place &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Place cross(const Place &a, const Place &b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Place scaled(const Place &a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
Place sum(const Place &a, const Place &b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
double size(const Place &a) { return std::sqrt(dot(a, a)); }
bool known(const Pixel &p) { return std::isfinite(p[0]) && std::isfinite(p[1]); }

QString said(vtkFieldData *of, const char *name)
{
    auto *s = vtkStringArray::SafeDownCast(of->GetAbstractArray(name));
    return s && s->GetNumberOfValues() > 0 ? QString::fromStdString(s->GetValue(0)) : QString();
}
std::optional<double> number(vtkFieldData *of, const char *name)
{
    vtkDataArray *a = of->GetArray(name);
    if (!a || a->GetNumberOfTuples() < 1 || !std::isfinite(a->GetTuple1(0)))
        return std::nullopt;
    return a->GetTuple1(0);
}

// Two landmarks of one name: apart from case and spacing (field-export, 3.1).
QString key(const QString &name) { return name.simplified().toCaseFolded().remove(' '); }

vtkSmartPointer<vtkDoubleArray> column(vtkPointData *in, const QString &name, vtkIdType rows, std::initializer_list<const char *> parts = {})
{
    auto a = vtkSmartPointer<vtkDoubleArray>::New();
    a->SetName(name.toUtf8().constData());
    a->SetNumberOfComponents(parts.size() ? int(parts.size()) : 1);
    int c = 0;
    for (const char *p : parts)
        a->SetComponentName(c++, p);
    a->SetNumberOfTuples(rows);
    a->Fill(nothing);
    in->AddArray(a);
    return a;
}

// The faces of the model's cells that lie in a set of its nodes and in one
// cell only, as cells of their own over the model's points, and which way
// they look, on the whole.
struct Face {
    vtkSmartPointer<vtkUnstructuredGrid> cells;
    Place outward{};
};
Face faceOf(vtkUnstructuredGrid *model, vtkUnstructuredGrid *set)
{
    // The set's points are the model's, by place.
    std::set<Place> wanted;
    for (vtkIdType i = 0; i < set->GetNumberOfPoints(); ++i) {
        Place p;
        set->GetPoint(i, p.data());
        wanted.insert(p);
    }
    std::vector<bool> in(model->GetNumberOfPoints());
    for (vtkIdType i = 0; i < model->GetNumberOfPoints(); ++i) {
        Place p;
        model->GetPoint(i, p.data());
        in[i] = wanted.count(p) > 0;
    }
    struct Side {
        int type = 0, times = 0;
        std::vector<vtkIdType> points;
        Place outward{};
    };
    std::map<std::vector<vtkIdType>, Side> sides;
    vtkNew<vtkGenericCell> cell;
    for (vtkIdType c = 0; c < model->GetNumberOfCells(); ++c) {
        model->GetCell(c, cell);
        for (int f = 0; f < cell->GetNumberOfFaces(); ++f) {
            vtkCell *face = cell->GetFace(f);
            std::vector<vtkIdType> points;
            for (vtkIdType i = 0; i < face->GetNumberOfPoints(); ++i)
                points.push_back(face->GetPointId(i));
            if (points.size() < 3 || !std::all_of(points.begin(), points.end(), [&](vtkIdType p) { return bool(in[p]); }))
                continue;
            std::vector<vtkIdType> id = points;
            std::sort(id.begin(), id.end());
            Side &side = sides[id];
            if (++side.times > 1)
                continue;
            side.type = face->GetCellType();
            side.points = points;
            // Its area and direction from its corners; out is away from the
            // middle of its cell.
            const int corners = face->GetNumberOfEdges();
            Place middle{}, body{}, area{}, first;
            model->GetPoint(points[0], first.data());
            for (int i = 0; i < corners; ++i) {
                Place a, b;
                model->GetPoint(points[i], a.data());
                model->GetPoint(points[(i + 1) % corners], b.data());
                middle = sum(middle, scaled(a, 1. / corners));
                area = sum(area, scaled(cross(sum(a, scaled(first, -1)), sum(b, scaled(first, -1))), 0.5));
            }
            for (vtkIdType i = 0; i < cell->GetNumberOfPoints(); ++i) {
                Place p;
                cell->GetPoints()->GetPoint(i, p.data());
                body = sum(body, scaled(p, 1. / cell->GetNumberOfPoints()));
            }
            side.outward = dot(area, sum(middle, scaled(body, -1))) < 0 ? scaled(area, -1) : area;
        }
    }
    Face out;
    out.cells = vtkSmartPointer<vtkUnstructuredGrid>::New();
    out.cells->SetPoints(model->GetPoints());
    for (const auto &[id, side] : sides) {
        if (side.times != 1)
            continue;
        out.cells->InsertNextCell(side.type, vtkIdType(side.points.size()), side.points.data());
        out.outward = sum(out.outward, side.outward);
    }
    const double length = size(out.outward);
    out.outward = length > 0 ? scaled(out.outward, 1 / length) : Place{};
    return out;
}

} // namespace

Place Placement::on(const Pixel &p) const
{
    return sum(origin, sum(scaled(right, scale * p[0]), scaled(down, scale * p[1])));
}

MeasuredField readMeasuredField(const QString &path, QString *error)
{
    const QString name = QFileInfo(path).fileName();
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return MeasuredField{};
    };
    if (error)
        error->clear();
    vtkNew<vtkXMLUnstructuredGridReader> reader;
    if (!QFileInfo(path).isFile() || !reader->CanReadFile(path.toUtf8().constData()))
        return fail("cannot read " + path + " as a measured field (.vtu)");
    reader->SetFileName(path.toUtf8().constData());
    reader->Update();
    MeasuredField m;
    m.grid = reader->GetOutput();
    m.name = name;
    vtkFieldData *of = m.grid->GetFieldData();
    vtkPointData *pd = m.grid->GetPointData();
    if (of->HasArray("volume_format_version"))
        return fail(name + " is measured inside a specimen (a volume); a photograph's field is compared");
    const std::optional<double> version = number(of, "format_version");
    if (!version)
        return fail(name + " does not say what its numbers are (no \"format_version\"): export it again from SurView, as version 1");
    if (*version != 1)
        return fail(QString("%1 is of version %2; version 1 is read").arg(name).arg(*version));
    const QString coordinates = said(of, "coordinates");
    if (coordinates != "reference_px_y_down")
        return fail(QString("%1 is in \"%2\"; a field from one photograph (reference_px_y_down) is compared").arg(name, coordinates));
    vtkDataArray *u = pd->GetArray("displacement");
    if (!u || u->GetNumberOfComponents() < 2)
        return fail(name + " holds no displacement");
    const vtkIdType n = m.grid->GetNumberOfPoints();
    vtkDataArray *solved = pd->GetArray("solved"), *zncc = pd->GetArray("zncc");
    vtkDataArray *off = pd->GetArray("displacement_expected_error");
    if (!off)
        off = pd->GetArray("displacement_noise_floor");
    vtkDataArray *e[3] = {pd->GetArray("strain_exx"), pd->GetArray("strain_eyy"), pd->GetArray("strain_exy")};
    for (vtkIdType i = 0; i < n; ++i) {
        double p[3];
        m.grid->GetPoint(i, p);
        m.at.push_back({p[0], p[1]});
        const Pixel moved{u->GetComponent(i, 0), u->GetComponent(i, 1)};
        const bool ok = known(moved) && (!solved || solved->GetTuple1(i) != 0);
        m.solved.push_back(ok);
        m.moved.push_back(ok ? moved : Pixel{nothing, nothing});
        if (zncc)
            m.zncc.push_back(zncc->GetTuple1(i));
        if (off)
            m.error.push_back(off->GetComponent(i, 0));
        if (e[0] && e[1] && e[2])
            m.strain.push_back({e[0]->GetTuple1(i), e[1]->GetTuple1(i), e[2]->GetTuple1(i)});
    }
    m.radius = number(of, "strain_fit_radius_px");
    if (m.radius && !(*m.radius > 0))
        m.radius.reset();
    m.fewest = int(number(of, "strain_fit_min_points").value_or(3));
    m.floor = number(of, "strain_fit_zncc_floor").value_or(-1);
    m.fit = said(of, "strain_fit");
    m.greenLagrange = said(of, "strain_measure") == "green_lagrange";
    m.mmPerPixel = number(of, "mm_per_px");
    m.force = number(of, "frame_force_N");
    m.referenceForce = number(of, "reference_force_N");
    m.forceSource = said(of, "frame_force_source");
    m.frame = int(number(of, "frame").value_or(0));
    auto *names = vtkStringArray::SafeDownCast(of->GetAbstractArray("landmark_names"));
    vtkDataArray *px = of->GetArray("landmark_px");
    if (names && px && px->GetNumberOfComponents() >= 2)
        for (vtkIdType i = 0; i < std::min(names->GetNumberOfValues(), px->GetNumberOfTuples()); ++i)
            m.landmarks.push_back({QString::fromStdString(names->GetValue(i)), {px->GetComponent(i, 0), px->GetComponent(i, 1), 0}});
    if (std::none_of(m.solved.begin(), m.solved.end(), [](bool b) { return b; }))
        return fail(name + ": nothing was measured in this frame");
    return m;
}

Placement placePhotograph(const std::vector<Landmark> &onPhotograph, const std::vector<Landmark> &onPart,
                          const Place &outward, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return Placement{};
    };
    if (error)
        error->clear();
    std::vector<Pixel> px;
    std::vector<Place> part;
    for (const Landmark &there : onPart) {
        const auto here = std::find_if(onPhotograph.begin(), onPhotograph.end(), [&](const Landmark &l) { return key(l.name) == key(there.name); });
        if (here == onPhotograph.end()) {
            QStringList has;
            for (const Landmark &l : onPhotograph)
                has << l.name;
            return fail(QString("the photograph has no landmark \"%1\" (it has: %2)").arg(there.name, has.isEmpty() ? "none" : has.join(", ")));
        }
        px.push_back({here->at[0], here->at[1]});
        part.push_back(there.at);
    }
    if (px.size() < 2)
        return fail("two landmarks or more, each marked on the photograph and given its point on the part, place it");
    if (!(size(outward) > 0))
        return fail("the face looks no one way, so the camera's side of it is not known");
    // Two directions in the face, turned as the photograph's right and down
    // are: seen from the camera, right x down points away from it.
    const Place n = scaled(outward, 1 / size(outward));
    const Place some = std::abs(n[0]) < 0.9 ? Place{1, 0, 0} : Place{0, 1, 0};
    Place a = cross(n, some);
    a = scaled(a, 1 / size(a));
    const Place b = cross(a, n);  // a x b = -n
    Pixel pm{};
    Place qm{};
    for (size_t i = 0; i < px.size(); ++i) {
        pm = {pm[0] + px[i][0] / px.size(), pm[1] + px[i][1] / px.size()};
        qm = sum(qm, scaled(part[i], 1. / px.size()));
    }
    double along = 0, across = 0, spread = 0;
    for (size_t i = 0; i < px.size(); ++i) {
        const double x = px[i][0] - pm[0], y = px[i][1] - pm[1];
        const Place d = sum(part[i], scaled(qm, -1));
        const double p = dot(d, a), q = dot(d, b);
        along += x * p + y * q;
        across += x * q - y * p;
        spread += x * x + y * y;
    }
    Placement out;
    const double k = std::hypot(along, across);
    if (!(spread > 0) || !(k > 0))
        return fail("the landmarks are all in one place, on the photograph or on the face");
    const double c = along / k, s = across / k;
    out.scale = k / spread;
    out.right = sum(scaled(a, c), scaled(b, s));
    out.down = sum(scaled(a, -s), scaled(b, c));
    out.origin = sum(qm, sum(scaled(out.right, -out.scale * pm[0]), scaled(out.down, -out.scale * pm[1])));
    out.marks = int(px.size());
    double square = 0;
    for (size_t i = 0; i < px.size(); ++i) {
        // Across the face only: how deep a point lies is not seen.
        Place d = sum(part[i], scaled(out.on(px[i]), -1));
        d = sum(d, scaled(n, -dot(d, n)));
        square += dot(d, d);
    }
    out.off = std::sqrt(square / px.size());
    const double apart = std::sqrt(spread / px.size()) * out.scale;
    if (out.off > 0.1 * apart)
        return fail(QString("the landmarks do not fit their points on the part: %1 px off, of %2 between them. "
                            "Is each point its own mark's, and the face the one the camera saw?")
                        .arg(out.off / out.scale, 0, 'f', 0).arg(apart / out.scale, 0, 'f', 0));
    return out;
}

std::vector<Place> fitStrain(const std::vector<Pixel> &at, const std::vector<Pixel> &moved, const std::vector<bool> &usable,
                             double radius, int fewest, bool greenLagrange)
{
    std::vector<Place> out(at.size(), Place{nothing, nothing, nothing});
    if (at.empty() || !(radius > 0))
        return out;
    // The points in boxes a radius wide, so a point looks at nine of them.
    std::map<std::pair<long, long>, std::vector<size_t>> boxes;
    auto box = [&](const Pixel &p) { return std::pair(std::lround(std::floor(p[0] / radius)), std::lround(std::floor(p[1] / radius))); };
    for (size_t i = 0; i < at.size(); ++i)
        boxes[box(at[i])].push_back(i);
    for (size_t i = 0; i < at.size(); ++i) {
        if (!usable[i] || !known(moved[i]))
            continue;
        auto apart = [&](size_t j) {
            const double x = at[j][0] - at[i][0], y = at[j][1] - at[i][1];
            return x * x + y * y;
        };
        std::vector<size_t> near;
        const auto [bx, by] = box(at[i]);
        for (long x = bx - 1; x <= bx + 1; ++x)
            for (long y = by - 1; y <= by + 1; ++y)
                if (const auto found = boxes.find({x, y}); found != boxes.end())
                    for (const size_t j : found->second)
                        if (apart(j) < radius * radius)
                            near.push_back(j);
        if (int(near.size()) < fewest) {
            near.resize(at.size());
            for (size_t j = 0; j < at.size(); ++j)
                near[j] = j;
            const size_t keep = std::min(at.size(), size_t(fewest));
            std::partial_sort(near.begin(), near.begin() + keep, near.end(), [&](size_t j, size_t k) { return apart(j) < apart(k); });
            near.resize(keep);
        }
        near.erase(std::remove_if(near.begin(), near.end(), [&](size_t j) { return !usable[j] || !known(moved[j]); }), near.end());
        if (int(near.size()) < std::max(3, fewest))
            continue;
        double mx = 0, my = 0, mu = 0, mv = 0;
        for (const size_t j : near) {
            mx += at[j][0] / near.size();
            my += at[j][1] / near.size();
            mu += moved[j][0] / near.size();
            mv += moved[j][1] / near.size();
        }
        double xx = 0, xy = 0, yy = 0, xu = 0, yu = 0, xv = 0, yv = 0;
        for (const size_t j : near) {
            const double x = at[j][0] - mx, y = at[j][1] - my, u = moved[j][0] - mu, v = moved[j][1] - mv;
            xx += x * x;
            xy += x * y;
            yy += y * y;
            xu += x * u;
            yu += y * u;
            xv += x * v;
            yv += y * v;
        }
        const double det = xx * yy - xy * xy;
        if (!(det > 1e-9 * (xx + yy) * (xx + yy)))
            continue;  // all on one line
        const double ux = (xu * yy - yu * xy) / det, uy = (yu * xx - xu * xy) / det;
        const double vx = (xv * yy - yv * xy) / det, vy = (yv * xx - xv * xy) / det;
        out[i] = {ux, vy, (uy + vx) / 2};
        if (greenLagrange)
            out[i] = {ux + (ux * ux + vx * vx) / 2, vy + (uy * uy + vy * vy) / 2, (uy + vx + ux * uy + vx * vy) / 2};
    }
    return out;
}

RigidFit rigidOnto(const std::vector<Pixel> &at, const std::vector<Pixel> &moved, const std::vector<Pixel> &target)
{
    RigidFit out;
    out.moved = moved;
    Pixel p{}, q{};
    size_t n = 0;
    for (size_t i = 0; i < at.size(); ++i)
        if (known(moved[i]) && known(target[i])) {
            for (int d = 0; d < 2; ++d) {
                p[d] += at[i][d] + moved[i][d];
                q[d] += at[i][d] + target[i][d];
            }
            ++n;
        }
    if (n == 0)
        return out;
    for (int d = 0; d < 2; ++d) {
        p[d] /= n;
        q[d] /= n;
    }
    double c = 0, s = 0;
    for (size_t i = 0; i < at.size(); ++i)
        if (known(moved[i]) && known(target[i])) {
            const double x = at[i][0] + moved[i][0] - p[0], y = at[i][1] + moved[i][1] - p[1];
            const double a = at[i][0] + target[i][0] - q[0], b = at[i][1] + target[i][1] - q[1];
            c += x * a + y * b;
            s += x * b - y * a;
        }
    out.turn = n > 1 ? std::atan2(s, c) : 0;
    out.shift = {q[0] - p[0], q[1] - p[1]};
    const double ct = std::cos(out.turn), st = std::sin(out.turn);
    for (size_t i = 0; i < at.size(); ++i)
        if (known(moved[i])) {
            const double x = at[i][0] + moved[i][0] - p[0], y = at[i][1] + moved[i][1] - p[1];
            out.moved[i] = {q[0] + ct * x - st * y - at[i][0], q[1] + st * x + ct * y - at[i][1]};
        }
    return out;
}

FieldComparison compareField(const MeasuredField &measured, const QString &resultsPath, const FieldQuestion &question, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return FieldComparison{};
    };
    if (error)
        error->clear();
    FieldComparison out;
    const size_t n = measured.at.size();

    // The solve, at the measured points and at every time it kept.
    if (!QFileInfo(resultsPath).isFile())
        return fail("cannot read " + resultsPath);
    std::vector<double> times{0}, forces{0};
    std::vector<std::vector<Place>> movements(1, std::vector<Place>(n, Place{}));
    std::vector<bool> on(n, false);
    {
        const auto hdf5 = lockHdf5();  // held until the reader is gone (core/Hdf5.h)
        const LeftOpenClosed closing(resultsPath);
        vtkNew<vtkHDFReader> reader;
        reader->SetFileName(resultsPath.toUtf8().constData());
        reader->UpdateInformation();
        std::vector<double> kept;
        vtkInformation *info = reader->GetOutputInformation(0);
        if (info->Has(vtkStreamingDemandDrivenPipeline::TIME_STEPS())) {
            const double *t = info->Get(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
            kept.assign(t, t + info->Length(vtkStreamingDemandDrivenPipeline::TIME_STEPS()));
        }
        const bool timed = !kept.empty();
        if (!timed)
            kept.push_back(1);  // a file of one time point may report none (VTK 9.5)
        struct At {
            std::vector<vtkIdType> points;
            std::vector<double> weights;
            size_t mirrored = 0;  // which mirrors it lies behind, a bit each
        };
        struct Mirror {
            Place on{}, normal{};
            Place turned(const Place &v) const { return sum(v, scaled(normal, -2 * dot(v, normal))); }
            Place point(const Place &p) const { return sum(on, turned(sum(p, scaled(on, -1)))); }
        };
        std::vector<Mirror> mirrors;
        std::vector<At> places(n);
        for (size_t k = 0; k < kept.size(); ++k) {
            if (timed)
                reader->UpdateTimeStep(kept[k]);
            else
                reader->Update();
            auto *collection = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
            vtkUnstructuredGrid *model = modelBlock(collection);
            if (!model)
                return fail(resultsPath + ": no Model block (not a GridForge results file)");
            vtkDataArray *u = vectorOf(model->GetPointData(), {"DISP", "U", "displacement"});
            if (!u)
                return fail("the results hold no displacements");
            if (k == 0) {
                vtkUnstructuredGrid *set = solverSet(collection, question.face);
                if (!set)
                    return fail(QString("no node set \"%1\" in the results, the face the camera saw").arg(question.face));
                const Face face = faceOf(model, set);
                if (face.cells->GetNumberOfCells() == 0)
                    return fail(QString("%1 is no face of the part's surface").arg(question.face));
                QString why;
                out.placement = placePhotograph(measured.landmarks, question.marks, face.outward, &why);
                if (!why.isEmpty())
                    return fail(why);
                for (const QString &name : question.mirrors) {
                    vtkUnstructuredGrid *in = solverSet(collection, name);
                    if (!in)
                        return fail(QString("no node set \"%1\" in the results, to mirror the part in").arg(name));
                    Mirror m;
                    m.normal = faceOf(model, in).outward;
                    in->GetPoint(0, m.on.data());
                    double deep = 0;
                    for (vtkIdType i = 0; i < in->GetNumberOfPoints(); ++i) {
                        Place p;
                        in->GetPoint(i, p.data());
                        deep = std::max(deep, std::abs(dot(sum(p, scaled(m.on, -1)), m.normal)));
                    }
                    if (!(size(m.normal) > 0) || deep > 1e-6 * model->GetLength())
                        return fail(QString("%1 is not flat, so the part cannot be mirrored in it").arg(name));
                    mirrors.push_back(m);
                }
                vtkNew<vtkStaticCellLocator> locator;
                locator->SetDataSet(face.cells);
                locator->BuildLocator();
                // Looked for along the camera's sight, from before the part
                // to behind it.
                const double *bounds = model->GetBounds();
                const Place middle{(bounds[0] + bounds[1]) / 2, (bounds[2] + bounds[3]) / 2, (bounds[4] + bounds[5]) / 2};
                const double reach = std::hypot(bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]);
                vtkNew<vtkGenericCell> cell;
                std::vector<double> weights(std::max(9, face.cells->GetMaxCellSize()));
                auto find = [&](size_t i, const Place &there) {
                    const Place seen = sum(there, scaled(face.outward, dot(sum(middle, scaled(there, -1)), face.outward)));
                    Place from = sum(seen, scaled(face.outward, reach)), to = sum(seen, scaled(face.outward, -reach));
                    double t, x[3], pcoords[3], nearest[3], apart;
                    int sub;
                    vtkIdType id = -1;
                    if (!locator->IntersectWithLine(from.data(), to.data(), 1e-9 * reach, t, x, pcoords, sub, id, cell) || id < 0)
                        return false;
                    face.cells->GetCell(id, cell);
                    if (cell->EvaluatePosition(x, nearest, sub, pcoords, apart, weights.data()) < 0)
                        return false;
                    for (vtkIdType c = 0; c < cell->GetNumberOfPoints(); ++c) {
                        places[i].points.push_back(cell->GetPointId(c));
                        places[i].weights.push_back(weights[c]);
                    }
                    return true;
                };
                for (size_t i = 0; i < n; ++i)
                    for (size_t behind = 0; behind < (size_t(1) << mirrors.size()) && !on[i]; ++behind) {
                        Place there = out.placement.on(measured.at[i]);
                        for (size_t m = 0; m < mirrors.size(); ++m)
                            if (behind >> m & 1)
                                there = mirrors[m].point(there);
                        on[i] = find(i, there);
                        places[i].mirrored = behind;
                    }
                if (std::none_of(on.begin(), on.end(), [](bool b) { return b; }))
                    return fail(QString("none of the measured points lies on %1, by where the landmarks put the photograph").arg(question.face));
            }
            double force = nothing;
            if (!question.forceOn.isEmpty()) {
                vtkUnstructuredGrid *pulled = solverSet(collection, question.forceOn);
                if (!pulled)
                    return fail(QString("no node set \"%1\" in the results").arg(question.forceOn));
                if (vtkDataArray *rf = vectorOf(pulled->GetPointData(), {"FORC", "RF", "reaction"})) {
                    Place all{};
                    for (vtkIdType i = 0; i < rf->GetNumberOfTuples(); ++i)
                        for (int d = 0; d < 3; ++d)
                            all[d] += rf->GetComponent(i, d);
                    force = size(all) * question.modelShare;
                }
            }
            std::vector<Place> moved(n, Place{nothing, nothing, nothing});
            for (size_t i = 0; i < n; ++i) {
                if (!on[i])
                    continue;
                moved[i] = {};
                for (size_t c = 0; c < places[i].points.size(); ++c)
                    for (int d = 0; d < 3; ++d)
                        moved[i][d] += places[i].weights[c] * u->GetComponent(places[i].points[c], d);
                for (size_t m = mirrors.size(); m-- > 0;)
                    if (places[i].mirrored >> m & 1)
                        moved[i] = mirrors[m].turned(moved[i]);
            }
            times.push_back(kept[k]);
            forces.push_back(force);
            movements.push_back(std::move(moved));
        }
    }

    // When in the solve: at the frame's force, else at the time given.
    // `x` rises through `of`; where between which two kept states it is.
    struct Between {
        size_t after = 0;
        double share = 0;
    };
    auto reached = [](const std::vector<double> &of, double x) -> std::optional<Between> {
        if (x == of.front())
            return Between{1, 0};
        for (size_t k = 1; k < of.size(); ++k)
            if (of[k - 1] < x && x <= of[k])
                return Between{k, (x - of[k - 1]) / (of[k] - of[k - 1])};
        // The end itself, a thousandth past it: the forces are kept in single
        // precision, and a test's is not known better.
        const size_t end = size_t(std::max_element(of.begin(), of.end()) - of.begin());
        if (end > 0 && x > of[end] && x <= of[end] * 1.001)
            return Between{end, 1};
        return std::nullopt;
    };
    auto stateAt = [&](const Between &b, size_t i, int d) {
        return movements[b.after - 1][i][d] * (1 - b.share) + movements[b.after][i][d] * b.share;
    };
    std::optional<Between> then, start = Between{1, 0};
    const bool byForce = measured.force && !question.forceOn.isEmpty() && !question.time;
    QString when;
    if (byForce) {
        if (std::any_of(forces.begin(), forces.end(), [](double f) { return std::isnan(f); }))
            return fail("the results hold no reactions; ask every step for its \"reaction\" output");
        const double largest = *std::max_element(forces.begin(), forces.end());
        then = reached(forces, std::abs(*measured.force));
        if (!then)
            return fail(QString("the frame was taken at %1 N, and the solve goes to %2 N on %3").arg(*measured.force).arg(largest, 0, 'g', 6).arg(question.forceOn));
        when = QString("at the frame's force, %1 N on %2").arg(*measured.force).arg(question.forceOn);
        if (question.modelShare > 1)
            when += QString(" (the model's times %1)").arg(question.modelShare);
        if (measured.referenceForce) {
            start = reached(forces, std::abs(*measured.referenceForce));
            if (!start)
                return fail(QString("the reference photograph was taken at %1 N, and the solve goes to %2 N").arg(*measured.referenceForce).arg(largest, 0, 'g', 6));
            if (*measured.referenceForce != 0)
                when += QString(", less where it was at the reference photograph's %1 N").arg(*measured.referenceForce);
        } else {
            out.notes << "the force at the reference photograph is not known, and is taken as none";
        }
    } else {
        if (!question.time)
            return fail(measured.force ? "the frame has its force; name the group it acts on, to find when the solve reaches it"
                                       : "the frame has no force; give the solve's time it was taken at");
        then = reached(times, *question.time);
        if (!then)
            return fail(QString("the solve has no time %1; it goes to %2").arg(*question.time).arg(times.back()));
        when = QString("at the solve's time %1, as given").arg(*question.time);
    }
    out.time = times[then->after - 1] * (1 - then->share) + times[then->after] * then->share;

    // The prediction in the photograph's frame, then the grips' movement
    // taken out of it: the best turn and shift onto the measured.
    const Placement &place = out.placement;
    std::vector<Pixel> predicted(n, Pixel{nothing, nothing});
    for (size_t i = 0; i < n; ++i) {
        if (!on[i])
            continue;
        Place d;
        for (int c = 0; c < 3; ++c)
            d[c] = stateAt(*then, i, c) - stateAt(*start, i, c);
        predicted[i] = {dot(d, place.right) / place.scale, dot(d, place.down) / place.scale};
    }
    const RigidFit rigid = rigidOnto(measured.at, predicted, measured.moved);
    out.turn = rigid.turn;
    predicted = rigid.moved;

    // Its strain by the measurement's own fit, over the neighbors it used.
    std::vector<bool> used(n), usedOnPart(n);
    for (size_t i = 0; i < n; ++i) {
        used[i] = measured.solved[i] && (measured.zncc.empty() || measured.zncc[i] >= measured.floor);
        usedOnPart[i] = used[i] && on[i];
    }
    std::vector<Place> strain, alike;
    const bool strains = !measured.strain.empty();
    if (strains && measured.radius) {
        strain = fitStrain(measured.at, predicted, usedOnPart, *measured.radius, measured.fewest, measured.greenLagrange);
        alike = fitStrain(measured.at, measured.moved, used, *measured.radius, measured.fewest, measured.greenLagrange);
        // Does it fit as the file's maker did? Its own strains say.
        double worst = 0, largest = 0;
        for (size_t i = 0; i < n; ++i)
            for (int c = 0; c < 3; ++c)
                if (std::isfinite(alike[i][c]) && std::isfinite(measured.strain[i][c])) {
                    worst = std::max(worst, std::abs(alike[i][c] - measured.strain[i][c]));
                    largest = std::max(largest, std::abs(measured.strain[i][c]));
                }
        if (!measured.fit.isEmpty() && measured.fit != "plane")
            out.notes << QString("the file's strains are fitted another way (%1), and the prediction's by a plane over the same radius: the two may not be averaged alike").arg(measured.fit);
        else if (worst > 0.01 * largest)
            out.notes << QString("fitted again from its movements, the file's strains come out up to %1 % of the largest apart: the two may not be averaged alike").arg(100 * worst / largest, 0, 'g', 2);
        out.provenance << QString("strain: both fitted by a plane over %1 px (%2 %3), %4").arg(*measured.radius).arg(*measured.radius * place.scale * question.mmPerLength, 0, 'g', 3).arg("mm", measured.greenLagrange ? "Green-Lagrange" : "small strain");
    } else if (strains) {
        out.notes << "the file does not say over what radius its strains were fitted, so they are not compared";
    }

    // Side by side.
    out.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    out.grid->CopyStructure(measured.grid);
    vtkPointData *pd = out.grid->GetPointData();
    const double mm = place.scale * question.mmPerLength;
    auto uMeasured = column(pd, "measured movement (mm)", n, {"right", "down", "out"});
    auto uPredicted = column(pd, "predicted movement (mm)", n, {"right", "down", "out"});
    auto uDifference = column(pd, "difference of movement (mm)", n, {"right", "down", "out"});
    auto uTimes = measured.error.empty() ? nullptr : column(pd, "difference over the measurement's error", n);
    FieldComparison::Agreement movement{"movement"};
    size_t judged = 0, within = 0;
    std::vector<double> squares;
    for (size_t i = 0; i < n; ++i) {
        if (measured.solved[i])
            uMeasured->SetTuple3(i, measured.moved[i][0] * mm, measured.moved[i][1] * mm, 0);
        else
            ++out.unsolved;
        if (on[i])
            uPredicted->SetTuple3(i, predicted[i][0] * mm, predicted[i][1] * mm, 0);
        else if (measured.solved[i])
            ++out.outside;
        if (!measured.solved[i] || !on[i])
            continue;
        ++out.compared;
        const double dx = predicted[i][0] - measured.moved[i][0], dy = predicted[i][1] - measured.moved[i][1];
        uDifference->SetTuple3(i, dx * mm, dy * mm, 0);
        movement.rms += (dx * dx + dy * dy) * mm * mm;
        const double much = std::hypot(measured.moved[i][0], measured.moved[i][1]) * mm;
        if (movement.points++ == 0 || much > movement.largest) {
            movement.largest = much;
            movement.there = std::hypot(predicted[i][0], predicted[i][1]) * mm;
        }
        if (uTimes && measured.error[i] > 0) {
            const double off = std::hypot(dx, dy) / measured.error[i];
            uTimes->SetTuple1(i, off);
            ++judged;
            within += off <= 2 ? 1 : 0;
        }
    }
    if (out.compared < 2)
        return fail(QString("%1 of the measured points lie on %2, by where the landmarks put the photograph").arg(out.compared).arg(question.face));
    movement.rms = std::sqrt(movement.rms / movement.points);
    out.agreements.push_back(movement);
    if (judged > 0)
        out.within = double(within) / judged;
    if (!strain.empty()) {
        static const char *const names[3] = {"strain along the photograph", "strain down the photograph", "shear strain"};
        static const char *const fields[3] = {"exx", "eyy", "exy"};
        for (int c = 0; c < 3; ++c) {
            auto m = column(pd, QString("measured strain %1").arg(fields[c]), n);
            auto p = column(pd, QString("predicted strain %1").arg(fields[c]), n);
            auto d = column(pd, QString("difference of strain %1").arg(fields[c]), n);
            FieldComparison::Agreement a{names[c]};
            for (size_t i = 0; i < n; ++i) {
                m->SetTuple1(i, measured.strain[i][c]);
                p->SetTuple1(i, strain[i][c]);
                const double off = strain[i][c] - measured.strain[i][c];
                if (!std::isfinite(off))
                    continue;
                d->SetTuple1(i, off);
                a.rms += off * off;
                if (a.points++ == 0 || std::abs(measured.strain[i][c]) > std::abs(a.largest)) {
                    a.largest = measured.strain[i][c];
                    a.there = strain[i][c];
                }
            }
            if (a.points > 0) {
                a.rms = std::sqrt(a.rms / a.points);
                out.agreements.push_back(a);
            }
        }
    }

    if (measured.mmPerPixel) {
        const double apart = mm / *measured.mmPerPixel - 1;
        if (std::abs(apart) > 0.01)
            out.notes << QString("the landmarks give %1 mm to a pixel, and the file's own scale is %2, %3 % apart").arg(mm, 0, 'g', 5).arg(*measured.mmPerPixel, 0, 'g', 5).arg(100 * std::abs(apart), 0, 'f', 1);
    }
    if (place.marks > 2 && place.off > 2 * place.scale)
        out.notes << QString("the landmarks lie %1 px off their points on the part").arg(place.off / place.scale, 0, 'f', 1);

    out.provenance << QString("measured: %1%2").arg(measured.name, measured.frame > 0 ? QString(", frame %1").arg(measured.frame) : QString());
    out.provenance << QString("predicted: %1, on %2, %3").arg(QFileInfo(resultsPath).fileName(), question.face, when);
    if (!question.mirrors.isEmpty())
        out.provenance << QString("the part mirrored in %1").arg(question.mirrors.join(", "));
    out.provenance << QString("placed by %1 landmarks: %2 mm to a pixel, %3 px off").arg(place.marks).arg(mm, 0, 'g', 6).arg(place.off / place.scale, 0, 'g', 2);
    out.provenance << QString("the prediction was shifted by (%1, %2) mm and turned by %3 degrees onto the measured, as the grips may move").arg(rigid.shift[0] * mm, 0, 'g', 4).arg(rigid.shift[1] * mm, 0, 'g', 4).arg(rigid.turn * 180 / M_PI, 0, 'g', 3);
    out.provenance << "the prediction is taken at each measured point; the camera saw a small patch round it";
    for (const QString &note : out.notes)
        out.provenance << "note: " + note;

    auto percent = [](double x) { return QString::number(100 * x, 'g', 3) + " %"; };
    out.words = QString("measured against predicted at %1 points: the movements are %2 mm apart (rms), of at most %3 mm")
                    .arg(out.compared).arg(movement.rms, 0, 'g', 3).arg(movement.largest, 0, 'g', 3);
    if (std::isfinite(out.within))
        out.words += QString(", %1 of them within twice the measurement's own error").arg(percent(out.within));
    // The strain that is largest, not all three.
    const FieldComparison::Agreement *most = nullptr;
    for (size_t k = 1; k < out.agreements.size(); ++k)
        if (!most || std::abs(out.agreements[k].largest) > std::abs(most->largest))
            most = &out.agreements[k];
    if (most)
        out.words += QString("; the %1 is %2 apart (rms), and where it was measured largest, %3, the solve says %4")
                         .arg(most->name, percent(most->rms), percent(most->largest), percent(most->there));
    if (out.outside > 0)
        out.words += QString("; %1 measured points lie off the face, not compared").arg(out.outside);
    for (const QString &note : out.notes)
        out.words += "; " + note;
    return out;
}

QString writeFieldComparison(const FieldComparison &comparison, const QString &path)
{
    vtkNew<vtkUnstructuredGrid> grid;
    grid->ShallowCopy(comparison.grid);
    vtkNew<vtkFieldData> of;
    vtkNew<vtkStringArray> lines;
    lines->SetName("provenance");
    for (const QString &line : comparison.provenance)
        lines->InsertNextValue(line.toStdString());
    of->AddArray(lines);
    grid->SetFieldData(of);
    vtkNew<vtkXMLUnstructuredGridWriter> writer;
    writer->SetFileName(path.toUtf8().constData());
    writer->SetInputData(grid);
    // Write() says 1 for a file it could not open (VTK 9.5): its error code tells.
    writer->Write();
    if (writer->GetErrorCode() != 0 || !QFileInfo(path).isFile())
        return "cannot write " + path;
    return {};
}

QString fieldComparisonFault(const Study &study, const StudyStep &step)
{
    // A group of faces the parameter names.
    auto faces = [&](const QString &field, const QString &name) -> QString {
        const Group *g = study.setup.group(name);
        if (!g)
            return QString("parameters.%1: no group \"%2\"").arg(field, name);
        if (g->faces.empty())
            return QString("parameters.%1: a group of faces; %2 is solids").arg(field, name);
        return {};
    };
    const QJsonObject &p = step.parameters;
    if (const QString why = faces("seenOn", p["seenOn"].toString()); !why.isEmpty())
        return why;
    const QJsonObject marks = p["landmarks"].toObject();
    if (marks.size() < 2)
        return "parameters.landmarks: two or more of the photograph's landmarks, each with its point on the part";
    for (auto it = marks.begin(); it != marks.end(); ++it) {
        const QJsonArray at = it.value().toArray();
        if (at.size() != 3 || !at[0].isDouble() || !at[1].isDouble() || !at[2].isDouble())
            return QString("parameters.landmarks: \"%1\" is a point on the part, [x, y, z]").arg(it.key());
    }
    if (!p.contains("forceOn") && !p.contains("time"))
        return "parameters.forceOn: the group the test's force acts on, or a \"time\" of the solve";
    if (p.contains("time") && !p["time"].isDouble())
        return "parameters.time: a time of the solve";
    if (p.contains("forceOn"))
        if (const QString why = faces("forceOn", p["forceOn"].toString()); !why.isEmpty())
            return why;
    for (const QJsonValue &m : p["mirrors"].toArray())
        if (const QString why = faces("mirrors", m.toString()); !why.isEmpty())
            return why;
    return {};
}

FieldQuestion fieldQuestion(const Study &study, const StudyStep &step)
{
    const QJsonObject &p = step.parameters;
    FieldQuestion q;
    q.face = p["seenOn"].toString();
    const QJsonObject marks = p["landmarks"].toObject();
    for (auto it = marks.begin(); it != marks.end(); ++it) {
        const QJsonArray at = it.value().toArray();
        q.marks.push_back({it.key(), {at[0].toDouble(), at[1].toDouble(), at[2].toDouble()}});
    }
    q.forceOn = p["forceOn"].toString();
    q.modelShare = p["modelShare"].toInt(1);
    if (p["time"].isDouble())
        q.time = p["time"].toDouble();
    for (const QJsonValue &m : p["mirrors"].toArray())
        q.mirrors << m.toString();
    q.mmPerLength = study.setup.units == Units::MetreNewtonSecond ? 1000 : 1;
    return q;
}

} // namespace gf::core
