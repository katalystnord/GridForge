#include "gui/FilmForm.h"

#include "core/StudyEdit.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QTableWidget>

#include <algorithm>

namespace gf::gui {

std::vector<double> layerHeights(const std::vector<LayersPicture::Layer> &layers, double height, double least)
{
    double most = 0, sum = 0;
    for (const auto &l : layers)
        most = std::max(most, l.thickness);
    std::vector<double> out;
    for (const auto &l : layers)
        out.push_back(l.thickness > 0 ? l.thickness : most > 0 ? most : 1), sum += out.back();
    // What the least height leaves is shared by thickness.
    const double left = std::max(0.0, height - least * double(layers.size()));
    for (double &h : out)
        h = least + left * h / sum;
    return out;
}

LayersPicture::LayersPicture(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("filmPicture"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setToolTip(tr("The film's layers from its first side up, not to scale: the thinnest is drawn thick enough to see. Dashed lines part its elements"));
}

void LayersPicture::setLayers(const std::vector<Layer> &layers, const QString &unit, const QString &firstSide)
{
    m_layers = layers, m_unit = unit, m_firstSide = firstSide;
    updateGeometry();
    update();
}

QSize LayersPicture::sizeHint() const
{
    const int line = fontMetrics().height();
    return {240, int(std::max<size_t>(m_layers.size(), 1)) * (line + 8) + 5 * line};
}

void LayersPicture::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const int line = fontMetrics().height();
    const QRectF box(1, 2, width() - 3, height() - line - 8);
    const std::vector<double> heights = layerHeights(m_layers, box.height(), line + 4);
    double y = box.bottom();
    for (size_t k = 0; k < m_layers.size(); ++k) {
        const QRectF one(box.left(), y - heights[k], box.width(), heights[k]);
        y = one.top();
        // Cold to hot from the first side up, as the logo's triangles.
        const double at = m_layers.size() > 1 ? double(k) / double(m_layers.size() - 1) : 0;
        const QColor fill = QColor::fromHslF(float(0.56 - 0.5 * at), 0.5f, 0.72f);
        p.setPen(QPen(fill.darker(170), 1));
        p.setBrush(fill);
        p.drawRect(one);
        p.setPen(QPen(fill.darker(170), 1, Qt::DashLine));
        // More than can be told apart are not drawn; their number is in the text.
        if (const int n = m_layers[k].elements; n > 1 && heights[k] / n > 3)
            for (int e = 1; e < n; ++e)
                p.drawLine(QPointF(one.left(), one.bottom() - heights[k] * e / n), QPointF(one.right(), one.bottom() - heights[k] * e / n));
        const QString thick = m_layers[k].thickness > 0 ? QString("%1 %2").arg(QString::number(m_layers[k].thickness, 'g', 6), m_unit)
                              : m_layers.size() > 1     ? tr("the rest")
                                                        : tr("the whole thickness");
        const QString text = tr("%1: %2").arg(k + 1).arg(thick);
        // On a plate of its own, so that no dashed line runs through it.
        const QRectF plate(one.left() + 4, one.center().y() - line / 2.0, p.fontMetrics().horizontalAdvance(text) + 8, line);
        p.fillRect(plate, fill);
        p.setPen(Qt::black);
        p.drawText(plate, Qt::AlignCenter, text);
    }
    p.setPen(palette().color(QPalette::WindowText));
    p.drawText(QRectF(box.left(), box.bottom() + 2, box.width(), line + 2), Qt::AlignLeft | Qt::AlignVCenter,
               p.fontMetrics().elidedText(m_firstSide.isEmpty() ? tr("the first side; not to scale") : tr("%1, the first side; not to scale").arg(m_firstSide),
                                          Qt::ElideRight, int(box.width())));
}

FilmForm::FilmForm(const QString &folder, const QString &meshStep, const QJsonObject &film, bool isFilm, const QStringList &faceGroups, const QString &unit,
                   QWidget *parent)
    : QWidget(parent), m_folder(folder), m_step(meshStep), m_unit(unit)
{
    setObjectName(QStringLiteral("filmForm"));
    auto *form = new QFormLayout(this);
    form->setContentsMargins(0, 6, 0, 0);
    auto *title = new QLabel(tr("Thin film"), this);
    title->setToolTip(tr("The part is meshed by prisms that go straight through it, one or more for each layer; each layer is a solid of its own, Solid1 the first"));
    form->addRow(title);
    m_picture = new LayersPicture(this);
    form->addRow(m_picture);

    m_layers = new QTableWidget(0, 2, this);
    m_layers->setObjectName(QStringLiteral("film:layers"));
    m_layers->setHorizontalHeaderLabels({tr("Thickness (%1)").arg(unit), tr("Elements")});
    m_layers->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_layers->setToolTip(tr("One row for each layer, from the first side. One of them may have no thickness: it takes what the others leave"));
    for (const QJsonValue &v : film.value("layers").toArray()) {
        const QJsonObject l = v.toObject();
        addRow(l.contains("thickness") ? QString::number(l.value("thickness").toDouble(), 'g', 10) : QString(), QString::number(l.value("elements").toInt(1)));
    }
    if (m_layers->rowCount() == 0)
        addRow({}, "1");
    m_layers->setFixedHeight(m_layers->horizontalHeader()->sizeHint().height() + 5 * m_layers->verticalHeader()->defaultSectionSize());
    form->addRow(m_layers);
    auto *row = new QWidget(this);
    auto *buttons = new QHBoxLayout(row);
    buttons->setContentsMargins(0, 0, 0, 0);
    auto *add = new QPushButton(tr("Add a layer"), row), *remove = new QPushButton(tr("Remove the layer"), row);
    add->setObjectName(QStringLiteral("addLayer"));
    remove->setObjectName(QStringLiteral("removeLayer"));
    buttons->addWidget(add);
    buttons->addWidget(remove);
    form->addRow(row);
    connect(add, &QPushButton::clicked, this, [this] {
        addRow({}, "1");
        m_layers->setCurrentCell(m_layers->rowCount() - 1, 0);
        redraw();
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (m_layers->rowCount() > 1)
            m_layers->removeRow(m_layers->currentRow() >= 0 ? m_layers->currentRow() : m_layers->rowCount() - 1);
        redraw();
    });

    auto choice = [&](const char *name, const QString &label, const QString &tip) {
        auto *box = new QComboBox(this);
        box->setObjectName(name);
        box->setToolTip(tip);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(6);
        form->addRow(label, box);
        return box;
    };
    auto field = [&](const char *name, const QString &label, const QJsonValue &value, double scale, const QString &tip) {
        auto *e = new QLineEdit(value.isDouble() ? QString::number(value.toDouble() * scale, 'g', 10) : QString(), this);
        e->setObjectName(name);
        e->setToolTip(tip);
        e->setMinimumWidth(50);
        form->addRow(label, e);
        connect(e, &QLineEdit::returnPressed, this, &FilmForm::write);
        return e;
    };
    m_from = choice("film:from", tr("First layer on"), tr("The group of faces on the side the first layer is on"));
    m_from->addItem(tr("automatic"));
    for (const QString &g : faceGroups)
        m_from->addItem(g, g);
    m_from->setCurrentIndex(std::max(0, m_from->findData(film.value("from").toString())));
    m_uneven = field("film:uneven", tr("Off flat by (%)"), film.value("uneven"), 100,
                     tr("Of its thickness, in waves of every length. A perfectly flat film never wrinkles or buckles in a solve; 20 lets it. Empty: flat"));
    m_thickness = field("film:thickness", tr("Thickness (%1)").arg(unit), film.value("thickness"), 1, tr("Only for a geometry that is a surface and not a solid: how thick a film it stands for"));
    m_surface = choice("film:surface", tr("The surface is its"), tr("Where in the film the geometry's surface lies, where a thickness is given"));
    for (const auto &[text, name] : {std::pair{tr("middle"), "middle"}, std::pair{tr("back; the film to its front"), "front"}, std::pair{tr("front; the film to its back"), "back"}})
        m_surface->addItem(text, QString(name));
    m_surface->setCurrentIndex(std::max(0, m_surface->findData(film.value("surface").toString("middle"))));

    auto *last = new QWidget(this);
    auto *ends = new QHBoxLayout(last);
    ends->setContentsMargins(0, 0, 0, 0);
    auto *apply = new QPushButton(tr("Apply the film"), last);
    apply->setObjectName(QStringLiteral("applyFilm"));
    ends->addWidget(apply);
    connect(apply, &QPushButton::clicked, this, &FilmForm::write);
    if (isFilm) {
        auto *away = new QPushButton(tr("Not a film"), last);
        away->setObjectName(QStringLiteral("removeFilm"));
        away->setToolTip(tr("The part is meshed as any other solid again"));
        ends->addWidget(away);
        connect(away, &QPushButton::clicked, this, &FilmForm::takeAway);
    }
    form->addRow(last);
    connect(m_layers, &QTableWidget::cellChanged, this, &FilmForm::redraw);
    connect(m_from, &QComboBox::currentIndexChanged, this, &FilmForm::redraw);
    redraw();
}

void FilmForm::addRow(const QString &thickness, const QString &elements)
{
    const int at = m_layers->rowCount();
    m_layers->insertRow(at);
    m_layers->setItem(at, 0, new QTableWidgetItem(thickness));
    m_layers->setItem(at, 1, new QTableWidgetItem(elements));
}

void FilmForm::redraw()
{
    std::vector<LayersPicture::Layer> layers;
    for (int k = 0; k < m_layers->rowCount(); ++k) {
        const QTableWidgetItem *thick = m_layers->item(k, 0), *elements = m_layers->item(k, 1);
        layers.push_back({thick ? std::max(0.0, thick->text().toDouble()) : 0, elements ? std::max(1, elements->text().toInt()) : 1});
    }
    m_picture->setLayers(layers, m_unit, m_from->currentData().toString());
}

void FilmForm::write()
{
    QJsonObject film;
    QJsonArray layers;
    for (int k = 0; k < m_layers->rowCount(); ++k) {
        const QString thick = m_layers->item(k, 0) ? m_layers->item(k, 0)->text().trimmed() : QString();
        const QString elements = m_layers->item(k, 1) ? m_layers->item(k, 1)->text().trimmed() : QString();
        QJsonObject one;
        bool ok = true;
        if (!thick.isEmpty())
            one["thickness"] = thick.toDouble(&ok);
        if (!ok) {
            emit problem(tr("Cannot take %1 as layer %2's thickness: a number goes there").arg(thick).arg(k + 1));
            return;
        }
        one["elements"] = elements.isEmpty() ? 1 : elements.toInt(&ok);
        if (!ok) {
            emit problem(tr("Cannot take %1 elements through layer %2: a whole number goes there").arg(elements).arg(k + 1));
            return;
        }
        layers.append(one);
    }
    // One layer with nothing said of it is the film as it comes.
    if (layers != QJsonArray{QJsonObject{{"elements", 1}}})
        film["layers"] = layers;
    if (const QString from = m_from->currentData().toString(); !from.isEmpty())
        film["from"] = from;
    for (const auto &[field, name, scale] : {std::tuple{m_uneven, "uneven", 0.01}, std::tuple{m_thickness, "thickness", 1.0}}) {
        const QString text = field->text().trimmed();
        if (text.isEmpty())
            continue;
        bool ok = false;
        film[name] = text.toDouble(&ok) * scale;
        if (!ok) {
            emit problem(tr("Cannot take %1: a number goes there").arg(text));
            return;
        }
    }
    if (film.contains("thickness"))
        film["surface"] = m_surface->currentData().toString();
    QString why;
    if (!core::setFilm(m_folder, m_step, film, &why)) {
        emit problem(tr("Cannot mesh it as a film: %1").arg(why));
        return;
    }
    emit edited(layers.size() > 1 ? tr("Meshed as a film of %1 layers").arg(layers.size()) : tr("Meshed as a film"), "mesh:" + m_step);
}

void FilmForm::takeAway()
{
    QString why;
    if (!core::setFilm(m_folder, m_step, std::nullopt, &why)) {
        emit problem(tr("Cannot mesh it as a solid: %1").arg(why));
        return;
    }
    emit edited(tr("Meshed as any other solid"), "mesh:" + m_step);
}

} // namespace gf::gui
