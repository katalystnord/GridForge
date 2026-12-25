#pragma once

// A gravity load in Properties: the acceleration by its three components, and
// in a response over time how much of it there is at each time (study spec 4.6,
// 4.13). It is on no face, so it has a form apart from LoadForm's.

#include <QJsonObject>
#include <QWidget>

#include <array>
#include <optional>

class QCheckBox;
class QComboBox;
class QLineEdit;

namespace gf::gui {

class ShareView;

class GravityForm : public QWidget
{
    Q_OBJECT
public:
    // `shaken`: it is what the part stands on that is accelerated. `shares`: its
    // step is a response over time, where it may come and go. `range`: a frequency
    // response's, Hz, where it may change with the frequency and come behind the others.
    GravityForm(const QJsonObject &entry, const QString &unit, bool shaken, bool shares, std::optional<std::array<double, 2>> range, QWidget *parent = nullptr);

signals:
    void applied(const QJsonObject &entry);
    void refused(const QString &why);
    void removeClicked();

private:
    void apply();
    QJsonObject m_entry;
    QString m_over;  // the key its table is under
    QLineEdit *m_component[3] = {};
    QLineEdit *m_lag = nullptr;     // null where nothing is in step with it
    QComboBox *m_varies = nullptr;  // null where it does not change
    ShareView *m_table = nullptr;
    QCheckBox *m_repeats = nullptr;
};

} // namespace gf::gui
