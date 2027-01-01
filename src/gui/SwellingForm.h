#pragma once

// A material that takes up water (study spec 4.3, "Swelling"), typed: the charge it holds, its water and the bath
// around it. Shown in a material's Properties once asked for, or where it has some.

#include "core/Setup.h"

#include <QWidget>

class QComboBox;
class QLineEdit;

namespace gf::gui {

class SwellingForm : public QWidget
{
    Q_OBJECT
public:
    SwellingForm(const QString &folder, const core::Material &material, bool byFebio, QWidget *parent = nullptr);

signals:
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);

private:
    void write();

    QString m_folder, m_material;
    bool m_byFebio = false;
    QLineEdit *m_charge, *m_water, *m_bath, *m_temperature;
    QComboBox *m_law;
};

} // namespace gf::gui
