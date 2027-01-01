#pragma once

// A mesh step's thin film (study spec 2.1, "film"): its layers, typed one a row, and a picture of them in which the
// thinnest can still be seen. Shown in a mesh's Properties once asked for, or where it has one.

#include <QJsonObject>
#include <QStringList>
#include <QWidget>

#include <vector>

class QComboBox;
class QLineEdit;
class QTableWidget;

namespace gf::gui {

// The layers on top of each other, the first at the bottom. Not to scale: none is drawn thinner than its name is high.
class LayersPicture : public QWidget
{
    Q_OBJECT
public:
    struct Layer {
        double thickness = 0;  // 0: what the others leave
        int elements = 1;
    };
    explicit LayersPicture(QWidget *parent = nullptr);
    void setLayers(const std::vector<Layer> &layers, const QString &unit, const QString &firstSide);
    const std::vector<Layer> &layers() const { return m_layers; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {120, sizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    std::vector<Layer> m_layers;
    QString m_unit, m_firstSide;
};

// Each layer's height in a picture `height` high: by its thickness, but never under `least`. One without a thickness
// is as high as the thickest.
std::vector<double> layerHeights(const std::vector<LayersPicture::Layer> &layers, double height, double least);

class FilmForm : public QWidget
{
    Q_OBJECT
public:
    // `faceGroups`: the groups a side can be named by; `unit`: the study's length.
    FilmForm(const QString &folder, const QString &meshStep, const QJsonObject &film, bool isFilm, const QStringList &faceGroups, const QString &unit,
             QWidget *parent = nullptr);

signals:
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);

private:
    void addRow(const QString &thickness, const QString &elements);
    void redraw();
    void write();
    void takeAway();

    QString m_folder, m_step, m_unit;
    QTableWidget *m_layers;
    LayersPicture *m_picture;
    QComboBox *m_from, *m_surface;
    QLineEdit *m_uneven, *m_thickness;
};

} // namespace gf::gui
