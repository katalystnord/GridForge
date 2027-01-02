#include "calculix/FrequencyResponse.h"

#include "core/Stress.h"

#include <QRegularExpression>

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

namespace gf::calculix {

double largestInCycle(double rr, double ii, double ri)
{
    return std::sqrt((rr + ii) / 2 + std::hypot((rr - ii) / 2, ri));
}

double largestAt(double rr, double ii, double ri)
{
    return 0.5 * std::atan2(-2 * ri, rr - ii);
}

namespace {

// Two stresses' product in the measure von Mises has: of one with itself, its
// von Mises stress squared. Components xx, yy, zz, xy, yz, zx.
double misesProduct(const double *a, const double *b)
{
    return ((a[0] - a[1]) * (b[0] - b[1]) + (a[1] - a[2]) * (b[1] - b[2]) + (a[2] - a[0]) * (b[2] - b[0])) / 2
           + 3 * (a[3] * b[3] + a[4] * b[4] + a[5] * b[5]);
}

double dot(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

} // namespace

bool addCycle(vtkUnstructuredGrid *grid)
{
    vtkPointData *pd = grid->GetPointData();
    bool any = false;
    vtkDataArray *r = pd->GetArray("DISP"), *i = pd->GetArray("DISPI");
    if (r && i && r->GetNumberOfComponents() == 3 && i->GetNumberOfComponents() == 3) {
        const vtkIdType n = r->GetNumberOfTuples();
        vtkNew<vtkDoubleArray> most, shape;
        most->SetName(gf::core::kCycleDisplacementName);
        most->SetNumberOfTuples(n);
        shape->SetName(gf::core::kCycleShapeName);
        shape->SetNumberOfComponents(3);
        shape->SetNumberOfTuples(n);
        // Drawn as it is when the point that moves most is furthest out.
        double furthest = -1, when = 0;
        for (vtkIdType p = 0; p < n; ++p) {
            double a[3], b[3];
            r->GetTuple(p, a);
            i->GetTuple(p, b);
            const double size = largestInCycle(dot(a, a), dot(b, b), dot(a, b));
            most->SetValue(p, size);
            if (size > furthest) {
                furthest = size;
                when = largestAt(dot(a, a), dot(b, b), dot(a, b));
            }
        }
        for (vtkIdType p = 0; p < n; ++p)
            for (int c = 0; c < 3; ++c)
                shape->SetComponent(p, c, r->GetComponent(p, c) * std::cos(when) - i->GetComponent(p, c) * std::sin(when));
        pd->AddArray(most);
        pd->AddArray(shape);
        any = true;
    }
    r = pd->GetArray("STRESS"), i = pd->GetArray("STRESSI");
    if (r && i && r->GetNumberOfComponents() == 6 && i->GetNumberOfComponents() == 6) {
        vtkNew<vtkDoubleArray> most;
        most->SetName(gf::core::kCycleVonMisesName);
        most->SetNumberOfTuples(r->GetNumberOfTuples());
        for (vtkIdType p = 0; p < r->GetNumberOfTuples(); ++p) {
            double a[6], b[6];
            r->GetTuple(p, a);
            i->GetTuple(p, b);
            most->SetValue(p, largestInCycle(misesProduct(a, a), misesProduct(b, b), misesProduct(a, b)));
        }
        pd->AddArray(most);
        any = true;
    }
    return any;
}

std::vector<double> naturalFrequencies(const QString &dat, QString *error)
{
    error->clear();
    std::vector<double> out;
    const qsizetype at = dat.indexOf("E I G E N V A L U E   O U T P U T");
    if (at < 0) {
        *error = "no eigenvalue output in it";
        return out;
    }
    // MODE NO, EIGENVALUE, then its root in rad and in cycles per time, and
    // the imaginary part. Where a contact rubs, no EIGENVALUE.
    static const QRegularExpression blank("\\s+");
    for (const QString &line : dat.mid(at).split('\n').mid(1)) {
        const QStringList w = line.trimmed().split(blank, Qt::SkipEmptyParts);
        bool mode = false, number = false;
        if ((w.size() == 5 || w.size() == 4) && w[0].toInt(&mode) == int(out.size()) + 1 && mode) {
            const double f = w[w.size() - 2].toDouble(&number);
            if (!number || !std::isfinite(f)) {
                *error = "mode " + w[0] + " has no frequency that reads as a number: " + line.simplified();
                return {};
            }
            out.push_back(f);
        } else if (!out.empty()) {
            break;
        }
    }
    if (out.empty())
        *error = "no mode in its eigenvalue output";
    return out;
}

std::vector<size_t> modesInRange(const std::vector<double> &found, const gf::core::AnalysisStep &step, QString *note)
{
    note->clear();
    std::vector<size_t> all, in;
    for (size_t k = 0; k < found.size(); ++k) {
        all.push_back(k);
        if (found[k] >= step.lowestFrequency.value_or(-1) && found[k] <= step.highestFrequency.value_or(HUGE_VAL))
            in.push_back(k);
    }
    if (found.empty() || (!step.lowestFrequency && !step.highestFrequency))
        return all;
    auto hz = [](double f) { return QString::number(f, 'g', 6) + " Hz"; };
    const QString range = (step.lowestFrequency ? "from " + hz(*step.lowestFrequency) : QString())
                          + (step.lowestFrequency && step.highestFrequency ? " " : "") + (step.highestFrequency ? "up to " + hz(*step.highestFrequency) : QString());
    const QString lowest = found.size() == 1 ? QString("the lowest mode") : QString("the %1 lowest modes").arg(found.size());
    // Without an upper end there is always more above.
    const bool short_ = found.back() < step.highestFrequency.value_or(in.empty() ? HUGE_VAL : 0);
    if (short_)
        *note = QString("%1 looked through end at %2: there may be more %3; ask for more modes").arg(lowest, hz(found.back()), range);
    if (in.empty())
        *note = (short_ ? *note + "; none so far" : "no natural frequency " + range) + ", so all those found are kept";
    return in.empty() ? all : in;
}

std::vector<std::array<double, 3>> modeMasses(const QString &dat)
{
    static const QRegularExpression blank("\\s+");
    const qsizetype each = dat.indexOf("E F F E C T I V E   M O D A L   M A S S"), all = dat.indexOf("T O T A L   E F F E C T I V E   M A S S");
    if (each < 0 || all < each)
        return {};
    std::vector<std::array<double, 3>> out;
    for (const QString &line : dat.mid(each, all - each).split('\n')) {
        const QStringList w = line.trimmed().split(blank, Qt::SkipEmptyParts);
        if (w.size() == 7 && w[0].toInt() == int(out.size()) + 1)
            out.push_back({w[1].toDouble(), w[2].toDouble(), w[3].toDouble()});
    }
    for (const QString &line : dat.mid(all).split('\n')) {
        const QStringList w = line.trimmed().split(blank, Qt::SkipEmptyParts);
        bool number = false;
        if (w.size() != 6 || !(w[0].toDouble(&number) > 0) || !number)
            continue;
        for (std::array<double, 3> &m : out)
            for (int d = 0; d < 3; ++d)
                m[size_t(d)] = w[d].toDouble() > 0 ? m[size_t(d)] / w[d].toDouble() : 0;
        return out;
    }
    return {};
}

namespace {
QStringList along(const std::array<double, 3> &shares, double least)
{
    QStringList out;
    for (int d = 0; d < 3; ++d)
        if (shares[size_t(d)] >= least)
            out << QString(out.isEmpty() ? "%1 % of the mass along %2" : "%1 % along %2").arg(100 * shares[size_t(d)], 0, 'f', 0).arg(QChar('x' + d));
    return out;
}
} // namespace

QString modeWords(const std::array<double, 3> &shares)
{
    const QStringList moved = along(shares, 0.01);
    return moved.isEmpty() ? QString("hardly moves the mass along x, y or z") : "moves " + moved.join(", ");
}

QString modesTogether(const std::vector<std::array<double, 3>> &modes)
{
    std::array<double, 3> sum{};
    for (const auto &m : modes)
        for (size_t d = 0; d < 3; ++d)
            sum[d] += m[d];
    return QString("the %1 modes together move %2").arg(modes.size()).arg(along(sum, 0).join(", "));
}

QStringList buckledNotes(const QString &dat, const gf::core::Setup &setup)
{
    if (setup.steps.empty() || setup.steps.back().kind != "frequency" || !setup.steps.back().preload)
        return {};
    QStringList gone;
    static const QRegularExpression blank("\\s+");
    for (const QString &line : dat.mid(std::max<qsizetype>(0, dat.indexOf("E I G E N V A L U E   O U T P U T"))).split('\n').mid(1)) {
        const QStringList w = line.trimmed().split(blank, Qt::SkipEmptyParts);
        bool mode = false;
        if ((w.size() == 5 || w.size() == 4) && w[0].toInt(&mode) == int(gone.size()) + 1 && mode && w[w.size() - 2].toDouble() == 0
            && w.last().toDouble() > 0)
            gone << w[0];
        else if (!gone.isEmpty())
            break;
    }
    if (gone.isEmpty())
        return {};
    return {QString("the loads before step %1 are more than the part carries without buckling: %2 %3 no frequency, told as 0 Hz, "
                    "and the others are of a part that would not stand so")
                .arg(setup.steps.back().name, gone.size() == 1 ? QString("mode") : QString("modes"),
                     gone.join(", ") + (gone.size() == 1 ? " has" : " have"))};
}

QStringList factorNotes(const gf::core::ResultsSeries &results, const gf::core::Setup &setup, bool repaired)
{
    if (setup.steps.empty() || setup.steps.back().kind != "buckle")
        return {};
    QStringList notes;
    if (std::any_of(results.points.begin(), results.points.end(),
                    [](const gf::core::TimePoint &t) { return t.name.startsWith("buckling mode") && t.time < 0; }))
        notes << QString("step %1: no buckling load was found for these loads as they act. A factor below zero is no answer, and not "
                         "the load turned round either: to know that one, turn the load round and solve again").arg(setup.steps.back().name);
    if (!repaired)
        notes << QString("step %1: this ccx does not carry GridForge's repairs, and misses a buckling load that is less than the load "
                         "given: trust the factor only if a load 1000 times smaller buckles at the same load").arg(setup.steps.back().name);
    return notes;
}

void keepWhatFollowsTheModes(FrdFile &frd)
{
    const auto last = std::find_if(frd.datasets.rbegin(), frd.datasets.rend(), [](const FrdDataset &d) { return d.analysisType == 2; });
    frd.datasets.erase(frd.datasets.begin(), last.base());
}

void timesFromTheShaking(gf::core::ResultsSeries &series, const gf::core::OverTime &over)
{
    const gf::core::FittedSteps fitted = gf::core::fittedSteps(over);
    for (size_t k = 0; k < series.points.size(); ++k)
        series.points[k].time = std::min(double(k + 1) * fitted.perKept * fitted.length, over.duration);
}

gf::core::TimeTable responseTable(const gf::core::ResultsSeries &series, const gf::core::Setup &setup)
{
    gf::core::TimeTable table;
    if (setup.steps.empty() || !setup.steps.back().response || series.points.empty())
        return table;
    const bool mm = setup.units == gf::core::Units::MillimetreNewtonSecond;
    table.heads << "frequency Hz";
    table.columns.emplace_back();
    std::vector<const char *> names;
    vtkPointData *first = series.points.front().grid->GetPointData();
    for (const auto &[name, head] : {std::pair{gf::core::kCycleDisplacementName, mm ? "largest displacement mm" : "largest displacement m"},
                                     std::pair{gf::core::kCycleVonMisesName, mm ? "largest von Mises stress MPa" : "largest von Mises stress Pa"}})
        if (first->GetArray(name)) {
            names.push_back(name);
            table.heads << head;
            table.columns.emplace_back();
        }
    if (names.empty())
        return {};
    for (const gf::core::TimePoint &t : series.points) {
        table.columns[0].push_back(t.time);
        for (size_t c = 0; c < names.size(); ++c) {
            vtkDataArray *a = t.grid->GetPointData()->GetArray(names[c]);
            table.columns[c + 1].push_back(a ? a->GetRange(0)[1] : NAN);
        }
    }
    return table;
}

std::vector<double> largestAccelerations(const gf::core::ResultsSeries &series, const gf::core::Setup &setup)
{
    if (setup.steps.empty() || !setup.steps.back().response)
        return {};
    const gf::core::AnalysisStep &step = setup.steps.back();
    for (const gf::core::Load &l : step.loads)
        if (l.kind == gf::core::Load::Kind::Gravity && !l.group.isEmpty())
            return {};
    const double g = setup.units == gf::core::Units::MillimetreNewtonSecond ? 9806.65 : 9.80665;
    std::vector<double> out;
    for (const gf::core::TimePoint &t : series.points) {
        vtkDataArray *now = t.grid->GetPointData()->GetArray("DISP"), *later = t.grid->GetPointData()->GetArray("DISPI");
        if (!now || !later)
            return {};
        // Gravity is the base's acceleration turned round; the part's own is w w times the
        // movement, turned round too: the two add as they are.
        const double w = 2 * std::numbers::pi * t.time;
        std::array<double, 3> base[2] = {};
        for (const gf::core::Load &l : step.loads)
            if (l.kind == gf::core::Load::Kind::Gravity) {
                const double share = l.share.points.empty() ? 1 : gf::core::valueAt(l.share.points, t.time), lag = l.lag * std::numbers::pi / 180;
                const std::array<double, 3> v{l.vector.x.value_or(0), l.vector.y.value_or(0), l.vector.z.value_or(0)};
                for (size_t d = 0; d < 3; ++d)
                    base[0][d] += share * std::cos(lag) * v[d], base[1][d] -= share * std::sin(lag) * v[d];
            }
        double most = 0;
        for (vtkIdType p = 0; p < now->GetNumberOfTuples(); ++p) {
            double rr = 0, ii = 0, ri = 0;
            for (int d = 0; d < 3; ++d) {
                const double r = w * w * now->GetComponent(p, d) + base[0][size_t(d)], i = w * w * later->GetComponent(p, d) + base[1][size_t(d)];
                rr += r * r, ii += i * i, ri += r * i;
            }
            most = std::max(most, largestInCycle(rr, ii, ri));
        }
        out.push_back(most / g);
    }
    return out;
}

namespace {

// Straight on scales of tens between two points, or plainly straight where one is 0.
double between(double x0, double y0, double x1, double y1, double x)
{
    if (!(y0 > 0) || !(y1 > 0))
        return y0 + (y1 - y0) * (x - x0) / (x1 - x0);
    return y0 * std::pow(x / x0, std::log(y1 / y0) / std::log(x1 / x0));
}
double areaBetween(double x0, double y0, double x1, double y1)
{
    if (!(y0 > 0) || !(y1 > 0))
        return (x1 - x0) * (y0 + y1) / 2;
    const double wide = std::log(x1 / x0), slope = std::log(y1 / y0) / wide + 1;
    return y0 * x0 * (std::abs(slope * wide) < 1e-9 ? wide : std::expm1(slope * wide) / slope);
}

} // namespace

double underSpectrum(const std::vector<double> &hz, const std::vector<double> &heights, const std::vector<std::array<double, 2>> &spectrum)
{
    double sum = 0;
    size_t s = 0;  // the spectrum's piece
    for (size_t k = 0; k + 1 < hz.size() && spectrum.size() > 1; ++k) {
        double at = std::max(hz[k], spectrum.front()[0]);
        const double end = std::min(hz[k + 1], spectrum.back()[0]);
        while (end > at * (1 + 1e-12)) {
            while (s + 2 < spectrum.size() && spectrum[s + 1][0] <= at * (1 + 1e-12))
                ++s;
            const double next = s + 2 < spectrum.size() ? std::min(end, spectrum[s + 1][0]) : end;
            auto height = [&](double x) {
                return between(hz[k], heights[k], hz[k + 1], heights[k + 1], x) * between(spectrum[s][0], spectrum[s][1], spectrum[s + 1][0], spectrum[s + 1][1], x);
            };
            sum += areaBetween(at, height(at), next, height(next));
            at = next;
        }
    }
    return sum;
}

std::optional<RandomSizes> addRandom(gf::core::ResultsSeries &series, const gf::core::Setup &setup)
{
    if (setup.steps.empty() || !setup.steps.back().response || setup.steps.back().loads.size() != 1 || setup.steps.back().loads[0].spectrum.empty()
        || series.points.size() < 2)
        return {};
    const gf::core::Load &floor = setup.steps.back().loads[0];
    const std::array<double, 3> way{floor.vector.x.value_or(0), floor.vector.y.value_or(0), floor.vector.z.value_or(0)};
    const double g = setup.units == gf::core::Units::MillimetreNewtonSecond ? 9806.65 : 9.80665, given = std::hypot(way[0], way[1], way[2]) / g;
    std::vector<double> hz;
    for (const gf::core::TimePoint &t : series.points)
        hz.push_back(t.time);
    const std::vector<double> ones(hz.size(), 1);
    RandomSizes out;
    out.floor = std::sqrt(underSpectrum(hz, ones, floor.spectrum));
    gf::core::TimePoint all;
    all.name = "random, 1 sigma";
    all.time = hz.back() * 1.001;  // after the frequencies: a results file's times go upwards
    all.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    all.grid->CopyStructure(series.points.front().grid);
    vtkPointData *first = series.points.front().grid->GetPointData();
    if (vtkDataArray *ids = first->GetArray("node id"))
        all.grid->GetPointData()->AddArray(ids);
    all.grid->GetCellData()->ShallowCopy(series.points.front().grid->GetCellData());
    // The file keeps an array for every time or for none: the solver's own beside each go with it.
    all.grid->GetFieldData()->ShallowCopy(series.points.back().grid->GetFieldData());
    enum What { Displacement, Acceleration, Stress };
    for (const auto &[what, now, later, name, most] :
         {std::tuple{Displacement, "DISP", "DISPI", gf::core::kRandomDisplacementName, &out.displacement},
          std::tuple{Acceleration, "DISP", "DISPI", gf::core::kRandomAccelerationName, &out.acceleration},
          std::tuple{Stress, "STRESS", "STRESSI", gf::core::kRandomVonMisesName, &out.vonMises}}) {
        std::vector<std::array<vtkDataArray *, 2>> halves;
        for (const gf::core::TimePoint &t : series.points)
            halves.push_back({t.grid->GetPointData()->GetArray(now), t.grid->GetPointData()->GetArray(later)});
        if (std::any_of(halves.begin(), halves.end(), [&](const auto &h) { return !h[0] || !h[1] || h[0]->GetNumberOfTuples() != all.grid->GetNumberOfPoints(); }))
            continue;
        vtkNew<vtkDoubleArray> a;
        a->SetName(name);
        a->SetNumberOfTuples(all.grid->GetNumberOfPoints());
        std::vector<double> heights(hz.size());
        for (vtkIdType p = 0; p < a->GetNumberOfTuples(); ++p) {
            for (size_t k = 0; k < hz.size(); ++k) {
                double r[9] = {}, i[9] = {};
                halves[k][0]->GetTuple(p, r);
                halves[k][1]->GetTuple(p, i);
                if (what == Acceleration)
                    for (size_t d = 0; d < 3; ++d) {
                        const double ww = std::pow(2 * std::numbers::pi * hz[k], 2);
                        r[d] = (ww * r[d] + way[d]) / g, i[d] *= ww / g;  // as largestAccelerations
                    }
                heights[k] = (what == Stress ? misesProduct(r, r) + misesProduct(i, i) : dot(r, r) + dot(i, i)) / (given * given);
            }
            a->SetValue(p, std::sqrt(underSpectrum(hz, heights, floor.spectrum)));
            *most = std::max(*most, a->GetValue(p));
        }
        all.grid->GetPointData()->AddArray(a);
    }
    series.points.push_back(all);
    return out;
}

gf::core::TimeTable swingTable(const gf::core::ResultsSeries &series, const gf::core::Setup &setup)
{
    gf::core::TimeTable table;
    if (setup.steps.empty() || setup.steps.back().kind != gf::core::kResponseOverTime || series.points.empty())
        return table;
    const bool mm = setup.units == gf::core::Units::MillimetreNewtonSecond;
    vtkPointData *first = series.points.front().grid->GetPointData();
    const bool moves = first->GetArray("DISP"), strained = first->GetArray(gf::core::kVonMisesName);
    if (!moves && !strained)
        return table;
    table.heads << "time s";
    if (moves)
        table.heads << (mm ? "largest displacement mm" : "largest displacement m");
    if (strained)
        table.heads << (mm ? "largest von Mises stress MPa" : "largest von Mises stress Pa");
    table.columns.resize(size_t(table.heads.size()));
    for (const gf::core::TimePoint &t : series.points) {
        vtkPointData *pd = t.grid->GetPointData();
        size_t c = 0;
        table.columns[c++].push_back(t.time);
        if (moves) {
            vtkDataArray *d = pd->GetArray("DISP");
            table.columns[c++].push_back(d ? d->GetRange(-1)[1] : NAN);  // of its length
        }
        if (strained) {
            vtkDataArray *s = pd->GetArray(gf::core::kVonMisesName);
            table.columns[c].push_back(s ? s->GetRange(0)[1] : NAN);
        }
    }
    return table;
}

QStringList swingNotes(const std::vector<double> &natural, const gf::core::TimeTable &table, const gf::core::AnalysisStep &step)
{
    QStringList notes;
    if (!step.overTime || table.rows() == 0)
        return notes;
    // Ten to a swing: its largest is then missed by a twentieth at the most.
    if (const double swing = natural.empty() || !(natural.front() > 0) ? 0 : 1 / natural.front(); swing > 0 && step.overTime->keepEvery > swing / 10 * (1 + 1e-9))
        notes << QString("the times kept are %1 s apart, and the part's slowest swing takes %2 s: its largest may fall between them; keep ten to "
                         "a swing, every %3 s or less")
                     .arg(step.overTime->keepEvery, 0, 'g', 4)
                     .arg(swing, 0, 'g', 4)
                     .arg(swing / 10, 0, 'g', 2);
    if (table.rows() > 1 && gf::core::largestRow(table, 1) == int(table.rows()) - 1)
        notes << QString("it is largest at the end, %1 s, so it may go further after; make it longer to see").arg(table.columns[0].back());
    return notes;
}

QStringList dampingNotes(const std::vector<double> &natural, const gf::core::AnalysisStep &step)
{
    if (!step.dampingLaw)
        return {};
    int heavy = 0;
    size_t worst = 0;
    double most = 0.1;
    for (size_t i = 0; i < natural.size(); ++i)
        if (const double z = natural[i] > 0 ? step.dampingLaw->share(natural[i]) : 0; z > 0.1) {
            ++heavy;
            if (z > most)
                most = z, worst = i;
        }
    if (!heavy)
        return {};
    return {QString("by its mass and stiffness %1 of the %2 modes %3 damped by more than 10 % of critical, the most being mode %4, at %5 Hz, by %6 %: "
                    "such a law fits only near the two frequencies it was measured at")
                .arg(heavy).arg(natural.size()).arg(heavy == 1 ? "is" : "are").arg(worst + 1).arg(natural[worst], 0, 'g', 5).arg(100 * most, 0, 'g', 3)};
}

QStringList responseNotes(const std::vector<double> &natural, const gf::core::AnalysisStep &step)
{
    QStringList notes;
    if (!step.response || natural.empty())
        return notes;
    // Ansys asks for modes to one and a half times the range.
    if (natural.back() < 1.5 * step.response->to)
        notes << QString("the %1 modes found reach %2 Hz, less than one and a half times the %3 Hz asked for: near the "
                         "end of the range the movement may be told too small; ask for more modes")
                     .arg(natural.size())
                     .arg(natural.back(), 0, 'g', 5)
                     .arg(step.response->to, 0, 'g', 6);
    return notes;
}

} // namespace gf::calculix
