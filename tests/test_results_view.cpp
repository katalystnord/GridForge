// gui/ResultsView: the results as the view draws them (the coloured
// model, its edges, the outline, the legend and the caption), apart from
// the window. No display needed: nothing here is rendered.

#include "gui/ResultsView.h"

#include <vtkActor.h>
#include <vtkActor2DCollection.h>
#include <vtkActorCollection.h>
#include <vtkCellArray.h>
#include <vtkDoubleArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkRenderer.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::gui;

namespace {

int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                           \
    void name();                             \
    static Register reg_##name(#name, name); \
    void name()
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

// The legend (David, 2026-12-14): its title centred over the bar, the two
// together centred top to bottom, and as far right as the labels and the
// title let them go.
CASE(the_legend_is_centred_on_its_bar_top_to_bottom_and_kept_right)
{
    const double W = 1300, H = 580, titleW = 110, titleH = 36, bar = 26, labels = 45, half = 7;
    const LegendPlace p = legendPlace(W, H, titleW, titleH, bar, labels, half);
    CHECK(p.titleCentre == p.barLeft + bar / 2);
    const double above = H - p.titleTop, below = p.barBottom - half;
    CHECK(std::abs(above - below) < 1e-9);
    CHECK(p.titleTop - titleH > p.barBottom + p.barLength + half);
    CHECK(p.barLeft + bar + labels == W - 16);
    const LegendPlace wide = legendPlace(W, H, 260, titleH, bar, labels, half);
    CHECK(wide.titleCentre + 130 == W - 16);
    const LegendPlace narrow = legendPlace(100, H, 200, titleH, bar, labels, half);
    CHECK(narrow.titleCentre - 100 == 16.0);
    const LegendPlace low = legendPlace(W, 120, titleW, titleH, bar, labels, half);
    CHECK(low.barLength > 0 && low.barBottom - half >= 0 && low.titleTop <= 120);
}

CASE(the_auto_factor_makes_the_largest_displacement_a_tenth_of_the_model_in_round_numbers)
{
    CHECK(autoDeform(37.4, 0.01) == 200.0);
    CHECK(autoDeform(100, 0.1) == 100.0);
    CHECK(autoDeform(100, 0.04) == 200.0);
    CHECK(autoDeform(100, 0.02) == 500.0);
    CHECK(autoDeform(5, 1e-5) == 50000.0);  // 49999.99999999999 in doubles
    CHECK(autoDeform(150, 20) == 1.0);       // never below true scale
    CHECK(autoDeform(150, 0) == 1.0);
}

CASE(the_outline_is_drawn_once_the_shape_has_moved_a_two_hundredth_of_the_model)
{
    CHECK(!outlineShown(1, 0.01, 100));   // true scale, a small displacement
    CHECK(outlineShown(100, 0.01, 100));  // 1 mm on 100: seen
    CHECK(!outlineShown(0, 5, 100));      // undeformed
    CHECK(!outlineShown(100, 1, 0));      // no model
}

// Said beside the increment, so an exaggerated shape is never taken for
// the real one (tenet 9); a mode's shape has no size of its own.
CASE(the_shape_says_its_scale_and_a_mode_never_says_true_scale)
{
    CHECK(shapeWords(false, 10, false) == "undeformed (no displacements)");
    CHECK(shapeWords(true, 0, false) == "undeformed");
    CHECK(shapeWords(true, 1, false) == "true scale");
    CHECK(shapeWords(true, 200, false) == QString("deformed ×200"));
    CHECK(shapeWords(true, 1, true) == QString("drawn ×1, a mode's size is arbitrary"));
}

CASE(the_caption_is_split_at_its_notes_semicolons_where_the_view_is_narrow)
{
    CHECK(captionNarrow("solve, run 1\nDisplacement: at the nodes; magnitude")
          == "solve, run 1\nDisplacement: at the nodes;\n    magnitude");
}

// A triangle, its field "shown" 0 to 2.
ResultsFrame triangle(double deform)
{
    vtkNew<vtkPoints> points;
    points->InsertNextPoint(0, 0, 0);
    points->InsertNextPoint(1, 0, 0);
    points->InsertNextPoint(0, 1, 0);
    vtkNew<vtkCellArray> cells;
    const vtkIdType ids[3] = {0, 1, 2};
    cells->InsertNextCell(3, ids);
    auto surface = vtkSmartPointer<vtkPolyData>::New();
    surface->SetPoints(points);
    surface->SetPolys(cells);
    vtkNew<vtkDoubleArray> shown;
    shown->SetName("shown");
    for (double v : {0.0, 1.0, 2.0})
        shown->InsertNextValue(v);
    surface->GetPointData()->AddArray(shown);
    ResultsFrame f;
    f.k = 0;
    f.field = "U";
    f.deform = deform;
    f.surface = surface;
    f.edges = surface;
    f.outline = surface;
    f.range = {0, 2};
    f.length = 1.4;
    f.largestDisplacement = 0.001;  // a two-hundredth of 1.4 is 0.007: seen at x100, not at x1
    return f;
}

// As the walkthrough counts them: the results and their edges (and the
// outline, deformed far enough), then the legend, its title, the caption.
CASE(a_frame_drawn_puts_the_model_its_legend_and_its_caption_in_the_view)
{
    ResultsView view;
    CHECK(view.empty());
    vtkNew<vtkRenderer> r;
    view.addTo(r);
    CHECK(r->GetActors()->GetNumberOfItems() == 0);  // nothing drawn yet

    view.draw(triangle(1), "Displacement\nmm", {0, 1, 2}, "solve, run 1\nincrement 1 of 1");
    CHECK(!view.empty());
    view.addTo(r);
    CHECK(r->GetActors()->GetNumberOfItems() == 2);  // no outline at true scale
    CHECK(r->GetActors2D()->GetNumberOfItems() == 3);
    CHECK(vtkScalarBarActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(0)) != nullptr);
    auto *title = vtkTextActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(1));
    CHECK(title && QString(title->GetInput()) == "Displacement\nmm");
    auto *caption = vtkTextActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(2));
    CHECK(caption && QString(caption->GetInput()) == "solve, run 1\nincrement 1 of 1");

    r->RemoveAllViewProps();
    view.draw(triangle(100), "Displacement\nmm", {0, 1, 2}, "x");
    view.addTo(r);
    CHECK(r->GetActors()->GetNumberOfItems() == 3);  // the outline beside it

    view.clear();
    CHECK(view.empty());
    r->RemoveAllViewProps();
    view.addTo(r);
    CHECK(r->GetActors()->GetNumberOfItems() == 0 && r->GetActors2D()->GetNumberOfItems() == 0);
}

} // namespace

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
