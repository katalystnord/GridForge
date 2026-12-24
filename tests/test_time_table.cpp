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

int main()
{
    written_and_read_back();
    what_is_no_table_is_refused();
    what_changes_is_shown_first_and_a_first_spike_left_out();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
