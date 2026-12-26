#include "gui/GroupForm.h"
#include "gui/MeasuredForm.h"

#include "gui/Icon.h"
#include "gui/Tone.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPalette>
#include <QPushButton>
#include <QStringList>

namespace gf::gui {

QString facesText(const std::vector<int> &faces)
{
    QStringList n;
    for (int f : faces)
        n << QString::number(f);
    return (faces.size() == 1 ? QStringLiteral("face ") : QStringLiteral("faces ")) + n.join(", ");
}

QString solidsText(const std::vector<int> &solids)
{
    QStringList n;
    for (int v : solids)
        n << QString::number(v);
    return (solids.size() == 1 ? QStringLiteral("solid ") : QStringLiteral("solids ")) + n.join(", ");
}

GroupForm::GroupForm(const Context &context, QWidget *parent)
    : QWidget(parent), m_context(context)
{
    const QString group = context.group;
    const QString selectThis = "group:" + group;
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);

    // Its name changed (followed wherever the study uses it), or the group
    // deleted if nothing does.
    auto *name = new QLineEdit(group, this);
    name->setObjectName(QStringLiteral("groupRename"));
    form->addRow(tr("New name"), name);
    auto *buttons = new QWidget(this);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *rename = new QPushButton(icon("pqApply"), tr("Rename"), buttons);
    rename->setObjectName(QStringLiteral("renameGroup"));
    auto *remove = new QPushButton(icon("pqDelete"), tr("Delete group"), buttons);
    remove->setObjectName(QStringLiteral("deleteGroup"));
    remove->setToolTip(tr("Only a group no support, load or material uses"));
    row->addWidget(rename);
    row->addWidget(remove);
    row->addStretch();
    form->addRow(buttons);

    // A finer mesh on a group of faces (the mesh step's "refine"): its
    // largest element there; empty, as the rest of the mesh.
    if (context.finerShown) {
        const QString unit = context.unit;
        auto *finer = new QLineEdit(context.finer > 0 ? QString::number(context.finer) : QString(), this);
        finer->setObjectName(QStringLiteral("finerMesh"));
        finer->setPlaceholderText(tr("as the rest of the mesh"));
        finer->setMinimumWidth(60);
        finer->setToolTip(tr("The largest element on this group's faces, finer than the rest of the mesh"));
        auto *finerRow = new QWidget(this);
        auto *finerLayout = new QHBoxLayout(finerRow);
        finerLayout->setContentsMargins(0, 0, 0, 0);
        finerLayout->addWidget(finer);
        finerLayout->addWidget(new QLabel(unit, finerRow));
        auto *setFiner = new QPushButton(icon("pqApply"), tr("Set"), finerRow);
        setFiner->setObjectName(QStringLiteral("applyFinerMesh"));
        finerLayout->addWidget(setFiner);
        form->addRow(tr("Mesh finer here"), finerRow);
        auto doFiner = [this, finer, group, unit, selectThis] {
            bool ok = true;
            const QString text = finer->text().trimmed();
            const double size = text.isEmpty() ? 0 : text.toDouble(&ok);
            QString error;
            if (!ok || !core::setFinerMesh(m_context.folder, group, size, &error)) {
                emit problem(tr("Cannot mesh %1 finer: %2").arg(group, ok ? error : tr("%1 is not a size").arg(text)));
                return;
            }
            emit edited(size > 0 ? tr("%1 meshed finer: %2 %3").arg(group, QString::number(size), unit)
                                 : tr("%1 meshed as the rest").arg(group),
                        selectThis);
        };
        connect(setFiner, &QPushButton::clicked, this, doFiner);
        connect(finer, &QLineEdit::returnPressed, this, doFiner, Qt::QueuedConnection);  // the form goes with it
    }

    // Faces no longer those it was made on: said, and kept as they are
    // now only when asked (study spec 4.2).
    if (!context.changed.isEmpty()) {
        // The same faces, numbered anew on this geometry (exactly one face
        // matches each one's signature): offered, never done unasked. When
        // every changed face is found so, keeping the faces "as they are
        // now" would put the group on whatever face has its old number:
        // not offered then.
        const bool allFound = !context.moved.empty() && !context.lostAny;
        if (!allFound) {
            auto *why = new QLabel(context.changed, this);
            why->setObjectName(QStringLiteral("facesChanged"));
            why->setWordWrap(true);
            QPalette p = why->palette();
            p.setColor(QPalette::WindowText, toneColour(Tone::Problem));
            why->setPalette(p);
            form->addRow(tr("Faces"), why);
        }
        if (!context.moved.empty()) {
            QStringList moves;
            for (const auto &[from, to] : context.moved)
                moves << tr("face %1 is face %2 now").arg(from).arg(to);
            auto *same = new QLabel(
                tr("The same faces, numbered anew: %1 (kind, area and centre as they were)").arg(moves.join(", ")), this);
            same->setObjectName(QStringLiteral("facesFollow"));
            same->setWordWrap(true);
            form->addRow(QString(), same);
            auto *follow = new QPushButton(icon("pqApply"), tr("Follow them to their new numbers"), this);
            follow->setObjectName(QStringLiteral("followFaces"));
            form->addRow(follow);
            connect(follow, &QPushButton::clicked, this, [this, group, selectThis] {
                QString error;
                if (!core::moveGroupFaces(m_context.folder, group, m_context.moved, &error)) {
                    emit problem(tr("Cannot follow the faces: %1").arg(error));
                    return;
                }
                QStringList moves;
                for (const auto &[from, to] : m_context.moved)
                    moves << tr("%1 to %2").arg(from).arg(to);
                emit edited(tr("Group %1 followed its faces to their new numbers: %2").arg(group, moves.join(", ")),
                            selectThis);
            });
        }
        auto *keep = new QPushButton(icon("pqApply"), tr("Keep the faces as they are now"), this);
        keep->setObjectName(QStringLiteral("keepFaces"));
        keep->setVisible(!allFound);
        if (allFound)
            keep->setEnabled(false);
        keep->setToolTip(tr("Sign the group's faces again as the geometry has them now"));
        form->addRow(keep);
        connect(keep, &QPushButton::clicked, this, [this, group, selectThis] {
            QString error;
            if (!core::signGroup(m_context.folder, group, m_context.signatures, &error)) {
                emit problem(tr("Cannot keep the faces: %1").arg(error));
                return;
            }
            emit edited(tr("Group %1 kept on %2 as they are now").arg(group, facesText(m_context.faces)), selectThis);
        });
    }

    auto doRename = [this, name, group] {
        const QString to = name->text().trimmed();
        if (to == group)
            return;
        QString error;
        if (!core::renameGroup(m_context.folder, group, to, &error)) {
            emit problem(tr("Cannot rename %1: %2").arg(group, error));
            return;
        }
        emit edited(tr("Group %1 renamed %2, wherever the study uses it").arg(group, to), "group:" + to);
    };
    connect(rename, &QPushButton::clicked, this, doRename);
    connect(name, &QLineEdit::returnPressed, this, doRename, Qt::QueuedConnection);
    connect(remove, &QPushButton::clicked, this, [this, group] {
        QStringList what;
        if (!m_context.faces.empty())
            what << facesText(m_context.faces);
        if (!m_context.solids.empty())
            what << (m_context.solids.size() == 1 ? tr("solid %1").arg(m_context.solids[0])
                                                  : tr("%1 solids").arg(m_context.solids.size()));
        QString error;
        if (!core::deleteGroup(m_context.folder, group, &error)) {
            emit problem(tr("Cannot delete: %1").arg(error));
            return;
        }
        emit edited(tr("Group %1 deleted (%2)").arg(group, what.join("; ")), QString());
    });
}

} // namespace gf::gui
