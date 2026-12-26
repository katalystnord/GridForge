#include "gui/CompareForm.h"
#include "gui/MeasuredForm.h"

#include "core/StudyEdit.h"
#include "gui/Icon.h"

#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>

#include <array>

namespace gf::gui {

CompareForm::CompareForm(const Context &context, QWidget *parent)
    : QWidget(parent), m_context(context)
{
    const bool kept = !context.id.isEmpty();
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    auto *fileRow = new QWidget(this);
    auto *fileLayout = new QHBoxLayout(fileRow);
    fileLayout->setContentsMargins(0, 0, 0, 0);
    auto *file = new QLineEdit(context.file, fileRow);
    file->setObjectName(QStringLiteral("testFile"));
    file->setPlaceholderText(tr("TenSense's analysed curve, a .vtp"));
    file->setEnabled(!kept);  // a kept comparison's curve is in the study's inputs
    auto *choose = new QPushButton(tr("Choose..."), fileRow);
    choose->setEnabled(!kept);
    fileLayout->addWidget(file, 1);
    fileLayout->addWidget(choose);
    form->addRow(tr("Test"), fileRow);
    connect(choose, &QPushButton::clicked, this, [this, file] {
        const QString f = QFileDialog::getOpenFileName(this, tr("A test's curve"), m_context.folder,
                                                       tr("TenSense curves (*.vtp)"));
        if (!f.isEmpty())
            file->setText(f);
    });
    // Where the force acts: a group of faces.
    auto *group = new QComboBox(this);
    group->setObjectName(QStringLiteral("forceOn"));
    group->addItems(context.faceGroups);
    if (kept)
        group->setCurrentText(context.forceOn);
    form->addRow(tr("Force on"), group);
    // The extensometer: two points of the part as it was made.
    auto *from = new QLineEdit(context.gaugeFrom, this), *to = new QLineEdit(context.gaugeTo, this);
    from->setObjectName(QStringLiteral("gaugeFrom"));
    to->setObjectName(QStringLiteral("gaugeTo"));
    from->setPlaceholderText(tr("x, y, z"));
    to->setPlaceholderText(tr("x, y, z"));
    form->addRow(tr("Extensometer from"), from);
    form->addRow(tr("to"), to);
    auto *share = new QSpinBox(this);
    share->setObjectName(QStringLiteral("modelShare"));
    share->setRange(1, 64);
    share->setPrefix(tr("1/"));
    share->setValue(context.modelShare);
    share->setToolTip(tr("The model's part of the test piece by symmetry (a quarter: 1/4); its force is taken that "
                         "many times"));
    form->addRow(tr("Model is"), share);
    auto *buttons = new QWidget(this);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *apply = new QPushButton(icon("pqApply"), kept ? tr("Apply") : tr("Compare"), buttons);
    apply->setObjectName(QStringLiteral("applyCompare"));
    row->addWidget(apply);
    if (kept) {
        auto *remove = new QPushButton(icon("pqDelete"), tr("Remove comparison"), buttons);
        remove->setObjectName(QStringLiteral("removeCompare"));
        row->addWidget(remove);
        connect(remove, &QPushButton::clicked, this, [this] {
            QString error;
            if (!core::removeComparison(m_context.folder, m_context.id, &error)) {
                emit problem(tr("Cannot remove the comparison: %1").arg(error));
                return;
            }
            emit edited(tr("Comparison %1 taken out of the study").arg(m_context.id), QString());
        });
    }
    row->addStretch();
    form->addRow(buttons);
    connect(apply, &QPushButton::clicked, this, [this, file, group, from, to, share] {
        auto point = [](const QString &text, std::array<double, 3> *out) {
            const QStringList xyz = text.split(',');
            bool ok = xyz.size() == 3;
            for (int d = 0; ok && d < 3; ++d)
                (*out)[d] = xyz[d].trimmed().toDouble(&ok);
            return ok;
        };
        std::array<double, 3> a{}, b{};
        if (!point(from->text(), &a) || !point(to->text(), &b)) {
            emit problem(tr("Cannot compare: the gauge's points are each x, y, z"));
            return;
        }
        const QString id = m_context.id;
        QString error, kept = id;
        const bool done = id.isEmpty()
                              ? core::addComparison(m_context.folder, file->text().trimmed(), group->currentText(), a,
                                                    b, share->value(), &kept, &error)
                              : core::setComparison(m_context.folder, id, group->currentText(), a, b, share->value(),
                                                    &error);
        if (!done) {
            emit problem(tr("Cannot compare: %1").arg(error));
            return;
        }
        emit edited(id.isEmpty() ? tr("Comparison %1 kept in the study; it runs again with every solve").arg(kept)
                                 : tr("Comparison %1 changed").arg(kept),
                    "compare:" + kept);
    });
}

} // namespace gf::gui
