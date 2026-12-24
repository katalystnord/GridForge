#include "calculix/ViewFactors.h"

#include <QFile>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace gf::calculix {
namespace {

// Calls f(i, j, k) for each pair i > j of one cavity, in the file's order;
// k counts them.
template <typename F>
size_t eachPair(const std::vector<CavityFace> &faces, F f)
{
    size_t k = 0;
    for (size_t j = 0; j < faces.size(); ++j)
        for (size_t i = j + 1; i < faces.size(); ++i)
            if (faces[i].cavity == faces[j].cavity)
                f(i, j, k++);
    return k;
}

} // namespace

ViewFactors readViewFactors(const QString &path, const std::vector<CavityFace> &faces, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = path + ": " + why;
        return ViewFactors();
    };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return fail("cannot be read");
    // gfortran's records: a count of bytes, the bytes, the count again.
    auto record = [&](char *to, qint64 bytes) {
        qint32 before = 0, after = 0;
        return bytes <= std::numeric_limits<qint32>::max() && f.read(reinterpret_cast<char *>(&before), 4) == 4 && before == bytes
               && f.read(to, bytes) == bytes && f.read(reinterpret_cast<char *>(&after), 4) == 4 && after == before;
    };
    const size_t pairs = eachPair(faces, [](size_t, size_t, size_t) {});
    ViewFactors out;
    out.version.resize(80);
    out.self.resize(faces.size());
    out.others.resize(2 * pairs);
    out.beyond.resize(faces.size());
    auto numbers = [&](std::vector<double> &v) { return record(reinterpret_cast<char *>(v.data()), qint64(v.size() * sizeof(double))); };
    if (!record(out.version.data(), 80) || !numbers(out.self) || !numbers(out.others) || !numbers(out.beyond) || !f.atEnd())
        return fail(QString("not ccx's view factors of %1 faces").arg(faces.size()));
    for (const std::vector<double> *v : {&out.self, &out.others, &out.beyond})
        if (!std::all_of(v->begin(), v->end(), [](double x) { return std::isfinite(x); }))
            return fail("a view factor is not a number");
    if (error)
        error->clear();
    return out;
}

bool writeViewFactors(const ViewFactors &views, const QString &path, QString *error)
{
    QSaveFile f(path);
    bool good = f.open(QIODevice::WriteOnly);
    auto record = [&](const char *from, qint64 bytes) {
        const qint32 count = qint32(bytes);
        const char *mark = reinterpret_cast<const char *>(&count);
        good = good && bytes <= std::numeric_limits<qint32>::max() && f.write(mark, 4) == 4 && f.write(from, bytes) == bytes
               && f.write(mark, 4) == 4;
    };
    record(views.version.constData(), views.version.size());
    for (const std::vector<double> *v : {&views.self, &views.others, &views.beyond})
        record(reinterpret_cast<const char *>(v->data()), qint64(v->size() * sizeof(double)));
    good = good && f.commit();
    if (error)
        *error = good ? QString() : "cannot write " + path;
    return good;
}

std::vector<FittedViews> fitViewFactors(ViewFactors &views, const std::vector<CavityFace> &faces, const std::vector<bool> &closed)
{
    const size_t n = faces.size(), pairs = views.others.size() / 2;
    auto area = [&](size_t i) { return faces[i].area; };
    auto shut = [&](size_t i) { return closed.at(size_t(faces[i].cavity - 1)); };
    std::vector<FittedViews> out(closed.size());
    std::vector<double> &self = views.self, &others = views.others;

    // What was seen, and each pair as one exchange area, its two sides' mean.
    std::vector<double> seen(closed.size(), 0), whole(closed.size(), 0), exchange(pairs);
    for (size_t i = 0; i < n; ++i) {
        seen[size_t(faces[i].cavity - 1)] += area(i) * self[i];
        whole[size_t(faces[i].cavity - 1)] += area(i);
    }
    eachPair(faces, [&](size_t i, size_t j, size_t k) {
        const double one = area(i) * others[k], other = area(j) * others[pairs + k];
        seen[size_t(faces[i].cavity - 1)] += one + other;
        exchange[k] = (one + other) / 2;
    });
    for (size_t c = 0; c < closed.size(); ++c)
        out[c].seen = whole[c] > 0 ? seen[c] / whole[c] : 0;

    // Every round each face is scaled by the root of what it still lacks.
    std::vector<double> scale(n, 1), sum(n);
    auto sums = [&] {
        for (size_t i = 0; i < n; ++i)
            sum[i] = area(i) * self[i] * scale[i] * scale[i];
        eachPair(faces, [&](size_t i, size_t j, size_t k) {
            const double both = exchange[k] * scale[i] * scale[j];
            sum[i] += both;
            sum[j] += both;
        });
    };
    constexpr int kMostRounds = 1000;
    std::vector<bool> done(closed.size());
    for (size_t c = 0; c < closed.size(); ++c)
        done[c] = !closed[c];
    for (int round = 1; round <= kMostRounds && !std::all_of(done.begin(), done.end(), [](bool d) { return d; }); ++round) {
        sums();
        std::vector<double> off(closed.size(), 0);
        for (size_t i = 0; i < n; ++i)
            off[size_t(faces[i].cavity - 1)] = std::max(off[size_t(faces[i].cavity - 1)], std::abs(sum[i] / area(i) - 1));
        for (size_t c = 0; c < closed.size(); ++c)
            if (!done[c]) {
                out[c].rounds = round;
                done[c] = off[c] < 1e-9;
            }
        for (size_t i = 0; i < n; ++i)
            if (!done[size_t(faces[i].cavity - 1)] && sum[i] > 0)
                scale[i] /= std::sqrt(sum[i] / area(i));
    }
    for (size_t c = 0; c < closed.size(); ++c)
        out[c].fits = done[c];
    // No fit (a face larger than all it sees): left as it was seen.
    for (size_t i = 0; i < n; ++i)
        if (!out[size_t(faces[i].cavity - 1)].fits)
            scale[i] = 1;
    sums();
    // An open cavity's face cannot see more than all round, either.
    for (size_t i = 0; i < n; ++i)
        if (!(shut(i) && out[size_t(faces[i].cavity - 1)].fits) && sum[i] > area(i))
            scale[i] /= sum[i] / area(i);
    sums();
    for (size_t i = 0; i < n; ++i) {
        self[i] *= scale[i] * scale[i];
        views.beyond[i] = shut(i) ? 0 : std::max(0.0, 1 - sum[i] / area(i));
    }
    eachPair(faces, [&](size_t i, size_t j, size_t k) {
        const double both = exchange[k] * scale[i] * scale[j];
        others[k] = both / area(i);
        others[pairs + k] = both / area(j);
    });
    return out;
}

} // namespace gf::calculix
