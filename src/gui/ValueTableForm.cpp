#include "gui/ValueTableForm.h"

#include "core/MaterialChoice.h"
#include "core/StudyEdit.h"
#include "gui/ShareView.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace gf::gui {

ValueTableForm::ValueTableForm(const QString &folder, const core::Material &material, const QStringList &keys,
                                     core::Units units, bool density, QWidget *parent)
    : QWidget(parent), m_folder(folder), m_material(material), m_units(units), m_density(density)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 6, 0, 0);
    m_which = new QComboBox(this);
    m_which->setObjectName(density ? QStringLiteral("byDensity") : QStringLiteral("byTemperature"));
    m_which->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_which->setMinimumContentsLength(10);
    m_which->addItem(density ? tr("A stiffness by density...") : tr("A value by temperature..."));
    int first = 0;
    for (const QString &key : keys) {
        const bool has = (density ? material.byDensity : material.byTemperature).count(key) > 0;
        m_which->addItem(has ? tr("%1, by a table").arg(core::valueLabel(key)) : core::valueLabel(key), key);
        if (has && first == 0)
            first = m_which->count() - 1;
    }
    layout->addWidget(m_which);
    m_table = new ShareView(this);
    layout->addWidget(m_table);
    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    layout->addWidget(m_note);
    m_buttons = new QWidget(this);
    auto *row = new QHBoxLayout(m_buttons);
    row->setContentsMargins(0, 0, 0, 0);
    auto *apply = new QPushButton(tr("Apply the table"), m_buttons);
    apply->setObjectName(density ? QStringLiteral("applyByDensity") : QStringLiteral("applyByTemperature"));
    m_one = new QPushButton(tr("One value again"), m_buttons);
    m_one->setObjectName(density ? QStringLiteral("noDensityTable") : QStringLiteral("oneValueAgain"));
    m_one->setToolTip(density ? tr("The material's own value, at every density") : tr("The table's value at 20 degrees C, for every temperature"));
    row->addWidget(apply);
    row->addWidget(m_one);
    row->addStretch(1);
    layout->addWidget(m_buttons);
    connect(m_which, &QComboBox::currentIndexChanged, this, &ValueTableForm::show);
    connect(m_table, &ShareView::pasteRefused, this, [this](const QString &why) { emit problem(tr("Cannot paste: %1").arg(why)); });
    connect(apply, &QPushButton::clicked, this, [this] { write(true); });
    connect(m_one, &QPushButton::clicked, this, [this] { write(false); });
    m_which->setCurrentIndex(first);
    show(first);
}

void ValueTableForm::show(int index)
{
    const QString key = m_which->itemData(index).toString();
    for (QWidget *w : {static_cast<QWidget *>(m_table), m_buttons})
        w->setVisible(!key.isEmpty());
    const bool expansion = key == "ThermalExpansionCoefficient";
    m_note->setVisible(expansion);
    if (key.isEmpty())
        return;
    if (expansion)
        m_note->setText(tr("The mean from 20 %1 to each temperature, as data sheets give it.").arg(QString::fromUtf8("\u00b0C")));
    m_table->setValues(core::valueLabel(key), core::valueUnit(key, m_units), m_density ? ShareView::Against::Density : ShareView::Against::Temperature,
                       core::valueUnit("Density", m_units));
    std::vector<std::array<double, 2>> rows;
    if (m_density) {
        if (const auto table = m_material.byDensity.find(key); table != m_material.byDensity.end())
            rows = table->second;
    } else if (const auto table = m_material.byTemperature.find(key); table != m_material.byTemperature.end()) {
        for (const auto &[kelvin, value] : table->second)
            rows.push_back({core::toCelsius(kelvin), value});
    } else if (const auto one = m_material.values.find(key); one != m_material.values.end()) {
        rows = {{20, one->second}, {500, one->second}};  // from what stands there
    }
    m_table->setPoints(rows);
    m_one->setVisible((m_density ? m_material.byDensity : m_material.byTemperature).count(key) > 0);
}

void ValueTableForm::write(bool table)
{
    const QString key = m_which->currentData().toString();
    QString why;
    const std::vector<std::array<double, 2>> rows = table ? m_table->points(&why) : std::vector<std::array<double, 2>>{};
    if (table && why.isEmpty() && rows.size() < 2)
        why = tr("the table needs two rows or more");
    if (!why.isEmpty() || !(m_density ? core::setValueByDensity(m_folder, m_material.name, key, rows, &why) : core::setValueByTemperature(m_folder, m_material.name, key, rows, &why))) {
        emit problem(tr("Cannot change %1: %2").arg(core::valueLabel(key).toLower(), why));
        return;
    }
    if (m_density) {
        emit edited(table ? tr("%1 of %2 by a table of %3 densities").arg(core::valueLabel(key), m_material.name).arg(rows.size())
                          : tr("%1 of %2: its own value again, at every density").arg(core::valueLabel(key), m_material.name),
                    "material:" + m_material.name);
        return;
    }
    emit edited(table ? tr("%1 of %2 by a table of %3 temperatures").arg(core::valueLabel(key), m_material.name).arg(rows.size())
                      : tr("%1 of %2: one value again, the table's at 20 degrees C").arg(core::valueLabel(key), m_material.name),
                "material:" + m_material.name);
}

} // namespace gf::gui
