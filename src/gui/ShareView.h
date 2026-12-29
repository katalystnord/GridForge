#pragma once

// How an inlet's value varies over time (study spec 4.10, "over time"): a
// table of times and shares, which takes pasted rows (Ctrl+V) as the plastic
// curve's does, and its curve beneath it, as PrePoMax plots a table.

#include "core/Setup.h"

#include <QWidget>

class QPushButton;
class QTableWidget;

namespace gf::gui {

class ShareView : public QWidget
{
    Q_OBJECT
public:
    explicit ShareView(QWidget *parent = nullptr);
    // A table of the values themselves, in `unit`, rather than of shares.
    // Against time in s, temperature in degrees C, or density in `densityUnit`.
    enum class Against { Time, Temperature, Density };
    void setValues(const QString &what, const QString &unit, Against against = Against::Time, const QString &densityUnit = {});
    // Shares against frequency in Hz (4.12).
    void setByFrequency();
    // A spectrum in g2/Hz against frequency (4.12).
    void setSpectrum();
    void setPoints(const std::vector<std::array<double, 2>> &points);
    // The rows with anything in them; empty, with *problem, if one is not a
    // pair of numbers.
    std::vector<std::array<double, 2>> points(QString *problem) const;

signals:
    void changed();  // by hand
    void pasteRefused(const QString &why);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void paste();
    QTableWidget *m_table = nullptr;
    QString m_along;  // the curve's two axes
    QString m_up;
    QString m_wants;  // what a row is
    QWidget *m_plot = nullptr;
};

} // namespace gf::gui
