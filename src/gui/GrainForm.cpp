#include "gui/GrainForm.h"
#include "gui/MeasuredForm.h"

#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>

namespace gf::gui {

GrainForm::GrainForm(const std::optional<core::Grain> &now, const QString &length, QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("grainForm"));
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    auto field = [&](const char *name, const QString &text, const QString &hint) {
        auto *e = new QLineEdit(text, this);
        e->setObjectName(QLatin1String(name));
        e->setPlaceholderText(hint);
        return e;
    };
    m_along = field("grainAlong", now ? core::wayText(now->along) : QString(), tr("x, or 1, 0.5, 0"));
    m_along->setToolTip(tr("Which way the material's own X points in the part: along the grain of wood, along the fibers. An axis (x, -y) or three numbers"));
    form->addRow(tr("Along"), m_along);
    m_how = new QComboBox(this);
    m_how->setObjectName(QStringLiteral("grainHow"));
    m_how->addItem(tr("Straight"));
    m_how->addItem(tr("Rings round a pith"));
    m_how->setCurrentIndex(now && now->center ? 1 : 0);
    form->addRow(tr("Its rings"), m_how);
    m_across = field("grainAcross", now && !now->center ? core::wayText(now->across) : QString(), tr("y"));
    m_across->setToolTip(tr("Which way its own Y points: across the growth rings. It is made square to Along"));
    form->addRow(tr("Across"), m_across);
    m_pith = field("grainPith", now && now->center ? QString("%1, %2, %3").arg((*now->center)[0], 0, 'g', 10).arg((*now->center)[1], 0, 'g', 10).arg((*now->center)[2], 0, 'g', 10) : QString(),
                   tr("0, 0, 0"));
    m_pith->setToolTip(tr("A point on the line the rings go round, in %1; it need not be in the part").arg(length));
    form->addRow(tr("Pith at, %1").arg(length), m_pith);
    auto shown = [this, form] {
        form->setRowVisible(m_across, m_how->currentIndex() == 0);
        form->setRowVisible(m_pith, m_how->currentIndex() == 1);
    };
    connect(m_how, &QComboBox::currentIndexChanged, this, shown);
    shown();
    auto *apply = new QPushButton(tr("Lay it so"), this);
    apply->setObjectName(QStringLiteral("applyGrain"));
    form->addRow(QString(), apply);
    connect(apply, &QPushButton::clicked, this, &GrainForm::applyClicked);
}

std::optional<core::Grain> GrainForm::grain(QString *problem) const
{
    const auto along = core::parseWay(m_along->text());
    const bool rings = m_how->currentIndex() == 1;
    const auto other = rings ? core::parseThree(m_pith->text()) : core::parseWay(m_across->text());
    if (!along || !other) {
        *problem = !along ? tr("Along takes an axis (x, -y) or three numbers, not all 0")
                   : rings ? tr("the pith takes three numbers: a point on it")
                           : tr("Across takes an axis (x, -y) or three numbers, not all 0");
        return std::nullopt;
    }
    core::Grain g;
    g.along = *along;
    if (rings)
        g.center = *other;
    else
        g.across = *other;
    if (!rings && !core::grainAxes(g, {})) {
        *problem = tr("Across points the same way as Along; it goes across it");
        return std::nullopt;
    }
    return g;
}

} // namespace gf::gui
