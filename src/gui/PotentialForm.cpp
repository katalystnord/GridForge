#include "gui/PotentialForm.h"
#include "gui/MeasuredForm.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

#include <cmath>

namespace gf::gui {

PotentialForm::PotentialForm(bool editing, const QJsonObject &entry, Of of, QWidget *parent) : QWidget(parent), m_of(of)
{
    const bool current = of == Of::Current, electrode = of == Of::Electrode || of == Of::RingingElectrode;
    setObjectName(QStringLiteral("potentialForm"));
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    auto *line = new QWidget(this);
    auto *h = new QHBoxLayout(line);
    h->setContentsMargins(0, 0, 0, 0);
    m_value = new QLineEdit(line);
    m_value->setObjectName(QStringLiteral("potentialValue"));
    m_value->setMaximumWidth(110);
    if (editing)
        m_value->setText(QString::number(entry[entry.contains("current") ? "current" : "potential"].toDouble(), 'g', 12));
    h->addWidget(m_value);
    auto *unit = new QLabel(QStringLiteral("V"), line);
    h->addWidget(unit);
    h->addStretch();
    if (current) {
        m_what = new QComboBox(this);
        m_what->setObjectName(QStringLiteral("potentialWhat"));
        m_what->addItem(tr("Potential"), QStringLiteral("potential"));
        m_what->addItem(tr("Current into the part"), QStringLiteral("current"));
        connect(m_what, &QComboBox::currentIndexChanged, this, [this, unit] { unit->setText(amps() ? QStringLiteral("A") : QStringLiteral("V")); });
        m_what->setCurrentIndex(entry.contains("current") ? 1 : 0);
        form->addRow(tr("Given"), m_what);
        form->addRow(tr("Value"), line);
    } else if (electrode) {
        const bool rings = of == Of::RingingElectrode;
        m_what = new QComboBox(this);
        m_what->setObjectName(QStringLiteral("potentialWhat"));
        m_what->addItem(rings ? tr("Joined to the others, 0 V") : tr("At a voltage"), QStringLiteral("potential"));
        m_what->addItem(tr("Unconnected"), QStringLiteral("unconnected"));
        m_what->setCurrentIndex(entry["unconnected"].toBool() ? 1 : 0);
        form->addRow(tr("Electrode"), m_what);
        form->addRow(tr("Voltage"), line);
        auto shown = [form, line, rings, this] { form->setRowVisible(line, !rings && !loose()); };
        connect(m_what, &QComboBox::currentIndexChanged, this, shown);
        connect(m_what, &QComboBox::activated, this, [this] { m_value->setModified(true); });
        shown();
    } else
        form->addRow(tr("Potential"), line);
    auto *note = new QLabel(electrode ? tr("Metal on these faces of the ceramic. Unconnected, it is joined to nothing: it holds no charge, and its voltage "
                                           "settles itself. A face of the ceramic that is no electrode has no charge.")
                            : current ? tr("What these faces are held at, 0 V for ground, or the current that enters by them, below 0 where it leaves; "
                                         "their potential then settles itself. Every face given nothing is insulated.")
                                    : tr("What a conductor's surface is held at; 0 is ground. The field runs between faces at "
                               "different potentials. Every face given none has no charge on it, as a plane of symmetry."),
                            this);
    note->setWordWrap(true);
    form->addRow(note);
    auto *buttons = new QWidget(this);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *apply = new QPushButton(electrode && !editing ? tr("Make it an electrode") : tr("Apply"), buttons);
    apply->setObjectName(QStringLiteral("applyPotential"));
    row->addWidget(apply);
    connect(apply, &QPushButton::clicked, this, &PotentialForm::applyClicked);
    if (editing) {
        auto *remove = new QPushButton(tr("Delete"), buttons);
        remove->setObjectName(QStringLiteral("removePotential"));
        row->addWidget(remove);
        connect(remove, &QPushButton::clicked, this, &PotentialForm::removeClicked);
    }
    row->addStretch();
    form->addRow(buttons);
}

QJsonObject PotentialForm::entry(const QString &group, QString *problem) const
{
    if (loose())
        return {{"group", group}, {"unconnected", true}};
    if (m_of == Of::RingingElectrode)
        return {{"group", group}, {"potential", 0}};
    bool ok = false;
    const double value = m_value->text().trimmed().toDouble(&ok);
    if (amps() && (!ok || !std::isfinite(value) || value == 0)) {
        if (problem)
            *problem = tr("give the current, in amperes, other than 0");
        return {};
    }
    if (!ok || !std::isfinite(value)) {
        if (problem)
            *problem = m_value->text().trimmed().isEmpty() ? tr("give the potential, in volts; 0 is ground") : tr("the potential is not a number");
        return {};
    }
    if (problem)
        problem->clear();
    return {{"group", group}, {amps() ? "current" : "potential", value}};
}

bool PotentialForm::amps() const { return m_what && m_what->currentData().toString() == "current"; }

bool PotentialForm::loose() const { return m_what && m_what->currentData().toString() == "unconnected"; }

void PotentialForm::takeFrom(const PotentialForm &other)
{
    m_value->setText(other.m_value->text());
    m_value->setModified(other.m_value->isModified());
    if (m_what && other.m_what)
        m_what->setCurrentIndex(other.m_what->currentIndex());
}

bool PotentialForm::pending() const { return m_value->isModified(); }

} // namespace gf::gui
