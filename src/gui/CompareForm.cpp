#include "gui/CompareForm.h"
#include "gui/MeasuredForm.h"

#include "core/FieldCompare.h"
#include "core/StudyEdit.h"
#include "gui/Icon.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>

namespace gf::gui {

namespace {

bool isField(const QString &path) { return path.trimmed().endsWith(QStringLiteral(".vtu"), Qt::CaseInsensitive); }

bool readPoint(const QString &text, std::array<double, 3> *out)
{
    const QStringList xyz = text.split(',');
    bool ok = xyz.size() == 3;
    for (int d = 0; ok && d < 3; ++d)
        (*out)[d] = xyz[d].trimmed().toDouble(&ok);
    return ok;
}

} // namespace

CompareForm::CompareForm(const Context &context, QWidget *parent)
    : QWidget(parent), m_context(context)
{
    const bool kept = !context.id.isEmpty();
    auto *form = new MeasuredForm(this);
    m_form = form;
    form->setContentsMargins(0, 0, 0, 0);
    auto *fileRow = new QWidget(this);
    auto *fileLayout = new QHBoxLayout(fileRow);
    fileLayout->setContentsMargins(0, 0, 0, 0);
    auto *file = new QLineEdit(context.file, fileRow);
    file->setObjectName(QStringLiteral("testFile"));
    file->setPlaceholderText(tr("a curve (.vtp) or a camera's field (.vtu)"));
    file->setEnabled(!kept);  // a kept comparison's curve is in the study's inputs
    auto *choose = new QPushButton(tr("Choose..."), fileRow);
    choose->setEnabled(!kept);
    file->setToolTip(tr("MatterSense's analyzed curve, or the movements and strains SurView measured in photographs"));
    fileLayout->addWidget(file, 1);
    fileLayout->addWidget(choose);
    form->addRow(tr("Test"), fileRow);
    connect(choose, &QPushButton::clicked, this, [this, file] {
        const QString f = QFileDialog::getOpenFileName(this, tr("A test's curve or a camera's field"), m_context.folder,
                                                       tr("Tests (*.vtp *.vtu);;MatterSense curves (*.vtp);;SurView fields (*.vtu)"));
        if (!f.isEmpty())
            file->setText(f);
    });
    // A camera's field: the face it saw, and where its landmarks are on it.
    m_seenOn = new QComboBox(this);
    m_seenOn->setObjectName(QStringLiteral("seenOn"));
    m_seenOn->addItems(context.faceGroups);
    if (!context.seen.isEmpty())
        m_seenOn->setCurrentText(context.seen["seenOn"].toString());
    form->addRow(tr("Seen on"), m_seenOn);
    m_marks = new QWidget(this);
    auto *marks = new QVBoxLayout(m_marks);
    marks->setContentsMargins(0, 0, 0, 0);
    form->addRow(tr("Landmarks"), m_marks);
    // Where the force acts: a group of faces.
    auto *group = new QComboBox(this);
    m_forceOn = group;
    group->setObjectName(QStringLiteral("forceOn"));
    group->addItems(context.faceGroups);
    if (kept)
        group->setCurrentText(context.forceOn);
    form->addRow(tr("Force on"), group);
    // The extensometer: two points of the part as it was made.
    auto *from = new QLineEdit(context.gaugeFrom, this), *to = new QLineEdit(context.gaugeTo, this);
    m_from = from;
    m_to = to;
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
    m_mirrors = new QWidget(this);
    auto *mirrors = new QVBoxLayout(m_mirrors);
    mirrors->setContentsMargins(0, 0, 0, 0);
    const QJsonArray before = context.seen["mirrors"].toArray();
    for (const QString &name : context.symmetryGroups) {
        auto *box = new QCheckBox(name, m_mirrors);
        box->setObjectName("mirror:" + name);
        box->setChecked(kept ? before.contains(name) : true);
        mirrors->addWidget(box);
        m_mirrorIn.push_back({name, box});
    }
    m_mirrors->setToolTip(tr("The camera saw the whole piece, the model is a part of it: the model is mirrored in these faces"));
    form->addRow(tr("Mirrored in"), m_mirrors);
    m_time = new QLineEdit(this);
    m_time->setObjectName(QStringLiteral("seenTime"));
    m_time->setPlaceholderText(tr("the photograph's force is not known"));
    m_time->setToolTip(tr("The solve's time the photograph was taken at"));
    if (context.seen["time"].isDouble())
        m_time->setText(QString::number(context.seen["time"].toDouble()));
    form->addRow(tr("At the solve's time"), m_time);
    connect(file, &QLineEdit::textChanged, this, [this](const QString &path) { showRows(path); });
    showRows(context.file);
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
        const QString id = m_context.id;
        QString error, kept = id;
        std::array<double, 3> a{}, b{};
        QJsonObject seen;
        if (m_field) {
            seen = seenParameters(&error);
            if (seen.isEmpty()) {
                emit problem(tr("Cannot compare: %1").arg(error));
                return;
            }
            seen["modelShare"] = share->value();
        } else if (!readPoint(from->text(), &a) || !readPoint(to->text(), &b)) {
            emit problem(tr("Cannot compare: the gauge's points are each x, y, z"));
            return;
        }
        const bool done = m_field ? (id.isEmpty() ? core::addFieldComparison(m_context.folder, file->text().trimmed(), seen, &kept, &error)
                                                  : core::setFieldComparison(m_context.folder, id, seen, &error))
                          : id.isEmpty()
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

void CompareForm::showRows(const QString &path)
{
    m_field = isField(path);
    for (QWidget *w : {static_cast<QWidget *>(m_seenOn), m_marks, static_cast<QWidget *>(m_time)})
        m_form->setRowVisible(w, m_field);
    m_form->setRowVisible(m_mirrors, m_field && !m_mirrorIn.empty());
    for (QWidget *w : {static_cast<QWidget *>(m_from), static_cast<QWidget *>(m_to)})
        m_form->setRowVisible(w, !m_field);
    const QString file = m_context.id.isEmpty() ? path.trimmed() : QDir(m_context.folder).filePath(path);
    if (!m_field || file == m_shown || !QFileInfo(file).isFile())
        return;
    m_shown = file;
    // A row for each landmark the photograph has.
    m_wanted.clear();
    m_landmarks.clear();
    qDeleteAll(m_marks->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly));
    QString error;
    const core::MeasuredField field = core::readMeasuredField(file, &error);
    auto say = [&](const QString &text) {
        auto *l = new QLabel(text, m_marks);
        l->setWordWrap(true);
        l->setTextFormat(Qt::PlainText);
        m_marks->layout()->addWidget(l);
    };
    if (!error.isEmpty())
        say(error);
    else if (field.landmarks.size() < 2)
        say(tr("The photograph has %n landmark(s). Mark two or more in SurView, at places found on the part too, and export it again.", nullptr, int(field.landmarks.size())));
    m_form->setRowVisible(m_time, !field.force || m_context.seen.contains("time"));
    const QJsonObject before = m_context.seen["landmarks"].toObject();
    for (const core::Landmark &l : field.landmarks) {
        auto *row = new QWidget(m_marks);
        auto *across = new QHBoxLayout(row);
        across->setContentsMargins(0, 0, 0, 0);
        auto *name = new QLabel(l.name, row);
        name->setTextFormat(Qt::PlainText);
        auto *at = new QLineEdit(row);
        at->setObjectName("landmark:" + l.name);
        at->setPlaceholderText(tr("x, y, z"));
        if (const QJsonArray p = before[l.name].toArray(); p.size() == 3)
            at->setText(QString("%1, %2, %3").arg(p[0].toDouble()).arg(p[1].toDouble()).arg(p[2].toDouble()));
        auto *click = new QPushButton(tr("On part"), row);
        click->setObjectName("pick:" + l.name);
        click->setToolTip(tr("Click its place on the part: a corner, a point of a face, or a round edge for its center"));
        connect(click, &QPushButton::clicked, this, [this, l] {
            m_wanted = l.name;
            emit landmarkClickWanted(l.name);
        });
        across->addWidget(name);
        across->addWidget(at, 1);
        across->addWidget(click);
        m_marks->layout()->addWidget(row);
        m_landmarks.push_back({l.name, at});
    }
}

void CompareForm::setLandmark(const std::array<double, 3> &at)
{
    // Six digits are far finer than a click; what is all but none is none.
    double most = 0;
    for (const double x : at)
        most = std::max(most, std::abs(x));
    auto text = [&](double x) { return QString::number(std::abs(x) < 1e-6 * most ? 0 : x, 'g', 6); };
    for (const auto &[name, edit] : m_landmarks)
        if (name == m_wanted)
            edit->setText(QString("%1, %2, %3").arg(text(at[0]), text(at[1]), text(at[2])));
    m_wanted.clear();
}

QJsonObject CompareForm::seenParameters(QString *why) const
{
    QJsonObject marks;
    for (const auto &[name, edit] : m_landmarks) {
        if (edit->text().trimmed().isEmpty())
            continue;  // two are enough
        std::array<double, 3> at{};
        if (!readPoint(edit->text(), &at)) {
            *why = tr("the landmark %1 is a point on the part, x, y, z").arg(name);
            return {};
        }
        marks[name] = QJsonArray{at[0], at[1], at[2]};
    }
    if (marks.size() < 2) {
        *why = tr("give two landmarks or more their points on the part");
        return {};
    }
    QJsonObject out{{"seenOn", m_seenOn->currentText()}, {"landmarks", marks}, {"forceOn", m_forceOn->currentText()}};
    QJsonArray mirrors;
    for (const auto &[name, box] : m_mirrorIn)
        if (box->isChecked())
            mirrors.append(name);
    if (!mirrors.isEmpty())
        out["mirrors"] = mirrors;
    if (const QString time = m_time->text().trimmed(); !time.isEmpty()) {
        bool ok = false;
        out["time"] = time.toDouble(&ok);
        if (!ok) {
            *why = tr("the solve's time is a number, not %1").arg(time);
            return {};
        }
    }
    return out;
}

} // namespace gf::gui
