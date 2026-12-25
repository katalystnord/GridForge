#pragma once

// A spin in Properties: which solids turn, how fast, and the axis by its
// direction and a point on it (study spec 4.6). It is on no face, so it has a
// form apart from LoadForm's, as gravity has.

#include <QJsonObject>
#include <QStringList>
#include <QWidget>

class QComboBox;
class QLineEdit;

namespace gf::gui {

class SpinForm : public QWidget
{
    Q_OBJECT
public:
    // `solids`: the groups of solids it may be given on.
    SpinForm(const QJsonObject &entry, const QStringList &solids, const QString &length, QWidget *parent = nullptr);

signals:
    void applied(const QJsonObject &entry);
    void refused(const QString &why);
    void removeClicked();

private:
    void apply();
    QJsonObject m_entry;
    QComboBox *m_on = nullptr;
    QLineEdit *m_rpm = nullptr;
    QLineEdit *m_axis[3] = {}, *m_at[3] = {};
};

} // namespace gf::gui
