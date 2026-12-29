#include "gui/OrientationForm.h"
#include "gui/MeasuredForm.h"

#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>

namespace gf::gui {

OrientationForm::OrientationForm(const std::optional<core::Orientation> &now, const QString &length, QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("orientationForm"));
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    auto field = [&](const char *name, const QString &text, const QString &hint) {
        auto *e = new QLineEdit(text, this);
        e->setObjectName(QLatin1String(name));
        e->setPlaceholderText(hint);
        return e;
    };
    m_x = field("materialX", now ? core::wayText(now->x) : QString(), tr("x"));
    m_x->setToolTip(tr("Which way the material's own X points in the model: an axis (x, -y) or three numbers. Empty: as the model's"));
    form->addRow(tr("Its X along"), m_x);
    m_how = new QComboBox(this);
    m_how->setObjectName(QStringLiteral("materialYHow"));
    m_how->addItem(tr("along a direction"));
    m_how->addItem(tr("out from a line"));
    m_how->setToolTip(tr("Its Y the same way everywhere, or straight out from a line along its X, as in a wound tube"));
    m_how->setCurrentIndex(now && now->center ? 1 : 0);
    form->addRow(tr("Its Y"), m_how);
    m_y = field("materialY", now && !now->center ? core::wayText(now->y) : QString(), tr("y"));
    m_y->setToolTip(tr("Which way its own Y points; it is made square to X. Empty: as the model's, or as near as X leaves it"));
    form->addRow(tr("Its Y along"), m_y);
    m_line = field("materialLine", now && now->center ? QString("%1, %2, %3").arg((*now->center)[0], 0, 'g', 10).arg((*now->center)[1], 0, 'g', 10).arg((*now->center)[2], 0, 'g', 10) : QString(),
                   tr("0, 0, 0"));
    m_line->setToolTip(tr("A point on that line, in %1; it need not be in the part").arg(length));
    form->addRow(tr("Line through, %1").arg(length), m_line);
    auto shown = [this, form] {
        form->setRowVisible(m_y, m_how->currentIndex() == 0);
        form->setRowVisible(m_line, m_how->currentIndex() == 1);
    };
    connect(m_how, &QComboBox::currentIndexChanged, this, shown);
    shown();
    auto *apply = new QPushButton(tr("Turn it so"), this);
    apply->setObjectName(QStringLiteral("applyOrientation"));
    form->addRow(QString(), apply);
    connect(apply, &QPushButton::clicked, this, &OrientationForm::applyClicked);
}

bool OrientationForm::orientation(std::optional<core::Orientation> *out, QString *problem) const
{
    out->reset();
    const bool line = m_how->currentIndex() == 1;
    const QString x = m_x->text().trimmed(), y = m_y->text().trimmed(), through = m_line->text().trimmed();
    if (!x.isEmpty()) {
        const auto way = core::parseWay(x);
        if (!way) {
            *problem = tr("its X takes an axis (x, -y) or three numbers, not all 0");
            return false;
        }
        *out = core::turnedX(*out, *way);
    }
    if (line) {
        const auto point = through.isEmpty() ? std::optional(std::array<double, 3>{}) : core::parseThree(through);
        if (!point) {
            *problem = tr("the line takes three numbers: a point on it");
            return false;
        }
        *out = out->value_or(core::Orientation{});
        (*out)->center = *point;
    } else if (!y.isEmpty()) {
        const auto way = core::parseWay(y);
        if (!way) {
            *problem = tr("its Y takes an axis (x, -y) or three numbers, not all 0");
            return false;
        }
        if (*out && !core::orientationAxes({(*out)->x, *way, {}}, {})) {
            *problem = tr("its Y points the same way as its X");
            return false;
        }
        *out = core::turnedY(*out, *way);
    }
    return true;
}

} // namespace gf::gui
