#include "gui/StepForms.h"
#include "gui/MeasuredForm.h"
#include "gui/WrapLayout.h"

#include "core/StudyEdit.h"
#include "gui/Icon.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStyle>

namespace gf::gui {

QString proposedStepName(const QStringList &names)
{
    for (int n = int(names.size()) + 1;; ++n) {
        const QString candidate = QCoreApplication::translate("gf::gui::NewStepForm", "Step %1").arg(n);
        if (!names.contains(candidate))
            return candidate;
    }
}

NewStepForm::NewStepForm(const Context &context, QWidget *parent)
    : QWidget(parent), m_context(context)
{
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    // A name not taken, to keep or change.
    auto *name = new QLineEdit(proposedStepName(context.names), this);
    name->setObjectName(QStringLiteral("stepName"));
    form->addRow(tr("Name"), name);
    auto *kind = new QComboBox(this);
    kind->setObjectName(QStringLiteral("stepKind"));
    kind->addItem(tr("Static"), QStringLiteral("static"));
    kind->addItem(tr("Buckling"), QStringLiteral("buckle"));
    kind->addItem(tr("Natural frequencies"), QStringLiteral("frequency"));
    kind->addItem(tr("Frequency response"), core::kFrequencyResponse);
    kind->addItem(tr("Response over time"), core::kResponseOverTime);
    kind->addItem(tr("Impact"), core::kImpact);
    kind->addItem(tr("Heat"), QStringLiteral("heat"));
    kind->addItem(tr("Thermal stress"), QStringLiteral("thermal stress"));
    kind->addItem(tr("Flow"), QStringLiteral("flow"));
    kind->addItem(tr("Electric field"), core::kElectricField);
    kind->addItem(tr("Electric current"), core::kElectricCurrent);
    kind->addItem(tr("Magnetic field"), core::kMagneticField);
    kind->addItem(tr("Acoustic resonance"), core::kAcousticResonance);
    kind->addItem(tr("Piezoelectric"), core::kPiezo);
    kind->addItem(tr("Piezoelectric resonance"), core::kPiezoResonance);
    form->addRow(tr("Kind"), kind);
    auto *about = new QLabel(this);
    about->setWordWrap(true);
    form->addRow(about);
    auto explain = [about, kind] {
        if (kind->currentData().toString() == "flow") {
            about->setText(tr("Flow: the flow of the fluid that fills the part, steady and laminar until its Properties say over time, turbulent or both. It becomes the "
                              "study's one step; the mesh gets straight edges and the solve goes to OpenFOAM. Its "
                              "inlets and outlets are set on faces after."));
            return;
        }
        if (kind->currentData().toString() == core::kElectricField) {
            about->setText(tr("Electric field: the field between conductors held at given potentials, in what fills the part: empty "
                              "space, air, an insulator. It gives the capacitance, the charges and where the field is strongest. The "
                              "study's one step; the solve goes to openCFS. The conductors themselves are not meshed. What fills "
                              "each solid needs a relative permittivity."));
            return;
        }
        if (kind->currentData().toString() == core::kAcousticResonance) {
            about->setText(tr("Acoustic resonance: the frequencies the air, or another fluid, in a space rings at by itself, and where its sound "
                              "is loud at each. The part is the space, not what is round it; its faces are rigid walls, and some may be open. "
                              "The study's one step; the solve goes to openCFS. What fills it needs a speed of sound."));
            return;
        }
        if (kind->currentData().toString() == core::kPiezo) {
            about->setText(tr("Piezoelectric: how far a part of piezoelectric ceramic, alone or bonded to metal, moves under a voltage, and the "
                              "voltage or the charge it gives when pressed. The study's one step; the solve goes to openCFS. Each ceramic "
                              "solid is poled along a direction and has electrodes; the part is held as in a static step."));
            return;
        }
        if (kind->currentData().toString() == core::kPiezoResonance) {
            about->setText(tr("Piezoelectric resonance: the frequencies a part of piezoelectric ceramic, alone or bonded to metal, rings at. They "
                              "differ with its electrodes joined and unconnected. The study's one step; the solve goes to openCFS. Every "
                              "other material needs a density."));
            return;
        }
        if (kind->currentData().toString() == core::kMagneticField) {
            about->setText(tr("Magnetic field: a steady current through what conducts, and the magnetic field it makes in all of it, the air "
                              "around too. It gives the inductance, the field's energy and where the field is strongest. The study's one "
                              "step; the solve goes to openCFS. The air is a solid of the part's: let it reach several times the coil's size, "
                              "and the conductor reach its outside, where the current enters and leaves. Every material needs a relative "
                              "permeability, 1 for air and copper, and the conductor an electrical conductivity."));
            return;
        }
        if (kind->currentData().toString() == core::kElectricCurrent) {
            about->setText(tr("Electric current: the steady current through what conducts, between faces held at a potential or given a "
                              "current; every other face is insulated. It gives the resistance, the current density and the heat made. "
                              "The study's one step; the solve goes to openCFS. Every material needs an electrical conductivity."));
            return;
        }
        if (kind->currentData().toString() == "heat") {
            about->setText(tr("Heat: the temperatures the part settles at; over time, once its Properties say so. The study's one step. Its faces are held at "
                              "a temperature, heated or cooled by a film or radiation; every other face is insulated. Every "
                              "material needs a thermal conductivity."));
            return;
        }
        if (kind->currentData().toString() == "thermal stress") {
            about->setText(tr("Thermal stress: the temperatures the part settles at, or as they change over time, then the stress its expansion "
                              "causes where it is held. The study's one step; it takes supports and forces too. Every "
                              "material needs a thermal conductivity and expansion."));
            return;
        }
        if (kind->currentData().toString() == core::kFrequencyResponse) {
            about->setText(tr("Frequency response: how far the part swings, and its stress, when its loads come and go at each "
                              "frequency of a range. The study's last step: loads given in steps before it change how the part rings, "
                              "and the swing is told by itself. Its loads are the most they reach; gravity is the "
                              "acceleration of what it stands on, shaken. Every material needs a density. Its damping "
                              "decides how high a resonance goes: it starts at 2 % of critical, so set your own in its "
                              "Properties."));
            return;
        }
        if (kind->currentData().toString() == core::kResponseOverTime) {
            about->setText(tr("Response over time: how the part swings from rest, and its stress, when its loads come and go as their "
                              "tables say: a knock, a shock, a load let go. The study's last step: loads given in steps before it change how "
                              "the part rings, and the swing is told by itself. What it stands on is shaken by "
                              "an acceleration, added in its Properties. Every material needs a density. It is linear: the "
                              "movements are to be small, and nothing hits anything."));
            return;
        }
        if (kind->currentData().toString() == core::kImpact) {
            about->setText(tr("Impact: parts that hit each other, each at the speed it has as it starts: how hard, for how long, the "
                              "stress on the way and how they go on after. The study's one step. The faces that meet are a "
                              "contact pair; every material needs a density, and dents for good where it has a plastic curve. "
                              "It is for short events, thousandths of a second: the time to solve grows with how long it is followed."));
            return;
        }
        if (kind->currentData().toString() == "frequency") {
            about->setText(tr("Natural frequencies, after the last step and the last of all: the lowest frequencies "
                              "the part rings at by itself, and each mode's shape. The supports hold in it; loads are "
                              "no part of it, unless its Preload is set to yes: a part pulled or spun then rings higher, one "
                              "pressed lower. Every material needs a density."));
            return;
        }
        about->setText(kind->currentData().toString() == "buckle"
                           ? tr("Buckling, after the last step and the last of all: the factors its own loads are "
                                "multiplied by to buckle, and each mode's shape. The supports hold in it; earlier "
                                "loads are no part of it.")
                           : tr("Static, after the last step. What it sets stays for the steps after it; its "
                                "Properties say whether it replaces what came before."));
    };
    explain();
    connect(kind, &QComboBox::currentIndexChanged, this, explain);
    auto *apply = new QPushButton(icon("pqApply"), tr("Add step"), this);
    apply->setObjectName(QStringLiteral("applyStep"));
    form->addRow(apply);
    auto add = [this, name, kind] {
        const QString named = name->text().trimmed();
        const QString k = kind->currentData().toString();
        QString error;
        if (!core::addStep(m_context.folder, named, &error, k)) {
            emit problem(tr("Cannot add the step: %1").arg(error));
            return;
        }
        // A flow becomes the study's one step; any other goes after the last.
        const bool heat = k == "heat" || k == "thermal stress", swings = k == core::kResponseOverTime,
                   response = k == core::kFrequencyResponse || swings;
        // Where it went: last, or before what shakes the part.
        const std::vector<core::AnalysisStep> now = core::readStudy(m_context.folder, &error).setup.steps;
        const auto it = std::find_if(now.begin(), now.end(), [&](const core::AnalysisStep &st) { return st.name == named; });
        const qsizetype at = it == now.end() ? 0 : it - now.begin();
        const bool alone = now.size() == 1;
        const QString key = QString("step:%1").arg(at);
        if (k == "flow")
            emit edited(tr("The study is a flow now, its one step %1: the mesh has straight edges and the solve goes "
                           "to OpenFOAM. Pick the inlet's faces next.")
                            .arg(named),
                        key);
        else if (k == core::kElectricField)
            emit edited(tr("%1 is the study's one step now, and the solve goes to openCFS. Pick a conductor's faces next, and give "
                           "their potential.").arg(named),
                        key);
        else if (k == core::kElectricCurrent || k == core::kMagneticField)
            emit edited(tr("%1 is the study's one step now, and the solve goes to openCFS. Pick the faces the current leaves by next, "
                           "and hold them at 0 V, ground.").arg(named),
                        key);
        else if (k == core::kPiezo || k == core::kPiezoResonance)
            emit edited(tr("%1 is the study's one step now, and the solve goes to openCFS. Choose the ceramic next: Study, Add Material.").arg(named),
                        key);
        else if (k == core::kAcousticResonance)
            emit edited(tr("%1 is the study's one step now, its 10 lowest resonances, and the solve goes to openCFS. Pick the faces open "
                           "to the air next; with none it is a closed space.").arg(named),
                        key);
        else if (heat)
            emit edited(tr("%1 is the study's one step now. Pick a face next, and hold it at a temperature.").arg(named),
                        key);
        else if (k == core::kImpact)
            emit edited(tr("%1 is the study's one step now, followed for 0.0002 s: set your own in its Properties, and which part moves and "
                           "how fast. The faces that meet need a contact pair: Study, Add Contact.").arg(named),
                        key);
        else if (response && !alone)
            emit edited(tr("%1 follows the loads before it, %2 at 2 % damping: set your own in its Properties. Pick a face next, and "
                           "give it the load that shakes it.").arg(named, swings ? tr("over 0.1 s") : tr("from 10 to 1000 Hz")),
                        key);
        else if (swings)
            emit edited(tr("%1 is the study's one step now, over 0.1 s at 2 % damping: set your own in its Properties. "
                           "Pick a face next, and give it the load that shakes it.").arg(named),
                        key);
        else if (response)
            emit edited(tr("%1 is the study's one step now, from 10 to 1000 Hz at 2 % damping: set your own in its Properties. "
                           "Pick a face next, and give it the load that shakes it.").arg(named),
                        key);
        else
            emit edited(at + 1 < qsizetype(now.size()) ? tr("Step %1 added before %2, which now shakes the part as its loads leave it").arg(named, now.back().name)
                                                       : tr("Step %1 added, after the last").arg(named),
                        key);
    };
    connect(apply, &QPushButton::clicked, this, add);
    connect(name, &QLineEdit::returnPressed, this, add, Qt::QueuedConnection);  // the form goes with it
    name->setFocus();
    name->selectAll();
}

StepEditForm::StepEditForm(const Context &context, QWidget *parent)
    : QWidget(parent), m_context(context)
{
    const int index = context.index, count = context.count;
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    // A step renamed, moved among the others, or deleted with its loads.
    auto *name = new QLineEdit(context.name, this);
    name->setObjectName(QStringLiteral("stepRename"));
    form->addRow(tr("New name"), name);
    auto *buttons = new QWidget(this);
    auto *row = new WrapLayout(buttons);  // in one line they pushed the form past the panel's edge
    auto *rename = new QPushButton(icon("pqApply"), tr("Rename"), buttons);
    rename->setObjectName(QStringLiteral("renameStep"));
    auto *up = new QPushButton(style()->standardIcon(QStyle::SP_ArrowUp), tr("Earlier"), buttons);
    up->setObjectName(QStringLiteral("stepEarlier"));
    up->setToolTip(tr("Before the step above it; what a step sets stays for the steps after it"));
    up->setEnabled(index > 0);
    auto *down = new QPushButton(style()->standardIcon(QStyle::SP_ArrowDown), tr("Later"), buttons);
    down->setObjectName(QStringLiteral("stepLater"));
    down->setToolTip(tr("After the step below it; what a step sets stays for the steps after it"));
    down->setEnabled(index + 1 < count);
    auto *remove = new QPushButton(icon("pqDelete"), tr("Delete step"), buttons);
    remove->setObjectName(QStringLiteral("deleteStep"));
    remove->setToolTip(count > 1 ? tr("The step and its own loads and supports") : tr("A study needs at least one step"));
    remove->setEnabled(count > 1);
    row->addWidget(rename);
    row->addWidget(up);
    row->addWidget(down);
    row->addWidget(remove);
    form->addRow(buttons);
    if (context.shaken) {
        // One mode at a time, as Ansys' MDAMP and Abaqus' *MODAL DAMPING take them.
        auto *own = new QWidget(this);
        auto *line = new QHBoxLayout(own);
        line->setContentsMargins(0, 0, 0, 0);
        auto *mode = new QLineEdit(own), *share = new QLineEdit(own);
        mode->setObjectName(QStringLiteral("dampedMode"));
        mode->setPlaceholderText(tr("mode"));
        mode->setToolTip(tr("Counted from 1, the lowest; the natural frequencies are in Messages once solved"));
        share->setObjectName(QStringLiteral("dampingOfMode"));
        share->setPlaceholderText(tr("damping"));
        share->setToolTip(tr("Of critical, 2 % is 0.02; blank: the step's own again"));
        auto *set = new QPushButton(tr("Set"), own);
        set->setObjectName(QStringLiteral("setDampingOfMode"));
        line->addWidget(mode, 1);
        line->addWidget(share, 2);
        line->addWidget(set);
        for (QLineEdit *e : {mode, share})
            e->setMinimumWidth(48);
        form->addRow(new QLabel(tr("One mode's damping"), this));
        form->addRow(own);
        if (!context.damping.empty()) {
            QStringList each;
            for (const auto &[m, z] : context.damping)
                each << tr("mode %1: %2").arg(m).arg(z);
            auto *now = new QLabel(tr("%1; the others the step's own").arg(each.join(", ")), this);
            now->setObjectName(QStringLiteral("dampingByMode"));
            now->setWordWrap(true);
            form->addRow(now);
        }
        auto write = [this, mode, share] {
            bool whole = false, number = true;
            const int m = mode->text().trimmed().toInt(&whole);
            const QString typed = share->text().trimmed();
            const double z = typed.isEmpty() ? 0 : typed.toDouble(&number);
            QString error = !whole ? tr("the mode is not a whole number") : !number ? tr("the damping is not a number") : QString();
            if (!error.isEmpty()
                || !core::setDampingOfMode(m_context.folder, m_context.index, m, typed.isEmpty() ? std::nullopt : std::optional<double>(z), &error)) {
                emit problem(tr("Cannot set the damping: %1").arg(error));
                return;
            }
            emit edited(typed.isEmpty() ? tr("Mode %1 has the step's own damping").arg(m) : tr("Mode %1 has a damping of %2").arg(m).arg(z),
                        QString("step:%1").arg(m_context.index));
        };
        connect(set, &QPushButton::clicked, this, write);
        connect(share, &QLineEdit::returnPressed, this, write, Qt::QueuedConnection);  // the form goes with it
    }
    if (context.shaken) {
        // As a test gives it: the damping at two of the natural frequencies.
        auto *two = new QWidget(this);
        auto *grid = new QGridLayout(two);
        grid->setContentsMargins(0, 0, 0, 0);
        std::array<QLineEdit *, 4> at{};
        for (size_t k = 0; k < 4; ++k) {
            at[k] = new QLineEdit(two);
            at[k]->setObjectName(QString("dampingLaw%1").arg(k));
            at[k]->setPlaceholderText(k % 2 ? tr("damping") : tr("Hz"));
            at[k]->setMinimumWidth(48);
            grid->addWidget(at[k], int(k / 2), int(k % 2));
        }
        auto *set = new QPushButton(tr("Set"), two);
        set->setObjectName(QStringLiteral("setDampingLaw"));
        set->setToolTip(tr("Every mode is then damped by the mass and the stiffness (Rayleigh's damping), so that these two get what was measured; "
                           "a value typed at Damping, of critical takes it back"));
        grid->addWidget(set, 1, 2);
        form->addRow(new QLabel(tr("Damping measured at two frequencies"), this));
        form->addRow(two);
        if (context.law) {
            auto *now = new QLabel(tr("By mass, %1 1/s, and stiffness, %2 s").arg(context.law->mass, 0, 'g', 4).arg(context.law->stiffness, 0, 'g', 4), this);
            now->setObjectName(QStringLiteral("dampingLaw"));
            now->setWordWrap(true);
            form->addRow(now);
        }
        connect(set, &QPushButton::clicked, this, [this, at] {
            std::array<double, 4> v{};
            bool number = true;
            for (size_t k = 0; k < 4 && number; ++k)
                v[k] = at[k]->text().trimmed().toDouble(&number);
            QString error = number ? QString() : tr("two frequencies, each with its damping, as numbers");
            if (!number || !core::setDampingLaw(m_context.folder, m_context.index, v[0], v[1], v[2], v[3], &error)) {
                emit problem(tr("Cannot set the damping: %1").arg(error));
                return;
            }
            emit edited(tr("Damped by mass and stiffness: %1 at %2 Hz, %3 at %4 Hz").arg(v[1]).arg(v[0]).arg(v[3]).arg(v[2]),
                        QString("step:%1").arg(m_context.index));
        });
    }
    if (context.starts) {
        // Which part moves as it starts: a group of solids and its velocity.
        auto *who = new QComboBox(this);
        who->setObjectName(QStringLiteral("movingGroup"));
        who->addItems(context.solids);
        who->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        who->setMinimumContentsLength(10);
        form->addRow(new QLabel(tr("Moving as it starts"), this));
        form->addRow(who);
        auto *ways = new QWidget(this);
        auto *line = new QHBoxLayout(ways);
        line->setContentsMargins(0, 0, 0, 0);
        std::array<QLineEdit *, 3> speed;
        for (int d = 0; d < 3; ++d) {
            speed[size_t(d)] = new QLineEdit(ways);
            speed[size_t(d)]->setObjectName(QString("moving%1").arg(QChar('X' + d)));
            speed[size_t(d)]->setPlaceholderText(QString(QChar('x' + d)));
            speed[size_t(d)]->setMinimumWidth(48);
            speed[size_t(d)]->setToolTip(tr("How fast along %1, in %2; blank: not at all").arg(QChar('x' + d)).arg(context.speedUnit));
            line->addWidget(speed[size_t(d)], 1);
        }
        form->addRow(new QLabel(tr("Its velocity, %1").arg(context.speedUnit), this));
        form->addRow(ways);
        auto show = [this, who, speed] {
            const auto it = m_context.moving.find(who->currentText());
            for (size_t d = 0; d < 3; ++d)
                speed[d]->setText(it == m_context.moving.end() || it->second[d] == 0 ? QString() : QString::number(it->second[d], 'g', 12));
        };
        if (!context.moving.empty())
            who->setCurrentText(context.moving.begin()->first);
        show();
        connect(who, &QComboBox::activated, this, show);
        auto *set = new QPushButton(icon("pqApply"), tr("Set velocity"), this);
        set->setObjectName(QStringLiteral("setMoving"));
        set->setEnabled(!context.solids.isEmpty());
        set->setToolTip(context.solids.isEmpty() ? tr("Give the parts their materials first: each is then a group of its own to choose here")
                                                 : tr("All blank: it stands still"));
        form->addRow(set);
        auto write = [this, who, speed] {
            std::array<double, 3> v{};
            QString error;
            for (size_t d = 0; d < 3 && error.isEmpty(); ++d)
                if (const QString typed = speed[d]->text().trimmed(); !typed.isEmpty()) {
                    bool ok = false;
                    v[d] = typed.toDouble(&ok);
                    if (!ok)
                        error = tr("%1 is not a number").arg(typed);
                }
            const QString group = who->currentText();
            if (!error.isEmpty() || !core::setMoving(m_context.folder, m_context.index, group, v, &error)) {
                emit problem(tr("Cannot set the velocity: %1").arg(error));
                return;
            }
            emit edited(v == std::array<double, 3>{} ? tr("%1 stands still as %2 starts").arg(group, m_context.name)
                                                     : tr("%1 is moving as %2 starts").arg(group, m_context.name),
                        QString("step:%1").arg(m_context.index));
        };
        connect(set, &QPushButton::clicked, this, write);
        for (QLineEdit *e : speed)
            connect(e, &QLineEdit::returnPressed, this, write, Qt::QueuedConnection);  // the form goes with it
    }
    if (context.gravity > 0) {
        auto *gravity = new QPushButton(icon("FEM_ConstraintSelfWeight"), context.shaken ? tr("Shake what it stands on") : tr("Add gravity"), this);
        gravity->setObjectName(QStringLiteral("addGravity"));
        gravity->setToolTip(context.shaken ? tr("An acceleration of what the part stands on; the movement is then told against it")
                                           : tr("The part's own weight, on every solid"));
        form->addRow(gravity);
        connect(gravity, &QPushButton::clicked, this, [this] {
            QString error;
            const QString now = core::addItem(m_context.folder, QString("step:%1").arg(m_context.index),
                                              QJsonObject{{"gravity", QJsonObject{{"z", -m_context.gravity}}}}, &error);
            if (now.isEmpty())
                emit problem(tr("Cannot add it: %1").arg(error));
            else
                emit edited(m_context.shaken ? tr("%1 is shaken by 1 g along z: set your own in its Properties").arg(m_context.name)
                                             : tr("Gravity added to %1, 1 g along -z: turn it in its Properties if z is not up").arg(m_context.name),
                            now);
        });
    }

    if (context.gravity > 0 && context.spins) {
        auto *spin = new QPushButton(icon("FEM_ConstraintSelfWeight"), tr("Add spinning"), this);
        spin->setObjectName(QStringLiteral("addSpin"));
        spin->setToolTip(tr("Solids turning at a steady speed about an axis, as a rotor does"));
        form->addRow(spin);
        connect(spin, &QPushButton::clicked, this, [this] {
            QString error;
            const QJsonObject start{{"rpm", 1000}, {"axis", QJsonObject{{"z", 1}}}, {"at", QJsonObject{{"x", 0}, {"y", 0}, {"z", 0}}}};
            const QString now = core::addItem(m_context.folder, QString("step:%1").arg(m_context.index), QJsonObject{{"spin", start}}, &error);
            if (now.isEmpty())
                emit problem(tr("Cannot add it: %1").arg(error));
            else
                emit edited(tr("%1 turns the part at 1000 rpm about z: set your own speed and axis in its Properties").arg(m_context.name), now);
        });
    }

    auto doRename = [this, name] {
        const QString to = name->text().trimmed();
        if (to == m_context.name)
            return;
        QString error;
        if (!core::renameStep(m_context.folder, m_context.index, to, &error)) {
            emit problem(tr("Cannot rename %1: %2").arg(m_context.name, error));
            return;
        }
        emit edited(tr("Step %1 renamed %2").arg(m_context.name, to), QString("step:%1").arg(m_context.index));
    };
    connect(rename, &QPushButton::clicked, this, doRename);
    connect(name, &QLineEdit::returnPressed, this, doRename, Qt::QueuedConnection);
    auto doMove = [this](int to) {
        QString error;
        if (!core::moveStep(m_context.folder, m_context.index, to, &error)) {
            emit problem(tr("Cannot move %1: %2").arg(m_context.name, error));
            return;
        }
        emit edited(tr("Step %1 moved to place %2 of %3; what it sets now stays from there on")
                        .arg(m_context.name)
                        .arg(to + 1)
                        .arg(m_context.count),
                    QString("step:%1").arg(to));
    };
    connect(up, &QPushButton::clicked, this, [doMove, index] { doMove(index - 1); });
    connect(down, &QPushButton::clicked, this, [doMove, index] { doMove(index + 1); });
    connect(remove, &QPushButton::clicked, this, [this] {
        QString error;
        if (!core::deleteStep(m_context.folder, m_context.index, &error)) {
            emit problem(tr("Cannot delete %1: %2").arg(m_context.name, error));
            return;
        }
        QStringList own;
        if (const int n = m_context.loads)
            own << (n == 1 ? tr("1 load") : tr("%1 loads").arg(n));
        if (const int n = m_context.supports)
            own << (n == 1 ? tr("1 support") : tr("%1 supports").arg(n));
        emit edited(own.isEmpty() ? tr("Step %1 deleted").arg(m_context.name)
                                  : tr("Step %1 deleted, with its %2").arg(m_context.name, own.join(tr(" and "))),
                    QString());
    });
}

} // namespace gf::gui
