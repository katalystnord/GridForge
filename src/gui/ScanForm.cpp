#include "gui/ScanForm.h"
#include "gui/MeasuredForm.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

#include <cmath>

namespace gf::gui {

namespace {

// A study's density as kg/m^3.
double kilograms(core::Units units) { return units == core::Units::MillimetreNewtonSecond ? 1e12 : 1; }

QString sizes(const std::array<double, 3> &s) { return QString("%1 x %2 x %3").arg(s[0], 0, 'g', 3).arg(s[1], 0, 'g', 3).arg(s[2], 0, 'g', 3); }

} // namespace

ScanForm::ScanForm(const core::ScanFile &file, bool ways, const std::array<double, 3> &part, const QString &length,
                   const std::optional<core::ByDensity> &by, core::Units units, QWidget *parent)
    : QWidget(parent), m_units(units), m_least(by ? by->least : std::nullopt)
{
    setObjectName(QStringLiteral("scanForm"));
    auto *form = new MeasuredForm(this);
    form->setContentsMargins(0, 0, 0, 0);
    auto words = [&](const QString &text) {
        auto *l = new QLabel(text, this);
        l->setWordWrap(true);
        return l;
    };
    auto choice = [&](const char *name, const QStringList &of, const QString &none) {
        auto *c = new QComboBox(this);
        c->setObjectName(QLatin1String(name));
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->addItem(none, QString());
        for (const QString &o : of)
            c->addItem(o, o);
        return c;
    };
    auto *size = words(tr("%1 in its own lengths; the model is %2 %3").arg(sizes(file.size), sizes(part), length));
    size->setObjectName(QStringLiteral("scanSize"));
    form->addRow(tr("Size"), size);
    m_length = choice("scanLength", {"mm", "m", "um"}, tr("choose"));
    m_length->setToolTip(tr("What the file's lengths are in; it does not say"));
    form->addRow(tr("Lengths in"), m_length);

    QStringList directions, numbers;
    for (const core::ScanFile::Array &a : file.arrays)
        (a.parts == 3 ? directions : numbers) << a.name;
    if (ways && directions.size() >= 2) {
        m_along = choice("scanAlong", directions, tr("not from the scan"));
        m_along->setToolTip(tr("The file's directions along the grain. Forward or back is the same"));
        form->addRow(tr("Along"), m_along);
        m_across = choice("scanAcross", directions, tr("not from the scan"));
        m_across->setToolTip(tr("Its directions across the growth rings"));
        form->addRow(tr("Across"), m_across);
    }
    if (!numbers.isEmpty()) {
        m_density = choice("scanDensity", numbers, tr("not from the scan"));
        form->addRow(tr("Density"), m_density);
        auto *range = words({});
        range->setObjectName(QStringLiteral("scanRange"));
        form->addRow(tr("Its values"), range);
        m_densityUnit = choice("scanDensityUnit", {"kg/m^3", "g/cm^3", "t/mm^3"}, tr("choose"));
        form->addRow(tr("Density in"), m_densityUnit);
        m_power = new QLineEdit(by ? QString::number(by->power, 'g', 6) : QString(), this);
        m_power->setObjectName(QStringLiteral("scanPower"));
        m_power->setPlaceholderText(tr("1, 2, or 0"));
        m_power->setToolTip(tr("The stiffness is the material's own at its own Density, and elsewhere times (density / that) to this power: "
                               "1 in proportion, 2 with the square, 0 the same everywhere"));
        form->addRow(tr("Stiffness by power"), m_power);
        m_most = new QLineEdit(by && by->most ? QString::number(*by->most * kilograms(units), 'g', 6) : QString(), this);
        m_most->setObjectName(QStringLiteral("scanMost"));
        m_most->setPlaceholderText(tr("no limit"));
        m_most->setToolTip(tr("Denser than this, the stiffness is as at it: knots are not as stiff as they are dense"));
        form->addRow(tr("Held above, kg/m3"), m_most);
        auto shown = [this, form, file, range] {
            const QString name = m_density->currentData().toString();
            for (const core::ScanFile::Array &a : file.arrays)
                if (a.name == name)
                    range->setText(tr("%1 to %2").arg(a.least, 0, 'g', 4).arg(a.most, 0, 'g', 4));
            for (QWidget *w : {static_cast<QWidget *>(range), static_cast<QWidget *>(m_densityUnit), static_cast<QWidget *>(m_power), static_cast<QWidget *>(m_most)})
                form->setRowVisible(w, !name.isEmpty());
        };
        connect(m_density, &QComboBox::currentIndexChanged, this, shown);
        shown();
    }
    if (!m_along && !m_density)
        form->addRow(words(tr("It holds directions alone, and the material is as stiff all ways round. Make it stiffer one way first.")));
    auto *buttons = new QWidget(this);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 0, 0, 0);
    auto *apply = new QPushButton(tr("Use it"), this), *cancel = new QPushButton(tr("Cancel"), this);
    apply->setObjectName(QStringLiteral("applyScan"));
    cancel->setObjectName(QStringLiteral("cancelScan"));
    apply->setEnabled(m_along || m_density);
    row->addWidget(apply);
    row->addWidget(cancel);
    row->addStretch();
    form->addRow(buttons);
    connect(apply, &QPushButton::clicked, this, &ScanForm::applyClicked);
    connect(cancel, &QPushButton::clicked, this, &ScanForm::cancelClicked);
}

std::optional<core::Scan> ScanForm::scan(QString *problem) const
{
    auto chosen = [](const QComboBox *c) { return c ? c->currentData().toString() : QString(); };
    core::Scan s;
    s.length = chosen(m_length);
    s.along = chosen(m_along);
    s.across = chosen(m_across);
    s.density = chosen(m_density);
    s.densityUnit = s.density.isEmpty() ? QString() : chosen(m_densityUnit);
    if (s.length.isEmpty())
        *problem = tr("choose what the scan's lengths are in");
    else if (s.along.isEmpty() && s.across.isEmpty() && s.density.isEmpty())
        *problem = tr("choose what to take from it: the directions, the density, or both");
    else if (s.along.isEmpty() != s.across.isEmpty())
        *problem = tr("choose both Along and Across, or neither");
    else if (!s.along.isEmpty() && s.along == s.across)
        *problem = tr("Along and Across are the same directions; choose one for each");
    else if (!s.density.isEmpty() && s.densityUnit.isEmpty())
        *problem = tr("choose what its density is in");
    else
        return s;
    return std::nullopt;
}

std::optional<core::ByDensity> ScanForm::byDensity(QString *problem) const
{
    core::ByDensity by;
    by.least = m_least;  // said in the study by hand, and kept
    bool power = false, most = false;
    by.power = m_power ? m_power->text().trimmed().toDouble(&power) : 0;
    const QString held = m_most ? m_most->text().trimmed() : QString();
    if (!power || !(by.power >= 0) || !std::isfinite(by.power)) {
        *problem = tr("give the power the stiffness goes with the density by: 0 or above");
        return std::nullopt;
    }
    if (!held.isEmpty()) {
        const double v = held.toDouble(&most);
        if (!most || !(v > 0) || !std::isfinite(v)) {
            *problem = tr("Held above takes a density above 0, or nothing");
            return std::nullopt;
        }
        by.most = v / kilograms(m_units);
        if (by.least && !(*by.least < *by.most)) {
            *problem = tr("Held above is below the least density the study holds it at");
            return std::nullopt;
        }
    }
    return by;
}

} // namespace gf::gui
