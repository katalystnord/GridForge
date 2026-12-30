#pragma once

// The colors a field is drawn in: a few color maps, and which of them each
// physical property starts with (docs/pictures-and-animations.md, "Color
// maps"), so that a temperature is told from a stress at a glance. The user
// may give a property another; the window remembers it.
//
// Each map has colors of its own for what lies above and below its range,
// none of them the map's.

#include <QPixmap>
#include <QString>

#include <array>
#include <vector>

class vtkDiscretizableColorTransferFunction;

namespace gf::gui {

using Rgb = std::array<double, 3>;

struct ColorMap {
    const char *key;    // as a kept picture names it
    const char *name;   // as the window does
    std::vector<Rgb> colors;  // evenly spaced from its low end to its high
    bool diverging;     // two colors either side of a neutral middle
    Rgb above, below;   // beyond the range
    const char *aboveName, *belowName;
};

// All there are, the default first.
const std::vector<ColorMap> &colorMaps();
// The one by that key; null when there is none.
const ColorMap *colorMap(const QString &key);

// The map a field starts with, by what it measures; the default where that is
// not known: nothing is guessed from a name.
QString usualColorMap(const QString &field);

// Whether a field's values have a sign that means something (a pressure, a
// sound), so that a map with a neutral middle has it at zero.
bool signedField(const QString &field);

// The map over lo to hi. `zeroNeutral`: its middle at zero and both sides
// spread alike, so a color as strong is a value as large; only for a diverging
// map over a range that holds zero.
void fillColors(vtkDiscretizableColorTransferFunction *to, const ColorMap &map, double lo, double hi, bool zeroNeutral);

// A strip of its colors, low end left, for a button or a menu.
QPixmap colorStrip(const ColorMap &map, const QSize &size);

} // namespace gf::gui
