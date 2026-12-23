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

PlasticPlot::PlasticPlot(QWidget *parent) : QWidget(parent) { setMinimumHeight(160); }

void PlasticPlot::setCurve(const std::vector<gf::core::PlasticPoint> &points, const QString &stressUnit)
{
    m_points = points;
    m_unit = stressUnit;
    update();
}

void PlasticPlot::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().base());
    if (m_points.empty()) {
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(rect(), Qt::AlignCenter, tr("No plastic curve: the material is elastic"));
        return;
    }
    double maxStrain = 0, maxStress = 0;
    for (const auto &pt : m_points) {
        maxStrain = std::max(maxStrain, pt.strain);
        maxStress = std::max(maxStress, pt.stress);
    }
    const std::vector<double> xs = niceTicks(0, maxStrain > 0 ? maxStrain : 1),
                              ys = niceTicks(0, maxStress > 0 ? maxStress : 1);
    const QFontMetrics fm(font());
    const int left = fm.horizontalAdvance("0000000") + 10, bottom = 2 * fm.height() + 8, top = fm.height() + 6,
              right = 14;
    const QRectF area(left, top, width() - left - right, height() - top - bottom);
    auto at = [&](double strain, double stress) {
        return QPointF(area.left() + area.width() * strain / xs.back(),
                       area.bottom() - area.height() * stress / ys.back());
    };
    const QColor text = palette().color(QPalette::Text);
    QColor grid = text;
    grid.setAlpha(45);
    for (double x : xs) {
        p.setPen(QPen(grid, 0.5));
        p.drawLine(at(x, 0), at(x, ys.back()));
        p.setPen(text);
        p.drawText(QRectF(at(x, 0).x() - 30, area.bottom() + 2, 60, fm.height()), Qt::AlignCenter, QString::number(x));
    }
    for (double y : ys) {
        p.setPen(QPen(grid, 0.5));
        p.drawLine(at(0, y), at(xs.back(), y));
        p.setPen(text);
        p.drawText(QRectF(0, at(0, y).y() - fm.height() / 2.0, left - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(y));
    }
    p.setPen(text);
    p.drawText(QRectF(area.left(), area.bottom() + fm.height() + 4, area.width(), fm.height()), Qt::AlignCenter,
               tr("plastic strain"));
    p.drawText(QRectF(0, 0, width(), fm.height() + 2), Qt::AlignLeft | Qt::AlignVCenter,
               tr("yield stress (%1)").arg(m_unit));
    QPainterPath path(at(m_points[0].strain, m_points[0].stress));
    for (size_t i = 1; i < m_points.size(); ++i)
        path.lineTo(at(m_points[i].strain, m_points[i].stress));
    p.setPen(QPen(ember, 2));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.setBrush(ember);
    for (const auto &pt : m_points)
        p.drawEllipse(at(pt.strain, pt.stress), 2.5, 2.5);
}

} // namespace gf::gui
