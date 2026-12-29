#pragma once

// Which way a material that is stiffer one way than another lies in one group of
// solids (study spec 4.3, "directions"), typed:
//
//   Along    x                 its own X: the grain
//   Across   y                 its own Y, made square to it
//   or, for a log:
//   Pith at  0, 0, 0           a point on the line its rings go round
//   [Lay it so]
//
// A direction is an axis (x, -y) or three numbers. A face picked in the view says it too
// (MainWindow::showGrainOfFace).

#include "core/Grain.h"

#include <QWidget>

#include <optional>

class QComboBox;
class QLineEdit;

namespace gf::gui {

class GrainForm : public QWidget
{
    Q_OBJECT
public:
    GrainForm(const std::optional<core::Grain> &now, const QString &length, QWidget *parent = nullptr);
    // As typed; none, with *problem, if it says no direction.
    std::optional<core::Grain> grain(QString *problem) const;

signals:
    void applyClicked();

private:
    QLineEdit *m_along = nullptr, *m_across = nullptr, *m_pith = nullptr;
    QComboBox *m_how = nullptr;
};

} // namespace gf::gui
