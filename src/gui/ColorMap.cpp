#include "gui/ColorMap.h"

#include "gui/Legend.h"

#include <QImage>

#include <vtkDiscretizableColorTransferFunction.h>
#include <vtkNew.h>

#include <algorithm>
#include <cmath>

namespace gf::gui {

const std::vector<ColorMap> &colorMaps()
{
    constexpr Rgb yellow{0.98, 0.84, 0.16}, green{0.15, 0.6, 0.35};
    static const std::vector<ColorMap> maps{
        // ParaView's default colors, "Cool to Warm".
        {"cool to warm", "Blue to red",
         {{0.231373, 0.298039, 0.752941}, {0.865003, 0.865003, 0.865003}, {0.705882, 0.0156863, 0.14902}},
         true, yellow, green, "yellow", "green"},
        // Hot metal's order. It begins at a dark red, not at black, which
        // would hide the shape of the cold part.
        {"heat", "Dark red to pale yellow",
         {{0.56, 0.08, 0.11}, {0.73, 0.14, 0.08}, {0.88, 0.29, 0.07}, {0.95, 0.48, 0.10}, {0.98, 0.70, 0.25}, {0.99, 0.87, 0.52}, {1.0, 0.97, 0.80}},
         false, {0.25, 0.80, 0.90}, {0.20, 0.35, 0.80}, "light blue", "dark blue"},
        // Viridis (S. van der Walt, N. Smith and E. Firing; CC0) from a fifth
        // of the way up: its darkest end hides a shape, and arrows drawn on it.
        {"viridis", "Purple to yellow (viridis)",
         {{0.2539, 0.2653, 0.5300}, {0.2068, 0.3718, 0.5531}, {0.1636, 0.4711, 0.5581}, {0.1276, 0.5669, 0.5506}, {0.1347, 0.6586, 0.5176},
          {0.2669, 0.7488, 0.4406}, {0.4775, 0.8214, 0.3182}, {0.7414, 0.8734, 0.1496}, {0.9932, 0.9062, 0.1439}},
         false, {0.90, 0.20, 0.15}, {0.95, 0.60, 0.80}, "red", "pink"},
        {"violet", "Pale to violet",
         {{0.93, 0.91, 0.97}, {0.80, 0.74, 0.91}, {0.65, 0.54, 0.83}, {0.50, 0.33, 0.73}, {0.34, 0.12, 0.56}},
         false, yellow, green, "yellow", "green"},
        {"teal", "Pale to teal",
         {{0.89, 0.96, 0.94}, {0.68, 0.87, 0.83}, {0.40, 0.73, 0.69}, {0.15, 0.55, 0.52}, {0.00, 0.34, 0.33}},
         false, yellow, {0.85, 0.25, 0.20}, "yellow", "red"},
    };
    return maps;
}

const ColorMap *colorMap(const QString &key)
{
    for (const ColorMap &m : colorMaps())
        if (key == QLatin1String(m.key))
            return &m;
    return nullptr;
}

void fillColors(vtkDiscretizableColorTransferFunction *to, const ColorMap &map, double lo, double hi, bool zeroNeutral)
{
    const auto spread = [&](vtkColorTransferFunction *f, double from, double upTo) {
        map.diverging ? f->SetColorSpaceToDiverging() : f->SetColorSpaceToLab();
        const size_t last = map.colors.size() - 1;
        for (size_t i = 0; i <= last; ++i) {
            const Rgb &c = map.colors[i];
            f->AddRGBPoint(i == last ? upTo : from + (upTo - from) * double(i) / double(last), c[0], c[1], c[2]);
        }
    };
    to->RemoveAllPoints();
    if (!zeroNeutral || !map.diverging || lo > 0 || hi < 0) {
        spread(to, lo, hi);
        return;
    }
    // The ends stay the range's; the colors are those of a range as far either
    // side of zero as the further end.
    const double most = std::max(-lo, hi);
    vtkNew<vtkColorTransferFunction> whole;
    spread(whole, -most, most);
    to->SetColorSpaceToRGB();
    const auto at = [&](double v) {
        double c[3];
        whole->GetColor(v, c);
        to->AddRGBPoint(v, c[0], c[1], c[2]);
    };
    constexpr int steps = 64;
    for (int i = 0; i < steps; ++i)
        at(lo + (hi - lo) * i / steps);
    at(hi);
    if (lo < 0 && hi > 0)
        at(0);
}

QPixmap colorStrip(const ColorMap &map, const QSize &size)
{
    vtkNew<vtkDiscretizableColorTransferFunction> f;
    fillColors(f, map, 0, 1, false);
    QImage strip(size, QImage::Format_RGB32);
    for (int x = 0; x < size.width(); ++x) {
        double c[3];
        f->GetColor(double(x) / std::max(1, size.width() - 1), c);
        for (int y = 0; y < size.height(); ++y)
            strip.setPixelColor(x, y, QColor::fromRgbF(float(c[0]), float(c[1]), float(c[2])));
    }
    return QPixmap::fromImage(strip);
}

} // namespace gf::gui
