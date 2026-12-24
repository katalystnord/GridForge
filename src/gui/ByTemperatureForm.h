#pragma once

// A material's values against temperature (study spec 4.3), beneath its
// Properties: one value chosen, its table typed or pasted in degrees C with its
// curve beneath, as Ansys's and PrePoMax's tables are. It edits the study
// itself and says what it did (edited) or why not (problem).

#include "core/Setup.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;

namespace gf::gui {

class ShareView;

class ByTemperatureForm : public QWidget
{
    Q_OBJECT
public:
    // `keys`: the values offered, by their names in the study.
    ByTemperatureForm(const QString &folder, const core::Material &material, const QStringList &keys, core::Units units,
                      QWidget *parent = nullptr);

signals:
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);

private:
    void show(int index);
    void write(bool table);

    QString m_folder;
    core::Material m_material;
    core::Units m_units;
    QComboBox *m_which = nullptr;
    ShareView *m_table = nullptr;
    QLabel *m_note = nullptr;
    QWidget *m_buttons = nullptr;
    QPushButton *m_one = nullptr;
};

} // namespace gf::gui
