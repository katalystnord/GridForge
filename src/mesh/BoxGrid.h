#pragma once

// Things in space by the boxes around them, kept in a grid of cubes, to ask
// which may touch a box without going through them all: a wall's points
// against a wall's triangles were a million times a million (review
// 2026-12-26). It says too many, never too few: the caller measures.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace gf::mesh {

class BoxGrid
{
public:
    using P = std::array<double, 3>;

    // `cell`: about the size of the things.
    explicit BoxGrid(double cell) : m_cell(cell > 0 && std::isfinite(cell) ? cell : 1) {}

    void add(const P &low, const P &high)
    {
        const int id = int(m_low.size());
        m_low.push_back(low);
        m_high.push_back(high);
        m_seen.push_back(0);
        const Cells c = cells(low, high);
        if (c.count > kMost) {
            m_large.push_back(id);  // looked at every time
            return;
        }
        each(c, [&](std::int64_t key) { m_cells[key].push_back(id); });
    }

    // f(i) once for each thing, in the order added, whose box meets this one.
    template <class F> void touching(const P &low, const P &high, F &&f)
    {
        m_found.clear();
        const Cells c = cells(low, high);
        if (c.count > double(m_cells.size())) {
            for (int i = 0; i < int(m_low.size()); ++i)
                m_found.push_back(i);
        } else {
            ++m_round;
            auto take = [&](int i) {
                if (m_seen[size_t(i)] != m_round)
                    m_seen[size_t(i)] = m_round, m_found.push_back(i);
            };
            for (int i : m_large)
                take(i);
            each(c, [&](std::int64_t key) {
                if (const auto at = m_cells.find(key); at != m_cells.end())
                    for (int i : at->second)
                        take(i);
            });
            std::sort(m_found.begin(), m_found.end());
        }
        for (int i : m_found) {
            bool meets = true;
            for (size_t d = 0; d < 3; ++d)
                meets = meets && m_low[size_t(i)][d] <= high[d] && low[d] <= m_high[size_t(i)][d];
            if (meets)
                f(i);
        }
    }

private:
    static constexpr double kMost = 4096;
    struct Cells {
        std::array<std::int64_t, 3> from, to;
        double count;
    };
    Cells cells(const P &low, const P &high) const
    {
        Cells c{{}, {}, 1};
        for (size_t d = 0; d < 3; ++d) {
            c.from[d] = std::int64_t(std::floor(low[d] / m_cell));
            c.to[d] = std::int64_t(std::floor(high[d] / m_cell));
            c.count *= double(c.to[d] - c.from[d] + 1);
        }
        return c;
    }
    // Two cubes that share a key only have more to look at.
    template <class F> static void each(const Cells &c, F &&f)
    {
        for (std::int64_t i = c.from[0]; i <= c.to[0]; ++i)
            for (std::int64_t j = c.from[1]; j <= c.to[1]; ++j)
                for (std::int64_t k = c.from[2]; k <= c.to[2]; ++k)
                    f(std::int64_t(std::uint64_t(i) * 73856093u ^ std::uint64_t(j) * 19349663u ^ std::uint64_t(k) * 83492791u));
    }

    double m_cell;
    std::vector<P> m_low, m_high;
    std::vector<unsigned> m_seen;
    unsigned m_round = 0;
    std::vector<int> m_large, m_found;
    std::unordered_map<std::int64_t, std::vector<int>> m_cells;
};

} // namespace gf::mesh
