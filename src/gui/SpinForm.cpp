#include "gui/SpinForm.h"

#include "gui/Icon.h"
#include "gui/MeasuredForm.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace gf::gui {

SpinForm::SpinForm(const QJsonObject &entry, const QStringList &solids, const QString &length, QWidget *parent)
    : QWidget(parent), m_entry(entry)
{
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    const QJsonObject given = entry["spin"].toObject();
    m_on = new QComboBox(this);
    m_on->setObjectName(QStringLiteral("spinOn"));
    m_on->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_on->setMinimumContentsLength(10);
    m_on->addItem(tr("Every solid"));
    for (const QString &group : solids)
        m_on->addItem(group, group);
    m_on->setCurrentIndex(std::max(0, m_on->findData(entry["group"].toString())));
    form->addRow(tr("Turns"), m_on);
    auto line = [&](const QString &name, double value) {
        auto *e = new QLineEdit(QString::number(value, 'g', 12), this);
        e->setObjectName(name);
        connect(e, &QLineEdit::returnPressed, this, &SpinForm::apply, Qt::QueuedConnection);  // the form goes with it
        return e;
    };
    m_rpm = line("rpm", given["rpm"].toDouble());
    form->addRow(tr("Speed (rpm)"), m_rpm);
    for (int i = 0; i < 3; ++i) {
        const QString axis(QChar('x' + i));
        m_axis[i] = line("spinAxis:" + axis, given["axis"].toObject()[axis].toDouble());
        form->addRow(tr("Axis along %1").arg(axis), m_axis[i]);
    }
    for (int i = 0; i < 3; ++i) {
        const QString axis(QChar('x' + i));
        m_at[i] = line("spinAt:" + axis, given["at"].toObject()[axis].toDouble());
        form->addRow(tr("Through %1 (%2)").arg(axis, length), m_at[i]);
    }
    auto *note = new QLabel(tr("The pull outward of a steady speed, seen turning with the part. It grows with the speed squared; "
                               "speeding up and slowing down are not in it."),
                            this);
    note->setWordWrap(true);
    form->addRow(note);
    auto *buttons = new QWidget(this);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *apply = new QPushButton(icon("pqApply"), tr("Apply"), buttons), *remove = new QPushButton(tr("Delete"), buttons);
    apply->setObjectName(QStringLiteral("applyLoad"));
    remove->setObjectName(QStringLiteral("removeLoad"));
    row->addWidget(apply);
    row->addWidget(remove);
    row->addStretch();
    form->addRow(buttons);
    connect(apply, &QPushButton::clicked, this, &SpinForm::apply);
    connect(remove, &QPushButton::clicked, this, &SpinForm::removeClicked);
}

void SpinForm::apply()
{
    QString why;
    auto number = [&](const QLineEdit *e, const QString &what) {
        bool ok = false;
        const QString text = e->text().trimmed();
        const double value = text.toDouble(&ok);
        if (!ok && !text.isEmpty() && why.isEmpty())
            why = tr("%1 is not a number").arg(what);
        return value;
    };
    const double rpm = number(m_rpm, tr("the speed"));
    QJsonObject axis, at;
    for (int i = 0; i < 3; ++i) {
        const QString name(QChar('x' + i));
        if (const double v = number(m_axis[i], tr("the axis's %1").arg(name)); v != 0)
            axis[name] = v;
        at[name] = number(m_at[i], tr("the point's %1").arg(name));
    }
    if (why.isEmpty() && !(rpm > 0))
        why = tr("the speed is above 0; either way round pulls the same");
    if (why.isEmpty() && axis.isEmpty())
        why = tr("the axis has no direction");
    if (!why.isEmpty()) {
        emit refused(why);
        return;
    }
    QJsonObject entry = m_entry;
    if (const QString group = m_on->currentData().toString(); group.isEmpty())
        entry.remove("group");
    else
        entry["group"] = group;
    entry["spin"] = QJsonObject{{"rpm", rpm}, {"axis", axis}, {"at", at}};
    emit applied(entry);
}

} // namespace gf::gui
