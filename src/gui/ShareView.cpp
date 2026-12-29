#include "gui/ShareView.h"

#include "core/TimeTable.h"
#include "gui/PlasticCurveView.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QPainter>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace gf::gui {

namespace {

QString cell(const QTableWidget *t, int row, int column)
{
    const QTableWidgetItem *i = t->item(row, column);
    return i ? i->text().trimmed() : QString();
}

} // namespace

ShareView::ShareView(QWidget *parent) : QWidget(parent)
{
    m_along = tr("time (s)");
    auto *all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    m_table = new QTableWidget(0, 2, this);
    m_table->setObjectName(QStringLiteral("shareTable"));
    m_table->setHorizontalHeaderLabels({tr("Time (s)"), tr("Share of it")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    const int line = m_table->fontMetrics().height() + 6;
    m_table->verticalHeader()->setDefaultSectionSize(line);
    m_table->setMinimumHeight(6 * line);
    m_table->setToolTip(tr("The share of the value above at each time, 1 being all of it, straight between them. Rows can be "
                           "pasted from a spreadsheet; a table of measured values goes with a value of 1 above"));
    m_table->installEventFilter(this);
    all->addWidget(m_table);
    auto *buttons = new QHBoxLayout;
    auto *add = new QPushButton(tr("Add row"), this), *remove = new QPushButton(tr("Remove row"), this);
    add->setObjectName(QStringLiteral("shareAdd"));
    remove->setObjectName(QStringLiteral("shareRemove"));
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch();
    all->addLayout(buttons);
    m_plot = new QWidget(this);
    m_plot->setObjectName(QStringLiteral("sharePlot"));
    m_plot->setMinimumHeight(130);
    m_plot->installEventFilter(this);
    all->addWidget(m_plot);
    m_up = tr("share");
    m_wants = tr("a time and a share");
    connect(m_table, &QTableWidget::itemChanged, m_plot, qOverload<>(&QWidget::update));
    connect(m_table, &QTableWidget::itemChanged, this, &ShareView::changed);
    connect(add, &QPushButton::clicked, this, [this] {
        const int row = m_table->currentRow() < 0 ? m_table->rowCount() : m_table->currentRow() + 1;
        m_table->insertRow(row);
        m_table->setCurrentCell(row, 0);
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        const int row = m_table->currentRow() < 0 ? m_table->rowCount() - 1 : m_table->currentRow();
        if (row >= 0)
            m_table->removeRow(row);
        emit changed();
        m_plot->update();
    });
}

void ShareView::setValues(const QString &what, const QString &unit, Against against, const QString &densityUnit)
{
    if (against == Against::Density) {
        const QString density = tr("density (%1)").arg(densityUnit);
        m_along = density;
        m_up = unit;
        m_wants = tr("a density and a value");
        m_table->setHorizontalHeaderLabels({tr("Density (%1)").arg(densityUnit), unit.isEmpty() ? what : QString("%1 (%2)").arg(what, unit)});
        m_table->setToolTip(tr("The value at each density, straight between them and held beyond both ends. Rows can be pasted from a spreadsheet"));
        m_plot->update();
        return;
    }
    const bool warm = against == Against::Temperature;
    m_along = warm ? tr("temperature (%1)").arg(QString::fromUtf8("\u00b0C")) : tr("time (s)");
    m_up = unit;
    m_wants = warm ? tr("a temperature and a value") : tr("a time and a value");
    m_table->setHorizontalHeaderLabels({warm ? tr("Temperature (%1)").arg(QString::fromUtf8("\u00b0C")) : tr("Time (s)"), QString("%1 (%2)").arg(what, unit)});
    m_table->setToolTip(warm ? tr("The value at each temperature, straight between them and held beyond both ends. Rows can be "
                                  "pasted from a spreadsheet")
                             : tr("The value at each time, straight between them and held after the last. Rows can be pasted from a "
                           "spreadsheet, as a measurement gives them"));
    m_plot->update();
}

void ShareView::setByFrequency()
{
    m_along = tr("frequency (Hz)");
    m_up = tr("share");
    m_wants = tr("a frequency and a share");
    m_table->setHorizontalHeaderLabels({tr("Frequency (Hz)"), tr("Share")});
    m_table->setToolTip(tr("The share of the load at each frequency, straight between them and held beyond both ends. Rows can be "
                           "pasted from a spreadsheet, as a measurement gives them"));
    m_plot->update();
}

void ShareView::setSpectrum()
{
    m_along = tr("frequency (Hz)");
    m_up = QString::fromUtf8("g\u00b2/Hz");
    m_wants = tr("a frequency and a level");
    m_table->setHorizontalHeaderLabels({tr("Frequency (Hz)"), m_up});
    m_table->setToolTip(tr("The spectrum as a test's standard gives it: straight between the rows on scales of tens, nothing outside them. Rows "
                           "can be pasted from a spreadsheet"));
    m_plot->update();
}

void ShareView::setPoints(const std::vector<std::array<double, 2>> &points)
{
    m_table->setRowCount(int(points.size()));
    for (size_t k = 0; k < points.size(); ++k)
        for (int c = 0; c < 2; ++c)
            m_table->setItem(int(k), c, new QTableWidgetItem(QString::number(points[k][size_t(c)], 'g', 12)));
    m_plot->update();
}

std::vector<std::array<double, 2>> ShareView::points(QString *problem) const
{
    std::vector<std::array<double, 2>> out;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QString time = cell(m_table, r, 0), share = cell(m_table, r, 1);
        if (time.isEmpty() && share.isEmpty())
            continue;
        bool a = false, b = false;
        out.push_back({time.toDouble(&a), share.toDouble(&b)});
        if (!a || !b) {
            *problem = tr("row %1 of the table is not %2").arg(r + 1).arg(m_wants);
            return {};
        }
    }
    problem->clear();
    return out;
}

void ShareView::paste()
{
    QString why;
    const std::vector<std::array<double, 2>> pairs = gf::core::readPairs(QApplication::clipboard()->text(), &why);
    if (pairs.empty()) {
        emit pasteRefused(why);
        return;
    }
    const int from = std::max(0, m_table->currentRow());
    if (m_table->rowCount() < from + int(pairs.size()))
        m_table->setRowCount(from + int(pairs.size()));
    for (size_t k = 0; k < pairs.size(); ++k)
        for (int c = 0; c < 2; ++c)
            m_table->setItem(from + int(k), c, new QTableWidgetItem(QString::number(pairs[k][size_t(c)], 'g', 12)));
}

bool ShareView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_table && event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->matches(QKeySequence::Paste)) {
        paste();
        return true;
    }
    if (watched == m_plot && event->type() == QEvent::Paint) {
        QPainter p(m_plot);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(m_plot->rect(), palette().base());
        QString problem;
        std::vector<QPointF> curve;
        for (const auto &[time, share] : points(&problem))
            curve.emplace_back(time, share);
        drawCurve(p, m_plot->rect(), m_plot->font(), m_plot->palette(), curve, m_along, m_up);
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace gf::gui
