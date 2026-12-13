#include "gui/FlowForm.h"

#include "gui/Style.h"

#include <QButtonGroup>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

#include <cmath>

namespace gf::gui {

FlowForm::FlowForm(const Start &start, QWidget *parent) : QWidget(parent), m_start(start)
{
    setObjectName(QStringLiteral("flowForm"));
    // As the load form's choices: the one chosen in the ember tint.
    setStyleSheet(QString("QToolButton { padding: 3px 9px; border: 1px solid #a3a8b0; border-radius: 3px;"
                          " background: palette(button); }"
                          "QToolButton:checked { background: %4; color: palette(window-text);"
                          " border-color: rgb(%1, %2, %3); }")
                      .arg(ember.red())
                      .arg(ember.green())
                      .arg(ember.blue())
                      .arg(emberTint.name()));
    auto *form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);

    m_kinds = new QButtonGroup(this);
    m_kinds->setExclusive(true);
    auto *kinds = new QWidget(this);
    auto *h = new QHBoxLayout(kinds);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(2);
    const char *names[3] = {"inlet", "outlet", "symmetry"};
    const QString texts[3] = {tr("Inlet"), tr("Outlet"), tr("Symmetry")};
    const QString tips[3] = {tr("The fluid comes in through these faces at a speed"),
                             tr("The fluid leaves through these faces, held at a pressure"),
                             tr("A plane of symmetry: the fluid slides along it")};
    for (int k = 0; k < 3; ++k) {
        auto *b = new QToolButton(kinds);
        b->setText(texts[k]);
        b->setObjectName(QString("flow:") + names[k]);
        b->setToolTip(tips[k]);
        b->setCheckable(true);
        m_kinds->addButton(b, k);
        h->addWidget(b);
    }
    h->addStretch();
    form->addRow(tr("Flow"), kinds);

    m_valueRow = new QWidget(this);
    auto *v = new QHBoxLayout(m_valueRow);
    v->setContentsMargins(0, 0, 0, 0);
    m_value = new QLineEdit(m_valueRow);
    m_value->setObjectName(QStringLiteral("flowValue"));
    m_value->setMaximumWidth(110);
    m_unit = new QLabel(m_valueRow);
    v->addWidget(m_value);
    v->addWidget(m_unit);
    v->addStretch();
    m_valueLabel = new QLabel(this);
    form->addRow(m_valueLabel, m_valueRow);

    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    form->addRow(m_note);

    auto *buttons = new QWidget(this);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    m_apply = new QPushButton(tr("Apply"), buttons);
    m_apply->setObjectName(QStringLiteral("applyFlow"));
    row->addWidget(m_apply);
    if (m_start.editing) {
        auto *remove = new QPushButton(tr("Delete"), buttons);
        remove->setObjectName(QStringLiteral("removeFlow"));
        row->addWidget(remove);
        connect(remove, &QPushButton::clicked, this, &FlowForm::removeClicked);
    }
    row->addStretch();
    form->addRow(buttons);
    connect(m_apply, &QPushButton::clicked, this, &FlowForm::applyClicked);

    if (m_start.kind >= 0) {
        m_kinds->button(m_start.kind)->setChecked(true);
        if (m_start.kind != Symmetry)
            m_value->setText(QString::number(m_start.value, 'g', 12));
    }
    connect(m_kinds, &QButtonGroup::idClicked, this, &FlowForm::showKind);
    showKind();
}

void FlowForm::showKind()
{
    const int k = m_kinds->checkedId();
    m_valueRow->setVisible(k == Inlet || k == Outlet);
    m_valueLabel->setVisible(k == Inlet || k == Outlet);
    if (k == Inlet) {
        m_valueLabel->setText(tr("Speed"));
        m_unit->setText(m_start.length + "/s");
        m_value->setPlaceholderText(QString());
        m_note->setText(tr("Into the fluid, along the faces' normal, the same over all of them."));
    } else if (k == Outlet) {
        m_valueLabel->setText(tr("Pressure"));
        m_unit->setText(m_start.stress);
        m_value->setPlaceholderText(QStringLiteral("0"));
        m_note->setText(tr("The static pressure there; the fluid leaves as it comes."));
    } else if (k == Symmetry) {
        m_note->setText(tr("The fluid slides along these faces; nothing crosses them."));
    } else {
        m_note->setText(tr("Every face given none of these is a wall, the fluid still on it."));
    }
    m_apply->setEnabled(k >= 0);
}

QJsonObject FlowForm::entry(const QString &group, QString *problem) const
{
    const int k = m_kinds->checkedId();
    auto fail = [&](const QString &why) {
        if (problem)
            *problem = why;
        return QJsonObject();
    };
    if (k < 0)
        return fail(tr("choose an inlet, an outlet or a plane of symmetry"));
    if (k == Symmetry)
        return {{"group", group}};
    const QString text = m_value->text().trimmed();
    bool ok = false;
    const double value = text.isEmpty() && k == Outlet ? 0 : text.toDouble(&ok);
    if (!ok && !(text.isEmpty() && k == Outlet))
        return fail(k == Inlet ? tr("the speed is not a number") : tr("the pressure is not a number"));
    if (!std::isfinite(value))
        return fail(tr("the value is not a number"));
    if (k == Inlet && !(value > 0))
        return fail(tr("the speed is to be above 0"));
    if (problem)
        problem->clear();
    return k == Inlet ? QJsonObject{{"group", group}, {"speed", value}} : QJsonObject{{"group", group}, {"pressure", value}};
}

} // namespace gf::gui
