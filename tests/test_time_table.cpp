// A solve over time's table (core/TimeTable): written and read back, what is
// none refused, and what a plot shows of it first.

#include "core/TimeTable.h"

#include <cmath>
#include <cstdio>

using namespace gf::core;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            ++failures; \
        } \
    } while (0)

static void written_and_read_back()
{
    // A group may be named with a comma or a quote.
    const TimeTable t{{"time s", "force on Grip, \"left\" x N"}, {{0.1, 0.2}, {-1.5, std::nan("")}}};
    const QString text = timeTableText(t);
    CHECK(text == "time s,\"force on Grip, \"\"left\"\" x N\"\n0.1,-1.5\n0.2,\n");
    QString error;
    const TimeTable back = readTimeTable(text, &error);
    CHECK(error.isEmpty() && back.heads == t.heads && back.rows() == 2);
    CHECK(back.columns.size() == 2 && back.columns[1][0] == -1.5 && std::isnan(back.columns[1][1]));
    // As a spreadsheet on Windows saves it.
    CHECK(readTimeTable("time s,a\r\n1,2\r\n", &error).columns.at(1).at(0) == 2);
}

static void what_is_no_table_is_refused()
{
    QString error;
    CHECK(readTimeTable("", &error).rows() == 0 && error.contains("fewer than two"));
    CHECK(readTimeTable("time s,a\n1,2,3\n", &error).rows() == 0 && error == "line 2 has 3 values, not 2");
    CHECK(readTimeTable("time s,a\n1,2\n2,x\n", &error).rows() == 0 && error == "line 3: \"x\" is not a number");
    CHECK(readTimeTable("time s,a\n,2\n", &error).rows() == 0 && !error.isEmpty());
}

static void what_changes_is_shown_first_and_a_first_spike_left_out()
{
    // 100 steps to 1 s: a drop that starts as a spike and settles between 2
    // and 3; a flow held, and one that grows.
    TimeTable t{{"time s", "held", "drop", "grows"}, std::vector<std::vector<double>>(4)};
    for (int k = 1; k <= 100; ++k) {
        t.columns[0].push_back(k / 100.0);
        t.columns[1].push_back(7);
        t.columns[2].push_back(k == 1 ? 500 : 2 + k / 100.0);
        t.columns[3].push_back(k);
    }
    CHECK(firstChanging(t) == 2);
    const Span drop = spanOf(t, 2), grows = spanOf(t, 3), held = spanOf(t, 1);
    CHECK(drop.cut && drop.high == 3 && std::abs(drop.low - 2.03) < 1e-12);
    CHECK(!grows.cut && grows.low == 1 && grows.high == 100);
    CHECK(!held.cut && held.low == 7 && held.high == 7);
    CHECK(firstChanging({}) == -1 && spanOf({}, 1).high == 0);
}

// A quantity that repeats, after a start that does not: a swing of 2 about 5
// at 3 a second, from 2 s on, sampled as unevenly as a solver's steps.
static void what_repeats_is_told_with_its_frequency()
{
    const double pi = std::acos(-1.0);
    TimeTable t{{"time s", "lift", "drag", "growing", "held", "noise", "slowing"}, std::vector<std::vector<double>>(7)};
    double s = 0;
    for (int k = 0; s < 8; ++k) {
        s += k % 3 ? 0.004 : 0.0031;
        const double w = 2 * pi * 3 * s;
        t.columns[0].push_back(s);
        t.columns[1].push_back(s < 2 ? 5 * s : 5 + 2 * std::sin(w));
        // Two crests to a period, of unlike height; its mean is not halfway.
        t.columns[2].push_back(3 + std::cos(2 * w) + 0.2 * std::sin(w));
        t.columns[3].push_back(std::exp(s / 4) * std::sin(w));
        t.columns[4].push_back(7);
        t.columns[5].push_back(7 + 1e-5 * std::sin(w));
        t.columns[6].push_back(std::sin(20 * std::sqrt(s)));
    }
    const std::optional<Repeats> lift = repeating(t, 1), drag = repeating(t, 2);
    CHECK(lift && std::abs(lift->frequency - 3) < 3e-3 && lift->periods >= 10);
    CHECK(lift && std::abs(lift->least - 3) < 2e-3 && std::abs(lift->most - 7) < 2e-3 && std::abs(lift->mean - 5) < 2e-3);
    // cos(2w) + 0.2 sin(w): at most 1.0050, where sin(w) is 0.05; -1.2 at least.
    CHECK(drag && std::abs(drag->frequency - 3) < 3e-3 && std::abs(drag->mean - 3) < 2e-3);
    CHECK(drag && std::abs(drag->least - 1.8) < 4e-3 && std::abs(drag->most - 4.005) < 4e-3);
    for (const int none : {3, 4, 5, 6, 0, 7})
        CHECK(!repeating(t, none));
    // Too few periods to say so.
    TimeTable few{{"time s", "a"}, std::vector<std::vector<double>>(2)};
    for (int k = 0; k < 200; ++k)
        few.columns[0].push_back(k * 0.02), few.columns[1].push_back(std::sin(2 * pi * k * 0.02));
    CHECK(!repeating(few, 1));
}

// The drag of a turbulent wake: never twice alike, so its mean is over the
// periods of the lift on the same wall, not of what swings elsewhere.
static void what_does_not_repeat_is_averaged_beside_what_does()
{
    const double pi = std::acos(-1.0);
    TimeTable t{{"time s", "pressure drop MPa", "force on Bar x N", "force on Bar y N", "force on Rod x N", "force on Bar z N"},
                std::vector<std::vector<double>>(6)};
    for (double s = 0; s < 8; s += 0.004) {
        const double w = 2 * pi * 3 * s;
        t.columns[0].push_back(s);
        t.columns[1].push_back(std::sin(w / 1.5));
        t.columns[2].push_back(s < 4 ? 40 : 3 + 0.5 * std::cos(2 * w) + 0.3 * std::sin(1.37 * w));
        t.columns[3].push_back((s < 5 ? 1 : 2) * std::sin(w));  // alike for less long than the rod's
        t.columns[4].push_back(9 * std::sin(w / 1.2));
        t.columns[5].push_back(7);
    }
    CHECK(!repeating(t, 2) && repeating(t, 3));
    const std::optional<Averaged> drag = averagedBeside(t, 2);
    CHECK(drag && drag->of == 3 && drag->periods == repeating(t, 3)->periods);
    // The whole periods of 1/3 s: cos(2w) goes out whole, the odd one nearly.
    CHECK(drag && std::abs(drag->mean - 3) < 0.01 && drag->least > 2.15 && drag->least < 2.4 && drag->most > 3.6 && drag->most < 3.85);
    CHECK(!averagedBeside(t, 3) && !averagedBeside(t, 5));  // repeats itself; does not vary
    TimeTable alone{{"time s", "a"}, {t.columns[0], t.columns[2]}};
    CHECK(!averagedBeside(alone, 1));
}

// Rows as a spreadsheet, a CSV file or a person gives them.
static void pairs_are_read_from_pasted_text()
{
    using Pairs = std::vector<std::array<double, 2>>;
    const Pairs want{{0, 0}, {0.5, 1.25}};
    QString error;
    CHECK(readPairs("0\t0\n0.5\t1.25\n", &error) == want && error.isEmpty());
    CHECK(readPairs("time s,share\r\n0,0\r\n0.5,1.25\r\n", &error) == want && error.isEmpty());
    CHECK(readPairs("Zeit (s);Anteil\n0;0\n0,5;1,25", &error) == want && error.isEmpty());
    CHECK(readPairs("0 0\n\n 0.5   1.25", &error) == want && error.isEmpty());
    CHECK(readPairs("0,0\n0.5\n", &error).empty() && error == "line 2 is not a pair of numbers: 0.5");
    CHECK(readPairs("0,0,3\n", &error).empty() && error.startsWith("line 1 "));
    CHECK(readPairs("time,share\n", &error).empty() && error == "no pairs of numbers in it");
}

int main()
{
    pairs_are_read_from_pasted_text();
    what_repeats_is_told_with_its_frequency();
    what_does_not_repeat_is_averaged_beside_what_does();
    written_and_read_back();
    what_is_no_table_is_refused();
    what_changes_is_shown_first_and_a_first_spike_left_out();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
