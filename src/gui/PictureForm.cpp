#include "gui/PictureForm.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>

#include <algorithm>

namespace gf::gui {

PictureForm::PictureForm(bool film, const Seen &seen, QWidget *parent) : QDialog(parent), m_seen(seen)
{
    setObjectName(film ? QStringLiteral("filmForm") : QStringLiteral("pictureForm"));
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(film ? tr("Save Animation") : tr("Save Picture"));
    auto *form = new QFormLayout(this);
    if (film) {
        m_kind = new QComboBox(this);
        m_kind->setObjectName(QStringLiteral("filmKind"));
        if (seen.several)
            m_kind->addItem(tr("The time points in turn"), FilmAsk::TimePoints);
        if (seen.moves)
            m_kind->addItem(tr("This shape, swung to and fro"), FilmAsk::Swing);
        m_kind->addItem(tr("This one, turned round"), FilmAsk::Turn);
        form->addRow(tr("Shows"), m_kind);
    }
    m_size = new QComboBox(this);
    m_size->setObjectName(QStringLiteral("pictureSize"));
    const QSize v = seen.view;
    m_size->addItem(tr("As the view, %1 x %2").arg(v.width()).arg(v.height()), v);
    if (!film)
        m_size->addItem(tr("Twice the view, %1 x %2").arg(2 * v.width()).arg(2 * v.height()), 2 * v);
    else
        m_size->addItem(tr("1280 x 720"), QSize(1280, 720));
    m_size->addItem(tr("1920 x 1080"), QSize(1920, 1080));
    m_size->addItem(tr("3840 x 2160"), QSize(3840, 2160));
    if (!film)
        m_size->addItem(tr("For print, 170 mm wide at 300 dpi"), QSize(2008, 1340));
    m_size->setCurrentIndex(film ? 1 : 2);
    form->addRow(tr("Size"), m_size);
    m_ground = new QComboBox(this);
    m_ground->setObjectName(QStringLiteral("pictureGround"));
    m_ground->addItem(tr("As the view"), PictureAsk::AsShown);
    m_ground->addItem(tr("White"), PictureAsk::White);
    if (!film)
        m_ground->addItem(tr("None: see-through"), PictureAsk::Transparent);
    form->addRow(tr("Background"), m_ground);
    m_words = new QCheckBox(tr("What it shows, in words"), this);
    m_words->setObjectName(QStringLiteral("pictureWords"));
    m_words->setChecked(true);
    m_words->setToolTip(tr("The run, the solver and how the shape is drawn. They go into a picture's file either way."));
    form->addRow(m_words);
    if (!film) {
        m_keep = new QCheckBox(tr("Keep with the study, to be drawn again"), this);
        m_keep->setObjectName(QStringLiteral("keepPicture"));
        m_keep->setToolTip(tr("The view, field, colors and size, under the picture's name, in pictures.json. After the study is "
                              "solved again, gf-study picture draws every picture kept, from its latest run."));
        form->addRow(m_keep);
    }
    auto *save = new QPushButton(tr("Save..."), this);
    save->setObjectName(QStringLiteral("savePicture"));
    form->addRow(save);
    connect(save, &QPushButton::clicked, this, &PictureForm::saveClicked);
}

PictureAsk PictureForm::picture() const
{
    PictureAsk a;
    a.size = m_size->currentData().toSize();
    a.dpi = m_seen.dpi;
    a.seenAspect = double(m_seen.view.width()) / std::max(1, m_seen.view.height());
    // The words as large in it as they are in the view.
    a.textScale = std::min(double(a.size.width()) / std::max(1, m_seen.view.width()), double(a.size.height()) / std::max(1, m_seen.view.height()));
    a.ground = PictureAsk::Ground(m_ground->currentData().toInt());
    a.caption = m_words->isChecked();
    return a;
}

bool PictureForm::keep() const { return m_keep && m_keep->isChecked(); }

FilmAsk::Kind PictureForm::kind() const
{
    return m_kind ? FilmAsk::Kind(m_kind->currentData().toInt()) : FilmAsk::TimePoints;
}

} // namespace gf::gui
