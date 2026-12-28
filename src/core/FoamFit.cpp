#include "core/FoamFit.h"

#include <algorithm>
#include <cmath>

namespace gf::core {
namespace {

// One term's stress for a mu of 1.
double unitStress(double alpha, double poisson, double stretch)
{
    return 2 / (alpha * stretch) * (std::pow(stretch, alpha) - std::pow(stretch, -alpha * poisson));
}

struct Point {
    double stretch, stress;
};

// For given alphas the mus are a linear least squares, none below 0: of the subsets of
// terms whose own answer is all above 0, the best.
struct Found {
    std::vector<double> alphas, mus;
    double square = INFINITY;  // the mean of the errors squared
};

Found best(const std::vector<Point> &points, const std::vector<double> &alphas, double poisson)
{
    const size_t n = alphas.size();
    std::array<std::array<double, 3>, 3> a{};
    std::array<double, 3> b{};
    for (const Point &p : points) {
        std::array<double, 3> g{};
        for (size_t i = 0; i < n; ++i)
            g[i] = unitStress(alphas[i], poisson, p.stretch) / p.stress;
        for (size_t i = 0; i < n; ++i) {
            b[i] += g[i];
            for (size_t j = 0; j < n; ++j)
                a[i][j] += g[i] * g[j];
        }
    }
    const double count = double(points.size());
    Found out;
    for (unsigned set = 1; set < (1u << n); ++set) {
        std::vector<size_t> in;
        for (size_t i = 0; i < n; ++i)
            if (set & (1u << i))
                in.push_back(i);
        // Scaled so that terms of very different sizes solve alike; Gauss with pivots.
        const size_t m = in.size();
        double s[3][4] = {};
        for (size_t i = 0; i < m; ++i) {
            const double si = std::sqrt(a[in[i]][in[i]]);
            for (size_t j = 0; j < m; ++j)
                s[i][j] = a[in[i]][in[j]] / si / std::sqrt(a[in[j]][in[j]]);
            s[i][m] = b[in[i]] / si;
        }
        bool sound = true;
        for (size_t k = 0; k < m && sound; ++k) {
            size_t pivot = k;
            for (size_t i = k + 1; i < m; ++i)
                if (std::abs(s[i][k]) > std::abs(s[pivot][k]))
                    pivot = i;
            std::swap(s[k], s[pivot]);
            sound = std::abs(s[k][k]) > 1e-10;  // two terms all but the same: another subset has it
            for (size_t i = k + 1; i < m && sound; ++i) {
                const double f = s[i][k] / s[k][k];
                for (size_t j = k; j <= m; ++j)
                    s[i][j] -= f * s[k][j];
            }
        }
        double x[3] = {};
        for (size_t k = m; k-- > 0 && sound;) {
            x[k] = s[k][m];
            for (size_t j = k + 1; j < m; ++j)
                x[k] -= s[k][j] * x[j];
            x[k] /= s[k][k];
            sound = x[k] > 0 && std::isfinite(x[k]);
        }
        if (!sound)
            continue;
        std::vector<double> mus(n, 0);
        double square = count;
        for (size_t i = 0; i < m; ++i) {
            mus[in[i]] = x[i] / std::sqrt(a[in[i]][in[i]]);
            square -= mus[in[i]] * b[in[i]];
        }
        square = std::max(0.0, square / count);
        if (square < out.square)
            out = {alphas, mus, square};
    }
    return out;
}

// Every choice of n alphas on a grid, then the best narrowed by halving steps.
Found search(const std::vector<Point> &points, int n, double poisson)
{
    std::vector<double> grid;
    for (double alpha : {-24.0, -16.0, -12.0, -9.0, -7.0, -5.0, -4.0, -3.0, -2.0, -1.0, 0.5, 1.0, 2.0, 3.0, 4.0, 6.0, 8.0, 10.0, 13.0, 16.0, 20.0,
                         25.0, 32.0, 40.0})
        grid.push_back(alpha);
    std::vector<Found> starts;
    auto consider = [&](const std::vector<double> &alphas) {
        const Found f = best(points, alphas, poisson);
        starts.push_back(f);
        std::sort(starts.begin(), starts.end(), [](const Found &x, const Found &y) { return x.square < y.square; });
        if (starts.size() > 6)
            starts.pop_back();
    };
    for (size_t i = 0; i < grid.size(); ++i) {
        if (n == 1)
            consider({grid[i]});
        for (size_t j = i + 1; j < grid.size() && n > 1; ++j) {
            if (n == 2)
                consider({grid[i], grid[j]});
            for (size_t k = j + 1; k < grid.size() && n > 2; ++k)
                consider({grid[i], grid[j], grid[k]});
        }
    }
    Found out;
    for (Found f : starts) {
        std::vector<double> step(f.alphas.size());
        for (size_t i = 0; i < step.size(); ++i)
            step[i] = 0.3 * std::max(1.0, std::abs(f.alphas[i]));
        for (int round = 0; round < 4000 && *std::max_element(step.begin(), step.end()) > 1e-7; ++round) {
            bool better = false;
            for (size_t i = 0; i < step.size(); ++i)
                for (double by : {step[i], -step[i]}) {
                    std::vector<double> alphas = f.alphas;
                    alphas[i] += by;
                    // Past a limit is no better, and the step is narrowed for it too.
                    const bool within = std::abs(alphas[i]) >= 0.05 && std::abs(alphas[i]) <= 80;
                    if (const Found g = within ? best(points, alphas, poisson) : Found(); g.square < f.square) {
                        // On in the same direction, all of them, while it helps.
                        std::vector<double> on = g.alphas;
                        const std::vector<double> from = f.alphas;
                        f = g;
                        better = true;
                        for (int more = 0; more < 30; ++more) {
                            bool allowed = true;
                            for (size_t a = 0; a < on.size(); ++a) {
                                on[a] += g.alphas[a] - from[a];
                                allowed = allowed && std::abs(on[a]) >= 0.05 && std::abs(on[a]) <= 80;
                            }
                            const Found h = allowed ? best(points, on, poisson) : Found();
                            if (!(h.square < f.square))
                                break;
                            f = h;
                        }
                        step[i] *= 1.6;
                        break;
                    } else if (by < 0)
                        step[i] /= 2;
                }
            if (!better && *std::max_element(step.begin(), step.end()) <= 1e-7)
                break;
        }
        if (f.square < out.square)
            out = f;
    }
    return out;
}

} // namespace

double foamStress(const std::vector<FoamTerm> &terms, double stretch)
{
    double sum = 0;
    for (const FoamTerm &t : terms)
        sum += t.mu * unitStress(t.alpha, terms.front().nu, stretch);
    return sum;
}

std::optional<FoamFit> fitFoam(const std::vector<std::array<double, 2>> &rows, double poisson, int terms, QString *error)
{
    auto refuse = [&](const QString &why) {
        if (error)
            *error = why;
        return std::nullopt;
    };
    if (!(poisson >= 0 && poisson < 0.5))
        return refuse("Poisson's ratio of a foam is from 0 to below 0.5");
    if (terms < 0 || terms > 3)
        return refuse("1 to 3 terms, or 0 for as few as do");
    const bool byDirection = std::any_of(rows.begin(), rows.end(), [](const auto &r) { return r[0] < 0; });
    std::vector<Point> points;
    FoamFit out;
    for (const auto &[strain, stress] : rows) {
        if (!std::isfinite(strain) || !std::isfinite(stress))
            return refuse("a strain or a stress is no number");
        if (strain == 0)
            continue;  // unloaded: whatever the load cell says there
        const Point p = byDirection ? Point{1 + strain, stress} : Point{1 - strain, -stress};
        if (!(p.stretch > 0))
            return refuse(QString("a strain of %1: pressed to nothing. Strains are parts of 1 (0.5, not 50 %), pressed ones of the engineering kind").arg(strain));
        if (!((p.stretch < 1) == (p.stress < 0)) || p.stress == 0)
            return refuse(QString("at a strain of %1 the stress is %2: a foam pressed pushes back").arg(strain).arg(stress));
        points.push_back(p);
        out.least = std::min(out.least, p.stretch);
        out.most = std::max(out.most, p.stretch);
    }
    if (points.size() < size_t(2 * std::max(terms, 1) + 1))
        return refuse(QString("%1 rows of strain and stress; %2 at least").arg(points.size()).arg(2 * std::max(terms, 1) + 1));
    Found found;
    for (int n = terms ? terms : 1; n <= (terms ? terms : 3); ++n) {
        if (points.size() < size_t(2 * n + 1))
            break;
        const Found next = search(points, n, poisson);
        // One more term must take a fifth off the error; under a hundredth it is good enough.
        if (n == 1 || terms || std::sqrt(next.square) < 0.8 * std::sqrt(found.square))
            found = next;
        if (std::sqrt(found.square) < 0.01)
            break;
    }
    for (size_t i = 0; i < found.mus.size(); ++i)
        if (found.mus[i] > 0)
            out.terms.push_back({found.mus[i], found.alphas[i], poisson});
    if (out.terms.empty())
        return refuse("no foam of this kind follows the curve");
    std::sort(out.terms.begin(), out.terms.end(), [](const FoamTerm &x, const FoamTerm &y) { return x.mu > y.mu; });
    for (const Point &p : points) {
        const double off = std::abs(foamStress(out.terms, p.stretch) / p.stress - 1);
        out.mean += off * off / double(points.size());
        if (off > out.worst)
            out.worst = off, out.worstAt = std::abs(p.stretch - 1);
    }
    out.mean = std::sqrt(out.mean);
    return out;
}

QString foamFitWords(const FoamFit &fit)
{
    QString out = QString("%1 term%2, within %3 % in the mean, %4 % at the worst (at %5 % strain)")
                      .arg(fit.terms.size())
                      .arg(fit.terms.size() == 1 ? "" : "s")
                      .arg(std::max(0.01, 100 * fit.mean), 0, 'g', 2)  // "within": no more digits than anyone measures
                      .arg(std::max(0.01, 100 * fit.worst), 0, 'g', 2)
                      .arg(100 * fit.worstAt, 0, 'g', 3);
    if (fit.least < 1)
        out += QString(", pressed by up to %1 %").arg(100 * (1 - fit.least), 0, 'g', 3);
    if (fit.most > 1)
        out += QString(", pulled by up to %1 %").arg(100 * (fit.most - 1), 0, 'g', 3);
    return out;
}

} // namespace gf::core
