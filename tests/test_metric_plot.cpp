// The Job dock's residual plot (gui/MetricPlot): the decades its log
// axis spans, and the series it keeps from a run's metric lines.

#include "gui/MetricPlot.h"

#include <QApplication>
#include <QColor>
#include <QImage>

#include <cstdio>

using namespace gf::gui;
using gf::core::MetricSeries;
using gf::core::readProtocolLine;

int failures = 0;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);

    // The log axis: from the decade at or below the smallest value or
    // target to the one at or above the largest.
    CHECK(metricDecades({}) == std::make_pair(0, 0));
    CHECK(metricDecades({MetricSeries{"a", {0.0, -1.0}, {}}}) == std::make_pair(0, 0));
    CHECK(metricDecades({MetricSeries{"a", {0.5, 2e-3}, {}}}) == std::make_pair(-3, 0));
    CHECK(metricDecades({MetricSeries{"v", {0.3}, 1e-6}, MetricSeries{"p", {20.0, 0.0}, 1e-5}})
          == std::make_pair(-6, 2));
    CHECK(metricDecades({MetricSeries{"a", {1.0}, {}}}) == std::make_pair(0, 1));  // one decade at least
    CHECK(metricDecades({MetricSeries{"a", {1e-3}, {}}}) == std::make_pair(-3, -2));

    // The plot keeps a run's metrics as series; other lines pass it by.
    MetricPlot plot;
    plot.resize(480, 200);
    plot.add(readProtocolLine(
        R"({"type": "metric", "name": "velocity residual", "value": 1, "target": 1e-6, "text": "iteration 1"})"));
    plot.add(readProtocolLine(
        R"({"type": "metric", "name": "pressure residual", "value": 1, "target": 1e-5, "text": "iteration 1"})"));
    plot.add(readProtocolLine(
        R"({"type": "metric", "name": "velocity residual", "value": 0.01, "target": 1e-6, "text": "iteration 2"})"));
    plot.add(readProtocolLine(R"({"type": "progress", "fraction": 0.5, "text": "half"})"));
    CHECK(plot.series().size() == 2);
    if (plot.series().size() == 2)
        CHECK(plot.series()[0].values == (std::vector<double>{1, 0.01}) && plot.series()[1].target == 1e-5);
    // Drawn: the first series in ember somewhere on the plot.
    const QImage image = plot.grab().toImage();
    bool ember = false;
    for (int y = 0; y < image.height() && !ember; ++y)
        for (int x = 0; x < image.width() && !ember; ++x)
            ember = image.pixelColor(x, y) == QColor(226, 92, 29);
    CHECK(ember);
    plot.clear();
    CHECK(plot.series().empty());

    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
