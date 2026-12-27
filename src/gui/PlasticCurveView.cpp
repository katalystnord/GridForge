#include "gui/PlasticCurveView.h"

#include "gui/CurvePlot.h"
#include "gui/Style.h"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace gf::gui {

PlasticTable::PlasticTable(QWidget *parent) : QTableWidget(0, 2, parent) {}

void PlasticTable::keyPressEvent(QKeyEvent *event)
{
    if (!event->matches(QKeySequence::Paste)) {
        QTableWidget::keyPressEvent(event);
        return;
    }
    QString why;
    auto rows = gf::core::readPlasticText(QApplication::clipboard()->text(), &why);
    if (!rows) {
        emit pasteRefused(why);
        return;
    }
    *rows = gf::core::inStudyUnits(*rows, m_units);
    const int from = currentRow() < 0 ? rowCount() : currentRow();
    QSignalBlocker quiet(this);  // one change said, below, not one per cell
    if (rowCount() < from + int(rows->points.size()))
        setRowCount(from + int(rows->points.size()));
    for (size_t i = 0; i < rows->points.size(); ++i) {
        setItem(from + int(i), 0, new QTableWidgetItem(gf::core::plasticNumber(rows->points[i].stress)));
        setItem(from + int(i), 1, new QTableWidgetItem(gf::core::plasticNumber(rows->points[i].strain)));
    }
    quiet.unblock();
    emit itemChanged(item(from, 0));
}

PlasticPlot::PlasticPlot(QWidget *parent) : Graph(parent) { setMinimumHeight(160); }

void PlasticPlot::setCurve(const std::vector<gf::core::PlasticPoint> &points, const QString &stressUnit)
{
    m_points = points;
    m_unit = stressUnit;
    update();
}

bool PlasticPlot::hasGraph() const { return !m_points.empty(); }

void PlasticPlot::draw(QPainter &p)
{
    p.fillRect(page(), colors().base());
    if (m_points.empty()) {
        p.setPen(colors().color(QPalette::PlaceholderText));
        p.drawText(page(), Qt::AlignCenter, tr("No plastic curve: the material is elastic"));
        return;
    }
    std::vector<QPointF> points;
    for (const auto &pt : m_points)
        points.emplace_back(pt.strain, pt.stress);
    drawCurve(p, page(), font(), colors(), points, tr("plastic strain"), tr("yield stress (%1)").arg(m_unit));
}

void drawCurve(QPainter &p, const QRect &page, const QFont &font, const QPalette &colors, const std::vector<QPointF> &points, const QString &across, const QString &up)
{
    if (points.empty())
        return;
    double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    for (const QPointF &pt : points) {
        x0 = std::min(x0, pt.x()), x1 = std::max(x1, pt.x());
        y0 = std::min(y0, pt.y()), y1 = std::max(y1, pt.y());
    }
    const std::vector<double> xs = niceTicks(x0, x1 > x0 ? x1 : x0 + 1), ys = niceTicks(y0, y1 > y0 ? y1 : y0 + 1);
    const QFontMetrics fm(font);
    const int left = fm.horizontalAdvance("0000000") + 10, bottom = 2 * fm.height() + 8, top = fm.height() + 6,
              right = 14;
    const QRectF area(left, top, page.width() - left - right, page.height() - top - bottom);
    auto at = [&](double x, double y) {
        return QPointF(area.left() + area.width() * (x - xs.front()) / (xs.back() - xs.front()),
                       area.bottom() - area.height() * (y - ys.front()) / (ys.back() - ys.front()));
    };
    const QColor text = colors.color(QPalette::Text);
    QColor grid = text;
    grid.setAlpha(45);
    for (double x : xs) {
        p.setPen(QPen(grid, 0.5));
        p.drawLine(at(x, ys.front()), at(x, ys.back()));
        p.setPen(text);
        p.drawText(QRectF(at(x, ys.front()).x() - 30, area.bottom() + 2, 60, fm.height()), Qt::AlignCenter, QString::number(x));
    }
    for (double y : ys) {
        p.setPen(QPen(grid, 0.5));
        p.drawLine(at(xs.front(), y), at(xs.back(), y));
        p.setPen(text);
        p.drawText(QRectF(0, at(xs.front(), y).y() - fm.height() / 2.0, left - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(y));
    }
    p.setPen(text);
    p.drawText(QRectF(area.left(), area.bottom() + fm.height() + 4, area.width(), fm.height()), Qt::AlignCenter, across);
    p.drawText(QRectF(0, 0, page.width(), fm.height() + 2), Qt::AlignLeft | Qt::AlignVCenter, up);
    QPainterPath path(at(points[0].x(), points[0].y()));
    for (size_t i = 1; i < points.size(); ++i)
        path.lineTo(at(points[i].x(), points[i].y()));
    p.setPen(QPen(ember, 2));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.setBrush(ember);
    for (const QPointF &pt : points)
        p.drawEllipse(at(pt.x(), pt.y()), 2.5, 2.5);
}

} // namespace gf::gui
