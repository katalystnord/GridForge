#include "gui/Graph.h"

#include "core/FileWrite.h"

#include <QBuffer>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QImage>
#include <QMenu>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSvgGenerator>

namespace gf::gui {

namespace {

// In the screen's units, as the letters are measured: a figure as wide as a
// page's text, 640 by 400 (about 17 by 11 cm).
const QRect paper(0, 0, 640, 400);
const int sharper = 3;  // a PNG's pixels for each of those

} // namespace

QRect Graph::page() const { return m_paper ? paper : rect(); }

QPalette Graph::colors() const
{
    if (!m_paper)
        return palette();
    QPalette p(Qt::black, Qt::white, Qt::white, Qt::darkGray, Qt::gray, Qt::black, Qt::white);
    p.setColor(QPalette::PlaceholderText, Qt::darkGray);
    return p;
}

void Graph::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    draw(p);
}

void Graph::contextMenuEvent(QContextMenuEvent *event)
{
    if (!hasGraph())
        return;
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("graphMenu"));
    QAction *save = menu.addAction(tr("Save Graph..."));
    save->setObjectName(QStringLiteral("saveThisGraph"));
    connect(save, &QAction::triggered, this, [this] { emit saveAsked(this); });
    menu.exec(event->globalPos());
}

void Graph::drawOnPaper(QPaintDevice *device)
{
    QPainter p(device);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(font());
    m_paper = true;
    draw(p);
    m_paper = false;
}

bool Graph::save(const QString &path, QString *error)
{
    const QString kind = QFileInfo(path).suffix().toLower();
    QBuffer file;
    file.open(QIODevice::WriteOnly);
    if (!hasGraph()) {
        *error = tr("there is nothing drawn to save");
        return false;
    }
    if (kind == "svg") {
        QSvgGenerator svg;
        svg.setOutputDevice(&file);
        svg.setResolution(logicalDpiX());  // the letters as large as they were measured
        svg.setSize(paper.size());
        svg.setViewBox(paper);
        svg.setTitle(QFileInfo(path).completeBaseName());
        svg.setDescription(QStringLiteral("GridForge"));
        drawOnPaper(&svg);
    } else if (kind == "pdf") {
        QPdfWriter pdf(&file);
        pdf.setPageSize(QPageSize(QSizeF(paper.size()) * 72 / logicalDpiX(), QPageSize::Point, {}, QPageSize::ExactMatch));
        pdf.setPageMargins(QMarginsF());
        pdf.setResolution(logicalDpiX());
        pdf.setTitle(QFileInfo(path).completeBaseName());
        pdf.setCreator(QStringLiteral("GridForge"));
        drawOnPaper(&pdf);
    } else if (kind == "png") {
        QImage image(paper.size() * sharper, QImage::Format_RGB32);
        image.setDevicePixelRatio(sharper);
        drawOnPaper(&image);
        image.save(&file, "PNG");
    } else {
        *error = tr("a graph is saved as .svg, .pdf or .png");
        return false;
    }
    return core::replaceFile(path, file.data(), error);
}

} // namespace gf::gui
