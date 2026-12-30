#pragma once

// How much a material takes along its own X, Y and Z (study spec 4.3, "Limits"), typed: pulled, pressed and
// sheared, each if you like. Shown in a material's Properties once asked for, or where it has some.

#include "core/Setup.h"

#include <QWidget>

class QLineEdit;

namespace gf::gui {

class LimitsForm : public QWidget
{
    Q_OBJECT
public:
    LimitsForm(const QString &folder, const core::Material &material, core::Units units, QWidget *parent = nullptr);

signals:
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);

private:
    void write();

    QString m_folder, m_material;
    std::map<QString, QLineEdit *> m_fields;  // by core::limitKey
};

} // namespace gf::gui
