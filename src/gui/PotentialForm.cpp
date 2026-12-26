#include "gui/PotentialForm.h"
#include "gui/MeasuredForm.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

#include <cmath>

namespace gf::gui {

PotentialForm::PotentialForm(bool editing, double volts, QWidget *parent) : QWidget(parent)
{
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
        m_value->setText(QString::number(volts, 'g', 12));
    h->addWidget(m_value);
    h->addWidget(new QLabel(QStringLiteral("V"), line));
    h->addStretch();
    form->addRow(tr("Potential"), line);
    auto *note = new QLabel(tr("What a conductor's surface is held at; 0 is ground. The field runs between faces at "
                               "different potentials. Every face given none has no charge on it, as a plane of symmetry."),
                            this);
    note->setWordWrap(true);
    form->addRow(note);
    auto *buttons = new QWidget(this);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *apply = new QPushButton(tr("Apply"), buttons);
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
    bool ok = false;
    const double volts = m_value->text().trimmed().toDouble(&ok);
    if (!ok || !std::isfinite(volts)) {
        if (problem)
            *problem = m_value->text().trimmed().isEmpty() ? tr("give the potential, in volts; 0 is ground") : tr("the potential is not a number");
        return {};
    }
    if (problem)
        problem->clear();
    return {{"group", group}, {"potential", volts}};
}

void PotentialForm::takeFrom(const PotentialForm &other)
{
    m_value->setText(other.m_value->text());
    m_value->setModified(other.m_value->isModified());
}

bool PotentialForm::pending() const { return m_value->isModified(); }

} // namespace gf::gui
