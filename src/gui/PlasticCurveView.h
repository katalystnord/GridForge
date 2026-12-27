#pragma once

// A material's plastic curve in Properties (docs/material-window.md, the
// plastic curve): its table, which takes rows pasted as PrePoMax's and
// Abaqus's do, and its plot, as PrePoMax plots a table. Painted by hand:
// Qt Charts is not LGPL (CLAUDE.md, the stack).

#include "core/PlasticCurve.h"

#include <QTableWidget>
#include "gui/Graph.h"

#include <QWidget>

#include <vector>

class QPainter;

namespace gf::gui {

// The rows of stress and plastic strain; Paste (Ctrl+V) puts the
// clipboard's rows from the current row down, as many as it holds.
class PlasticTable : public QTableWidget
{
    Q_OBJECT
public:
    explicit PlasticTable(QWidget *parent = nullptr);
    // The study's: rows pasted with their unit stated are converted to it.
    void setUnits(gf::core::Units units) { m_units = units; }

signals:
    // Rows that could not be read from the clipboard, and why
    void pasteRefused(const QString &why);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    gf::core::Units m_units = gf::core::Units::MillimetreNewtonSecond;
};

// Points joined in ember over a grid, from 0 (or below, if any are) on both
// axes; `across` and `up` name them.
void drawCurve(QPainter &p, const QRect &page, const QFont &font, const QPalette &colors, const std::vector<QPointF> &points, const QString &across, const QString &up);

// Yield stress against plastic strain, the points joined, in ember.
class PlasticPlot : public Graph
{
    Q_OBJECT
public:
    explicit PlasticPlot(QWidget *parent = nullptr);
    void setCurve(const std::vector<gf::core::PlasticPoint> &points, const QString &stressUnit);
    const std::vector<gf::core::PlasticPoint> &points() const { return m_points; }
    bool hasGraph() const override;
    QSize sizeHint() const override { return {320, 180}; }

protected:
    void draw(QPainter &p) override;

private:
    std::vector<gf::core::PlasticPoint> m_points;
    QString m_unit;
};

} // namespace gf::gui
