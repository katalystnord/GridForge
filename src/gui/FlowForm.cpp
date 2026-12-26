#include "gui/FlowForm.h"
#include "gui/MeasuredForm.h"

#include "gui/ShareView.h"
#include "gui/Style.h"
#include "gui/WrapLayout.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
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
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);

    m_kinds = new QButtonGroup(this);
    m_kinds->setExclusive(true);
    auto *kinds = new QWidget(this);
    auto *h = new WrapLayout(kinds, 2);
    const char *names[3] = {"inlet", "outlet", "symmetry"};
    const QString texts[3] = {tr("Inlet"), tr("Outlet"), tr("Symmetry")};
    const QString tips[3] = {tr("The fluid comes in through these faces, at a speed or driven by a pressure"),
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
    form->addRow(tr("Flow"), kinds);

    m_given = new QComboBox(this);
    m_given->setObjectName(QStringLiteral("inletGiven"));
    m_given->addItems({tr("Speed"), tr("Total pressure"), tr("Mean speed, developed")});
    m_given->setCurrentIndex(m_start.byPressure ? 1 : m_start.developed ? 2 : 0);
    m_wasPressure = m_start.byPressure;
    m_givenLabel = new QLabel(tr("Given by"), this);
    form->addRow(m_givenLabel, m_given);
    connect(m_given, &QComboBox::currentIndexChanged, this, [this] {
        if (byPressure() != m_wasPressure)
            m_value->clear();  // a speed is no pressure
        m_wasPressure = byPressure();
        showKind();
    });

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

    m_varies = new QComboBox(this);
    m_varies->setObjectName(QStringLiteral("inletVaries"));
    m_varies->addItems({tr("Always all of it"), tr("By a table"), tr("By a table that repeats")});
    m_variesLabel = new QLabel(tr("Over time"), this);
    form->addRow(m_variesLabel, m_varies);
    m_share = new ShareView(this);
    std::vector<std::array<double, 2>> points;
    // value(), not []: that would put an empty table in it.
    for (const QJsonValue &pair : m_start.was.value("over time").toArray())
        points.push_back({pair[0].toDouble(), pair[1].toDouble()});
    m_varies->setCurrentIndex(points.empty() ? 0 : m_start.was.value("repeats").toBool() ? 2 : 1);
    // From nothing: brought up to the whole in the first second.
    m_share->setPoints(points.empty() ? std::vector<std::array<double, 2>>{{0, 0}, {1, 1}} : points);
    form->addRow(m_share);
    connect(m_varies, &QComboBox::currentIndexChanged, this, &FlowForm::showKind);
    connect(m_share, &ShareView::pasteRefused, this, &FlowForm::refused);

    m_intensityRow = new QWidget(this);
    auto *t = new QHBoxLayout(m_intensityRow);
    t->setContentsMargins(0, 0, 0, 0);
    m_intensity = new QLineEdit(QString::number(100 * m_start.intensity, 'g', 12), m_intensityRow);
    m_intensity->setObjectName(QStringLiteral("turbulenceIntensity"));
    m_intensity->setMaximumWidth(110);
    m_intensity->setToolTip(tr("How strongly the incoming fluid swirls: the size of its fluctuations over its speed. "
                               "About 1 % in a quiet stream, 5 % in a pipe, 10 % or more behind a fan or a bend"));
    t->addWidget(m_intensity);
    t->addWidget(new QLabel(QStringLiteral("%"), m_intensityRow));
    t->addStretch();
    m_intensityLabel = new QLabel(tr("Turbulence"), this);
    form->addRow(m_intensityLabel, m_intensityRow);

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

void FlowForm::takeFrom(const FlowForm &other)
{
    if (QAbstractButton *b = m_kinds->button(other.m_kinds->checkedId()))
        b->setChecked(true);
    m_value->setText(other.m_value->text());
    m_value->setModified(other.m_value->isModified());
    m_intensity->setText(other.m_intensity->text());
    m_intensity->setModified(other.m_intensity->isModified());
    showKind();
}

bool FlowForm::pending() const
{
    return m_kinds->checkedId() != m_start.kind || m_value->isModified() || m_intensity->isModified();
}

void FlowForm::showKind()
{
    const int k = m_kinds->checkedId();
    m_valueRow->setVisible(k == Inlet || k == Outlet);
    m_valueLabel->setVisible(k == Inlet || k == Outlet);
    // A turbulent flow's inlet needs its speed.
    m_given->setVisible(k == Inlet && (!m_start.turbulent || m_start.byPressure || m_start.developed));
    m_givenLabel->setVisible(!m_given->isHidden());
    m_varies->setVisible(k == Inlet && m_start.overTime);
    m_variesLabel->setVisible(k == Inlet && m_start.overTime);
    m_share->setVisible(k == Inlet && m_start.overTime && m_varies->currentIndex() > 0);
    m_intensityRow->setVisible(k == Inlet && m_start.turbulent);
    m_intensityLabel->setVisible(k == Inlet && m_start.turbulent);
    if (byPressure()) {
        m_valueLabel->setText(tr("Total pressure"));
        m_unit->setText(m_start.stress);
        m_value->setPlaceholderText(QString());
        m_note->setText(tr("The pressure of the still fluid it comes from, a tank or a room; how much comes in is what the "
                           "solve says."));
    } else if (k == Inlet) {
        m_valueLabel->setText(tr("Speed"));
        m_unit->setText(m_start.length + "/s");
        m_value->setPlaceholderText(QString());
        m_note->setText(m_given->currentIndex() == 2
                            ? tr("Into the fluid, spread as it is after a long straight pipe or duct of this shape: none at "
                                 "the walls, most in the middle.")
                            : tr("Into the fluid, along the faces' normal, the same over all of them."));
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

bool FlowForm::byPressure() const
{
    return m_kinds->checkedId() == Inlet && m_given->currentIndex() == 1;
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
        return fail(k == Inlet && !byPressure() ? tr("the speed is not a number") : tr("the pressure is not a number"));
    if (!std::isfinite(value))
        return fail(tr("the value is not a number"));
    if (k == Inlet && !byPressure() && !(value > 0))
        return fail(tr("the speed is to be above 0"));
    QJsonObject out = k == Inlet ? m_start.was : QJsonObject();
    out["group"] = group;
    out.remove("profile");
    if (k == Inlet && m_given->currentIndex() == 2)
        out["profile"] = "fully developed";
    out.remove("speed");
    out.remove("total pressure");
    out[byPressure() ? "total pressure" : k == Inlet ? "speed" : "pressure"] = value;
    if (k == Inlet && m_start.overTime) {
        out.remove("over time");
        out.remove("repeats");
        if (m_varies->currentIndex() > 0) {
            QString why;
            QJsonArray pairs;
            for (const auto &[time, share] : m_share->points(&why))
                pairs << QJsonArray{time, share};
            if (!why.isEmpty())
                return fail(why);
            out["over time"] = pairs;
            if (m_varies->currentIndex() == 2)
                out["repeats"] = true;
        }
    }
    if (k == Inlet && m_start.turbulent) {
        const double percent = m_intensity->text().trimmed().toDouble(&ok);
        if (!ok || !(percent > 0) || percent > 100)
            return fail(tr("the turbulence is a percentage of the speed, above 0 and at most 100"));
        out["turbulence intensity"] = percent / 100;
    }
    if (problem)
        problem->clear();
    return out;
}

} // namespace gf::gui
