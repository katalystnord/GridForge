#pragma once

// What to take from a file of values place by place (study spec 4.3), chosen from what it holds:
//
//   Size        2.04 x 0.10 x 0.06 in its own lengths; the model is ...
//   Lengths in  [choose: mm, m, um]     the file does not say, and nothing is chosen for you
//   Density     [not from the file]     each of these three may be taken alone
//   Its X       [not from the file]
//   Its Y       [not from the file]
//   [Use it] [Cancel]

#include "core/Mapped.h"

#include <QWidget>

#include <optional>

class QComboBox;

namespace gf::gui {

class MappedForm : public QWidget
{
    Q_OBJECT
public:
    // `part`: the size of the model, in `length`.
    MappedForm(const core::MappedFile &file, const std::array<double, 3> &part, const QString &length, QWidget *parent = nullptr);
    // As chosen, without its file; none, with *problem, while something is missing.
    std::optional<core::Mapped> chosen(QString *problem) const;

signals:
    void applyClicked();
    void cancelClicked();

private:
    QComboBox *m_length = nullptr, *m_x = nullptr, *m_y = nullptr, *m_density = nullptr, *m_densityUnit = nullptr;
};

} // namespace gf::gui
