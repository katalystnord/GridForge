#include "gui/MappedForm.h"
#include "gui/MeasuredForm.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

namespace gf::gui {

namespace {

QString sizes(const std::array<double, 3> &s) { return QString("%1 x %2 x %3").arg(s[0], 0, 'g', 3).arg(s[1], 0, 'g', 3).arg(s[2], 0, 'g', 3); }

} // namespace

MappedForm::MappedForm(const core::MappedFile &file, const std::array<double, 3> &part, const QString &length, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("mappedForm"));
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    auto words = [&](const QString &text) {
        auto *l = new QLabel(text, this);
        l->setWordWrap(true);
        return l;
    };
    using Choices = std::vector<std::pair<QString, QStringList>>;
    auto choice = [&](const char *name, const Choices &of, const QString &none) {
        auto *c = new QComboBox(this);
        c->setObjectName(QLatin1String(name));
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->addItem(none, QStringList());
        for (const auto &[text, names] : of)
            c->addItem(text, names);
        return c;
    };
    auto *size = words(tr("%1 in its own lengths; the model is %2 %3").arg(sizes(file.size), sizes(part), length));
    size->setObjectName(QStringLiteral("mappedSize"));
    form->addRow(tr("Size"), size);
    m_length = choice("mappedLength", {{"mm", {"mm"}}, {"m", {"m"}}, {"um", {"um"}}}, tr("choose"));
    m_length->setToolTip(tr("What the file's lengths are in; it does not say"));
    form->addRow(tr("Lengths in"), m_length);

    // A direction is an array of three numbers, or three whose names differ in a last X, Y and Z alone.
    Choices numbers, directions;
    QStringList single;
    for (const core::MappedFile::Array &a : file.arrays) {
        if (a.parts == 3)
            directions.push_back({a.name, {a.name}});
        else
            single << a.name, numbers.push_back({a.name, {a.name}});
    }
    for (const QString &name : single)
        for (const QString &ends : {QStringLiteral("XYZ"), QStringLiteral("xyz")}) {
            const QString stem = name.chopped(1);
            if (name.endsWith(ends[0]) && single.contains(stem + ends[1]) && single.contains(stem + ends[2]))
                directions.push_back({QString("%1, %2, %3").arg(name, ends[1], ends[2]), {name, stem + ends[1], stem + ends[2]}});
        }
    if (!numbers.empty()) {
        m_density = choice("mappedDensity", numbers, tr("not from the file"));
        form->addRow(tr("Density"), m_density);
        auto *range = words({});
        range->setObjectName(QStringLiteral("mappedRange"));
        form->addRow(tr("Its values"), range);
        m_densityUnit = choice("mappedDensityUnit", {{"kg/m^3", {"kg/m^3"}}, {"g/cm^3", {"g/cm^3"}}, {"t/mm^3", {"t/mm^3"}}}, tr("choose"));
        form->addRow(tr("Density in"), m_densityUnit);
        auto shown = [this, form, file, range] {
            const QString name = m_density->currentData().toStringList().value(0);
            for (const core::MappedFile::Array &a : file.arrays)
                if (a.name == name)
                    range->setText(tr("%1 to %2").arg(a.least, 0, 'g', 4).arg(a.most, 0, 'g', 4));
            for (QWidget *w : {static_cast<QWidget *>(range), static_cast<QWidget *>(m_densityUnit)})
                form->setRowVisible(w, !name.isEmpty());
        };
        connect(m_density, &QComboBox::currentIndexChanged, this, shown);
        shown();
    }
    if (!directions.empty()) {
        m_x = choice("mappedX", directions, tr("not from the file"));
        m_x->setToolTip(tr("Which way the material's own X points, place by place. Forward or back is the same"));
        form->addRow(tr("Its X"), m_x);
        m_y = choice("mappedY", directions, tr("not from the file"));
        m_y->setToolTip(tr("Which way its own Y points; it is made square to X"));
        form->addRow(tr("Its Y"), m_y);
    }
    auto *buttons = new QWidget(this);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 0, 0, 0);
    auto *apply = new QPushButton(tr("Use it"), this), *cancel = new QPushButton(tr("Cancel"), this);
    apply->setObjectName(QStringLiteral("applyMapped"));
    cancel->setObjectName(QStringLiteral("cancelMapped"));
    row->addWidget(apply);
    row->addWidget(cancel);
    row->addStretch();
    form->addRow(buttons);
    connect(apply, &QPushButton::clicked, this, &MappedForm::applyClicked);
    connect(cancel, &QPushButton::clicked, this, &MappedForm::cancelClicked);
}

std::optional<core::Mapped> MappedForm::chosen(QString *problem) const
{
    auto of = [](const QComboBox *c) { return c ? c->currentData().toStringList() : QStringList(); };
    core::Mapped m;
    m.length = of(m_length).value(0);
    m.x = of(m_x);
    m.y = of(m_y);
    m.density = of(m_density).value(0);
    m.densityUnit = m.density.isEmpty() ? QString() : of(m_densityUnit).value(0);
    if (m.length.isEmpty())
        *problem = tr("choose what the file's lengths are in");
    else if (m.x.isEmpty() && m.y.isEmpty() && m.density.isEmpty())
        *problem = tr("choose what to take from it");
    else if (!m.x.isEmpty() && m.x == m.y)
        *problem = tr("its X and its Y are the same directions; choose one for each");
    else if (!m.density.isEmpty() && m.densityUnit.isEmpty())
        *problem = tr("choose what its density is in");
    else
        return m;
    return std::nullopt;
}

} // namespace gf::gui
