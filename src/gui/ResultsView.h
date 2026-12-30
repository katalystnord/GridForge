#pragma once

// The results as the view draws them: the model coloured by a field, its
// mesh's edges faint over it, the part's undeformed outline beside an
// exaggerated shape, the legend (bar, title, labels) and the caption that
// says what is shown (tenet 9). Apart from the window (homework 3a,
// 2026-12-15): the window says what to show, this draws it.

#include "core/Setup.h"
#include "gui/ColorMap.h"
#include "gui/ResultsFile.h"

#include <QString>

#include <vtkSmartPointer.h>

#include <optional>
#include <vector>

class vtkActor;
class vtkRenderer;
class vtkScalarBarActor;
class vtkTextActor;

namespace gf::gui {

// Where the legend goes, in the view's pixels from its lower left: the
// bar, and its title centred over it; the two centred top to bottom, as
// far right as the labels (`labelsWidth` right of the bar, each
// `labelHalf` above and below its value) and the title let them.
struct LegendPlace {
    double barLeft = 0, barBottom = 0, barLength = 0, titleCentre = 0, titleTop = 0;
};
LegendPlace legendPlace(double viewWidth, double viewHeight, double titleWidth, double titleHeight,
                        double barWidth, double labelsWidth, double labelHalf);

// The factor that makes the largest displacement a tenth of the model,
// rounded down to 1, 2 or 5 times a power of ten; never below true scale,
// but for a mode, whose size is arbitrary.
double autoDeform(double modelSize, double largestDisplacement, bool mode = false);

// Whether the undeformed outline is drawn beside the shape: when the
// shape has moved a visible distance from it, a two-hundredth of the
// model's size (at true scale a small displacement is not seen, and the
// outline would lie on the part's own edges).
bool outlineShown(double deform, double largestDisplacement, double modelSize);

// The shape's scale in words, said beside the increment so an exaggerated
// shape is never taken for the real one. A mode's shape has no size of
// its own: never "true scale".
QString shapeWords(bool canDeform, double deform, bool mode);

// A flow's time point in words: it has no shape to speak of, and a steady
// one has no time. `k` of `count`, from 0.
QString flowTimeWords(bool overTime, double time, int k, int count);

// What a slice says in the caption: where it lies, in the study's
// lengths, and the arrows' scale; empty when the frame has no slice.
QString sliceWords(const ResultsFrame &frame, gf::core::Units units);

// The caption split at its notes' semicolons, for a view too narrow for
// it beside the legend.
QString captionNarrow(const QString &caption);

// What the colors are spread over, in how many bands (0: smoothly), and which
// they are (gui/ColorMap; null: the default).
// Values beyond it have colors of their own, no color of the bar's.
struct ColorScale {
    double lo = 0, hi = 1;
    int bands = 0;
    const ColorMap *map = nullptr;
    bool zeroNeutral = false;  // the map's middle at zero (fillColors)
};

// Whether anything in `range` lies above the scale, or below it: by more than
// is seen, a ten-thousandth of it (an end typed as it is written, rounded).
bool above(const std::pair<double, double> &range, const ColorScale &scale);
bool below(const std::pair<double, double> &range, const ColorScale &scale);

// The values at the edges of a scale's bands, its ends included.
std::vector<double> bandLabels(const ColorScale &scale);

// What lies beyond the scale in the time point shown, whose values run
// over `range`: "yellow: above 100, up to 262.9 MPa"; empty where nothing does.
QString beyondWords(const std::pair<double, double> &range, const ColorScale &scale, const QString &unit);

class ResultsView
{
public:
    ResultsView();
    ~ResultsView();
    ResultsView(const ResultsView &) = delete;
    ResultsView &operator=(const ResultsView &) = delete;

    // Nothing drawn yet, or cleared.
    bool empty() const { return !m_results; }

    // The frame coloured by its field ("shown", over `scale` in its colors,
    // or over its own range in the default ones), the legend titled `title` with `labels` on it, and `caption`
    // top left; `warns`: in amber (a prediction, never taken for a solve).
    void draw(const ResultsFrame &frame, const QString &title, const std::vector<double> &labels,
              const QString &caption, bool warns = false, const std::optional<ColorScale> &scale = {});

    // Into r, in the order the view keeps them: the model, its edges, the
    // outline when the shape has moved far enough; the legend, its title,
    // the caption. Nothing when empty.
    void addTo(vtkRenderer *r) const;

    // The legend placed for r's size (`dpi` the window's, to measure its
    // text), and the caption split where it would reach it. Placed again
    // only when the size, title, labels or caption have changed.
    void place(vtkRenderer *r, int dpi);

    // The legend, the words and the lines `scale` times the window's, and in
    // dark ink where `onWhite`: for a picture (gui/Picture). Before draw().
    void setLook(double scale, bool onWhite);

    // Where the legend begins, in r's pixels from the left; once placed.
    double legendLeft() const { return m_legendLeft; }

    // Nothing of the last results stays: a new study.
    void clear();

private:
    vtkActor *m_results = nullptr;  // owned here, as the bar is
    vtkScalarBarActor *m_bar = nullptr;
    vtkSmartPointer<vtkTextActor> m_title;    // over the bar: the field and its unit
    vtkSmartPointer<vtkTextActor> m_caption;  // top left: which run, solver, increment and scale
    vtkSmartPointer<vtkActor> m_edges;        // the mesh's element edges, faint
    vtkSmartPointer<vtkActor> m_outline;      // the part undeformed, beside an exaggerated shape
    vtkSmartPointer<vtkActor> m_slice;        // a flow's slice, in the field's colors
    vtkSmartPointer<vtkActor> m_arrows;       // the velocity on it, one solid color
    ResultsFrame m_frame;
    double m_scale = 1, m_legendLeft = 0;
    bool m_onWhite = false;
    QString m_captionWide, m_captionNarrow;
    QString m_placed;  // what the legend was last placed for
};

} // namespace gf::gui
