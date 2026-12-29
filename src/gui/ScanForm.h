#pragma once

// What to take from a scan of a part's inside (study spec 4.3, "From a scan"), chosen from what its file holds:
//
//   It is     2.04 x 0.10 x 0.06, in 132342 voxels or cells
//   In        [choose: mm, m, um]     the file does not say, and nothing is chosen for you
//   Grain     [grain]                 directions, for a material stiffer one way
//   Across    [rings]
//   Density   [density] 0.3 to 0.6
//   In        [choose: kg/m3, g/cm3, t/mm3]
//   Stiffness goes with it to the power [ ]
//   Held above [ ] kg/m3
//   [Use it] [Cancel]

#include "core/Scan.h"
#include "core/Setup.h"

#include <QWidget>

#include <optional>

class QComboBox;
class QLineEdit;

namespace gf::gui {

class ScanForm : public QWidget
{
    Q_OBJECT
public:
    // `ways`: its material is stiffer one way than another. `part`: the size of the model, in `length`.
    ScanForm(const core::ScanFile &file, bool ways, const std::array<double, 3> &part, const QString &length,
             const std::optional<core::ByDensity> &by, core::Units units, QWidget *parent = nullptr);
    // As chosen, without its file; none, with *problem, while something is missing.
    std::optional<core::Scan> scan(QString *problem) const;
    std::optional<core::ByDensity> byDensity(QString *problem) const;

signals:
    void applyClicked();
    void cancelClicked();

private:
    core::Units m_units;
    std::optional<double> m_least;
    QComboBox *m_length = nullptr, *m_along = nullptr, *m_across = nullptr, *m_density = nullptr, *m_densityUnit = nullptr;
    QLineEdit *m_power = nullptr, *m_most = nullptr;
};

} // namespace gf::gui
