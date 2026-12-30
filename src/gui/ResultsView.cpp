#include "gui/ResultsView.h"

#include <QCoreApplication>

#include <vtkActor.h>
#include <vtkColorTransferFunction.h>
#include <vtkDiscretizableColorTransferFunction.h>
#include <vtkDoubleArray.h>
#include <vtkNew.h>
#include <vtkObjectFactory.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>
#include <vtkTextRenderer.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gf::gui {

LegendPlace legendPlace(double viewWidth, double viewHeight, double titleWidth, double titleHeight,
                        double barWidth, double labelsWidth, double labelHalf)
{
    constexpr double margin = 16, gap = 8;  // from the view's edges; title to the top label
    LegendPlace p;
    // The bar 0.6 of the view, shorter when the view is too low for it.
    const double room = viewHeight - 2 * margin - titleHeight - gap - 2 * labelHalf;
    p.barLength = std::max(1.0, std::min(0.6 * viewHeight, room));
    const double total = titleHeight + gap + 2 * labelHalf + p.barLength;
    const double foot = std::max(0.0, (viewHeight - total) / 2);
    p.barBottom = foot + labelHalf;
    p.titleTop = p.barBottom + p.barLength + labelHalf + gap + titleHeight;
    // Across: the bar's middle as far right as its labels and the title,
    // centred on it, let it; never past the left margin.
    const double right = std::max(barWidth / 2 + labelsWidth, titleWidth / 2);
    const double left = std::max(barWidth / 2, titleWidth / 2);
    const double middle = std::max(viewWidth - margin - right, margin + left);
    p.barLeft = middle - barWidth / 2;
    p.titleCentre = middle;
    return p;
}

double autoDeform(double modelSize, double largestDisplacement, bool mode)
{
    if (!(largestDisplacement > 0) || !(modelSize > 0))
        return 1;
    // A hair over: 0.1 x 5 / 1e-5 is 49999.99999999999 in doubles, and must
    // still give 50000, not 20000.
    const double raw = 0.1 * modelSize / largestDisplacement * (1 + 1e-9);
    if (raw <= 1 && !mode)
        return 1;
    const double power = std::pow(10.0, std::floor(std::log10(raw)));
    const double m = raw / power;
    return (m >= 5 ? 5 : m >= 2 ? 2 : 1) * power;
}

bool outlineShown(double deform, double largestDisplacement, double modelSize)
{
    return modelSize > 0 && std::abs(deform) * largestDisplacement > modelSize / 200;
}

QString shapeWords(bool canDeform, double deform, bool mode)
{
    auto tr = [](const char *s) { return QCoreApplication::translate("gf::gui::MainWindow", s); };
    return !canDeform   ? tr("undeformed (no displacements)")
           : deform == 0 ? tr("undeformed")
           : mode        ? tr("drawn ×%1, a mode's size is arbitrary").arg(deform)
           : deform == 1 ? tr("true scale")
                         : tr("deformed ×%1").arg(deform);
}

QString flowTimeWords(bool overTime, double time, int k, int count)
{
    auto tr = [](const char *s) { return QCoreApplication::translate("gf::gui::MainWindow", s); };
    return overTime ? tr("%1 s (time %2 of %3)").arg(time).arg(k + 1).arg(count) : tr("steady flow");
}

QString sliceWords(const ResultsFrame &frame, gf::core::Units units)
{
    if (!frame.slice)
        return {};
    const QString length = units == gf::core::Units::MetreNewtonSecond ? "m" : "mm";
    const QChar axis = QChar('x' + std::clamp(frame.sliceAxis, 0, 2));
    // Nearer 0 than a millionth of the model is 0: what is left of the
    // middle of a part centred on its axis.
    const double at = std::abs(frame.slicedAt) < 1e-6 * frame.length ? 0 : frame.slicedAt;
    QString words = QString("slice across %1 at %1 = %2 %3").arg(axis).arg(at, 0, 'g', 4).arg(length);
    if (frame.arrows && frame.longestSpeed > 0)  // a direction's sticks have none
        words += QString("; arrows: the velocity, the longest %1 %2/s").arg(frame.longestSpeed, 0, 'g', 4).arg(length);
    return words;
}

QString captionNarrow(const QString &caption)
{
    return QString(caption).replace("; ", ";\n    ");
}

bool above(const std::pair<double, double> &range, const ColorScale &scale)
{
    return range.second > scale.hi + 1e-4 * (scale.hi - scale.lo);
}

bool below(const std::pair<double, double> &range, const ColorScale &scale)
{
    return range.first < scale.lo - 1e-4 * (scale.hi - scale.lo);
}

std::vector<double> bandLabels(const ColorScale &scale)
{
    std::vector<double> labels;
    for (int i = 0; i <= scale.bands; ++i)
        labels.push_back(scale.lo + (scale.hi - scale.lo) * i / std::max(1, scale.bands));
    return labels;
}

QString beyondWords(const std::pair<double, double> &range, const ColorScale &scale, const QString &unit)
{
    auto tr = [](const char *s) { return QCoreApplication::translate("gf::gui::MainWindow", s); };
    const QString in = unit.isEmpty() ? QString() : ' ' + unit;
    const ColorMap &map = scale.map ? *scale.map : colorMaps().front();
    QStringList words;
    if (above(range, scale))
        words << tr("%4: above %1, up to %2%3").arg(scale.hi, 0, 'g', 4).arg(range.second, 0, 'g', 4).arg(in, tr(map.aboveName));
    if (below(range, scale))
        words << tr("%4: below %1, down to %2%3").arg(scale.lo, 0, 'g', 4).arg(range.first, 0, 'g', 4).arg(in, tr(map.belowName));
    return words.join("; ");
}

namespace {

// VTK's scalar bar, its layout made on asking: place() reads where the bar
// falls in the actor before it is drawn, not one frame late.
class LegendBar : public vtkScalarBarActor
{
public:
    static LegendBar *New();
    vtkTypeMacro(LegendBar, vtkScalarBarActor);
    void layOut(vtkViewport *viewport) { RebuildLayoutIfNeeded(viewport); }
};
vtkStandardNewMacro(LegendBar);

}  // namespace

ResultsView::ResultsView() = default;

ResultsView::~ResultsView()
{
    clear();
}

void ResultsView::clear()
{
    for (vtkObject *o : std::initializer_list<vtkObject *>{m_results, m_bar})
        if (o)
            o->UnRegister(nullptr);
    m_results = nullptr;
    m_bar = nullptr;
    m_title = nullptr;
    m_caption = nullptr;
    m_edges = nullptr;
    m_outline = nullptr;
    m_frame = {};
    m_captionWide.clear();
    m_captionNarrow.clear();
    m_placed.clear();
}

void ResultsView::setLook(double scale, bool onWhite)
{
    m_scale = scale;
    m_onWhite = onWhite;
    m_placed.clear();
}

void ResultsView::draw(const ResultsFrame &frame, const QString &title, const std::vector<double> &labels,
                       const QString &caption, bool warns, const std::optional<ColorScale> &scale)
{
    if (!frame.surface)
        return;
    m_frame = frame;
    double range[2] = {scale ? scale->lo : frame.range.first, scale ? scale->hi : frame.range.second};
    if (range[1] <= range[0])
        range[1] = range[0] + 1e-12;

    const ColorMap &map = scale && scale->map ? *scale->map : colorMaps().front();
    vtkNew<vtkDiscretizableColorTransferFunction> colours;
    if (scale && scale->bands > 0) {
        colours->SetNumberOfValues(scale->bands);
        colours->DiscretizeOn();
    }
    const bool over = scale && above(frame.range, *scale), under = scale && below(frame.range, *scale);
    colours->SetUseAboveRangeColor(over);
    colours->SetAboveRangeColor(map.above[0], map.above[1], map.above[2]);
    colours->SetUseBelowRangeColor(under);
    colours->SetBelowRangeColor(map.below[0], map.below[1], map.below[2]);
    fillColors(colours, map, range[0], range[1], scale && scale->zeroNeutral);
    colours->SetNanColor(0.72, 0.73, 0.75);  // no value there: gray, no color of the bar's
    colours->Build();
    // The colors by the values between the nodes, not mixed from the nodes'
    // colors: what makes a band's edge lie where its value does.
    const bool byValue = over || under || (scale && scale->bands > 0);
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(frame.surface);
    mapper->SetInterpolateScalarsBeforeMapping(byValue);
    mapper->SetLookupTable(colours);
    mapper->SetScalarModeToUsePointFieldData();
    mapper->SelectColorArray("shown");
    mapper->SetScalarRange(range);
    mapper->ScalarVisibilityOn();
    // The faces a little behind the mesh's edges drawn on them.
    mapper->SetRelativeCoincidentTopologyPolygonOffsetParameters(1, 1);
    if (!m_results) {
        m_results = vtkActor::New();
        m_bar = LegendBar::New();
        // As ParaView's legend: plain text at fixed sizes, four digits.
        // The true extremes at the ends, round values between (gui/Legend).
        m_bar->SetUseCustomLabels(true);
        m_bar->SetLabelFormat("%-.4g");
        m_bar->UnconstrainedFontSizeOn();
        m_bar->SetBarRatio(0.28);  // the bar about 24 pixels wide, as when VTK drew the title
        m_bar->SetMaximumWidthInPixels(130);
        for (vtkTextProperty *t : {m_bar->GetTitleTextProperty(), m_bar->GetLabelTextProperty()}) {
            t->BoldOff();
            t->ItalicOff();
            t->ShadowOff();
            t->SetColor(1, 1, 1);
        }
        m_bar->GetTitleTextProperty()->SetFontSize(14);
        m_bar->GetLabelTextProperty()->SetFontSize(13);
        // Its title drawn apart, centred over the bar (place).
        m_title = vtkSmartPointer<vtkTextActor>::New();
        vtkTextProperty *lt = m_title->GetTextProperty();
        lt->ShallowCopy(m_bar->GetTitleTextProperty());
        lt->SetJustificationToCentered();
        lt->SetVerticalJustificationToTop();
        m_caption = vtkSmartPointer<vtkTextActor>::New();
        vtkTextProperty *ct = m_caption->GetTextProperty();
        ct->SetFontSize(13);
        ct->SetColor(0.86, 0.87, 0.89);
        ct->SetVerticalJustificationToTop();
        ct->ShadowOff();
        m_edges = vtkSmartPointer<vtkActor>::New();
        m_edges->GetProperty()->SetColor(0.08, 0.09, 0.1);
        m_edges->GetProperty()->SetOpacity(0.18);
        m_edges->GetProperty()->LightingOff();
        m_edges->PickableOff();
        m_outline = vtkSmartPointer<vtkActor>::New();
        m_outline->GetProperty()->SetColor(0.92, 0.93, 0.95);
        m_outline->GetProperty()->SetOpacity(0.7);
        m_outline->GetProperty()->LightingOff();
        m_outline->PickableOff();
        m_slice = vtkSmartPointer<vtkActor>::New();
        m_slice->PickableOff();
        m_slice->GetProperty()->LightingOff();  // it is flat: shaded, its colors would not be the bar's
        // Near black, one color, so they read over the slice's colors
        // (SimScale's tip for its vectors).
        m_arrows = vtkSmartPointer<vtkActor>::New();
        m_arrows->GetProperty()->SetColor(0.1, 0.1, 0.12);
        m_arrows->PickableOff();
    }
    // Its look: the window's, or a picture's.
    m_bar->SetMaximumWidthInPixels(int(std::lround(130 * m_scale)));
    m_bar->SetTextPad(int(std::lround(m_scale)));
    const auto ink = [&](vtkTextProperty *t, int size, double onDark) {
        t->SetFontSize(int(std::lround(size * m_scale)));
        const double c = m_onWhite ? 0.12 : onDark;
        t->SetColor(c, c, c);
    };
    ink(m_bar->GetTitleTextProperty(), 14, 1);
    ink(m_bar->GetLabelTextProperty(), 13, 1);
    ink(m_title->GetTextProperty(), 14, 1);
    m_caption->GetTextProperty()->SetFontSize(int(std::lround(13 * m_scale)));
    m_edges->GetProperty()->SetLineWidth(float(m_scale));
    m_outline->GetProperty()->SetLineWidth(float(m_scale));
    if (m_onWhite)
        m_outline->GetProperty()->SetColor(0.35, 0.36, 0.38);
    else
        m_outline->GetProperty()->SetColor(0.92, 0.93, 0.95);
    m_results->SetMapper(mapper);
    // Sliced, the part is faint so the slice inside it shows, and its
    // mesh's edges are left off.
    m_results->GetProperty()->SetOpacity(frame.slice ? 0.15 : 1);
    if (frame.slice) {
        vtkNew<vtkPolyDataMapper> sliceMapper;
        sliceMapper->SetInputData(frame.slice);
        sliceMapper->SetInterpolateScalarsBeforeMapping(byValue);
        sliceMapper->SetLookupTable(colours);
        sliceMapper->SetScalarModeToUsePointFieldData();
        sliceMapper->SelectColorArray("shown");
        sliceMapper->SetScalarRange(range);
        sliceMapper->ScalarVisibilityOn();
        m_slice->SetMapper(sliceMapper);
    }
    if (frame.arrows) {
        vtkNew<vtkPolyDataMapper> arrowsMapper;
        arrowsMapper->SetInputData(frame.arrows);
        arrowsMapper->ScalarVisibilityOff();
        m_arrows->SetMapper(arrowsMapper);
    }
    vtkNew<vtkPolyDataMapper> edgesMapper;
    edgesMapper->SetInputData(frame.edges);
    edgesMapper->ScalarVisibilityOff();
    m_edges->SetMapper(edgesMapper);
    m_edges->SetVisibility(frame.edges != nullptr && !frame.slice);
    vtkNew<vtkPolyDataMapper> outlineMapper;
    outlineMapper->SetInputData(frame.outline);
    outlineMapper->ScalarVisibilityOff();
    m_outline->SetMapper(outlineMapper);
    m_bar->SetLookupTable(colours);
    m_title->SetInput(title.toUtf8().constData());
    vtkNew<vtkDoubleArray> values;
    for (double v : labels)
        values->InsertNextValue(v);
    m_bar->SetCustomLabels(values);
    if (warns && m_onWhite)
        m_caption->GetTextProperty()->SetColor(0.7, 0.42, 0);
    else if (warns)
        m_caption->GetTextProperty()->SetColor(1.0, 0.76, 0.3);
    else if (m_onWhite)
        m_caption->GetTextProperty()->SetColor(0.2, 0.2, 0.22);
    else
        m_caption->GetTextProperty()->SetColor(0.86, 0.87, 0.89);
    m_captionWide = caption;
    m_captionNarrow = captionNarrow(caption);
    m_caption->SetInput(m_captionWide.toUtf8().constData());
    m_placed.clear();
}

void ResultsView::addTo(vtkRenderer *r) const
{
    if (!m_results)
        return;
    r->AddActor(m_results);
    if (m_edges && m_edges->GetVisibility())
        r->AddActor(m_edges);
    if (m_outline && (m_frame.slice || outlineShown(m_frame.deform, m_frame.largestDisplacement, m_frame.length)))
        r->AddActor(m_outline);
    if (m_frame.slice)
        r->AddActor(m_slice);
    if (m_frame.arrows)
        r->AddActor(m_arrows);
    r->AddViewProp(m_bar);
    r->AddViewProp(m_title);
    r->AddViewProp(m_caption);
}

void ResultsView::place(vtkRenderer *r, int dpi)
{
    if (!m_bar || !m_title || !m_title->GetInput())
        return;
    const int *size = r->GetSize();
    if (size[0] <= 0 || size[1] <= 0)
        return;
    vtkDoubleArray *labels = m_bar->GetCustomLabels();
    const QString key = QString("%1x%2|%3|%4|%5")
                            .arg(size[0])
                            .arg(size[1])
                            .arg(m_title->GetInput())
                            .arg(labels ? labels->GetMTime() : 0)
                            .arg(m_captionWide);
    if (key == m_placed)
        return;
    m_placed = key;
    auto measure = [&](vtkTextProperty *t, const QString &text) {
        int box[4] = {0, 0, 0, 0};
        vtkTextRenderer::GetInstance()->GetBoundingBox(t, text.toUtf8().constData(), box, dpi);
        return std::pair<double, double>(box[1] - box[0], box[3] - box[2]);
    };
    const auto [titleW, titleH] = measure(m_title->GetTextProperty(), m_title->GetInput());
    double labelsW = 0, labelH = 0;
    for (vtkIdType k = 0; labels && k < labels->GetNumberOfTuples(); ++k) {
        char text[64];
        std::snprintf(text, sizeof text, m_bar->GetLabelFormat(), labels->GetValue(k));
        const auto [w, h] = measure(m_bar->GetLabelTextProperty(), QString::fromUtf8(text));
        labelsW = std::max(labelsW, w);
        labelH = std::max(labelH, h);
    }
    // Where VTK puts the bar inside its actor, laid out once where it is.
    auto *bar = static_cast<LegendBar *>(m_bar);
    const double width = std::min(0.12 * size[0], double(bar->GetMaximumWidthInPixels()));
    const double trial = 0.8 * size[1];
    bar->SetPosition(0, 0);
    bar->SetWidth(width / size[0]);
    bar->SetHeight(trial / size[1]);
    bar->layOut(r);
    int rect[4];
    bar->GetScalarBarRect(rect, r);
    const double beside = rect[2] + bar->GetTextPad() + 2;  // the labels start past the bar and its pad
    // Laid out as in the window, then that many times larger.
    const double s = m_scale;
    LegendPlace p = legendPlace(size[0] / s, size[1] / s, titleW / s, titleH / s, rect[2] / s, (beside - rect[2] + labelsW) / s, labelH / 2 / s);
    for (double *v : {&p.barLeft, &p.barBottom, &p.barLength, &p.titleCentre, &p.titleTop})
        *v *= s;
    bar->SetHeight((p.barLength + trial - rect[3]) / size[1]);
    bar->SetPosition((p.barLeft - rect[0]) / size[0], (p.barBottom - rect[1]) / size[1]);
    m_title->SetPosition(p.titleCentre, p.titleTop);
    // The caption, split at its notes' semicolons when it would reach the
    // legend.
    m_caption->SetPosition(10 * s, size[1] - 10 * s);
    const double legendLeft = m_legendLeft = std::min(p.barLeft, p.titleCentre - titleW / 2);
    const bool fits = 10 * s + measure(m_caption->GetTextProperty(), m_captionWide).first < legendLeft - 16 * s;
    m_caption->SetInput((fits ? m_captionWide : m_captionNarrow).toUtf8().constData());
}

} // namespace gf::gui
