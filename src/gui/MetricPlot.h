#pragma once

// A running solve's residuals, drawn in the Job dock as they come: each
// metric a line against its iteration, the values on a log scale, the
// value its solver works down to (when it says one) dashed in the same
// color. As OpenFOAM's foamMonitor -l, Fluent's Scaled Residuals and
// FreeCAD CfdOF's residual plot draw them. Painted by hand: Qt Charts is
// not LGPL (CLAUDE.md, the stack).

#include "core/JobRunner.h"

#include <QWidget>

#include <vector>

namespace gf::gui {

// The decades a log axis spans to hold every positive value and target
// of `series`: from the power of ten at or below the smallest to the one
// at or above the largest, at least one decade; {0, 0} when none is
// positive.
std::pair<int, int> metricDecades(const std::vector<gf::core::MetricSeries> &series);

class MetricPlot : public QWidget
{
    Q_OBJECT
public:
    explicit MetricPlot(QWidget *parent = nullptr);
    void clear();
    void add(const gf::core::ProtocolLine &line);
    const std::vector<gf::core::MetricSeries> &series() const { return m_series; }
    QSize sizeHint() const override { return {480, 200}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    std::vector<gf::core::MetricSeries> m_series;
};

} // namespace gf::gui
