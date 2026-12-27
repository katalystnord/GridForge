#include "gui/TimePlot.h"

#include "gui/CurvePlot.h"
#include "gui/Style.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace gf::gui {

TimePlot::TimePlot(QWidget *parent) : Graph(parent)
{
    setObjectName(QStringLiteral("timePlot"));
    setMinimumSize(320, 80);
    m_quantity = new QComboBox(this);
    m_quantity->setObjectName(QStringLiteral("timeQuantity"));
    m_quantity->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    // Beside the plot, not over it: the docks under the view are low.
    m_note = new QLabel(tr("Its first moments are off this scale."), this);
    m_note->setWordWrap(true);
    m_note->setForegroundRole(QPalette::PlaceholderText);
    m_note->hide();
    auto *side = new QVBoxLayout;
    side->addWidget(m_quantity);
    side->addWidget(m_note);
    side->addStretch();
    auto *all = new QHBoxLayout(this);
    all->setContentsMargins(4, 4, 4, 4);
    all->addLayout(side);
    all->addStretch();
    connect(m_quantity, &QComboBox::currentIndexChanged, this, [this] {
        QStringList notes;
        if (gf::core::byFrequency(m_table)) {
            if (const int k = gf::core::largestRow(m_table, column()); k >= 0)
                notes << tr("Largest at %1 Hz: %2.").arg(QString::number(m_table.columns.front()[size_t(k)], 'g', 5),
                                                         QString::number(m_table.columns[size_t(column())][size_t(k)], 'g', 4));
        } else if (const auto r = gf::core::repeating(m_table, column())) {
            auto n = [](double x) { return QString::number(x, 'g', 4); };
            notes << tr("Repeats %1 times a second: from %2 to %3, %4 on average (its last %5 periods).")
                         .arg(n(r->frequency), n(r->least), n(r->most), n(r->mean))
                         .arg(r->periods);
        } else if (const auto a = gf::core::averagedBeside(m_table, column())) {
            auto n = [](double x) { return QString::number(x, 'g', 4); };
            notes << tr("On average %1, from %2 to %3, over the last %4 periods of %5.")
                         .arg(n(a->mean), n(a->least), n(a->most))
                         .arg(a->periods)
                         .arg(m_table.heads[a->of].section(' ', 0, -2));
        }
        if (!gf::core::byFrequency(m_table) && gf::core::spanOf(m_table, column()).cut)
            notes << tr("Its first moments are off this scale.");
        m_note->setText(notes.join('\n'));
        m_note->setVisible(!notes.isEmpty());
        update();
    });
}

void TimePlot::setTable(const gf::core::TimeTable &table, const std::vector<double> &kept)
{
    // The quantity looked at stays, from run to run.
    const QString was = m_quantity->currentText();
    m_table = table;
    m_kept = kept;
    m_shown = -1;
    m_quantity->clear();
    m_quantity->addItems(table.heads.mid(1));
    const int same = was.isEmpty() ? -1 : m_quantity->findText(was);
    m_quantity->setCurrentIndex(same >= 0 ? same : gf::core::firstChanging(table) - 1);
    update();
}

void TimePlot::setShown(int k)
{
    m_shown = k;
    update();
}

int TimePlot::column() const { return m_quantity->currentIndex() + 1; }

double TimePlot::Frame::across(double time) const { return (time - times.front()) / (times.back() - times.front()); }

double TimePlot::Frame::up(double value) const
{
    const double low = values.front(), high = values.back();
    return log ? std::log10(value / low) / std::log10(high / low) : (value - low) / (high - low);
}

TimePlot::Frame TimePlot::frame() const
{
    Frame f;
    if (column() < 1 || m_table.rows() == 0)
        return f;
    const bool frequencies = gf::core::byFrequency(m_table);
    gf::core::Span span = gf::core::spanOf(m_table, column());
    f.times = niceTicks(frequencies ? m_table.columns.front().front() : 0, m_table.columns.front().back(), 8);
    if (frequencies) {
        span = {1e300, 0, false};
        for (double v : m_table.columns[size_t(column())])
            if (v > 0)
                span.low = std::min(span.low, v), span.high = std::max(span.high, v);
        f.log = span.high > 0;
        if (!f.log)
            span = {};
    }
    // From 0 unless the quantity stays far from it.
    double low = span.low, high = span.high;
    if (low > 0 && low < 0.5 * high)
        low = 0;
    if (high < 0 && high > 0.5 * low)
        high = 0;
    if (!(high > low))  // one that does not change, in the middle
        low -= std::abs(low) * 0.05 + 1e-300, high += std::abs(high) * 0.05 + 1e-300;
    const QFontMetrics fm(font());
    const int top = onPaper() ? 2 * fm.height() : fm.height() / 2 + 6, bottom = fm.height() + 6;
    if (f.log)
        for (int e = int(std::floor(std::log10(span.low) + 1e-9)), last = std::max(e + 1, int(std::ceil(std::log10(span.high) - 1e-9))); e <= last; ++e)
            f.values.push_back(e < 0 ? 1 / std::pow(10.0, -e) : std::pow(10.0, e));
    else
        f.values = niceTicks(low, high, std::clamp((page().height() - top - bottom) / (2 * fm.height()), 1, 6));
    int wide = 0;
    for (double v : f.values)
        wide = std::max(wide, fm.horizontalAdvance(QString::number(v)));
    const int left = (onPaper() ? 0 : m_quantity->geometry().right()) + wide + 18;
    f.area = QRectF(left, top, std::max(1, page().width() - left - 24), std::max(1, page().height() - top - bottom));
    return f;
}

QPointF TimePlot::at(double time, double value) const
{
    const Frame f = frame();
    if (f.values.empty())
        return {};
    return {f.area.left() + f.area.width() * f.across(time), f.area.bottom() - f.area.height() * f.up(value)};
}

bool TimePlot::hasGraph() const { return !frame().values.empty(); }

void TimePlot::draw(QPainter &p)
{
    p.fillRect(page(), colors().base());
    const Frame f = frame();
    if (f.values.empty()) {
        p.setPen(colors().color(QPalette::PlaceholderText));
        p.drawText(page(), Qt::AlignCenter, tr("What a solve over time, or over frequencies, gives at each"));
        return;
    }
    const double low = f.values.front(), high = f.values.back(), begin = f.times.front(), end = f.times.back();
    const bool frequencies = gf::core::byFrequency(m_table);
    auto at = [&](double t, double v) {
        return QPointF(f.area.left() + f.area.width() * f.across(t), f.area.bottom() - f.area.height() * f.up(v));
    };
    const QFontMetrics fm(font());
    const QColor text = colors().color(QPalette::Text);
    QColor grid = text;
    grid.setAlpha(45);
    for (double t : f.times) {
        p.setPen(QPen(grid, 0.5));
        p.drawLine(at(t, low), at(t, high));
        p.setPen(text);
        p.drawText(QRectF(at(t, low).x() - 40, f.area.bottom() + 2, 80, fm.height()), Qt::AlignCenter, frequencies ? tr("%1 Hz").arg(t) : tr("%1 s").arg(t));
    }
    for (double v : f.values) {
        p.setPen(QPen(grid, 0.5));
        p.drawLine(at(begin, v), at(end, v));
        p.setPen(text);
        p.drawText(QRectF(f.area.left() - 206, at(begin, v).y() - fm.height() / 2.0, 200, fm.height()),
                   Qt::AlignRight | Qt::AlignVCenter, QString::number(v));
    }
    const std::vector<double> &times = m_table.columns.front(), &values = m_table.columns[size_t(column())];
    p.save();
    p.setClipRect(f.area.adjusted(-4, -4, 4, 4));
    QPainterPath path;
    bool begun = false;
    for (size_t k = 0; k < times.size(); ++k) {
        if (!std::isfinite(values[k]) || (f.log && !(values[k] > 0))) {
            begun = false;  // a gap, not a line across it
            continue;
        }
        begun ? path.lineTo(at(times[k], values[k])) : path.moveTo(at(times[k], values[k]));
        begun = true;
    }
    p.setPen(QPen(ember, 1.8));
    p.drawPath(path);
    // The table's row nearest a time.
    auto valueAt = [&](double t) {
        const size_t k = size_t(std::lower_bound(times.begin(), times.end(), t) - times.begin());
        const size_t near = k == times.size() || (k > 0 && t - times[k - 1] < times[k] - t) ? k - 1 : k;
        return values[near];
    };
    p.setBrush(ember);
    for (double t : m_kept)
        if (const double v = valueAt(t); std::isfinite(v) && (!f.log || v > 0))
            p.drawEllipse(at(t, v), 2.5, 2.5);
    p.restore();
    if (onPaper()) {  // its name, which the box beside it says on the screen
        p.setPen(text);
        p.drawText(QRectF(4, 0, page().width() - 8, fm.height() + 2), Qt::AlignLeft | Qt::AlignVCenter, m_quantity->currentText());
    }
    if (!onPaper() && m_shown >= 0 && size_t(m_shown) < m_kept.size()) {
        const double t = m_kept[size_t(m_shown)], v = valueAt(t);
        p.setPen(QPen(text, 1, Qt::DashLine));
        p.drawLine(at(t, low), at(t, high));
        // Its value beside it, on the side with room.
        const QString words = QString::number(v, 'g', 5);
        const double x = at(t, low).x(), w = fm.horizontalAdvance(words) + 4;
        const QRectF label(x + 6 + w > f.area.right() ? x - 6 - w : x + 6, f.area.bottom() - fm.height() - 2, w, fm.height());
        p.fillRect(label, colors().base());
        p.setPen(text);
        p.drawText(label, Qt::AlignCenter, words);
    }
}

void TimePlot::mousePressEvent(QMouseEvent *e)
{
    const Frame f = frame();
    if (e->button() != Qt::LeftButton || f.values.empty() || m_kept.empty())
        return;
    const double t = f.times.front() + (e->position().x() - f.area.left()) / f.area.width() * (f.times.back() - f.times.front());
    const auto near = std::min_element(m_kept.begin(), m_kept.end(),
                                       [&](double a, double b) { return std::abs(a - t) < std::abs(b - t); });
    emit timeAsked(int(near - m_kept.begin()));
}

} // namespace gf::gui
