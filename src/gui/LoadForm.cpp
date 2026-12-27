#include "gui/LoadForm.h"
#include "gui/MeasuredForm.h"
#include "gui/ShareView.h"

#include "gui/Style.h"
#include "gui/Tone.h"
#include "gui/WrapLayout.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QRegularExpression>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

#include <cmath>

namespace gf::gui {

namespace {

using Kind = core::LoadChoice::Kind;
using From = core::Direction::From;

// The direction buttons, by id.
enum DirectionId { Normal = 0, X = 1, Y = 2, Z = 3, Edge = 4, Components = 5 };

bool isLoad(int kind) { return kind >= int(Kind::Move); }

bool isHeat(int kind) { return kind >= int(Kind::Temperature); }

const QString celsius = QString::fromUtf8("\u00b0C");

// A measured number for people: what is nothing to rounding shown as 0.
QString shown(double v) { return std::abs(v) < 1e-9 ? QString("0") : QString::number(v, 'g', 6); }

QToolButton *choiceButton(const QString &text, const QString &name, QWidget *parent)
{
    auto *b = new QToolButton(parent);
    b->setText(text);
    b->setObjectName(name);
    b->setCheckable(true);
    b->setToolButtonStyle(Qt::ToolButtonTextOnly);
    return b;
}

// As ParaView's Apply: ember when there is something to apply; else the
// window's own colours.
void light(QPushButton *b, bool on)
{
    if (!on) {
        b->setPalette(QPalette());
        return;
    }
    QPalette p = b->palette();
    p.setColor(QPalette::Button, ember);
    p.setColor(QPalette::ButtonText, Qt::white);
    b->setPalette(p);
}

} // namespace

LoadForm::LoadForm(const Context &context, const core::LoadChoice &start, const QString &place, QWidget *parent)
    : QWidget(parent), m_context(context), m_choice(start)
{
    setObjectName(QStringLiteral("loadForm"));
    // The choice made is told at a glance: the ember tint with an ember
    // border, as a selection is shown.
    // A border of its own grey: palette(mid) matched the background under
    // some platforms' palettes, and the choices read as plain words.
    setStyleSheet(QString("QToolButton { padding: 3px 9px; border: 1px solid #a3a8b0; border-radius: 3px;"
                          " background: palette(button); }"
                          "QToolButton:checked { background: %4; color: palette(window-text);"
                          " border-color: rgb(%1, %2, %3); }"
                          "QToolButton:disabled { color: palette(mid); }")
                      .arg(ember.red())
                      .arg(ember.green())
                      .arg(ember.blue())
                      .arg(emberTint.name()));
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);

    // What: supports and loads as two rows of choices.
    m_kinds = new QButtonGroup(this);
    m_kinds->setExclusive(true);
    const char *const kindNames[15] = {"fixed",    "axes",        "symmetry", "elastic", "move", "force", "moment",
                                       "pressure", "unbalance", "bolt", "temperature", "heatflux", "film", "heatsource", "radiation"};
    const QString kindTexts[15] = {tr("Fixed"), tr("Per direction"), tr("Symmetry"), tr("Elastic"), tr("Move"), tr("Force"), tr("Moment"), tr("Pressure"), tr("Unbalance"), tr("Bolt"),
                                  tr("Temperature"), tr("Heat flux"), tr("Film"), tr("Heat source"),
                                  tr("Radiation")};
    const QString kindTips[15] = {tr("Held in x, y and z"), tr("Each direction free, held or moved"),
                                 tr("No movement across the face; the face must be square to x, y or z"),
                                 tr("Resting on something that gives: a rubber pad, soil"),
                                 tr("Moved by a given distance in a step"),
                                 tr("A total force, spread over the faces by area"),
                                 tr("The faces turned about their middle, as by a torque or a bending moment"),
                                 tr("Normal to the faces; positive pushes into them"),
                                 tr("A mass off the axis the part goes round: its pull goes round too, and grows with the square of the speed"),
                                 tr("Bolts tightened to a force: the faces are their shanks' round ones"),
                                 tr("The faces held at a temperature"), tr("Heat into the faces, per area"),
                                 tr("Air or a liquid moving past the faces, at a temperature of its own"),
                                 tr("Heat made throughout the solid the faces are of, as in a component that uses power"),
                                 tr("Heat radiated between the faces and what is around them")};
    QWidget *rows[3] = {new QWidget(this), new QWidget(this), new QWidget(this)};
    for (QWidget *r : rows)
        new WrapLayout(r);
    for (int k = 0; k < 15; ++k) {
        QWidget *in = rows[!isLoad(k) ? 0 : k <= int(Kind::Bolt) ? 1 : 2];
        QToolButton *b = choiceButton(kindTexts[k], QString("kind:") + kindNames[k], in);
        b->setToolTip(kindTips[k]);
        b->setVisible(k == int(Kind::Unbalance) ? m_context.lags : !m_context.shaken || (k != int(Kind::Move) && k != int(Kind::Bolt)));
        if (m_context.piezo)
            b->setVisible(k == int(Kind::Fixed) || k == int(Kind::Axes) || k == int(Kind::Symmetry) || k == int(Kind::Force) || k == int(Kind::Pressure));
        m_kinds->addButton(b, k);
        in->layout()->addWidget(b);
    }
    form->addRow(tr("Support"), rows[0]);
    form->addRow(tr("Load"), rows[1]);
    form->addRow(tr("Heat"), rows[2]);
    form->setRowVisible(rows[0], m_context.mechanical);
    form->setRowVisible(rows[1], m_context.mechanical && !(m_context.piezo && m_context.steps.isEmpty()));
    form->setRowVisible(rows[2], m_context.heat);

    // Where: from the start, or in a step.
    m_place = new QComboBox(this);
    m_place->setObjectName(QStringLiteral("place"));
    // As wide as the panel, not as its longest text: it pushed the rows
    // past the panel's edge.
    m_place->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_place->setMinimumContentsLength(10);
    m_place->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_place->addItem(tr("From the start, in every step"), QStringLiteral("supports"));
    for (int i = 0; i < m_context.steps.size(); ++i)
        m_place->addItem(tr("In step %1").arg(m_context.steps[i]), QString("step:%1").arg(i));
    const int at = m_place->findData(place);
    // An item's own place; a new one's follows what it is (below).
    m_place->setCurrentIndex((m_context.editing || m_context.placed) && at >= 0 ? at : 0);
    m_placeChosen = m_context.placed;
    m_place->setEnabled(!m_context.editing);  // moving an item between steps: not yet
    form->addRow(tr("Where"), m_place);

    // Direction: from the model first, components last.
    m_directionRow = new QWidget(this);
    auto *dirs = new WrapLayout(m_directionRow);
    m_directions = new QButtonGroup(this);
    m_directions->setExclusive(true);
    const char *const dirNames[6] = {"normal", "x", "y", "z", "edge", "components"};
    const QString dirTexts[6] = {tr("Normal"), "X", "Y", "Z", tr("Edge"), tr("Components")};
    const QString dirTips[6] = {tr("Out of the faces, square to them"), tr("Along x; click again to turn it round"),
                                tr("Along y; click again to turn it round"), tr("Along z; click again to turn it round"),
                                tr("Along a straight edge, clicked in the view"), tr("Each direction given")};
    for (int d = 0; d < 6; ++d) {
        QToolButton *b = choiceButton(dirTexts[d], QString("dir:") + dirNames[d], m_directionRow);
        b->setToolTip(dirTips[d]);
        m_directions->addButton(b, d);
        dirs->addWidget(b);
    }
    m_directions->button(Edge)->setEnabled(bool(m_context.edge));
    auto *flip = new QToolButton(m_directionRow);
    flip->setObjectName(QStringLiteral("flip"));
    flip->setText(tr("Flip"));
    flip->setToolTip(tr("Turn the direction round"));
    dirs->addWidget(flip);
    form->addRow(tr("Direction"), m_directionRow);
    m_directionText = new QLabel(this);
    m_directionText->setObjectName(QStringLiteral("direction"));
    m_directionText->setWordWrap(true);
    m_directionText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(QString(), m_directionText);

    // Size, with what it means.
    auto *sizeRow = new QWidget(this);
    auto *sizes = new QHBoxLayout(sizeRow);
    sizes->setContentsMargins(0, 0, 0, 0);
    m_size = new QLineEdit(sizeRow);
    m_size->setObjectName(QStringLiteral("magnitude"));
    m_size->setMaximumWidth(110);
    m_unit = new QLabel(sizeRow);
    m_unit->setWordWrap(true);
    sizes->addWidget(m_size);
    sizes->addWidget(m_unit, 1);
    m_per = new QComboBox(sizeRow);
    m_per->setObjectName(QStringLiteral("per"));
    m_per->addItems({tr("%1 in all").arg(m_context.power), tr("%1/%2^3").arg(m_context.power, m_context.length)});
    m_per->setToolTip(tr("The heat it makes in all, spread evenly over its volume; or the heat per volume"));
    m_per->setCurrentIndex(start.total ? 0 : 1);
    sizes->addWidget(m_per, 1);
    m_sizeLabel = new QLabel(tr("Size"), this);
    form->addRow(m_sizeLabel, sizeRow);

    // Radiation: what the faces see, and the cavity they are in.
    m_sees = new QComboBox(this);
    m_sees->setObjectName(QStringLiteral("sees"));
    m_sees->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_sees->setMinimumContentsLength(10);
    m_sees->addItems({tr("What is around them"), tr("Only each other: a closed cavity"), tr("Each other and what is around: an open cavity")});
    m_sees->setCurrentIndex(start.cavity.isEmpty() ? 0 : start.closed ? 1 : 2);
    form->addRow(tr("They see"), m_sees);
    m_cavity = new QComboBox(this);
    m_cavity->setObjectName(QStringLiteral("cavity"));
    m_cavity->setEditable(true);
    m_cavity->addItems(m_context.cavities);
    m_cavity->setToolTip(tr("One name for all the faces that see each other; choose or type it"));
    m_cavity->setCurrentText(!start.cavity.isEmpty() ? start.cavity : m_context.cavities.value(0, tr("Cavity 1")));
    form->addRow(tr("Cavity"), m_cavity);

    // A film: the temperature of what moves past the faces.
    m_aroundRow = new QWidget(this);
    auto *around = new QHBoxLayout(m_aroundRow);
    around->setContentsMargins(0, 0, 0, 0);
    m_around = new QLineEdit(m_aroundRow);
    m_around->setObjectName(QStringLiteral("around"));
    m_around->setMaximumWidth(110);
    m_around->setText(QString::number(start.around, 'g', 12));
    around->addWidget(m_around);
    around->addWidget(new QLabel(celsius, m_aroundRow), 1);
    form->addRow(tr("Around it"), m_aroundRow);

    m_varies = new QComboBox(this);
    m_varies->setObjectName(QStringLiteral("loadVaries"));
    m_varies->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_varies->setMinimumContentsLength(10);
    m_varies->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_varies->addItems({tr("Always the same"), tr("By a table")});
    form->addRow(m_context.lags ? tr("Over frequency") : tr("Over time"), m_varies);
    m_table = new ShareView(this);
    if (m_context.lags)
        m_table->setByFrequency();
    form->addRow(m_table);
    m_repeats = new QCheckBox(tr("Again and again"), this);
    m_repeats->setObjectName(QStringLiteral("loadRepeats"));
    m_repeats->setChecked(start.repeats);
    form->addRow(m_repeats);
    if (start.kind == Kind::Film)
        m_varies->addItem(QString());  // showKind names them
    m_varies->setCurrentIndex(!start.magnitudes.empty() || !start.shares.empty() ? 1 : !start.arounds.empty() ? (start.kind == Kind::Film ? 2 : 1) : 0);

    m_othersRow = m_others = new QComboBox(this);
    m_others->setObjectName(QStringLiteral("others"));
    m_others->addItems({tr("free"), tr("held where they are")});
    m_others->setToolTip(tr("The directions the move is not along"));
    form->addRow(tr("Others"), m_others);

    // Per direction: free, held or moved by a value.
    m_axesBox = new QWidget(this);
    auto *grid = new QGridLayout(m_axesBox);
    grid->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < 3; ++i) {
        const QString axis(QChar('x' + i));
        grid->addWidget(new QLabel(axis, m_axesBox), i, 0);
        m_axisState[i] = new QComboBox(m_axesBox);
        m_axisState[i]->setObjectName("axis:" + axis);
        m_axisState[i]->addItems({tr("free"), tr("held"), tr("moved by")});
        m_axisValue[i] = new QLineEdit(m_axesBox);
        m_axisValue[i]->setObjectName("axisValue:" + axis);
        m_axisValue[i]->setMaximumWidth(90);
        grid->addWidget(m_axisState[i], i, 1);
        grid->addWidget(m_axisValue[i], i, 2);
        grid->addWidget(new QLabel(m_context.length, m_axesBox), i, 3);
    }
    grid->setColumnStretch(4, 1);
    form->addRow(tr("Directions"), m_axesBox);

    // A force by components.
    m_forceBox = new QWidget(this);
    auto *fgrid = new QGridLayout(m_forceBox);
    fgrid->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < 3; ++i) {
        const QString axis(QChar('x' + i));
        fgrid->addWidget(new QLabel(axis, m_forceBox), i, 0);
        m_component[i] = new QLineEdit(m_forceBox);
        m_component[i]->setObjectName("component:" + axis);
        m_component[i]->setPlaceholderText("0");
        m_component[i]->setMaximumWidth(110);
        fgrid->addWidget(m_component[i], i, 1);
        m_componentUnit[i] = new QLabel(m_context.force, m_forceBox);
        fgrid->addWidget(m_componentUnit[i], i, 2);
    }
    fgrid->setColumnStretch(3, 1);
    form->addRow(tr("Components"), m_forceBox);

    // An elastic support: stuck to the faces, or only under them.
    m_pushes = new QComboBox(this);
    m_pushes->setObjectName(QStringLiteral("pushes"));
    m_pushes->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_pushes->setMinimumContentsLength(10);
    m_pushes->addItems({tr("Pushes and pulls"), tr("Pushes only")});
    m_pushes->setToolTip(tr("Pushes and pulls: the faces are stuck to it. Pushes only: they may lift off, and the solver finds where"));
    m_pushes->setCurrentIndex(start.pushesOnly ? 1 : 0);
    form->addRow(tr("Acts"), m_pushes);
    m_alongRow = new QWidget(this);
    auto *alongRow = new QHBoxLayout(m_alongRow);
    alongRow->setContentsMargins(0, 0, 0, 0);
    m_along = new QLineEdit(m_alongRow);
    m_along->setObjectName(QStringLiteral("along"));
    m_along->setMaximumWidth(110);
    m_along->setPlaceholderText(tr("slides freely"));
    m_along->setToolTip(tr("The shear that slides the faces by one length. A rubber pad has its shear modulus over its thickness"));
    if (start.along > 0)
        m_along->setText(QString::number(start.along, 'g', 12));
    alongRow->addWidget(m_along);
    m_alongUnit = new QLabel(m_alongRow);
    alongRow->addWidget(m_alongUnit, 1);
    form->addRow(tr("Along"), m_alongRow);

    // A shaking load's place in the cycle.
    m_lagRow = new QWidget(this);
    auto *lagRow = new QHBoxLayout(m_lagRow);
    lagRow->setContentsMargins(0, 0, 0, 0);
    m_lag = new QLineEdit(m_lagRow);
    m_lag->setObjectName(QStringLiteral("lag"));
    m_lag->setMaximumWidth(110);
    m_lag->setPlaceholderText(tr("0, in step"));
    m_lag->setToolTip(tr("How far it comes behind a load that lags by nothing: a quarter of the cycle is 90 degrees. Two forces square to each other, "
                         "one 90 behind, are one that goes round"));
    if (start.lag != 0)
        m_lag->setText(QString::number(start.lag, 'g', 12));
    lagRow->addWidget(m_lag);
    lagRow->addWidget(new QLabel(tr("degrees"), m_lagRow), 1);
    form->addRow(tr("Lags by"), m_lagRow);

    // Where a force acts: over the faces, or through a point off them.
    m_through = new QComboBox(this);
    m_through->setObjectName(QStringLiteral("through"));
    m_through->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_through->setMinimumContentsLength(10);
    m_through->addItems({tr("Evenly over the faces"), tr("Through a point")});
    m_through->setToolTip(tr("Through a point off the faces the force also turns them, as a load at the end of a lever does"));
    m_through->setCurrentIndex(start.through ? 1 : 0);
    form->addRow(tr("Acts"), m_through);
    m_atBox = new QWidget(this);
    auto *points = new QGridLayout(m_atBox);
    points->setContentsMargins(0, 0, 0, 0);
    const double through[3] = {start.at.x, start.at.y, start.at.z};
    for (int i = 0; i < 3; ++i) {
        const QString axis(QChar('x' + i));
        points->addWidget(new QLabel(axis, m_atBox), i, 0);
        m_at[i] = new QLineEdit(m_atBox);
        m_at[i]->setObjectName("at:" + axis);
        m_at[i]->setPlaceholderText("0");
        m_at[i]->setMaximumWidth(110);
        if (start.through)
            m_at[i]->setText(QString::number(through[i], 'g', 12));
        points->addWidget(m_at[i], i, 1);
        points->addWidget(new QLabel(m_context.length, m_atBox), i, 2);
    }
    points->setColumnStretch(3, 1);
    form->addRow(tr("Point"), m_atBox);

    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    form->addRow(m_note);

    auto *buttons = new QWidget(this);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    m_apply = new QPushButton(tr("Apply"), buttons);
    m_apply->setObjectName(QStringLiteral("applyLoad"));
    row->addWidget(m_apply);
    if (m_context.editing) {
        auto *remove = new QPushButton(tr("Delete"), buttons);
        remove->setObjectName(QStringLiteral("removeLoad"));
        row->addWidget(remove);
        connect(remove, &QPushButton::clicked, this, &LoadForm::removeClicked);
    }
    row->addStretch();
    form->addRow(buttons);

    // The start shown.
    const bool fresh = !m_context.editing && !m_context.placed;
    if (!fresh)
        m_kinds->button(int(start.kind))->setChecked(true);
    m_reversed = start.direction.reversed;
    switch (start.direction.from) {
    case From::Axis:
        m_lastDirection = X + start.direction.axis;
        break;
    case From::Normal:
        m_lastDirection = Normal;
        break;
    case From::Edge:
        m_lastDirection = Edge;
        m_edge = start.direction.number;
        break;
    case From::Components:
        m_lastDirection = Components;
        break;
    }
    if (fresh) {
        // As Fusion's: along the faces' normal when they have one.
        QString problem;
        m_lastDirection = m_context.normal && m_context.normal(&problem) ? Normal : X;
        m_reversed = false;
    }
    m_directions->button(m_lastDirection)->setChecked(true);
    if (start.kind == Kind::Move || start.kind == Kind::Force || start.kind == Kind::Moment || start.kind == Kind::Unbalance || start.kind == Kind::Pressure || start.kind == Kind::Bolt || start.kind == Kind::Elastic
        || isHeat(int(start.kind)))
        m_size->setText(QString::number(start.magnitude, 'g', 12));
    m_others->setCurrentIndex(start.othersHeld ? 1 : 0);
    for (int i = 0; i < 3; ++i) {
        m_axisState[i]->setCurrentIndex(int(start.axes[i].kind));
        if (start.axes[i].kind == core::AxisState::Kind::Value)
            m_axisValue[i]->setText(QString::number(start.axes[i].value, 'g', 12));
    }
    const double comps[3] = {start.components.x, start.components.y, start.components.z};
    for (int i = 0; i < 3; ++i)
        if (comps[i] != 0)
            m_component[i]->setText(QString::number(comps[i], 'g', 12));
    if (fresh)
        m_size->clear();

    connect(m_kinds, &QButtonGroup::idClicked, this, [this, place](int k) {
        // A load is given in a step (the one chosen in the Steps dock); a
        // support from the start, unless the place was chosen by hand.
        if (k == int(Kind::Bolt) && !m_context.editing)
            m_place->setCurrentIndex(std::min(1, m_place->count() - 1));  // tightened first of all
        else if (isLoad(k) && m_place->currentIndex() == 0)
            m_place->setCurrentIndex(std::max(1, m_place->findData(place)));
        else if (!isLoad(k) && !m_placeChosen && !m_context.editing)
            m_place->setCurrentIndex(0);
        showKind();
        changed();
    });
    connect(m_place, &QComboBox::activated, this, [this] {
        m_placeChosen = true;
        emit placeChosen(this->place());
    });
    connect(m_directions, &QButtonGroup::idClicked, this, [this](int d) {
        // An axis clicked again turns round (Altair Inspire's X, Y, Z).
        if (d == m_lastDirection && d >= X && d <= Z)
            m_reversed = !m_reversed;
        else if (d != m_lastDirection)
            m_reversed = false;
        m_lastDirection = d;
        showKind();
        changed();
        if (d == Edge)
            emit edgeWanted();  // each click: another edge may be wanted
    });
    connect(flip, &QToolButton::clicked, this, [this] {
        m_reversed = !m_reversed;
        if (m_lastDirection == Components) {
            for (QLineEdit *e : m_component)
                if (!e->text().isEmpty() && e->text() != "0")
                    e->setText(e->text().startsWith('-') ? e->text().mid(1) : "-" + e->text());
            for (QLineEdit *e : m_axisValue)
                if (!e->text().isEmpty() && e->text() != "0")
                    e->setText(e->text().startsWith('-') ? e->text().mid(1) : "-" + e->text());
        }
        showDirection();
        changed();
    });
    for (QLineEdit *e : findChildren<QLineEdit *>())
        connect(e, &QLineEdit::textEdited, this, &LoadForm::changed);
    for (QLineEdit *e : findChildren<QLineEdit *>())
        connect(e, &QLineEdit::returnPressed, this, [this] {
            if (m_apply->isEnabled())
                emit applyClicked();
        }, Qt::QueuedConnection);  // the form goes with it
    for (QComboBox *c : findChildren<QComboBox *>())
        connect(c, &QComboBox::activated, this, [this] {
            showKind();
            changed();
        });
    connect(m_apply, &QPushButton::clicked, this, &LoadForm::applyClicked);

    showKind();
    connect(m_table, &ShareView::changed, this, &LoadForm::changed);
    connect(m_table, &ShareView::pasteRefused, this, &LoadForm::refused);
    connect(m_repeats, &QCheckBox::toggled, this, &LoadForm::changed);
    m_apply->setEnabled(!m_context.editing && m_kinds->checkedId() >= 0);
    light(m_apply, m_apply->isEnabled());
}

bool LoadForm::byTable(bool around) const
{
    // A film may have either; radiation only what is around it, its one choice.
    const int k = m_kinds->checkedId();
    if (!m_context.overTime || !isHeat(k) || (k == int(Kind::Radiation) && (!around || m_sees->currentIndex() != 0)))
        return false;
    return m_varies->currentIndex() == (around && k != int(Kind::Radiation) ? 2 : 1);
}

bool LoadForm::byShares() const
{
    const int k = m_kinds->checkedId();
    return (m_context.shares || m_context.lags) && (k == int(Kind::Force) || k == int(Kind::Moment) || k == int(Kind::Pressure)) && m_varies->currentIndex() == 1;
}

// The table's rows for what it now gives: the start's, or from what stands
// beside it, the same throughout.
void LoadForm::showTable()
{
    const int k = m_kinds->checkedId();
    if ((m_context.shares || m_context.lags) && (k == int(Kind::Force) || k == int(Kind::Moment) || k == int(Kind::Pressure))) {
        m_varies->setItemText(0, m_context.lags ? tr("The same at every frequency") : tr("All of it, at once and for good"));
        auto *form = static_cast<QFormLayout *>(layout());
        form->setRowVisible(m_varies, true);
        form->setRowVisible(m_table, byShares());
        form->setRowVisible(m_repeats, byShares() && !m_context.lags);
        if (byShares() && m_tableFor != -2) {
            m_tableFor = -2;
            m_table->setPoints(!m_choice.shares.empty() ? m_choice.shares
                               : m_context.lags        ? std::vector<std::array<double, 2>>{{m_context.range[0], 1}, {m_context.range[1], 1}}
                                                       : std::vector<std::array<double, 2>>{{0, 0}, {0.005, 1}, {0.01, 0}});
        }
        return;
    }
    const bool cavity = k == int(Kind::Radiation) && m_sees->currentIndex() != 0;  // one temperature around it, or none
    const bool timed = m_context.overTime && isHeat(k) && !cavity, film = k == int(Kind::Film);
    if (timed && m_varies->count() != (film ? 3 : 2)) {
        if (film)
            m_varies->addItem(QString());
        else
            m_varies->removeItem(2);
    }
    if (film) {
        m_varies->setItemText(1, tr("The coefficient by a table"));
        m_varies->setItemText(2, tr("The temperature around it by a table"));
    } else {
        m_varies->setItemText(1, k == int(Kind::Radiation) ? tr("The temperature around it by a table") : tr("By a table"));
    }
    auto *form = static_cast<QFormLayout *>(layout());
    const bool around = byTable(true), table = around || byTable(false);
    form->setRowVisible(m_varies, timed);
    form->setRowVisible(m_table, table);
    form->setRowVisible(m_repeats, table);
    if (!table)
        return;
    const bool degrees = around || k == int(Kind::Temperature);
    const QString unit = degrees ? celsius
                         : k == int(Kind::HeatSource) ? m_per->currentText()
                         : m_unit->text().section(QRegularExpression("[,;]"), 0, 0);
    m_table->setValues(degrees ? tr("Temperature") : film ? tr("Coefficient") : tr("Heat"), unit);
    const int now = 2 * k + int(around);
    if (m_tableFor == now)
        return;
    m_tableFor = now;
    const auto &was = around ? m_choice.arounds : m_choice.magnitudes;
    if (int(m_choice.kind) == k && !was.empty()) {
        m_table->setPoints(was);
        return;
    }
    const double value = (around ? m_around : m_size)->text().trimmed().toDouble();
    m_table->setPoints({{0, value}, {60, value}});
}

Kind LoadForm::kind() const { return Kind(std::max(0, m_kinds->checkedId())); }

void LoadForm::showKind()
{
    auto *form = static_cast<QFormLayout *>(layout());
    const int k = m_kinds->checkedId();
    const bool chosen = k >= 0;
    const bool directed = k == int(Kind::Move) || k == int(Kind::Force) || k == int(Kind::Moment) || k == int(Kind::Unbalance);
    const bool byComponents = directed && m_lastDirection == Components;
    const QString turning = m_context.force + " " + m_context.length;
    form->setRowVisible(m_place, chosen);
    form->setRowVisible(m_directionRow, directed);
    form->setRowVisible(m_directionText, directed);
    form->setRowVisible(m_size->parentWidget(), (directed && !byComponents) || k == int(Kind::Pressure) || k == int(Kind::Bolt) || k == int(Kind::Elastic) || isHeat(k));
    const bool radiates = k == int(Kind::Radiation);
    form->setRowVisible(m_sees, radiates);
    form->setRowVisible(m_cavity, radiates && m_sees->currentIndex() != 0);
    form->setRowVisible(m_aroundRow, k == int(Kind::Film) || (radiates && m_sees->currentIndex() != 1));
    m_per->setVisible(k == int(Kind::HeatSource));
    m_unit->setVisible(k != int(Kind::HeatSource));
    m_sizeLabel->setText(k == int(Kind::Temperature) ? tr("Held at") : k == int(Kind::Film) ? tr("Coefficient")
                         : k == int(Kind::Radiation) ? tr("Emissivity")
                         : k == int(Kind::HeatSource) ? tr("Makes") 
                         : k == int(Kind::Bolt) ? tr("Tightened to")
                         : k == int(Kind::Elastic) ? tr("Stiffness") : tr("Size"));
    form->setRowVisible(m_others, k == int(Kind::Move) && !byComponents);
    form->setRowVisible(m_axesBox, k == int(Kind::Axes) || (k == int(Kind::Move) && byComponents));
    form->setRowVisible(m_forceBox, (k == int(Kind::Force) || k == int(Kind::Moment) || k == int(Kind::Unbalance)) && byComponents);
    for (QLabel *l : m_componentUnit)
        l->setText(k == int(Kind::Moment) ? turning : k == int(Kind::Unbalance) ? tr("g mm") : m_context.force);
    form->setRowVisible(m_through, k == int(Kind::Force) && !m_context.piezo);
    form->setRowVisible(m_pushes, k == int(Kind::Elastic));
    form->setRowVisible(m_alongRow, k == int(Kind::Elastic) && m_pushes->currentIndex() == 0);
    m_alongUnit->setText(tr("%1/%2").arg(m_context.stress, m_context.length));
    form->setRowVisible(m_lagRow, m_context.lags && (k == int(Kind::Force) || k == int(Kind::Moment) || k == int(Kind::Unbalance) || k == int(Kind::Pressure)));
    form->setRowVisible(m_atBox, k == int(Kind::Force) && m_through->currentIndex() == 1);
    for (int i = 0; i < 3; ++i)
        m_axisValue[i]->setEnabled(m_axisState[i]->currentIndex() == 2);
    // The springs are there from the start or not at all.
    if (k == int(Kind::Elastic) && !m_context.editing)
        m_place->setCurrentIndex(0);
    m_place->setEnabled(!m_context.editing && k != int(Kind::Elastic));
    if (k == int(Kind::Elastic))
        m_unit->setText(tr("%1/%2").arg(m_context.stress, m_context.length));
    else if (k == int(Kind::Move))
        m_unit->setText(m_context.length);
    else if (k == int(Kind::Force))
        m_unit->setText((m_through->currentIndex() == 1 ? tr("%1 in all") : tr("%1, total, spread over the faces by area")).arg(m_context.force));
    else if (k == int(Kind::Moment))
        m_unit->setText(tr("%1 in all").arg(turning));
    else if (k == int(Kind::Unbalance))
        m_unit->setText(tr("g mm"));
    else if (k == int(Kind::Pressure))
        m_unit->setText(tr("%1, positive pushes into the faces").arg(m_context.stress));
    else if (k == int(Kind::Bolt))
        m_unit->setText(tr("%1, each bolt").arg(m_context.force));
    else if (k == int(Kind::Temperature))
        m_unit->setText(celsius);
    else if (k == int(Kind::HeatFlux))
        m_unit->setText(tr("%1/%2^2, positive into the part").arg(m_context.power, m_context.length));
    else if (k == int(Kind::Film))
        m_unit->setText(m_context.length == "mm" ? tr("mW/(mm^2 K); 1 is 1000 W/(m^2 K)") : tr("W/(m^2 K)"));
    else if (k == int(Kind::Radiation))
        m_unit->setText(tr("0 to 1"));
    QString note;
    if (!chosen)
        note = m_context.mechanical ? tr("Choose a support or a load for these faces.")
                                    : tr("Choose a temperature, a heat flux, a film or radiation for these faces, or heat made in their "
                                         "solid; a face with none is insulated.");
    else if (k == int(Kind::HeatSource))
        note = m_context.solids.isEmpty() ? tr("The mesh does not say which solid these faces are of.")
                                          : tr("Made evenly throughout %1.").arg(m_context.solids);
    else if (k == int(Kind::Radiation))
        note = m_sees->currentIndex() == 0
                   ? tr("How well the faces radiate: polished metal is low, paint and oxide high.")
                   : tr("How well the faces radiate: polished metal is low, paint and oxide high. Give every face of the cavity "
                        "radiation with its name; it has to be whole, not cut at a plane of symmetry.");
    else if (k == int(Kind::Fixed))
        note = tr("Held in x, y and z.");
    else if (k == int(Kind::Bolt))
        note = tr("Tightened in the first step. The steps after it hold each bolt at the length it then has, and its force follows "
                  "their loads. The shank stands free halfway along; the head and the thread are held by contact or joined.");
    else if (k == int(Kind::Unbalance))
        note = tr("The mass off the axis times how far off it is. The direction is the axis, turning by the right hand. The faces hold it: at 3000 turns a "
                  "minute, 50 Hz, 1000 g mm pull with 99 N.");
    else if (k == int(Kind::Moment))
        note = tr("Turns the faces about their middle, by the right hand about the direction. They stay free to change shape.");
    else if (k == int(Kind::Force) && m_through->currentIndex() == 1)
        note = tr("The faces take the force and the moment it makes about their middle. They stay free to change shape.");
    else if (k == int(Kind::Elastic))
        note = tr("The pressure under the faces for each %1 they move across themselves; Along, the shear for each %1 they slide. "
                  "A rubber pad has about its Young's modulus over its thickness, if it can bulge.")
                   .arg(m_context.length);
    else if (k == int(Kind::Symmetry))
        note = tr("No movement across the faces; they must be square to x, y or z.");
    m_note->setText(note);
    form->setRowVisible(m_note, !note.isEmpty());
    // What a table gives has no one value beside it.
    if (byTable(true) || (byTable(false) && k == int(Kind::Film) && m_choice.kind == Kind::Film && !m_choice.arounds.empty()
                          && !m_choice.magnitudes.empty()))
        form->setRowVisible(m_aroundRow, false);
    m_size->setVisible(!byTable(false));
    if (byTable(false) && k != int(Kind::HeatSource))
        form->setRowVisible(m_size->parentWidget(), false);
    showTable();
    showDirection();
}

void LoadForm::showDirection()
{
    QString text;
    QColor colour = palette().color(QPalette::WindowText);
    switch (m_lastDirection) {
    case X:
    case Y:
    case Z:
        text = QString("%1%2").arg(m_reversed ? '-' : '+').arg(QChar('x' + m_lastDirection - X));
        break;
    case Normal: {
        QString problem;
        const auto n = m_context.normal ? m_context.normal(&problem) : std::nullopt;
        if (!n) {
            text = problem.isEmpty() ? tr("no faces to measure") : problem;
            colour = toneColour(Tone::Problem);
        } else {
            const double s = m_reversed ? -1 : 1;
            text = tr("%1 normal of face %2: x %3, y %4, z %5")
                       .arg(m_reversed ? tr("inward") : tr("outward"))
                       .arg(m_context.firstFace)
                       .arg(shown(s * n->x), shown(s * n->y), shown(s * n->z));
        }
        break;
    }
    case Edge: {
        QString problem;
        const auto e = m_edge > 0 && m_context.edge ? m_context.edge(m_edge, &problem) : std::nullopt;
        if (m_edge == 0) {
            text = tr("Click an edge of the model.");
            colour = toneColour(Tone::Warning);
        } else if (!e) {
            text = problem;
            colour = toneColour(Tone::Problem);
        } else {
            const double s = m_reversed ? -1 : 1;
            text = tr("%1 edge %2: x %3, y %4, z %5")
                       .arg(m_reversed ? tr("against") : tr("along"))
                       .arg(m_edge)
                       .arg(shown(s * e->x), shown(s * e->y), shown(s * e->z));
        }
        break;
    }
    default:
        text = tr("As given below.");
        break;
    }
    m_directionText->setText(text);
    QPalette p = m_directionText->palette();
    p.setColor(QPalette::WindowText, colour);
    m_directionText->setPalette(p);
}

void LoadForm::changed()
{
    // As ParaView's Apply: lit when there is something to apply.
    const bool ready = m_kinds->checkedId() >= 0;
    m_apply->setEnabled(ready);
    light(m_apply, ready);
}

void LoadForm::setEdge(int edge)
{
    m_edge = edge;
    m_reversed = false;
    m_lastDirection = Edge;
    m_directions->button(Edge)->setChecked(true);
    showKind();
    changed();
}

bool LoadForm::pending() const { return m_apply->isEnabled(); }

void LoadForm::takeFrom(const LoadForm &other)
{
    if (QAbstractButton *b = m_kinds->button(other.m_kinds->checkedId()))
        b->setChecked(true);
    m_lastDirection = other.m_lastDirection;
    m_reversed = other.m_reversed;
    m_edge = other.m_edge;
    m_placeChosen = other.m_placeChosen;
    if (QAbstractButton *b = m_directions->button(m_lastDirection))
        b->setChecked(true);
    // The same form, so the same fields, by their names.
    // A box's own field has none; its box has its text.
    for (const QLineEdit *from : other.findChildren<QLineEdit *>())
        if (auto *to = from->objectName().isEmpty() ? nullptr : findChild<QLineEdit *>(from->objectName()))
            to->setText(from->text());
    for (const QComboBox *from : other.findChildren<QComboBox *>())
        if (auto *to = from->objectName().isEmpty() ? nullptr : findChild<QComboBox *>(from->objectName())) {
            if (from->currentIndex() < to->count())
                to->setCurrentIndex(from->currentIndex());
            if (from->isEditable())
                to->setCurrentText(from->currentText());
        }
    showKind();
    if (other.pending())
        changed();
}

bool LoadForm::wantsEdge() const { return m_lastDirection == Edge; }

QString LoadForm::place() const { return m_place->currentData().toString(); }

core::LoadChoice LoadForm::choice() const
{
    core::LoadChoice c;
    c.group = m_choice.group;
    c.kind = kind();
    c.direction = core::Direction{};
    c.direction.reversed = m_reversed;
    switch (m_lastDirection) {
    case X:
    case Y:
    case Z:
        c.direction.from = From::Axis;
        c.direction.axis = m_lastDirection - X;
        break;
    case Normal:
        c.direction.from = From::Normal;
        c.direction.number = m_context.firstFace;
        if (m_context.normal)
            if (const auto n = m_context.normal(nullptr))
                c.unit = *n;
        break;
    case Edge:
        c.direction.from = From::Edge;
        c.direction.number = m_edge;
        if (m_context.edge && m_edge > 0)
            if (const auto e = m_context.edge(m_edge, nullptr))
                c.unit = *e;
        break;
    default:
        c.direction.from = From::Components;
        c.direction.reversed = false;
        break;
    }
    c.magnitude = m_size->text().trimmed().toDouble();
    c.around = m_around->text().trimmed().toDouble();
    if (c.kind == Kind::Radiation && m_sees->currentIndex() != 0) {
        c.cavity = m_cavity->currentText().trimmed();
        c.closed = m_sees->currentIndex() == 1;
    }
    c.total = m_per->currentIndex() == 0;
    if (m_context.overTime && isHeat(int(c.kind))) {
        QString why;
        if (byTable(false) || byTable(true))
            (byTable(true) ? c.arounds : c.magnitudes) = m_table->points(&why);
        // A film's other table, given in the file, stays.
        if (c.kind == Kind::Film && m_choice.kind == Kind::Film && !m_choice.arounds.empty() && !m_choice.magnitudes.empty()) {
            if (byTable(true))
                c.magnitudes = m_choice.magnitudes;
            else if (byTable(false))
                c.arounds = m_choice.arounds;
        }
        c.repeats = m_repeats->isChecked();
    }
    if (byShares()) {
        QString why;
        c.shares = m_table->points(&why);
        c.byFrequency = m_context.lags;
        c.repeats = m_repeats->isChecked() && !m_context.lags;
    }
    c.othersHeld = m_others->currentIndex() == 1;
    for (int i = 0; i < 3; ++i)
        c.axes[i] = {core::AxisState::Kind(m_axisState[i]->currentIndex()), m_axisValue[i]->text().trimmed().toDouble()};
    c.components = {m_component[0]->text().trimmed().toDouble(), m_component[1]->text().trimmed().toDouble(),
                    m_component[2]->text().trimmed().toDouble()};
    c.pushesOnly = c.kind == Kind::Elastic && m_pushes->currentIndex() == 1;
    c.lag = m_context.lags ? m_lag->text().trimmed().toDouble() : 0;
    c.along = c.kind == Kind::Elastic && !c.pushesOnly ? m_along->text().trimmed().toDouble() : 0;
    c.through = c.kind == Kind::Force && m_through->currentIndex() == 1;
    c.at = {m_at[0]->text().trimmed().toDouble(), m_at[1]->text().trimmed().toDouble(), m_at[2]->text().trimmed().toDouble()};
    return c;
}

QString LoadForm::problem() const
{
    const int k = m_kinds->checkedId();
    if (k < 0)
        return m_context.mechanical ? tr("choose a support or a load") : tr("choose a temperature, a heat flux, a film, radiation or a heat source");
    auto number = [](const QLineEdit *e, bool blankIsZero) {
        bool ok = false;
        const QString t = e->text().trimmed();
        if (t.isEmpty())
            return blankIsZero;
        t.toDouble(&ok);
        return ok;
    };
    const bool directed = k == int(Kind::Move) || k == int(Kind::Force) || k == int(Kind::Moment) || k == int(Kind::Unbalance);
    if (directed && m_lastDirection == Normal) {
        QString why;
        if (!m_context.normal || !m_context.normal(&why))
            return why.isEmpty() ? tr("the faces have no one normal") : why;
    }
    if (directed && m_lastDirection == Edge) {
        if (m_edge == 0)
            return tr("click an edge of the model first");
        QString why;
        if (!m_context.edge || !m_context.edge(m_edge, &why))
            return why;
    }
    const bool byComponents = directed && m_lastDirection == Components;
    if (byTable(false) || byTable(true) || byShares()) {
        QString why;
        const auto rows = m_table->points(&why);
        if (!why.isEmpty())
            return why;
        if (rows.size() < 2)
            return tr("the table needs two rows or more");
    }
    if (k == int(Kind::HeatSource) && m_context.solids.isEmpty())
        return tr("the mesh does not say which solid these faces are of");
    if (k == int(Kind::Radiation) && m_sees->currentIndex() != 0 && m_cavity->currentText().trimmed().isEmpty())
        return tr("the cavity has no name");
    if ((k == int(Kind::Film) || (k == int(Kind::Radiation) && m_sees->currentIndex() != 1)) && !byTable(true)
        && !number(m_around, false))
        return tr("the temperature around it is not a number");
    if ((directed && !byComponents) || k == int(Kind::Pressure) || k == int(Kind::Bolt) || k == int(Kind::Elastic) || isHeat(k)) {
        if (!byTable(false) && !number(m_size, false))
            return k == int(Kind::Temperature) ? tr("the temperature is not a number")
                   : k == int(Kind::Film)      ? tr("the coefficient is not a number")
                   : k == int(Kind::Elastic)   ? tr("the stiffness is not a number")
                   : k == int(Kind::Radiation) ? tr("the emissivity is not a number")
                                               : tr("the size is not a number");
        if (directed && m_size->text().toDouble() < 0)
            return tr("the size is below 0; Flip turns the direction round");
    }
    if (m_context.lags && (k == int(Kind::Force) || k == int(Kind::Moment) || k == int(Kind::Unbalance) || k == int(Kind::Pressure)) && !number(m_lag, true))
        return tr("how far it lags is not a number");
    if (k == int(Kind::Elastic) && m_pushes->currentIndex() == 0 && !number(m_along, true))
        return tr("the stiffness along the faces is not a number");
    if (k == int(Kind::Axes) || (k == int(Kind::Move) && byComponents))
        for (int i = 0; i < 3; ++i)
            if (m_axisState[i]->currentIndex() == 2 && !number(m_axisValue[i], false))
                return tr("the value for %1 is not a number").arg(QChar('x' + i));
    if ((k == int(Kind::Force) || k == int(Kind::Moment) || k == int(Kind::Unbalance)) && byComponents)
        for (int i = 0; i < 3; ++i)
            if (!number(m_component[i], true))
                return (k == int(Kind::Force) ? tr("the force's %1 is not a number") : k == int(Kind::Unbalance) ? tr("the unbalance's %1 is not a number") : tr("the moment's %1 is not a number")).arg(QChar('x' + i));
    if (k == int(Kind::Force) && m_through->currentIndex() == 1)
        for (int i = 0; i < 3; ++i)
            if (!number(m_at[i], true))
                return tr("the point's %1 is not a number").arg(QChar('x' + i));
    return {};
}

} // namespace gf::gui
