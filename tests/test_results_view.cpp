// gui/ResultsView: the results as the view draws them (the coloured
// model, its edges, the outline, the legend and the caption), apart from
// the window. No display needed: nothing here is rendered.

#include "gui/ResultsView.h"
#include "gui/Film.h"

#include <vtkDiscretizableColorTransferFunction.h>
#include <vtkActor.h>
#include <vtkActor2DCollection.h>
#include <vtkActorCollection.h>
#include <vtkCellArray.h>
#include <vtkDoubleArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkScalarBarActor.h>
#include <vtkScalarsToColors.h>
#include <vtkTextActor.h>

#include <array>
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
    // A mode's size is arbitrary (ccx's, by its mass): brought down to a
    // tenth as well; in meters far down.
    CHECK(autoDeform(200, 159.7, true) == 0.1);
    CHECK(std::abs(autoDeform(0.2, 5.05, true) - 0.002) < 1e-12);
    CHECK(autoDeform(100, 0.04, true) == 200.0);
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

CASE(a_flow_says_its_time_in_seconds_and_a_steady_one_none)
{
    CHECK(flowTimeWords(true, 0.02, 0, 5) == "0.02 s (time 1 of 5)");
    CHECK(flowTimeWords(false, 1, 0, 1) == "steady flow");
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

// The colors over a range that is not the frame's own (0 to 2): what lies
// beyond it in a color of its own and said, ten bands with their edges on
// the legend.
CASE(the_colors_are_spread_over_the_range_asked_for_and_what_is_beyond_it_is_marked)
{
    using gf::gui::ColorScale;
    CHECK(gf::gui::bandLabels({0, 100, 10}) == (std::vector<double>{0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100}));
    CHECK(gf::gui::beyondWords({0, 262.93}, {0, 100, 0}, "MPa") == "yellow: above 100, up to 262.9 MPa");
    CHECK(gf::gui::beyondWords({-3, 50}, {0, 100, 0}, "") == "green: below 0, down to -3");
    CHECK(gf::gui::beyondWords({0, 100}, {0, 100, 0}, "MPa").isEmpty());
    CHECK(gf::gui::beyondWords({0.0018669, 0.5}, {0.001867, 0.5, 0}, "MPa").isEmpty());  // an end as it is written

    ResultsView view;
    vtkNew<vtkRenderer> r;
    auto color = [&](double v) {
        double c[3];
        vtkScalarBarActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(0))->GetLookupTable()->GetColor(v, c);
        return std::array<double, 3>{c[0], c[1], c[2]};
    };
    view.draw(triangle(1), "x", {0, 1}, "x", false, ColorScale{0, 1, 0});
    view.addTo(r);
    CHECK(color(0.5)[1] > 0.86 && color(0.5)[1] < 0.87);     // the middle of the range asked for, not of the frame's
    CHECK(color(1.5)[0] > 0.97 && color(1.5)[1] > 0.83);     // yellow, no color of the bar's
    CHECK(color(1.0)[0] < 0.71 && color(1.0)[1] < 0.02);     // its top: the bar's red
    CHECK(color(0.31) != color(0.39));
    r->RemoveAllViewProps();
    view.draw(triangle(1), "x", {0, 1}, "x", false, ColorScale{0, 1, 10});
    view.addTo(r);
    CHECK(color(0.31) == color(0.39) && color(0.31) != color(0.41));
    r->RemoveAllViewProps();
    view.draw(triangle(1), "x", {0, 2}, "x");
    view.addTo(r);
    CHECK(color(1.0)[1] > 0.86 && color(1.0)[1] < 0.87);     // none asked for: the frame's own
}

// A map of its own over the range: its ends, its own colors beyond it and
// their names; a signed field's neutral color at zero, both sides alike.
CASE(each_color_map_has_its_ends_its_colors_beyond_and_a_middle_at_zero)
{
    using namespace gf::gui;
    CHECK(QString(colorMaps().front().key) == "cool to warm" && !colorMap("rainbow"));
    CHECK(beyondWords({0, 900}, {0, 300, 0, colorMap("heat")}, "C") == "light blue: above 300, up to 900 C");
    CHECK(beyondWords({-2, 1}, {0, 1, 0, colorMap("viridis")}, "") == "pink: below 0, down to -2");
    const auto apart = [](const Rgb &a, const Rgb &b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); };
    // Within a quarter of a step of a screen's color: VTK goes by Lab and back.
    for (const ColorMap &m : colorMaps()) {
        vtkNew<vtkDiscretizableColorTransferFunction> f;
        fillColors(f, m, 10, 30, false);
        const auto at = [&](double v) { Rgb c; f->GetColor(v, c.data()); return c; };
        CHECK(apart(at(10), m.colors.front()) < 1e-6 && apart(at(30), m.colors.back()) < 1e-3);
        // Told from every color of the map, and from each other; nowhere near black.
        CHECK(apart(m.above, m.below) > 0.4);
        for (int i = 0; i <= 40; ++i) {
            const Rgb c = at(10 + 0.5 * i);
            CHECK(apart(c, m.above) > 0.2 && apart(c, m.below) > 0.2);
            CHECK(0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2] > 0.13);
        }
    }
    // -1 to 3: zero is neutral, and -1 is as pale as 1, not the full blue.
    const ColorMap &warm = colorMaps().front();
    vtkNew<vtkDiscretizableColorTransferFunction> f, whole;
    fillColors(f, warm, -1, 3, true);
    fillColors(whole, warm, -3, 3, false);
    Rgb a, b;
    f->GetColor(0, a.data());
    CHECK(apart(a, warm.colors[1]) < 1e-3);
    for (double v : {-1.0, -0.4, 1.0, 2.2, 3.0}) {
        f->GetColor(v, a.data()), whole->GetColor(v, b.data());
        CHECK(apart(a, b) < 0.01);
    }
    CHECK(f->GetRange()[0] == -1 && f->GetRange()[1] == 3);
    // No zero in the range: spread as any other.
    fillColors(f, warm, 5, 7, true);
    f->GetColor(5, a.data());
    CHECK(apart(a, warm.colors[0]) < 1e-3);
}

// A shape swung to and fro starts and passes at its furthest, and its last
// picture is one step short of its first, so the loop closes.
CASE(a_swing_goes_round_without_a_seam)
{
    using gf::gui::swingShare;
    CHECK(swingShare(0, 48) == 1 && std::abs(swingShare(24, 48) + 1) < 1e-12 && std::abs(swingShare(12, 48)) < 1e-12);
    CHECK(std::abs(swingShare(47, 48) - swingShare(1, 48)) < 1e-12);
}

// The part beside the legend in a picture: moved, smaller only where that is
// not enough, and left alone where clear of it or cut by the picture's edge.
CASE(a_pictures_part_stands_clear_of_its_legend)
{
    using gf::gui::besideLegend;
    const auto same = [](gf::gui::Aside a) { return a.zoom == 1 && a.left == 0; };
    CHECK(same(besideLegend(100, 700, 1000, 800, 20)) && same(besideLegend(-1, 900, 1000, 800, 20)) && same(besideLegend(300, 1001, 1000, 800, 20)));
    const gf::gui::Aside moved = besideLegend(300, 900, 1000, 800, 20);
    CHECK(moved.zoom == 1 && moved.left == 120);
    // 900 wide in 760: its ends at 20 and 780 once made smaller and moved.
    const gf::gui::Aside smaller = besideLegend(50, 950, 1000, 800, 20);
    const auto at = [&](double x) { return 500 + (x - 500) * smaller.zoom - smaller.left; };
    CHECK(std::abs(at(50) - 20) < 1e-9 && std::abs(at(950) - 780) < 1e-9);
}

CASE(ffmpeg_is_asked_for_a_film_every_player_shows)
{
    const QStringList mp4 = gf::gui::ffmpegArguments("/p", 15, "/f/a.mp4"), plain = gf::gui::ffmpegArguments("/p", 15, "/f/a.mp4", true),
                      gif = gf::gui::ffmpegArguments("/p", 15, "/f/a.GIF");
    CHECK(mp4.contains("libx264") && mp4.contains("yuv420p") && mp4.last() == "/f/a.mp4" && mp4.contains("/p/%05d.png"));
    CHECK(mp4.join(' ').contains("-framerate 15 -i "));
    CHECK(!plain.contains("libx264") && plain.contains("yuv420p"));
    CHECK(gif.join(' ').contains("palettegen") && !gif.contains("yuv420p"));
}

// A flow's slice drawn (docs/flow-quick-look.md, steps 1 to 3): the part
// faint, so the slice inside shows, its outline beside it, the slice in
// the field's colors and the arrows on it in one solid color; its mesh's
// edges left off (they would cover the slice).
CASE(a_sliced_frame_shows_the_part_faint_its_outline_the_slice_and_its_arrows)
{
    ResultsView view;
    vtkNew<vtkRenderer> r;
    ResultsFrame f = triangle(0);
    f.slice = f.surface;
    f.arrows = f.surface;
    view.draw(f, "Speed\nmm/s", {0, 1, 2}, "slice");
    view.addTo(r);
    CHECK(r->GetActors()->GetNumberOfItems() == 4);
    if (r->GetActors()->GetNumberOfItems() == 4) {
        auto *part = vtkActor::SafeDownCast(r->GetActors()->GetItemAsObject(0));
        auto *slice = vtkActor::SafeDownCast(r->GetActors()->GetItemAsObject(2));
        auto *arrows = vtkActor::SafeDownCast(r->GetActors()->GetItemAsObject(3));
        CHECK(part && part->GetProperty()->GetOpacity() < 0.3);
        CHECK(slice && slice->GetMapper() && slice->GetMapper()->GetScalarVisibility()
              && slice->GetMapper()->GetInput() == f.slice.Get());
        CHECK(arrows && arrows->GetMapper() && !arrows->GetMapper()->GetScalarVisibility()
              && arrows->GetMapper()->GetInput() == f.arrows.Get());
    }
    // Unsliced again: the part whole and opaque, its edges back.
    r->RemoveAllViewProps();
    view.draw(triangle(1), "Speed\nmm/s", {0, 1, 2}, "x");
    view.addTo(r);
    CHECK(r->GetActors()->GetNumberOfItems() == 2);
    auto *part = vtkActor::SafeDownCast(r->GetActors()->GetItemAsObject(0));
    CHECK(part && part->GetProperty()->GetOpacity() == 1);
}

// What a slice says in the caption (tenet 9): where it lies, in the
// study's lengths, and the scale of its arrows.
CASE(a_slice_says_where_it_lies_and_its_arrows_scale)
{
    ResultsFrame f;
    CHECK(sliceWords(f, gf::core::Units::MillimetreNewtonSecond).isEmpty());  // not sliced
    f.slice = vtkSmartPointer<vtkPolyData>::New();
    f.sliceAxis = 0;
    f.slicedAt = 5;
    CHECK(sliceWords(f, gf::core::Units::MillimetreNewtonSecond) == "slice across x at x = 5 mm");
    f.arrows = vtkSmartPointer<vtkPolyData>::New();
    f.sliceAxis = 2;
    f.slicedAt = 0.0125;
    f.longestSpeed = 0.0213456;
    CHECK(sliceWords(f, gf::core::Units::MetreNewtonSecond)
          == "slice across z at z = 0.0125 m; arrows: the velocity, the longest 0.02135 m/s");
    // The middle of a part centred on its axis, where the arithmetic leaves
    // a trace (the pipe's, seen 2026-12-22: "x = 4.686e-11 mm"): 0.
    ResultsFrame pipe;
    pipe.slice = vtkSmartPointer<vtkPolyData>::New();
    pipe.length = 200;
    pipe.slicedAt = 4.686e-11;
    CHECK(sliceWords(pipe, gf::core::Units::MillimetreNewtonSecond) == "slice across x at x = 0 mm");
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
