#pragma once

// A graph drawn by hand on the screen, and the same drawn on white paper of a
// set size for a file: SVG or PDF, whose lines and letters stay sharp at any
// size, or a PNG picture. What only guides the eye on the screen (the time the
// view shows, the case chosen) is left off the paper.

#include <QPalette>
#include <QRect>
#include <QWidget>

class QPainter;

namespace gf::gui {

class Graph : public QWidget
{
    Q_OBJECT
public:
    using QWidget::QWidget;
    virtual bool hasGraph() const = 0;  // or only the words that say what will be here
    // To `path` by its ending, .svg, .pdf or .png. False with *error.
    bool save(const QString &path, QString *error);

signals:
    void saveAsked(gf::gui::Graph *graph);  // from its own menu

protected:
    virtual void draw(QPainter &p) = 0;
    // What it is drawn on: the widget, or the paper.
    bool onPaper() const { return m_paper; }
    QRect page() const;
    QPalette colors() const;

    void paintEvent(QPaintEvent *) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void drawOnPaper(QPaintDevice *device);
    bool m_paper = false;
};

} // namespace gf::gui
