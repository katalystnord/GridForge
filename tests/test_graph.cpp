// The graphs drawn by hand, saved to a file (gui/Graph): the same graph on
// white paper of a set size, whatever the panel's shape and colors, with
// everything of it there, on an axis by powers of ten too.

#include "gui/CurvePlot.h"
#include "gui/PlasticCurveView.h"
#include "gui/SweepPanel.h"
#include "gui/TimePlot.h"

#include <QComboBox>
#include <QFile>
#include <QImage>
#include <QMenu>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QXmlStreamReader>

#include <cmath>

using namespace gf::gui;

namespace {

struct Drawn {
    QStringList words;
    QString path;  // the longest path's: the curve
    int circles = 0;
    QString size;
    bool ok = false;
};

Drawn readSvg(const QString &file)
{
    Drawn d;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return d;
    QXmlStreamReader xml(&f);
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement())
            continue;
        if (xml.name() == u"svg")
            d.size = xml.attributes().value("viewBox").toString();
        else if (xml.name() == u"path" && xml.attributes().value("d").size() > d.path.size())
            d.path = xml.attributes().value("d").toString();
        else if (xml.name() == u"circle" || xml.name() == u"ellipse")
            ++d.circles;
        else if (xml.name() == u"text")
            d.words << xml.readElementText().trimmed();
    }
    d.ok = !xml.hasError();
    return d;
}

// The path's points as drawn, y down.
std::vector<QPointF> pointsOf(const QString &path)
{
    std::vector<QPointF> out;
    static const QRegularExpression one(R"(([ML])\s*(-?[\d.e+-]+)[ ,](-?[\d.e+-]+))");
    for (auto it = one.globalMatch(path); it.hasNext();) {
        const auto m = it.next();
        out.emplace_back(m.captured(2).toDouble(), m.captured(3).toDouble());
    }
    return out;
}

} // namespace

class GraphFiles : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;

    static void dark(QWidget &w)
    {
        w.setPalette(QPalette(Qt::white, Qt::darkGray, Qt::lightGray, Qt::black, Qt::gray, Qt::white, Qt::black));
        w.resize(900, 90);  // low, as the docks under the view are
    }

private slots:
    // A swing's answer over frequencies: 0.01, 1 and 100 are evenly spaced
    // by powers of ten, so the three points go up by the same.
    void a_curve_by_powers_of_ten_is_in_the_svg()
    {
        TimePlot plot;
        dark(plot);
        plot.setTable({{"frequency Hz", "sway in mm"}, {{0, 50, 100}, {0.01, 1, 100}}}, {50});
        plot.setShown(0);
        QVERIFY(plot.hasGraph());
        QString error;
        const QString file = dir.filePath("swing.svg");
        QVERIFY2(plot.save(file, &error), qPrintable(error));
        const Drawn d = readSvg(file);
        QVERIFY(d.ok);
        QCOMPARE(d.size, QString("0 0 640 400"));
        const std::vector<QPointF> at = pointsOf(d.path);
        QCOMPARE(at.size(), size_t(3));
        QVERIFY(at[0].y() - at[1].y() > 100);
        QVERIFY(std::abs((at[0].y() - at[1].y()) - (at[1].y() - at[2].y())) < 0.5);
        QVERIFY(std::abs((at[1].x() - at[0].x()) - (at[2].x() - at[1].x())) < 0.5);
        // The quantity named, its box being off the paper; the axes' ends; and
        // not the mark of what the view shows, whose words are its value.
        QVERIFY2(d.words.contains("sway in mm") && d.words.contains("100 Hz") && d.words.contains("0.01"), qPrintable(d.words.join("|")));
        QCOMPARE(d.words.count("1"), 1);  // the axis's own
        QCOMPARE(d.circles, 1);           // the one time kept
    }

    void both_curves_and_their_names_are_there()
    {
        CurvePlot plot;
        dark(plot);
        QVERIFY(!plot.hasGraph());
        QString error;
        QVERIFY(!plot.save(dir.filePath("none.svg"), &error) && !QFile::exists(dir.filePath("none.svg")));
        gf::core::TestCurve measured, predicted;
        measured.strain = {0, 0.01, 0.02, 0.03, 0.04}, measured.force = {0, 900, 1700, 2400, 3000};
        predicted.strain = {0, 0.04}, predicted.force = {0, 3100};
        plot.setCurves(measured, predicted);
        QVERIFY(plot.save(dir.filePath("both.svg"), &error));
        const Drawn d = readSvg(dir.filePath("both.svg"));
        QCOMPARE(pointsOf(d.path).size(), size_t(5));
        for (const char *word : {"measured", "predicted", "strain (%)", "force (kN)"})
            QVERIFY2(d.words.contains(word), word);
    }

    // White paper and dark ink from a dark panel; larger than the screen's; a
    // PDF of one page; and no other ending.
    void a_picture_and_a_page()
    {
        SweepPlot plot;
        dark(plot);
        plot.setSeries({{"", {{1, 10, 1}, {2, 20, 2}, {3, 15, 3}}, true}}, "hole (mm)", "stress (MPa)");
        QString error;
        QVERIFY(plot.save(dir.filePath("a.png"), &error));
        const QImage plain(dir.filePath("a.png"));
        QCOMPARE(plain.size(), QSize(1920, 1200));
        QCOMPARE(plain.pixelColor(3, 1100), QColor(Qt::white));
        int ink = 0;
        for (int x = 0; x < 600; ++x)
            for (int y = 0; y < 60; ++y)
                ink += plain.pixelColor(x, y).lightness() < 90;
        QVERIFY(ink > 200);  // "stress (MPa)"
        plot.setChosen(2);   // ringed on the screen only
        QVERIFY(plot.save(dir.filePath("b.png"), &error));
        QCOMPARE(QImage(dir.filePath("b.png")), plain);

        QVERIFY(plot.save(dir.filePath("a.pdf"), &error));
        QFile pdf(dir.filePath("a.pdf"));
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        const QByteArray bytes = pdf.readAll();
        QVERIFY(bytes.startsWith("%PDF-") && bytes.contains("/Count 1"));
        QVERIFY(!plot.save(dir.filePath("a.doc"), &error) && error.contains(".svg"));
        QVERIFY(!plot.save(dir.filePath("no/such/a.svg"), &error) && !error.isEmpty());
    }

    void its_menu_asks_to_save_it()
    {
        PlasticPlot plot;
        plot.setCurve({{250, 0}, {400, 0.1}}, "MPa");
        plot.show();
        Graph *asked = nullptr;
        connect(&plot, &Graph::saveAsked, this, [&](Graph *g) { asked = g; });
        QTimer::singleShot(0, &plot, [&] {
            if (auto *menu = plot.findChild<QMenu *>("graphMenu")) {
                menu->actions().front()->trigger();
                menu->close();
            }
        });
        QContextMenuEvent event(QContextMenuEvent::Mouse, {5, 5}, plot.mapToGlobal(QPoint(5, 5)));
        QApplication::sendEvent(&plot, &event);
        QCOMPARE(asked, &plot);
    }
};

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");  // as where there is no screen
    QApplication app(argc, argv);
    GraphFiles test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_graph.moc"
