#include "gui/ContactForm.h"
#include "gui/MeasuredForm.h"

#include "core/StudyEdit.h"
#include "gui/Icon.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace gf::gui {

ContactForm::ContactForm(const Context &context, QWidget *parent)
    : QWidget(parent), m_context(context)
{
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    // Two groups of faces; ccx's contact between them.
    auto *dependent = new QComboBox(this);
    dependent->setObjectName(QStringLiteral("contactDependent"));
    dependent->addItems(context.faceGroups);
    auto *independent = new QComboBox(this);
    independent->setObjectName(QStringLiteral("contactIndependent"));
    independent->addItems(context.faceGroups);
    // As wide as the panel, not as the longest name or choice.
    for (QComboBox *box : {dependent, independent}) {
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(10);
    }
    if (context.faceGroups.size() > 1)
        independent->setCurrentIndex(1);
    form->addRow(tr("Faces"), dependent);
    form->addRow(tr("Against"), independent);
    // Face to face (penalty: a stiffness, friction, tied) or mortar (hard
    // without a stiffness): ccx takes one kind in a deck.
    auto *method = new QComboBox(this);
    method->setObjectName(QStringLiteral("contactMethod"));
    method->addItem(tr("Face to face"), QStringLiteral("face to face"));
    method->addItem(tr("Mortar"), QStringLiteral("mortar"));
    form->addRow(tr("Method"), method);
    auto *stiffness = new QLineEdit(context.proposedStiffness, this);
    stiffness->setObjectName(QStringLiteral("contactStiffness"));
    stiffness->setToolTip(tr("Contact pressure per length the faces go into each other; ccx advises 5 to 50 "
                             "times Young's modulus. Stiffer is closer to hard contact, and harder to solve."));
    form->addRow(tr("Stiffness (%1)").arg(context.perLength), stiffness);
    if (context.impact) {
        stiffness->clear();
        stiffness->setPlaceholderText(tr("as stiff as the parts are"));
        stiffness->setToolTip(tr("Blank: Young's modulus of the softer side over the size of an element there. Much stiffer overshoots "
                                 "the force and takes longer; much softer lets the faces into each other."));
    }
    auto *friction = new QLineEdit(this);
    friction->setObjectName(QStringLiteral("contactFriction"));
    friction->setPlaceholderText(tr("frictionless"));
    form->addRow(tr("Friction coefficient"), friction);
    // Tied: held together in tension too, and sideways by a stick slope
    // (ccx needs one for tied faces; friction means nothing to them).
    auto *tied = new QCheckBox(tr("Tied: held together"), this);
    tied->setToolTip(tr("The faces hold when pulled as well as pushed, and do not slide"));
    tied->setObjectName(QStringLiteral("contactTied"));
    form->addRow(QString(), tied);
    auto *stick = new QLineEdit(this);
    stick->setObjectName(QStringLiteral("contactStickSlope"));
    stick->setToolTip(tr("The shear stress per length the tied faces slip by; as stiff as the stiffness holds them "
                         "sideways as firmly as across"));
    form->addRow(tr("Stick slope (%1)").arg(context.perLength), stick);
    auto setRowVisible = [form](QWidget *field, bool on) {
        field->setVisible(on);
        if (QWidget *label = form->labelForField(field))
            label->setVisible(on);
    };
    setRowVisible(stick, false);
    connect(method, &QComboBox::currentIndexChanged, this, [=] {
        const bool mortar = method->currentData().toString() == "mortar";
        if (mortar) {
            tied->setChecked(false);
            friction->clear();
            stiffness->clear();
            stiffness->setPlaceholderText(tr("hard: none goes into the other"));
        } else {
            stiffness->setPlaceholderText({});
        }
        setRowVisible(friction, !mortar);
        tied->setVisible(!mortar);
    });
    connect(tied, &QCheckBox::toggled, this, [=](bool on) {
        setRowVisible(friction, !on);
        // An impact's are joined node by node: neither is asked for.
        setRowVisible(stick, on && !m_context.impact);
        if (m_context.impact)
            setRowVisible(stiffness, !on);
        if (on && !m_context.impact && stick->text().isEmpty())
            stick->setText(stiffness->text());
    });
    auto *conductance = new QLineEdit(this);
    conductance->setObjectName(QStringLiteral("contactConductance"));
    conductance->setPlaceholderText(context.hot ? tr("needed for heat") : tr("none"));
    conductance->setToolTip(tr("The heat that passes per area and per degree between the faces. Pressed together in air, "
                               "in mW/(mm^2 K): stainless steel 2 to 4, aluminum 2 to 12, copper 10 to 25; in W/(m^2 K) a thousand times that. "
                               "A very high one is as good as one piece."));
    form->addRow(tr("Conductance (%1)").arg(context.conductanceUnit), conductance);
    if (context.mortarFirst)
        method->setCurrentIndex(1);
    if (context.hot && !context.heatAlone)
        tied->setChecked(true);
    if (context.heatAlone) {
        stiffness->clear();
        for (QWidget *field : {static_cast<QWidget *>(method), static_cast<QWidget *>(stiffness), static_cast<QWidget *>(friction),
                               static_cast<QWidget *>(tied), static_cast<QWidget *>(stick)})
            setRowVisible(field, false);
    }
    auto *about = new QLabel(tr("The mesh keeps solids that touch apart, a face each, so each side "
                                "has its own surface: mesh again, and pick each side's faces for its group."),
                             this);
    about->setWordWrap(true);
    form->addRow(about);
    auto *apply = new QPushButton(icon("pqApply"), tr("Add contact"), this);
    apply->setObjectName(QStringLiteral("applyContact"));
    form->addRow(apply);
    connect(apply, &QPushButton::clicked, this, [this, dependent, independent, method, stiffness, friction, tied, stick, conductance] {
        bool ok = false;
        core::Contact c;
        c.dependent = dependent->currentText();
        c.independent = independent->currentText();
        c.mortar = method->currentData().toString() == "mortar";
        const bool none = (c.mortar || m_context.heatAlone || m_context.impact) && stiffness->text().trimmed().isEmpty();
        c.stiffness = none ? 0 : stiffness->text().trimmed().toDouble(&ok);
        if (!ok && !none) {
            emit problem(tr("Cannot add the contact: the stiffness is a number"));
            return;
        }
        c.tied = tied->isChecked();
        if (c.tied && m_context.impact) {
            c.stiffness = 0;
        } else if (c.tied) {
            c.stickSlope = stick->text().trimmed().toDouble(&ok);
            if (!ok) {
                emit problem(tr("Cannot add the contact: tied faces need a stick slope, a number"));
                return;
            }
        } else if (!friction->text().trimmed().isEmpty()) {
            c.friction = friction->text().trimmed().toDouble(&ok);
            if (!ok) {
                emit problem(tr("Cannot add the contact: the friction coefficient is a number, or blank"));
                return;
            }
        }
        if (const QString text = conductance->text().trimmed(); !text.isEmpty() || m_context.hot) {
            c.conductance = text.toDouble(&ok);
            if (!ok || !(*c.conductance > 0)) {
                emit problem(tr("Cannot add the contact: %1").arg(text.isEmpty()
                                                                       ? tr("a heat step needs its conductance")
                                                                       : tr("the conductance is a number above 0")));
                return;
            }
        }
        QString error;
        if (!core::addContact(m_context.folder, c, &error)) {
            emit problem(tr("Cannot add the contact: %1").arg(error));
            return;
        }
        emit edited(tr("Contact between %1 and %2 added; the mesh keeps touching solids apart")
                        .arg(c.dependent, c.independent),
                    QString("contact:%1").arg(m_context.contactsBefore));
    });
}

} // namespace gf::gui
