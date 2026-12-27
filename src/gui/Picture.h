#pragma once

// A picture of results to show others (docs/pictures-and-animations.md): what
// the view shows, drawn again apart from the window at the size asked for,
// its legend and words grown with it, on the view's graphite, on white or on
// nothing. What made it goes into the PNG's own text (tenet 10).

#include "gui/ResultsView.h"

#include <QImage>
#include <QMap>
#include <QSize>
#include <QString>

#include <memory>
#include <vector>

class vtkCamera;

namespace gf::gui {

struct PictureAsk {
    enum Ground { AsShown = 0, White = 1, Transparent = 2 };
    QSize size{1920, 1080};
    double textScale = 1;  // the legend's and the words' size, 1 as in the window
    int dpi = 72;           // the window's, which its text is sized by
    double seenAspect = 0;  // the view's width over its height, all of which stays in the picture
    Ground ground = AsShown;
    bool caption = true;
};

// The words beside a frame, as the window puts them together (drawFrame).
struct FrameWords {
    QString title;               // over the legend
    std::vector<double> labels;  // on it
    QString caption;
    bool warns = false;  // a prediction
    ColorScale scale;
};

// How a picture's part is moved left and made smaller so it does not run
// under the legend.
struct Aside {
    double zoom = 1;
    double left = 0;  // pixels, after the zoom about the picture's middle
};

// For a part seen from `from` to `to` across a picture `width` wide, whose
// legend begins at `legend`: beside it, `margin` from it and from the
// picture's edge, moved first and smaller only where that is not enough.
// Nothing where it is clear already, or cut by the picture's edge: then
// whoever looks has gone closer on purpose.
Aside besideLegend(double from, double to, double width, double legend, double margin);

// Draws pictures one after another in one drawing area of its own (a film's
// too). On the thread the window lives on.
class PictureMaker
{
public:
    PictureMaker();
    ~PictureMaker();
    PictureMaker(const PictureMaker &) = delete;
    PictureMaker &operator=(const PictureMaker &) = delete;

    // The next picture is the first of a film: where the part stands beside
    // the legend is settled by it, for all of them (`allRound`: turned round).
    void newFilm(bool allRound);

    // The frame seen from where `camera` stands, turned `turn` degrees about
    // its upright. Null, and *error, where this machine cannot draw it.
    QImage draw(const ResultsFrame &frame, const FrameWords &words, vtkCamera *camera, const PictureAsk &ask,
                QString *error, double turn = 0);

private:
    struct Stage;
    std::unique_ptr<Stage> m_stage;
    bool m_film = false, m_allRound = false, m_settled = false;
    Aside m_aside;
};

// The image as a PNG at `path`, with `about` as its text (key, value).
bool savePng(QImage image, const QMap<QString, QString> &about, const QString &path, QString *error);

} // namespace gf::gui
