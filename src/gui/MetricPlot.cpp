#include "gui/MetricPlot.h"

#include "gui/CurvePlot.h"
#include "gui/Style.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace gf::gui {

namespace {

// Each series' color, in the order the series came: ember first, then
// colors none of the Tone meanings (red, amber, green) use.
QColor seriesColor(size_t i)
{
    static const QColor colors[] = {ember, QColor(31, 119, 180), QColor(148, 103, 189), QColor(23, 160, 170),
                                    QColor(140, 86, 75)};
    return colors[i % std::size(colors)];
}

} // namespace

std::pair<int, int> metricDecades(const std::vector<gf::core::MetricSeries> &series)
{
    double lo = 0, hi = 0;
    auto take = [&](double v) {
        if (!(v > 0) || !std::isfinite(v))
            return;
        lo = lo == 0 ? v : std::min(lo, v);
        hi = std::max(hi, v);
    };
    for (const auto &s : series) {
        for (double v : s.values)
            take(v);
        if (s.target)
            take(*s.target);
    }
    if (hi == 0)
        return {0, 0};
    // A little slack, so 1e-3 read back as 0.0009999... stays at -3.
    const int bottom = int(std::floor(std::log10(lo) + 1e-9)), top = int(std::ceil(std::log10(hi) - 1e-9));
    return {bottom, std::max(top, bottom + 1)};
}

MetricPlot::MetricPlot(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(140);
}

void MetricPlot::clear()
{
    m_series.clear();
    update();
}

void MetricPlot::add(const gf::core::ProtocolLine &line)
{
    if (line.type != gf::core::ProtocolLine::Type::Metric)
        return;
    gf::core::addMetric(m_series, line);
    update();
}

void MetricPlot::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().base());
    const auto [bottom, top] = metricDecades(m_series);
    if (bottom == top) {
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(rect(), Qt::AlignCenter, tr("No residuals yet"));
        return;
    }
    size_t longest = 1;
    for (const auto &s : m_series)
        longest = std::max(longest, s.values.size());
    const std::vector<double> xs = niceTicks(0, double(longest));
    const QFontMetrics fm(font());
    const int left = fm.horizontalAdvance("1e-10") + 12, below = 2 * fm.height() + 8, above = fm.height() + 8,
              right = 14;
    const QRectF area(left, above, width() - left - right, height() - above - below);
    auto at = [&](double x, double v) {
        return QPointF(area.left() + area.width() * x / xs.back(),
                       area.bottom() - area.height() * (std::log10(v) - bottom) / (top - bottom));
    };
    const QColor text = palette().color(QPalette::Text);
    QColor grid = text;
    grid.setAlpha(45);
    for (double x : xs) {
        p.setPen(QPen(grid, 0.5));
        p.drawLine(QPointF(at(x, 1).x(), area.top()), QPointF(at(x, 1).x(), area.bottom()));
        p.setPen(text);
        p.drawText(QRectF(at(x, 1).x() - 30, area.bottom() + 2, 60, fm.height()), Qt::AlignCenter, QString::number(x));
    }
    // A decade's label at every line while they fit, else every second.
    const int step = (top - bottom) * (fm.height() + 2) > area.height() ? 2 : 1;
    for (int d = bottom; d <= top; ++d) {
        const double y = at(0, std::pow(10.0, d)).y();
        p.setPen(QPen(grid, 0.5));
        p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        if ((d - bottom) % step == 0) {
            p.setPen(text);
            p.drawText(QRectF(0, y - fm.height() / 2.0, left - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter,
                       QString("1e%1").arg(d));
        }
    }
    p.setPen(text);
    p.drawText(QRectF(area.left(), area.bottom() + fm.height() + 4, area.width(), fm.height()), Qt::AlignCenter,
               tr("iteration"));

    // The legend along the top: a swatch and the name, its target said.
    double x = area.left();
    for (size_t i = 0; i < m_series.size(); ++i) {
        const auto &s = m_series[i];
        const QString name = s.target ? tr("%1 (to %2, dashed)").arg(s.name).arg(*s.target) : s.name;
        p.fillRect(QRectF(x, 3 + fm.height() / 2.0 - 2, 14, 4), seriesColor(i));
        p.setPen(text);
        p.drawText(QRectF(x + 18, 2, fm.horizontalAdvance(name) + 2, fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                   name);
        x += 18 + fm.horizontalAdvance(name) + 16;
    }

    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    for (size_t i = 0; i < m_series.size(); ++i) {
        const auto &s = m_series[i];
        const QColor color = seriesColor(i);
        if (s.target) {
            p.setPen(QPen(color, 1, Qt::DashLine));
            const double y = at(0, *s.target).y();
            p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        }
        // A value of 0 or below has no place on a log scale: the line
        // breaks there (ccx's force residual is 0 once an increment
        // converges).
        QPainterPath path;
        bool open = false;
        for (size_t k = 0; k < s.values.size(); ++k) {
            const double v = s.values[k];
            if (!(v > 0) || !std::isfinite(v)) {
                open = false;
                continue;
            }
            const QPointF point = at(double(k + 1), v);
            if (open)
                path.lineTo(point);
            else
                path.moveTo(point);
            open = true;
        }
        p.setPen(QPen(color, 1.5));
        p.drawPath(path);
    }
}

} // namespace gf::gui
