#pragma once

// What a picture or a film of the results is to be (gui/Picture, gui/Film):
//
//   Shows       [The time points in turn v]   (a film)
//   Size        [1920 x 1080 v]
//   Background  [As the view v]
//   [x] What it shows, in words
//   [Save...]
//
// Beside the window, not over it: the view behind it is what is saved.

#include "gui/Film.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

namespace gf::gui {

class PictureForm : public QDialog
{
    Q_OBJECT
public:
    struct Seen {
        QSize view;             // the view's, in its pixels
        int dpi = 72;           // and what its text is sized by
        bool several = false;   // time points to play
        bool moves = false;     // a shape that can be swung
    };
    PictureForm(bool film, const Seen &seen, QWidget *parent);

    PictureAsk picture() const;
    FilmAsk::Kind kind() const;
    bool keep() const;  // with the study, to be drawn again

signals:
    void saveClicked();

private:
    Seen m_seen;
    QComboBox *m_kind = nullptr, *m_size = nullptr, *m_ground = nullptr;
    QCheckBox *m_words = nullptr, *m_keep = nullptr;
};

} // namespace gf::gui
