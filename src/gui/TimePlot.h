#pragma once

// What a solve over time gave at every step, drawn against time (the Over
// Time dock): one quantity of its table, chosen beside it; the times kept in the
// results as dots; and a line at the time the view shows, as ParaView marks
// it on a plot over time. A click goes to the nearest time kept. Painted by
// hand: Qt Charts is not LGPL (CLAUDE.md, the stack).

#include "core/TimeTable.h"

#include "gui/Graph.h"

#include <QWidget>

#include <vector>

class QComboBox;
class QLabel;

namespace gf::gui {

class TimePlot : public Graph
{
    Q_OBJECT
public:
    explicit TimePlot(QWidget *parent = nullptr);
    // `kept`: the results' time points, s; or a shaken part's frequencies, Hz.
    void setTable(const gf::core::TimeTable &table, const std::vector<double> &kept);
    void setShown(int k);  // the time point the view shows
    const gf::core::TimeTable &table() const { return m_table; }
    int column() const;
    int shown() const { return m_shown; }
    QPointF at(double time, double value) const;  // where it is drawn
    bool hasGraph() const override;
    QSize sizeHint() const override { return {480, 200}; }

signals:
    void timeAsked(int k);

protected:
    void draw(QPainter &p) override;
    void mousePressEvent(QMouseEvent *) override;

private:
    struct Frame {
        QRectF area;
        std::vector<double> times, values;  // the ticks
        bool log = false;  // the values by powers of ten: a resonance is a hundred times what is beside it
        double across(double time) const;   // 0 to 1
        double up(double value) const;
    };
    Frame frame() const;

    gf::core::TimeTable m_table;
    std::vector<double> m_kept;
    int m_shown = -1;
    QComboBox *m_quantity = nullptr;
    QLabel *m_note = nullptr;
};

} // namespace gf::gui
