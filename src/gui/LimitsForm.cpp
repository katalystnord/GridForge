#include "gui/LimitsForm.h"

#include "core/MaterialChoice.h"
#include "core/StudyEdit.h"

#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace gf::gui {

LimitsForm::LimitsForm(const QString &folder, const core::Material &material, core::Units units, QWidget *parent)
    : QWidget(parent), m_folder(folder), m_material(material.name)
{
    setObjectName(QStringLiteral("limitsForm"));
    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(0, 6, 0, 0);
    auto *title = new QLabel(tr("What it takes, %1").arg(core::valueUnit("YoungsModulus", units)), this);
    title->setToolTip(tr("Along the material's own X, Y and Z. What is left empty is not looked at"));
    title->setWordWrap(true);
    grid->addWidget(title, 0, 0, 1, 3);
    auto field = [&](const QString &key, const QString &tip, int row, int column) {
        const auto now = material.limits.find(key);
        auto *e = new QLineEdit(now == material.limits.end() ? QString() : QString::number(now->second, 'g', 10), this);
        e->setObjectName("limit:" + key);
        e->setToolTip(tip);
        e->setMinimumWidth(50);
        grid->addWidget(e, row, column);
        m_fields[key] = e;
        connect(e, &QLineEdit::returnPressed, this, &LimitsForm::write);
    };
    grid->addWidget(new QLabel(tr("pulled"), this), 1, 1);
    grid->addWidget(new QLabel(tr("pressed"), this), 1, 2);
    int row = 2;
    for (const QString &way : {QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")}) {
        grid->addWidget(new QLabel(tr("along %1").arg(way), this), row, 0);
        field(core::limitKey(way, false), tr("The most it takes pulled along its %1").arg(way), row, 1);
        field(core::limitKey(way, true), tr("The most it takes pressed along its %1, without a sign").arg(way), row, 2);
        ++row;
    }
    for (const QString &way : {QStringLiteral("XY"), QStringLiteral("XZ"), QStringLiteral("YZ")}) {
        grid->addWidget(new QLabel(tr("shear %1").arg(way), this), row, 0);
        field(core::limitKey(way, false), tr("The most shear it takes between its %1 and %2, either way").arg(way[0]).arg(way[1]), row, 1);
        ++row;
    }
    auto *apply = new QPushButton(tr("Apply the limits"), this);
    apply->setObjectName(QStringLiteral("applyLimits"));
    grid->addWidget(apply, row, 0, 1, 3, Qt::AlignLeft);
    connect(apply, &QPushButton::clicked, this, &LimitsForm::write);
}

void LimitsForm::write()
{
    std::map<QString, double> limits;
    for (const auto &[key, field] : m_fields) {
        const QString text = field->text().trimmed();
        if (text.isEmpty())
            continue;
        bool ok = false;
        limits[key] = text.toDouble(&ok);
        if (!ok || !(limits[key] > 0)) {
            emit problem(tr("Cannot take %1 as a limit: it takes a stress above 0").arg(text));
            return;
        }
    }
    QString why;
    if (!core::setLimits(m_folder, m_material, limits, &why)) {
        emit problem(tr("Cannot set the limits: %1").arg(why));
        return;
    }
    emit edited(limits.empty()       ? tr("%1 has no limits").arg(m_material)
                : limits.size() == 1 ? tr("%1 is held against its limit at the next solve").arg(m_material)
                                     : tr("%1 is held against its %2 limits at the next solve").arg(m_material).arg(limits.size()),
                "material:" + m_material);
}

} // namespace gf::gui
