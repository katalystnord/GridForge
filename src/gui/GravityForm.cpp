#include "gui/GravityForm.h"

#include "gui/Icon.h"
#include "gui/MeasuredForm.h"
#include "gui/ShareView.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace gf::gui {

GravityForm::GravityForm(const QJsonObject &entry, const QString &unit, bool shaken, bool shares, std::optional<std::array<double, 2>> range, QWidget *parent)
    : QWidget(parent), m_entry(entry), m_over(range ? "over frequency" : "over time")
{
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    const QJsonObject given = entry["gravity"].toObject();
    for (int i = 0; i < 3; ++i) {
        const QString axis(QChar('x' + i));
        m_component[i] = new QLineEdit(this);
        m_component[i]->setObjectName("component:" + axis);
        m_component[i]->setPlaceholderText("0");
        if (given.contains(axis))
            m_component[i]->setText(QString::number(given[axis].toDouble(), 'g', 12));
        connect(m_component[i], &QLineEdit::returnPressed, this, &GravityForm::apply, Qt::QueuedConnection);  // the form goes with it
        form->addRow(QString("%1 (%2)").arg(axis, unit), m_component[i]);
    }
    auto *note = new QLabel(shaken ? tr("The acceleration of what the part stands on, as if everything in it were pulled the other way; "
                                        "the movement is told against it.")
                                   : tr("The part's own weight pulls along this."),
                            this);
    note->setWordWrap(true);
    form->addRow(note);
    if (range) {
        m_lag = new QLineEdit(this);
        m_lag->setObjectName(QStringLiteral("lag"));
        m_lag->setPlaceholderText(tr("0, in step"));
        m_lag->setToolTip(tr("How far it comes behind a load that lags by nothing: a quarter of the cycle is 90 degrees"));
        if (const double lag = entry["lags by"].toDouble(); lag != 0)
            m_lag->setText(QString::number(lag, 'g', 12));
        connect(m_lag, &QLineEdit::returnPressed, this, &GravityForm::apply, Qt::QueuedConnection);
        form->addRow(tr("Lags by (degrees)"), m_lag);
    }
    if (shares || range) {
        m_varies = new QComboBox(this);
        m_varies->setObjectName(QStringLiteral("loadVaries"));
        m_varies->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_varies->setMinimumContentsLength(10);
        m_varies->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_varies->addItems({range ? tr("The same at every frequency") : tr("All of it, at once and for good"), tr("By a table")});
        if (range)
            m_varies->addItem(tr("Random, in g\u00b2/Hz"));
        form->addRow(range ? tr("Over frequency") : tr("Over time"), m_varies);
        m_table = new ShareView(this);
        if (range)
            m_table->setByFrequency();
        form->addRow(m_table);
        m_repeats = new QCheckBox(tr("Again and again"), this);
        m_repeats->setObjectName(QStringLiteral("loadRepeats"));
        m_repeats->setChecked(entry["repeats"].toBool());
        form->addRow(m_repeats);
        std::vector<std::array<double, 2>> points;
        const bool random = range && entry.contains("random");
        for (const QJsonValue &pair : entry[random ? QString("random") : m_over].toArray())
            points.push_back({pair[0].toDouble(), pair[1].toDouble()});
        m_varies->setCurrentIndex(points.empty() ? 0 : random ? 2 : 1);
        m_table->setPoints(!points.empty() ? points
                           : range         ? std::vector<std::array<double, 2>>{{(*range)[0], 1}, {(*range)[1], 1}}
                                           : std::vector<std::array<double, 2>>{{0, 0}, {0.005, 1}, {0.01, 0}});
        if (random)
            m_table->setSpectrum();
        auto show = [this, form, timed = !range] {
            form->setRowVisible(m_table, m_varies->currentIndex() >= 1);
            if (m_lag)
                form->setRowVisible(m_lag, m_varies->currentIndex() != 2);
            form->setRowVisible(m_repeats, timed && m_varies->currentIndex() == 1);
        };
        show();
        connect(m_varies, &QComboBox::currentIndexChanged, this, show);
        if (range)  // shares are no levels: each begins anew, or as it was given
            connect(m_varies, &QComboBox::currentIndexChanged, this, [this, given = points, random, ends = *range](int now) {
                if (now == 0)
                    return;
                now == 2 ? m_table->setSpectrum() : m_table->setByFrequency();
                const double level = now == 2 ? 0.01 : 1;
                m_table->setPoints(!given.empty() && random == (now == 2) ? given : std::vector<std::array<double, 2>>{{ends[0], level}, {ends[1], level}});
            });
        connect(m_table, &ShareView::pasteRefused, this, &GravityForm::refused);
    }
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
    connect(apply, &QPushButton::clicked, this, &GravityForm::apply);
    connect(remove, &QPushButton::clicked, this, &GravityForm::removeClicked);
}

void GravityForm::apply()
{
    QJsonObject gravity;
    for (int i = 0; i < 3; ++i) {
        const QString axis(QChar('x' + i)), text = m_component[i]->text().trimmed();
        bool number = false;
        const double value = text.toDouble(&number);
        if (!text.isEmpty() && !number) {
            emit refused(tr("%1 is not a number").arg(axis));
            return;
        }
        if (value != 0)
            gravity[axis] = value;
    }
    if (gravity.isEmpty()) {
        emit refused(tr("an acceleration of 0 does nothing"));
        return;
    }
    QJsonObject entry = m_entry;
    entry["gravity"] = gravity;
    if (m_lag) {
        bool number = false;
        const QString text = m_lag->text().trimmed();
        const double lag = text.toDouble(&number);
        if (!text.isEmpty() && !number) {
            emit refused(tr("how far it lags is not a number"));
            return;
        }
        entry.remove("lags by");
        if (lag != 0 && m_varies->currentIndex() != 2)
            entry["lags by"] = lag;
    }
    entry.remove(m_over);
    entry.remove("random");
    entry.remove("repeats");
    if (m_varies && m_varies->currentIndex() >= 1) {
        QString why;
        const auto rows = m_table->points(&why);
        if (!why.isEmpty() || rows.size() < 2) {
            emit refused(why.isEmpty() ? tr("the table needs two rows or more") : why);
            return;
        }
        QJsonArray table;
        for (const auto &[time, share] : rows)
            table.append(QJsonArray{time, share});
        entry[m_varies->currentIndex() == 2 ? QString("random") : m_over] = table;
        if (m_repeats->isChecked() && m_over == "over time")
            entry["repeats"] = true;
    }
    emit applied(entry);
}

} // namespace gf::gui
