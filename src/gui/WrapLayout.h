#pragma once

// A row of buttons that goes on to a second line where the panel is too
// narrow for it, so that none is cut off at its edge.

#include <QLayout>
#include <QWidget>

#include <algorithm>
#include <memory>
#include <vector>

namespace gf::gui {

class WrapLayout : public QLayout
{
public:
    explicit WrapLayout(QWidget *parent, int gap = 2) : QLayout(parent), m_gap(gap) { setContentsMargins(0, 0, 0, 0); }

    void addItem(QLayoutItem *item) override { m_items.emplace_back(item); }
    int count() const override { return int(m_items.size()); }
    QLayoutItem *itemAt(int i) const override { return i >= 0 && i < count() ? m_items[size_t(i)].get() : nullptr; }
    QLayoutItem *takeAt(int i) override
    {
        if (i < 0 || i >= count())
            return nullptr;
        QLayoutItem *item = m_items[size_t(i)].release();
        m_items.erase(m_items.begin() + i);
        return item;
    }

    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return place(QRect(0, 0, width, 0), false); }
    // As narrow as its widest button; as wide, by choice, as one line.
    QSize minimumSize() const override
    {
        QSize s;
        for (const auto &i : m_items)
            s = s.expandedTo(i->minimumSize());
        return s;
    }
    QSize sizeHint() const override
    {
        QSize s;
        for (const auto &i : m_items)
            s = {s.width() + (s.width() > 0 ? m_gap : 0) + i->sizeHint().width(),
                 std::max(s.height(), i->sizeHint().height())};
        return s;
    }
    void setGeometry(const QRect &rect) override
    {
        QLayout::setGeometry(rect);
        place(rect, true);
    }

private:
    // The items placed line by line; the height they take.
    int place(const QRect &rect, bool move) const
    {
        int x = rect.x(), y = rect.y(), line = 0;
        for (const auto &i : m_items) {
            if (i->isEmpty())
                continue;  // hidden
            const QSize s = i->sizeHint();
            if (x > rect.x() && x + s.width() > rect.x() + rect.width()) {
                x = rect.x();
                y += line + m_gap;
                line = 0;
            }
            if (move)
                i->setGeometry(QRect(QPoint(x, y), s));
            x += s.width() + m_gap;
            line = std::max(line, s.height());
        }
        return y + line - rect.y();
    }

    std::vector<std::unique_ptr<QLayoutItem>> m_items;
    int m_gap;
};

} // namespace gf::gui
