#pragma once

// How a part's material is turned (study spec 4.3), typed: which way its own X points in the model, and its Y,
// or a point on the line its Y points straight out from. What is left empty is as the model's own. Shown only
// for a material that has values by direction; a face picked gives the same (MainWindow::showAxesOfFace).

#include "core/Orientation.h"

#include <QWidget>

#include <optional>

class QComboBox;
class QLineEdit;

namespace gf::gui {

class OrientationForm : public QWidget
{
    Q_OBJECT
public:
    // `now`: as the study says; none where it does not. `length`: the study's lengths.
    OrientationForm(const std::optional<core::Orientation> &now, const QString &length, QWidget *parent = nullptr);
    // As typed, in *out: none where all is left empty. False, with *problem, for what says nothing.
    bool orientation(std::optional<core::Orientation> *out, QString *problem) const;

signals:
    void applyClicked();

private:
    QLineEdit *m_x = nullptr, *m_y = nullptr, *m_line = nullptr;
    QComboBox *m_how = nullptr;
};

} // namespace gf::gui
