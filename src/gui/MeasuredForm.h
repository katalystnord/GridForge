#pragma once

// A form whose rows are as high as they need to be at the width they get. Qt's
// QFormLayout (6.10) keeps the row heights of the last width it was asked about:
// a scroll area asks with and without its scroll bar, and rows that wrap were
// then a line short, their last buttons and words cut off. Measured afresh each time
// it is placed somewhere else, once: placed there again, it stays.

#include <QFormLayout>

namespace gf::gui {

class MeasuredForm : public QFormLayout
{
public:
    using QFormLayout::QFormLayout;

    void setGeometry(const QRect &rect) override
    {
        if (rect != m_placed) {
            m_placed = rect;
            invalidate();
        }
        QFormLayout::setGeometry(rect);
    }

private:
    QRect m_placed;
};

} // namespace gf::gui
