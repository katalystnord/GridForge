#include "gui/SwellingForm.h"

#include "core/StudyEdit.h"

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace gf::gui {

namespace {
constexpr double kZeroCelsius = 273.15;
}

SwellingForm::SwellingForm(const QString &folder, const core::Material &material, bool byFebio, QWidget *parent)
    : QWidget(parent), m_folder(folder), m_material(material.name), m_byFebio(byFebio)
{
    setObjectName(QStringLiteral("swellingForm"));
    auto *form = new QFormLayout(this);
    form->setContentsMargins(0, 6, 0, 0);
    auto *title = new QLabel(tr("Swelling in water"), this);
    title->setToolTip(tr("Charge fixed in the material draws water in from a salt bath until its own stiffness holds against it"));
    form->addRow(title);
    const auto &now = material.swelling;
    auto field = [&](const char *name, const QString &label, std::optional<double> value, const QString &tip) {
        auto *e = new QLineEdit(value ? QString::number(*value, 'g', 10) : QString(), this);
        e->setObjectName(name);
        e->setToolTip(tip);
        e->setMinimumWidth(50);
        form->addRow(label, e);
        connect(e, &QLineEdit::returnPressed, this, &SwellingForm::write);
        return e;
    };
    using Value = std::optional<double>;
    m_charge = field("swelling:charge", tr("Fixed charge (mol/m³)"), now ? Value(now->charge) : Value(),
                     tr("Charge held by the material, per volume of the water in it before it swells. Empty: it does not swell"));
    m_water = field("swelling:water", tr("Water (share)"), now ? Value(now->water) : Value(), tr("The share of its volume that is water before it swells, between 0 and 1"));
    m_bath = field("swelling:bath", tr("Salt in the bath (mol/m³)"), now ? Value(now->bath) : Value(), tr("All dissolved ions around it, both signs: 300 for the body's salt water"));
    m_temperature = field("swelling:temperature", tr("Temperature (°C)"), Value((now ? now->temperature : core::kRoomTemperature) - kZeroCelsius), tr("Of the bath and the material"));
    m_law = new QComboBox(this);
    m_law->setObjectName(QStringLiteral("swelling:law"));
    m_law->addItem(tr("linear (St. Venant-Kirchhoff)"));
    m_law->addItem(tr("neo-Hookean"));
    m_law->setCurrentIndex(material.neoHookean ? 1 : 0);
    m_law->setToolTip(tr("How the solid answers large strains. The two agree where strains are small; neo-Hookean holds up in strong compression"));
    m_law->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_law->setMinimumContentsLength(6);
    form->addRow(tr("The solid"), m_law);
    auto *apply = new QPushButton(tr("Apply the swelling"), this);
    apply->setObjectName(QStringLiteral("applySwelling"));
    form->addRow(apply);
    connect(apply, &QPushButton::clicked, this, &SwellingForm::write);
}

void SwellingForm::write()
{
    std::optional<core::Swelling> swelling;
    if (!m_charge->text().trimmed().isEmpty()) {
        double v[4];
        const QLineEdit *fields[4] = {m_charge, m_water, m_bath, m_temperature};
        for (int k = 0; k < 4; ++k) {
            bool ok = false;
            v[k] = fields[k]->text().trimmed().toDouble(&ok);
            if (!ok) {
                emit problem(fields[k]->text().trimmed().isEmpty() ? tr("Cannot swell: the charge, the water, the bath and the temperature are needed together")
                                                                 : tr("Cannot take %1: a number goes there").arg(fields[k]->text()));
                return;
            }
        }
        swelling = core::Swelling{v[0], v[1], v[2], v[3] + kZeroCelsius};
    }
    const bool neo = m_law->currentIndex() == 1;
    QString why;
    if (!core::setSwelling(m_folder, m_material, swelling, neo, &why)) {
        emit problem(tr("Cannot set the swelling: %1").arg(why));
        return;
    }
    QString said = swelling ? tr("%1 swells at the next solve").arg(m_material) : tr("%1 does not swell").arg(m_material);
    if ((swelling || neo) && !m_byFebio)
        said += tr(". FEBio solves it: Study, Solve With");
    emit edited(said, "material:" + m_material);
}

} // namespace gf::gui
