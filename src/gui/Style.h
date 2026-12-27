#pragma once

// GridForge's look on top of Qt's Fusion style (David, 2026-11-17): Fusion
// draws everything, as ParaView's; this proxy adds GridForge's ember line
// under the selected tab of every tab bar (layout tabs, dock tabs). No
// style sheets.

#include <QColor>
#include <QProxyStyle>

class QApplication;

namespace gf::gui {

// GridForge's accent.
inline const QColor ember{226, 92, 29};
// What is selected or chosen: ember at about a fifth over white, read
// with dark text (David, 2026-12-12: soften the selection). Full ember is
// kept for the line under the selected tab and Apply.
inline const QColor emberTint{249, 220, 205};

// The view's ground, lighter towards the top; a shade lighter than first
// (David, 2026-11-18; was 0.105 to 0.305).
inline constexpr double graphiteBottom[3] = {0.180, 0.188, 0.200};
inline constexpr double graphiteTop[3] = {0.400, 0.412, 0.431};

class Style : public QProxyStyle
{
public:
    Style();
    using QProxyStyle::polish;
    // Every label is plain text unless it says otherwise. Qt guesses, and a
    // name from a study or a model ("<img src=...>") was drawn as HTML
    // (review 2026-12-26).
    void polish(QWidget *widget) override;
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
                     const QWidget *widget = nullptr) const override;
};

// Puts the style on the application (call once, after QApplication).
void applyStyle(QApplication &app);

} // namespace gf::gui
