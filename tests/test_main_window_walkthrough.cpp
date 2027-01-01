// The window, walked through as a user would (layout A of
// docs/survey/gui-layouts.md): the dogbone study opened, the tree, the
// properties, the mesh made in the background into the view. On a private
// X server, never the desktop (TenSense's ensureHeadless, below).
//
//   test_main_window_walkthrough [--screenshot FILE]   also saves the window
//   test_main_window_walkthrough --part 1/6   every sixth case from the first, for
//                                             the suite, which runs the parts at once

#include "calculix/FrdToVtk.h"
#include "core/FoamFit.h"
#include "core/Convergence.h"
#include "core/ProcessTree.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"
#include "mesh/Surface.h"
#include "gui/FilmForm.h"
#include "gui/CurvePlot.h"
#include "gui/TimePlot.h"
#include "core/MaterialCard.h"
#include "gui/MainWindow.h"
#include "gui/Picture.h"
#include "gui/PictureForm.h"
#include "gui/KeptPicture.h"
#include "gui/MaterialWindow.h"
#include "gui/PlasticCurveView.h"
#include "gui/MetricPlot.h"
#include "shear_flow.h"
#include "gui/Style.h"
#include "gui/PredictPanel.h"
#include "gui/SweepPanel.h"
#include "gui/Tone.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QMetaMethod>
#include <QDirIterator>
#include <QDockWidget>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QProcess>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScrollArea>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QSettings>
#include <QTreeWidgetItemIterator>
#include <QDialogButtonBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressDialog>
#include <QSlider>
#include <QStatusBar>
#include <QTabBar>
#include <QTableWidget>
#include <QClipboard>
#include <QTextBlock>
#include <QSurfaceFormat>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <memory>
#include <QTest>
#include <QInputDialog>
#include <QMenuBar>
#include <QFileDialog>
#include <QUrl>
#include <QMimeData>
#include <QDropEvent>
#include <QDragEnterEvent>
#include <QMenu>
#include <QMessageBox>
#include <QThread>
#include <QTimer>
#include <functional>
#include <QToolBar>
#include <QImageReader>
#include <QToolButton>
#include <QTreeWidget>
#ifndef Q_OS_WIN
#include <signal.h>
#include <sys/types.h>
#endif
#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <QVTKOpenGLNativeWidget.h>

#include <vtkActor.h>
#include <vtkActor2DCollection.h>
#include <vtkActorCollection.h>
#include <vtkMapper.h>
#include <vtkCamera.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkDoubleArray.h>
#include <vtkScalarBarActor.h>
#include <vtkScalarsToColors.h>
#include <vtkTextActor.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <array>
#include <cstdio>
#include <functional>
#include <cstdlib>
#ifdef Q_OS_LINUX
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <vector>

#if !defined(GF_EXAMPLES) || !defined(GF_FIXTURES) || !defined(GF_ADAPTER_DIR)
#error "GF_EXAMPLES and GF_FIXTURES must be defined"
#endif

using gf::gui::MainWindow;

namespace {
QString screenshot;  // --screenshot FILE

// The box study copied into `dir` (runs land in the copy), its path.
QString boxStudy(QTemporaryDir &dir)
{
    const QString from = QString(GF_FIXTURES) + "/studies/box-tension", to = QDir(dir.path()).filePath("box-tension");
    QDir().mkpath(to);
    for (const char *f : {"study.json", "box.step"})
        QFile::copy(from + "/" + f, to + "/" + f);
    return to;
}

// The dogbone study copied to a folder that lasts as long as the test:
// opening a study meshes it into its own steps/ (study spec 2.2), never
// into the fixture.
QString dogboneStudy()
{
    static std::vector<std::unique_ptr<QTemporaryDir>> dirs;
    dirs.push_back(std::make_unique<QTemporaryDir>());
    const QString from = QString(GF_FIXTURES) + "/studies/dogbone", to = QDir(dirs.back()->path()).filePath("dogbone");
    QDir().mkpath(to + "/materials");
    for (const char *f : {"study.json", "dogbone.step", "materials/tensense-ro.FCMat", "materials/tensense-ro-plastic.inp"})
        QFile::copy(from + "/" + f, to + "/" + f);
    return to;
}

// ccx stood in for by fake_ccx.cpp, replaying ccx 2.23's own files for
// box-setup (which has this study's mesh); slow, to be cancelled.
// The stand-in's long wait, a number of seconds no other process on the
// machine sleeps for: another session's watcher loop running "sleep 60"
// failed the check that the solve was stopped (2026-12-09).
QString slowWait()
{
    return QString("60.%1").arg(QCoreApplication::applicationPid());
}

// Where the stand-in writes its process id as it starts (the last one's).
QString standInPidFile()
{
    return QDir::temp().filePath(QString("gf-walkthrough-ccx-%1.pid").arg(QCoreApplication::applicationPid()));
}

void stand_in_ccx(bool slow)
{
    qputenv("GF_CCX", QByteArray(GF_FAKE_CCX));
    qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/box-setup");
    qunsetenv("FAKE_CCX_JOB");
    QFile::remove(standInPidFile());
    if (slow) {
        qputenv("FAKE_CCX_SLOW", slowWait().toUtf8());
        qputenv("FAKE_CCX_PIDFILE", standInPidFile().toLocal8Bit());
    } else {
        qunsetenv("FAKE_CCX_SLOW");
        qunsetenv("FAKE_CCX_PIDFILE");
    }
}

// Whether the stand-in ccx last started still runs: a stopped solve must
// leave none (on every platform: pgrep, the check before, is not on
// Windows, 2026-12-14).
bool standInRunning()
{
    QFile f(standInPidFile());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const qint64 pid = f.readAll().trimmed().toLongLong();
    if (pid <= 0)
        return false;
#ifdef Q_OS_WIN
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid));
    if (!h)
        return false;
    const bool running = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
    CloseHandle(h);
    return running;
#else
    return ::kill(pid_t(pid), 0) == 0;
#endif
}

QStringList topLevel(QTreeWidget *t)
{
    QStringList out;
    for (int i = 0; i < t->topLevelItemCount(); ++i)
        out << t->topLevelItem(i)->text(0);
    return out;
}

QTreeWidgetItem *findItem(QTreeWidget *t, const QString &title)
{
    const auto found = t->findItems(title, Qt::MatchExactly | Qt::MatchRecursive);
    return found.isEmpty() ? nullptr : found.first();
}

// The material window is modal: `work` is done in it from a timer once it
// is open, while the call that opened it waits.
void inMaterialWindow(std::function<void(gf::gui::MaterialWindow *)> work)
{
    auto *timer = new QTimer;
    timer->setInterval(20);
    QObject::connect(timer, &QTimer::timeout, [timer, work] {
        for (QWidget *top : QApplication::topLevelWidgets())
            if (auto *mw = qobject_cast<gf::gui::MaterialWindow *>(top); mw && mw->isVisible()) {
                timer->stop();
                timer->deleteLater();
                work(mw);
                return;
            }
    });
    timer->start();
}

// In the material window: the card named `card` in the group `group`
// found by the search and chosen with OK; false if it was not there.
bool chooseCard(gf::gui::MaterialWindow *mw, const QString &card, const QString &group)
{
    mw->findChild<QLineEdit *>("materialSearch")->setText(card);
    auto *tree = mw->findChild<QTreeWidget *>("materialTree");
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->text(0) == card && !(*it)->isHidden() && (*it)->parent() && (*it)->parent()->text(0) == group) {
            tree->setCurrentItem(*it);
            break;
        }
    const bool chosen = mw->chosen() && mw->chosen()->card.name == card;
    if (!screenshot.isEmpty() && chosen && card == "Steel-Generic") {
        QCoreApplication::processEvents();
        mw->grab().save(screenshot.chopped(4) + "-material-window.png");
    }
    mw->findChild<QDialogButtonBox *>("materialButtons")->button(QDialogButtonBox::Ok)->click();
    return chosen;
}

// Add Material, then "Blank material": the form for typed values.
void addBlankMaterial(gf::gui::MainWindow &w)
{
    inMaterialWindow([](gf::gui::MaterialWindow *mw) { mw->findChild<QPushButton *>("blankMaterial")->click(); });
    w.findChild<QAction *>("addMaterial")->trigger();
}

QString propertyValue(QWidget *properties, const QString &label)
{
    auto *form = qobject_cast<QFormLayout *>(properties->layout());
    for (int r = 0; form && r < form->rowCount(); ++r) {
        QLayoutItem *li = form->itemAt(r, QFormLayout::LabelRole), *vi = form->itemAt(r, QFormLayout::FieldRole);
        if (!li || !vi)
            continue;  // a row of one widget across (a hint), no label
        auto *l = qobject_cast<QLabel *>(li->widget());
        auto *v = qobject_cast<QLabel *>(vi->widget());
        if (l && v && l->text() == label)
            return v->text();
    }
    return {};
}
// What the tree's Runs say of a step.
QString runState(QTreeWidget *tree, const QString &step)
{
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        for (int k = 0; tree->topLevelItem(i)->text(0) == "Runs" && k < tree->topLevelItem(i)->childCount(); ++k)
            if (tree->topLevelItem(i)->child(k)->text(0) == step)
                return tree->topLevelItem(i)->child(k)->text(1);
    return {};
}
// Where a point of the model is drawn in the view, in the view's own
// coordinates (Qt's: y down).
QPoint onScreen(MainWindow &w, double x, double y, double z)
{
    auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
    vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
    view->renderWindow()->Render();
    r->SetWorldPoint(x, y, z, 1);
    r->WorldToDisplay();
    double d[3];
    r->GetDisplayPoint(d);
    const double k = view->devicePixelRatioF();
    return QPoint(int(d[0] / k), int(view->height() - d[1] / k));
}

// Whether the view shows ember (picked, lit) around a point: most of a
// 9 x 9 patch (a mesh edge may cross it) with red well over green and blue
// in proportion, as ember (226, 92, 29) is however it is lit, and the
// light grey of the bare mesh is not.
bool emberAt(MainWindow &w, const QPoint &at)
{
    auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
    const QImage image = view->grabFramebuffer();
    const double k = view->devicePixelRatioF();
    int ember = 0;
    for (int dx = -4; dx <= 4; ++dx)
        for (int dy = -4; dy <= 4; ++dy) {
            const QColor c = image.pixelColor(int(at.x() * k) + dx, int(at.y() * k) + dy);
            if (c.red() > 1.6 * c.green() + 8 && c.red() > 2.5 * c.blue() + 8)
                ++ember;
        }
    return ember > 81 / 2;
}

// Whether the view shows the pale ember of a face under the mouse around a
// point: not ember, but red well over green and blue (the bare mesh's grey
// is even).
bool paleAt(MainWindow &w, const QPoint &at)
{
    auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
    const QImage image = view->grabFramebuffer();
    const double k = view->devicePixelRatioF();
    int pale = 0;
    for (int dx = -4; dx <= 4; ++dx)
        for (int dy = -4; dy <= 4; ++dy) {
            const QColor c = image.pixelColor(int(at.x() * k) + dx, int(at.y() * k) + dy);
            if (c.red() > c.green() + 25 && c.red() > c.blue() + 50 && !(c.red() > 1.6 * c.green() + 8))
                ++pale;
        }
    return pale > 81 / 2;
}

// How many pixels of a 9 x 9 patch around a point pass `is`: for markers,
// a few pixels wide where a mesh face is many.
int pixelsNear(MainWindow &w, const QPoint &at, const std::function<bool(const QColor &)> &is)
{
    auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
    const QImage image = view->grabFramebuffer();
    const double k = view->devicePixelRatioF();
    int n = 0;
    for (int dx = -4; dx <= 4; ++dx)
        for (int dy = -4; dy <= 4; ++dy)
            n += is(image.pixelColor(int(at.x() * k) + dx, int(at.y() * k) + dy)) ? 1 : 0;
    return n;
}

// The colour in the lower right corner of a tree row's icon: its badge.
QColor badgeOf(QTreeWidgetItem *item)
{
    return item->icon(0).pixmap(16, 16).toImage().pixelColor(13, 13);
}

// How much of the view the visible model's box takes on screen: its
// largest share of the view's width or height; 2 when it crosses the
// view's edge.
double modelShareOfView(MainWindow &w)
{
    auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
    vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
    double b[6];
    r->ComputeVisiblePropBounds(b);
    double lo[2] = {1e300, 1e300}, hi[2] = {-1e300, -1e300};
    for (int i = 0; i < 8; ++i) {
        r->SetWorldPoint(b[i & 1], b[2 + ((i >> 1) & 1)], b[4 + ((i >> 2) & 1)], 1);
        r->WorldToDisplay();
        const double *d = r->GetDisplayPoint();
        for (int k = 0; k < 2; ++k) {
            lo[k] = std::min(lo[k], d[k]);
            hi[k] = std::max(hi[k], d[k]);
        }
    }
    const int *size = r->GetSize();
    // Past the view's edge: not seen whole, however small (2 says so).
    if (lo[0] < 0 || lo[1] < 0 || hi[0] > size[0] || hi[1] > size[1])
        return 2;
    return std::max((hi[0] - lo[0]) / size[0], (hi[1] - lo[1]) / size[1]);
}

// A move's violet (160, 110, 230), however lit: blue over red over green.
bool violet(const QColor &c) { return c.blue() > c.red() + 30 && c.red() > c.green() + 20; }
bool emberish(const QColor &c) { return c.red() > 1.6 * c.green() + 8 && c.red() > 2.5 * c.blue() + 8; }

// The view gets most of the window and the row over it is whole: the
// step chooser and the result controls beside the Model and Results tabs.
void viewAndRowFit(MainWindow &w)
{
    auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
    auto *properties = w.findChild<QDockWidget *>("propertiesDock");
    auto *messages = w.findChild<QDockWidget *>("messagesDock");
    const QRect v(view->mapTo(&w, QPoint(0, 0)), view->size());
    const double share = double(v.width()) * v.height() / (double(w.width()) * w.height());
    qInfo("view %dx%d of %dx%d: %.0f %% of the window", v.width(), v.height(), w.width(), w.height(), 100 * share);
    // 34 % before the redesign (its left docks stopped at the bottom
    // docks, which ran the full width and started 200 pixels high); 35 %
    // at 1024 by 768 with the left column 435 wide (2026-12-14). With it
    // 280 wide: 53 % at 1400 by 900, 48 % at 1366 by 768, where tomviz's
    // view has about 40 % and Range FEA's 39 % (David's screenshots).
    QVERIFY2(share >= 0.45, qPrintable(QString::number(share)));
    // Messages under the view, not under the left docks.
    QVERIFY(messages->geometry().left() >= properties->geometry().right());
    QVERIFY(properties->geometry().bottom() > messages->geometry().top());
    // The step chooser and the result controls in the row over the view,
    // beside its Model and Results tabs, not a toolbar row of their own;
    // the result controls only on the Results tab (step 6).
    auto *layouts = w.findChild<QTabBar *>("layouts");
    auto *stepBar = w.findChild<QToolBar *>("stepToolbar");
    auto *resultsBar = w.findChild<QToolBar *>("resultsToolbar");
    QVERIFY(layouts && stepBar && resultsBar);
    const int row = layouts->mapTo(&w, QPoint(0, layouts->height() / 2)).y();
    QVERIFY(std::abs(stepBar->mapTo(&w, QPoint(0, stepBar->height() / 2)).y() - row) < 8);
    QVERIFY(stepBar->isVisible());
    QVERIFY(!resultsBar->isVisible());
    QVERIFY(!w.findChild<QToolBar *>("vcrToolbar")->isVisible());
    layouts->setCurrentIndex(1);
    QVERIFY(resultsBar->isVisible());
    // The increments' buttons and words too: Results' alone, not shown
    // over the model (David, 2026-12-14).
    auto *vcr = w.findChild<QToolBar *>("vcrToolbar");
    QVERIFY(vcr && vcr->isVisible());
    // Nothing in the row squeezed when the result controls join it: both
    // tabs whole, the step chooser not folded away (filled as the plate
    // study fills them).
    w.findChild<QComboBox *>("stepChooser")->addItem("Pull");
    w.findChild<QComboBox *>("colourBy")->addItems(
        {"von Mises stress (derived)", "principal stresses (derived) (magnitude)", "DISP (magnitude)"});
    QTest::qWait(50);
    QVERIFY2(layouts->width() >= layouts->sizeHint().width(), qPrintable(QString::number(layouts->width())));
    QVERIFY2(stepBar->width() >= stepBar->sizeHint().width(), qPrintable(QString::number(stepBar->width())));
    QVERIFY2(resultsBar->width() >= resultsBar->sizeHint().width(), qPrintable(QString::number(resultsBar->width())));
    QVERIFY(std::abs(resultsBar->mapTo(&w, QPoint(0, resultsBar->height() / 2)).y() - row) < 8);
    layouts->setCurrentIndex(0);
    QVERIFY(!resultsBar->isVisible());
    QVERIFY(!vcr->isVisible());
}

} // namespace

// A button clicked once it is laid out: Properties is made anew at each
// selection, and a click on a button still 0 high goes nowhere.
static void clickLaidOut(QPushButton *button)
{
    QVERIFY(button);
    // Shown too: before that it has a default size, high enough for any button.
    if (!QTest::qWaitFor([button] { return button->isVisible() && button->height() >= button->minimumSizeHint().height(); }))
        qWarning("%s: never laid out", qPrintable(button->objectName()));
    // Below the fold, it is scrolled to.
    for (QWidget *up = button->parentWidget(); up; up = up->parentWidget())
        if (auto *scroll = qobject_cast<QScrollArea *>(up)) {
            QCoreApplication::processEvents();
            scroll->ensureWidgetVisible(button);
            break;
        }
    QTest::mouseClick(button, Qt::LeftButton);
}

class MainWindowWalkthrough : public QObject
{
    Q_OBJECT
private:
    // Nothing in the Properties past their right edge.
    static void insidePanel(MainWindow &w)
    {
        auto *props = w.findChild<QWidget *>("properties");
        QTest::qWait(50);
        const int needs = props->minimumSizeHint().width(), has = props->parentWidget()->width();
        QVERIFY2(needs <= has, qPrintable(QString("needs %1 in a panel %2 wide").arg(needs).arg(has)));
    }

private slots:
    void the_window_has_layout_a()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const char *name : {"studyDock", "propertiesDock", "informationDock", "messagesDock", "jobDock",
                                 "stepsDock", "deckDock"})
            QVERIFY2(w.findChild<QDockWidget *>(name), name);
        // Study over Properties on the left; Properties and Information tabbed.
        auto *study = w.findChild<QDockWidget *>("studyDock");
        auto *properties = w.findChild<QDockWidget *>("propertiesDock");
        QCOMPARE(w.dockWidgetArea(study), Qt::LeftDockWidgetArea);
        QCOMPARE(w.dockWidgetArea(properties), Qt::LeftDockWidgetArea);
        QVERIFY(study->geometry().bottom() <= properties->geometry().top() + 5);
        QVERIFY(w.tabifiedDockWidgets(properties).contains(w.findChild<QDockWidget *>("informationDock")));
        QCOMPARE(w.dockWidgetArea(w.findChild<QDockWidget *>("jobDock")), Qt::BottomDockWidgetArea);
        for (const char *bar : {"mainToolbar", "runToolbar", "cameraToolbar", "vcrToolbar", "stepToolbar"})
            QVERIFY2(w.findChild<QToolBar *>(bar), bar);
        // ParaView's icons are there (the resource is in the binary).
        auto *reset = w.findChild<QAction *>("resetCamera");
        QVERIFY(reset && !reset->icon().isNull());
        QVERIFY(!reset->icon().pixmap(24, 24).isNull());
    }

    // The redesign's first step (docs/window-redesign.md, David
    // 2026-12-12): the view gets most of the window, as in the commercial
    // programs and Range FEA. The left docks run the window's full height;
    // the bottom docks sit under the view only, and start low.
    void the_view_gets_most_of_the_window()
    {
        // At the window's own size and at a laptop's (David, 2026-12-14:
        // FreeCAD, tomviz and Range FEA all work at small sizes, so
        // GridForge must too). Each size asked of the window itself; a
        // screen too small for one (macOS's CI runner, 1024 by 768) skips it.
        for (const QSize size : {QSize(1400, 900), QSize(1366, 768), QSize(1280, 720)}) {
            MainWindow w;
            w.resize(size);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            QTest::qWait(50);
            if (w.size() != size) {
                qInfo("%dx%d not checked: the screen gave %dx%d", size.width(), size.height(), w.width(), w.height());
                continue;
            }
            viewAndRowFit(w);
            if (QTest::currentTestFailed())
                QFAIL(qPrintable(QString("at %1x%2").arg(size.width()).arg(size.height())));
        }
    }

    // The left column as FreeCAD's and tomviz's (David, 2026-12-14): the
    // Study tree names each item, its value in Properties when selected, so
    // the column starts narrow and the view keeps the room.
    void the_study_tree_names_its_items_and_properties_gives_their_values()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.openStudy(dogboneStudy()));
        QTest::qWait(50);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QVERIFY(tree->isColumnHidden(1));
        auto *study = w.findChild<QDockWidget *>("studyDock");
        QVERIFY2(study->width() <= 300, qPrintable(QString::number(study->width())));
        // The deepest name fits beside its indent, not cut off.
        QTreeWidgetItem *load = findItem(tree, "Displacement: Pulled grip");
        QVERIFY(load);
        const QRect r = tree->visualItemRect(load);
        QVERIFY2(r.left() + tree->fontMetrics().horizontalAdvance(load->text(0)) + 24 <= tree->viewport()->width(),
                 qPrintable(QString("%1 + name in %2").arg(r.left()).arg(tree->viewport()->width())));
        tree->setCurrentItem(load);
        QCOMPARE(propertyValue(w.findChild<QWidget *>("properties"), "Value"), QString("x 1.5, y 0, z 0 mm"));
    }

    // The tree has most of the left column, Properties the rest, as
    // FreeCAD's (David, 2026-12-14: at 1050 by 750 Runs and Results fell
    // below the tree's foot while Properties had room to spare).
    void the_study_tree_has_most_of_the_left_column()
    {
        for (const QSize size : {QSize(1400, 900), QSize(1366, 768), QSize(1050, 750)}) {
            MainWindow w;
            w.resize(size);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            QTest::qWait(50);
            if (w.size() != size)
                continue;
            const int study = w.findChild<QDockWidget *>("studyDock")->height(),
                      properties = w.findChild<QDockWidget *>("propertiesDock")->height();
            const double share = double(study) / (study + properties);
            qInfo("%dx%d: the tree %d, Properties %d", size.width(), size.height(), study, properties);
            QVERIFY2(share >= 0.64, qPrintable(QString("%1 at %2x%3").arg(share).arg(size.width()).arg(size.height())));
        }
    }

    // A panel in a group of tabs is named by its tab, not again by a title
    // bar under it (David, 2026-12-14); alone, or floated, it has its title.
    void a_tabbed_panel_is_named_once()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTest::qWait(50);
        // Where the panel's contents start below the panel's own top.
        auto titleHeight = [&](const char *name) {
            auto *d = w.findChild<QDockWidget *>(name);
            return d->widget()->geometry().top();
        };
        for (const char *tabbed : {"propertiesDock", "messagesDock"})
            QVERIFY2(titleHeight(tabbed) <= 2, qPrintable(QString("%1 %2").arg(tabbed).arg(titleHeight(tabbed))));
        QVERIFY2(titleHeight("studyDock") >= 12, qPrintable(QString::number(titleHeight("studyDock"))));
        auto *properties = w.findChild<QDockWidget *>("propertiesDock");
        // Floating, its own title bar given back: Qt's, or the window
        // system's frame, which names a floating dock on macOS (0 pixels
        // inside the panel on CI's runner, 2026-12-14).
        properties->setFloating(true);
        QTRY_VERIFY(properties->isFloating() && !properties->titleBarWidget());
        // Information, left alone in its place, is named again.
        QTRY_VERIFY2(titleHeight("informationDock") >= 12, qPrintable(QString::number(titleHeight("informationDock"))));
        // Docked again (as a double click on its title bar does), back
        // among its tabs: named once again.
        properties->setFloating(false);
        QTRY_VERIFY(w.tabifiedDockWidgets(properties).contains(w.findChild<QDockWidget *>("informationDock")));
        QTRY_VERIFY(titleHeight("propertiesDock") <= 2);
        // Without its title bar a panel still comes out of its group: its
        // tab dragged away floats it, as Qt's dock tabs do.
        QTabBar *tabs = nullptr;
        for (QTabBar *t : w.findChildren<QTabBar *>())
            if (t->parent() == &w)
                for (int i = 0; i < t->count(); ++i)
                    if (t->tabText(i) == "Information")
                        tabs = t;
        QVERIFY(tabs);
        int at = -1;
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->tabText(i) == "Properties")
                at = i;
        QVERIFY(at >= 0);
        const QPoint from = tabs->tabRect(at).center();
        QTest::mousePress(tabs, Qt::LeftButton, {}, from);
        for (int k = 1; k <= 10; ++k) {
            QMouseEvent move(QEvent::MouseMove, from + QPoint(30 * k, -20 * k), tabs->mapToGlobal(from + QPoint(30 * k, -20 * k)),
                             Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(tabs, &move);
            QTest::qWait(20);
        }
        QTest::mouseRelease(tabs, Qt::LeftButton, {}, from + QPoint(300, -200));
        QTRY_VERIFY(properties->isFloating());
        QTRY_VERIFY(!properties->titleBarWidget());
    }

    // Each step under Runs says its state as the rest of the tree does, by
    // a badge on its icon (David, 2026-12-14): amber not run or out of
    // date, red when its state cannot be taken; its words on hover.
    void a_step_under_runs_says_its_state_by_a_badge()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(dogboneStudy()));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *runs = findItem(tree, "Runs");
        QVERIFY(runs);
        QTreeWidgetItem *solve = nullptr;
        for (int k = 0; k < runs->childCount(); ++k)
            if (runs->child(k)->text(0) == "solve")
                solve = runs->child(k);
        QVERIFY(solve);
        QTRY_COMPARE_WITH_TIMEOUT(solve->text(1), QString("not run yet"), 30000);
        QVERIFY(!solve->icon(0).isNull());
        // Told from the job of the same name at a glance (David, 2026-12-14:
        // "solve" twice with one icon): Runs and its rows have their own
        // icon. Compared away from the badge's corner.
        auto corner = [](const QIcon &i) { return i.pixmap(16, 16).toImage().copy(0, 0, 9, 9); };
        QTreeWidgetItem *jobs = findItem(tree, "Jobs");
        QVERIFY(jobs && jobs->childCount() > 0);
        QVERIFY(corner(runs->icon(0)) != corner(jobs->icon(0)));
        QVERIFY(corner(solve->icon(0)) != corner(jobs->child(0)->icon(0)));
        QCOMPARE(solve->data(0, Qt::UserRole + 2).toString(), QString("pending"));
        QCOMPARE(solve->toolTip(0), QString("solve: not run yet"));
        // The name in the same colour, so the state is seen without
        // finding the badge (David, 2026-12-14).
        QCOMPARE(solve->foreground(0).color(), gf::gui::toneColour(gf::gui::Tone::Warning));
        const QColor amber = badgeOf(solve);
        QVERIFY2(amber.red() > amber.blue() + 60 && amber.green() > amber.blue(), qPrintable(amber.name()));
        // gf-study not found: the state not known, in red.
        const QByteArray was = qgetenv("GF_STUDY");
        const auto back = qScopeGuard([&] {
            if (was.isEmpty())
                qunsetenv("GF_STUDY");
            else
                qputenv("GF_STUDY", was);
        });
        qputenv("GF_STUDY", "/nonexistent/gf-study");
        QVERIFY(w.openStudy(w.study().folder));
        runs = findItem(tree, "Runs");
        solve = runs->child(runs->childCount() - 1);
        QTRY_VERIFY_WITH_TIMEOUT(solve->text(1).startsWith("not known"), 30000);
        QCOMPARE(solve->data(0, Qt::UserRole + 2).toString(), QString("problem"));
        QCOMPARE(solve->foreground(0).color(), gf::gui::toneColour(gf::gui::Tone::Problem));
        const QColor red = badgeOf(solve);
        QVERIFY2(red.red() > red.green() + 60 && red.red() > red.blue() + 60, qPrintable(red.name()));
    }

    // A study opened, and Reset Camera, fill the view with the model (David,
    // 2026-12-14: the dogbone took half the view's width), not the sphere
    // around it that VTK's own reset leaves room for.
    void the_model_fills_the_view_when_opened_and_reset()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.openStudy(dogboneStudy()));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QTest::qWait(100);
        const double opened = modelShareOfView(w);
        qInfo("opened: the model's box takes %.0f %% of the view", 100 * opened);
        QVERIFY2(opened >= 0.8 && opened <= 0.98, qPrintable(QString::number(opened)));
        // Turned away, then Reset Camera: filled again.
        w.findChild<QAction *>("pqYPlus")->trigger();
        QVERIFY2(modelShareOfView(w) >= 0.8, qPrintable(QString::number(modelShareOfView(w))));
        w.findChild<QVTKOpenGLNativeWidget *>("view")->renderWindow()->GetRenderers()->GetFirstRenderer()
            ->GetActiveCamera()->Zoom(0.3);
        w.findChild<QAction *>("resetCamera")->trigger();
        QVERIFY2(modelShareOfView(w) >= 0.8, qPrintable(QString::number(modelShareOfView(w))));
    }

    // The window's size and its docks as the user left them, as FreeCAD's
    // and ParaView's (David, 2026-12-14); kept in a settings file of the
    // test's own, never the user's.
    void the_layout_left_is_the_layout_found_next_time()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("gridforge.ini"), QSettings::IniFormat);
        int widened = 0;
        {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto *study = w.findChild<QDockWidget *>("studyDock");
            w.resizeDocks({study}, {study->width() + 120}, Qt::Horizontal);
            QTest::qWait(50);
            widened = study->width();
            w.findChild<QDockWidget *>("jobDock")->raise();
            w.findChild<QTabBar *>("layouts")->setCurrentIndex(1);  // kept with Results shown
            w.saveLayout(settings);
        }
        MainWindow again;
        again.restoreLayout(settings);
        again.show();
        QVERIFY(QTest::qWaitForWindowExposed(&again));
        QTest::qWait(50);
        QCOMPARE(again.findChild<QDockWidget *>("studyDock")->width(), widened);
        QVERIFY(!again.findChild<QDockWidget *>("jobDock")->visibleRegion().isEmpty());
        // Opened on Model: the increments not shown, though kept shown (red
        // in the full walkthrough without the window's own say, 2026-12-14).
        QCOMPARE(again.findChild<QTabBar *>("layouts")->currentIndex(), 0);
        QVERIFY(!again.findChild<QToolBar *>("vcrToolbar")->isVisible());
        // Nothing kept yet: the window as it starts.
        QSettings empty(dir.filePath("none.ini"), QSettings::IniFormat);
        MainWindow fresh;
        QVERIFY(!fresh.restoreLayout(empty));
    }

    // Step 8 of the redesign (review 2026-12-12): the plate solved by two
    // toolkits has two meshes; each row is named by its step, and only the
    // mesh the window made shows its counts (the quadratic one showed the
    // linear one's).
    void two_meshes_are_told_apart_in_the_tree()
    {
        QTemporaryDir dir;
        const QString from = QString(GF_EXAMPLES) + "/plate-hole-two-solvers";
        for (const QString &name : QDir(from).entryList(QDir::Files))
            QVERIFY(QFile::copy(from + "/" + name, dir.filePath(name)));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(dir.path()));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 120000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *linear = findItem(tree, "Mesh: mesh");
        QTreeWidgetItem *quadratic = findItem(tree, "Mesh: mesh-quadratic");
        QVERIFY(linear && quadratic);
        QVERIFY2(linear->text(1).contains("tetrahedra"), qPrintable(linear->text(1)));
        QVERIFY2(!quadratic->text(1).contains("tetrahedra"), qPrintable(quadratic->text(1)));
        QVERIFY2(quadratic->text(1).contains("quadratic"), qPrintable(quadratic->text(1)));
    }

    // An electric field set up from the window (study spec 4.16): the
    // capacitor's example without its ground; the status bar asks for it, a
    // face clicked is offered a potential, not a support or load.
    // The tree's own menu, by what is under it; an item named anew in place, and deleted,
    // a material off its solids too; Undo.
    void the_tree_has_a_menu_and_its_items_are_renamed_and_deleted()
    {
        QTemporaryDir dir;
        const QString study = dir.filePath("two");
        QString error;
        QVERIFY(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/twoboxes.step", 5, &error)
                && gf::core::addMaterial(study, "Steel", {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}}, {}, &error)
                && gf::core::addGroup(study, gf::core::Group{"Both", {}, {1, 2}, {}}, &error) && gf::core::assignMaterial(study, "Both", "Steel", &error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        auto menuOf = [&](const QString &item) {
            QStringList names;
            QTimer::singleShot(0, &w, [&] {
                if (auto *menu = w.findChild<QMenu *>("treeMenu")) {
                    for (QAction *a : menu->actions())
                        if (!a->isSeparator())
                            names << a->objectName();
                    menu->close();
                }
            });
            emit tree->customContextMenuRequested(tree->visualItemRect(findItem(tree, item)).center());
            return names;
        };
        QCOMPARE(menuOf("Steel"), (QStringList{"giveDirections", "giveLimits", "giveSwelling", "saveCard", "renameItem", "deleteItem"}));
        QCOMPARE(menuOf("Materials"), QStringList{"addMaterial"});
        QCOMPARE(menuOf("Step 1"), (QStringList{"addStep", "renameItem", "deleteItem"}));
        QCOMPARE(menuOf("Geometry"), QStringList{"replaceGeometry"});

        auto rename = [&](const QString &item, const QString &to) {
            tree->setCurrentItem(findItem(tree, item));
            w.findChild<QAction *>("renameItem")->trigger();
            auto *editor = tree->viewport()->findChild<QLineEdit *>();
            QVERIFY(editor);
            QCOMPARE(editor->text(), item);
            editor->selectAll();
            QTest::keyClicks(editor, to);
            QTest::keyClick(editor, Qt::Key_Return);
            QTRY_VERIFY(messages->toPlainText().contains(item + " renamed " + to));  // written, the tree made again
        };
        rename("Steel", "Stainless");
        QTRY_VERIFY(findItem(tree, "Stainless") && !findItem(tree, "Steel"));
        QCOMPARE(gf::core::readStudy(study, &error).setup.assign.at("Both"), QString("Stainless"));
        rename("Both", "Part");
        QTRY_VERIFY(findItem(tree, "Part") && !findItem(tree, "Both"));
        rename("Step 1", "Pull");
        QTRY_VERIFY(findItem(tree, "Pull") && !findItem(tree, "Step 1"));
        QCOMPARE(tree->currentItem()->text(0), QString("Pull"));

        auto remove = [&](const QString &item) {
            tree->setCurrentItem(findItem(tree, item));
            w.findChild<QAction *>("deleteItem")->trigger();
        };
        remove("Part");  // the material is on it
        QVERIFY(findItem(tree, "Part") && messages->toPlainText().contains("Cannot delete Part"));
        remove("Stainless");
        QTRY_VERIFY(!findItem(tree, "Stainless"));
        QVERIFY(messages->toPlainText().contains("Deleted: Stainless; Part has no material now"));
        QVERIFY(gf::core::readStudy(study, &error).setup.assign.empty() && error.isEmpty());
        w.findChild<QAction *>("undo")->trigger();
        QTRY_VERIFY(findItem(tree, "Stainless"));
        QCOMPARE(gf::core::readStudy(study, &error).setup.assign.at("Part"), QString("Stainless"));
        tree->setCurrentItem(findItem(tree, "Geometry"));
        QVERIFY(!w.findChild<QAction *>("deleteItem")->isEnabled() && !w.findChild<QAction *>("renameItem")->isEnabled());
    }

    // A material typed in one study is saved to the user's cards and is there to
    // choose, with its values, in the material window.
    void a_material_is_saved_to_my_cards_and_offered_again()
    {
#ifndef Q_OS_LINUX
        QSKIP("the user's own folder is moved by XDG_DATA_HOME");
#endif
        QTemporaryDir dir;
        const QByteArray was = qgetenv("XDG_DATA_HOME");
        const auto back = qScopeGuard([&] { was.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", was); });
        qputenv("XDG_DATA_HOME", dir.filePath("data").toLocal8Bit());
        const QString study = dir.filePath("one");
        QString error;
        QVERIFY(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/box.step", 10, &error)
                && gf::core::addMaterial(study, "Our steel", {{"YoungsModulus", 211000}, {"PoissonRatio", 0.29}, {"SpeedOfSound", 5000}}, {}, &error));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QVERIFY(!w.findChild<QAction *>("saveCard")->isEnabled());
        tree->setCurrentItem(findItem(tree, "Our steel"));
        QTRY_VERIFY(w.findChild<QPushButton *>("saveCardButton"));
        QVERIFY(w.findChild<QAction *>("saveCard")->isEnabled());
        QTest::qWait(50);  // the form laid out
        if (!screenshot.isEmpty())
            w.grab().save(screenshot.chopped(4) + "-card-top.png");
        // Scrolled to at every try: once, before the form was laid out, scrolled nowhere.
        QTRY_VERIFY((w.findChild<QScrollArea *>("propertiesScroll")->ensureWidgetVisible(w.findChild<QPushButton *>("saveCardButton")),
                     !w.findChild<QPushButton *>("saveCardButton")->visibleRegion().isEmpty()));
        w.findChild<QPushButton *>("saveCardButton")->click();
        const QString file = dir.filePath("data/GridForge/materials/Our steel.FCMat");
        QVERIFY(QFileInfo::exists(file));
        const QString said = w.findChild<QPlainTextEdit *>("messages")->toPlainText();
        QVERIFY(said.contains("Our steel saved to your cards") && said.contains("no place for it: speed of sound"));
        if (!screenshot.isEmpty())
            w.grab().save(screenshot.chopped(4) + "-card.png");

        bool offered = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto *cards = w.findChild<gf::gui::MaterialWindow *>("materialWindow")) {
                offered = !cards->findChild<QTreeWidget *>("materialTree")->findItems("Our steel", Qt::MatchExactly | Qt::MatchRecursive).isEmpty();
                cards->reject();
            }
        });
        w.findChild<QAction *>("addMaterial")->trigger();
        QVERIFY(offered);
    }

    // Results, Save Graph takes the graph in sight; with none it says how to get one.
    void saving_a_graph_with_none_in_sight_says_so()
    {
        MainWindow w;
        w.show();
        w.findChild<QAction *>("saveGraph")->trigger();
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("No graph is in sight"));
    }

    // A study's folder or its study.json dropped on the window or on the view is opened;
    // what the window cannot open is not taken.
    void a_study_dropped_on_the_window_is_opened()
    {
        QTemporaryDir dir;
        QString error;
        for (const char *name : {"one", "two"})
            QVERIFY(gf::core::createStudy(dir.filePath(name), QString(GF_FIXTURES) + "/step/box.step", 10, &error));
        MainWindow w;
        w.show();
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto drop = [&](QWidget *on, const QString &file) {
            QMimeData data;
            data.setUrls({QUrl::fromLocalFile(file)});
            QDragEnterEvent enter({5, 5}, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            enter.ignore();
            QApplication::sendEvent(on, &enter);
            if (enter.isAccepted()) {
                QDropEvent event({5, 5}, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(on, &event);
            }
            return enter.isAccepted();
        };
        QVERIFY(drop(&w, dir.filePath("one")));
        QTRY_VERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Opened " + dir.filePath("one") + "\n"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(!view->acceptDrops());  // so a drag over it is the window's, which takes them
        QVERIFY(drop(view, dir.filePath("two/study.json")));
        QTRY_VERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Opened " + dir.filePath("two") + "\n"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(!drop(view, dir.path()) && !drop(&w, QString(GF_FIXTURES) + "/step/README.md"));
    }

    // Two cubes joined at x = 10: the far one hidden from its menu, the face between
    // them is there to click, faces out of the near one, and is still one of both.
    void a_solid_is_hidden_and_the_face_behind_it_picked()
    {
        QTemporaryDir dir;
        const QString study = dir.filePath("two");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/twoboxes.step", 3, &error), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        auto *says = w.findChild<QLabel *>("hiddenSolids");
        auto *hide = w.findChild<QAction *>("hideSolid"), *all = w.findChild<QAction *>("showSolids");
        QVERIFY(!hide->isEnabled() && !all->isEnabled() && !says->isVisible());
        w.findChild<QAction *>("pqXMinus")->trigger();  // from far along +x
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 20, 3, 3));
        const QString end = propertyValue(props, "Picked");
        QVERIFY(end.startsWith("face "));

        QTest::mouseClick(view, Qt::RightButton, {}, onScreen(w, 20, 3, 3));
        QMenu *menu = nullptr;
        QTRY_VERIFY((menu = w.findChild<QMenu *>("solidMenu")) && menu->isVisible());
        QCOMPARE(menu->actions().size(), 2);  // hide it, or show only it
        QVERIFY(menu->actions().at(0)->text().startsWith("Hide Solid "));
        menu->actions().at(0)->trigger();
        menu->close();
        QTRY_VERIFY(!w.findChild<QMenu *>("solidMenu"));
        QVERIFY(says->isVisible() && says->text().startsWith("Hidden: solid "));
        QCOMPARE(propertyValue(props, "Picked"), QString());  // its end went with it

        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 3, 3));
        const QString bond = propertyValue(props, "Picked");
        QVERIFY(bond.startsWith("face ") && bond != end);
        QCOMPARE(gf::mesh::solidsOfFace(w.mesh(), bond.mid(5).toInt()).size(), size_t(2));
        if (!screenshot.isEmpty()) {
            w.findChild<QAction *>("pqIsometricView")->trigger();
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-hidden.png");
            w.findChild<QAction *>("pqXMinus")->trigger();
        }
        hide->trigger();  // the bond is of both: the near one is the last
        QVERIFY(says->isVisible() && w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("nothing would be left to see"));

        all->trigger();
        QVERIFY(!says->isVisible() && !all->isEnabled());
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 20, 3, 3));
        QCOMPARE(propertyValue(props, "Picked"), end);
        // Space, as FreeCAD has it.
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        view->setFocus();
        QVERIFY(view->hasFocus() && hide->isEnabled());
        QTest::keyClick(view, Qt::Key_Space);
        QTRY_VERIFY(says->isVisible());
    }

    // Values place by place from a file, for one part: offered in its menu, chosen from in its Properties.
    void a_part_takes_values_from_a_file_in_the_window()
    {
        QTemporaryDir dir;
        QString error, note;
        const QString study = dir.filePath("box"), files = QString(GF_FIXTURES) + "/mapped/";
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/box.step", 5, &error), qPrintable(error));
        QVERIFY2(gf::core::addGroup(study, gf::core::Group{"Part", {}, {1}, {}}, &error), qPrintable(error));
        QVERIFY2(gf::core::addMaterial(study, "Foam", {{"YoungsModulus", 10000}, {"PoissonRatio", 0.3}, {"Density", 4e-10}}, {}, &error), qPrintable(error));
        QVERIFY2(gf::core::giveMaterial(study, "Part", "Foam", &note, &error), qPrintable(error));
        MainWindow w;
        w.resize(1500, 1400);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *props = w.findChild<QWidget *>("properties");
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        auto choose = [&](const char *name, const QString &what) {
            auto *c = props->findChild<QComboBox *>(name);
            QVERIFY2(c && c->findText(what) > 0, name);
            c->setCurrentIndex(c->findText(what));
        };
        // Nothing asks for it: no word of a file, a density table or a direction in what is shown of either.
        auto *give = w.findChild<QAction *>("giveMapped");
        tree->setCurrentItem(findItem(tree, "Foam"));
        QVERIFY(!give->isEnabled() && !props->findChild<QComboBox *>("byDensity"));
        tree->setCurrentItem(findItem(tree, "Part"));
        QVERIFY(give->isEnabled() && !props->findChild<QWidget *>("orientationForm") && !props->findChild<QLabel *>("mapped:Part"));

        // A density: what the file holds is shown, and nothing it does not say is taken for granted.
        w.readMapped("Part", files + "gradient.vti");
        QTRY_VERIFY(props->findChild<QWidget *>("mappedForm"));
        QCOMPARE(props->findChild<QLabel *>("mappedSize")->text(), QString("10 x 20 x 30 in its own lengths; the model is 10 x 20 x 30 mm"));
        QVERIFY(!props->findChild<QComboBox *>("mappedX"));
        clickLaidOut(props->findChild<QPushButton *>("applyMapped"));
        QVERIFY(messages->toPlainText().contains("choose what the file's lengths are in"));
        choose("mappedLength", "mm");
        clickLaidOut(props->findChild<QPushButton *>("applyMapped"));
        QVERIFY(messages->toPlainText().contains("choose what to take from it"));
        choose("mappedDensity", "density");
        QCOMPARE(props->findChild<QLabel *>("mappedRange")->text(), QString("0.3 to 0.6"));
        clickLaidOut(props->findChild<QPushButton *>("applyMapped"));
        QVERIFY(messages->toPlainText().contains("choose what its density is in"));
        choose("mappedDensityUnit", "g/cm^3");
        if (!screenshot.isEmpty())
            QTest::qWait(300), w.grab().save(screenshot);
        clickLaidOut(props->findChild<QPushButton *>("applyMapped"));
        QTRY_VERIFY(props->findChild<QLabel *>("mapped:Part"));
        QCOMPARE(props->findChild<QLabel *>("mapped:Part")->text(), QString("inputs/gradient.vti: density"));
        QCOMPARE(gf::core::readStudy(study, &error).setup.mapped.at("Part").file, QString("inputs/gradient.vti"));

        // Its material may now have a table against density: offered, not asked for.
        tree->setCurrentItem(findItem(tree, "Foam"));
        auto *which = props->findChild<QComboBox *>("byDensity");
        QVERIFY(which && which->findData("YoungsModulus") > 0 && which->currentIndex() == 0);
        which->setCurrentIndex(which->findData("YoungsModulus"));
        auto *rows = which->parentWidget()->findChild<QTableWidget *>("shareTable");
        QTRY_VERIFY(rows && rows->isVisible());
        QVERIFY2(rows->horizontalHeaderItem(0)->text().startsWith("Density ("), qPrintable(rows->horizontalHeaderItem(0)->text()));
        while (rows->rowCount() < 2)
            rows->insertRow(rows->rowCount());
        const char *typed[2][2] = {{"3e-10", "5000"}, {"6e-10", "20000"}};
        for (int r : {0, 1})
            for (int c : {0, 1})
                rows->setItem(r, c, new QTableWidgetItem(typed[r][c]));
        if (!screenshot.isEmpty())
            QTest::qWait(300), w.grab().save(screenshot.chopped(4) + "-table.png");
        clickLaidOut(props->findChild<QPushButton *>("applyByDensity"));
        QTRY_VERIFY(!gf::core::readStudy(study, &error).setup.material("Foam")->byDensity.empty());
        QCOMPARE(gf::core::readStudy(study, &error).setup.material("Foam")->byDensity.at("YoungsModulus"), (std::vector<std::array<double, 2>>{{3e-10, 5000}, {6e-10, 20000}}));

        // Seen on the part before any solve: each element's, and what the table makes of it; cut open; gone with the item.
        tree->setCurrentItem(findItem(tree, "Part"));
        QVERIFY(!w.valuesShown() && !props->findChild<QComboBox *>("lookKey"));
        clickLaidOut(props->findChild<QPushButton *>("showMapped:Part"));
        QTRY_VERIFY(w.valuesShown() && props->findChild<QComboBox *>("lookKey"));
        auto *shown = props->findChild<QComboBox *>("lookKey");
        QCOMPARE(shown->count(), 2);
        shown->setCurrentIndex(shown->findData("YoungsModulus"));
        auto *slider = props->findChild<QSlider *>("lookCutAt");
        QVERIFY(!slider->isEnabled());
        props->findChild<QComboBox *>("lookCut")->setCurrentIndex(1);
        QVERIFY(slider->isEnabled());
        for (int at : {10, 30, 60})
            slider->setValue(at);
        QTest::qWait(300);
        if (!screenshot.isEmpty())
            QTest::qWait(300), w.grab().save(screenshot.chopped(4) + "-values.png");
        QVERIFY(w.valuesShown() && props->findChild<QPushButton *>("showMapped:Part")->isChecked());
        clickLaidOut(props->findChild<QPushButton *>("showMapped:Part"));
        QTRY_VERIFY(!w.valuesShown() && !props->findChild<QComboBox *>("lookKey"));
        clickLaidOut(props->findChild<QPushButton *>("showMapped:Part"));
        QTRY_VERIFY(w.valuesShown());
        tree->setCurrentItem(findItem(tree, "Foam"));
        QVERIFY(!w.valuesShown());

        // Taken out; then directions, one of the two alone.
        tree->setCurrentItem(findItem(tree, "Part"));
        clickLaidOut(props->findChild<QPushButton *>("removeMapped:Part"));
        QTRY_VERIFY(gf::core::readStudy(study, &error).setup.mapped.empty());
        w.readMapped("Part", files + "slant.vti");
        QTRY_VERIFY(props->findChild<QComboBox *>("mappedX"));
        choose("mappedLength", "m");
        choose("mappedX", "first");
        clickLaidOut(props->findChild<QPushButton *>("applyMapped"));
        QTRY_VERIFY(props->findChild<QLabel *>("mapped:Part"));
        QCOMPARE(props->findChild<QLabel *>("mapped:Part")->text(), QString("inputs/slant.vti: the material's X"));
        clickLaidOut(props->findChild<QPushButton *>("showMapped:Part"));
        QTRY_VERIFY(w.valuesShown());
        if (!screenshot.isEmpty())
            QTest::qWait(300), w.grab().save(screenshot.chopped(4) + "-ways.png");

        // One that cannot be read says why, and changes nothing.
        w.readMapped("Part", files + "README.md");
        QTRY_VERIFY(messages->toPlainText().contains("Cannot take the file: README.md: values place by place are read from .vti"));
        QVERIFY(!props->findChild<QWidget *>("mappedForm"));
    }

    // A gel: its swelling typed in the material's Properties, in degrees Celsius, and FEBio chosen to solve it.
    void a_part_is_meshed_as_a_film_layer_by_layer()
    {
        QTemporaryDir dir;
        QString error, note;
        const QString study = dir.filePath("tape");
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/film.step", 4, &error), qPrintable(error));
        QVERIFY2(gf::core::addGroup(study, gf::core::Group{"Part", {}, {1}, {}}, &error), qPrintable(error));
        QVERIFY2(gf::core::addGroup(study, gf::core::Group{"Under", {5}, {}, {}}, &error), qPrintable(error));
        QVERIFY2(gf::core::addMaterial(study, "Glue", {{"YoungsModulus", 1}, {"PoissonRatio", 0.45}}, {}, &error), qPrintable(error));
        QVERIFY2(gf::core::giveMaterial(study, "Part", "Glue", &note, &error), qPrintable(error));
        MainWindow w;
        w.resize(1500, 1400);
        w.show();
        QVERIFY(w.openStudy(study));
        // Not waited for: as tetrahedra so thin a part takes minutes, and a film must be had without them.
        auto *props = w.findChild<QWidget *>("properties");
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        auto *ask = w.findChild<QAction *>("giveFilm"), *layers = w.findChild<QAction *>("askLayers");
        auto film = [&] { return gf::core::readStudy(study, &error).stepsOf("mesh").front()->parameters.value("film").toObject(); };
        QVERIFY(ask && layers && !layers->isVisible());  // no film, nothing asked about layers
        tree->setCurrentItem(findItem(tree, "Mesh"));
        QVERIFY(!props->findChild<QWidget *>("filmForm") && ask->isEnabled());
        ask->trigger();
        auto *table = props->findChild<QTableWidget *>("film:layers");
        QVERIFY(table && table->rowCount() == 1);
        props->findChild<QPushButton *>("addLayer")->click();
        QCOMPARE(table->rowCount(), 2);
        // Two without a thickness: refused, and the study as it was.
        props->findChild<QPushButton *>("applyFilm")->click();
        QVERIFY(messages->toPlainText().contains("Cannot mesh it as a film") && film().isEmpty());
        table->item(0, 0)->setText("0.01");
        table->item(1, 1)->setText("3");
        auto *from = props->findChild<QComboBox *>("film:from");
        from->setCurrentIndex(from->findText("Under"));
        props->findChild<QLineEdit *>("film:uneven")->setText("20");
        // Drawn as typed, before anything is applied, and the thin one is there to be seen.
        auto *picture = props->findChild<gf::gui::LayersPicture *>("filmPicture");
        QVERIFY(picture && picture->layers().size() == 2 && picture->layers()[0].thickness == 0.01 && picture->layers()[1].elements == 3);
        const auto high = gf::gui::layerHeights({{0.001, 1}, {1, 1}}, 100, 20);
        QVERIFY(high[0] > 20 && high[0] < 21 && qAbs(high[0] + high[1] - 100) < 1e-9);
        props->findChild<QPushButton *>("applyFilm")->click();
        QTRY_VERIFY(!film().isEmpty());
        const QJsonArray given = film().value("layers").toArray();
        QCOMPARE(given.size(), 2);
        QCOMPARE(given[0].toObject().value("thickness").toDouble(), 0.01);
        QVERIFY(!given[1].toObject().contains("thickness") && given[1].toObject().value("elements").toInt() == 3);
        QCOMPARE(film().value("from").toString(), QString("Under"));
        QCOMPARE(film().value("uneven").toDouble(), 0.2);
        QTRY_VERIFY(findItem(tree, "Mesh")->text(1).contains("a thin film of 2 layers"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing() && messages->toPlainText().contains("wedges"), 30000);
        QVERIFY(layers->isVisible() && !ask->isEnabled() && !layers->isEnabled());
        tree->setCurrentItem(findItem(tree, "Step 1"));
        QVERIFY(layers->isEnabled() && !layers->isChecked());
        layers->trigger();
        QTRY_VERIFY(gf::core::readStudy(study, &error).setup.steps.front().output.contains(gf::core::kStressByLayer));
        QTRY_VERIFY(layers->isChecked());
        tree->setCurrentItem(findItem(tree, "Mesh"));
        if (const QString to = qEnvironmentVariable("GF_FILM_PNG"); !to.isEmpty()) {
            QTest::qWait(500);
            props->findChild<QWidget *>("filmForm")->grab().save(to);
        }
        QTRY_VERIFY(props->findChild<QPushButton *>("removeFilm"));
        props->findChild<QPushButton *>("removeFilm")->click();
        QTRY_VERIFY(film().isEmpty());
        QVERIFY(!layers->isVisible());
    }

    void a_material_swells_and_the_study_is_given_to_febio()
    {
        QTemporaryDir dir;
        QString error, note;
        const QString study = dir.filePath("gel");
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/box.step", 10, &error), qPrintable(error));
        QVERIFY2(gf::core::addGroup(study, gf::core::Group{"Part", {}, {1}, {}}, &error), qPrintable(error));
        QVERIFY2(gf::core::addMaterial(study, "Gel", {{"YoungsModulus", 0.5}, {"PoissonRatio", 0.2}}, {}, &error), qPrintable(error));
        QVERIFY2(gf::core::giveMaterial(study, "Part", "Gel", &note, &error), qPrintable(error));
        MainWindow w;
        w.resize(1500, 1400);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *props = w.findChild<QWidget *>("properties");
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        auto now = [&] { return gf::core::readStudy(study, &error); };
        tree->setCurrentItem(findItem(tree, "Gel"));
        QVERIFY(!props->findChild<QWidget *>("swellingForm"));  // nothing asked of who did not ask for it
        w.findChild<QAction *>("giveSwelling")->trigger();
        auto type = [&](const char *name, const char *text) { props->findChild<QLineEdit *>(name)->setText(text); };
        QVERIFY(props->findChild<QLineEdit *>("swelling:charge"));
        type("swelling:charge", "200");
        props->findChild<QPushButton *>("applySwelling")->click();
        QVERIFY(messages->toPlainText().contains("needed together") && !now().setup.materials.front().swelling);
        type("swelling:water", "0.8");
        type("swelling:bath", "300");
        type("swelling:temperature", "37");
        props->findChild<QComboBox *>("swelling:law")->setCurrentIndex(1);
        props->findChild<QPushButton *>("applySwelling")->click();
        QTRY_VERIFY(now().setup.materials.front().swelling.has_value());
        const gf::core::Material gel = now().setup.materials.front();
        QCOMPARE(gel.swelling->charge, 200.0);
        QCOMPARE(gel.swelling->water, 0.8);
        QCOMPARE(gel.swelling->bath, 300.0);
        QCOMPARE(gel.swelling->temperature, 310.15);
        QVERIFY(gel.neoHookean && messages->toPlainText().contains("FEBio solves it: Study, Solve With"));

        auto *menu = w.findChild<QMenu *>("solveWith");
        emit menu->aboutToShow();
        auto *ccx = menu->findChild<QAction *>("solveWith:calculix"), *febio = menu->findChild<QAction *>("solveWith:febio");
        QVERIFY(ccx && febio && ccx->isChecked() && !febio->isChecked());
        QVERIFY(!menu->findChild<QAction *>("solveWith:opencfs"));  // it solves no such study
        febio->trigger();
        QTRY_COMPARE(now().stepsOf("solve").front()->by, QString("febio"));
        QCOMPARE(findItem(tree, "solve")->text(1).section(',', 0, 0), QString("FEBio"));
        emit menu->aboutToShow();
        QVERIFY(menu->findChild<QAction *>("solveWith:febio")->isChecked());
        tree->setCurrentItem(findItem(tree, "Gel"));
        QTRY_VERIFY(props->findChild<QLineEdit *>("swelling:temperature"));
        QCOMPARE(props->findChild<QLineEdit *>("swelling:temperature")->text(), QString("37"));
        if (const QString to = qEnvironmentVariable("GF_SWELLING_PNG"); !to.isEmpty()) {
            QTest::qWait(500);
            w.grab().save(to);
        }
        type("swelling:charge", "");
        props->findChild<QComboBox *>("swelling:law")->setCurrentIndex(0);
        props->findChild<QPushButton *>("applySwelling")->click();
        QTRY_VERIFY(!now().setup.materials.front().swelling && !now().setup.materials.front().neoHookean);
    }

    // A material given values by direction, for those who want them, and turned in a part: by a face picked,
    // typed at an angle, and about the axis of a bore.
    void a_material_by_direction_is_turned_by_a_face_picked()
    {
        QTemporaryDir dir;
        QString error;
        for (const QString part : {"box", "quarter-ring"}) {
            const QString study = dir.filePath(part);
            QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/" + part + ".step", 5, &error), qPrintable(error));
            QVERIFY2(gf::core::addGroup(study, gf::core::Group{"Part", {}, {1}, {}}, &error), qPrintable(error));
            QVERIFY2(gf::core::addMaterial(study, "Laminate", {{"YoungsModulus", 11000}, {"PoissonRatio", 0.37}}, {}, &error), qPrintable(error));
            QString note;
            QVERIFY2(gf::core::giveMaterial(study, "Part", "Laminate", &note, &error), qPrintable(error));
        }
        MainWindow w;
        w.resize(1500, 1400);
        w.show();
        const QString study = dir.filePath("box");
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *hint = w.findChild<QLabel *>("nextStep");
        auto turned = [&](const QString &folder) { return gf::core::readStudy(folder, &error).setup.orientations; };

        // A material the same in all directions: no word of directions, by the face or in its Properties.
        w.findChild<QAction *>("pqZMinus")->trigger();  // from above
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 5, 10, 30));
        QVERIFY(!props->findChild<QPushButton *>("xOut"));
        tree->setCurrentItem(findItem(tree, "Laminate"));
        for (const auto *label : props->findChildren<QLabel *>())
            QVERIFY2(!label->text().contains("direction"), qPrintable(label->text()));
        QVERIFY(!w.findChild<QAction *>("askMaterialAxes")->isVisible());
        const QString next = hint->text();
        w.findChild<QAction *>("giveDirections")->trigger();
        QTRY_COMPARE(findItem(tree, "Laminate")->text(1), QString("values in the study, values by direction"));
        QVERIFY(!w.findChild<QAction *>("giveDirections")->isEnabled());
        // Limits: none shown until asked for; one typed is kept, nonsense is not, and none again.
        QVERIFY(!props->findChild<QWidget *>("limitsForm"));
        w.findChild<QAction *>("giveLimits")->trigger();
        auto typed = [&](const char *text) {
            auto *e = props->findChild<QLineEdit *>("limit:Y tension");
            QVERIFY(e);
            e->setText(text);
            props->findChild<QPushButton *>("applyLimits")->click();
        };
        auto limits = [&] { return gf::core::readStudy(study, &error).setup.materials.front().limits; };
        typed("-3");
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Cannot take -3 as a limit"));
        QVERIFY(limits().empty());
        typed("3.5");
        QTRY_COMPARE(limits(), (std::map<QString, double>{{"Y tension", 3.5}}));
        QTRY_COMPARE(props->findChild<QLineEdit *>("limit:Y tension")->text(), QString("3.5"));
        QVERIFY(!w.findChild<QAction *>("giveLimits")->isEnabled());
        QCOMPARE(hint->text(), next);
        if (const QString to = qEnvironmentVariable("GF_LIMITS_PNG"); !to.isEmpty()) {
            QTest::qWait(500);
            for (QWidget *up = props; up; up = up->parentWidget())
                if (auto *area = qobject_cast<QScrollArea *>(up))
                    area->ensureWidgetVisible(props->findChild<QWidget *>("applyLimits"));
            QTest::qWait(300);
            w.grab().save(to);
        }
        typed("");
        QTRY_VERIFY(limits().empty());
        // Only now is the stress in its axes offered, for a step that gives a stress; and given once asked for.
        tree->setCurrentItem(findItem(tree, "Step 1"));
        auto *ask = w.findChild<QAction *>("askMaterialAxes");
        QVERIFY(ask->isVisible() && ask->isEnabled() && !ask->isChecked());
        ask->trigger();
        QTRY_VERIFY(gf::core::readStudy(study, &error).setup.steps.front().output.contains(gf::core::kStressInMaterialAxes));
        QVERIFY(ask->isChecked());
        ask->trigger();
        QTRY_VERIFY(!gf::core::readStudy(study, &error).setup.steps.front().output.contains(gf::core::kStressInMaterialAxes));
        QCOMPARE(hint->text(), next);  // nothing more is wanted of anyone
        QVERIFY(turned(study).empty());
        tree->setCurrentItem(findItem(tree, "Part"));
        QCOMPARE(props->findChild<QLabel *>("turned:Part")->text(), QString("its X, Y and Z as the model's"));

        // Out of the top: X up, Y along the model's axis most square to it.
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 5, 10, 30));
        QVERIFY(props->findChild<QPushButton *>("yOut"));
        clickLaidOut(props->findChild<QPushButton *>("xOut"));
        QTRY_COMPARE(gf::core::orientationWords(turned(study).at("Part")), QString("X along z, Y along x"));
        QCOMPARE(props->findChild<QLabel *>("turned:Part")->text(), QString("X along z, Y along x"));
        // Its arrows in the ember of what is chosen in the tree, and in their own tan once a face is picked: seen
        // on the shaft of the one along Y, from above.
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto shaft = [&] { return w.grab().toImage().pixelColor(view->mapTo(&w, onScreen(w, 6.5, 10, 15))); };
        QTRY_VERIFY2(shaft().red() > 2 * shaft().green(), qPrintable(shaft().name()));
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 2, 4, 30));
        QTRY_VERIFY2(shaft().red() < 1.5 * shaft().green() && shaft().red() > 1.3 * shaft().blue(), qPrintable(shaft().name()));
        if (!screenshot.isEmpty())
            QTest::qWait(300), w.grab().save(screenshot.chopped(4) + "-pick.png");

        // Typed at an angle; what says nothing is not taken; and all left empty is the model's again.
        tree->setCurrentItem(findItem(tree, "Part"));
        props->findChild<QLineEdit *>("materialX")->setText("sideways");
        clickLaidOut(props->findChild<QPushButton *>("applyOrientation"));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("its X takes an axis (x, -y) or three numbers"));
        props->findChild<QLineEdit *>("materialX")->setText("0, 0.5, 1");
        clickLaidOut(props->findChild<QPushButton *>("applyOrientation"));
        QTRY_COMPARE(gf::core::orientationWords(turned(study).at("Part")), QString("X along (0, 0.5, 1), Y along x"));
        if (!screenshot.isEmpty()) {
            w.findChild<QAction *>("pqXPlus")->trigger();
            QTest::qWait(300);
            w.grab().save(screenshot);
        }
        QTRY_COMPARE(props->findChild<QLineEdit *>("materialX")->text(), QString("0, 0.5, 1"));
        props->findChild<QLineEdit *>("materialX")->clear();
        props->findChild<QLineEdit *>("materialY")->clear();
        clickLaidOut(props->findChild<QPushButton *>("applyOrientation"));
        QTRY_VERIFY(turned(study).empty());

        // About the axis of a bore.
        const QString ring = dir.filePath("quarter-ring");
        QVERIFY2(gf::core::makeByDirection(ring, "Laminate", &error), qPrintable(error));
        QVERIFY(w.openStudy(ring));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("pqXMinus")->trigger();
        const double c = std::sqrt(0.5);
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 20 * c, 20 * c, 2));
        QVERIFY(props->findChild<QPushButton *>("aboutAxis") && !props->findChild<QPushButton *>("xOut"));
        clickLaidOut(props->findChild<QPushButton *>("aboutAxis"));
        QTRY_COMPARE(gf::core::orientationWords(turned(ring).at("Part")), QString("X along z, Y out from the line through 0, 0, 0"));
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-ring.png");
        }
    }

    // The ceramic strip on steel (examples/piezo-strip) by clicks: poled out of a face, an
    // electrode on it and one between the two parts, held at its end.
    void a_piezo_strip_is_set_up_in_the_window()
    {
        QTemporaryDir dir;
        const QString study = dir.filePath("strip");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_EXAMPLES) + "/piezo-strip/strip.step", 2, &error), qPrintable(error));
        QVERIFY2(gf::core::addStep(study, "Bending", &error, gf::core::kPiezo), qPrintable(error));
        MainWindow w;
        w.resize(1400, 1000);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *hint = w.findChild<QLabel *>("nextStep");
        QVERIFY2(hint->text().startsWith("Choose the ceramic"), qPrintable(hint->text()));

        // The ceramic from the material window, as it goes on every solid; steel for the other.
        QTimer::singleShot(0, &w, [&] {
            auto *cards = w.findChild<gf::gui::MaterialWindow *>("materialWindow");
            QVERIFY(cards);
            auto *list = cards->findChild<QTreeWidget *>();
            QTreeWidgetItem *first = list->topLevelItem(0);
            while (first && first->text(0) != "Piezoelectric ceramics")
                first = list->itemBelow(first);
            QVERIFY(first && first->childCount() == 4);
            list->setCurrentItem(first->child(0));
            if (!screenshot.isEmpty())
                QTest::qWait(200), cards->grab().save(screenshot.chopped(4) + "-ceramics.png");
            cards->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        w.findChild<QAction *>("addMaterial")->trigger();
        QTRY_VERIFY(findItem(tree, "PZT-4"));
        QCOMPARE(findItem(tree, "PZT-4")->text(1), QString("piezoelectric ceramic PZT-4"));
        QVERIFY2(gf::core::addMaterial(study, "Steel", {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}}, {}, &error), qPrintable(error));
        QVERIFY2(gf::core::addGroup(study, gf::core::Group{"Base", {}, {2}, {}}, &error), qPrintable(error));
        QString note;
        QVERIFY2(gf::core::giveMaterial(study, "Base", "Steel", &note, &error), qPrintable(error));
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY2(hint->text().startsWith("Say which way the ceramic is poled"), qPrintable(hint->text()));

        w.findChild<QAction *>("pqZMinus")->trigger();  // from above
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 1, 1));
        QVERIFY(props->findChild<QPushButton *>("poleOut") && props->findChild<QLineEdit *>("potentialValue"));
        QTRY_VERIFY(props->findChild<QToolButton *>("kind:force")->isVisibleTo(props) && !props->findChild<QToolButton *>("kind:elastic")->isVisibleTo(props));
        if (!screenshot.isEmpty())
            w.grab().save(screenshot.chopped(4) + "-pick.png");
        clickLaidOut(props->findChild<QPushButton *>("poleOut"));
        QTreeWidgetItem *poled = nullptr;
        QTRY_VERIFY((poled = findItem(tree, "Poled: Part without Base")));
        QCOMPARE(poled->text(1), QString("outward normal of face 6"));
        auto now = [&] { return gf::core::readStudy(study, &error).setup.steps.at(0); };
        QCOMPARE(now().poling.at(0).along, (std::array<double, 3>{0, 0, 1}));
        clickLaidOut(props->findChild<QPushButton *>("poleReverse"));
        QTRY_COMPARE(now().poling.at(0).along, (std::array<double, 3>{0, 0, -1}));
        // Out of the same face again: the same poling turned, not a second one.
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 1, 1));
        clickLaidOut(props->findChild<QPushButton *>("poleOut"));
        QTRY_COMPARE(now().poling.at(0).along, (std::array<double, 3>{0, 0, 1}));
        QCOMPARE(now().poling.size(), size_t(1));
        QVERIFY2(hint->text().startsWith("Give the ceramic its electrodes"), qPrintable(hint->text()));

        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 1, 1));
        QTest::keyClicks(props->findChild<QLineEdit *>("potentialValue"), "200");
        clickLaidOut(props->findChild<QPushButton *>("applyPotential"));
        QTRY_VERIFY(findItem(tree, "Electrode: Face 6"));
        QCOMPARE(findItem(tree, "Electrode: Face 6")->text(1), QString("200 V"));

        // The steel hidden from below; the bond under it an electrode, unconnected, then at 0 V.
        w.findChild<QAction *>("pqZPlus")->trigger();
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 1, -1));
        QVERIFY(!props->findChild<QPushButton *>("poleOut"));  // steel is not poled
        w.findChild<QAction *>("hideSolid")->trigger();
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 1, 0));
        QCOMPARE(propertyValue(props, "Picked"), QString("face 5"));
        auto *what = props->findChild<QComboBox *>("potentialWhat");
        what->setCurrentIndex(1);
        QVERIFY(!props->findChild<QLineEdit *>("potentialValue")->isVisibleTo(props));
        clickLaidOut(props->findChild<QPushButton *>("applyPotential"));
        QTRY_VERIFY(findItem(tree, "Electrode: Face 5"));
        QVERIFY(findItem(tree, "Electrode: Face 5")->text(1).startsWith("unconnected"));
        QVERIFY(w.findChild<QLabel *>("hiddenSolids")->isVisible());  // still hidden once applied
        props->findChild<QComboBox *>("potentialWhat")->setCurrentIndex(0);
        auto *value = props->findChild<QLineEdit *>("potentialValue");
        value->clear();
        QTest::keyClicks(value, "0");
        clickLaidOut(props->findChild<QPushButton *>("applyPotential"));
        QTRY_COMPARE(findItem(tree, "Electrode: Face 5")->text(1), QString("0 V, ground"));
        if (!screenshot.isEmpty()) {
            w.findChild<QAction *>("showSolids")->trigger();
            w.findChild<QAction *>("pqIsometricView")->trigger();
            QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 1, 1));
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-strip.png");
        }

        QVERIFY2(hint->text().startsWith("Hold the part"), qPrintable(hint->text()));
        w.findChild<QAction *>("showSolids")->trigger();
        w.findChild<QAction *>("pqXPlus")->trigger();
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 0, 1, 0.5));
        QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, onScreen(w, 0, 1, -0.5));
        QTest::mouseClick(props->findChild<QToolButton *>("kind:fixed"), Qt::LeftButton);
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_VERIFY2(hint->text().startsWith("Mesh ready. Press Run (F5) to solve with openCFS"), qPrintable(hint->text()));
        const gf::core::Setup made = gf::core::readStudy(study, &error).setup;
        QVERIFY2(error.isEmpty() && made.supports.size() == 1 && made.supports[0].fixed, qPrintable(error));
        QVERIFY(gf::core::readStudy(study, &error).step("solve")->parameters["kind"] == gf::core::kPiezoStatic);
    }

    void an_electric_field_is_set_up_in_the_window()
    {
        QTemporaryDir dir;
        const QString from = QString(GF_EXAMPLES) + "/spherical-capacitor", to = dir.filePath("capacitor");
        QDir().mkpath(to);
        QVERIFY(QFile::copy(from + "/gap.step", to + "/gap.step"));
        QFile in(from + "/study.json");
        QVERIFY(in.open(QIODevice::ReadOnly));
        QByteArray text = in.readAll();
        QVERIFY(text.contains(",\n     {\"group\": \"Outer sphere\", \"potential\": 0}"));
        text.replace(",\n     {\"group\": \"Outer sphere\", \"potential\": 0}", "").replace("\"maxSize\": 1.5", "\"maxSize\": 5");
        QFile out(to + "/study.json");
        QVERIFY(out.open(QIODevice::WriteOnly) && out.write(text) == text.size());
        out.close();

        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(to));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing() && w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *hint = w.findChild<QLabel *>("nextStep");
        QCOMPARE(hint->text(), QString("Hold the other conductor at another potential, 0 V for ground: click its faces, then give the "
                                       "volts in Properties."));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QVERIFY(findItem(tree, "Potential: Inner sphere") && findItem(tree, "Other faces") && !findItem(tree, "Supports"));

        // The outer sphere clicked: a potential, and nothing else.
        const double r = 20 / std::sqrt(3.0);
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, r, r, r));
        auto *props = w.findChild<QWidget *>("properties");
        QCOMPARE(propertyValue(props, "Picked"), QString("face 1"));
        QVERIFY(!props->findChild<QToolButton *>("kind:move") && !props->findChild<QToolButton *>("flow:outlet"));
        auto *value = props->findChild<QLineEdit *>("potentialValue");
        QVERIFY(value);
        clickLaidOut(props->findChild<QPushButton *>("applyPotential"));  // nothing typed: nothing written
        QVERIFY(!findItem(tree, "Potential: Outer sphere"));
        QTest::keyClicks(value, "0");
        clickLaidOut(props->findChild<QPushButton *>("applyPotential"));
        QTRY_VERIFY(findItem(tree, "Potential: Outer sphere"));
        QCOMPARE(findItem(tree, "Potential: Outer sphere")->text(1), QString("0 V, ground"));
        QCOMPARE(hint->text(), QString("Mesh ready. Press Run (F5) to solve the electric field with openCFS."));

        // Edited where it stands, and deleted.
        tree->setCurrentItem(findItem(tree, "Potential: Inner sphere"));
        props = w.findChild<QWidget *>("properties");
        value = props->findChild<QLineEdit *>("potentialValue");
        QCOMPARE(value->text(), QString("1000"));
        value->selectAll();
        QTest::keyClicks(value, "250");
        clickLaidOut(props->findChild<QPushButton *>("applyPotential"));
        QTRY_COMPARE(findItem(tree, "Potential: Inner sphere")->text(1), QString("250 V"));
        tree->setCurrentItem(findItem(tree, "Potential: Outer sphere"));
        clickLaidOut(w.findChild<QWidget *>("properties")->findChild<QPushButton *>("removePotential"));
        QTRY_VERIFY(!findItem(tree, "Potential: Outer sphere"));
        QVERIFY(findItem(tree, "Potential: Inner sphere"));
    }

    // An acoustic resonance (study spec 4.18): the organ pipe's example
    // without its mouth; an end clicked is offered to be opened, nothing else.
    void an_organ_pipes_mouth_is_opened_in_the_window()
    {
        QTemporaryDir dir;
        const QString from = QString(GF_EXAMPLES) + "/organ-pipe", to = dir.filePath("pipe");
        QDir().mkpath(to);
        QVERIFY(QFile::copy(from + "/pipe.step", to + "/pipe.step") && QFile::copy(from + "/study.json", to + "/study.json"));
        QString error;
        QVERIFY(gf::core::removeItem(to, "opening:0:0", &error));

        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(to));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing() && w.findChild<QAction *>("run")->isEnabled(), 60000);
        QCOMPARE(w.findChild<QLabel *>("nextStep")->text(), QString("Mesh ready. Faces open to the air: click them, then Open in Properties. "
                                                                    "Press Run (F5) to find what it rings at with openCFS."));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QVERIFY(findItem(tree, "Walls") && !findItem(tree, "Supports") && !findItem(tree, "Opening: Mouth"));
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, 1000, 0, 0));
        auto *props = w.findChild<QWidget *>("properties");
        QCOMPARE(propertyValue(props, "Picked"), QString("face 2"));
        QVERIFY(!props->findChild<QToolButton *>("kind:move") && !props->findChild<QLineEdit *>("potentialValue"));
        clickLaidOut(props->findChild<QPushButton *>("applyOpening"));
        QTRY_VERIFY(findItem(tree, "Opening: Mouth"));
        QCOMPARE(findItem(tree, "Opening: Mouth")->text(1), QString("open to the air: no sound pressure there"));
        tree->setCurrentItem(findItem(tree, "Opening: Mouth"));
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-opening.png");
        }
        clickLaidOut(w.findChild<QWidget *>("properties")->findChild<QPushButton *>("removeOpening"));
        QTRY_VERIFY(!findItem(tree, "Opening: Mouth"));
    }

    // An electric current (study spec 4.17): the busbar's example without
    // what drives it; the end it enters by clicked and given its amperes.
    void an_electric_current_is_given_in_amperes_in_the_window()
    {
        QTemporaryDir dir;
        const QString from = QString(GF_EXAMPLES) + "/copper-busbar", to = dir.filePath("bar");
        QDir().mkpath(to);
        QVERIFY(QFile::copy(from + "/bar.step", to + "/bar.step"));
        QFile in(from + "/study.json");
        QVERIFY(in.open(QIODevice::ReadOnly));
        QByteArray text = in.readAll();
        const QByteArray given = "{\"group\": \"Enters\", \"current\": 100},";
        QVERIFY(text.contains(given));
        text.replace(given, "").replace("\"maxSize\": 2", "\"maxSize\": 5");
        QFile out(to + "/study.json");
        QVERIFY(out.open(QIODevice::WriteOnly) && out.write(text) == text.size());
        out.close();

        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(to));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing() && w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *hint = w.findChild<QLabel *>("nextStep");
        QCOMPARE(hint->text(), QString("Say what drives the current: click the faces it enters by, then give its amperes or their volts in "
                                       "Properties."));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, -20, 0, 2.5));
        auto *props = w.findChild<QWidget *>("properties");
        QCOMPARE(propertyValue(props, "Picked"), QString("face 1"));
        QVERIFY(props->findChild<QLineEdit *>("potentialValue"));
        auto *what = props->findChild<QComboBox *>("potentialWhat");
        QVERIFY(what);
        what->setCurrentIndex(what->findData("current"));
        QTest::keyClicks(props->findChild<QLineEdit *>("potentialValue"), "100");
        clickLaidOut(props->findChild<QPushButton *>("applyPotential"));
        QTRY_VERIFY(findItem(tree, "Current: Enters"));
        QCOMPARE(findItem(tree, "Current: Enters")->text(1), QString("100 A into the part"));
        tree->setCurrentItem(findItem(tree, "Current: Enters"));
        QCOMPARE(propertyValue(w.findChild<QWidget *>("properties"), "Kind"), QString("current"));
        QCOMPARE(hint->text(), QString("Mesh ready. Press Run (F5) to solve the current with openCFS."));
        // Edited where it stands, it is still a current.
        tree->setCurrentItem(findItem(tree, "Current: Enters"));
        props = w.findChild<QWidget *>("properties");
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-amperes.png");
        }
        QCOMPARE(props->findChild<QComboBox *>("potentialWhat")->currentData().toString(), QString("current"));
        QCOMPARE(props->findChild<QLineEdit *>("potentialValue")->text(), QString("100"));
    }

    // A magnetic field (study spec 4.19): the wire in its iron tube without what
    // drives it; the wire's end clicked and given its amperes.
    void a_magnetic_fields_current_is_given_in_the_window()
    {
        QTemporaryDir dir;
        const QString from = QString(GF_EXAMPLES) + "/wire-in-iron-tube", to = dir.filePath("wire");
        QDir().mkpath(to);
        QVERIFY(QFile::copy(from + "/wire.step", to + "/wire.step"));
        QFile in(from + "/study.json");
        QVERIFY(in.open(QIODevice::ReadOnly));
        QByteArray text = in.readAll();
        const QByteArray given = "{\"group\": \"Leaves\", \"potential\": 0}";
        QVERIFY(text.contains(",\n     " + given));
        text.replace("{\"group\": \"Enters\", \"current\": 100},", "");
        QFile out(to + "/study.json");
        QVERIFY(out.open(QIODevice::WriteOnly) && out.write(text) == text.size());
        out.close();

        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(to));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing() && w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *hint = w.findChild<QLabel *>("nextStep");
        QVERIFY(hint->text().startsWith("Say what drives the current"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QVERIFY(findItem(tree, "Other faces"));
        QCOMPARE(findItem(tree, "Other faces")->text(1), QString("no current and no field through them"));
        w.findChild<QAction *>("pqZPlus")->trigger();
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, 1, 1, 0));
        auto *props = w.findChild<QWidget *>("properties");
        QCOMPARE(propertyValue(props, "Picked"), QString("face 3"));
        auto *what = props->findChild<QComboBox *>("potentialWhat");
        QVERIFY(what);
        what->setCurrentIndex(what->findData("current"));
        QTest::keyClicks(props->findChild<QLineEdit *>("potentialValue"), "100");
        clickLaidOut(props->findChild<QPushButton *>("applyPotential"));
        QTRY_VERIFY(findItem(tree, "Current: Enters"));
        QCOMPARE(hint->text(), QString("Mesh ready. Press Run (F5) to solve the magnetic field with openCFS."));
        if (!screenshot.isEmpty()) {
            tree->setCurrentItem(findItem(tree, "Current: Enters"));
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-magnetic.png");
        }
    }

    // A flow set up from the window (study spec 4.10, added 2026-12-13):
    // the pipe's example without its outlet; the status bar asks for it, a
    // face clicked is offered the flow's choices, not a support or load;
    // the inlet's speed edited where it stands; Add Step offers Flow.
    void a_flow_is_set_up_in_the_window()
    {
        QTemporaryDir dir;
        const QString from = QString(GF_EXAMPLES) + "/pipe-flow", to = dir.filePath("pipe-flow");
        QDir().mkpath(to);
        for (const char *f : {"pipe.step", "Water.FCMat"})
            QVERIFY(QFile::copy(from + "/" + f, to + "/" + f));
        QFile in(from + "/study.json");
        QVERIFY(in.open(QIODevice::ReadOnly));
        QJsonObject study = QJsonDocument::fromJson(in.readAll()).object();
        QJsonObject setup = study["setup"].toObject();
        QJsonArray steps = setup["steps"].toArray();
        QJsonObject flow = steps[0].toObject();
        flow.remove("outlets");
        steps[0] = flow;
        setup["steps"] = steps;
        study["setup"] = setup;
        QJsonArray graph = study["steps"].toArray();
        QJsonObject mesh = graph[1].toObject();
        mesh["parameters"] = QJsonObject{{"maxSize", 2}, {"order", 1}};  // quicker
        graph[1] = mesh;
        study["steps"] = graph;
        QFile out(to + "/study.json");
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(QJsonDocument(study).toJson());
        out.close();

        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(to));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing() && w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *hint = w.findChild<QLabel *>("nextStep");
        QCOMPARE(hint->text(),
                 QString("Where the fluid leaves: click the outlet's faces, then choose Outlet in Properties."));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QVERIFY(findItem(tree, "Inlet: Inlet") && findItem(tree, "Walls"));
        QVERIFY(!findItem(tree, "Supports"));

        // The outlet's end, z = 200 mm, clicked: the flow's form.
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 1, 1, 200));
        QCOMPARE(propertyValue(props, "Picked"), QString("face 2"));
        QVERIFY(!props->findChild<QToolButton *>("kind:move"));
        auto *outlet = props->findChild<QToolButton *>("flow:outlet");
        QVERIFY(outlet);
        QTest::mouseClick(outlet, Qt::LeftButton);
        QCOMPARE(props->findChild<QLineEdit *>("flowValue")->placeholderText(), QString("0"));
        clickLaidOut(props->findChild<QPushButton *>("applyFlow"));
        QTRY_VERIFY(findItem(tree, "Outlet: Outlet"));
        QCOMPARE(findItem(tree, "Outlet: Outlet")->text(1), QString("out at 0 MPa"));
        QCOMPARE(hint->text(), QString("Mesh ready. Press Run (F5) to solve the flow with OpenFOAM."));

        // The inlet's speed, edited.
        tree->setCurrentItem(findItem(tree, "Inlet: Inlet"));
        props = w.findChild<QWidget *>("properties");
        auto *value = props->findChild<QLineEdit *>("flowValue");
        QVERIFY(value && props->findChild<QToolButton *>("flow:inlet")->isChecked());
        QCOMPARE(value->text(), QString("10"));
        value->selectAll();
        QTest::keyClicks(value, "20");
        clickLaidOut(props->findChild<QPushButton *>("applyFlow"));
        QTRY_COMPARE(findItem(tree, "Inlet: Inlet")->text(1), QString("20 mm/s in"));
        QFile f(to + "/study.json");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(f.readAll()).contains("\"speed\": 20"));
        f.close();  // or Windows does not let the next edit replace it

        // Driven by a pressure instead, and back.
        tree->setCurrentItem(findItem(tree, "Inlet: Inlet"));
        props = w.findChild<QWidget *>("properties");
        auto *given = props->findChild<QComboBox *>("inletGiven");
        QVERIFY(given);
        QTRY_VERIFY(given->isVisibleTo(props));
        given->setCurrentIndex(1);
        value = props->findChild<QLineEdit *>("flowValue");
        QCOMPARE(value->text(), QString());
        QTest::keyClicks(value, "0.001");
        clickLaidOut(props->findChild<QPushButton *>("applyFlow"));
        QTRY_COMPARE(findItem(tree, "Inlet: Inlet")->text(1), QString("total pressure 0.001 MPa"));
        tree->setCurrentItem(findItem(tree, "Inlet: Inlet"));
        props = w.findChild<QWidget *>("properties");
        given = props->findChild<QComboBox *>("inletGiven");
        QCOMPARE(given->currentIndex(), 1);
        QCOMPARE(props->findChild<QLineEdit *>("flowValue")->text(), QString("0.001"));
        given->setCurrentIndex(0);
        QCOMPARE(props->findChild<QLineEdit *>("flowValue")->text(), QString());
        QTest::keyClicks(props->findChild<QLineEdit *>("flowValue"), "20");
        // The same speed on average, fully developed: the number stays.
        given->setCurrentIndex(2);
        QCOMPARE(props->findChild<QLineEdit *>("flowValue")->text(), QString("20"));
        clickLaidOut(props->findChild<QPushButton *>("applyFlow"));
        QTRY_COMPARE(findItem(tree, "Inlet: Inlet")->text(1), QString("20 mm/s in on average, fully developed"));
        tree->setCurrentItem(findItem(tree, "Inlet: Inlet"));
        props = w.findChild<QWidget *>("properties");
        given = props->findChild<QComboBox *>("inletGiven");
        QCOMPARE(given->currentIndex(), 2);
        given->setCurrentIndex(0);
        clickLaidOut(props->findChild<QPushButton *>("applyFlow"));
        QTRY_COMPARE(findItem(tree, "Inlet: Inlet")->text(1), QString("20 mm/s in"));
        props = w.findChild<QWidget *>("properties");

        // Over time, from the step's Properties, and steady again.
        tree->setCurrentItem(findItem(tree, "Flow"));
        props = w.findChild<QWidget *>("properties");
        auto *inTime = props->findChild<QComboBox *>("edit:over time");
        QVERIFY(inTime && !props->findChild<QLineEdit *>("edit:duration"));
        inTime->setCurrentIndex(1);
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(findItem(tree, "Flow")->text(1), QString("flow over 1 s, laminar"));
        tree->setCurrentItem(findItem(tree, "Flow"));
        props = w.findChild<QWidget *>("properties");
        auto *lasts = props->findChild<QLineEdit *>("edit:duration");
        QVERIFY(lasts && props->findChild<QLineEdit *>("edit:keep every") && !props->findChild<QLineEdit *>("edit:iterations"));
        lasts->selectAll();
        QTest::keyClicks(lasts, "10");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(findItem(tree, "Flow")->text(1), QString("flow over 10 s, laminar"));

        // The inlet may then vary: by a table, its rows pasted, that repeats.
        tree->setCurrentItem(findItem(tree, "Inlet: Inlet"));
        props = w.findChild<QWidget *>("properties");
        auto *varies = props->findChild<QComboBox *>("inletVaries");
        auto *shares = props->findChild<QTableWidget *>("shareTable");
        QVERIFY(varies && shares);
        QTRY_VERIFY(varies->isVisibleTo(props) && !shares->isVisibleTo(props));
        varies->setCurrentIndex(2);
        QTRY_VERIFY(shares->isVisibleTo(props) && props->findChild<QWidget *>("sharePlot")->isVisibleTo(props));
        QCOMPARE(shares->rowCount(), 2);
        shares->setCurrentCell(0, 0);
        QApplication::clipboard()->setText("time s,share\n0,1\n0.3,oops\n");
        QTest::keyClick(shares, Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Cannot paste: line 3 is not a pair of numbers: 0.3,oops"));
        QCOMPARE(shares->rowCount(), 2);
        QApplication::clipboard()->setText("time s,share\n0,1\n0.3,0.5\n0.8,1\n");
        QTest::keyClick(shares, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(shares->rowCount(), 3);
        clickLaidOut(props->findChild<QPushButton *>("applyFlow"));
        QTRY_COMPARE(findItem(tree, "Inlet: Inlet")->text(1), QString("20 mm/s in, times a share that repeats every 0.8 s"));
        // Kept in the form, and always all of it again.
        tree->setCurrentItem(findItem(tree, "Inlet: Inlet"));
        props = w.findChild<QWidget *>("properties");
        varies = props->findChild<QComboBox *>("inletVaries");
        QCOMPARE(varies->currentIndex(), 2);
        QCOMPARE(props->findChild<QTableWidget *>("shareTable")->rowCount(), 3);
        varies->setCurrentIndex(0);
        clickLaidOut(props->findChild<QPushButton *>("applyFlow"));
        QTRY_COMPARE(findItem(tree, "Inlet: Inlet")->text(1), QString("20 mm/s in"));
        // Over time and turbulent: the inlet has its turbulence and its table.
        tree->setCurrentItem(findItem(tree, "Flow"));
        props = w.findChild<QWidget *>("properties");
        QVERIFY(props->findChild<QComboBox *>("edit:turbulence"));
        props->findChild<QComboBox *>("edit:turbulence")->setCurrentText("k-omega SST");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(findItem(tree, "Flow")->text(1), QString("flow over 10 s, turbulent, k-omega SST"));
        tree->setCurrentItem(findItem(tree, "Inlet: Inlet"));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QLineEdit *>("turbulenceIntensity")->isVisibleTo(props)
                    && props->findChild<QComboBox *>("inletVaries")->isVisibleTo(props));
        tree->setCurrentItem(findItem(tree, "Flow"));
        props = w.findChild<QWidget *>("properties");
        props->findChild<QComboBox *>("edit:turbulence")->setCurrentText("laminar");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(findItem(tree, "Flow")->text(1), QString("flow over 10 s, laminar"));
        tree->setCurrentItem(findItem(tree, "Flow"));
        props = w.findChild<QWidget *>("properties");
        props->findChild<QComboBox *>("edit:over time")->setCurrentIndex(0);
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(findItem(tree, "Flow")->text(1), QString("steady flow, laminar"));
        tree->setCurrentItem(findItem(tree, "Inlet: Inlet"));
        props = w.findChild<QWidget *>("properties");

        // Made turbulent in the step's Properties; the inlet then has a
        // turbulence of its own, 5 % offered.
        QVERIFY(!props->findChild<QLineEdit *>("turbulenceIntensity")->isVisibleTo(props));
        tree->setCurrentItem(findItem(tree, "Flow"));
        props = w.findChild<QWidget *>("properties");
        auto *model = props->findChild<QComboBox *>("edit:turbulence");
        QVERIFY(model && !props->findChild<QLineEdit *>("edit:initial"));
        model->setCurrentText("k-omega SST");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(findItem(tree, "Flow")->text(1), QString("steady flow, turbulent, k-omega SST"));
        tree->setCurrentItem(findItem(tree, "Inlet: Inlet"));
        props = w.findChild<QWidget *>("properties");
        auto *swirl = props->findChild<QLineEdit *>("turbulenceIntensity");
        QVERIFY(swirl);
        QTRY_VERIFY(swirl->isVisibleTo(props));
        // Every choice whole in the panel ("Symmetry" was cut at its edge).
        auto *plane = props->findChild<QToolButton *>("flow:symmetry");
        auto *panel = w.findChild<QScrollArea *>("propertiesScroll")->viewport();
        // Laid out first, its full height, or the check is of nothing.
        QTRY_VERIFY(plane->isVisible() && plane->height() >= plane->sizeHint().height());
        QTRY_VERIFY(plane->mapTo(panel, QPoint(plane->width(), 0)).x() <= panel->width());
        QCOMPARE(swirl->text(), QString("5"));
        swirl->selectAll();
        QTest::keyClicks(swirl, "10");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-turbulence.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyFlow"));
        QTRY_COMPARE(findItem(tree, "Inlet: Inlet")->text(1), QString("20 mm/s in, turbulence 10 %"));

        // Add Step offers Flow, beside Static and Buckling.
        w.findChild<QAction *>("addStep")->trigger();
        auto *kind = w.findChild<QWidget *>("properties")->findChild<QComboBox *>("stepKind");
        QVERIFY(kind && kind->findData("flow") >= 0);
    }

    // The fluid inside a flanged pipe (study spec 2.1, "inside", added
    // 2026-12-23): a face it touches picked, then the ends around it; the
    // water shown with ends of its own; and the part again.
    void the_fluid_inside_a_part_is_picked_and_meshed()
    {
        QTemporaryDir dir;
        const QString study = dir.filePath("flange");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/flange.step", 2, &error), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        // From below: the step in the bore (z = 25), seen up the bore, and
        // the flange's underside.
        w.findChild<QAction *>("pqZPlus")->trigger();
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 4, 0, 25));
        QCOMPARE(propertyValue(props, "Picked"), QString("face 11"));
        QVERIFY(!props->findChild<QPushButton *>("fluidInside"));  // an opening is wanted too
        QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, onScreen(w, 9, 9, 0));
        // From above: the ring at the far end.
        w.findChild<QAction *>("pqZMinus")->trigger();
        QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, onScreen(w, 5.5, 0, 40));
        auto *inside = props->findChild<QPushButton *>("fluidInside");
        QVERIFY(inside);
        QVERIFY2(inside->toolTip().contains("from face 11"), qPrintable(inside->toolTip()));
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-inside-picked.png");
        }
        QTest::mouseClick(inside, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        const gf::core::Study s = gf::core::readStudy(study, &error);
        QCOMPARE(s.step("mesh")->parameters["inside"].toObject()["wet"].toInt(), 11);
        QCOMPARE(s.step("mesh")->parameters["inside"].toObject()["openings"].toArray().size(), 2);
        // The water: its end at z = 0 is a face of its own, where the part
        // had a hole.
        w.findChild<QAction *>("pqZPlus")->trigger();
        if (!screenshot.isEmpty()) {
            w.findChild<QAction *>("pqIsometricView")->trigger();
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-inside-water.png");
            w.findChild<QAction *>("pqZPlus")->trigger();
        }
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 1, 1, 0));
        QCOMPARE(propertyValue(props, "Picked"), QString("face 4"));
        // The part again, from the mesh's own Properties.
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == "mesh:mesh")
                tree->setCurrentItem(*it);
        QVERIFY(props->findChild<QPushButton *>("meshPart"));
        // Nothing of the mesh's Properties cut off at the panel's edge.
        auto *panel = w.findChild<QScrollArea *>("propertiesScroll")->viewport();
        QTRY_VERIFY2(props->width() <= panel->width(),
                     qPrintable(QString("%1 wide in %2").arg(props->width()).arg(panel->width())));
        QVERIFY2(w.findChild<QLabel *>("nextStep")->text().contains("Add Step, Flow"),
                 qPrintable(w.findChild<QLabel *>("nextStep")->text()));
        clickLaidOut(props->findChild<QPushButton *>("meshPart"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(!gf::core::readStudy(study, &error).step("mesh")->parameters.contains("inside"));
    }

    void gridforge_is_told_from_paraview_at_a_glance()
    {
        // David, 2026-11-17: ParaView's layout, GridForge's own colours.
        MainWindow w;
        w.show();
        auto *hint = w.findChild<QLabel *>("nextStep");
        QVERIFY(hint && hint->isVisible());
        QCOMPARE(hint->text(), QString("Open a study: File, Open Study, or make one from a part's geometry: File, New Study from Geometry."));
        // In the status bar, in its own colours; nothing over the view but its tabs
        // (David, 2026-12-25; an ember hint there before).
        QVERIFY(w.statusBar()->isAncestorOf(hint));
        QVERIFY(!hint->autoFillBackground());
        QCOMPARE(w.findChild<QWidget *>("viewRow")->y(), 0);
        // A message shows over it, and gives way to it again.
        w.statusBar()->showMessage("a message", 100);
        QVERIFY(!hint->isVisible());
        QTRY_VERIFY(hint->isVisible());
        // A selection is a light ember tint with dark text (David,
        // 2026-12-12: soften it); full ember stays for the
        // line under the selected tab and Apply.
        const QColor selected = w.palette().color(QPalette::Highlight);
        QVERIFY(selected.lightness() > 200 && selected.red() > selected.green() && selected.green() > selected.blue());
        QVERIFY(w.palette().color(QPalette::HighlightedText).lightness() < 90);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
        QVERIFY(r->GetGradientBackground());
        double bottom[3];
        r->GetBackground(bottom);
        // Graphite, not ParaView's (0.32, 0.34, 0.43); lightened a shade
        // (David, 2026-11-18) from (0.105, 0.112, 0.122).
        QVERIFY(bottom[0] > 0.15 && bottom[0] < 0.25 && bottom[2] < 0.25);
    }

    void the_status_bar_follows_the_study_through_a_solve()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        auto *hint = w.findChild<QLabel *>("nextStep");
        QCOMPARE(hint->text(), QString("Meshing box.step ... the window stays yours meanwhile; Stop ends it."));
        QTRY_COMPARE_WITH_TIMEOUT(hint->text(), QString("Mesh ready. Press Run (F5) to solve with CalculiX."), 60000);
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(
            hint->text(), QString("Run 1 solved. Step through the increments in Results, or Open in ParaView."), 60000);
    }

    // Measured against predicted in the window (core/TestCurve): a
    // test's curve as TenSense analysed it, beside the run's, plotted and
    // said, and kept in the run's folder. The stand-in solve and BAM's
    // S355 test are not the same test: what is held here is the window's
    // part; the arithmetic is test_test_curve's.
    void a_test_s_curve_is_set_beside_the_run_s()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *compare = w.findChild<QAction *>("compareTest");
        QVERIFY(compare && !compare->isEnabled());  // nothing solved yet
        w.findChild<QAction *>("run")->trigger();
        auto *hint = w.findChild<QLabel *>("nextStep");
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().startsWith("Run 1 solved"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);  // read on a worker, then drawn
        QVERIFY(compare->isEnabled());
        compare->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *file = props->findChild<QLineEdit *>("testFile");
        auto *group = props->findChild<QComboBox *>("forceOn");
        auto *from = props->findChild<QLineEdit *>("gaugeFrom");
        auto *to = props->findChild<QLineEdit *>("gaugeTo");
        auto *times = props->findChild<QSpinBox *>("modelShare");
        auto *apply = props->findChild<QPushButton *>("applyCompare");
        QVERIFY(file && group && from && to && times && apply);
        // Groups of faces only, as the force acts on faces.
        QVERIFY(group->findText("Pulled") >= 0 && group->findText("Steel part") < 0);
        // Not a gauge: said, nothing kept.
        file->setText(QString(GF_FIXTURES) + "/tensense/Zx3.vtp");
        group->setCurrentText("Pulled");
        from->setText("2, 10, 15");
        to->setText("8, 10");
        QTest::mouseClick(apply, Qt::LeftButton);
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
            "Cannot compare: the gauge's points are each x, y, z"));
        to->setText("8, 10, 15");
        times->setValue(4);
        QTest::mouseClick(apply, Qt::LeftButton);
        // Kept in the study: the curve in inputs/, the steps in study.json,
        // an item under Results, selected.
        QVERIFY(QFile::exists(QDir(study).filePath("inputs/Zx3.vtp")));
        QFile f(QDir(study).filePath("study.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(f.readAll()).contains("\"kind\": \"compare\""));
        f.close();  // Windows: a file held open cannot be replaced, and the window edits it below
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *item = findItem(tree, "Measured against predicted: Zx3.vtp");
        QVERIFY(item);
        QCOMPARE(item->text(1), QString("force on Pulled, extensometer 6 mm, model 1/4"));
        QCOMPARE(tree->currentItem(), item);
        // A test's curve does not touch the mesh: kept, not made again.
        QVERIFY(!w.meshing());
        QCOMPARE(w.findChild<QPlainTextEdit *>("messages")->toPlainText().count("Meshing box.step"), 1);
        // Run on the results there are (on a worker): plotted, said, kept.
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        auto *plot = w.findChild<gf::gui::CurvePlot *>("curvePlot");
        QVERIFY(plot);
        QCOMPARE(plot->measured().strain.size(), size_t(1906));
        QCOMPARE(plot->predicted().strain.size(), size_t(2));  // the zero point and the one increment
        QVERIFY(w.findChild<QDockWidget *>("compareDock")->isVisible());
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("predicted against measured, at 1 strain"));
        QVERIFY(QFile::exists(QDir(study).filePath("steps/compare/runs/1/compare.csv")));
        // And the tree says it has run: it was asked before the worker ended.
        QTRY_VERIFY2_WITH_TIMEOUT(runState(tree, "compare").startsWith("up to date"), qPrintable(runState(tree, "compare")), 10000);
        if (!screenshot.isEmpty()) {
            plot->resize(640, 300);
            QVERIFY(plot->grab().save(screenshot));
        }
        // The item's Properties: the same form, filled, to change it.
        props = w.findChild<QWidget *>("properties");
        QCOMPARE(props->findChild<QSpinBox *>("modelShare")->value(), 4);
        QCOMPARE(props->findChild<QLineEdit *>("gaugeTo")->text(), QString("8, 10, 15"));
        QVERIFY(!props->findChild<QLineEdit *>("testFile")->isEnabled());
        // A second solve compares again, by itself.
        w.findChild<QAction *>("run")->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().startsWith("Run 2 solved"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        QVERIFY(QFile::exists(QDir(study).filePath("steps/compare/runs/2/compare.csv")));
        // And the study opened again shows it at once.
        MainWindow again;
        again.show();
        QVERIFY(again.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!again.meshing(), 60000);
        QTRY_COMPARE_WITH_TIMEOUT(again.findChild<gf::gui::CurvePlot *>("curvePlot")->predicted().strain.size(),
                                  size_t(2), 10000);
        // Taken out from its Properties.
        tree->setCurrentItem(findItem(tree, "Measured against predicted: Zx3.vtp"));
        auto *remove = w.findChild<QWidget *>("properties")->findChild<QPushButton *>("removeCompare");
        QVERIFY(remove);
        QTest::mouseClick(remove, Qt::LeftButton);
        QVERIFY2(!findItem(w.findChild<QTreeWidget *>("studyTree"), "Measured against predicted: Zx3.vtp"),
                 qPrintable(w.findChild<QPlainTextEdit *>("messages")->toPlainText().right(400)));
    }

    // A camera's field beside the run's: its landmarks clicked on the part,
    // compared at once, and written for ParaView.
    void a_camera_s_field_is_set_beside_the_run_s()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *hint = w.findChild<QLabel *>("nextStep");
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().startsWith("Run 1 solved"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        w.findChild<QAction *>("compareTest")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        props->findChild<QLineEdit *>("testFile")->setText(QString(GF_FIXTURES) + "/field/surview-tension.vtu");
        props->findChild<QComboBox *>("seenOn")->setCurrentText("Pulled");
        // Pulled is x = 10: two of its corners, one after the other.
        const std::pair<const char *, std::array<double, 3>> places[2] = {{"Left", {10, 0, 30}}, {"Right", {10, 20, 30}}};
        for (const auto &[name, at] : places) {
            clickLaidOut(props->findChild<QPushButton *>(QString("pick:") + name));
            QVERIFY2(w.statusBar()->currentMessage().contains(QString("Click %1 on the part").arg(name)), qPrintable(w.statusBar()->currentMessage()));
            QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, at[0], at[1], at[2]) + QPoint(2, -1));
            QCOMPARE(props->findChild<QLineEdit *>(QString("landmark:") + name)->text(), QString("%1, %2, %3").arg(at[0]).arg(at[1]).arg(at[2]));
        }
        if (!screenshot.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(screenshot);
        }
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        clickLaidOut(props->findChild<QPushButton *>("applyCompare"));
        QVERIFY2(findItem(w.findChild<QTreeWidget *>("studyTree"), "Measured against predicted: surview-tension.vtu"), qPrintable(messages->toPlainText().right(400)));
        QTRY_VERIFY2_WITH_TIMEOUT(messages->toPlainText().contains("For ParaView: steps/compare/runs/1/compare.vtu"), qPrintable(messages->toPlainText().right(600)), 30000);
        QVERIFY(messages->toPlainText().contains("Run 1 against surview-tension.vtu: measured against predicted at "));
        QVERIFY(QFile::exists(QDir(study).filePath("steps/compare/runs/1/compare.vtu")));
        QVERIFY(w.findChild<QDockWidget *>("compareDock")->visibleRegion().isEmpty());  // no curve to plot
        QVERIFY(!messages->visibleRegion().isEmpty());  // the answer is in front
        if (!screenshot.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-kept.png");
        }
    }

    void the_selected_tab_has_an_ember_line_under_it()
    {
        // Drawn by GridForge's proxy over Fusion (gui/Style), no style sheet.
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto *tabs = w.findChild<QTabBar *>("layouts");
        tabs->setCurrentIndex(1);
        const QImage image = tabs->grab().toImage();
        const QRect selected = tabs->tabRect(1), other = tabs->tabRect(0);
        const int dpr = qRound(image.devicePixelRatio());
        auto pixel = [&](int x, int y) { return QColor(image.pixel(x * dpr, y * dpr)); };
        QCOMPARE(pixel(selected.center().x(), selected.bottom() - 1), gf::gui::ember);
        QVERIFY(pixel(other.center().x(), other.bottom() - 1) != gf::gui::ember);
    }

    void the_window_and_its_dialogs_carry_gridforges_mark()
    {
        // GridForge's mark (packaging/gridforge.svg), as its installers
        // carry it: on the window, its taskbar button and every dialog.
        MainWindow w;
        const QImage mark = QIcon(":/icons/gridforge.svg").pixmap(64, 64).toImage();
        QVERIFY(!mark.isNull());
        QCOMPARE(w.windowIcon().pixmap(64, 64).toImage(), mark);
        QCOMPARE(QApplication::windowIcon().pixmap(64, 64).toImage(), mark);
        // On Wayland the dock takes the icon from the launcher the window names
        // itself after: packaging/gridforge.desktop.
        QCOMPARE(QGuiApplication::desktopFileName(), QString("gridforge"));
    }

    void opening_the_dogbone_fills_the_tree_and_the_units()
    {
        MainWindow w;
        w.show();
        // The name alone, as FreeCAD's and ParaView's titles: no slogan
        // (David, 2026-11-18); then the study open.
        QCOMPARE(w.windowTitle(), QString("GridForge"));
        QVERIFY(w.openStudy(dogboneStudy()));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QCOMPARE(topLevel(tree), QStringList({"Geometry", "Mesh", "Materials", "Groups", "Supports", "Steps", "Jobs",
                                              "Runs", "Results"}));
        QTreeWidgetItem *load = findItem(tree, "Displacement: Pulled grip");
        QVERIFY(load);
        QCOMPARE(load->text(1), QString("x 1.5, y 0, z 0 mm"));
        QVERIFY(!load->icon(0).isNull());  // FreeCAD's FEM icon
        QCOMPARE(w.findChild<QLabel *>("units")->text(), QString("mm, N, s, MPa"));
        QCOMPARE(w.findChild<QComboBox *>("stepChooser")->currentText(), QString("Pull"));
        QCOMPARE(w.windowTitle(), QString("GridForge - dogbone"));
    }

    void properties_taller_than_its_dock_can_be_scrolled()
    {
        // Seen: the hint under the study's values cut off at the dock's foot.
        MainWindow w;
        w.show();
        w.openStudy(dogboneStudy());
        auto *props = w.findChild<QWidget *>("properties");
        auto *scroll = w.findChild<QScrollArea *>("propertiesScroll");
        QVERIFY(scroll && scroll->widget() == props && scroll->widgetResizable());
        QCOMPARE(scroll->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);  // text wraps instead
    }

    void selecting_an_item_shows_it_in_properties()
    {
        MainWindow w;
        w.show();
        w.openStudy(dogboneStudy());
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        // Nothing selected: the study itself.
        auto *props = w.findChild<QWidget *>("properties");
        QCOMPARE(propertyValue(props, "Study"), QString("dogbone"));
        QCOMPARE(propertyValue(props, "Units"), QString("mm, N, s, MPa"));
        tree->setCurrentItem(findItem(tree, "Measured steel"));
        auto *properties = w.findChild<QWidget *>("properties");
        QCOMPARE(propertyValue(properties, "Name"), QString("Measured steel"));
        QCOMPARE(propertyValue(properties, "Value"), QString("card tensense-ro.FCMat, plastic"));
    }

    void the_mesh_is_made_without_freezing_the_window_and_shown()
    {
        // While it meshes, and as the mesh arrives, the window's own event
        // loop keeps running: a timer set before meshing fires throughout
        // (tenet 7), never held up long. Counting its ticks alone missed the
        // 0.6 s the arriving mesh took on the window's thread (review
        // 2026-11-28); now the longest wait between two is measured.
        auto measure = [](MainWindow &w, qint64 *longestOut) {
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            int ticks = 0;
            qint64 last = 0, longest = 0;
            QString when;  // where the longest hold-up ended, for its report
            QElapsedTimer clock;
            QTimer tick;
            QObject::connect(&tick, &QTimer::timeout, [&] {
                ++ticks;
                if (clock.elapsed() - last > longest) {
                    longest = clock.elapsed() - last;
                    when = QString("ending at %1 ms, %2").arg(clock.elapsed()).arg(w.meshing() ? "meshing" : "meshed");
                }
                last = clock.elapsed();
            });
            clock.start();
            tick.start(20);
            QVERIFY(w.openStudy(dogboneStudy()));
            qInfo("opened in %lld ms", clock.elapsed());
            QVERIFY(w.meshing());
            QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 120000);
            QTest::qWait(100);  // the mesh's first drawing, after it arrived
            QVERIFY2(ticks > 5, qPrintable(QString("only %1 ticks in %2 ms").arg(ticks).arg(clock.elapsed())));
            qInfo("held up at most %lld ms, %s", longest, qPrintable(when));
            *longestOut = longest;
        };
        // About 70 ms here (drawing the mesh the first time), 614 before.
        // AddressSanitizer slows the window's own work: about 180 ms here,
        // 312 on CI's shared runner (2026-12-13). The 300 ms holds for the
        // builds users run; a sanitized build is allowed twice that.
#if defined(__SANITIZE_ADDRESS__)
        const qint64 limit = 600;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
        const qint64 limit = 600;
#else
        const qint64 limit = 300;
#endif
#else
        const qint64 limit = 300;
#endif
        // Windows' CI runner draws with Mesa's llvmpipe on 4 cores (ports.yml
        // sets GALLIUM_DRIVER): the mesh's first drawing alone held it about
        // 395 ms, after the mesh had arrived (2026-12-14), where a user's
        // GPU draws it at once. Allowed what a sanitized build is.
        // With more at work than there are cores, each gets its share of one: 400 and 436 ms
        // both times with a load of 70 on 24 cores (2026-12-26), so allowed by that share.
        double crowd = 1;
#ifdef Q_OS_UNIX
        if (double load[1]; getloadavg(load, 1) == 1)
            crowd = std::max(1.0, load[0] / std::max(1, QThread::idealThreadCount()));
#endif
        const qint64 allowed = qint64(crowd * double(qgetenv("GALLIUM_DRIVER") == "llvmpipe" ? std::max<qint64>(limit, 600) : limit));
        // A busy machine holds any program up now and then (319 ms here
        // with a load of 13, 2026-12-13); work of the window's own holds it
        // up every time. So a second try, in a new window, when the first
        // was over: a freeze of ours fails both.
        auto first = std::make_unique<MainWindow>();
        qint64 longest = 0;
        measure(*first, &longest);
        if (QTest::currentTestFailed())
            return;
        std::unique_ptr<MainWindow> second;
        if (longest >= allowed) {
            first->hide();
            second = std::make_unique<MainWindow>();
            measure(*second, &longest);
            if (QTest::currentTestFailed())
                return;
        }
        QVERIFY2(longest < allowed, qPrintable(QString("the window was held up %1 ms").arg(longest)));
        MainWindow &w = second ? *second : *first;
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *mesh = findItem(tree, "Mesh");
        QVERIFY(mesh);
        // The dogbone at 3 mm, its 4 mm thickness given 2 elements through
        // (sized 1.33): 24108 here, not 1624 (2026-11-18). Not compared to
        // the element: GitHub's machine makes 24146 of the same study, and
        // why is not found yet (docs/survey/netgen-review.md, item 6); the
        // mesher's own tests hold the mesh, this one the window's words.
        QVERIFY2(QRegularExpression("^2[0-9]{4} tetrahedra, [0-9]+ nodes; ready for a solver$")
                     .match(mesh->text(1))
                     .hasMatch(),
                 qPrintable(mesh->text(1)));
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
        // The mesh, its element edges over it, and the supports and loads.
        QCOMPARE(r->GetActors()->GetNumberOfItems(), 3);
        QVERIFY(w.findChild<QLabel *>("information")->text().startsWith("ready for a solver"));
        if (!screenshot.isEmpty()) {
            w.resize(1500, 950);
            QTest::qWait(500);
            view->renderWindow()->Render();
            QVERIFY(w.grab().save(screenshot));
        }
    }

    // Meshing runs in a process of its own (core/MeshRun): Stop ends it at
    // once, and the status bar says how to mesh again.
    void stop_ends_a_meshing_at_once_and_the_status_bar_says_so()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(dogboneStudy()));
        QVERIFY(w.meshing());
        auto *stop = w.findChild<QAction *>("stop");
        QVERIFY(stop->isEnabled());
        QElapsedTimer clock;
        clock.start();
        stop->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 3000);
        QVERIFY(clock.elapsed() < 3000);
        QVERIFY(!stop->isEnabled());
        QCOMPARE(w.findChild<QLabel *>("nextStep")->text(),
                 QString("Meshing stopped. Change the mesh's size in Properties, or File, Reload to mesh again."));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Meshing stopped"));
        QVERIFY(!w.findChild<QAction *>("run")->isEnabled());
    }

    // A mesher that crashes ends its own process; the window says so and
    // goes on (a stand-in mesher, through GF_MESH_WORKER, as GF_CCX).
    void a_mesher_that_crashes_is_said_and_the_window_goes_on()
    {
        QTemporaryDir dir;
        // The stand-in (stand_in_mesher.cpp) crashes when named so.
        QString crash = dir.filePath("crashing");
#ifdef Q_OS_WIN
        crash += ".exe";
#endif
        QVERIFY(QFile::copy(GF_STAND_IN_MESHER, crash));
        QFile::setPermissions(crash, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("GF_MESH_WORKER", crash.toUtf8());
        MainWindow w;
        w.show();
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 10000);
        qunsetenv("GF_MESH_WORKER");
        const QString hint = w.findChild<QLabel *>("nextStep")->text();
        QVERIFY2(hint.startsWith("The mesh could not be made: the mesher stopped working while meshing box.step "
                                   "(it crashed; nothing of the study is lost)"),
                 qPrintable(hint));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("double free or corruption"));
        // And goes on: the study reloaded meshes with the real mesher.
        w.findChild<QAction *>("reloadStudy")->trigger();
        QVERIFY(w.meshing());
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(findItem(w.findChild<QTreeWidget *>("studyTree"), "Mesh")->text(1).contains("tetrahedra"));
    }

    // A group of faces meshed finer (study spec 2.1, "refine"): set in the
    // group's Properties, written to the mesh step, meshed again.
    void a_group_s_faces_are_meshed_finer_when_asked()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        const QRegularExpression counts("^([0-9]+) tetrahedra, ([0-9]+) nodes");
        const int before = counts.match(findItem(tree, "Mesh")->text(1)).captured(2).toInt();
        QVERIFY(before > 0);
        tree->setCurrentItem(findItem(tree, "Back"));
        auto *props = w.findChild<QWidget *>("properties");
        auto *finer = props->findChild<QLineEdit *>("finerMesh");
        auto *apply = props->findChild<QPushButton *>("applyFinerMesh");
        QVERIFY(finer && apply);
        QVERIFY(finer->text().isEmpty());
        finer->setText("1");
        QTest::mouseClick(apply, Qt::LeftButton);
        QVERIFY(w.meshing());
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        const int after = counts.match(findItem(tree, "Mesh")->text(1)).captured(2).toInt();
        QVERIFY2(after > 2 * before, qPrintable(QString("%1 nodes, then %2").arg(before).arg(after)));
        QFile f(QDir(study).filePath("study.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString written = QString::fromUtf8(f.readAll());
        QVERIFY(written.contains("\"refine\"") && written.contains("\"Back\": 1"));
        QCOMPARE(findItem(tree, "Back")->text(1), QString("face 1, meshed finer: 1 mm"));
        QCOMPARE(tree->currentItem()->text(0), QString("Back"));
        QCOMPARE(w.findChild<QWidget *>("properties")->findChild<QLineEdit *>("finerMesh")->text(), QString("1"));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Back meshed finer: 1 mm"));
    }

    void a_step_is_added_and_set_to_replace_what_came_before()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *add = w.findChild<QAction *>("addStep");
        QVERIFY(add && add->isEnabled());
        add->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *name = props->findChild<QLineEdit *>("stepName");
        QVERIFY(name);
        QCOMPARE(name->text(), QString("Step 2"));  // a name not taken, to keep or change
        name->setText("Release");
        clickLaidOut(props->findChild<QPushButton *>("applyStep"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *item = findItem(tree, "Release");
        QVERIFY(item);
        QCOMPARE(tree->currentItem(), item);  // selected, to set up
        // Its Properties: the increments, and the two choices.
        props = w.findChild<QWidget *>("properties");
        auto *replace = props->findChild<QComboBox *>("edit:replace");
        auto *large = props->findChild<QComboBox *>("edit:nonlinear geometry");
        QVERIFY(replace && large && props->findChild<QLineEdit *>("edit:initial"));
        QCOMPARE(replace->currentText(), QString("no"));
        QCOMPARE(large->currentText(), QString("automatic: off"));
        replace->setCurrentText("yes");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-step.png");
        }
        QVERIFY(props->findChild<QPushButton *>("apply")->isEnabled());
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QString error;
        const gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(s.setup.steps.size(), size_t(2));
        QVERIFY(s.setup.steps[1].replace && !s.setup.steps[1].nonlinearGeometry);
        // Shown again as it now is.
        props = w.findChild<QWidget *>("properties");
        QCOMPARE(props->findChild<QComboBox *>("edit:replace")->currentText(), QString("yes"));
        QCOMPARE(findItem(tree, "Release")->text(1), QString("static, replaces what came before"));
    }

    void a_step_is_renamed_moved_and_deleted_in_properties()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QString error;
        QVERIFY(gf::core::addStep(study, "Release", &error));
        QVERIFY(w.openStudy(study));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto names = [&] {
            QStringList out;
            for (const gf::core::AnalysisStep &st : gf::core::readStudy(study, &error).setup.steps)
                out << st.name;
            return out;
        };
        // The last step: renamed, then moved earlier, and selected where it is.
        tree->setCurrentItem(findItem(tree, "Release"));
        auto *props = w.findChild<QWidget *>("properties");
        auto *later = props->findChild<QPushButton *>("stepLater");
        QVERIFY(later && !later->isEnabled() && props->findChild<QPushButton *>("stepEarlier")->isEnabled());
        auto *name = props->findChild<QLineEdit *>("stepRename");
        QVERIFY(name);
        name->setText("Unload");
        clickLaidOut(props->findChild<QPushButton *>("renameStep"));
        QCOMPARE(names(), QStringList({"Pull", "Unload"}));
        QTreeWidgetItem *item = findItem(tree, "Unload");
        QVERIFY(item && tree->currentItem() == item);
        props = w.findChild<QWidget *>("properties");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            for (auto *area : w.findChildren<QScrollArea *>())
                if (area->isAncestorOf(props))
                    area->ensureWidgetVisible(props->findChild<QPushButton *>("deleteStep"));
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-step-edit.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("stepEarlier"));
        QCOMPARE(names(), QStringList({"Unload", "Pull"}));
        QCOMPARE(tree->currentItem(), findItem(tree, "Unload"));
        QCOMPARE(tree->currentItem()->data(0, Qt::UserRole).toString(), QString("step:0"));
        // Pull deleted, with its load; the one step left cannot be.
        tree->setCurrentItem(findItem(tree, "Pull"));
        props = w.findChild<QWidget *>("properties");
        clickLaidOut(props->findChild<QPushButton *>("deleteStep"));
        QCOMPARE(names(), QStringList({"Unload"}));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Step Pull deleted, with its 1 load"));
        tree->setCurrentItem(findItem(tree, "Unload"));
        props = w.findChild<QWidget *>("properties");
        QVERIFY(!props->findChild<QPushButton *>("deleteStep")->isEnabled());
    }

    void the_mesh_is_made_by_gmsh_with_hexahedra_when_asked()
    {
        // The Gmsh toolkit runs Gmsh: without it, nothing to see here.
        if (QStandardPaths::findExecutable("gmsh").isEmpty() && !qEnvironmentVariableIsSet("GF_GMSH"))
            QSKIP("Gmsh is not installed");
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("box");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/box.step", 5, &error), qPrintable(error));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Mesh"));
        auto *props = w.findChild<QWidget *>("properties");
        auto *mesher = props->findChild<QComboBox *>("edit:mesher");
        auto *elements = props->findChild<QComboBox *>("edit:elements");
        QVERIFY(mesher && elements);
        QCOMPARE(mesher->currentText(), QString("GridForge (Netgen)"));
        QCOMPARE(elements->currentText(), QString("tetrahedra"));
        mesher->setCurrentText("Gmsh");
        elements->setCurrentText("hexahedra");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-gmsh-asked.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        // Meshed again, by Gmsh: the box 10 x 20 x 30 mm at 5 mm is 2 x 4 x 6
        // hexahedra, named as GridForge's mesh is, its faces drawn.
        QTRY_VERIFY_WITH_TIMEOUT(
            w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Meshing inputs/box.step with Gmsh"), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(!w.mesh().points.empty());
        vtkUnstructuredGrid *grid = w.mesh().points.front().grid;
        QCOMPARE(grid->GetNumberOfCells(), vtkIdType(48));
        for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
            QCOMPARE(grid->GetCellType(c), int(VTK_QUADRATIC_HEXAHEDRON));  // a new study is quadratic
        // 3 x 5 x 7 = 105 corners, and the middles of 2 x 5 x 7 + 3 x 4 x 7
        // + 3 x 5 x 6 = 244 edges.
        QCOMPARE(findItem(tree, "Mesh")->text(1), QString("48 hexahedra, 349 nodes; ready for a solver"));
        // Each outer face of an element drawn as six triangles (an 8-node face).
        QCOMPARE(gf::mesh::outerSurface(w.mesh())->GetNumberOfCells(), vtkIdType(2 * (2 * 4 + 2 * 6 + 4 * 6) * 6));
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-gmsh.png");
        }
    }

    void a_contact_is_added_between_two_blocks_edited_and_removed()
    {
        // The two boxes, meshed apart (a face each at x = 10), a group on
        // each side of where they touch.
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("blocks");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/twoboxes.step", 5, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"apart", 1.0}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Left contact", {2}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Right contact", {7}, &error));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *add = w.findChild<QAction *>("addContact");
        QVERIFY(add && add->isEnabled());
        add->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *dependent = props->findChild<QComboBox *>("contactDependent");
        auto *independent = props->findChild<QComboBox *>("contactIndependent");
        auto *stiffness = props->findChild<QLineEdit *>("contactStiffness");
        QVERIFY(dependent && independent && stiffness);
        QCOMPARE(dependent->currentText(), QString("Left contact"));
        QCOMPARE(independent->currentText(), QString("Right contact"));
        stiffness->setText("210000");
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-contact.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyContact"));
        gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(s.setup.contacts.size(), size_t(1));
        QCOMPARE(s.setup.contacts[0].stiffness, 210000.0);
        QVERIFY(!s.setup.contacts[0].friction);
        // Selected in the tree, its numbers in Properties.
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *item = findItem(tree, "Left contact against Right contact");
        QVERIFY(item && tree->currentItem() == item);
        QCOMPARE(item->text(1), QString("face to face, 210000 MPa/mm, frictionless"));
        props = w.findChild<QWidget *>("properties");
        auto *friction = props->findChild<QLineEdit *>("edit:friction");
        QVERIFY(friction && friction->placeholderText() == "frictionless");
        friction->setText("0.2");
        emit friction->textEdited("0.2");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        s = gf::core::readStudy(study, &error);
        QVERIFY(s.setup.contacts.size() == 1 && s.setup.contacts[0].friction == 0.2);
        // Taken out again.
        tree->setCurrentItem(findItem(tree, "Left contact against Right contact"));
        props = w.findChild<QWidget *>("properties");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-contact-edit.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("removeContact"));
        QVERIFY(gf::core::readStudy(study, &error).setup.contacts.empty());
        QVERIFY(!findItem(tree, "Left contact against Right contact"));
    }

    void a_tied_contact_asks_for_its_stick_slope_not_friction()
    {
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("blocks");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/twoboxes.step", 5, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"apart", 1.0}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Left contact", {2}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Right contact", {7}, &error));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("addContact")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *friction = props->findChild<QLineEdit *>("contactFriction");
        auto *stick = props->findChild<QLineEdit *>("contactStickSlope");
        auto *tied = props->findChild<QCheckBox *>("contactTied");
        QVERIFY(friction && stick && tied);
        QTest::qWait(50);  // a form's rows are shown by a queued call (QLayout)
        QVERIFY(friction->isVisible() && !stick->isVisible());
        props->findChild<QLineEdit *>("contactStiffness")->setText("210000");
        tied->setChecked(true);
        // Tied: the stick slope in place of friction, as stiff as across.
        QVERIFY(!friction->isVisible() && stick->isVisible());
        QCOMPARE(stick->text(), QString("210000"));
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-tied.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyContact"));
        const gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty() && s.setup.contacts.size() == 1, qPrintable(error));
        QVERIFY(s.setup.contacts[0].tied && s.setup.contacts[0].stickSlope == 210000.0 && !s.setup.contacts[0].friction);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QCOMPARE(findItem(tree, "Left contact against Right contact")->text(1), QString("face to face, tied, 210000 MPa/mm"));
    }

    void a_mortar_contact_is_hard_without_a_stiffness()
    {
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("blocks");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/twoboxes.step", 5, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"apart", 1.0}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Left contact", {2}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Right contact", {7}, &error));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("addContact")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *method = props->findChild<QComboBox *>("contactMethod");
        auto *stiffness = props->findChild<QLineEdit *>("contactStiffness");
        QVERIFY(method && stiffness);
        props->findChild<QLineEdit *>("contactFriction")->setText("0.3");
        method->setCurrentText("Mortar");
        QTest::qWait(50);  // a form's rows are shown by a queued call (QLayout)
        // Mortar: no friction, no tie; blank stiffness is hard.
        QVERIFY(!props->findChild<QLineEdit *>("contactFriction")->isVisible());
        QVERIFY(!props->findChild<QCheckBox *>("contactTied")->isVisible());
        QVERIFY(stiffness->text().isEmpty() && stiffness->placeholderText().startsWith("hard"));
        if (!screenshot.isEmpty())
            w.grab().save(screenshot.chopped(4) + "-mortar.png");
        clickLaidOut(props->findChild<QPushButton *>("applyContact"));
        const gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty() && s.setup.contacts.size() == 1, qPrintable(error));
        QVERIFY(s.setup.contacts[0].mortar && s.setup.contacts[0].stiffness == 0 && !s.setup.contacts[0].friction);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QCOMPARE(findItem(tree, "Left contact against Right contact")->text(1), QString("mortar, hard"));
        // A second pair is offered as mortar: ccx takes one kind in a deck.
        w.findChild<QAction *>("addContact")->trigger();
        props = w.findChild<QWidget *>("properties");
        QCOMPARE(props->findChild<QComboBox *>("contactMethod")->currentText(), QString("Mortar"));
    }

    void the_contact_pressure_is_shown_after_a_solve()
    {
        // The two blocks of box-contact, its set-up as it is, solved by
        // ccx's own files for it (210 MPa on the dependent face).
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/box-contact");
        qputenv("FAKE_CCX_JOB", "push");
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("blocks");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/twoboxes.step", 5, &error), qPrintable(error));
        QFile setupFile(QString(GF_FIXTURES) + "/calculix/box-contact/push.json"), studyFile(study + "/study.json");
        QVERIFY(setupFile.open(QIODevice::ReadOnly) && studyFile.open(QIODevice::ReadOnly));
        QJsonObject root = QJsonDocument::fromJson(studyFile.readAll()).object();
        root["setup"] = QJsonDocument::fromJson(setupFile.readAll()).object()["setup"];
        studyFile.close();
        QVERIFY(studyFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        studyFile.write(QJsonDocument(root).toJson());
        studyFile.close();
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        auto *colourBy = w.findChild<QComboBox *>("colourBy");
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);  // read on a worker, then drawn
        QVERIFY(colourBy->findText("CPRESS") >= 0 && colourBy->findText("COPEN") >= 0);
        colourBy->setCurrentText("CPRESS");
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
        QCOMPARE(r->GetActors()->GetNumberOfItems(), 2);  // the results and their mesh edges
        auto *actor = vtkActor::SafeDownCast(r->GetActors()->GetItemAsObject(0));
        QVERIFY(actor && actor->GetMapper());
        const double *range = actor->GetMapper()->GetScalarRange();
        QVERIFY2(std::abs(range[0]) < 1e-9 && std::abs(range[1] - 210) < 0.021,
                 qPrintable(QString("%1 to %2").arg(range[0]).arg(range[1])));
        if (!screenshot.isEmpty()) {
            w.resize(1500, 950);
            QTest::qWait(500);
            view->renderWindow()->Render();
            w.grab().save(screenshot.chopped(4) + "-contact-pressure.png");
        }
        qunsetenv("FAKE_CCX_JOB");
    }

    void a_buckling_step_is_added_solved_and_its_modes_named()
    {
        // The column of column-buckle: steel, fixed at its base, meshed as
        // the fixture was (5 mm, quadratic, no thin-wall rule).
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/column-buckle");
        qputenv("FAKE_CCX_JOB", "buckle");
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("column");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/column.step", 5, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"throughWall", 0.0}}, &error));
        QVERIFY(gf::core::addGroup(study, gf::core::Group{"Column", {}, {1}, {}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Base", {5}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Top", {6}, &error));
        QVERIFY(gf::core::addMaterial(study, "Steel", {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}}, {}, &error));
        QVERIFY(gf::core::assignMaterial(study, "Column", "Steel", &error));
        QVERIFY(!gf::core::addItem(study, "supports", QJsonObject{{"group", "Base"}, {"fixed", true}}, &error).isEmpty());
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        // Study, Add Step, Buckling.
        w.findChild<QAction *>("addStep")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *kind = props->findChild<QComboBox *>("stepKind");
        QVERIFY(kind);
        kind->setCurrentText("Buckling");
        props->findChild<QLineEdit *>("stepName")->setText("Buckle");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-buckle-step.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyStep"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *item = findItem(tree, "Buckle");
        QVERIFY(item && tree->currentItem() == item);
        QCOMPARE(item->text(1), QString("buckling, 1 mode"));
        // Its modes in Properties, and nothing else of a step's.
        props = w.findChild<QWidget *>("properties");
        auto *modes = props->findChild<QLineEdit *>("edit:modes");
        QVERIFY(modes && !props->findChild<QLineEdit *>("edit:initial"));
        QVERIFY(props->findChild<QComboBox *>("edit:preload"));  // the loads before it, or not
        modes->setText("3");
        emit modes->textEdited("3");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QCOMPARE(findItem(tree, "Buckle")->text(1), QString("buckling, 3 modes"));
        // Its load; the static step made with the study taken out.
        QVERIFY(!gf::core::addItem(study, "step:1", QJsonObject{{"group", "Top"}, {"force", QJsonObject{{"z", -1}}}},
                                   &error).isEmpty());
        QVERIFY2(gf::core::deleteStep(study, 0, &error), qPrintable(error));
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        // The first mode shown, by its name, never "true scale".
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);  // read on a worker, then drawn
        const QString label = w.findChild<QLabel *>("incrementLabel")->text().trimmed();
        QVERIFY2(label.startsWith("buckling mode 1, factor 10813.54 (2 of 4), "), qPrintable(label));
        QVERIFY2(label.contains("a mode's size is arbitrary"), qPrintable(label));
        QVERIFY(w.findChild<QDoubleSpinBox *>("deformFactor")->value() > 1);  // drawn so it shows
        // The mode drawn large is seen whole: the view fitted to it, not to
        // the column before it was bent (2026-12-14: its top cut off).
        QTest::qWait(100);
        QVERIFY2(modelShareOfView(w) <= 0.95, qPrintable(QString::number(modelShareOfView(w))));
        if (!screenshot.isEmpty()) {
            w.resize(1500, 950);
            w.findChild<QComboBox *>("colourBy")->setCurrentText("DISP (magnitude)");
            QTest::qWait(500);
            w.findChild<QVTKOpenGLNativeWidget *>("view")->renderWindow()->Render();
            w.grab().save(screenshot.chopped(4) + "-buckle-mode.png");
        }
        // The next time point is the second mode.
        w.findChild<QAction *>("nextIncrement")->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        QVERIFY(w.findChild<QLabel *>("incrementLabel")->text().contains("buckling mode 2, factor 10813.65 (3 of 4)"));
        qunsetenv("FAKE_CCX_JOB");
    }

    void natural_frequencies_are_asked_for_solved_and_named_in_hertz()
    {
        // The column of column-frequency: steel with its density, fixed at
        // its base, meshed as the fixture was; no load at all.
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/column-frequency");
        qputenv("FAKE_CCX_JOB", "ring");
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("column");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/column.step", 5, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"throughWall", 0.0}}, &error));
        QVERIFY(gf::core::addGroup(study, gf::core::Group{"Column", {}, {1}, {}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Base", {5}, &error));
        QVERIFY(gf::core::addMaterial(study, "Steel",
                                      {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"Density", 7.85e-9}}, {}, &error));
        QVERIFY(gf::core::assignMaterial(study, "Column", "Steel", &error));
        QVERIFY(!gf::core::addItem(study, "supports", QJsonObject{{"group", "Base"}, {"fixed", true}}, &error).isEmpty());
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *hint = w.findChild<QLabel *>("nextStep");
        QVERIFY(hint && hint->text().contains("load"));  // the static step made with the study needs one
        w.findChild<QAction *>("addStep")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *kind = props->findChild<QComboBox *>("stepKind");
        QVERIFY(kind);
        kind->setCurrentText("Natural frequencies");
        props->findChild<QLineEdit *>("stepName")->setText("Ring");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-frequency-step.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyStep"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *item = findItem(tree, "Ring");
        QVERIFY(item && tree->currentItem() == item);
        QCOMPARE(item->text(1), QString("natural frequencies, 10 modes"));
        // No load is asked for any more.
        QVERIFY2(!hint->text().contains("load"), qPrintable(hint->text()));
        props = w.findChild<QWidget *>("properties");
        auto *modes = props->findChild<QLineEdit *>("edit:modes");
        QVERIFY(modes && !props->findChild<QLineEdit *>("edit:initial"));
        modes->setText("6");
        emit modes->textEdited("6");
        // The loads before it, kept or not: not, to start with.
        auto preloaded = [&](int yes) {
            tree->setCurrentItem(findItem(tree, "Ring"));
            props = w.findChild<QWidget *>("properties");
            auto *preload = props->findChild<QComboBox *>("edit:preload");
            QVERIFY(preload && preload->currentIndex() == 1 - yes);
            preload->setCurrentIndex(yes);
            emit preload->activated(yes);
            insidePanel(w);
            if (yes && !screenshot.isEmpty()) {
                QTest::qWait(200);
                w.grab().save(screenshot.chopped(4) + "-frequency-preload.png");
            }
            clickLaidOut(props->findChild<QPushButton *>("apply"));
        };
        preloaded(1);
        QCOMPARE(findItem(tree, "Ring")->text(1), QString("natural frequencies, 6 modes, preloaded by the steps before"));
        QVERIFY(gf::core::readStudy(study, &error).setup.steps[1].preload);
        preloaded(0);
        QCOMPARE(findItem(tree, "Ring")->text(1), QString("natural frequencies, 6 modes"));
        // Only those in a range, and all of them again.
        auto upTo = [&](const QString &hz) {
            tree->setCurrentItem(findItem(tree, "Ring"));
            props = w.findChild<QWidget *>("properties");
            auto *to = props->findChild<QLineEdit *>("edit:to");
            QVERIFY(to && props->findChild<QLineEdit *>("edit:from"));
            to->setText(hz);
            emit to->textEdited(hz);
            insidePanel(w);
            if (!hz.isEmpty() && !screenshot.isEmpty()) {
                QTest::qWait(200);
                w.grab().save(screenshot.chopped(4) + "-frequency-range.png");
            }
            clickLaidOut(props->findChild<QPushButton *>("apply"));
        };
        upTo("4000");
        QCOMPARE(findItem(tree, "Ring")->text(1), QString("natural frequencies, 6 modes, those up to 4000 Hz"));
        upTo("");
        QCOMPARE(findItem(tree, "Ring")->text(1), QString("natural frequencies, 6 modes"));
        QVERIFY2(gf::core::deleteStep(study, 0, &error), qPrintable(error));
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        // The first mode shown, by its frequency; the table in the Job dock.
        const QString label = w.findChild<QLabel *>("incrementLabel")->text().trimmed();
        QVERIFY2(label.startsWith("mode 1, 209.2576 Hz (1 of 6), "), qPrintable(label));
        // ccx gives the mode a tip 160 mm away, on a column 200 mm tall:
        // drawn at about a tenth of the column instead.
        QCOMPARE(w.findChild<QDoubleSpinBox *>("deformFactor")->value(), 0.1);
        QVERIFY2(label.contains("a mode's size is arbitrary"), qPrintable(label));
        const QString job = w.findChild<QPlainTextEdit *>("job")->toPlainText();
        QVERIFY2(job.contains("mode 1, 209.2576 Hz: moves 62 % of the mass along x") && job.contains("mode 6, 3569.305 Hz"), qPrintable(job));
        if (!screenshot.isEmpty()) {
            w.resize(1500, 950);
            QTest::qWait(500);
            w.findChild<QVTKOpenGLNativeWidget *>("view")->renderWindow()->Render();
            w.grab().save(screenshot.chopped(4) + "-frequency-mode.png");
        }
        qunsetenv("FAKE_CCX_JOB");
    }

    void heat_along_a_column_is_set_up_solved_and_shown_in_degrees_celsius()
    {
        // The column of column-heat: its base at 120 degrees C, a film to
        // 20 degrees C on its top, which settles at 40 (by hand).
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/column-heat");
        qputenv("FAKE_CCX_JOB", "heat");
        const auto asBefore = qScopeGuard([] { qunsetenv("FAKE_CCX_JOB"); });
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("column");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/column.step", 5, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"throughWall", 0.0}}, &error));
        QVERIFY(gf::core::addGroup(study, gf::core::Group{"Column", {}, {1}, {}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Base", {5}, &error));
        QVERIFY2(gf::core::addMaterial(study, "Steel", {{"ThermalConductivity", 50}}, {}, &error), qPrintable(error));
        QVERIFY(gf::core::assignMaterial(study, "Column", "Steel", &error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("addStep")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        props->findChild<QComboBox *>("stepKind")->setCurrentText("Heat");
        props->findChild<QLineEdit *>("stepName")->setText("Heat");
        clickLaidOut(props->findChild<QPushButton *>("applyStep"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QVERIFY(findItem(tree, "Heat"));
        // The one step; nothing has to be held; a temperature is wanted.
        gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(int(s.setup.steps.size()), 1);
        QCOMPARE(s.setup.steps[0].kind, QString("heat"));
        QVERIFY(!findItem(tree, "Supports"));
        auto *hint = w.findChild<QLabel *>("nextStep");
        QVERIFY2(hint->text().startsWith("Set its temperature:"), qPrintable(hint->text()));
        // The top (z = 200): only heat's loads are offered.
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 5, 5, 200));
        QCOMPARE(propertyValue(props, "Picked"), QString("face 6"));
        QVERIFY(!props->findChild<QToolButton *>("kind:fixed")->isVisible());
        QVERIFY(!props->findChild<QToolButton *>("kind:force")->isVisible());
        QTest::mouseClick(props->findChild<QToolButton *>("kind:film"), Qt::LeftButton);
        props->findChild<QLineEdit *>("groupName")->setText("Top");
        // Laid out first: on a busy machine a fixed wait clicked an Apply
        // still 0 high (2026-12-23).
        auto *applyLoad = props->findChild<QPushButton *>("applyLoad");
        QTRY_VERIFY(applyLoad->height() >= applyLoad->minimumSizeHint().height());
        // Each choice whole in the panel, none cut at its edge ("Film" and
        // "Symmetry" were, at the panel's own width; 2026-12-23).
        auto *panel = w.findChild<QScrollArea *>("propertiesScroll")->viewport();
        for (QToolButton *b : props->findChildren<QToolButton *>())
            if (b->isVisible())
                QVERIFY2(b->mapTo(panel, QPoint(b->width(), 0)).x() <= panel->width(), qPrintable(b->text()));
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "1");
        QCOMPARE(props->findChild<QLineEdit *>("around")->text(), QString("20"));
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-heat-form.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        s = gf::core::readStudy(study, &error);
        QCOMPARE(gf::core::itemEntry(s.setupJson, "load:0:0"),
                 QJsonObject({{"group", "Top"},
                              {"film", QJsonObject{{"coefficient", 1}, {"temperature", 293.15}}}}));
        QVERIFY2(!gf::core::addItem(study, "step:0", QJsonObject{{"group", "Base"}, {"temperature", 393.15}}, &error)
                      .isEmpty(),
                 qPrintable(error));
        QVERIFY(w.openStudy(study));
        // Shown again as typed: 120, not 393.15.
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == "load:0:1")
                tree->setCurrentItem(*it);
        props = w.findChild<QWidget *>("properties");
        QVERIFY(props->findChild<QToolButton *>("kind:temperature"));
        QVERIFY(props->findChild<QToolButton *>("kind:temperature")->isChecked());
        QCOMPARE(props->findChild<QLineEdit *>("magnitude")->text(), QString("120"));
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        QCOMPARE(w.findChild<QComboBox *>("colourBy")->currentText(), QString("NDTEMP"));
        QCOMPARE(w.findChild<QComboBox *>("colourBy")->currentData(Qt::ToolTipRole).toString(), QString::fromUtf8("Temperature, \u00b0C"));
        vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
        auto *legend = vtkScalarBarActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(0));
        auto *title = vtkTextActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(1));
        QVERIFY(legend && title);
        QCOMPARE(QString::fromUtf8(title->GetInput()), QString::fromUtf8("Temperature\n\u00b0C"));
        const double *range = legend->GetLookupTable()->GetRange();
        QVERIFY2(std::abs(range[0] - 40) < 0.01 && std::abs(range[1] - 120) < 0.01,
                 qPrintable(QString("%1 to %2").arg(range[0]).arg(range[1])));
        if (!screenshot.isEmpty()) {
            QTest::qWait(500);
            view->renderWindow()->Render();
            w.grab().save(screenshot.chopped(4) + "-heat-result.png");
        }
        // Its colors: heat's own; another chosen for it, kept for it alone and
        // in the next window; the usual one again.
        auto ends = [&](MainWindow &of) {
            auto *v = of.findChild<QVTKOpenGLNativeWidget *>("view")->renderWindow()->GetRenderers()->GetFirstRenderer();
            auto *lut = vtkScalarBarActor::SafeDownCast(v->GetActors2D()->GetItemAsObject(0))->GetLookupTable();
            double c[3];
            lut->GetColor(lut->GetRange()[1], c);
            return QColor::fromRgbF(float(c[0]), float(c[1]), float(c[2]));
        };
        const QColor pale = QColor::fromRgbF(1, 0.97f, 0.8f), red = QColor::fromRgbF(0.705882f, 0.0156863f, 0.14902f);
        QCOMPARE(ends(w).rgb(), pale.rgb());
        QVERIFY(w.findChild<QAction *>("colorMap:heat")->isChecked() && w.findChild<QAction *>("colorMap:heat")->text().endsWith("usual for this"));
        w.findChild<QAction *>("colorMap:cool to warm")->trigger();
        QCOMPARE(ends(w).rgb(), red.rgb());
        QTemporaryDir kept;
        QSettings settings(kept.filePath("s.ini"), QSettings::IniFormat);
        w.saveLayout(settings);
        w.findChild<QComboBox *>("colourBy")->setCurrentText("FLUX (magnitude)");
        QTRY_VERIFY(!w.readingResults());
        QCOMPARE(ends(w).rgb(), pale.rgb());  // the heat flux keeps its own
        w.findChild<QComboBox *>("colourBy")->setCurrentText("NDTEMP");
        QTRY_VERIFY(!w.readingResults());
        QCOMPARE(ends(w).rgb(), red.rgb());
        w.findChild<QAction *>("colorMap:heat")->trigger();
        QCOMPARE(ends(w).rgb(), pale.rgb());
        w.restoreLayout(settings);
        w.findChild<QAction *>("colorBands")->trigger();  // drawn again
        QCOMPARE(ends(w).rgb(), red.rgb());
    }

    // The same column, over time: set so in its step's Properties, solved, and
    // its temperatures drawn against time in degrees Celsius.
    void a_column_that_warms_is_set_over_time_and_drawn_against_it()
    {
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/column-warming");
        qputenv("FAKE_CCX_JOB", "warming");
        const auto asBefore = qScopeGuard([] { qunsetenv("FAKE_CCX_JOB"); });
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("column");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/column.step", 5, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"throughWall", 0.0}}, &error));
        QVERIFY(gf::core::addGroup(study, gf::core::Group{"Column", {}, {1}, {}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Base", {5}, &error));
        QVERIFY2(gf::core::addMaterial(study, "Steel", {{"ThermalConductivity", 50}, {"Density", 7.85e-9}, {"SpecificHeat", 4.6e8}},
                                       {}, &error), qPrintable(error));
        QVERIFY(gf::core::assignMaterial(study, "Column", "Steel", &error));
        QVERIFY2(gf::core::addStep(study, "Warming", &error, "heat"), qPrintable(error));
        QVERIFY2(!gf::core::addItem(study, "step:0", QJsonObject{{"group", "Base"}, {"temperature", 393.15}}, &error).isEmpty(),
                 qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Warming"));
        auto *props = w.findChild<QWidget *>("properties");
        auto *over = props->findChild<QComboBox *>("edit:over time");
        QVERIFY(over);
        QCOMPARE(over->currentText(), QString("steady"));
        QVERIFY(!props->findChild<QLineEdit *>("edit:duration"));
        over->setCurrentText("over time");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(findItem(tree, "Warming")->text(1), QString::fromUtf8("heat, over 600 s, from 20 \u00b0C"));
        tree->setCurrentItem(findItem(tree, "Warming"));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QLineEdit *>("edit:duration"));
        for (const auto &[field, value] : {std::pair{"edit:duration", "2000"}, {"edit:time step", "20"}, {"edit:keep every", "500"}}) {
            auto *line = props->findChild<QLineEdit *>(field);
            QVERIFY(line);
            line->selectAll();
            QTest::keyClicks(line, value);
        }
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-warming-form.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(gf::core::readStudy(study, &error).setup.steps[0].overTime->duration, 2000.0);
        const gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty() && s.setup.steps[0].overTime, qPrintable(error));
        QCOMPARE(s.setup.steps[0].overTime->keepEvery, 500.0);
        // Its base by a table, in degrees Celsius, and back to one value.
        auto varyBase = [&](int to) {
            tree->setCurrentItem(findItem(tree, "Temperature: Base"));
            props = w.findChild<QWidget *>("properties");
            props->findChild<QComboBox *>("loadVaries")->setCurrentIndex(to);
            emit props->findChild<QComboBox *>("loadVaries")->activated(to);
        };
        varyBase(1);
        auto *rows = props->findChild<QTableWidget *>("shareTable");
        QVERIFY(rows && rows->rowCount() == 2);
        QCOMPARE(rows->item(1, 1)->text(), QString("120"));  // from what stood there
        QCOMPARE(rows->horizontalHeaderItem(1)->text(), QString::fromUtf8("Temperature (\u00b0C)"));
        QVERIFY(!props->findChild<QLineEdit *>("magnitude")->isVisible());
        rows->item(0, 1)->setText("20");
        rows->item(1, 0)->setText("900");
        if (!screenshot.isEmpty()) {
            w.resize(1400, 1300);
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-warming-table.png");
            w.resize(1400, 900);
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(findItem(tree, "Temperature: Base")->text(1), QString::fromUtf8("20 to 120 over time, \u00b0C"));
        QCOMPARE(gf::core::readStudy(study, &error).setup.steps[0].loads[0].temperatures.points,
                 (std::vector<std::array<double, 2>>{{0, 293.15}, {900, 393.15}}));
        varyBase(1);
        QCOMPARE(props->findChild<QTableWidget *>("shareTable")->item(1, 0)->text(), QString("900"));  // shown again
        varyBase(0);
        props->findChild<QLineEdit *>("magnitude")->selectAll();
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "120");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(findItem(tree, "Temperature: Base")->text(1), QString::fromUtf8("120 \u00b0C"));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        auto *plot = w.findChild<gf::gui::TimePlot *>("timePlot");
        QCOMPARE(plot->table().heads.value(plot->column()), QString::fromUtf8("coldest \u00b0C"));  // the hottest does not change
        const std::vector<double> &coldest = plot->table().columns.at(size_t(plot->column()));
        QVERIFY2(coldest.size() == 4 && coldest.front() > 19.9 && coldest.back() > 90 && coldest.back() < 100,
                 qPrintable(QString::number(coldest.back())));
        QVERIFY2(w.findChild<QLabel *>("incrementLabel")->text().contains("2000 s (time 4 of 4)"),
                 qPrintable(w.findChild<QLabel *>("incrementLabel")->text()));
        if (!screenshot.isEmpty()) {
            QTest::qWait(500);
            w.findChild<QVTKOpenGLNativeWidget *>("view")->renderWindow()->Render();
            w.grab().save(screenshot.chopped(4) + "-warming-result.png");
        }
    }

    // A beam shaken: the step added and its range set in the window, solved, shown
    // where it swings most, and its swing drawn against frequency.
    void a_beam_is_knocked_and_drawn_where_it_swings_furthest()
    {
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/beam-knocked");
        qputenv("FAKE_CCX_JOB", "knocked");
        const auto asBefore = qScopeGuard([] { qunsetenv("FAKE_CCX_JOB"); });
        QTemporaryDir dir;
        const QString study = dir.path() + "/beam";
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_EXAMPLES) + "/shocked-beam/beam.step", 20, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"throughWall", 0.0}}, &error));
        QVERIFY(gf::core::addGroup(study, gf::core::Group{"Beam", {}, {1}, {}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Root", {1}, &error) && gf::core::addFaceGroup(study, "Tip", {2}, &error));
        QVERIFY2(gf::core::addMaterial(study, "Steel", {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"Density", 7.85e-9}}, {}, &error),
                 qPrintable(error));
        QVERIFY(gf::core::assignMaterial(study, "Beam", "Steel", &error));
        QVERIFY2(!gf::core::addItem(study, "supports", QJsonObject{{"group", "Root"}, {"fixed", true}}, &error).isEmpty(), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto picture = [&](const char *name) {
            insidePanel(w);
            if (screenshot.isEmpty())
                return;
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-knocked-" + name + ".png");
        };
        w.findChild<QAction *>("addStep")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *kind = props->findChild<QComboBox *>("stepKind");
        QVERIFY(kind);
        kind->setCurrentText("Response over time");
        props->findChild<QLineEdit *>("stepName")->setText("Knock");
        picture("new");
        clickLaidOut(props->findChild<QPushButton *>("applyStep"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_VERIFY(findItem(tree, "Knock"));
        QCOMPARE(findItem(tree, "Knock")->text(1), QString("response over 0.1 s, damping 0.02"));
        tree->setCurrentItem(findItem(tree, "Knock"));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QLineEdit *>("edit:duration"));
        for (const auto &[field, value] : {std::pair{"edit:duration", "0.01"}, {"edit:modes", "6"}}) {
            auto *line = props->findChild<QLineEdit *>(field);
            QVERIFY(line);
            line->selectAll();
            QTest::keyClicks(line, value);
        }
        picture("form");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(gf::core::readStudy(study, &error).setup.steps[0].overTime->duration, 0.01);
        // The step's faces shaken: from its Properties, on no face.
        QTRY_VERIFY(findItem(tree, "Knock"));
        tree->setCurrentItem(findItem(tree, "Knock"));
        QTRY_VERIFY(w.findChild<QPushButton *>("addGravity"));
        clickLaidOut(w.findChild<QPushButton *>("addGravity"));
        QTRY_VERIFY(findItem(tree, "Gravity: every solid"));
        QTRY_VERIFY(w.findChild<QLineEdit *>("component:z"));
        QCOMPARE(w.findChild<QLineEdit *>("component:z")->text(), QString("-9810"));
        props = w.findChild<QWidget *>("properties");
        QVERIFY(!props->findChild<QTableWidget *>("shareTable")->isVisible());
        props->findChild<QComboBox *>("loadVaries")->setCurrentIndex(1);
        QTRY_VERIFY(props->findChild<QTableWidget *>("shareTable")->isVisible());
        props->findChild<QLineEdit *>("component:x")->setText("5000");
        picture("base");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        auto loads = [&] { return gf::core::readStudy(study, &error).setup.steps[0].loads; };
        QTRY_COMPARE(loads().at(0).share.points.size(), size_t(3));
        QCOMPARE(loads().at(0).vector.x.value_or(0), 5000.0);
        QTRY_VERIFY(w.findChild<QPushButton *>("removeLoad"));
        clickLaidOut(w.findChild<QPushButton *>("removeLoad"));
        QTRY_VERIFY(loads().empty());
        // The part moving as it starts, which needs no load; blank, it stands still again.
        const auto moves = [&] { return gf::core::readStudy(study, &error).setup.steps[0].moving; };
        for (const char *typed : {"500", ""}) {
            tree->setCurrentItem(findItem(tree, "Knock"));
            QTRY_VERIFY(props->findChild<QLineEdit *>("movingY"));
            props->findChild<QLineEdit *>("movingY")->setText(typed);
            clickLaidOut(props->findChild<QPushButton *>("setMoving"));
            QTRY_COMPARE(moves().size(), size_t(*typed ? 1 : 0));
            if (*typed) {
                const QString title = "Moving: " + moves()[0].group;
                QTRY_VERIFY(findItem(tree, title));
                QCOMPARE(findItem(tree, title)->text(1), QString("y 500 mm/s as it starts"));
                QTRY_VERIFY(!w.findChild<QLabel *>("nextStep")->text().startsWith("Shake it"));
                picture("moving");
            }
        }
        // A force on the picked face, by a table of its own.
        QTRY_COMPARE(w.findChild<QLabel *>("nextStep")->text(),
                     QString("Shake it: click the faces it is shaken by, then choose Force or Pressure in Properties; or select its step, to shake what it stands on."));
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, 200, 5, 8));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QToolButton *>("kind:force") && props->findChild<QToolButton *>("kind:force")->isVisible());
        QVERIFY(!props->findChild<QToolButton *>("kind:move")->isVisible());
        QVERIFY(!props->findChild<QComboBox *>("loadVaries")->isVisible());  // nothing chosen yet
        props->findChild<QToolButton *>("kind:force")->click();
        QTRY_VERIFY(props->findChild<QComboBox *>("loadVaries")->isVisible());
        props->findChild<QToolButton *>("dir:y")->click();
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "10");
        auto *varies = props->findChild<QComboBox *>("loadVaries");
        varies->setCurrentIndex(1);
        emit varies->activated(1);
        auto *rows = props->findChild<QTableWidget *>("shareTable");
        QTRY_VERIFY(rows->isVisible());
        QVERIFY(props->findChild<QLineEdit *>("magnitude")->isVisible());  // a share of it
        rows->item(1, 0)->setText("0.002");
        rows->item(2, 0)->setText("0.004");
        picture("load");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_VERIFY(loads().size() == 1);
        QCOMPARE(loads()[0].share.points, (std::vector<std::array<double, 2>>{{0, 0}, {0.002, 1}, {0.004, 0}}));
        QTRY_VERIFY(findItem(tree, "Force: Tip"));
        QVERIFY2(findItem(tree, "Force: Tip")->text(1).endsWith(", times a share given up to 0.004 s"), qPrintable(findItem(tree, "Force: Tip")->text(1)));
        // Shown again as it was given.
        tree->setCurrentItem(findItem(tree, "Force: Tip"));
        QTRY_VERIFY(w.findChild<QTableWidget *>("shareTable") && w.findChild<QTableWidget *>("shareTable")->isVisible());
        QCOMPARE(w.findChild<QTableWidget *>("shareTable")->item(1, 0)->text(), QString("0.002"));

        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        // The moment it has moved furthest, not the last.
        auto *plot = w.findChild<gf::gui::TimePlot *>("timePlot");
        QCOMPARE(plot->table().rows(), size_t(10));
        QCOMPARE(plot->shown(), 2);
        QVERIFY(!gf::core::byFrequency(plot->table()));
        QCOMPARE(w.findChild<QDockWidget *>("overTimeDock")->windowTitle(), QString("Over Time"));
        auto *said = w.findChild<QLabel *>("incrementLabel");
        QVERIFY2(said->text().contains("0.003 s (time 3 of 10)"), qPrintable(said->text()));
        QCOMPARE(w.findChild<QComboBox *>("colourBy")->currentText(), QString("von Mises stress (derived)"));
        const QString job = w.findChild<QPlainTextEdit *>("job")->toPlainText();
        QVERIFY2(job.contains("made of 6 modes, from 210.705 to 3647.68 Hz") && job.contains("largest displacement: 0.135503 mm, at 0.003 s"),
                 qPrintable(job));
        QVERIFY2(job.contains("its largest may fall between them; keep ten to a swing, every 0.00047 s or less"), qPrintable(job));
        w.findChild<QDockWidget *>("overTimeDock")->raise();
        picture("solved");

        // One color, one value at every moment: the legend stays as the
        // moments are stepped through; over the moment shown, it follows.
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto shown = [&](int item) { return view->renderWindow()->GetRenderers()->GetFirstRenderer()->GetActors2D()->GetItemAsObject(item); };
        auto top = [&] { return vtkScalarBarActor::SafeDownCast(shown(0))->GetLookupTable()->GetRange()[1]; };
        auto caption = [&] { return QString(vtkTextActor::SafeDownCast(shown(2))->GetInput()); };
        auto settled = [&] { return !w.readingResults(); };
        const double most = top();
        w.findChild<QAction *>("firstIncrement")->trigger();
        QTRY_VERIFY(settled() && plot->shown() == 0);
        QCOMPARE(top(), most);
        w.findChild<QAction *>("colorsOverThis")->trigger();
        QVERIFY2(top() < 0.9 * most, qPrintable(QString::number(top())));
        w.findChild<QAction *>("colorsOverAll")->trigger();
        QCOMPARE(top(), most);
        // A range set by hand, what is above it said; a wrong one refused.
        w.findChild<QAction *>("colorsSet")->trigger();
        auto *dialog = w.findChild<QDialog *>("rangeDialog");
        QVERIFY(dialog);
        auto enter = [&](const char *text) {
            dialog->findChild<QLineEdit *>("rangeTo")->setText(text);
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Apply)->click();
        };
        enter("-1");
        QVERIFY(!dialog->findChild<QLabel *>("rangeProblem")->isHidden());
        QCOMPARE(top(), most);
        enter("0.5");
        QCOMPARE(top(), 0.5);
        QVERIFY2(caption().contains("yellow: above 0.5, up to ") && !caption().contains("green"), qPrintable(caption()));
        dialog->close();
        w.findChild<QAction *>("colorBands")->trigger();
        QCOMPARE(vtkScalarBarActor::SafeDownCast(shown(0))->GetCustomLabels()->GetNumberOfTuples(), vtkIdType(11));
        picture("bands");
        w.findChild<QAction *>("colorBands")->trigger();
        w.findChild<QAction *>("rescale")->trigger();
        QCOMPARE(top(), most);

        // Played from the one shown to the last, where it stops; then from the first.
        auto *play = w.findChild<QAction *>("play");
        play->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!play->isChecked() && plot->shown() == 9, 20000);
        w.findChild<QAction *>("loop")->setChecked(true);
        play->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(plot->shown(), 5, 20000);
        QTRY_COMPARE_WITH_TIMEOUT(plot->shown(), 9, 20000);
        QTRY_COMPARE_WITH_TIMEOUT(plot->shown(), 1, 20000);  // round again
        QVERIFY(play->isChecked());
        play->trigger();
        QVERIFY(!play->isChecked());
        QTRY_VERIFY(settled());

        // What the view shows, saved for others: at the size asked for, on
        // white or on nothing, what made it in the file, and nothing of where
        // it lies on this computer.
        using gf::gui::PictureAsk;
        PictureAsk ask;
        ask.size = {900, 500};
        ask.ground = PictureAsk::White;
        w.savePicture(ask, dir.filePath("white.png"));
        QImage image(dir.filePath("white.png"));
        QCOMPARE(image.size(), QSize(900, 500));
        QCOMPARE(image.pixelColor(2, 497), QColor(Qt::white));
        // Clear of the legend: a column of white left of its title (which
        // begins 137 pixels from the edge), where the part ran before.
        bool clearOf = false;
        for (int x = 745; x < 762 && !clearOf; ++x) {
            clearOf = true;
            for (int y = 0; y < image.height(); ++y)
                clearOf = clearOf && image.pixelColor(x, y).lightness() > 250;
        }
        int colored = 0, dark = 0;  // the part in its colors, and words in dark ink
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const QColor c = image.pixelColor(x, y);
                colored += c.saturation() > 100;
                dark += c.lightness() < 70 && c.saturation() < 40 && y < 60 && x < 500;
            }
        if (!screenshot.isEmpty())
            image.save(screenshot.chopped(4) + "-saved.png");
        QVERIFY(clearOf);
        QVERIFY2(colored > 5000 && dark > 100, qPrintable(QString("%1 colored, %2 dark").arg(colored).arg(dark)));
        QVERIFY2(image.text("Description").contains("run 1, solved by CalculiX") && image.text("Source").endsWith("/steps/solve/runs/1/results/results.vtkhdf"),
                 qPrintable(image.text("Description") + image.text("Source")));
        QVERIFY(image.text("Software").startsWith("GridForge "));
        for (const QString &key : image.textKeys())
            QVERIFY2(!image.text(key).contains(dir.path()) && !image.text(key).contains(QDir::homePath()), qPrintable(image.text(key)));
        // With no drawing going on before it, a picture leaves none behind:
        // left current, its own was handed back to after it was gone.
        {
            if (QOpenGLContext *now = QOpenGLContext::currentContext())
                now->doneCurrent();
            gf::gui::PictureMaker maker;
            QString why;
            QVERIFY(maker.draw({}, {}, nullptr, {}, &why).isNull());
            QCOMPARE(why, QString("there is nothing to draw"));
            QVERIFY(!QOpenGLContext::currentContext());
        }
        // Kept with the study: drawn again by gf-study with no window, it is the
        // window's own picture to the last dot, and no step is put out of date.
        {
            PictureAsk seen = ask;
            seen.seenAspect = 1.9;
            w.savePicture(seen, dir.filePath("white.png"));
            w.keepPicture(seen, "Whole, on white");
            QProcess again;
            again.setProcessChannelMode(QProcess::MergedChannels);
            again.start(GF_STUDY_PROGRAM, {"picture", study, "-o", dir.filePath("again")});
            QVERIFY(again.waitForFinished(60000));
            const QString said = QString::fromUtf8(again.readAll());
            QVERIFY2(again.exitCode() == 0 && said.contains("wrote ") && said.contains("run 1, solved by CalculiX"), qPrintable(said));
            const QImage window(dir.filePath("white.png")), drawn(dir.filePath("again/Whole, on white.png"));
            QCOMPARE(drawn.size(), window.size());
            QCOMPARE(drawn, window);
            QCOMPARE(drawn.text("Description"), window.text("Description"));
            QCOMPARE(drawn.text("Source"), window.text("Source"));
            // Kept by its form too, under the name of the file it is saved as.
            w.findChild<QAction *>("savePictureAs")->trigger();
            auto *form = w.findChild<gf::gui::PictureForm *>();
            QVERIFY(form && !form->keep());
            form->findChild<QCheckBox *>("keepPicture")->setChecked(true);
            const bool native = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
            QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
            QTimer look;
            connect(&look, &QTimer::timeout, &w, [&] {
                for (QWidget *top : QApplication::topLevelWidgets())
                    if (auto *where = qobject_cast<QFileDialog *>(top); where && where->isVisible()) {
                        look.stop();
                        where->findChild<QLineEdit *>("fileNameEdit")->setText(dir.filePath("By hand.png"));
                        static_cast<QDialog *>(where)->accept();
                    }
            });
            look.start(50);
            form->findChild<QPushButton *>("savePicture")->click();
            QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native);
            QVERIFY(QFile::exists(dir.filePath("By hand.png")));
            const std::vector<gf::gui::KeptPicture> kept = gf::gui::keptPictures(study, &error);
            QVERIFY2(kept.size() == 2 && kept[1].name == "By hand" && kept[1].ask.size == QSize(1920, 1080), qPrintable(error));
        }
        ask.ground = PictureAsk::Transparent;
        ask.caption = false;
        w.savePicture(ask, dir.filePath("clear.png"));
        const QImage clear(dir.filePath("clear.png"));
        QVERIFY(clear.hasAlphaChannel());
        QCOMPARE(clear.pixelColor(2, 497).alpha(), 0);
        int seen = 0;
        for (int y = 0; y < clear.height(); ++y)
            for (int x = 0; x < clear.width(); ++x)
                seen += clear.pixelColor(x, y).alpha() == 255 && clear.pixelColor(x, y).saturation() > 100;
        QVERIFY2(std::abs(seen - colored) < colored / 10, qPrintable(QString("%1 seen, %2 on white").arg(seen).arg(colored)));

        // The ten moments as ten pictures; the last not the first; never
        // among pictures already there. Then swung, as a film where ffmpeg is.
        gf::gui::FilmAsk film;
        film.picture = ask;
        film.picture.size = {320, 180};
        film.picture.ground = PictureAsk::White;
        film.to = dir.filePath("moments");
        w.saveFilm(film);
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("moments, 10 pictures"), 60000);
        QCOMPARE(QDir(film.to).entryList({"*.png"}, QDir::Files).size(), 10);
        QVERIFY(QImage(film.to + "/00000.png") != QImage(film.to + "/00009.png"));
        w.saveFilm(film);
        QTRY_VERIFY(messages->toPlainText().contains("moments holds pictures already"));
        film.kind = gf::gui::FilmAsk::Swing;
        film.pictures = 6;
        film.to = dir.filePath("swung.gif");
        w.saveFilm(film);
        if (gf::gui::ffmpegProgram().isEmpty())
            QTRY_VERIFY(messages->toPlainText().contains("no ffmpeg on this computer"));
        else {
            QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("swung.gif, 6 pictures"), 60000);
            QCOMPARE(QImageReader(film.to).size(), QSize(320, 180));
        }
        // The window's own view is as it was.
        QCOMPARE(top(), most);
        QVERIFY(w.findChild<QAction *>("savePictureAs")->isEnabled() && w.findChild<QAction *>("saveFilmAs")->isEnabled());
        w.findChild<QAction *>("saveFilmAs")->trigger();
        auto *form = w.findChild<QDialog *>("filmForm");
        QVERIFY(form);
        QCOMPARE(form->findChild<QComboBox *>("filmKind")->count(), 3);
        form->close();
    }

    void a_step_is_given_a_spin()
    {
        QTemporaryDir dir;
        const QString study = dir.path() + "/disk", from = QString(GF_EXAMPLES) + "/spinning-disk/";
        QString error;
        QVERIFY(QDir().mkpath(study) && QFile::copy(from + "study.json", study + "/study.json") && QFile::copy(from + "disk.step", study + "/disk.step"));
        QFile::setPermissions(study + "/study.json", QFile::ReadOwner | QFile::WriteOwner);
        QVERIFY2(gf::core::editStudy(study, "mesh:mesh", {{"maxSize", 12.0}}, &error), qPrintable(error));
        for (const char *key : {"load:0:0", "load:1:0"})
            QVERIFY2(gf::core::removeItem(study, key, &error), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto loads = [&] { return gf::core::readStudy(study, &error).setup.steps[0].loads; };
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Slow"));
        QTRY_VERIFY(w.findChild<QPushButton *>("addSpin"));
        clickLaidOut(w.findChild<QPushButton *>("addSpin"));
        QTRY_VERIFY(findItem(tree, "Spin: every solid"));
        QCOMPARE(findItem(tree, "Spin: every solid")->text(1), QString("1000 rpm about (0, 0, 1) through (0, 0, 0)"));
        QTRY_VERIFY(w.findChild<QLineEdit *>("rpm"));
        auto *props = w.findChild<QWidget *>("properties");
        auto type = [&](const char *field, const char *value) {
            auto *line = props->findChild<QLineEdit *>(field);
            line->selectAll();
            QTest::keyClicks(line, value);
        };
        // No speed: refused, and the study as it was.
        type("rpm", "0");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_VERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("the speed is above 0"));
        QCOMPARE(loads()[0].rpm, 1000.0);
        type("rpm", "12000");
        type("spinAt:z", "2");
        props->findChild<QComboBox *>("spinOn")->setCurrentText("Disk");
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-spin.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_VERIFY(findItem(tree, "Spin: Disk"));
        QCOMPARE(loads()[0].rpm, 12000.0);
        QCOMPARE((*loads()[0].at)[2], 2.0);
        QTRY_VERIFY(w.findChild<QPushButton *>("removeLoad"));
        clickLaidOut(w.findChild<QPushButton *>("removeLoad"));
        QTRY_VERIFY(loads().empty());
    }

    void a_beam_is_laid_on_an_elastic_bed()
    {
        QTemporaryDir dir;
        const QString study = dir.path() + "/bed", from = QString(GF_EXAMPLES) + "/elastic-bed/";
        QString error;
        QVERIFY(QDir().mkpath(study) && QFile::copy(from + "study.json", study + "/study.json") && QFile::copy(from + "beam.step", study + "/beam.step"));
        QFile::setPermissions(study + "/study.json", QFile::ReadOwner | QFile::WriteOwner);
        QVERIFY2(gf::core::removeItem(study, "support:2", &error), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto picture = [&](const char *name) {
            insidePanel(w);
            if (screenshot.isEmpty())
                return;
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-bed-" + name + ".png");
        };
        auto supports = [&] { return gf::core::readStudy(study, &error).setup.supports; };
        // The end face, clicked: whichever face it is, the support is the same.
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, 200, 1, 5));
        auto *props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QToolButton *>("kind:elastic") && props->findChild<QToolButton *>("kind:elastic")->isVisible());
        auto *place = props->findChild<QComboBox *>("place");
        props->findChild<QToolButton *>("kind:force")->click();
        QTRY_COMPARE(place->currentIndex(), 1);
        // In a step it cannot be: from the start, and nothing else to choose.
        props->findChild<QToolButton *>("kind:elastic")->click();
        auto *stiffness = props->findChild<QLineEdit *>("magnitude");
        QTRY_VERIFY(stiffness->isVisible() && !props->findChild<QToolButton *>("dir:x")->isVisible());
        QVERIFY(place->currentIndex() == 0 && !place->isEnabled());
        stiffness->selectAll();
        QTest::keyClicks(stiffness, "0");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTest::qWait(100);
        QCOMPARE(supports().size(), size_t(2));  // refused: it would hold nothing
        stiffness->selectAll();
        QTest::keyClicks(stiffness, "11.2");
        picture("form");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(supports().size(), size_t(3));
        QCOMPARE(supports()[2].elastic.value_or(0), 11.2);
        const QString title = "Elastic: " + supports()[2].group;
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_VERIFY(findItem(tree, title));
        QCOMPARE(findItem(tree, title)->text(1), QString("gives 11.2 MPa at 1 mm, across the faces"));
        tree->setCurrentItem(findItem(tree, title));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QToolButton *>("kind:elastic") && props->findChild<QToolButton *>("kind:elastic")->isChecked());
        QCOMPARE(props->findChild<QLineEdit *>("magnitude")->text(), QString("11.2"));
        picture("laid");
        // Kept from sliding too.
        auto *along = props->findChild<QLineEdit *>("along");
        QVERIFY(along && along->isVisible() && along->text().isEmpty());
        QTest::keyClicks(along, "4");
        picture("grips");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(supports()[2].elasticAlong, 4.0);
        QTRY_COMPARE(findItem(tree, title)->text(1), QString("gives 11.2 MPa at 1 mm, across the faces; 4 along them"));
        tree->setCurrentItem(findItem(tree, title));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QLineEdit *>("along") && props->findChild<QLineEdit *>("along")->text() == "4");
        QTest::qWait(100);  // the form of the study read again, in the old one's place
        // It may lift off, then.
        auto *pushes = props->findChild<QComboBox *>("pushes");
        QVERIFY(pushes && pushes->isVisible() && pushes->currentIndex() == 0);
        pushes->setCurrentIndex(1);
        emit pushes->activated(1);
        QTRY_VERIFY(!props->findChild<QLineEdit *>("along")->isVisible());
        picture("lifts");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_VERIFY(supports()[2].pushesOnly);
        QTRY_COMPARE(findItem(tree, title)->text(1), QString("gives 11.2 MPa at 1 mm, across the faces, which may lift off"));
    }

    void a_shafts_end_is_turned_then_pulled_through_a_point()
    {
        QTemporaryDir dir;
        const QString study = dir.path() + "/shaft", from = QString(GF_EXAMPLES) + "/turned-shaft/";
        QString error;
        QVERIFY(QDir().mkpath(study) && QFile::copy(from + "study.json", study + "/study.json") && QFile::copy(from + "shaft.step", study + "/shaft.step"));
        QFile::setPermissions(study + "/study.json", QFile::ReadOwner | QFile::WriteOwner);
        QVERIFY2(gf::core::editStudy(study, "mesh:mesh", {{"maxSize", 8.0}}, &error), qPrintable(error));
        for (const char *key : {"load:0:0", "load:1:0"})
            QVERIFY2(gf::core::removeItem(study, key, &error), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto picture = [&](const char *name) {
            insidePanel(w);
            if (screenshot.isEmpty())
                return;
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-turn-" + name + ".png");
        };
        auto loads = [&](int step) { return gf::core::readStudy(study, &error).setup.steps[size_t(step)].loads; };
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, 100, 3, 4));
        auto *props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QToolButton *>("kind:moment") && props->findChild<QToolButton *>("kind:moment")->isVisible());
        props->findChild<QToolButton *>("kind:moment")->click();
        QTRY_VERIFY(props->findChild<QLineEdit *>("magnitude")->isVisible());
        QVERIFY(!props->findChild<QComboBox *>("through")->isVisible());  // a force's alone
        props->findChild<QToolButton *>("dir:x")->click();
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "100000");
        picture("moment");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(loads(0).size(), size_t(1));
        QVERIFY(loads(0)[0].kind == gf::core::Load::Kind::Moment && loads(0)[0].vector.x == 100000);
        const QString title = "Moment: " + loads(0)[0].group;
        QTRY_VERIFY(findItem(tree, title));
        QCOMPARE(findItem(tree, title)->text(1), QString("100000 N mm about +x"));
        picture("turned");
        tree->setCurrentItem(findItem(tree, title));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QToolButton *>("kind:moment") && props->findChild<QToolButton *>("kind:moment")->isChecked());
        // Made a force instead, through a point off the end.
        props->findChild<QToolButton *>("kind:force")->click();
        auto *through = props->findChild<QComboBox *>("through");
        QTRY_VERIFY(through->isVisible());
        QVERIFY(!props->findChild<QLineEdit *>("at:x")->isVisible());
        through->setCurrentIndex(1);
        emit through->activated(1);
        QTRY_VERIFY(props->findChild<QLineEdit *>("at:x")->isVisible());
        props->findChild<QToolButton *>("dir:z")->click();
        for (const auto &[field, value] : {std::pair{"magnitude", "500"}, {"at:x", "130"}, {"at:y", "nowhere"}}) {
            auto *line = props->findChild<QLineEdit *>(field);
            line->selectAll();
            QTest::keyClicks(line, value);
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTest::qWait(100);
        QVERIFY(loads(0)[0].kind == gf::core::Load::Kind::Moment);  // refused: no number
        auto *y = props->findChild<QLineEdit *>("at:y");
        y->selectAll();
        QTest::keyClicks(y, "80");
        picture("force");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_VERIFY(loads(0)[0].kind == gf::core::Load::Kind::Force);
        QCOMPARE(loads(0)[0].at.value_or(std::array<double, 3>{}), (std::array<double, 3>{130, 80, 0}));
        QTRY_VERIFY(findItem(tree, "Force: " + loads(0)[0].group));
        QCOMPARE(findItem(tree, "Force: " + loads(0)[0].group)->text(1), QString("500 N along +z, through x 130, y 80, z 0"));
        w.findChild<QAction *>("resetCamera")->trigger();
        picture("through");
    }

    void a_pin_is_tightened_and_its_force_told()
    {
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/pin-tightened");
        qputenv("FAKE_CCX_JOB", "tight");
        const auto asBefore = qScopeGuard([] { qunsetenv("FAKE_CCX_JOB"); });
        QTemporaryDir dir;
        const QString study = dir.path() + "/pins", from = QString(GF_FIXTURES) + "/studies/two-pins/";
        QString error;
        QVERIFY(QDir().mkpath(study) && QFile::copy(from + "study.json", study + "/study.json") && QFile::copy(from + "pins.step", study + "/pins.step"));
        QFile::setPermissions(study + "/study.json", QFile::ReadOwner | QFile::WriteOwner);
        QVERIFY2(gf::core::editStudy(study, "mesh:mesh", {{"maxSize", 5.0}}, &error), qPrintable(error));
        QVERIFY2(gf::core::removeItem(study, "load:0:0", &error), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto picture = [&](const char *name) {
            insidePanel(w);
            if (screenshot.isEmpty())
                return;
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-bolt-" + name + ".png");
        };
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, 4, 0, 25));
        auto *props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QToolButton *>("kind:bolt") && props->findChild<QToolButton *>("kind:bolt")->isVisible());
        props->findChild<QToolButton *>("kind:bolt")->click();
        // A force and nothing else: no direction, no table.
        QTRY_VERIFY(props->findChild<QLineEdit *>("magnitude")->isVisible());
        QVERIFY(!props->findChild<QToolButton *>("dir:x")->isVisible() && !props->findChild<QComboBox *>("loadVaries")->isVisible());
        QCOMPARE(props->findChild<QComboBox *>("place")->currentText(), QString("In step Tighten"));
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "12000");
        picture("form");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        auto loads = [&] { return gf::core::readStudy(study, &error).setup.steps[0].loads; };
        QTRY_COMPARE(loads().size(), size_t(1));
        QVERIFY(loads()[0].kind == gf::core::Load::Kind::Bolt && loads()[0].force == 12000);
        const QString title = "Bolt: " + loads()[0].group;
        QTRY_VERIFY(findItem(tree, title));
        QCOMPARE(findItem(tree, title)->text(1), QString("tightened to 12000 N, then held at that length"));
        // Shown again as it was given.
        tree->setCurrentItem(findItem(tree, title));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QToolButton *>("kind:bolt") && props->findChild<QToolButton *>("kind:bolt")->isChecked());
        QCOMPARE(props->findChild<QLineEdit *>("magnitude")->text(), QString("12000"));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        const QString job = w.findChild<QPlainTextEdit *>("job")->toPlainText();
        QVERIFY2(job.contains(": drawn in 0.04") && job.contains("mm; it pulls with 12000 N at the end of Tighten"), qPrintable(job));
        picture("solved");
    }

    void one_bar_is_flown_into_another()
    {
        QTemporaryDir dir;
        const QString study = dir.path() + "/bars";
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_EXAMPLES) + "/colliding-bars/bars.step", 10, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"throughWall", 0.0}}, &error));
        QVERIFY(gf::core::addGroup(study, gf::core::Group{"Hammer", {}, {1}, {}}, &error) && gf::core::addGroup(study, gf::core::Group{"Rod", {}, {2}, {}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Hammer face", {2}, &error) && gf::core::addFaceGroup(study, "Rod face", {7}, &error));
        QVERIFY(gf::core::addMaterial(study, "Steel", {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"Density", 7.85e-9}}, {}, &error));
        QVERIFY(gf::core::assignMaterial(study, "Hammer", "Steel", &error) && gf::core::assignMaterial(study, "Rod", "Steel", &error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto setup = [&] { return gf::core::readStudy(study, &error).setup; };
        auto next = [&] { return w.findChild<QLabel *>("nextStep")->text(); };
        w.findChild<QAction *>("addStep")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        props->findChild<QLineEdit *>("stepName")->setText("Hit");
        props->findChild<QComboBox *>("stepKind")->setCurrentText("Impact");
        insidePanel(w);
        clickLaidOut(props->findChild<QPushButton *>("applyStep"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_VERIFY(findItem(tree, "Hit"));
        QCOMPARE(findItem(tree, "Hit")->text(1), QString("impact, followed for 0.0002 s"));
        QTRY_VERIFY(next().startsWith("Say what moves: "));
        // Which part, and how fast: a word that is no number is said, and changes nothing.
        QTRY_VERIFY(props->findChild<QComboBox *>("movingGroup"));
        QCOMPARE(props->findChild<QComboBox *>("movingGroup")->currentText(), QString("Hammer"));
        props->findChild<QLineEdit *>("movingX")->setText("fast");
        clickLaidOut(props->findChild<QPushButton *>("setMoving"));
        QVERIFY(setup().steps[0].moving.empty());
        props->findChild<QLineEdit *>("movingX")->setText("1000");
        clickLaidOut(props->findChild<QPushButton *>("setMoving"));
        QTRY_VERIFY(findItem(tree, "Moving: Hammer"));
        QCOMPARE(findItem(tree, "Moving: Hammer")->text(1), QString("x 1000 mm/s as it starts"));
        QTRY_VERIFY(props->findChild<QLineEdit *>("movingX") && props->findChild<QLineEdit *>("movingX")->text() == "1000");
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(w.grab().save(screenshot));
        }
        // How the steel yields when struck: five values, blank until typed.
        tree->setCurrentItem(findItem(tree, "Steel"));
        QTRY_VERIFY(props->findChild<QLineEdit *>("edit:jc A"));
        QCOMPARE(props->findChild<QLineEdit *>("edit:jc A")->placeholderText(), QString("none: it springs back"));
        insidePanel(w);
        for (const auto &[field, value] : {std::pair{"edit:jc A", "792"}, {"edit:jc B", "510"}, {"edit:jc n", "0.26"}, {"edit:jc C", "0.014"}})
            QTest::keyClicks(props->findChild<QLineEdit *>(field), value);
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_VERIFY(setup().materials[0].strike);
        QTRY_VERIFY(findItem(tree, "Steel")->text(1).contains("yields by Johnson-Cook"));
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-law.png");
        }
        tree->setCurrentItem(findItem(tree, "Hit"));
        QTRY_VERIFY(props->findChild<QComboBox *>("movingGroup"));
        // The other part stands still, said by its own row's blanks.
        auto *who = props->findChild<QComboBox *>("movingGroup");
        who->setCurrentText("Rod");
        emit who->activated(who->currentIndex());
        QCOMPARE(props->findChild<QLineEdit *>("movingX")->text(), QString());
        QTRY_VERIFY(next().startsWith("Say what meets: "));
        // The faces that meet: no stiffness is asked for.
        w.findChild<QAction *>("addContact")->trigger();
        QTRY_VERIFY(props->findChild<QLineEdit *>("contactStiffness"));
        QCOMPARE(props->findChild<QLineEdit *>("contactStiffness")->text(), QString());
        QCOMPARE(props->findChild<QLineEdit *>("contactStiffness")->placeholderText(), QString("as stiff as the parts are"));
        insidePanel(w);
        // Glued, they are joined node by node: nothing more is asked.
        props->findChild<QCheckBox *>("contactTied")->setChecked(true);
        QVERIFY(!props->findChild<QLineEdit *>("contactStiffness")->isVisible() && !props->findChild<QLineEdit *>("contactStickSlope")->isVisible());
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-glued.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyContact"));
        QTRY_COMPARE(setup().contacts.size(), size_t(1));
        QCOMPARE(setup().contacts[0].stiffness, 0.0);
        QVERIFY(setup().contacts[0].tied);
        // Free to part again, from its own row.
        auto *held = props->findChild<QComboBox *>("edit:tied");
        QVERIFY(held && !props->findChild<QLineEdit *>("edit:stiffness"));
        held->setCurrentIndex(0);
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_VERIFY(!setup().contacts[0].tied);
        QTRY_VERIFY(props->findChild<QLineEdit *>("edit:stiffness"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QTRY_VERIFY(next().startsWith("Mesh ready. Press Run"));
        // With no pair, a face on an elastic support is what is hit.
        clickLaidOut(props->findChild<QPushButton *>("removeContact"));
        QTRY_VERIFY(setup().contacts.empty());
        QTRY_VERIFY(next().startsWith("Say what meets: ") && next().contains("elastic support"));
        QVERIFY(!gf::core::addItem(study, "supports", QJsonObject{{"group", "Hammer face"}, {"elastic", QJsonObject{{"stiffness", 800}, {"pushes only", true}}}}, &error).isEmpty());
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QTRY_VERIFY(next().startsWith("Mesh ready. Press Run"));
    }

    void a_shaken_beam_gets_a_pull_before_its_shaking()
    {
        QTemporaryDir dir;
        const QString study = dir.path() + "/beam";
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_EXAMPLES) + "/shaken-beam/beam.step", 20, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"throughWall", 0.0}}, &error));
        QVERIFY(gf::core::addGroup(study, gf::core::Group{"Beam", {}, {1}, {}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Root", {1}, &error) && gf::core::addFaceGroup(study, "Tip", {2}, &error));
        QVERIFY(gf::core::addMaterial(study, "Steel", {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"Density", 7.85e-9}}, {}, &error));
        QVERIFY(gf::core::assignMaterial(study, "Beam", "Steel", &error));
        QVERIFY(!gf::core::addItem(study, "supports", QJsonObject{{"group", "Root"}, {"fixed", true}}, &error).isEmpty());
        QVERIFY2(gf::core::addStep(study, "Shaken", &error, gf::core::kFrequencyResponse), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto steps = [&] { return gf::core::readStudy(study, &error).setup.steps; };
        // A static step added goes before it.
        w.findChild<QAction *>("addStep")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        props->findChild<QLineEdit *>("stepName")->setText("Pull");
        clickLaidOut(props->findChild<QPushButton *>("applyStep"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_VERIFY(findItem(tree, "Pull"));
        QCOMPARE(steps().size(), size_t(2));
        QVERIFY(steps()[0].name == "Pull" && steps()[1].preload);
        QCOMPARE(tree->currentItem()->text(0), QString("Pull"));
        QCOMPARE(findItem(tree, "Shaken")->text(1), QString("frequency response, 10 to 1000 Hz, damping 0.02, preloaded by the steps before"));
        // The pull, in its step, has no lag nor a table of the frequency.
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, 200, 5, 8));
        props = w.findChild<QWidget *>("properties");
        auto choose = [&](const char *button) {
            QTRY_VERIFY(props->findChild<QToolButton *>(button) && props->findChild<QToolButton *>(button)->isVisible());
            props->findChild<QToolButton *>(button)->click();
        };
        choose("kind:force");
        choose("dir:x");
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "20000");
        QCOMPARE(props->findChild<QComboBox *>("place")->currentText(), QString("In step Pull"));
        QVERIFY(!props->findChild<QLineEdit *>("lag")->isVisible() && !props->findChild<QComboBox *>("loadVaries")->isVisible());
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(steps()[0].loads.size(), size_t(1));
        // The next step is said of the shaking, which has no load yet.
        QTRY_VERIFY(w.findChild<QLabel *>("nextStep")->text().startsWith("Shake it: "));
        // What shakes it: the other step chosen, the form gets both and keeps what was typed.
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, 200, 5, 8));
        choose("kind:force");
        choose("dir:y");
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "10");
        auto *place = props->findChild<QComboBox *>("place");
        place->setCurrentText("In step Shaken");
        emit place->activated(place->currentIndex());
        QTRY_VERIFY(props->findChild<QLineEdit *>("lag") && props->findChild<QLineEdit *>("lag")->isVisible());
        QTRY_COMPARE(props->findChildren<QComboBox *>("place").size(), 1);
        QCOMPARE(props->findChild<QComboBox *>("place")->currentText(), QString("In step Shaken"));
        QCOMPARE(props->findChild<QLineEdit *>("magnitude")->text(), QString("10"));
        QVERIFY(props->findChild<QToolButton *>("kind:force")->isChecked() && props->findChild<QToolButton *>("dir:y")->isChecked());
        QVERIFY(props->findChild<QToolButton *>("kind:unbalance")->isVisible() && !props->findChild<QToolButton *>("kind:move")->isVisible());
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-pulled-load.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(steps()[1].loads.size(), size_t(1));
        QVERIFY(steps()[0].loads.size() == 1 && steps()[1].loads[0].vector.y.value_or(0) == 10);
        QTRY_VERIFY(w.findChild<QLabel *>("nextStep")->text().startsWith("Mesh ready. Press Run"));
        // Each edited by its own step's form.
        QStringList lags;
        for (const char *key : {"load:0:0", "load:1:0"}) {
            for (QTreeWidgetItemIterator it(tree); *it; ++it)
                if ((*it)->data(0, Qt::UserRole).toString() == key) {
                    tree->setCurrentItem(*it);
                    break;
                }
            QTRY_VERIFY(props->findChild<QPushButton *>("removeLoad"));
            QTest::qWait(100);
            lags << (props->findChild<QLineEdit *>("lag")->isVisible() ? "lag" : "none");
        }
        QCOMPARE(lags, QStringList({"none", "lag"}));
        if (!screenshot.isEmpty())
            w.grab().save(screenshot);
    }

    void a_beam_is_shaken_over_a_range_and_drawn_against_frequency()
    {
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/beam-shaken");
        qputenv("FAKE_CCX_JOB", "shaken");
        const auto asBefore = qScopeGuard([] { qunsetenv("FAKE_CCX_JOB"); });
        QTemporaryDir dir;
        const QString study = dir.path() + "/beam";
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_EXAMPLES) + "/shaken-beam/beam.step", 20, &error), qPrintable(error));
        QVERIFY(gf::core::editStudy(study, "mesh:mesh", {{"throughWall", 0.0}}, &error));
        QVERIFY(gf::core::addGroup(study, gf::core::Group{"Beam", {}, {1}, {}}, &error));
        QVERIFY(gf::core::addFaceGroup(study, "Root", {1}, &error) && gf::core::addFaceGroup(study, "Tip", {2}, &error));
        QVERIFY2(gf::core::addMaterial(study, "Steel", {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"Density", 7.85e-9}}, {}, &error),
                 qPrintable(error));
        QVERIFY(gf::core::assignMaterial(study, "Beam", "Steel", &error));
        QVERIFY2(!gf::core::addItem(study, "supports", QJsonObject{{"group", "Root"}, {"fixed", true}}, &error).isEmpty(), qPrintable(error));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("addStep")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *kind = props->findChild<QComboBox *>("stepKind");
        QVERIFY(kind);
        kind->setCurrentText("Frequency response");
        props->findChild<QLineEdit *>("stepName")->setText("Shaken");
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-shaken-new.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyStep"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_VERIFY(findItem(tree, "Shaken"));
        QCOMPARE(findItem(tree, "Shaken")->text(1), QString("frequency response, 10 to 1000 Hz, damping 0.02"));
        tree->setCurrentItem(findItem(tree, "Shaken"));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QLineEdit *>("edit:to"));
        for (const auto &[field, value] : {std::pair{"edit:from", "20"}, {"edit:to", "1500"}, {"edit:modes", "6"}, {"edit:points", "3"}}) {
            auto *line = props->findChild<QLineEdit *>(field);
            QVERIFY(line);
            line->selectAll();
            QTest::keyClicks(line, value);
        }
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-shaken-form.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_COMPARE(gf::core::readStudy(study, &error).setup.steps[0].response->to, 1500.0);
        // Its load: a force or a pressure, not a distance it is moved by.
        QTRY_COMPARE(w.findChild<QLabel *>("nextStep")->text(),
                     QString("Shake it: click the faces it is shaken by, then choose Force or Pressure in Properties; or select its step, to shake what it stands on."));
        QTest::mouseClick(w.findChild<QVTKOpenGLNativeWidget *>("view"), Qt::LeftButton, {}, onScreen(w, 100, 10, 8));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QToolButton *>("kind:force") && props->findChild<QToolButton *>("kind:force")->isVisible());
        QVERIFY(!props->findChild<QToolButton *>("kind:move")->isVisible());
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-shaken-load.png");
        }
        // An unbalance on the picked faces, about x; undone again.
        QVERIFY(props->findChild<QToolButton *>("kind:unbalance")->isVisible());
        props->findChild<QToolButton *>("kind:unbalance")->click();
        props->findChild<QToolButton *>("dir:x")->click();
        auto *size = props->findChild<QLineEdit *>("magnitude");
        QTRY_VERIFY(size->isVisible());
        size->selectAll();
        QTest::keyClicks(size, "5");
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            for (QScrollArea *area : w.findChildren<QScrollArea *>())
                if (area->isAncestorOf(size))
                    area->ensureWidgetVisible(size, 0, 150);
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-shaken-unbalance.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        auto shakes = [&] { return gf::core::readStudy(study, &error).setup.steps[0].loads; };
        QTRY_COMPARE(shakes().size(), size_t(1));
        QVERIFY(shakes()[0].kind == gf::core::Load::Kind::Unbalance && shakes()[0].vector.x.value_or(0) == 5);
        QTRY_VERIFY(findItem(tree, "Unbalance: " + shakes()[0].group));
        QVERIFY2(gf::core::removeItem(study, "load:0:0", &error), qPrintable(error));
        // One mode with a damping of its own, from the step's Properties; blank takes it out.
        const auto ofModes = [&] { return gf::core::readStudy(study, &error).setup.steps[0].dampingByMode; };
        for (const char *typed : {"0.05", ""}) {
            tree->setCurrentItem(findItem(tree, "Steps")->child(0));
            QTRY_VERIFY(props->findChild<QLineEdit *>("dampedMode"));
            QTest::keyClicks(props->findChild<QLineEdit *>("dampedMode"), "3");
            QTest::keyClicks(props->findChild<QLineEdit *>("dampingOfMode"), typed);
            props->findChild<QPushButton *>("setDampingOfMode")->click();
            QTRY_COMPARE(ofModes(), (*typed ? std::map<int, double>{{3, 0.05}} : std::map<int, double>{}));
            QTest::qWait(100);
            if (*typed) {
                QTRY_VERIFY(props->findChild<QLabel *>("dampingByMode"));
                QCOMPARE(props->findChild<QLabel *>("dampingByMode")->text(), QString("mode 3: 0.05; the others the step's own"));
                if (!screenshot.isEmpty()) {
                    for (QScrollArea *area : w.findChildren<QScrollArea *>())
                        if (area->isAncestorOf(props->findChild<QLabel *>("dampingByMode")))
                            area->ensureWidgetVisible(props->findChild<QLabel *>("dampingByMode"), 0, 120);
                    QTest::qWait(300);
                    w.grab().save(screenshot.chopped(4) + "-damped-mode.png");
                }
            }
        }
        // Or as measured at two frequencies; one share typed takes it back.
        tree->setCurrentItem(findItem(tree, "Steps")->child(0));
        QTRY_VERIFY(props->findChild<QLineEdit *>("dampingLaw0"));
        const char *measured[] = {"200", "0.02", "1300", "0.03"};
        for (int k = 0; k < 4; ++k)
            QTest::keyClicks(props->findChild<QLineEdit *>(QString("dampingLaw%1").arg(k)), measured[k]);
        props->findChild<QPushButton *>("setDampingLaw")->click();
        const auto byLaw = [&] { return gf::core::readStudy(study, &error).setup.steps[0].dampingLaw; };
        QTRY_VERIFY(byLaw());
        QVERIFY(std::abs(byLaw()->share(1300) - 0.03) < 1e-9);
        QTRY_VERIFY(props->findChild<QLabel *>("dampingLaw"));
        QVERIFY(props->findChild<QLineEdit *>("edit:damping")->text().isEmpty());
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            for (QScrollArea *area : w.findChildren<QScrollArea *>())
                if (area->isAncestorOf(props->findChild<QLabel *>("dampingLaw")))
                    area->ensureWidgetVisible(props->findChild<QLabel *>("dampingLaw"), 0, 60);
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-damping-law.png");
        }
        QVERIFY2(gf::core::editStudy(study, "step:0", {{"damping", 0.02}}, &error), qPrintable(error));
        QVERIFY(!byLaw());
        // What it stands on shaken at random, by a spectrum over the step's range to start with.
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QTRY_VERIFY(findItem(tree, "Shaken"));
        tree->setCurrentItem(findItem(tree, "Shaken"));
        QTRY_VERIFY(w.findChild<QPushButton *>("addGravity"));
        clickLaidOut(w.findChild<QPushButton *>("addGravity"));
        QTRY_VERIFY(w.findChild<QLineEdit *>("component:z"));
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QComboBox *>("loadVaries"));
        props->findChild<QComboBox *>("loadVaries")->setCurrentIndex(2);
        auto *levels = props->findChild<QTableWidget *>("shareTable");
        QTRY_VERIFY(levels->isVisible());
        QVERIFY(!props->findChild<QLineEdit *>("lag")->isVisible());
        levels->item(1, 1)->setText("0.04");
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            for (QScrollArea *area : w.findChildren<QScrollArea *>())
                if (area->isAncestorOf(levels))
                    area->ensureWidgetVisible(levels, 0, 150);
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-random.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        const auto floors = [&] { return gf::core::readStudy(study, &error).setup.steps[0].loads; };
        QTRY_VERIFY(floors().size() == 1 && floors()[0].spectrum == (std::vector<std::array<double, 2>>{{20, 0.01}, {1500, 0.04}}));
        QTRY_VERIFY(findItem(tree, "Gravity: every solid"));
        QVERIFY(findItem(tree, "Gravity: every solid")->text(1).endsWith("at random by a spectrum from 20 to 1500 Hz"));
        QVERIFY2(gf::core::removeItem(study, "load:0:0", &error), qPrintable(error));
        QVERIFY2(!gf::core::addItem(study, "step:0", QJsonObject{{"group", "Tip"}, {"force", QJsonObject{{"y", 10}}}}, &error).isEmpty(),
                 qPrintable(error));
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        // A quarter of a cycle behind.
        QTRY_VERIFY(findItem(tree, "Force: Tip"));
        tree->setCurrentItem(findItem(tree, "Force: Tip"));
        QTest::qWait(100);
        props = w.findChild<QWidget *>("properties");
        auto *lag = props->findChild<QLineEdit *>("lag");
        QVERIFY(lag && lag->isVisible() && lag->text().isEmpty());
        QTest::keyClicks(lag, "90");
        insidePanel(w);
        if (!screenshot.isEmpty()) {
            for (QScrollArea *area : w.findChildren<QScrollArea *>())
                if (area->isAncestorOf(lag))
                    area->ensureWidgetVisible(lag, 0, 80);
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-shaken-lag.png");
        }
        // And by a table of the frequency: over the step's range to start with.
        auto *varies = props->findChild<QComboBox *>("loadVaries");
        QVERIFY(varies && varies->isVisible());
        varies->setCurrentIndex(1);
        emit varies->activated(1);  // as by hand
        QTRY_VERIFY(props->findChild<QTableWidget *>("shareTable")->isVisible());
        QTest::qWait(100);
        insidePanel(w);
        QVERIFY(!props->findChild<QCheckBox *>("loadRepeats")->isVisible());
        if (!screenshot.isEmpty()) {
            for (QScrollArea *area : w.findChildren<QScrollArea *>())
                if (area->isAncestorOf(varies))
                    area->ensureWidgetVisible(varies, 0, 150);
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-by-frequency.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(gf::core::readStudy(study, &error).setup.steps[0].loads[0].lag, 90.0);
        {
            const gf::core::Setup now = gf::core::readStudy(study, &error).setup;
            const auto &rows = now.steps[0].loads[0].share.points;
            QVERIFY(rows.size() == 2 && rows[0][0] == now.steps[0].response->from && rows[1][0] == now.steps[0].response->to && rows[0][1] == 1);
        }
        // The shaking of what it stands on, its own form's.
        tree->setCurrentItem(findItem(tree, "Shaken"));
        QTRY_VERIFY(w.findChild<QPushButton *>("addGravity"));
        clickLaidOut(w.findChild<QPushButton *>("addGravity"));
        QTRY_VERIFY(w.findChild<QLineEdit *>("component:z") && w.findChild<QLineEdit *>("lag"));
        QTest::qWait(100);
        QTest::keyClicks(w.findChild<QLineEdit *>("lag"), "-45");
        w.findChild<QComboBox *>("loadVaries")->setCurrentIndex(1);
        QTest::qWait(100);
        insidePanel(w);
        clickLaidOut(w.findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(gf::core::readStudy(study, &error).setup.steps[0].loads.back().lag, -45.0);
        QCOMPARE(gf::core::readStudy(study, &error).setup.steps[0].loads.back().share.points.size(), size_t(2));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        // Where it swings most, not the last frequency; the halves of the
        // cycle not offered as if the part were ever in one.
        auto *plot = w.findChild<gf::gui::TimePlot *>("timePlot");
        QVERIFY(gf::core::byFrequency(plot->table()) && plot->table().rows() == 9);
        const int peak = gf::core::largestRow(plot->table(), 1);
        QVERIFY(peak > 0 && size_t(peak) + 1 < plot->table().rows());
        QCOMPARE(plot->shown(), peak);
        auto *said = w.findChild<QLabel *>("incrementLabel");
        QVERIFY2(said->text().contains(QString(" Hz (%1 of 9)").arg(peak + 1)), qPrintable(said->text()));
        auto *by = w.findChild<QComboBox *>("colourBy");
        QCOMPARE(by->currentText(), QString("largest von Mises stress in the cycle (derived)"));
        QVERIFY(by->findText("largest displacement in the cycle (derived)") >= 0 && by->findText("DISP (magnitude)") < 0
                && by->findText("DISPI (magnitude)") < 0);
        QCOMPARE(w.findChild<QDockWidget *>("overTimeDock")->windowTitle(), QString("Over Frequency"));
        const QString job = w.findChild<QPlainTextEdit *>("job")->toPlainText();
        QVERIFY2(job.contains("natural frequencies from 20 to 1500 Hz: 210.705, 335.752, 1313.37 Hz"), qPrintable(job));
        // By powers of ten: what is a tenth of the peak is one step of them below.
        const std::vector<double> &hz = plot->table().columns[0], &mm = plot->table().columns[1];
        const double top = plot->at(hz[size_t(peak)], mm[size_t(peak)]).y(), tenth = plot->at(hz[0], mm[size_t(peak)] / 10).y(),
                     hundredth = plot->at(hz[0], mm[size_t(peak)] / 100).y();
        QVERIFY(tenth > top + 5 && std::abs((hundredth - tenth) - (tenth - top)) < 0.01);
        // A click on it shows that frequency.
        QTest::mouseClick(plot, Qt::LeftButton, {}, plot->at(hz[1], mm[1]).toPoint());
        QTRY_COMPARE(plot->shown(), 1);
        QTRY_VERIFY(!w.readingResults());
        if (!screenshot.isEmpty()) {
            QTest::mouseClick(plot, Qt::LeftButton, {}, plot->at(hz[size_t(peak)], mm[size_t(peak)]).toPoint());
            QTRY_COMPARE(plot->shown(), peak);
            w.findChild<QDockWidget *>("overTimeDock")->raise();
            QTest::qWait(500);
            w.findChild<QVTKOpenGLNativeWidget *>("view")->renderWindow()->Render();
            w.grab().save(screenshot.chopped(4) + "-shaken-result.png");
        }
    }

    // Heat's own contact form in the window: a conductance and no stiffness.
    void a_contact_that_passes_heat_is_added_in_the_window()
    {
        QTemporaryDir dir;
        const QString study = dir.path() + "/rod";
        QVERIFY(QDir().mkpath(study));
        for (const char *f : {"study.json", "rod.step"})
            QVERIFY(QFile::copy(QString(GF_EXAMPLES) + "/rod-in-sleeve/" + f, study + "/" + f));
        QString error;
        QVERIFY2(gf::core::removeContact(study, 0, &error), qPrintable(error));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("addContact")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *conductance = props->findChild<QLineEdit *>("contactConductance");
        QVERIFY(conductance);
        QTRY_VERIFY(conductance->isVisible());
        QVERIFY(!props->findChild<QLineEdit *>("contactStiffness")->isVisible());
        auto choose = [&](const char *box, const QString &group) { props->findChild<QComboBox *>(box)->setCurrentText(group); };
        insidePanel(w);
        choose("contactDependent", "Rod outside");
        choose("contactIndependent", "Sleeve inside");
        conductance->setText("3");
        if (!screenshot.isEmpty()) {
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-heatcontact.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyContact"));
        const gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(s.setup.contacts.size(), size_t(1));
        QCOMPARE(s.setup.contacts[0].conductance, std::optional<double>(3.0));
    }

    // Every item's Properties as wide as the panel or less, in a part's study, a
    // flow's and a plastic one with a file's long name in its curve's notes.
    void nothing_in_the_properties_is_past_the_panels_edge()
    {
        int looked = 0;
        QStringList found;
        for (const char *from : {"tube-heat", "pipe-flow", "dogbone-plastic"}) {
            QTemporaryDir dir;
            const QString study = dir.path() + "/" + from;
            QDirIterator files(QString(GF_EXAMPLES) + "/" + from, QDir::Files, QDirIterator::Subdirectories);
            while (files.hasNext()) {
                const QString one = files.next(), to = study + one.mid(QString(GF_EXAMPLES).size() + 1 + int(strlen(from)));
                QVERIFY(QDir().mkpath(QFileInfo(to).path()) && QFile::copy(one, to));
            }
            // A coarse mesh: it has no part in this, and sanitized it took 77 s.
            QString error;
            QVERIFY2(gf::core::editStudy(study, "mesh:mesh", {{"maxSize", 8.0}, {"order", 1.0}}, &error), qPrintable(error));
            MainWindow w;
            w.show();
            QVERIFY(w.openStudy(study));
            QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
            auto *props = w.findChild<QWidget *>("properties");
            for (QTreeWidgetItemIterator it(w.findChild<QTreeWidget *>("studyTree")); *it; ++it, ++looked) {
                (*it)->treeWidget()->setCurrentItem(*it);
                QTest::qWait(30);
                const int needs = props->minimumSizeHint().width(), has = props->parentWidget()->width();
                if (needs > has)
                    found << QString("%1, %2: needs %3 in a panel %4 wide").arg(from, (*it)->text(0)).arg(needs).arg(has);
            }
        }
        QVERIFY(looked > 40);
        QVERIFY2(found.isEmpty(), qPrintable(found.join("\n")));
    }

    // Every item's Properties in a narrow panel with its scroll bar: no wrapped
    // row or text lower than it needs to be at its width.
    void nothing_in_the_properties_is_cut_off()
    {
        QTemporaryDir dir;
        const QString study = dir.path() + "/hot";
        QVERIFY(QDir().mkpath(study));
        for (const char *f : {"study.json", "column.step"})
            QVERIFY(QFile::copy(QString(GF_FIXTURES) + "/studies/column-heat/" + f, study + "/" + f));
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *props = w.findChild<QWidget *>("properties");
        auto cutOff = [&] {
            QStringList out;
            for (const QWidget *c : props->findChildren<QWidget *>())
                if (c->isVisible() && (c->layout() ? c->layout()->hasHeightForWidth() : c->sizePolicy().hasHeightForWidth())
                    && c->height() < c->heightForWidth(c->width())) {
                    const auto *label = qobject_cast<const QLabel *>(c);
                    out << QString("%1 %2: %3 high, needs %4").arg(c->metaObject()->className(), label ? label->text().left(40) : c->objectName())
                               .arg(c->height()).arg(c->heightForWidth(c->width()));
                }
            return out;
        };
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QStringList found;
        int looked = 0;
        for (int width : {230, 262, 300}) {
            w.resizeDocks({w.findChild<QDockWidget *>("propertiesDock")}, {width}, Qt::Horizontal);
            for (QTreeWidgetItemIterator it(tree); *it; ++it, ++looked) {
                tree->setCurrentItem(*it);
                QTest::qWait(30);
                // Laid out a moment later on a busy machine; what is cut off stays so.
                if (!QTest::qWaitFor([&] { return cutOff().isEmpty(); }, 1000))
                    for (const QString &one : cutOff())
                        found << QString("%1 wide, %2: %3").arg(width).arg((*it)->text(0), one);
            }
        }
        QVERIFY(looked > 30);
        QVERIFY2(found.isEmpty(), qPrintable(found.join("\n")));
    }

    void heat_made_inside_a_solid_is_set_on_a_face_of_it()
    {
        QTemporaryDir dir;
        const QString study = dir.path() + "/hot";
        QVERIFY(QDir().mkpath(study));
        for (const char *f : {"study.json", "column.step"})
            QVERIFY(QFile::copy(QString(GF_FIXTURES) + "/studies/column-heat/" + f, study + "/" + f));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QString error;
        gf::core::Study s = gf::core::readStudy(study, &error);
        const int before = int(s.setup.steps[0].loads.size());
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 5, 5, 200));
        QCOMPARE(propertyValue(props, "Picked"), QString("face 6"));
        // Laid out first: the last of its row goes on to a second line.
        auto *source = props->findChild<QToolButton *>("kind:heatsource");
        QTRY_VERIFY2(source->height() >= source->sizeHint().height() && source->parentWidget()->rect().contains(source->geometry()),
                     qPrintable(QString("%1 high at %2, in %3").arg(source->height()).arg(source->y()).arg(source->parentWidget()->height())));
        QTest::mouseClick(source, Qt::LeftButton);
        QVERIFY(source->isChecked());
        auto *per = props->findChild<QComboBox *>("per");
        QVERIFY(per && per->isVisibleTo(props));
        QCOMPARE(per->currentText(), QString("mW in all"));
        auto *applyLoad = props->findChild<QPushButton *>("applyLoad");
        QTRY_VERIFY(applyLoad->height() >= applyLoad->minimumSizeHint().height());
        auto *panel = w.findChild<QScrollArea *>("propertiesScroll")->viewport();
        for (QWidget *b : QList<QWidget *>{props->findChild<QToolButton *>("kind:heatsource"), per})
            QVERIFY2(b->mapTo(panel, QPoint(b->width(), 0)).x() <= panel->width(), qPrintable(b->objectName()));
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "2000");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-heat-source.png");
        }
        QTest::mouseClick(applyLoad, Qt::LeftButton);
        // On the group that is that solid already, not one of the face.
        s = gf::core::readStudy(study, &error);
        QCOMPARE(int(s.setup.steps[0].loads.size()), before + 1);
        const gf::core::Load &made = s.setup.steps[0].loads.back();
        QVERIFY(made.kind == gf::core::Load::Kind::HeatSource && made.total && made.heat == 2000);
        QVERIFY(s.setup.group(made.group) && s.setup.group(made.group)->solids == std::vector<int>{1}
                && s.setup.group(made.group)->faces.empty());
        // Shown again as typed, and changed to per volume.
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(nullptr);
        tree->setCurrentItem(findItem(tree, "Heat source: " + made.group));
        props = w.findChild<QWidget *>("properties");
        QVERIFY(props->findChild<QToolButton *>("kind:heatsource")->isChecked());
        auto *size = props->findChild<QLineEdit *>("magnitude");
        QCOMPARE(size->text(), QString("2000"));
        size->selectAll();
        QTest::keyClicks(size, "0.1");
        props->findChild<QComboBox *>("per")->setCurrentIndex(1);
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(findItem(tree, "Heat source: " + made.group)->text(1), QString("0.1 mW/mm^3"));
        // The same face radiates too: an emissivity, and what is around it.
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 5, 5, 200));
        props = w.findChild<QWidget *>("properties");
        QCOMPARE(propertyValue(props, "Picked"), QString("face 6"));
        // Red on Windows until rows were measured at their own width
        // (gui/MeasuredForm.h): the third line of buttons in a row two high.
        QPointer<QToolButton> radiation;
        const bool laidOut = QTest::qWaitFor([&] {
            radiation = w.findChild<QWidget *>("properties")->findChild<QToolButton *>("kind:radiation");
            return radiation && radiation->height() >= radiation->sizeHint().height()
                   && radiation->parentWidget()->rect().contains(radiation->geometry());
        });
        QVERIFY(radiation);
        QVERIFY2(laidOut, qPrintable(QString("the button %1 x %2 at %3, %4, asks a height of %5, in a row %6 x %7")
                                         .arg(radiation->width()).arg(radiation->height()).arg(radiation->x()).arg(radiation->y())
                                         .arg(radiation->sizeHint().height()).arg(radiation->parentWidget()->width())
                                         .arg(radiation->parentWidget()->height())));
        props = w.findChild<QWidget *>("properties");
        QTest::mouseClick(radiation, Qt::LeftButton);
        QVERIFY(radiation->isChecked());
        QVERIFY(props->findChild<QLineEdit *>("around")->isVisible());
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "0.8");
        if (!screenshot.isEmpty()) {
            w.resize(1400, 1500);
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-radiation.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        s = gf::core::readStudy(study, &error);
        const gf::core::Load &radiates = s.setup.steps[0].loads.back();
        QVERIFY(radiates.kind == gf::core::Load::Kind::Radiation && radiates.heat == 0.8 && radiates.temperature == 293.15);
        QCOMPARE(findItem(tree, "Radiation: " + radiates.group)->text(1),
                 QString::fromUtf8("emissivity 0.8, to 20 \u00b0C"));
        // To the other faces of a closed cavity instead: no temperature asked for.
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        tree->setCurrentItem(findItem(tree, "Radiation: " + radiates.group));
        props = w.findChild<QWidget *>("properties");
        auto *sees = props->findChild<QComboBox *>("sees");
        QVERIFY(sees && sees->currentIndex() == 0);
        QTRY_VERIFY(sees->isVisible() && props->findChild<QLineEdit *>("around")->isVisible());
        QVERIFY(!props->findChild<QComboBox *>("cavity")->isVisible());
        sees->setCurrentIndex(1);
        emit sees->activated(1);
        QVERIFY(props->findChild<QComboBox *>("cavity")->isVisible() && !props->findChild<QLineEdit *>("around")->isVisible());
        props->findChild<QComboBox *>("cavity")->setCurrentText("Oven");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-cavity.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QTRY_COMPARE(findItem(tree, "Radiation: " + radiates.group)->text(1), QString("emissivity 0.8, closed cavity Oven"));
        s = gf::core::readStudy(study, &error);
        QVERIFY(s.setup.steps[0].loads.back().closed && s.setup.steps[0].loads.back().cavity == "Oven");
    }

    void a_conductivity_is_given_by_temperature_and_as_one_value_again()
    {
        QTemporaryDir dir;
        const QString study = dir.path() + "/hot";
        QVERIFY(QDir().mkpath(study));
        for (const char *f : {"study.json", "column.step"})
            QVERIFY(QFile::copy(QString(GF_FIXTURES) + "/studies/column-heat/" + f, study + "/" + f));
        MainWindow w;
        w.resize(1400, 1100);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Steel"));
        auto *props = w.findChild<QWidget *>("properties");
        auto *which = props->findChild<QComboBox *>("byTemperature");
        QVERIFY(which && !props->findChild<QTableWidget *>("shareTable")->isVisible());
        QCOMPARE(which->findData("ThermalConductivity"), 1);  // a heat step needs that one alone
        QCOMPARE(which->count(), 2);
        which->setCurrentIndex(1);
        auto *rows = props->findChild<QTableWidget *>("shareTable");
        QTRY_VERIFY(rows->isVisible());
        QCOMPARE(rows->rowCount(), 2);
        QCOMPARE(rows->item(0, 1)->text(), QString("50"));  // from the one there
        QCOMPARE(rows->horizontalHeaderItem(0)->text(), QString::fromUtf8("Temperature (\u00b0C)"));
        rows->item(1, 1)->setText("30");
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.findChild<QScrollArea *>("propertiesScroll")->ensureWidgetVisible(props->findChild<QPushButton *>("applyByTemperature"));
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-by-temperature.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("applyByTemperature"));
        QString error;
        gf::core::Study s = gf::core::readStudy(study, &error);
        QCOMPARE(s.setup.materials[0].byTemperature["ThermalConductivity"],
                 (std::vector<std::array<double, 2>>{{293.15, 50}, {773.15, 30}}));
        // Opened again at the material: the table shown, the one field gone.
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QPushButton *>("oneValueAgain") && props->findChild<QPushButton *>("oneValueAgain")->isVisible());
        QVERIFY(!props->findChild<QLineEdit *>("edit:ThermalConductivity"));
        clickLaidOut(props->findChild<QPushButton *>("oneValueAgain"));
        s = gf::core::readStudy(study, &error);
        QVERIFY(s.setup.materials[0].byTemperature.empty());
        QCOMPARE(s.setup.materials[0].values["ThermalConductivity"], 50.0);
    }

    void a_materials_properties_stay_inside_the_panel()
    {
        // At the panel's own width the plastic curve's three buttons in one
        // line pushed the form past its edge, and what stood there was cut
        // (2026-12-24: 335 wide in 266).
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        MainWindow w;
        w.resize(1400, 1100);
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QString error;
        const gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY(!s.setup.materials.empty());
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, s.setup.materials[0].name));
        auto *props = w.findChild<QWidget *>("properties");
        QTRY_VERIFY(props->findChild<QPushButton *>("plasticRemoveRow") && props->findChild<QPushButton *>("plasticRemoveRow")->isVisible());
        QTest::qWait(100);
        auto *panel = w.findChild<QScrollArea *>("propertiesScroll")->viewport();
        QVERIFY2(props->width() <= panel->width(), qPrintable(QString("%1 in %2").arg(props->width()).arg(panel->width())));
    }

    void a_new_geometry_keeps_the_groups_whose_faces_are_the_same()
    {
        // box-tension's groups, signed on the box; the box then replaced by
        // the box with a hole (boxhole.step): Back (x = 0) is face 1 still,
        // Pulled (x = 10) face 6 now, Side (y = 0) face 2 now; Bottom
        // (z = 0) is pierced, not the face it was.
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QString error;
        const gf::core::ResultsSeries box =
            gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {5, 1}, &error);
        for (const auto &[name, face] : {std::pair{"Back", 1}, std::pair{"Pulled", 2}, std::pair{"Side", 3},
                                         std::pair{"Bottom", 5}})
            QVERIFY(gf::core::signGroup(study, name, {{face, *gf::mesh::faceSignature(box, face)}}, &error));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(w.findChild<QAction *>("replaceGeometry")->isEnabled());
        QVERIFY(w.replaceGeometry(QString(GF_FIXTURES) + "/step/boxhole.step"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(QFile::exists(study + "/box.step") && QFile::exists(study + "/inputs/boxhole.step"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_VERIFY_WITH_TIMEOUT(findItem(tree, "Pulled")->text(1).contains("its faces changed"), 10000);
        QVERIFY(!findItem(tree, "Back")->text(1).contains("changed"));
        QVERIFY(!w.findChild<QAction *>("run")->isEnabled());  // not solved on faces that changed
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QVERIFY(messages->toPlainText().contains("Group Pulled: the same faces, numbered anew on this geometry (face 2 is "
                                                 "face 6 now): follow them in the group's Properties"));
        QVERIFY(!messages->toPlainText().contains("group \"Pulled\": face 2 is not the face"));  // never "keep them"
        QVERIFY(messages->toPlainText().contains("group \"Bottom\": face 5 is not the face the group was made on"));
        // Pulled: followed, when asked.
        tree->setCurrentItem(findItem(tree, "Pulled"));
        auto *props = w.findChild<QWidget *>("properties");
        auto *same = props->findChild<QLabel *>("facesFollow");
        QVERIFY(same && same->text().contains("face 2 is face 6 now"));
        // Not "keep them as they are now": that would put Pulled on y = 0.
        auto *keep = props->findChild<QPushButton *>("keepFaces");
        QVERIFY(!props->findChild<QLabel *>("facesChanged") && (!keep || !keep->isVisibleTo(props)));
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            for (auto *area : w.findChildren<QScrollArea *>())
                if (area->isAncestorOf(props))
                    area->ensureWidgetVisible(props->findChild<QPushButton *>("followFaces"));
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-follow.png");
        }
        clickLaidOut(props->findChild<QPushButton *>("followFaces"));
        gf::core::Study s = gf::core::readStudy(study, &error);
        QCOMPARE(s.setup.group("Pulled")->faces, std::vector<int>({6}));
        QVERIFY(s.setup.group("Pulled")->signatures.count(6));
        QVERIFY(!findItem(tree, "Pulled")->text(1).contains("changed"));
        // Bottom: no face of the new geometry is the one it was; nothing
        // offered but to keep the faces as they are now, or pick again.
        tree->setCurrentItem(findItem(tree, "Bottom"));
        props = w.findChild<QWidget *>("properties");
        QVERIFY(!props->findChild<QPushButton *>("followFaces") && props->findChild<QPushButton *>("keepFaces"));
    }

    // Add Material opens the material window (docs/material-window.md,
    // steps 3 and 4): the chosen card becomes a material named after it,
    // kept in Recent; the box has Steel on its one solid, so the new one
    // waits to be given a group in Properties, which moves the solid to it
    // and says so. A value typed over the card's goes back to the card's;
    // Change card... replaces the card, dropping what was typed over it.
    void a_card_chosen_in_the_material_window_becomes_a_material()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        bool chose = false;
        inMaterialWindow([&](gf::gui::MaterialWindow *mw) { chose = chooseCard(mw, "Steel-Generic", "Steel"); });
        w.findChild<QAction *>("addMaterial")->trigger();
        QVERIFY(chose);
        QVERIFY2(messages->toPlainText().contains("Material Steel-Generic added: give it a group of solids in Properties"),
                 qPrintable(messages->toPlainText()));
        QString error;
        gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const gf::core::Material *m = s.setup.material("Steel-Generic");
        QVERIFY(m && m->card == "inputs/Steel-Generic.FCMat");
        QCOMPARE(s.setup.assign.at("Steel part"), QString("Steel"));
        // Its row in Properties: the card in full, where it is used.
        auto *props = w.findChild<QWidget *>("properties");
        QCOMPARE(props->findChild<QLabel *>("materialCardPath")->text(),
                 QDir(study).filePath("inputs/Steel-Generic.FCMat"));
        QCOMPARE(props->findChild<QLabel *>("materialUsedBy")->text(), QString("no solid yet"));
        // Its link to the library's card (step 5): the copy matches it.
        QVERIFY(props->findChild<QLabel *>("materialCardLink")->text().startsWith("matches the library's card: "));
        QVERIFY(props->findChild<QLabel *>("materialCardLink")->text().endsWith(
            "/materials/freecad/Standard/Metal/Steel/Steel-Generic.FCMat"));
        QVERIFY(!props->findChild<QPushButton *>("updateCard"));
        // The study's copy changed: it differs, said on opening; Update from
        // the library puts the library's card in beside it.
        {
            QFile copy(QDir(study).filePath("inputs/Steel-Generic.FCMat"));
            QVERIFY(copy.open(QIODevice::Append));
            copy.write("# changed by hand\n");
        }
        {
            MainWindow other;
            QVERIFY(other.openStudy(study));
            QVERIFY2(other.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
                         "Material Steel-Generic: its card differs from the library's card"),
                     qPrintable(other.findChild<QPlainTextEdit *>("messages")->toPlainText()));
        }
        w.openStudy(study);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Steel-Generic"));
        props = w.findChild<QWidget *>("properties");
        QVERIFY(props->findChild<QLabel *>("materialCardLink")->text().startsWith("differs from the library's card"));
        clickLaidOut(props->findChild<QPushButton *>("updateCard"));
        QVERIFY2(messages->toPlainText().contains("Steel-Generic now from the library's card, kept as "
                                                  "inputs/Steel-Generic-2.FCMat; the old copy stays"),
                 qPrintable(messages->toPlainText()));
        props = w.findChild<QWidget *>("properties");
        QVERIFY(props->findChild<QLabel *>("materialCardLink")->text().startsWith("matches"));
        auto *giveTo = props->findChild<QComboBox *>("materialGiveTo");
        QVERIFY(giveTo && giveTo->findText("Steel part") >= 0);
        giveTo->setCurrentText("Steel part");
        clickLaidOut(props->findChild<QPushButton *>("materialGive"));
        QVERIFY2(messages->toPlainText().contains("Steel-Generic given to Steel part, moved from Steel (group Steel part)"),
                 qPrintable(messages->toPlainText()));
        s = gf::core::readStudy(study, &error);
        QCOMPARE(s.setup.assign.at("Steel part"), QString("Steel-Generic"));
        props = w.findChild<QWidget *>("properties");
        QCOMPARE(props->findChild<QLabel *>("materialUsedBy")->text(), QString("Steel part"));
        // A value typed over the card's, then back to the card's.
        QVERIFY(!props->findChild<QPushButton *>("useCard:YoungsModulus"));
        auto *e = props->findChild<QLineEdit *>("edit:YoungsModulus");
        QVERIFY(e && e->placeholderText().contains("200000"));
        QTest::keyClicks(e, "190000");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        s = gf::core::readStudy(study, &error);
        QCOMPARE(s.setup.material("Steel-Generic")->values.at("YoungsModulus"), 190000.0);
        props = w.findChild<QWidget *>("properties");
        auto *useCard = props->findChild<QPushButton *>("useCard:YoungsModulus");
        QVERIFY(useCard);
        QTest::mouseClick(useCard, Qt::LeftButton);
        s = gf::core::readStudy(study, &error);
        QVERIFY(!s.setup.material("Steel-Generic")->values.count("YoungsModulus"));
        // Change card...: typed over again, then the card replaced.
        props = w.findChild<QWidget *>("properties");
        QTest::keyClicks(props->findChild<QLineEdit *>("edit:YoungsModulus"), "185000");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        props = w.findChild<QWidget *>("properties");
        inMaterialWindow([&](gf::gui::MaterialWindow *mw) {
            chose = !mw->findChild<QPushButton *>("blankMaterial") && chooseCard(mw, "S235JR", "Steel");
        });
        clickLaidOut(props->findChild<QPushButton *>("changeCard"));
        QVERIFY(chose);
        QVERIFY2(messages->toPlainText().contains("Steel-Generic now from Steel-S235JR.FCMat; dropped the value typed "
                                                  "over the old card: YoungsModulus"),
                 qPrintable(messages->toPlainText()));
        s = gf::core::readStudy(study, &error);
        QCOMPARE(s.setup.material("Steel-Generic")->card, QString("inputs/Steel-S235JR.FCMat"));
        QVERIFY(s.setup.material("Steel-Generic")->values.empty());
        // Recent, newest first, kept with the layout.
        QSettings kept(dir.filePath("gridforge.ini"), QSettings::IniFormat);
        w.saveLayout(kept);
        QCOMPARE(kept.value("materials/recent").toStringList(),
                 QStringList({"gridforge:Standard/Metal/Steel/Steel-S235JR.FCMat",
                              "gridforge:Standard/Metal/Steel/Steel-Generic.FCMat"}));
    }

    // The material window end to end (docs/material-window.md, step 6):
    // Steel-Generic picked, given the box's solid, its Young's modulus
    // typed over the card's, the box run; the deck says each value and
    // where it came from, the typed one as entered in the study.
    void a_card_picked_and_overridden_reaches_the_deck()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        bool chose = false;
        inMaterialWindow([&](gf::gui::MaterialWindow *mw) { chose = chooseCard(mw, "Steel-Generic", "Steel"); });
        w.findChild<QAction *>("addMaterial")->trigger();
        QVERIFY(chose);
        auto *props = w.findChild<QWidget *>("properties");
        props->findChild<QComboBox *>("materialGiveTo")->setCurrentText("Steel part");
        clickLaidOut(props->findChild<QPushButton *>("materialGive"));
        props = w.findChild<QWidget *>("properties");
        QTest::keyClicks(props->findChild<QLineEdit *>("edit:YoungsModulus"), "190000");
        clickLaidOut(props->findChild<QPushButton *>("apply"));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        auto *deck = w.findChild<QPlainTextEdit *>("deck");
        const QString text = deck->toPlainText();
        QVERIFY2(text.contains("** material Steel-Generic: YoungsModulus 190000 (entered in the study), "
                               "PoissonRatio 0.3 (0.3 in Steel-Generic.FCMat)"),
                 qPrintable(text.left(1500)));
        QVERIFY2(text.contains("*MATERIAL, NAME=Steel-Generic\n*ELASTIC\n190000, 0.3\n"), qPrintable(text.left(1500)));
        QVERIFY2(text.contains("*SOLID SECTION, ELSET=Steel_part, MATERIAL=Steel-Generic"), qPrintable(text.left(1500)));
    }

    // The plastic curve (docs/material-window.md), as the field takes one:
    // a table on the material, read from a file (TenSense's block), typed
    // and pasted into, plotted, checked, applied; TenSense's header kept.
    void a_plastic_curve_is_read_pasted_checked_and_applied()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Steel"));
        auto *props = w.findChild<QWidget *>("properties");
        auto *table = props->findChild<QTableWidget *>("plasticTable");
        QVERIFY(table);
        QCOMPARE(table->rowCount(), 0);
        QCOMPARE(table->horizontalHeaderItem(0)->text(), QString("Yield stress (MPa)"));
        QVERIFY(!props->findChild<QPushButton *>("plasticApply")->isEnabled());
        QVERIFY(!props->findChild<QPushButton *>("plasticRemove"));

        // Read from TenSense's file: its 20 rows, its header, the plot
        QVERIFY(w.readPlasticCurveFile(QString(GF_FIXTURES) + "/studies/dogbone/materials/tensense-ro-plastic.inp"));
        QCOMPARE(table->rowCount(), 20);
        QCOMPARE(table->item(0, 0)->text(), QString("301.05504"));
        QCOMPARE(table->item(0, 1)->text(), QString("0"));
        const QString source = props->findChild<QLabel *>("plasticSource")->text();
        QVERIFY2(source.contains("Derived by TenSense 0.3.0") && source.contains("Read by GridForge from "
                                                                                  "tensense-ro-plastic.inp"),
                 qPrintable(source));
        QCOMPARE(props->findChild<gf::gui::PlasticPlot *>("plasticPlot")->points().size(), size_t(20));
        auto *apply = props->findChild<QPushButton *>("plasticApply");
        QVERIFY(apply->isEnabled());

        // A strain typed that does not rise: said, and Apply is off
        table->item(1, 1)->setText("0");
        auto *check = props->findChild<QLabel *>("plasticCheck");
        QVERIFY2(check->text().contains("row 2"), qPrintable(check->text()));
        QVERIFY(!apply->isEnabled());
        table->item(1, 1)->setText("0.0019886356");
        QVERIFY(apply->isEnabled());

        // Two rows pasted onto a row added at the end
        clickLaidOut(props->findChild<QPushButton *>("plasticAddRow"));
        QCOMPARE(table->rowCount(), 21);
        table->setCurrentCell(20, 0);
        QApplication::clipboard()->setText("700, 0.5\n710\t0.6\n");
        QTest::keySequence(table, QKeySequence::Paste);
        QCOMPARE(table->rowCount(), 22);
        QCOMPARE(table->item(21, 0)->text(), QString("710"));
        QCOMPARE(props->findChild<gf::gui::PlasticPlot *>("plasticPlot")->points().size(), size_t(22));
        if (!screenshot.isEmpty())
        {
            QTest::qWait(100);  // widgets added to the shown panel show on the next pass of the loop
            w.grab().save(screenshot.chopped(4) + "-plastic.png");
            props->grab().save(screenshot.chopped(4) + "-plastic-properties.png");
        }

        QTest::mouseClick(apply, Qt::LeftButton);
        QString error;
        const gf::core::Study after = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(after.setup.material("Steel")->plastic, QString("inputs/Steel-plastic.inp"));
        QFile kept(QDir(study).filePath("inputs/Steel-plastic.inp"));
        QVERIFY(kept.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString block = QString::fromUtf8(kept.readAll());
        QVERIFY2(block.startsWith("** Derived by TenSense 0.3.0") && block.contains("** Read by GridForge from "
                                                                                     "tensense-ro-plastic.inp") &&
                     block.contains("** Rows changed by hand in GridForge") && block.contains("*PLASTIC\n301.05504, 0\n") &&
                     block.endsWith("700, 0.5\n710, 0.6\n"),
                 qPrintable(block));

        // Shown again from the study, and taken off: elastic again
        props = w.findChild<QWidget *>("properties");
        QCOMPARE(props->findChild<QTableWidget *>("plasticTable")->rowCount(), 22);
        clickLaidOut(props->findChild<QPushButton *>("plasticRemove"));
        QVERIFY(gf::core::readStudy(study, &error).setup.material("Steel")->plastic.isEmpty());
        QVERIFY(kept.exists());
    }

    void a_foam_is_added_by_its_terms_and_edited_in_properties()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        addBlankMaterial(w);
        auto *props = w.findChild<QWidget *>("properties");
        auto *model = props->findChild<QComboBox *>("materialModel");
        QVERIFY(model && model->currentText() == "Elastic");
        auto *e = props->findChild<QLineEdit *>("materialE");
        auto *mu1 = props->findChild<QLineEdit *>("foam:mu1");
        QVERIFY(e && mu1);
        QVERIFY(e->isVisible() && !mu1->isVisible());
        // Hyperfoam: the terms in place of E, nu and density.
        model->setCurrentText("Hyperfoam");
        QVERIFY(!e->isVisible() && !props->findChild<QLineEdit *>("materialDensity")->isVisible() && mu1->isVisible());
        QTest::keyClicks(props->findChild<QLineEdit *>("materialName"), "Foam");
        QTest::keyClicks(mu1, "0.164");
        QTest::keyClicks(props->findChild<QLineEdit *>("foam:alpha1"), "8.88");
        QTest::keyClicks(props->findChild<QLineEdit *>("foam:nu1"), "0.1");
        if (!screenshot.isEmpty())
            w.grab().save(screenshot.chopped(4) + "-foam-form.png");
        clickLaidOut(props->findChild<QPushButton *>("applyMaterial"));
        // A second material: given its group in Properties.
        props = w.findChild<QWidget *>("properties");
        props->findChild<QComboBox *>("materialGiveTo")->setCurrentText("Steel part");
        clickLaidOut(props->findChild<QPushButton *>("materialGive"));
        QString error;
        const gf::core::Study s = gf::core::readStudy(study, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const gf::core::Material *foam = s.setup.material("Foam");
        QVERIFY(foam && foam->hyperfoam.size() == 1);
        QCOMPARE(foam->hyperfoam[0].alpha, 8.88);
        QCOMPARE(s.setup.assign.at("Steel part"), QString("Foam"));
        // In the tree, and its terms in Properties.
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *item = findItem(tree, "Foam");
        QVERIFY(item);
        QCOMPARE(item->text(1), QString("values in the study, hyperfoam of 1 term"));
        tree->setCurrentItem(item);
        props = w.findChild<QWidget *>("properties");
        QVERIFY(props->findChild<QLineEdit *>("edit:mu1") && !props->findChild<QLineEdit *>("edit:YoungsModulus"));
        QCOMPARE(props->findChild<QLineEdit *>("edit:nu1")->text(), QString("0.1"));
        // Fitted to a test: the terms filled in, the curve kept with the study.
        addBlankMaterial(w);
        props = w.findChild<QWidget *>("properties");
        props->findChild<QComboBox *>("materialModel")->setCurrentText("Hyperfoam");
        QTest::keyClicks(props->findChild<QLineEdit *>("materialName"), "Tested foam");
        QFile curve(dir.filePath("press.csv"));
        QVERIFY(curve.open(QIODevice::WriteOnly));
        curve.write("strain,stress MPa\n");
        for (int i = 1; i <= 30; ++i)
            curve.write(QString("%1,%2\n").arg(0.02 * i).arg(-gf::core::foamStress({{0.164, 8.88, 0}}, 1 - 0.02 * i), 0, 'g', 10).toUtf8());
        curve.close();
        QVERIFY(w.fitFoamTo(curve.fileName()));
        QVERIFY(std::abs(props->findChild<QLineEdit *>("foam:alpha1")->text().toDouble() - 8.88) < 1e-3);
        QVERIFY(props->findChild<QLineEdit *>("foam:alpha2")->text().isEmpty());
        QVERIFY(props->findChild<QLabel *>("foamFitted")->text().contains("pressed by up to 60 %"));
        insidePanel(w);
        if (!screenshot.isEmpty())
            w.grab().save(screenshot.chopped(4) + "-foam-fit.png");
        clickLaidOut(props->findChild<QPushButton *>("applyMaterial"));
        QCOMPARE(gf::core::readStudy(study, &error).setup.material("Tested foam")->fittedTo, QString("inputs/press.csv"));
        QVERIFY(QFile::exists(study + "/inputs/press.csv"));
        // A term the study would refuse is said, and nothing written.
        addBlankMaterial(w);
        props = w.findChild<QWidget *>("properties");
        props->findChild<QComboBox *>("materialModel")->setCurrentText("Hyperfoam");
        QTest::keyClicks(props->findChild<QLineEdit *>("materialName"), "Bad");
        QTest::keyClicks(props->findChild<QLineEdit *>("foam:mu1"), "0.1");
        QTest::keyClicks(props->findChild<QLineEdit *>("foam:alpha1"), "2");
        QTest::keyClicks(props->findChild<QLineEdit *>("foam:nu1"), "0.5");
        clickLaidOut(props->findChild<QPushButton *>("applyMaterial"));
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QVERIFY2(messages->toPlainText().contains("Cannot add the material: setup.materials.Bad.hyperfoam[0].nu: 0.5; "
                                                  "a Poisson's ratio lies above -1 and below 0.5"),
                 qPrintable(messages->toPlainText()));
        QVERIFY(!gf::core::readStudy(study, &error).setup.material("Bad"));
    }

    void a_load_is_edited_in_its_form_and_applied_to_the_study()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Displacement: Pulled"));
        auto *props = w.findChild<QWidget *>("properties");
        // The study's x 0.01 is shown as the choice it is: a move along +x.
        auto *move = props->findChild<QToolButton *>("kind:move");
        auto *x = props->findChild<QToolButton *>("dir:x");
        auto *size = props->findChild<QLineEdit *>("magnitude");
        auto *apply = props->findChild<QPushButton *>("applyLoad");
        QVERIFY(move && x && size && apply);
        QVERIFY(move->isChecked() && x->isChecked());
        QCOMPARE(size->text(), QString("0.01"));
        QVERIFY(!apply->isEnabled());
        size->selectAll();
        QTest::keyClicks(size, "0.02");
        QVERIFY(apply->isEnabled());
        QCOMPARE(apply->palette().color(QPalette::Button), gf::gui::ember);  // lit, as ParaView's
        QTest::mouseClick(apply, Qt::LeftButton);
        // Applied to study.json, the tree updated, the same item selected,
        // and the mesh kept (a load does not change it).
        QFile f(QDir(study).filePath("study.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString written = QString::fromUtf8(f.readAll());
        QVERIFY(written.contains("\"x\": 0.02") && written.contains("\"direction\": \"+x\""));
        QCOMPARE(findItem(tree, "Displacement: Pulled")->text(1), QString("0.02 mm along +x, others free"));
        QCOMPARE(tree->currentItem()->text(0), QString("Displacement: Pulled"));
        QVERIFY(!w.meshing());
        QCOMPARE(w.findChild<QPlainTextEdit *>("messages")->toPlainText().count("Meshing box.step"), 1);
        QCOMPARE(w.findChild<QWidget *>("properties")->findChild<QLineEdit *>("magnitude")->text(), QString("0.02"));
    }

    void bending_a_grip_is_a_pick_a_move_along_z_and_a_size()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QTemporaryDir dir;
        const QString folder = boxStudy(dir);
        QVERIFY(w.openStudy(folder));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        // Face 2 (x = 10) is the study's group Pulled already: offered.
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 10, 15));
        QCOMPARE(propertyValue(props, "Picked"), QString("face 2"));
        QCOMPARE(props->findChild<QLineEdit *>("groupName")->placeholderText(), QString("Pulled"));
        QTest::mouseClick(props->findChild<QToolButton *>("kind:move"), Qt::LeftButton);
        QTest::mouseClick(props->findChild<QToolButton *>("dir:z"), Qt::LeftButton);
        QCOMPARE(props->findChild<QLabel *>("direction")->text(), QString("+z"));
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "2");
        QCOMPARE(props->findChild<QComboBox *>("place")->currentText(), QString("In step Pull"));
        if (!screenshot.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-bend.png");
            props->grab().save(screenshot.chopped(4) + "-bend-form.png");  // the whole form, scrolled or not
        }
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QString error;
        gf::core::Study s = gf::core::readStudy(folder, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(int(s.setup.steps[0].loads.size()), 2);
        QCOMPARE(gf::core::itemEntry(s.setupJson, "load:0:1"),
                 QJsonObject({{"group", "Pulled"}, {"displacement", QJsonObject{{"z", 2}}}, {"direction", "+z"}}));
        QVERIFY(tree->currentItem());
        QCOMPARE(tree->currentItem()->data(0, Qt::UserRole).toString(), QString("load:0:1"));
        QCOMPARE(tree->currentItem()->text(1), QString("2 mm along +z, others free"));
        QCOMPARE(w.findChild<QPlainTextEdit *>("messages")->toPlainText().count("Meshing box.step"), 1);
        // The same axis clicked again turns it round (as Altair Inspire's).
        QTest::mouseClick(props->findChild<QToolButton *>("dir:z"), Qt::LeftButton);
        QCOMPARE(props->findChild<QLabel *>("direction")->text(), QString("-z"));
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        s = gf::core::readStudy(folder, &error);
        QCOMPARE(gf::core::itemEntry(s.setupJson, "load:0:1")["direction"].toString(), QString("-z"));
        QCOMPARE(tree->currentItem()->text(1), QString("2 mm along -z, others free"));
        // Flip does the same.
        QTest::mouseClick(props->findChild<QToolButton *>("flip"), Qt::LeftButton);
        QCOMPARE(props->findChild<QLabel *>("direction")->text(), QString("+z"));
        // Deleted: gone from the study and the tree.
        clickLaidOut(props->findChild<QPushButton *>("removeLoad"));
        s = gf::core::readStudy(folder, &error);
        QCOMPARE(int(s.setup.steps[0].loads.size()), 1);
        QVERIFY(w.findChild<QAction *>("run")->isEnabled());
    }

    void a_force_along_a_faces_normal_and_a_support_from_the_start()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QTemporaryDir dir;
        const QString folder = boxStudy(dir);
        QVERIFY(w.openStudy(folder));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 10, 15));
        QTest::mouseClick(props->findChild<QToolButton *>("kind:force"), Qt::LeftButton);
        QTest::mouseClick(props->findChild<QToolButton *>("dir:normal"), Qt::LeftButton);
        // Measured on the mesh: face 2 is x = 10, so out of the box is +x.
        QCOMPARE(props->findChild<QLabel *>("direction")->text(), QString("outward normal of face 2: x 1, y 0, z 0"));
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "50");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QString error;
        gf::core::Study s = gf::core::readStudy(folder, &error);
        QCOMPARE(gf::core::itemEntry(s.setupJson, "load:0:1"),
                 QJsonObject({{"group", "Pulled"}, {"force", QJsonObject{{"x", 50}}},
                              {"direction", "outward normal of face 2"}}));
        // The top (z = 30), a new group, fixed from the start.
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(nullptr);
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 5, 10, 30));
        const QString top = propertyValue(props, "Picked");  // "face <n>"
        QVERIFY2(top.startsWith("face "), qPrintable(top));
        const QString name = "Face " + top.mid(5);
        QCOMPARE(props->findChild<QLineEdit *>("groupName")->placeholderText(), name);
        // A load goes in a step; changing one's mind to a support brings it
        // back to the start.
        QTest::mouseClick(props->findChild<QToolButton *>("kind:move"), Qt::LeftButton);
        QCOMPARE(props->findChild<QComboBox *>("place")->currentText(), QString("In step Pull"));
        QTest::mouseClick(props->findChild<QToolButton *>("kind:fixed"), Qt::LeftButton);
        QCOMPARE(props->findChild<QComboBox *>("place")->currentText(), QString("From the start, in every step"));
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        s = gf::core::readStudy(folder, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(s.setup.group(name) && s.setup.group(name)->faces == std::vector<int>({top.mid(5).toInt()}));
        QCOMPARE(gf::core::itemEntry(s.setupJson, "support:3"), QJsonObject({{"group", name}, {"fixed", true}}));
        QCOMPARE(tree->currentItem()->text(0), "Fixed: " + name);
        // The kept mesh has the new group's set, for the deck.
        bool hasSet = false;
        for (const gf::core::NamedSet &n : w.mesh().sets)
            hasSet = hasSet || (n.name == name && n.nodes && !n.members.empty());
        QVERIFY(hasSet);
        QCOMPARE(w.findChild<QPlainTextEdit *>("messages")->toPlainText().count("Meshing box.step"), 1);
    }

    void supports_and_loads_are_drawn_on_the_model_and_the_selected_one_lit()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        // The pull (x 0.01 on face 2, x = 10): an arrow out of the face
        // along +x, 0.15 of the model's diagonal long (the box's is 37.4
        // mm), in a move's violet; its head near the far end.
        const double length = 0.15 * std::sqrt(10.0 * 10 + 20 * 20 + 30 * 30);
        const QPoint head = onScreen(w, 10 + 0.8 * length, 10, 15), beyond = onScreen(w, 10 + 1.6 * length, 10, 15);
        QVERIFY2(pixelsNear(w, head, violet) >= 4, qPrintable(QString::number(pixelsNear(w, head, violet))));
        QCOMPARE(pixelsNear(w, beyond, violet), 0);
        if (!screenshot.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-markers.png");
        }
        // Selected in the tree: lit in ember, the others not.
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        const QPoint face = onScreen(w, 10, 5, 22);  // on face 2, off the arrow
        QVERIFY(!emberAt(w, face));
        tree->setCurrentItem(findItem(tree, "Displacement: Pulled"));
        QVERIFY(pixelsNear(w, head, emberish) >= 4);
        QCOMPARE(pixelsNear(w, head, violet), 0);
        // And the face it acts on lit with it (step 9 of the redesign).
        if (!screenshot.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-selected.png");
        }
        QVERIFY(emberAt(w, face));
        // A force pushing into the face: its tip on the face, the arrow
        // outside the box (from x = 10 + length to 10).
        QString error;
        QVERIFY(!gf::core::addItem(w.study().folder, "step:0",
                                   QJsonObject{{"group", "Pulled"}, {"force", QJsonObject{{"x", -50}}}}, &error).isEmpty());
        QVERIFY(w.openStudy(w.study().folder));
        const QPoint tail = onScreen(w, 10 + 0.3 * length, 10, 15);
        // A force's yellow (235, 200, 40), however lit: red and green well
        // over blue, near each other (not ember's orange).
        auto yellow = [](const QColor &c) {
            return c.red() > c.blue() + 60 && c.green() > c.blue() + 50 && c.green() > 0.7 * c.red();
        };
        QVERIFY2(pixelsNear(w, tail, yellow) >= 2, qPrintable(QString::number(pixelsNear(w, tail, yellow))));
    }

    void a_force_along_a_picked_edge()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QTemporaryDir dir;
        const QString folder = boxStudy(dir);
        QVERIFY(w.openStudy(folder));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 5, 22));
        QCOMPARE(propertyValue(props, "Picked"), QString("face 2"));
        QTest::mouseClick(props->findChild<QToolButton *>("kind:force"), Qt::LeftButton);
        // Edge: the view waits for an edge, and says so.
        QTest::mouseClick(props->findChild<QToolButton *>("dir:edge"), Qt::LeftButton);
        QCOMPARE(props->findChild<QLabel *>("direction")->text(), QString("Click an edge of the model."));
        QVERIFY2(w.statusBar()->currentMessage().contains("Click an edge"), qPrintable(w.statusBar()->currentMessage()));
        if (!screenshot.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-edges.png");
        }
        // The top edge of face 2 (x = 10, z = 30) runs along y.
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 10, 30));
        const QString along = props->findChild<QLabel *>("direction")->text();
        QVERIFY2(QRegularExpression("^along edge \\d+: x 0, y -?1, z 0$").match(along).hasMatch(), qPrintable(along));
        QCOMPARE(propertyValue(props, "Picked"), QString("face 2"));  // the faces stay picked
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "50");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QString error;
        const gf::core::Study s = gf::core::readStudy(folder, &error);
        const QJsonObject entry = gf::core::itemEntry(s.setupJson, "load:0:1");
        QVERIFY2(entry["direction"].toString().startsWith("along edge "), qPrintable(entry["direction"].toString()));
        const QJsonObject f = entry["force"].toObject();
        QCOMPARE(f.keys(), QStringList({"y"}));
        QCOMPARE(std::abs(f["y"].toDouble()), 50.0);
    }

    void the_mesh_size_edited_remeshes_and_nonsense_is_refused()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Mesh"));
        auto *size = w.findChild<QWidget *>("properties")->findChild<QLineEdit *>("edit:maxSize");
        QVERIFY(size);
        size->selectAll();
        QTest::keyClicks(size, "lots");
        clickLaidOut(w.findChild<QWidget *>("properties")->findChild<QPushButton *>("apply"));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
            "Problem: Cannot apply: \"lots\" is not a number"));
        size->selectAll();
        QTest::keyClicks(size, "4");
        clickLaidOut(w.findChild<QWidget *>("properties")->findChild<QPushButton *>("apply"));
        QVERIFY(w.meshing());  // the recipe changed: meshed again
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(findItem(tree, "Mesh")->text(1).endsWith("ready for a solver"));
    }

    void run_waits_for_the_mesh()
    {
        MainWindow w;
        w.show();
        auto *run = w.findChild<QAction *>("run");
        QVERIFY(run && !run->isEnabled());
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QVERIFY(!run->isEnabled());  // meshing
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QTRY_VERIFY(run->isEnabled());
    }

    void a_solve_runs_from_the_window_and_says_its_progress()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *job = w.findChild<QPlainTextEdit *>("job");
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("100%  step 1, increment 1"), 60000);
        // The Job dock came to the front without taking the view's room.
        QVERIFY2(w.findChild<QDockWidget *>("jobDock")->height() < 300,
                 qPrintable(QString::number(w.findChild<QDockWidget *>("jobDock")->height())));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QCOMPARE(findItem(tree, "Results")->text(1), QString("run 1, solved by CalculiX Version 2.23"));
        QVERIFY(QFileInfo(QDir(dir.path()).filePath("box-tension/steps/solve/runs/1/results/results.vtkhdf")).isFile());
        QVERIFY(w.findChild<QAction *>("run")->isEnabled() && !w.findChild<QAction *>("stop")->isEnabled());
        // A second run keeps the first (every run's outputs kept).
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 2)"), 60000);
        QVERIFY(QDir(QDir(dir.path()).filePath("box-tension/steps/solve/runs/1")).exists());
        // The Deck dock shows the deck the toolkit wrote for the run.
        auto *deck = w.findChild<QPlainTextEdit *>("deck");
        QVERIFY2(deck->toPlainText().contains("*STEP"), qPrintable(deck->toPlainText().left(200)));
        QVERIFY(w.findChild<QDockWidget *>("deckDock")->windowTitle().contains("run 2"));
        // Properties, showing the study, says the run that just finished
        // (seen by David: "none yet" after run 1 had solved).
        QCOMPARE(propertyValue(w.findChild<QWidget *>("properties"), "Runs"), QString("latest: run 2"));
    }

    // The residuals drawn in the Job dock as the solve says them, beside
    // its lines (as foamMonitor -l, Fluent and CfdOF draw them): the
    // plastic box, solved by ccx's own files for it, its .cvg's force
    // residual, 100 iterations over 50 increments.
    void the_residuals_are_drawn_in_the_job_dock_as_they_come()
    {
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/box-plastic");
        qputenv("FAKE_CCX_JOB", "tension");
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("plastic");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/box.step", 5, &error), qPrintable(error));
        QDir(study).mkpath("materials");
        for (const char *f : {"tensense-ro.FCMat", "tensense-ro-plastic.inp"})
            QVERIFY(QFile::copy(QString(GF_FIXTURES) + "/calculix/box-plastic/materials/" + f,
                                study + "/materials/" + f));
        QFile setupFile(QString(GF_FIXTURES) + "/calculix/box-plastic/tension.json"), studyFile(study + "/study.json");
        QVERIFY(setupFile.open(QIODevice::ReadOnly) && studyFile.open(QIODevice::ReadOnly));
        QJsonObject root = QJsonDocument::fromJson(studyFile.readAll()).object();
        root["setup"] = QJsonDocument::fromJson(setupFile.readAll()).object()["setup"];
        studyFile.close();
        QVERIFY(studyFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        studyFile.write(QJsonDocument(root).toJson());
        studyFile.close();
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *plot = w.findChild<gf::gui::MetricPlot *>("jobPlot");
        QVERIFY(plot && !plot->isVisible());  // nothing to draw before a run
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QVERIFY(plot->isVisible());
        QCOMPARE(plot->series().size(), size_t(1));
        QCOMPARE(plot->series()[0].name, QString("force residual"));
        QCOMPARE(plot->series()[0].values.size(), size_t(100));
        QCOMPARE(plot->series()[0].values.front(), 0.6952);
        // The lines say each value too, as the run's log keeps them.
        QVERIFY(w.findChild<QPlainTextEdit *>("job")->toPlainText().contains(
            "force residual: 0.6952 (step 1, increment 1, iteration 1)"));
        if (!screenshot.isEmpty()) {
            w.resize(1500, 950);
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-residuals.png");
        }
        // A second run starts its plot afresh.
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 2)"), 60000);
        QCOMPARE(plot->series()[0].values.size(), size_t(100));
        qunsetenv("FAKE_CCX_JOB");
    }

    // A flow over time: its table drawn in a tab of its own, the time shown
    // marked, a click on the plot going to the nearest time kept.
    void a_flow_over_time_is_drawn_and_followed()
    {
        QTemporaryDir dir;
        const QString folder = QDir(dir.path()).filePath("steps/solve/runs/1/results");
        QDir().mkpath(folder);
        const QString steady = gf::test::shearFlowResults(folder);
        MainWindow w;
        w.resize(1280, 800);
        w.show();
        auto write = [](const QString &path, const QByteArray &text) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(text) == text.size();
        };
        auto *tab = w.findChild<QDockWidget *>("overTimeDock");
        auto *plot = w.findChild<gf::gui::TimePlot *>("timePlot");
        auto *label = w.findChild<QLabel *>("incrementLabel");
        QVERIFY(tab && plot && label);
        // A steady one has no such tab.
        QVERIFY(write(folder + "/results.json", R"({"solver": "hand", "trust": "solved", "flow": {"converged": true}})"));
        QVERIFY(w.showResults(steady));
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        QVERIFY(tab->isHidden());
        QCOMPARE(label->text().trimmed(), QString("steady flow"));

        const QString later = QDir(dir.path()).filePath("steps/solve/runs/2/results");
        QDir().mkpath(later);
        const QString results = gf::test::shearFlowResults(later, 3);  // at 1, 2 and 3 s
        const QByteArray said = R"({"solver": "hand", "trust": "solved", "time points": [1, 2, 3],
                                    "flow": {"over time": {"table": "results/over-time.csv"}}})";
        QVERIFY(write(later + "/results.json", said));
        QVERIFY(write(later + "/over-time.csv", "time s,pressure drop MPa,flow in mm^3/s\n0.5,1,1\n1,1,2\n1.5,1,3\n2,1,4\n"
                                                 "2.5,1,5\n3,1,6\n"));
        QVERIFY(w.showResults(results));
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        QVERIFY(!tab->isHidden());
        tab->raise();
        QCOMPARE(plot->table().rows(), size_t(6));
        QCOMPARE(plot->column(), 2);  // the drop does not change
        QTest::qWait(50);
        QTest::mouseClick(plot, Qt::LeftButton, {}, plot->at(1.9, 4).toPoint());
        QTRY_COMPARE(label->text().trimmed(), QString("2 s (time 2 of 3)"));
        QCOMPARE(plot->shown(), 1);
        QTest::mouseClick(plot, Qt::LeftButton, {}, plot->at(0.1, 4).toPoint());
        QTRY_COMPARE(plot->shown(), 0);
    }

    void a_step_not_asked_for_a_field_is_drawn_gray_and_says_so()
    {
        QTemporaryDir dir;
        const QString folder = QDir(dir.path()).filePath("steps/solve/runs/1/results"), bar = QString(GF_FIXTURES) + "/calculix/bar-increments/bar";
        QDir().mkpath(folder);
        QString error;
        gf::core::ResultsSeries s = gf::calculix::toSeries(gf::calculix::readFrd(bar + ".frd"), "bar.frd", &error);
        s.points.back().grid->GetPointData()->RemoveArray("von Mises stress (derived)");
        QVERIFY2(gf::core::writeVtkHdf(s, folder + "/results.vtkhdf", &error), qPrintable(error));
        QFile report(folder + "/results.json");
        QVERIFY(report.open(QIODevice::WriteOnly));
        report.write(R"({"solver": "hand", "trust": "solved"})");
        report.close();
        MainWindow w;
        w.show();
        QVERIFY(w.showResults(folder + "/results.vtkhdf"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        vtkRenderer *r = w.findChild<QVTKOpenGLNativeWidget *>("view")->renderWindow()->GetRenderers()->GetFirstRenderer();
        auto caption = [&] {
            auto *c = vtkTextActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(2));
            return c ? QString(c->GetInput()) : QString();
        };
        auto *colorBy = w.findChild<QComboBox *>("colourBy");
        colorBy->setCurrentText("von Mises stress (derived)");
        QTRY_VERIFY_WITH_TIMEOUT(caption().contains("its step was not asked for it"), 30000);
        QVERIFY2(caption().contains("No von Mises stress here"), qPrintable(caption()));
        if (!screenshot.isEmpty())
            w.grab().save(screenshot);
        colorBy->setCurrentText("DISP (magnitude)");
        QTRY_VERIFY_WITH_TIMEOUT(!caption().contains("not asked for"), 30000);
    }

    // A flow's quick look (docs/flow-quick-look.md): a slice through the
    // fluid in the field's colors and the velocity's arrows on it, moved
    // across x, y or z and along it; the caption saying where it lies and
    // the arrows' scale. The flow known by hand: velocity (0, 0, y).
    void a_flows_slice_and_arrows_are_shown_and_moved()
    {
        QTemporaryDir dir;
        const QString folder = QDir(dir.path()).filePath("steps/solve/runs/1/results");
        QDir().mkpath(folder);
        const QString results = gf::test::shearFlowResults(folder);
        QFile report(QDir(folder).filePath("results.json"));
        QVERIFY(report.open(QIODevice::WriteOnly));
        report.write(R"({"solver": "hand", "trust": "solved"})");
        report.close();
        MainWindow w;
        w.show();
        QVERIFY(w.showResults(results));
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        auto *slice = w.findChild<QAction *>("slice");
        auto *arrows = w.findChild<QAction *>("arrows");
        auto *axis = w.findChild<QComboBox *>("sliceAxis");
        auto *position = w.findChild<QSlider *>("slicePosition");
        QVERIFY(slice && arrows && axis && position);
        QVERIFY(slice->isEnabled() && !slice->isChecked() && !axis->isEnabled());
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
        QCOMPARE(r->GetActors()->GetNumberOfItems(), 2);  // the model and its edges
        // Shown with no mesh before them, whole in the view all the same: it
        // was seen from inside, 2026-12-24.
        double box[6];
        r->ComputeVisiblePropBounds(box);
        for (int corner = 0; corner < 8; ++corner) {
            r->SetWorldPoint(box[corner & 1], box[2 + (corner >> 1 & 1)], box[4 + (corner >> 2 & 1)], 1);
            r->WorldToView();
            const double *seen = r->GetViewPoint();
            QVERIFY2(std::abs(seen[0]) <= 1 && std::abs(seen[1]) <= 1,
                     qPrintable(QString("corner %1 at %2, %3").arg(corner).arg(seen[0]).arg(seen[1])));
        }
        auto caption = [&] {
            auto *c = vtkTextActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(2));
            return c ? QString(c->GetInput()) : QString();
        };
        slice->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(caption().contains("slice across"), 30000);
        QCOMPARE(r->GetActors()->GetNumberOfItems(), 4);  // the part faint, its outline, the slice, the arrows
        QVERIFY2(caption().contains("slice across x at x = 5 mm; arrows: the velocity, the longest 20 mm/s"),
                 qPrintable(caption()));
        QVERIFY(axis->isEnabled() && position->isEnabled() && arrows->isEnabled() && arrows->isChecked());
        // A flow's controls in place of the shape's (it has none), and the
        // row whole at the smallest size the window is held to.
        QVERIFY(!w.findChild<QDoubleSpinBox *>("deformFactor")->isVisible() && axis->isVisible());
        w.resize(1280, 720);
        QTest::qWait(50);
        if (w.size() == QSize(1280, 720)) {
            auto *stepBar = w.findChild<QToolBar *>("stepToolbar");
            auto *resultsBar = w.findChild<QToolBar *>("resultsToolbar");
            QVERIFY2(stepBar->width() >= stepBar->sizeHint().width(), qPrintable(QString::number(stepBar->width())));
            QVERIFY2(resultsBar->width() >= resultsBar->sizeHint().width(),
                     qPrintable(QString::number(resultsBar->width())));
        }
        axis->setCurrentIndex(2);
        QTRY_VERIFY_WITH_TIMEOUT(caption().contains("slice across z at z = 15 mm"), 30000);
        position->setValue(25);
        QTRY_VERIFY_WITH_TIMEOUT(caption().contains("at z = 7.5 mm"), 30000);
        if (!screenshot.isEmpty()) {
            // Across x, seen from the side at a slant: the arrows along z.
            axis->setCurrentIndex(0);
            QTRY_VERIFY_WITH_TIMEOUT(caption().contains("slice across x at x = 2.5 mm"), 30000);
            w.resize(1500, 950);
            QTest::qWait(500);
            w.findChild<QAction *>("pqIsometricView")->trigger();
            view->renderWindow()->Render();
            w.grab().save(screenshot.chopped(4) + "-flow-slice.png");
            axis->setCurrentIndex(2);
            QTRY_VERIFY_WITH_TIMEOUT(caption().contains("slice across z at z = 7.5 mm"), 30000);
        }
        arrows->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!caption().contains("arrows"), 30000);
        QCOMPARE(r->GetActors()->GetNumberOfItems(), 3);
        slice->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!caption().contains("slice across"), 30000);
        QCOMPARE(r->GetActors()->GetNumberOfItems(), 2);
        QVERIFY(!axis->isEnabled());
    }

    // A study meshed twice (study spec 2.1, a mesh sized by a solve's
    // error) run from the window: its first mesh and solve as ever, each
    // with its run record (2.2), then the rest of the study run by
    // gf-study run, said in the Job dock; the last solve's results shown.
    // Opened again, the mesh is up to date: read from its run, not made.
    // Wall layers asked by the study's mesh step (study spec 2.1): made as
    // the window meshes, through the same mesh worker as gf-study, and said
    // face by face in Messages.
    void a_studys_wall_layers_are_made_and_said_in_the_window()
    {
        QTemporaryDir dir;
        const QString from = QString(GF_FIXTURES) + "/studies/box-layers", study = QDir(dir.path()).filePath("box-layers");
        QDir().mkpath(study);
        for (const char *f : {"study.json", "box.step"})
            QVERIFY(QFile::copy(from + "/" + f, study + "/" + f));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("Meshed:"), 60000);
        const QString text = messages->toPlainText();
        QVERIFY2(text.contains("wedges"), qPrintable(text));
        QVERIFY2(text.contains("wall layers: face 3: 22 triangles, 1.82 asked, made\n"), qPrintable(text));
        QVERIFY(text.contains("100.0 % of the walls' area at the full thickness"));
        QVERIFY(QFile::exists(study + "/steps/mesh/runs/1/run.json"));
        QFile log(study + "/steps/mesh/runs/1/mesh.log");
        QVERIFY(log.open(QIODevice::ReadOnly) && log.readAll().contains("wall layers: face 6"));
        // Its finite-volume case: said, written in the run's folder, and
        // every file of it kept in the run's record.
        QVERIFY2(text.contains("finite-volume case: the polyhedral dual, the wall layers' prisms kept, 264 cells"),
                 qPrintable(text));
        QVERIFY(text.contains("finite-volume case: sound as OpenFOAM's checkMesh checks it, filling 6000 mm3"));
        QVERIFY(QFile::exists(study + "/steps/mesh/runs/1/case/constant/polyMesh/points"));
        QFile record(study + "/steps/mesh/runs/1/run.json");
        QVERIFY(record.open(QIODevice::ReadOnly));
        const QJsonObject outputs = QJsonDocument::fromJson(record.readAll()).object()["outputs"].toObject();
        QVERIFY(outputs.contains("case/constant/polyMesh/points") && outputs.contains("mesh"));
    }

    // gf-study run --again from the window (added 2026-12-11): a step
    // chosen under Runs, run again though up to date, by gf-study run in a
    // process of its own; its state then says the new run. The mesh is
    // repeatable, so its run 2 is the same bytes and the solve after it
    // stays as it was.
    void a_step_is_run_again_from_its_line_under_runs()
    {
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/box-force");
        qputenv("FAKE_CCX_JOB", "force");
        QTemporaryDir dir;
        const QString from = QString(GF_FIXTURES) + "/studies/box-layers", study = QDir(dir.path()).filePath("box-layers");
        QDir().mkpath(study);
        for (const char *f : {"study.json", "box.step"})
            QVERIFY(QFile::copy(from + "/" + f, study + "/" + f));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *again = w.findChild<QAction *>("runAgain");
        QVERIFY(again);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        QTreeWidgetItem *runs = findItem(tree, "Runs");
        QVERIFY(runs && runs->childCount() == 2);
        QTreeWidgetItem *mesh = runs->child(0);
        QCOMPARE(mesh->text(0), QString("mesh"));
        QTRY_COMPARE_WITH_TIMEOUT(mesh->text(1), QString("up to date (run 1)"), 30000);
        // Up to date: a green badge, as a done row of the set-up.
        QCOMPARE(mesh->data(0, Qt::UserRole + 2).toString(), QString("done"));
        QCOMPARE(mesh->foreground(0).style(), Qt::NoBrush);  // up to date: plain
        const QColor green = badgeOf(mesh);
        QVERIFY2(green.green() > green.red() && green.green() > green.blue(), qPrintable(green.name()));
        // Not offered on anything but a step under Runs.
        tree->setCurrentItem(runs);
        QVERIFY(!again->isEnabled());
        tree->setCurrentItem(mesh);
        QVERIFY(again->isEnabled());
        again->trigger();
        auto *job = w.findChild<QPlainTextEdit *>("job");
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("mesh: run 2"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        QTRY_COMPARE_WITH_TIMEOUT(mesh->text(1), QString("up to date (run 2)"), 30000);
        // Properties, showing the selected row, says the same, not what the
        // row said before the run (David's screenshot, 2026-12-14: "not run
        // yet" beside a solve just made).
        QTRY_COMPARE_WITH_TIMEOUT(propertyValue(w.findChild<QWidget *>("properties"), "Value"),
                                  QString("up to date (run 2)"), 5000);
        QVERIFY(QFile::exists(study + "/steps/mesh/runs/2/run.json"));
        QVERIFY2(job->toPlainText().contains("gf-study run --again mesh"), qPrintable(job->toPlainText()));
    }

    // Run, Check Against the Mesh (gf-study converge): its cost said first,
    // three solves beside the study, what they say in Messages and kept in
    // Properties, and told as old once the study is changed. The stand-in
    // gives every mesh the same results, so they agree.
    void a_study_is_checked_against_its_mesh_from_the_window()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *check = w.findChild<QAction *>("checkMesh");
        QVERIFY(check);
        QTRY_VERIFY_WITH_TIMEOUT(check->isEnabled(), 60000);
        const QJsonObject before = w.study().setupJson;
        QString asked;
        auto answer = [&](QMessageBox::StandardButton b) {
            asked.clear();
            QTimer::singleShot(0, &w, [&w, &asked, b] {
                if (auto *box = w.findChild<QMessageBox *>("meshCheck")) {
                    asked = box->text();
                    box->button(b)->click();
                }
            });
            check->trigger();
        };
        answer(QMessageBox::Cancel);
        QVERIFY2(asked.contains("about 11 times the elements"), qPrintable(asked));
        QVERIFY(check->isEnabled() && !QDir(study + "-mesh-check").exists());
        answer(QMessageBox::Ok);
        QVERIFY(!check->isEnabled() && !w.findChild<QAction *>("run")->isEnabled());
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("Against the mesh, largest displacement: ")
                                     || messages->toPlainText().contains("The check against the mesh failed"),
                                 120000);
        QVERIFY2(messages->toPlainText().contains("the same on all three meshes"),
                 qPrintable(messages->toPlainText() + w.findChild<QPlainTextEdit *>("job")->toPlainText()));
        QVERIFY(check->isEnabled());
        // Nothing of the study's own touched; the three beside it.
        QCOMPARE(w.study().setupJson, before);
        QVERIFY(QFileInfo(study + "-mesh-check/mesh-3/study.json").isFile());
        // Kept: in the Results' Properties, and as old once changed.
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto said = [&] {
            tree->setCurrentItem(findItem(tree, "Results"));
            auto *label = w.findChild<QWidget *>("properties")->findChild<QLabel *>("meshCheckSaid");
            return label ? label->text() : QString();
        };
        QVERIFY2(said().startsWith("largest displacement: "), qPrintable(said()));
        if (!screenshot.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(screenshot.chopped(4) + "-mesh-check.png");
        }
        QString error;
        QVERIFY2(gf::core::editStudy(study, "mesh:mesh", {{"maxSize", 4.0}}, &error), qPrintable(error));
        QVERIFY(w.openStudy(study));
        QVERIFY2(said().startsWith("Checked before the study was changed:"), qPrintable(said()));
    }

    // Run, Quick Look (gf-study look): solved beside the study and shown,
    // told for what it is wherever it is seen, until the study's own solve.
    void a_quick_look_is_never_taken_for_the_studys_own_solve()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *look = w.findChild<QAction *>("quickLook");
        QVERIFY(look);
        QTRY_VERIFY2_WITH_TIMEOUT(look->isEnabled(), qPrintable(look->toolTip()), 30000);
        const QJsonObject before = w.study().setupJson;
        look->trigger();
        QVERIFY(!look->isEnabled() && !w.findChild<QAction *>("run")->isEnabled());
        auto caption = [&] {
            vtkRenderer *r = w.findChild<QVTKOpenGLNativeWidget *>("view")->renderWindow()->GetRenderers()->GetFirstRenderer();
            auto *c = vtkTextActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(2));
            return c ? QString(c->GetInput()) : QString();
        };
        auto *hint = w.findChild<QLabel *>("nextStep");
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_VERIFY2_WITH_TIMEOUT(caption().contains("QUICK LOOK: elements twice as large"),
                                  qPrintable(caption() + "\n" + w.findChild<QPlainTextEdit *>("messages")->toPlainText()
                                             + w.findChild<QPlainTextEdit *>("job")->toPlainText()), 30000);
        QVERIFY2(hint->text().startsWith("This is a quick look"), qPrintable(hint->text()));
        QCOMPARE(findItem(tree, "Results")->text(1), QString("a quick look, coarse"));
        QVERIFY(look->isEnabled());
        if (!screenshot.isEmpty()) {
            QTest::qWait(500);
            w.grab().save(screenshot.chopped(4) + "-look.png");
        }
        // Nothing of the study's own touched.
        QCOMPARE(w.study().setupJson, before);
        QVERIFY(!QFile::exists(study + "/steps/solve") && QFile::exists(study + "-look/steps/solve/runs/1/run.json"));
        w.findChild<QAction *>("run")->trigger();
        QTRY_VERIFY2_WITH_TIMEOUT(hint->text().startsWith("Run 1 solved"), qPrintable(hint->text()), 30000);
        QTRY_VERIFY_WITH_TIMEOUT(!caption().contains("QUICK LOOK") && caption().contains("run 1"), 10000);
    }

    // Run, Parameter Study (gf-study sweep): what varies chosen in its dock,
    // the cases counted as they are typed, solved beside the study, listed
    // and drawn; a case opened and the way back; told as old once the study
    // is changed.
    void a_study_is_solved_over_a_range_of_values_from_the_window()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        const QJsonObject before = w.study().setupJson;
        w.findChild<QAction *>("parameterStudy")->trigger();
        auto *panel = w.findChild<QWidget *>("sweepPanel");
        QTRY_VERIFY(panel && panel->isVisible());
        auto *run = panel->findChild<QPushButton *>("sweepRun");
        auto *count = panel->findChild<QLabel *>("sweepCount");
        QVERIFY(!run->isEnabled());
        clickLaidOut(panel->findChild<QPushButton *>("sweepAdd"));
        clickLaidOut(panel->findChild<QPushButton *>("sweepAdd"));
        const auto what = panel->findChildren<QComboBox *>("sweepWhat");
        const auto values = panel->findChildren<QLineEdit *>("sweepValues");
        QVERIFY(what.size() == 2 && values.size() == 2);
        // The load first, of what may vary; then another, not the same.
        QVERIFY2(what[0]->currentText().contains("Pulled, x"), qPrintable(what[0]->currentText()));
        QVERIFY(what[1]->currentIndex() != what[0]->currentIndex());
        const int stiffness = what[1]->findText("Steel, Young's modulus");
        QVERIFY(stiffness >= 0);
        what[1]->setCurrentIndex(stiffness);
        values[0]->setText("0.01, 0.02, 0.03");
        QVERIFY2(!run->isEnabled() && count->text().contains("Steel Young's modulus: no values yet"), qPrintable(count->text()));
        values[1]->setText("100000 to 200000 in 2");
        QCOMPARE(count->text(), QString("6 cases"));
        QVERIFY(run->isEnabled());
        clickLaidOut(run);
        QVERIFY(!run->isEnabled() && w.findChild<QAction *>("stop")->isEnabled());
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("The parameter study: 6 of 6 cases solved")
                                     || messages->toPlainText().contains("The parameter study failed"), 120000);
        QVERIFY2(messages->toPlainText().contains("6 of 6"), qPrintable(w.findChild<QPlainTextEdit *>("job")->toPlainText()));
        QCOMPARE(w.study().setupJson, before);
        auto *table = panel->findChild<QTableWidget *>("sweepTable");
        QCOMPARE(table->rowCount(), 6);
        QVERIFY2(table->item(5, 5)->text() == "solved", qPrintable(table->item(5, 5)->text()));
        auto *plot = panel->findChild<gf::gui::SweepPlot *>("sweepPlot");
        QCOMPARE(int(plot->series().size()), 2);
        // A point clicked chooses its case's line.
        QTRY_VERIFY(plot->height() > 60);
        // (The stand-in gives every case the same: case 6's point is on 5's.)
        QTest::mouseClick(plot, Qt::LeftButton, {}, plot->pointOf(5).toPoint());
        QCOMPARE(table->currentRow(), 4);
        table->selectRow(5);
        if (!screenshot.isEmpty()) {
            w.resizeDocks({w.findChild<QDockWidget *>("sweepDock")}, {300}, Qt::Vertical);
            QTest::qWait(300);
            w.grab().save(screenshot.chopped(4) + "-sweep.png");
        }
        // The case opened, with its own value; and back.
        clickLaidOut(panel->findChild<QPushButton *>("sweepOpen"));
        QVERIFY2(w.study().folder.endsWith("-sweep/cases/006"), qPrintable(w.study().folder));
        QCOMPARE(w.study().setup.steps[0].loads[0].displacement.x.value_or(0), 0.03);
        QCOMPARE(table->rowCount(), 6);
        QCOMPARE(plot->chosenCase(), 6);  // still ringed
        auto *back = panel->findChild<QPushButton *>("sweepBack");
        QVERIFY(back->isVisibleTo(panel));
        clickLaidOut(back);
        QCOMPARE(QDir(w.study().folder).absolutePath(), QDir(study).absolutePath());
        QVERIFY(!back->isVisibleTo(panel));
        auto *old = panel->findChild<QLabel *>("sweepOld");
        QVERIFY(!old->isVisibleTo(panel));
        QString error;
        QVERIFY2(gf::core::editStudy(study, "mesh:mesh", {{"maxSize", 4.0}}, &error), qPrintable(error));
        QVERIFY(w.openStudy(study));
        QVERIFY(old->isVisibleTo(panel));
        // The plan is kept: another window has it as it was.
        MainWindow again;
        QVERIFY(again.openStudy(study));
        const auto kept = again.findChild<QWidget *>("sweepPanel")->findChildren<QLineEdit *>("sweepValues");
        QVERIFY(kept.size() == 2 && kept[0]->text() == "0.01, 0.02, 0.03" && kept[1]->text() == "100000, 200000");
    }

    // Parameter Study, Train a Model (gf-study train, its Python stood in
    // for): offered once there is enough to learn from; the model taken up
    // by the Prediction dock, with the error it showed; and a force along -x
    // can be asked for.
    void a_model_is_trained_from_the_window()
    {
        QTemporaryDir dir;
        const QString study = boxStudy(dir), sweep = gf::core::sweepFolder(study), made = dir.filePath("made");
        auto read = [](const QString &path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        };
        auto write = [](const QString &path, const QJsonObject &o) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(QJsonDocument(o).toJson()) > 0;
        };
        const QString fingerprint = gf::core::studyFingerprint(study, read(study + "/study.json"));
        const QJsonObject pull{{"name", "pull"}, {"item", "load:0:0"}, {"field", "x"}};
        auto cases = [&](int solved, const QJsonObject &parameter) {
            QJsonArray list;
            for (int k = 1; k <= 12; ++k)
                list.append(QJsonObject{{"case", k}, {"folder", QString("cases/%1").arg(k)},
                                        {"state", k <= solved ? "solved" : "failed"}, {"parameters", QJsonObject{{"pull", k}}}});
            return write(sweep + "/sweep.json", {{"format", "gridforge-sweep"}, {"version", "1.0"}, {"fingerprint", fingerprint},
                                                 {"plan", QJsonObject{{"parameters", QJsonArray{parameter}}}}, {"cases", list}});
        };
        // What the training will give: the plate's model as one of this study.
        QDir().mkpath(sweep);
        QDir().mkpath(made);
        const QString plate = QString(GF_EXAMPLES) + "/plate-hole-model/model";
        for (const char *f : {"mesh.vtu", "arrays.bin"})
            QVERIFY(QFile::copy(plate + "/" + f, made + "/" + f));
        QJsonObject model = read(plate + "/model.json");
        double usual = 0;
        QString error;
        for (const auto &v : gf::core::studyVariables(gf::core::readStudy(study, &error)))
            if (v.item == "load:0:0" && v.field == "x")
                usual = v.value;
        model["study fingerprint"] = fingerprint;
        model["parameters"] = QJsonArray{QJsonObject{{"name", "pull"}, {"unit", "mm"}, {"range", QJsonArray{-10, 10}},
                                                     {"usual", usual}, {"study", pull}}};
        model["factors"] = QJsonArray();
        model["cases"] = QJsonArray() << QJsonArray{0.5};
        QVERIFY(write(made + "/model.json", model));

        qputenv("GF_PYTHON3", GF_FAKE_PYTHON);
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("parameterStudy")->trigger();
        auto *panel = w.findChild<gf::gui::SweepPanel *>();
        QTRY_VERIFY(panel->isVisible());
        auto *train = panel->findChild<QPushButton *>("sweepTrain");
        QVERIFY2(!train->isEnabled() && train->toolTip().contains("there are 0"), qPrintable(train->toolTip()));
        QVERIFY(cases(9, pull));
        panel->reload();
        QVERIFY2(!train->isEnabled() && train->toolTip().contains("there are 9"), qPrintable(train->toolTip()));
        QVERIFY(cases(12, {{"name", "pull"}, {"geometry", "part"}, {"constant", "r"}}));
        panel->reload();
        QVERIFY2(train->isEnabled(), qPrintable(train->toolTip()));  // a dimension too
        QVERIFY(cases(12, pull));
        panel->reload();
        QVERIFY2(train->isEnabled(), qPrintable(train->toolTip()));

        // Refused by the trainer: its reason in the Job dock.
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        clickLaidOut(train);
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("No model was trained (exit code 2)"), 30000);
        QTRY_VERIFY(w.findChild<QPlainTextEdit *>("job")->toPlainText().contains("a case has no stress"));

        qputenv("FAKE_MODEL", made.toLocal8Bit());
        QTRY_VERIFY(train->isEnabled());
        clickLaidOut(train);
        QTRY_VERIFY2_WITH_TIMEOUT(
            messages->toPlainText().contains("The model is trained; its peak von Mises stress was 0.48 % off on average, 0.95 % at worst, on 24 "
                                                "solves it had not seen"),
            qPrintable(messages->toPlainText() + "\n" + w.findChild<QPlainTextEdit *>("job")->toPlainText()), 30000);
        qunsetenv("FAKE_MODEL");
        qunsetenv("GF_PYTHON3");
        QVERIFY(QFile::exists(sweep + "/models/1/model.json"));
        auto *predict = w.findChild<gf::gui::PredictPanel *>();
        QTRY_VERIFY(predict->isVisible());
        const QString said = predict->findChild<QLabel *>("predictModel")->text();
        QVERIFY2(said.contains("0.48 % off on average, 0.95 % at worst"), qPrintable(said));
        auto *ask = predict->findChild<QPushButton *>("predictRun");
        QTRY_VERIFY(ask->isEnabled());
        auto *value = predict->findChild<QLineEdit *>("predictValue");
        value->setText("-5");
        QVERIFY2(ask->isEnabled(), "-5 is asked");
        value->setText("five");
        QVERIFY(!ask->isEnabled());
        // The study changed: its cases, and a model of them, are of another.
        QVERIFY2(gf::core::editStudy(study, "mesh:mesh", {{"maxSize", 4.0}}, &error), qPrintable(error));
        QVERIFY(w.openStudy(study));
        QVERIFY2(!train->isEnabled() && train->toolTip().contains("changed since"), qPrintable(train->toolTip()));
    }

    // A dimension of the part varied: a Gmsh script's constants offered
    // beside the study's own values, and a script with none refused in words.
    // A trained model asked in place of a solve (examples/plate-hole-model):
    // everywhere it is shown it is said to be a prediction; outside its
    // range, and of another study, that is said too. The solve that checks
    // it is run for real when GF_REAL_CCX names a ccx (and Gmsh is there);
    // else its table is stood in for.
    void a_prediction_is_never_taken_for_a_solve()
    {
        QTemporaryDir dir;
        const QString from = QString(GF_EXAMPLES) + "/plate-hole-model", study = QDir(dir.path()).filePath("study");
        QDir().mkpath(study);
        QDir().mkpath(QDir(dir.path()).filePath("model"));
        for (const char *f : {"study/study.json", "study/platehole.step", "model/model.json", "model/mesh.vtu",
                              "model/arrays.bin", "model/plate.geo"})
            QVERIFY(QFile::copy(from + "/" + f, dir.path() + "/" + f));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 120000);
        w.findChild<QAction *>("predict")->trigger();
        auto *panel = w.findChild<QWidget *>("predictPanel");
        QTRY_VERIFY(panel && panel->isVisible());
        // Found beside the study, at the study's own values.
        QVERIFY(panel->findChild<QLabel *>("predictModel")->text().contains("plate with a hole, trained on 96 CalculiX"));
        std::map<QString, QLineEdit *> value;
        for (QLineEdit *e : panel->findChildren<QLineEdit *>("predictValue"))
            value[e->property("input").toString()] = e;
        QCOMPARE(int(value.size()), 4);
        QCOMPARE(value["force"]->text(), QString("2500"));
        auto *ask = panel->findChild<QPushButton *>("predictRun");
        auto *solve = panel->findChild<QPushButton *>("predictSolve");
        auto *said = panel->findChild<QLabel *>("predictSaid");
        auto *state = panel->findChild<QLabel *>("predictState");
        QVERIFY2(ask->isEnabled() && !solve->isEnabled() && !state->isVisibleTo(panel),
                 qPrintable(QString("%1 %2 %3").arg(ask->isEnabled()).arg(solve->isEnabled()).arg(state->text())));
        value["radius"]->setText("wide");
        QVERIFY(!ask->isEnabled() && state->text() == "radius: a number");
        value["radius"]->setText("2.2");
        value["thickness"]->setText("4.4");
        clickLaidOut(ask);
        QTRY_VERIFY_WITH_TIMEOUT(said->text().contains("give or take"), 30000);
        QVERIFY2(said->text().startsWith("PREDICTION, not solved") && said->text().contains("inside its range"),
                 qPrintable(said->text()));
        auto *colour = w.findChild<QComboBox *>("colourBy");
        QTRY_VERIFY_WITH_TIMEOUT(colour && colour->findText("von Mises stress, standard deviation (predicted)") >= 0, 30000);
        QVERIFY(w.findChild<QLabel *>("nextStep")->text().startsWith("This is a prediction, not a solve."));
        QVERIFY(w.findChild<QLabel *>("incrementLabel")->text().contains("prediction, not solved"));
        if (!screenshot.isEmpty()) {
            QTest::qWait(500);
            w.grab().save(screenshot.chopped(4) + "-predict.png");
        }
        // Outside: it answers, with no give or take.
        value["radius"]->setText("5");
        QVERIFY(state->isVisibleTo(panel) && state->text().contains("how far off is not known"));
        clickLaidOut(ask);
        QTRY_VERIFY_WITH_TIMEOUT(said->text().contains("OUTSIDE its range: radius 5 mm"), 30000);
        QVERIFY(!said->text().contains("give or take"));
        // Each kept, the first not written over: the window shows it still,
        // and Windows refuses (its CI found this, 2026-12-23).
        for (const char *n : {"1", "2"})
            QVERIFY(QFile::exists(study + "-prediction/" + n + "/results/results.vtkhdf"));
        value["radius"]->setText("2.2");
        QTRY_VERIFY_WITH_TIMEOUT(ask->isEnabled(), 30000);
        clickLaidOut(ask);
        QTRY_VERIFY_WITH_TIMEOUT(said->text().contains("give or take") && solve->isEnabled(), 30000);
        // Solved, and set against the prediction.
        auto *against = panel->findChild<QLabel *>("predictAgainst");
        QVERIFY(!against->isVisibleTo(panel));
        const bool real = qEnvironmentVariableIsSet("GF_REAL_CCX");
        const QString solved = study + "-prediction/solved";
        // The model's part is drawn by a Gmsh script, which can run any
        // program: asked about once, before the first solve.
        qputenv("GF_TRUSTED_TOOLKITS", dir.filePath("trusted.json").toLocal8Bit());
        int asked = 0;
        QTimer answer;
        connect(&answer, &QTimer::timeout, this, [&asked] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (box && box->objectName() == "trustToolkit") {
                ++asked;
                box->button(QMessageBox::Ok)->click();
            }
        });
        answer.start(50);
        if (real) {
            const QByteArray was = qgetenv("GF_CCX");
            qputenv("GF_CCX", qgetenv("GF_REAL_CCX"));
            clickLaidOut(solve);
            QTRY_VERIFY_WITH_TIMEOUT(against->isVisibleTo(panel), 180000);
            qputenv("GF_CCX", was);
            qInfo("%s", qPrintable(against->text()));
        } else {
            qputenv("GF_GMSH", "/no/such/gmsh");
            clickLaidOut(solve);
            QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
                                         "What was predicted could not be solved"), 60000);
            qunsetenv("GF_GMSH");
            QVERIFY(!against->isVisibleTo(panel));
            QVERIFY(QFile::exists(solved + "/plan.json"));
            QFile f(solved + "/sweep.json");
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"({"format": "gridforge-sweep", "version": "1.0", "plan": {"parameters": [{"name": "radius"},
                {"name": "thickness"}, {"name": "force"}, {"name": "Young's modulus"}]},
                "cases": [{"case": 1, "folder": "cases/001", "state": "solved", "parameters": {"radius": 2.2,
                "thickness": 4.4, "force": 2500, "Young's modulus": 210000}, "results":
                {"largest von Mises stress": {"value": 361.122, "unit": "MPa"}}}]})");
            f.close();
            w.findChild<gf::gui::PredictPanel *>()->reload();
        }
        QVERIFY2(against->text().startsWith("Solved: ") && against->text().contains("largest von Mises stress 361.1"),
                 qPrintable(against->text()));
        if (real)
            QVERIFY(w.findChild<QLabel *>("nextStep")->text().contains("Open the Solved One"));
        QCOMPARE(asked, 1);
        qunsetenv("GF_TRUSTED_TOOLKITS");
        if (!screenshot.isEmpty())
            w.grab().save(screenshot.chopped(4) + "-predict-solved.png");
        // Another study than it was trained on: not asked.
        QString error;
        QVERIFY2(gf::core::editStudy(study, "material:Steel", {{"PoissonRatio", 0.4}}, &error), qPrintable(error));
        QVERIFY(w.openStudy(study));
        QVERIFY(!ask->isEnabled() && state->text().contains("trained on another study"));
        QVERIFY(!said->isVisibleTo(panel));
    }

    // FreeCAD takes seconds to read a file: the window goes on meanwhile.
    void a_dimension_of_the_part_is_offered_from_its_freecad_file()
    {
        qputenv("GF_FREECADCMD", GF_FAKE_FREECADCMD);
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        const QString file = QDir(dir.path()).filePath("box.FCStd");
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        MainWindow w;
        QVERIFY(w.openStudy(study));
        auto *panel = w.findChild<gf::gui::SweepPanel *>();
        QVERIFY(panel->addScript(file));
        auto *button = panel->findChild<QPushButton *>("sweepScript");
        QCOMPARE(button->text(), QString("Reading box.FCStd..."));
        QVERIFY(!button->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(button->isEnabled(), 20000);
        panel->findChild<QPushButton *>("sweepAdd")->click();
        auto *what = panel->findChild<QComboBox *>("sweepWhat");
        QVERIFY2(what && what->findText("VarSet.length, in box.FCStd") >= 0,
                 qPrintable(w.findChild<QPlainTextEdit *>("messages")->toPlainText()));
        what->setCurrentIndex(what->findText("VarSet.length, in box.FCStd"));
        QCOMPARE(panel->findChild<QTableWidget *>("sweepPlan")->item(0, 1)->text(), QString("10 mm"));
        panel->findChild<QLineEdit *>("sweepValues")->setText("8, 12");
        QString error;
        const gf::core::Sweep plan = panel->plan(&error);
        QVERIFY2(error.isEmpty() && plan.parameters.size() == 1, qPrintable(error));
        QCOMPARE(plan.parameters[0].name, QString("length"));
        QCOMPARE(plan.parameters[0].constant, QString("VarSet.length"));
        // A kept plan is on screen at once, its value now once FreeCAD has said it.
        QVERIFY(QDir().mkpath(study + "-sweep"));
        QFile kept(study + "-sweep/plan.json");
        QVERIFY(kept.open(QIODevice::WriteOnly));
        gf::core::Sweep still = plan;
        still.nearest = false;  // words the panel has no fields for
        kept.write(QJsonDocument(gf::core::sweepJson(still)).toJson());
        kept.close();
        MainWindow again;
        QVERIFY(again.openStudy(study));
        auto *same = again.findChild<gf::gui::SweepPanel *>();
        QCOMPARE(same->plan(&error).parameters.size(), size_t(1));
        QVERIFY(!same->plan(&error).nearest);
        QTRY_COMPARE_WITH_TIMEOUT(same->findChild<QTableWidget *>("sweepPlan")->item(0, 1)->text(), QString("10 mm"),
                                  20000);
        qunsetenv("GF_FREECADCMD");
    }

    void a_dimension_of_the_part_is_offered_from_its_script()
    {
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        auto script = [&](const char *name, const QByteArray &text) {
            QFile f(QDir(dir.path()).filePath(name));
            if (f.open(QIODevice::WriteOnly))
                f.write(text);
            return f.fileName();
        };
        MainWindow w;
        QVERIFY(w.openStudy(study));
        auto *panel = w.findChild<gf::gui::SweepPanel *>();
        QVERIFY(!panel->addScript(script("fixed.geo", "r = 2;\n")));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
            "fixed.geo sets no dimension that can be varied"));
        QVERIFY(panel->addScript(script("box.geo", "DefineConstant[ long = 10 ];\nBox(1) = {0, 0, 0, long, 20, 30};\n")));
        panel->findChild<QPushButton *>("sweepAdd")->click();
        auto *what = panel->findChild<QComboBox *>("sweepWhat");
        QVERIFY(what && what->findText("long, in box.geo") >= 0);
        what->setCurrentIndex(what->findText("long, in box.geo"));
        QCOMPARE(panel->findChild<QTableWidget *>("sweepPlan")->item(0, 1)->text(), QString("10"));
        panel->findChild<QComboBox *>("sweepCases")->setCurrentIndex(2);
        panel->findChild<QSpinBox *>("sweepSample")->setValue(40);
        panel->findChild<QLineEdit *>("sweepValues")->setText("8, 9");
        auto *count = panel->findChild<QLabel *>("sweepCount");
        QVERIFY2(count->text().contains("sampled cases take a range"), qPrintable(count->text()));
        panel->findChild<QLineEdit *>("sweepValues")->setText("8 to 12");
        QCOMPARE(count->text(), QString("40 cases"));
        // A plan written by hand keeps the names it gives.
        QVERIFY(QDir().mkpath(study + "-sweep"));
        script("box-tension-sweep/plan.json", R"({"format": "gridforge-parameter-study", "version": "1.0",
            "study": "../box-tension", "parameters": [{"name": "length", "geometry": "part", "script": "../box.geo",
            "constant": "long", "values": [8, 12]}]})");
        MainWindow again;
        QVERIFY(again.openStudy(study));
        auto *kept = again.findChild<gf::gui::SweepPanel *>();
        QString error;
        const gf::core::Sweep plan = kept->plan(&error);
        QVERIFY2(error.isEmpty() && plan.parameters.size() == 1, qPrintable(error));
        QCOMPARE(plan.parameters[0].name, QString("length"));
        QCOMPARE(plan.parameters[0].script, QString("../box.geo"));
    }

    // Run, Refine by Error (gf-study refine, core/Refine): the target asked,
    // the passes run in a process with their lines in the Job dock, and the
    // study read again, so that the refined solve's results are the ones
    // shown. The stand-in ccx answers with the cantilever's bending
    // (cantilever-te10): 660 of 1025 nodes over the 2.5 % asked, so a pass is added;
    // its solve gives the same peak, so the peak has settled.
    void a_study_is_refined_by_its_error_from_the_window()
    {
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/cantilever-te10");
        qputenv("FAKE_CCX_JOB", "cantilever");
        QTemporaryDir dir;
        const QString from = QString(GF_FIXTURES) + "/studies/box-sized", study = QDir(dir.path()).filePath("box-sized");
        QDir().mkpath(study);
        for (const char *f : {"study.json", "box.step", "Zx3.vtp"})
            QVERIFY(QFile::copy(from + "/" + f, study + "/" + f));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *refine = w.findChild<QAction *>("refine");
        QVERIFY(refine);
        QTRY_VERIFY_WITH_TIMEOUT(refine->isEnabled(), 60000);
        // The target, asked: 5 % offered, 2.5 typed.
        bool asked = false;
        QTimer::singleShot(0, &w, [&] {
            auto *d = w.findChild<QInputDialog *>("refineTarget");
            asked = d && d->doubleValue() == 5;
            if (d) {
                d->setDoubleValue(2.5);
                d->accept();
            }
        });
        refine->trigger();
        QVERIFY(asked);
        QVERIFY(!refine->isEnabled() && !w.findChild<QAction *>("run")->isEnabled());
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("Refined: the peak settled: 59.81 MPa, 0 % from the "
                                                                  "pass before"),
                                 120000);
        const QString job = w.findChild<QPlainTextEdit *>("job")->toPlainText();
        QVERIFY2(job.contains("Refined by its error, under 2.5 %, by gf-study refine --target-error 2.5 " + study),
                 qPrintable(job));
        QVERIFY2(job.contains("refine: 660 nodes over 2.5 %; pass 1: refine-1"), qPrintable(job));
        // Read again: the refined solve's results shown, its steps under Runs.
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_VERIFY_WITH_TIMEOUT(findItem(tree, "Results") && findItem(tree, "Results")->text(1).startsWith(
                                                                   "run 1 of refine-1-solve"),
                                 30000);
        QTreeWidgetItem *runs = findItem(tree, "Runs");
        QTRY_VERIFY_WITH_TIMEOUT(runs && runs->childCount() == 7, 30000);
        QVERIFY(refine->isEnabled());
    }

    // Review 2026-12-26: a new material half typed in while Refine ran was
    // gone at its end, with no word.
    void a_new_item_being_filled_in_outlives_a_refine()
    {
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/cantilever-te10");
        qputenv("FAKE_CCX_JOB", "cantilever");
        QTemporaryDir dir;
        const QString from = QString(GF_FIXTURES) + "/studies/box-sized", study = QDir(dir.path()).filePath("box-sized");
        QDir().mkpath(study);
        for (const char *f : {"study.json", "box.step", "Zx3.vtp"})
            QVERIFY(QFile::copy(from + "/" + f, study + "/" + f));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *refine = w.findChild<QAction *>("refine");
        QTRY_VERIFY_WITH_TIMEOUT(refine->isEnabled(), 60000);
        QTimer::singleShot(0, &w, [&] {
            if (auto *d = w.findChild<QInputDialog *>("refineTarget")) {
                d->setDoubleValue(2.5);
                d->accept();
            }
        });
        refine->trigger();
        QVERIFY(!refine->isEnabled());
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Pulled"));
        QVERIFY(tree->currentItem());
        addBlankMaterial(w);
        auto *props = w.findChild<QWidget *>("properties");
        QTest::keyClicks(props->findChild<QLineEdit *>("materialName"), "Brass");
        QTRY_VERIFY2_WITH_TIMEOUT(
            w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Refined: the peak settled"),
            qPrintable(w.findChild<QPlainTextEdit *>("messages")->toPlainText()
                       + w.findChild<QPlainTextEdit *>("job")->toPlainText().right(2000)),
            60000);
        QVERIFY(props->findChild<QLineEdit *>("materialName"));
        QCOMPARE(props->findChild<QLineEdit *>("materialName")->text(), QString("Brass"));
        // Left: the study read again, with the steps Refine added.
        QTreeWidgetItem *at = tree->currentItem();  // chosen since before the form
        QVERIFY(at);
        tree->scrollToItem(at);
        const QString was = at->text(0);
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, tree->visualItemRect(at).center());
        QVERIFY(!props->findChild<QLineEdit *>("materialName"));
        QTRY_VERIFY_WITH_TIMEOUT(findItem(tree, "Runs") && findItem(tree, "Runs")->childCount() == 7, 30000);
        QCOMPARE(tree->currentItem()->text(0), was);
    }

    // Review 2026-12-26: the window's cross ended hours of a solve unasked.
    void closing_the_window_during_a_solve_asks_first()
    {
        stand_in_ccx(true);
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        int asked = 0;
        auto closing = [&](QMessageBox::StandardButton b) {
            QTimer::singleShot(0, &w, [&, b] {
                if (auto *box = w.findChild<QMessageBox *>("closeWhileRunning")) {
                    ++asked;
                    box->button(b)->click();
                }
            });
            return w.close();
        };
        w.findChild<QAction *>("run")->trigger();
        auto *job = w.findChild<QPlainTextEdit *>("job");
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("step 1, increment 1"), 30000);
        QVERIFY(!closing(QMessageBox::Cancel));
        QVERIFY(w.isVisible() && standInRunning());
        QCOMPARE(asked, 1);
        QVERIFY(closing(QMessageBox::Close));
        QCOMPARE(asked, 2);
        w.findChild<QAction *>("stop")->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!standInRunning(), 10000);
        stand_in_ccx(false);
        // Nothing running: not asked.
        QTRY_VERIFY_WITH_TIMEOUT(!w.findChild<QAction *>("stop")->isEnabled(), 10000);
        w.show();
        QVERIFY(closing(QMessageBox::Cancel));
        QCOMPARE(asked, 2);
    }

    // Review 2026-12-26: a model's or a study's own words, drawn as HTML.
    void words_from_a_file_are_drawn_as_they_are()
    {
        MainWindow w;
        w.show();
        QLabel plain("<h1>Steel</h1>", &w), tip("<b>x</b>");
        plain.show();
        tip.show();
        QCOMPARE(plain.textFormat(), Qt::PlainText);
        QCOMPARE(tip.textFormat(), Qt::PlainText);
        for (const QLabel *l : w.findChildren<QLabel *>())
            if (l->isVisible())
                QVERIFY2(l->textFormat() != Qt::AutoText, qPrintable(l->objectName() + l->text()));
    }

    void a_study_meshed_again_by_its_error_runs_from_the_window()
    {
        stand_in_ccx(false);
        qputenv("FAKE_CCX_FROM", QByteArray(GF_FIXTURES) + "/calculix/box-force");
        qputenv("FAKE_CCX_JOB", "force");
        QTemporaryDir dir;
        const QString from = QString(GF_FIXTURES) + "/studies/box-sized", study = QDir(dir.path()).filePath("box-sized");
        QDir().mkpath(study);
        for (const char *f : {"study.json", "box.step", "Zx3.vtp"})
            QVERIFY(QFile::copy(from + "/" + f, study + "/" + f));
        {
            MainWindow w;
            w.show();
            QVERIFY(w.openStudy(study));
            QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
            QVERIFY(QFile::exists(study + "/steps/mesh/runs/1/run.json"));
            w.findChild<QAction *>("run")->trigger();
            auto *job = w.findChild<QPlainTextEdit *>("job");
            QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("solve-finer: run 1"), 60000);
            QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
                                         "The study's other steps run"),
                                     60000);
            const QString text = job->toPlainText();
            QVERIFY2(text.contains("mesh: up to date (run 1)\nsolve: up to date (run 1)\nfiner: run 1"),
                     qPrintable(text));
            QVERIFY(text.contains("compare: solve-finer run 1 against the test"));
            QVERIFY(QFile::exists(study + "/steps/solve/runs/1/run.json"));
            QVERIFY(QFile::exists(study + "/steps/solve-finer/runs/1/run.json"));
            // Each run keeps its log (study spec 2.2), the window's own runs
            // too, and says whether it repeats.
            for (const char *run : {"mesh", "solve", "finer", "solve-finer"}) {
                QFile f(study + "/steps/" + run + "/runs/1/run.json");
                QVERIFY(f.open(QIODevice::ReadOnly));
                const QJsonObject record = QJsonDocument::fromJson(f.readAll()).object();
                const QString log = record["log"].toString();
                QVERIFY2(!log.isEmpty() && QFileInfo(study + "/steps/" + run + "/runs/1/" + log).size() > 0, run);
                QVERIFY2(record["repeatable"].toBool(), run);
            }
            QFile solveLog(study + "/steps/solve/runs/1/log.txt");
            QVERIFY(solveLog.open(QIODevice::ReadOnly) && solveLog.readAll().contains("100%"));
            QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
            QVERIFY(!w.findChild<QAction *>("stop")->isEnabled());
            auto *tree = w.findChild<QTreeWidget *>("studyTree");
            // Every step's state, beside it under Runs (gf-study status).
            QTreeWidgetItem *runs = findItem(tree, "Runs");
            QVERIFY(runs && runs->childCount() == 5);
            for (int k = 0; runs && k < runs->childCount(); ++k)
                QTRY_COMPARE_WITH_TIMEOUT(runs->child(k)->text(1), QString("up to date (run 1)"), 30000);
            QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "Results")->text(1),
                                      QString("run 1 of solve-finer, solved by CalculiX Version 2.23"), 60000);
        }
        MainWindow again;
        again.show();
        QVERIFY(again.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!again.meshing(), 60000);
        const QString said = again.findChild<QPlainTextEdit *>("messages")->toPlainText();
        QVERIFY2(said.contains("The mesh of run 1 is up to date: read, not made again"), qPrintable(said));
        QVERIFY(!said.contains("Meshing box.step"));
        QVERIFY(!QDir(study + "/steps/mesh/runs/2").exists());
        qunsetenv("FAKE_CCX_JOB");
    }

    void a_finished_run_leaves_unapplied_edits_in_properties_alone()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        w.findChild<QAction *>("run")->trigger();
        tree->setCurrentItem(findItem(tree, "Steel"));
        auto *e = w.findChild<QLineEdit *>("edit:YoungsModulus");
        QVERIFY(e);
        e->setText("1234");
        emit e->textEdited("1234");
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        e = w.findChild<QLineEdit *>("edit:YoungsModulus");
        QVERIFY(e);
        QCOMPARE(e->text(), QString("1234"));
        QVERIFY(w.findChild<QPushButton *>("apply")->isEnabled());
    }

    // Review 2026-11-28: every Apply opened the study again and read its
    // latest results again (0.4 to 1.6 s on the dogbone's, on the window's
    // thread), and the field chosen to colour by went back to the first.
    void an_apply_keeps_the_results_shown_as_they_were()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);  // read on a worker, then drawn
        auto *colourBy = w.findChild<QComboBox *>("colourBy");
        colourBy->setCurrentText("DISP (magnitude)");
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
        vtkActor *shown = vtkActor::SafeDownCast(r->GetActors()->GetItemAsObject(0));
        QVERIFY(shown);
        // An edit applied: the study opened again, its results unchanged.
        tree->setCurrentItem(findItem(tree, "Steel"));
        auto *e = w.findChild<QLineEdit *>("edit:YoungsModulus");
        QVERIFY(e);
        e->setText("200000");
        emit e->textEdited("200000");
        clickLaidOut(w.findChild<QPushButton *>("apply"));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        QCOMPARE(findItem(tree, "Results")->text(1), QString("run 1, solved by CalculiX Version 2.23"));
        QCOMPARE(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"));
        QVERIFY(!w.readingResults());  // nothing read again
        QCOMPARE(colourBy->currentText(), QString("DISP (magnitude)"));
        w.findChild<QTabBar *>("layouts")->setCurrentIndex(1);
        QCOMPARE(vtkActor::SafeDownCast(r->GetActors()->GetItemAsObject(0)), shown);  // not read and drawn again
        QCOMPARE(r->GetActors2D()->GetNumberOfItems(), 3);  // the legend, its title, the caption
    }

    // Review 2026-11-28: only the generic form was spared; every other form
    // (a load, a material being added, a group's rename, picked faces with
    // a name) was drawn again when a run ended, and what was typed lost.
    void a_finished_run_leaves_every_form_in_properties_as_typed()
    {
        stand_in_ccx(false);
        QTemporaryDir dir, gateDir;
        const QString gate = QDir(gateDir.path()).filePath("go");
        qputenv("FAKE_CCX_GATE", gate.toUtf8());
        const auto ungate = qScopeGuard([] { qunsetenv("FAKE_CCX_GATE"); });  // also when a check fails
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *props = w.findChild<QWidget *>("properties");
        auto *job = w.findChild<QPlainTextEdit *>("job");
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        int run = 0;
        // A solve started, the form filled in while it runs, then the
        // solve let end; the form must be as it was left.
        auto duringARun = [&](const std::function<void()> &fill) {
            QFile::remove(gate);
            ++run;
            // What the last one typed let go: Run refuses while a form holds
            // values that are not applied.
            tree->setCurrentItem(findItem(tree, "mesh"));
            tree->setCurrentItem(findItem(tree, "solve"));
            w.findChild<QAction *>("run")->trigger();
            QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("step 1, increment 1"), 30000);
            fill();
            (void)QFile(gate).open(QIODevice::WriteOnly);  // opened even when fill() failed, so no solve is left waiting
            if (QTest::currentTestFailed())
                return;
            QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run %1)").arg(run),
                                      30000);
        };

        duringARun([&] {
            tree->setCurrentItem(findItem(tree, "Displacement: Pulled"));
            auto *size = props->findChild<QLineEdit *>("magnitude");
            QVERIFY(size);
            size->selectAll();
            QTest::keyClicks(size, "0.02");
        });
        if (QTest::currentTestFailed())
            return;
        QVERIFY(props->findChild<QLineEdit *>("magnitude"));
        QCOMPARE(props->findChild<QLineEdit *>("magnitude")->text(), QString("0.02"));
        QVERIFY(props->findChild<QPushButton *>("applyLoad")->isEnabled());

        duringARun([&] {
            addBlankMaterial(w);
            QTest::keyClicks(props->findChild<QLineEdit *>("materialName"), "Brass");
        });
        if (QTest::currentTestFailed())
            return;
        QVERIFY(props->findChild<QLineEdit *>("materialName"));
        QCOMPARE(props->findChild<QLineEdit *>("materialName")->text(), QString("Brass"));

        duringARun([&] {
            tree->setCurrentItem(findItem(tree, "Pulled"));
            auto *name = props->findChild<QLineEdit *>("groupRename");
            QVERIFY(name);
            name->selectAll();
            QTest::keyClicks(name, "Grip");
        });
        if (QTest::currentTestFailed())
            return;
        QVERIFY(props->findChild<QLineEdit *>("groupRename"));
        QCOMPARE(props->findChild<QLineEdit *>("groupRename")->text(), QString("Grip"));

        duringARun([&] {
            tree->clearSelection();
            tree->setCurrentItem(nullptr);
            w.findChild<QTabBar *>("layouts")->setCurrentIndex(0);  // the model, where faces are picked
            QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 5, 22));
            QCOMPARE(propertyValue(props, "Picked"), QString("face 2"));
            QTest::keyClicks(props->findChild<QLineEdit *>("groupName"), "Grip");
        });
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(propertyValue(props, "Picked"), QString("face 2"));
        QVERIFY(props->findChild<QLineEdit *>("groupName"));
        QCOMPARE(props->findChild<QLineEdit *>("groupName")->text(), QString("Grip"));

        // Properties showing only words (the study, on opening it again)
        // still says the run that just ended.
        QVERIFY(w.openStudy(QDir(dir.path()).filePath("box-tension")));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        QCOMPARE(propertyValue(props, "Runs"), QString("latest: run %1").arg(run));
        w.findChild<QAction *>("run")->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run %1)").arg(run + 1),
                                  30000);
        QCOMPARE(propertyValue(props, "Runs"), QString("latest: run %1").arg(run + 1));
    }

    // Review 2026-12-08: a run's results were read on the window's thread
    // (the dogbone's 0.5 s, 1.6 s from a cold disk; 0.25 s for each
    // increment, field or shape). Now read on a worker and drawn as they come.
    void the_results_are_read_off_the_windows_thread()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        {
            MainWindow w;
            w.show();
            QVERIFY(w.openStudy(study));
            QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
            w.findChild<QAction *>("run")->trigger();
            auto *tree = w.findChild<QTreeWidget *>("studyTree");
            QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        }
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        // Opened at once; the results still being read, and that said.
        QVERIFY(w.readingResults());
        auto *label = w.findChild<QLabel *>("incrementLabel");
        QCOMPARE(label->text().trimmed(), QString("reading the results of run 1..."));
        QVERIFY(!w.findChild<QAction *>("lastIncrement")->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        QCOMPARE(label->text().trimmed(), QString("increment 1 of 1, time 1, true scale"));
        QCOMPARE(w.findChild<QComboBox *>("colourBy")->currentText(), QString("von Mises stress (derived)"));
        // A field chosen: read on the worker too, then drawn.
        w.findChild<QComboBox *>("colourBy")->setCurrentText("DISP (magnitude)");
        QVERIFY(w.readingResults());
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        w.findChild<QTabBar *>("layouts")->setCurrentIndex(1);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
        // The legend (docs/window-redesign.md, step 3): the field in
        // words with its unit under it, the true extremes at the ends with
        // round values between, and under the bar how the values were made.
        QCOMPARE(r->GetActors2D()->GetNumberOfItems(), 3);
        auto *legend = vtkScalarBarActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(0));
        QVERIFY(legend);
        auto *title = vtkTextActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(1));
        QVERIFY(title);
        QCOMPARE(QString(title->GetInput()), QString("Displacement\nmm"));
        QVERIFY(legend->GetUseCustomLabels());
        vtkDoubleArray *labels = legend->GetCustomLabels();
        QVERIFY(labels && labels->GetNumberOfTuples() >= 2);
        const double *range = legend->GetLookupTable()->GetRange();
        QCOMPARE(labels->GetValue(0), range[0]);
        QCOMPARE(labels->GetValue(labels->GetNumberOfTuples() - 1), range[1]);
        // The view says what it shows (step 5): which run, which solver,
        // the shape's scale, and how the values were made.
        auto *caption = vtkTextActor::SafeDownCast(r->GetActors2D()->GetItemAsObject(2));
        QVERIFY(caption);
        const QString said = caption->GetInput();
        QVERIFY2(said.contains(", run 1") && said.contains("true scale") && said.contains("\nDisplacement: at the nodes"),
                 qPrintable(said));
        // As drawn: the title centred over the bar, the two centred top to
        // bottom in the view, the labels near its right edge.
        view->renderWindow()->Render();
        int bar[4];
        legend->GetScalarBarRect(bar, r);
        double box[4];
        title->GetBoundingBox(r, box);  // about its anchor
        for (int k = 0; k < 4; ++k)
            box[k] += title->GetPosition()[k / 2];
        const int *size = r->GetSize();
        QVERIFY2(std::abs((box[0] + box[1]) / 2 - (bar[0] + bar[2] / 2.0)) <= 1.5,
                 qPrintable(QString("title %1 to %2, bar %3 to %4").arg(box[0]).arg(box[1]).arg(bar[0]).arg(bar[0] + bar[2])));
        QVERIFY(box[2] > bar[1] + bar[3]);
        const double above = size[1] - box[3], below = bar[1];
        QVERIFY2(std::abs(above - below) <= 12, qPrintable(QString("%1 above, %2 below").arg(above).arg(below)));
        QVERIFY2(size[0] - (bar[0] + bar[2]) < 90 && box[1] <= size[0] - 10,
                 qPrintable(QString("bar ends %1, title %2, view %3").arg(bar[0] + bar[2]).arg(box[1]).arg(size[0])));
        // The mesh faint over the colours (step 10); at true scale the
        // shape is the undeformed one to the eye: no outline beside it.
        QCOMPARE(r->GetActors()->GetNumberOfItems(), 2);
        // Exaggerated: the undeformed outline drawn beside it (step 4),
        // and the scale said.
        w.findChild<QAction *>("autoDeform")->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        QCOMPARE(r->GetActors()->GetNumberOfItems(), 3);
        const QString exaggerated = caption->GetInput();
        QVERIFY2(exaggerated.contains("deformed \u00d7"), qPrintable(exaggerated));
    }

    void the_results_are_shown_after_a_solve_and_on_reopening()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        {
            MainWindow w;
            w.show();
            QVERIFY(w.openStudy(boxStudy(dir)));
            QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
            QVERIFY(!w.findChild<QAction *>("lastIncrement")->isEnabled());  // no results yet
            w.findChild<QAction *>("run")->trigger();
            auto *tree = w.findChild<QTreeWidget *>("studyTree");
            QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
            QCOMPARE(w.findChild<QTabBar *>("layouts")->currentIndex(), 1);  // Results
            QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);  // read on a worker, then drawn
            auto *colourBy = w.findChild<QComboBox *>("colourBy");
            QCOMPARE(colourBy->currentText(), QString("von Mises stress (derived)"));
            QVERIFY(colourBy->findText("DISP (magnitude)") >= 0);
            QCOMPARE(w.findChild<QLabel *>("incrementLabel")->text().trimmed(), QString("increment 1 of 1, time 1, true scale"));
            QVERIFY(w.findChild<QAction *>("lastIncrement")->isEnabled());
            QVERIFY(w.findChild<QAction *>("openInParaView")->isEnabled());
            auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
            vtkRenderer *r = view->renderWindow()->GetRenderers()->GetFirstRenderer();
            QCOMPARE(r->GetActors()->GetNumberOfItems(), 2);  // the results and their mesh edges
            QCOMPARE(r->GetActors2D()->GetNumberOfItems(), 3);  // the legend, its title, the caption
            colourBy->setCurrentText("DISP (magnitude)");
            // The Model tab shows the mesh again, without the legend.
            w.findChild<QTabBar *>("layouts")->setCurrentIndex(0);
            QCOMPARE(r->GetActors2D()->GetNumberOfItems(), 0);
            if (!screenshot.isEmpty()) {
                w.findChild<QTabBar *>("layouts")->setCurrentIndex(1);
                colourBy->setCurrentText("von Mises stress (derived)");
                w.resize(1500, 950);
                QTest::qWait(500);
                view->renderWindow()->Render();
                w.grab().save(screenshot.chopped(4) + "-results.png");
            }
        }
        MainWindow again;
        again.show();
        QVERIFY(again.openStudy(QDir(dir.path()).filePath("box-tension")));
        auto *tree = again.findChild<QTreeWidget *>("studyTree");
        QCOMPARE(findItem(tree, "Results")->text(1), QString("run 1, solved by CalculiX Version 2.23"));
        QCOMPARE(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"));
        QCOMPARE(again.findChild<QTabBar *>("layouts")->currentIndex(), 0);  // the model first
        QTRY_VERIFY_WITH_TIMEOUT(!again.readingResults(), 30000);
        QVERIFY(again.findChild<QAction *>("lastIncrement")->isEnabled());
        // The latest run's deck, as results.json names it.
        QVERIFY(again.findChild<QPlainTextEdit *>("deck")->toPlainText().contains("*STEP"));
        QVERIFY(again.findChild<QDockWidget *>("deckDock")->windowTitle().contains("run 1"));
    }

    // A run with results and no run record (made before GridForge kept
    // them, or copied without it) is shown but not called solved: the
    // status bar and the Jobs row say what the tree's Runs says (David's
    // screenshot, 2026-12-14: "Run 1 solved" over an amber "solve").
    void a_run_without_its_record_is_shown_but_not_called_solved()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        {
            MainWindow w;
            w.show();
            QVERIFY(w.openStudy(study));
            QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
            w.findChild<QAction *>("run")->trigger();
            QTRY_COMPARE_WITH_TIMEOUT(findItem(w.findChild<QTreeWidget *>("studyTree"), "solve")->text(1),
                                      QString("CalculiX, solved (run 1)"), 60000);
            QVERIFY(w.findChild<QLabel *>("nextStep")->text().startsWith("Run 1 solved."));
        }
        QVERIFY(QFile::remove(QDir(study).filePath("steps/solve/runs/1/run.json")));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        // The status bar speaks of the results once the mesh is in too: on a
        // slow machine (CI's, 2026-12-16 and 2026-12-19; here, on one busy
        // CPU) the results were read while the mesh still loaded.
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults() && !w.meshing(), 60000);
        QVERIFY(w.findChild<QAction *>("lastIncrement")->isEnabled());  // shown all the same
        const QString hint = w.findChild<QLabel *>("nextStep")->text();
        QVERIFY2(hint.startsWith("Results of run 1 are shown, but the run has no record"), qPrintable(hint));
        QCOMPARE(findItem(w.findChild<QTreeWidget *>("studyTree"), "solve")->text(1),
                 QString("CalculiX, results of run 1 shown, not recorded"));
    }

    void results_without_their_report_are_shown_and_the_lack_said()
    {
        // results.json says who solved them and how far to trust them
        // (tenet 9); if it is missing, the window says so, never quietly
        // leaves it blank.
        stand_in_ccx(false);
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        {
            MainWindow w;
            w.show();
            QVERIFY(w.openStudy(study));
            QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
            w.findChild<QAction *>("run")->trigger();
            QTRY_COMPARE_WITH_TIMEOUT(findItem(w.findChild<QTreeWidget *>("studyTree"), "solve")->text(1),
                                      QString("CalculiX, solved (run 1)"), 60000);
        }
        QVERIFY(QFile::remove(QDir(study).filePath("steps/solve/runs/1/results/results.json")));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);  // read on a worker, then drawn
        QVERIFY(w.findChild<QAction *>("lastIncrement")->isEnabled());  // shown all the same
        QCOMPARE(findItem(w.findChild<QTreeWidget *>("studyTree"), "Results")->text(1),
                 QString("run 1, who solved it not known"));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
            "Run 1 has no results.json: who solved it, and how far to trust it, is not known"));
    }

    void the_results_notes_are_said_when_they_load()
    {
        // results.json's notes (a plastic strain below zero, extrapolated by
        // ccx) are what the window must not hide (tenet 9).
        stand_in_ccx(false);
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        {
            MainWindow w;
            w.show();
            QVERIFY(w.openStudy(study));
            QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
            w.findChild<QAction *>("run")->trigger();
            QTRY_COMPARE_WITH_TIMEOUT(findItem(w.findChild<QTreeWidget *>("studyTree"), "solve")->text(1),
                                      QString("CalculiX, solved (run 1)"), 60000);
        }
        const QString report = QDir(study).filePath("steps/solve/runs/1/results/results.json");
        QFile f(report);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        o["notes"] = QJsonArray{"PE below 0 at 3 node values in 1 of 1 time points (least -2.7e-05): ccx "
                                "extrapolates it from the integration points to the nodes"};
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QJsonDocument(o).toJson());
        f.close();
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
            "Note on run 1: PE below 0 at 3 node values"));
    }

    void a_face_clicked_in_the_view_is_picked_and_made_a_group()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QTemporaryDir dir;
        const QString folder = boxStudy(dir);
        QVERIFY(w.openStudy(folder));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        // The box is 10 x 20 x 30 mm; seen from +x +y +z, its face x = 10
        // (face 2, the study's "Pulled") and its top z = 30 are in view.
        // Face 2 is looked at off its centre, where its pull's arrow starts.
        const QPoint side = onScreen(w, 10, 5, 22), top = onScreen(w, 5, 10, 30);
        QVERIFY(!emberAt(w, side));
        QTest::mouseClick(view, Qt::LeftButton, {}, side);
        QCOMPARE(propertyValue(props, "Picked"), QString("face 2"));
        QVERIFY(emberAt(w, side));
        QVERIFY(!emberAt(w, top));
        // Ctrl+click adds a face; the other face stays picked.
        QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, top);
        const QString both = propertyValue(props, "Picked");
        QVERIFY2(both.startsWith("faces ") && both.contains("2") && both.count(',') == 1, qPrintable(both));
        QVERIFY(emberAt(w, side) && emberAt(w, top));
        // Ctrl+click on a picked face takes it out; again puts it back.
        QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, top);
        QCOMPARE(propertyValue(props, "Picked"), QString("face 2"));
        QVERIFY(!emberAt(w, top));
        QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, top);
        QCOMPARE(propertyValue(props, "Picked"), both);
        if (!screenshot.isEmpty()) {
            QTest::qWait(100);  // new rows are shown on the next pass of events
            w.grab().save(screenshot.chopped(4) + "-picked.png");
        }
        // Named and made: in study.json, in the tree, and the mesh kept.
        auto *name = w.findChild<QLineEdit *>("groupName");
        QVERIFY(name);
        QTest::keyClicks(name, "Pull and top");
        clickLaidOut(w.findChild<QPushButton *>("makeGroup"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *made = findItem(tree, "Pull and top");
        QVERIFY(made);
        QCOMPARE(made->text(1), both);
        QString error;
        const gf::core::Study made_ = gf::core::readStudy(folder, &error);
        const gf::core::Group *g = made_.setup.group("Pull and top");
        QVERIFY(g);
        // Each face signed as it is (study spec 4.2): face 2 the side x =
        // 10, 600 mm2; the top 200 mm2; both flat, centred on their sides.
        QCOMPARE(g->signatures.size(), size_t(2));
        const gf::core::FaceSignature s2 = g->signatures.at(2);
        QVERIFY(s2.kind == "plane" && std::abs(s2.area - 600) < 1e-9 && std::abs(s2.centre[0] - 10) < 1e-9);
        int topFace = 0;
        for (const auto &[f, sig] : g->signatures)
            if (std::abs(sig.centre[2] - 30) < 1e-9)
                topFace = f;
        QVERIFY(topFace && std::abs(g->signatures.at(topFace).area - 200) < 1e-9);
        QCOMPARE(w.findChild<QPlainTextEdit *>("messages")->toPlainText().count("Meshing box.step"), 1);
        // The kept mesh has the new group's set, for the deck.
        bool hasSet = false;
        for (const gf::core::NamedSet &n : w.mesh().sets)
            hasSet = hasSet || (n.name == "Pull and top" && n.nodes && !n.members.empty());
        QVERIFY(hasSet);
        QVERIFY(w.findChild<QAction *>("run")->isEnabled());
        // Clicking where there is no model lets the pick go.
        tree->setCurrentItem(nullptr);
        QTest::mouseClick(view, Qt::LeftButton, {}, QPoint(5, 5));
        QCOMPARE(propertyValue(props, "Picked"), QString());
        QVERIFY(!emberAt(w, side));
    }

    void the_face_under_the_mouse_is_tinted_and_named()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        const QPoint side = onScreen(w, 10, 5, 22), top = onScreen(w, 5, 10, 30);  // off face 2's centre, where its arrow starts
        QVERIFY(!paleAt(w, side));
        QTest::mouseMove(view, side);
        QTRY_VERIFY(paleAt(w, side));
        QVERIFY(!paleAt(w, top));
        QVERIFY2(w.statusBar()->currentMessage().startsWith("Face 2:"), qPrintable(w.statusBar()->currentMessage()));
        // Picked, it is ember, not pale; the next face under the mouse is.
        QTest::mouseClick(view, Qt::LeftButton, {}, side);
        QVERIFY(emberAt(w, side));
        QTest::mouseMove(view, top);
        QTRY_VERIFY(paleAt(w, top));
        QVERIFY(emberAt(w, side));
        // Off the model: no tint.
        QTest::mouseMove(view, QPoint(5, 5));
        QTRY_VERIFY(!paleAt(w, top));
        // Out of the view (to another window, say): no tint left behind.
        QTest::mouseMove(view, top);
        QTRY_VERIFY(paleAt(w, top));
        QEvent leave(QEvent::Leave);
        QCoreApplication::sendEvent(view, &leave);
        QVERIFY(!paleAt(w, top));
        QVERIFY(!w.statusBar()->currentMessage().startsWith("Face"));  // nor its name
    }

    void a_group_is_renamed_and_deleted_in_properties()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString folder = boxStudy(dir);
        QString error;
        QVERIFY(gf::core::addFaceGroup(folder, "Spare", {4}, &error));
        QVERIFY(w.openStudy(folder));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Spare"));
        auto *name = w.findChild<QLineEdit *>("groupRename");
        QVERIFY(name);
        QCOMPARE(name->text(), QString("Spare"));
        name->setText("Extra");
        clickLaidOut(w.findChild<QPushButton *>("renameGroup"));
        QVERIFY(!findItem(tree, "Spare") && findItem(tree, "Extra"));
        QCOMPARE(tree->currentItem(), findItem(tree, "Extra"));
        // In use: refused, said, kept.
        tree->setCurrentItem(findItem(tree, "Pulled"));
        clickLaidOut(w.findChild<QPushButton *>("deleteGroup"));
        QVERIFY(findItem(tree, "Pulled"));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
            "Pulled is used by step Pull's displacement; take that out first"));
        // Unused: deleted, and said with its faces, to be made again if need be.
        tree->setCurrentItem(findItem(tree, "Extra"));
        clickLaidOut(w.findChild<QPushButton *>("deleteGroup"));
        QVERIFY(!findItem(tree, "Extra"));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Group Extra deleted (face 4)"));
        QVERIFY(!gf::core::readStudy(folder, &error).setup.group("Extra"));
    }

    void a_group_whose_faces_changed_is_said_and_can_be_kept_as_they_are()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString folder = boxStudy(dir);
        QString error;
        // Signed as a cylinder: as if the geometry had changed under it.
        QVERIFY(gf::core::addFaceGroup(folder, "Top", {6}, &error, {{6, {"cylinder", 200, {5, 10, 30}}}}));
        QVERIFY(w.openStudy(folder));
        QTRY_VERIFY_WITH_TIMEOUT(!w.mesh().points.empty(), 60000);
        // Not solved on faces that are not the group's: said before Run.
        QVERIFY(!w.findChild<QAction *>("run")->isEnabled());
        QVERIFY(w.findChild<QLabel *>("nextStep")->text().startsWith("Group Top's faces have changed"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *top = findItem(tree, "Top");
        QVERIFY(top);
        QVERIFY2(top->text(1).contains("changed"), qPrintable(top->text(1)));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
            "group \"Top\": face 6 is not the face the group was made on: it was a cylinder of 200 mm2 at (5, 10, 30), "
            "and is now a plane of 200 mm2 at (5, 10, 30)"));
        QVERIFY(!findItem(tree, "Pulled")->text(1).contains("changed"));  // unsigned: nothing to say
        // Kept as they are now: signed again, and no longer said.
        tree->setCurrentItem(top);
        auto *keep = w.findChild<QPushButton *>("keepFaces");
        QVERIFY(keep);
        QTest::mouseClick(keep, Qt::LeftButton);
        const gf::core::Study s = gf::core::readStudy(folder, &error);
        QVERIFY(error.isEmpty() && s.setup.group("Top"));
        QCOMPARE(s.setup.group("Top")->signatures.at(6).kind, QString("plane"));
        top = findItem(tree, "Top");
        QVERIFY(top);
        QCOMPARE(top->text(1), QString("face 6"));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        QVERIFY(!w.findChild<QLabel *>("nextStep")->text().contains("changed"));
    }

    // A load deleted comes back by Undo, with the file as it was to the byte;
    // Redo takes it again; what another program wrote is not written over.
    void a_deleted_load_comes_back_by_undo()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        const QString study = boxStudy(dir), file = study + "/study.json";
        auto bytes = [&] {
            QFile f(file);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *undo = w.findChild<QAction *>("undo"), *redo = w.findChild<QAction *>("redo");
        QVERIFY(undo && redo && !undo->isEnabled() && !redo->isEnabled());
        const QByteArray first = bytes();
        QString error;
        QVERIFY(gf::core::removeItem(study, "load:0:0", &error));
        QVERIFY(w.openStudy(study));  // as Delete in Properties does
        const QByteArray without = bytes();
        QVERIFY(undo->isEnabled() && undo->text().endsWith(" removed") && without != first);
        QCOMPARE(undo->text(), QString("&Undo: Displacement: Pulled removed"));
        // Ctrl+Z in a field is the field's own: what was typed goes, the study stays.
        w.findChild<QTreeWidget *>("studyTree")->setCurrentItem(nullptr);
        for (QTreeWidgetItemIterator it(w.findChild<QTreeWidget *>("studyTree")); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == "mesh:mesh")
                w.findChild<QTreeWidget *>("studyTree")->setCurrentItem(*it);
        auto *size = w.findChild<QWidget *>("properties")->findChild<QLineEdit *>("edit:maxSize");
        QVERIFY(size);
        const QString had = size->text();
        size->setFocus();
        size->end(false);
        QTest::keyClicks(size, "7");
        undo->trigger();  // from the menu, with a value typed and not applied
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Not undone: "));
        QTest::keyClick(size, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(size->text(), had);
        QCOMPARE(bytes(), without);
        undo->trigger();
        QCOMPARE(bytes(), first);
        QVERIFY(!w.meshing());  // the mesh is not made from its loads
        QVERIFY(!undo->isEnabled() && redo->isEnabled());
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Undone: "));
        redo->trigger();
        QCOMPARE(bytes(), without);
        {
            QFile f(file);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(first + "\n") > 0);
        }
        undo->trigger();
        QCOMPARE(bytes(), first + "\n");
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("changed outside this window"));
        // Read again, that change is a step as any other.
        w.findChild<QAction *>("reloadStudy")->trigger();
        undo->trigger();
        QCOMPARE(bytes(), without);
    }

    // Every shipped example is in the File menu; one chosen is copied and open.
    void an_example_is_copied_and_opened()
    {
        MainWindow w;
        w.show();
        auto *menu = w.findChild<QMenu *>("examplesMenu");
        QVERIFY(menu && menu->actions().size() >= 20);
        QVERIFY(w.findChild<QAction *>("example bolted-joint"));
        QTemporaryDir dir;
        for (const gf::core::Example &e : gf::core::examples(GF_EXAMPLES))
            if (e.name == "bolted-joint")
                QVERIFY(w.newStudyFromExample(e, dir.path()));
        QVERIFY(QFile::exists(dir.filePath("bolted-joint/study.json")));
        QVERIFY(findItem(w.findChild<QTreeWidget *>("studyTree"), "Materials"));
    }

    // The tree as a checklist (step 7 of the redesign): a new study lacks
    // a material, a support and a load, each marked so on its row, with
    // why; the box study has them all, each marked done.
    void the_tree_marks_what_the_set_up_still_lacks()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString folder = dir.filePath("new");
        QVERIFY(w.newStudy(QString(GF_FIXTURES) + "/freecad/box.brep", folder));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        for (const char *row : {"Materials", "Supports", "Steps"}) {
            QTreeWidgetItem *item = findItem(tree, row);
            QVERIFY2(item, row);
            QCOMPARE(item->data(0, Qt::UserRole + 2).toString(), QString("missing"));
            QVERIFY2(!item->toolTip(0).isEmpty() && item->toolTip(0) != row, qPrintable(item->toolTip(0)));
        }
        QCOMPARE(findItem(tree, "Geometry")->data(0, Qt::UserRole + 2).toString(), QString("done"));
        QTemporaryDir dir2;
        QVERIFY(w.openStudy(boxStudy(dir2)));
        for (const char *row : {"Geometry", "Materials", "Supports", "Steps"})
            QCOMPARE(findItem(tree, row)->data(0, Qt::UserRole + 2).toString(), QString("done"));
        // The mark is drawn: the badge's corner of a missing row's icon is
        // amber, a done row's green.
        auto corner = [&](const char *row) {
            const QImage i = findItem(tree, row)->icon(0).pixmap(16, 16).toImage();
            return i.pixelColor(13, 13);
        };
        const QColor done = corner("Materials");
        QVERIFY2(done.green() > done.red() && done.green() > done.blue(), qPrintable(done.name()));
        QVERIFY(w.newStudy(QString(GF_FIXTURES) + "/freecad/box.brep", dir.filePath("again")));
        const QColor missing = corner("Materials");
        QVERIFY2(missing.red() > missing.blue() + 60 && missing.green() > missing.blue(), qPrintable(missing.name()));
    }

    // A force of 9000 typed over 2500 and Run pressed without Apply solved
    // the 2500, and nothing said so (review 2026-12-26).
    void what_is_typed_and_not_applied_is_not_run_without()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *run = w.findChild<QAction *>("run");
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        tree->setCurrentItem(findItem(tree, "Steel"));
        auto *modulus = w.findChild<QLineEdit *>("edit:YoungsModulus");
        QVERIFY(modulus);
        modulus->selectAll();
        QTest::keyClicks(modulus, "70000");
        run->trigger();
        QVERIFY(messages->toPlainText().contains("Not run: Properties holds values that are not applied yet"));
        QVERIFY(!QDir(study + "/steps/solve/runs").exists());
        // Applied, it runs.
        clickLaidOut(w.findChild<QPushButton *>("apply"));
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 60000);
        run->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("Run 1 solved"), 60000);
        // The mesh made again under Runs: later solves are on it, and kept
        // in the study's record (none was, ever after).
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 60000);
        tree->setCurrentItem(findItem(tree, "Runs")->child(0));
        w.findChild<QAction *>("runAgain")->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(study + "/steps/mesh/runs/2/run.json"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("The study's other steps run"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing() && run->isEnabled(), 60000);
        const auto runs = [&] { return QDir(study + "/steps/solve/runs").entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(); };
        const auto before = runs();
        run->trigger();
        const QString latest = QString("%1/steps/solve/runs/%2/run.json").arg(study).arg(before + 1);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(latest), 60000);
    }

    // The load being filled in keeps what is typed as one more face is
    // picked for it (it was wiped; review 2026-12-26).
    void a_face_more_leaves_the_load_as_it_is_filled_in()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        auto *props = w.findChild<QWidget *>("properties");
        const QPoint side = onScreen(w, 10, 5, 22), top = onScreen(w, 5, 10, 30);
        QTest::mouseClick(view, Qt::LeftButton, {}, side);
        QTest::keyClicks(props->findChild<QLineEdit *>("groupName"), "Pushed");
        auto *kind = props->findChild<QToolButton *>("kind:pressure");
        QVERIFY(kind);
        kind->click();
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "12.5");
        QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, top);
        QVERIFY(propertyValue(props, "Picked").startsWith("faces "));
        QCOMPARE(props->findChildren<QLineEdit *>("magnitude").size(), 1);
        QCOMPARE(props->findChild<QLineEdit *>("magnitude")->text(), QString("12.5"));
        QCOMPARE(props->findChild<QLineEdit *>("groupName")->text(), QString("Pushed"));
        QVERIFY(props->findChild<QToolButton *>("kind:pressure")->isChecked());
        QVERIFY(props->findChild<QPushButton *>("applyLoad")->isEnabled());
        // Another pick, without Ctrl, is another start.
        QTest::mouseClick(view, Qt::LeftButton, {}, side);
        QVERIFY(props->findChild<QLineEdit *>("magnitude")->text().isEmpty());
    }

    // A material chosen while a part of two solids is still being meshed goes
    // on both when they are known, not on the first alone; and one of the two
    // can then be given another (review 2026-12-26).
    void each_solid_of_a_part_can_have_its_material()
    {
        QTemporaryDir dir;
        const QString study = QDir(dir.path()).filePath("blocks");
        QString error;
        QVERIFY2(gf::core::createStudy(study, QString(GF_FIXTURES) + "/step/twoboxes.step", 5, &error), qPrintable(error));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QVERIFY(w.meshing());
        inMaterialWindow([&](gf::gui::MaterialWindow *mw) { chooseCard(mw, "Steel-Generic", "Steel"); });
        w.findChild<QAction *>("addMaterial")->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto assigned = [&] {
            const gf::core::Setup s = gf::core::readStudy(study, &error).setup;
            std::map<int, QString> of;
            for (const auto &[group, material] : s.assign)
                for (int k : s.group(group)->solids)
                    of[k] = material;
            return of;
        };
        QTRY_COMPARE_WITH_TIMEOUT(assigned(), (std::map<int, QString>{{1, "Steel-Generic"}, {2, "Steel-Generic"}}), 5000);
        QVERIFY2(!QDir(study + "/steps/mesh/runs/2").exists(), "meshed again for a material");
        inMaterialWindow([&](gf::gui::MaterialWindow *mw) { chooseCard(mw, "Aluminum 7075-T6", "Aluminum"); });
        w.findChild<QAction *>("addMaterial")->trigger();
        auto *props = w.findChild<QWidget *>("properties");
        auto *giveTo = props->findChild<QComboBox *>("materialGiveTo");
        QVERIFY(giveTo && giveTo->findText("Solid 2") >= 0);
        giveTo->setCurrentIndex(giveTo->findText("Solid 2"));
        clickLaidOut(props->findChild<QPushButton *>("materialGive"));
        const std::map<int, QString> now = assigned();
        QVERIFY2(now.size() == 2 && now.at(1) == "Steel-Generic" && now.at(2).startsWith("Alumin"), qPrintable(error));
    }

    // No menu that opens on nothing.
    void every_menu_has_something_in_it()
    {
        MainWindow w;
        for (const QAction *a : w.menuBar()->actions())
            QVERIFY2(a->menu() && !a->menu()->actions().isEmpty(), qPrintable(a->text()));
        QVERIFY(w.findChild<QMenu *>("resultsMenu")->actions().contains(w.findChild<QAction *>("openInParaView")));
    }

    // A toolkit that came with the study is a program its maker chose:
    // nothing of it starts by opening the study, nor by a run, until the
    // user says so; asked once.
    void a_studys_own_program_runs_only_when_allowed()
    {
        QTemporaryDir dir;
        qputenv("GF_TRUSTED_TOOLKITS", dir.filePath("trusted.json").toLocal8Bit());
        const QString study = boxStudy(dir), own = study + "/toolkits/own", ran = dir.filePath("ran");
        QDir().mkpath(own);
        QFile f(own + "/toolkit.json");
        QVERIFY(f.open(QIODevice::WriteOnly));
        // Its "version" writes a file: cmake -E touch, which every platform has.
        const QJsonObject version{{"arguments", QJsonArray{"-E", "touch", ran}}, {"pattern", "(x)"}};
        const QJsonObject manifest{
            {"format", "gridforge-toolkit"}, {"version", "1.0"}, {"id", "calculix"}, {"name", "Not CalculiX"},
            {"toolkit_version", "1"}, {"command", QJsonArray{"cmake", "-P", "solve.cmake", "{job}"}}, {"notices", QJsonArray{}},
            {"requires", QJsonArray{QJsonObject{{"program", "cmake"}, {"version", version}}}},
            {"stages", QJsonArray{QJsonObject{{"stage", "solve"}, {"kinds", QJsonArray{"structural.static"}}, {"trust", "solved"}}}}};
        f.write(QJsonDocument(manifest).toJson());
        f.close();
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *mesh = findItem(tree, "Runs")->child(0);
        QTRY_COMPARE_WITH_TIMEOUT(mesh->text(1), QString("up to date (run 1)"), 30000);
        QVERIFY(!QFile::exists(ran));
        int asked = 0;
        QString words;
        auto again = [&](QMessageBox::StandardButton b) {
            QTimer::singleShot(0, &w, [&, b] {
                if (auto *box = w.findChild<QMessageBox *>("trustToolkit")) {
                    ++asked;
                    words = box->text() + box->informativeText();
                    box->button(b)->click();
                }
            });
            tree->setCurrentItem(findItem(tree, "Runs")->child(0));
            w.findChild<QAction *>("runAgain")->trigger();
            QTest::qWait(50);
        };
        auto *job = w.findChild<QPlainTextEdit *>("job");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        again(QMessageBox::Cancel);
        QVERIFY2(asked == 1 && words.contains("Not CalculiX, in ") && words.contains(" -P solve.cmake JOB") && words.contains("only if you trust"), qPrintable(words));
        QVERIFY(messages->toPlainText().contains("Not run: the study's own program was not allowed"));
        QTest::qWait(500);
        QVERIFY(!QFile::exists(ran) && !job->toPlainText().contains("mesh: run 2"));
        again(QMessageBox::Ok);
        QCOMPARE(asked, 2);
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("mesh: run 2"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(ran), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        again(QMessageBox::Ok);
        QCOMPARE(asked, 2);
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("mesh: run 3"), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        qunsetenv("GF_TRUSTED_TOOLKITS");
    }

    // Run solves with a study's own solver, and with the user's, as gf-study
    // does (toolkits spec 3), and goes on to the steps that derive from it.
    // The solver here is the CalculiX adapter under another name.
    void run_solves_with_a_studys_own_solver_and_derives_from_it()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        qputenv("GF_TRUSTED_TOOLKITS", dir.filePath("trusted.json").toLocal8Bit());
        const QString study = boxStudy(dir), count = study + "/toolkits/bytecount";
        QDir().mkpath(count);
        for (const char *f : {"toolkit.json", "run", "run.cmd"})
            QVERIFY(QFile::copy(QString(GF_FIXTURES) + "/studies/box-branches/toolkits/bytecount/" + f, count + "/" + f));
        QFile shipped(QString(GF_SHIPPED_TOOLKITS) + "/calculix/toolkit.json");
        QVERIFY(shipped.open(QIODevice::ReadOnly));
        QJsonObject own = QJsonDocument::fromJson(shipped.readAll()).object();
        own["id"] = "own-solver";
        own["name"] = "Own solver";
        QDir().mkpath(study + "/toolkits/own");
        QFile f(study + "/toolkits/own/toolkit.json");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(own).toJson());
        f.close();
        // And one that cannot be read: the reason is said, not lost.
        QDir().mkpath(study + "/toolkits/typo");
        QFile typo(study + "/toolkits/typo/toolkit.json");
        QVERIFY(typo.open(QIODevice::WriteOnly));
        typo.write("{\"format\": \"gridforge-toolkit\",}");
        typo.close();
        QFile s(study + "/study.json");
        QVERIFY(s.open(QIODevice::ReadOnly));
        QJsonObject o = QJsonDocument::fromJson(s.readAll()).object();
        s.close();
        QJsonArray steps = o["steps"].toArray();
        QJsonObject solve = steps[2].toObject();
        solve["by"] = QJsonObject{{"toolkit", "own-solver"}};
        steps[2] = solve;
        steps.append(QJsonObject{{"id", "sizes"}, {"kind", "derive"}, {"by", QJsonObject{{"toolkit", "bytecount"}}},
                                 {"inputs", QJsonObject{{"results", QJsonArray{"solve.results"}}}},
                                 {"parameters", QJsonObject{{"kind", "derive.count"}}}});
        o["steps"] = steps;
        QVERIFY(s.open(QIODevice::WriteOnly | QIODevice::Truncate));
        s.write(QJsonDocument(o).toJson());
        s.close();

        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *run = w.findChild<QAction *>("run");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 60000);
        int asked = 0;
        auto answer = [&](QMessageBox::StandardButton b) {
            QTimer::singleShot(0, &w, [&, b] {
                if (auto *box = w.findChild<QMessageBox *>("trustToolkit")) {
                    ++asked;
                    box->button(b)->click();
                }
            });
            run->trigger();
            QTest::qWait(50);
        };
        answer(QMessageBox::Cancel);
        QCOMPARE(asked, 1);
        QVERIFY(messages->toPlainText().contains("Not run: the study's own program was not allowed"));
        QVERIFY(run->isEnabled() && !QDir(study + "/steps/solve").exists());
        answer(QMessageBox::Ok);
        QCOMPARE(asked, 2);
        const QString made = study + "/steps/sizes/runs/1/results/sizes.csv";
        QTRY_VERIFY_WITH_TIMEOUT((QFile::exists(made) && run->isEnabled()) || messages->toPlainText().contains("Cannot run"), 60000);
        QVERIFY2(QFile::exists(made), qPrintable(messages->toPlainText()));
        const QString reason = "/toolkits/typo/toolkit.json: not JSON";
        QVERIFY2(messages->toPlainText().contains(reason), qPrintable(messages->toPlainText()));
        const QString job = w.findChild<QPlainTextEdit *>("job")->toPlainText();  // gf-study's words, for the rest
        QVERIFY2(job.contains(reason), qPrintable(job));
        QCOMPARE(asked, 2);
        QVERIFY2(messages->toPlainText().contains("Solving with Own solver (run 1)"), qPrintable(messages->toPlainText()));
        // Its results are shown under its name, also when the study is opened again.
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY2(findItem(w.findChild<QTreeWidget *>("studyTree"), "Results")->text(1).contains("run 1"), "no results");
        qunsetenv("GF_TRUSTED_TOOLKITS");
    }

    // A study whose mesh a program of its own makes: opened, that program is
    // not run, and the window says so; Run asks, and then it is meshed.
    void a_studys_own_mesher_runs_only_when_allowed()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        qputenv("GF_TRUSTED_TOOLKITS", dir.filePath("trusted.json").toLocal8Bit());
        const QString study = boxStudy(dir), own = study + "/toolkits/own-mesher";
        const auto meshed = [](MainWindow &w) { return w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Meshed: "); };
        {
            MainWindow w;
            QVERIFY(w.openStudy(study));
            QTRY_VERIFY_WITH_TIMEOUT(meshed(w), 60000);
        }
        // Its own mesher gives the mesh GridForge's has just made.
        QDir().mkpath(own);
        QVERIFY(QFile::copy(study + "/steps/mesh/runs/1/mesh.vtu", own + "/mesh.vtu"));
        auto write = [](const QString &path, const QByteArray &text) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text) == text.size();
        };
        QVERIFY(write(own + "/toolkit.json", R"({"format": "gridforge-toolkit", "version": "1.0", "id": "own-mesher",
            "name": "Own mesher", "toolkit_version": "1", "stages": [{"stage": "mesh", "kinds": ["solid.tetrahedra"], "trust": "solved"}],
            "command": ["cmake", "-P", "{toolkit}/mesh.cmake", "{job}"]})"));
        QVERIFY(write(own + "/mesh.cmake", R"(file(COPY "${CMAKE_CURRENT_LIST_DIR}/mesh.vtu" DESTINATION "${CMAKE_ARGV3}/results")
)"));
        QFile s(study + "/study.json");
        QVERIFY(s.open(QIODevice::ReadOnly));
        QJsonObject o = QJsonDocument::fromJson(s.readAll()).object();
        s.close();
        QJsonArray steps = o["steps"].toArray();
        for (qsizetype i = 0; i < steps.size(); ++i)
            if (QJsonObject step = steps[i].toObject(); step["kind"] == "mesh") {
                step["by"] = QJsonObject{{"toolkit", "own-mesher"}};
                steps[i] = step;
            }
        o["steps"] = steps;
        QVERIFY(write(study + "/study.json", QJsonDocument(o).toJson()));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *run = w.findChild<QAction *>("run");
        const auto said = [&w] { return w.findChild<QPlainTextEdit *>("messages")->toPlainText(); };
        QTRY_VERIFY2(said().contains("Not meshed: the study brings its own mesher, Own mesher"), qPrintable(said()));
        QTest::qWait(300);
        QVERIFY(!meshed(w) && !QFile::exists(study + "/steps/mesh/runs/2"));
        QVERIFY(run->isEnabled());
        QVERIFY2(w.findChild<QLabel *>("nextStep")->text().contains("its own mesher, Own mesher. Press Run (F5)"),
                 qPrintable(w.findChild<QLabel *>("nextStep")->text()));
        auto answer = [&w](QMessageBox::StandardButton b) {
            QTimer::singleShot(0, &w, [&w, b] {
                if (auto *box = w.findChild<QMessageBox *>("trustToolkit"))
                    box->button(b)->click();
            });
        };
        answer(QMessageBox::Cancel);
        run->trigger();
        QVERIFY(said().contains("Not run: the study's own program was not allowed") && !meshed(w) && run->isEnabled());
        answer(QMessageBox::Ok);
        run->trigger();
        QTRY_VERIFY2_WITH_TIMEOUT(meshed(w), qPrintable(said()), 60000);
        QVERIFY(said().contains(" with Own mesher..."));
        QTRY_VERIFY(QFile::exists(study + "/steps/mesh/runs/2/run.json"));
        QVERIFY(run->isEnabled());
        qunsetenv("GF_TRUSTED_TOOLKITS");
    }

    // What a study derives from its solve is shown in the solve's place, the
    // field it names first; solved again, the solve is, until it is derived
    // again. The step here passes the solve's results on, by cmake.
    void what_is_derived_from_a_solve_is_shown_in_its_place()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        qputenv("GF_TRUSTED_TOOLKITS", dir.filePath("trusted.json").toLocal8Bit());
        const QString study = boxStudy(dir), own = study + "/toolkits/pass-on";
        QDir().mkpath(own);
        auto write = [](const QString &path, const QByteArray &text) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text) == text.size();
        };
        QVERIFY(write(own + "/toolkit.json", R"({"format": "gridforge-toolkit", "version": "1.0", "id": "pass-on",
            "name": "Pass on", "toolkit_version": "1", "stages": [{"stage": "derive", "kinds": ["x"], "trust": "derived"}],
            "command": ["cmake", "-P", "{toolkit}/pass-on.cmake", "{job}"]})"));
        QVERIFY(write(own + "/pass-on.cmake", R"(set(job "${CMAKE_ARGV3}")
configure_file("${job}/inputs/results/1-results.vtkhdf" "${job}/results/results.vtkhdf" COPYONLY)
file(WRITE "${job}/results/results.json" [[{"trust": "derived", "solver": "Pass on 1", "show": "ERROR", "notes": ["passed on"]}]])
execute_process(COMMAND "${CMAKE_COMMAND}" -E echo [[{"type": "file", "path": "results/results.vtkhdf"}]])
)"));
        QFile s(study + "/study.json");
        QVERIFY(s.open(QIODevice::ReadOnly));
        QJsonObject o = QJsonDocument::fromJson(s.readAll()).object();
        s.close();
        QJsonArray steps = o["steps"].toArray();
        steps.append(QJsonObject{{"id", "passed"}, {"kind", "derive"}, {"by", QJsonObject{{"toolkit", "pass-on"}}},
                                 {"inputs", QJsonObject{{"results", "solve.results"}}},
                                 {"parameters", QJsonObject{{"kind", "x"}}}});
        o["steps"] = steps;
        QVERIFY(write(study + "/study.json", QJsonDocument(o).toJson()));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *run = w.findChild<QAction *>("run");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *colour = w.findChild<QComboBox *>("colourBy");
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 60000);
        QTimer::singleShot(0, &w, [&w] {
            if (auto *box = w.findChild<QMessageBox *>("trustToolkit"))
                box->button(QMessageBox::Ok)->click();
        });
        run->trigger();
        const QString then = "; then derived by Pass on 1";
        QTRY_VERIFY_WITH_TIMEOUT(findItem(tree, "Results")->text(1).contains(then) || messages->toPlainText().contains("Problem")
                                     || messages->toPlainText().contains("failed"), 60000);
        QVERIFY2(findItem(tree, "Results")->text(1).contains(then), qPrintable(messages->toPlainText()));
        QVERIFY2(findItem(tree, "Results")->text(1).startsWith("run 1, solved by CalculiX"), qPrintable(findItem(tree, "Results")->text(1)));
        QTRY_COMPARE_WITH_TIMEOUT(colour->currentText(), QString("ERROR"), 30000);
        QVERIFY(messages->toPlainText().contains("Note from passed: passed on"));
        // Opened again: the same.
        QVERIFY(w.openStudy(study));
        QVERIFY(findItem(tree, "Results")->text(1).contains(then));
        // The solve now others' (its record's hash): the solve alone is shown.
        const QString record = study + "/steps/solve/runs/1/run.json";
        QFile r(record);
        QVERIFY(r.open(QIODevice::ReadOnly));
        QJsonObject solved = QJsonDocument::fromJson(r.readAll()).object();
        r.close();
        QJsonObject outputs = solved["outputs"].toObject(), results = outputs["results"].toObject();
        results["sha256"] = "0";
        outputs["results"] = results;
        solved["outputs"] = outputs;
        QVERIFY(write(record, QJsonDocument(solved).toJson()));
        QVERIFY(w.openStudy(study));
        QVERIFY2(!findItem(tree, "Results")->text(1).contains("then"), qPrintable(findItem(tree, "Results")->text(1)));
        QTRY_COMPARE_WITH_TIMEOUT(colour->currentText(), QString("von Mises stress (derived)"), 30000);
        qunsetenv("GF_TRUSTED_TOOLKITS");
    }

    // Damaged geometry (fixtures/damaged) is read beside the window: a file
    // that ends its reader is said, and one that is never read to its end
    // is given up by Cancel. Either would have taken the window with it.
    void a_damaged_geometry_cannot_take_the_window_down()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QVERIFY(!w.newStudy(QString(GF_FIXTURES) + "/damaged/seam-out-of-this-world.step", dir.filePath("a")));
        QVERIFY2(messages->toPlainText().contains("seam-out-of-this-world.step"), qPrintable(messages->toPlainText()));
        QVERIFY(!w.newStudy(QString(GF_FIXTURES) + "/damaged/missing-direction.step", dir.filePath("b")));
        QVERIFY2(messages->toPlainText().contains("missing-direction.step is damaged: #"),
                 qPrintable(messages->toPlainText()));
        QTimer look;
        connect(&look, &QTimer::timeout, &w, [&] {
            auto *reading = w.findChild<QProgressDialog *>("readingGeometry");
            if (reading && reading->isVisible())
                reading->findChild<QPushButton *>()->click();
        });
        look.start(100);
        QVERIFY(!w.newStudy(QString(GF_FIXTURES) + "/damaged/never-read-to-its-end.brep", dir.filePath("c")));
        QVERIFY2(messages->toPlainText().contains("reading never-read-to-its-end.brep was cancelled"),
                 qPrintable(messages->toPlainText()));
        QVERIFY(!QFileInfo::exists(dir.filePath("c")));
    }

    void a_new_study_from_freecads_brep_takes_its_groups()
    {
        // FreeCAD's box and its group file (fixtures/freecad,
        // docs/specs/groups-v1.md): a new study from the .brep, meshed, and
        // the groups found on GridForge's own faces by their signatures.
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString folder = dir.filePath("box");
        QVERIFY(w.newStudy(QString(GF_FIXTURES) + "/freecad/box.brep", folder));
        QTRY_VERIFY_WITH_TIMEOUT(!w.mesh().points.empty(), 120000);
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QVERIFY2(messages->toPlainText().contains(
                     "box.groups.json beside the geometry holds 3 groups not in the study: Study, Add Groups From FreeCAD"),
                 qPrintable(messages->toPlainText()));
        auto *add = w.findChild<QAction *>("addFreecadGroups");
        QVERIFY(add && add->isEnabled());
        add->trigger();
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QVERIFY(findItem(tree, "Back") && findItem(tree, "Ends") && findItem(tree, "Steel part"));
        QCOMPARE(findItem(tree, "Back")->text(1), QString("face 1"));
        QString error;
        const gf::core::Study s = gf::core::readStudy(folder, &error);
        QVERIFY(error.isEmpty() && s.setup.group("Ends"));
        QCOMPARE(s.setup.group("Ends")->faces, (std::vector<int>{5, 6}));
        QCOMPARE(s.setup.group("Ends")->signatures.size(), size_t(2));
        QCOMPARE(s.setup.group("Steel part")->solids, std::vector<int>{1});
        QVERIFY(messages->toPlainText().contains("3 groups from box.groups.json added"));
        // Again: each already there, said, and left as it is.
        add->trigger();
        QVERIFY(messages->toPlainText().contains("a group named Back is in the study already; left as it is"));
    }

    void the_release_walkthrough_from_a_freecad_export_to_a_paraview_file()
    {
        // ROADMAP Phase 3's exit: from what FreeCAD's macro exports (the
        // box and its groups, fixtures/freecad) to a results file for
        // ParaView, each step the one the status bar says. The solve is the
        // stand-in ccx (the suite runs where ccx is not installed); the
        // AppImage's smoke test solves with the real one.
        stand_in_ccx(false);
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        auto *hint = w.findChild<QLabel *>("nextStep");
        auto said = [&](const char *start) {
            return QTest::qWaitFor([&] { return hint->text().startsWith(start); }, 120000);
        };
        QVERIFY2(said("Open a study: File, Open Study, or make one from a part's geometry: File, New Study from Geometry."),
                 qPrintable(hint->text()));
        QTemporaryDir dir;
        const QString folder = dir.filePath("box");
        QVERIFY(w.newStudy(QString(GF_FIXTURES) + "/freecad/box.brep", folder));
        QVERIFY2(said("Mesh ready. Add the 3 groups named in FreeCAD"), qPrintable(hint->text()));
        w.findChild<QAction *>("addFreecadGroups")->trigger();
        QVERIFY2(said("Give the part a material: Study, Add Material."), qPrintable(hint->text()));
        // The first material goes on every solid: here the group that
        // holds the one solid.
        addBlankMaterial(w);
        auto *props = w.findChild<QWidget *>("properties");
        QTest::keyClicks(props->findChild<QLineEdit *>("materialName"), "Steel");
        QTest::keyClicks(props->findChild<QLineEdit *>("materialE"), "210000");
        QTest::keyClicks(props->findChild<QLineEdit *>("materialNu"), "0.3");
        clickLaidOut(props->findChild<QPushButton *>("applyMaterial"));
        QVERIFY2(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
                     "Material Steel added, on every solid (group Steel part)"),
                 qPrintable(w.findChild<QPlainTextEdit *>("messages")->toPlainText()));
        QVERIFY2(said("Hold the part:"), qPrintable(hint->text()));
        // Held on its side x = 10 (face 2), in view from the start.
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 10, 5, 22));
        props = w.findChild<QWidget *>("properties");
        QTest::mouseClick(props->findChild<QToolButton *>("kind:fixed"), Qt::LeftButton);
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QVERIFY2(said("Load it:"), qPrintable(hint->text()));
        // Pushed down on its top (z = 30): 100 N in -z.
        w.findChild<QTreeWidget *>("studyTree")->setCurrentItem(nullptr);
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 5, 10, 30));
        props = w.findChild<QWidget *>("properties");
        QTest::mouseClick(props->findChild<QToolButton *>("kind:force"), Qt::LeftButton);
        QTest::mouseClick(props->findChild<QToolButton *>("dir:z"), Qt::LeftButton);
        QTest::mouseClick(props->findChild<QToolButton *>("dir:z"), Qt::LeftButton);  // again: -z
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "100");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QVERIFY2(said("Mesh ready. Press Run (F5) to solve with CalculiX."), qPrintable(hint->text()));
        QString error;
        const gf::core::Study s = gf::core::readStudy(folder, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(s.setup.assign.at("Steel part"), QString("Steel"));
        QVERIFY(w.findChild<QAction *>("run")->isEnabled());
        w.findChild<QAction *>("run")->trigger();
        QVERIFY2(said("Run 1 solved. Step through the increments in Results, or Open in ParaView."),
                 qPrintable(hint->text()));
        // The file for ParaView, and the way to it.
        QVERIFY(QFile::exists(folder + "/steps/solve/runs/1/results/results.vtkhdf"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);  // read on a worker, then drawn
        QVERIFY(w.findChild<QAction *>("openInParaView")->isEnabled());
    }

    // docs/first-study.md, each step as it tells a new user, in its order;
    // --screenshot takes its pictures. The solve is real when GF_REAL_CCX
    // names a ccx, and then held to the hand answer the guide gives.
    void the_first_study_goes_as_its_guide_says()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        auto *hint = w.findChild<QLabel *>("nextStep");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        auto said = [&](const char *start) {
            return QTest::qWaitFor([&] { return hint->text().startsWith(start); }, 120000);
        };
        auto picture = [&](const char *name) {
            if (screenshot.isEmpty())
                return;
            QTRY_VERIFY_WITH_TIMEOUT(hint->isVisible(), 12000);
            QTest::qWait(400);
            w.grab().save(screenshot.chopped(4) + "-first-" + name + ".png");
        };
        QTemporaryDir dir;
        dir.setAutoRemove(screenshot.isEmpty());  // with pictures, the study is kept too
        const QString folder = dir.filePath("first");
        QVERIFY(w.newStudy(QString(GF_EXAMPLES) + "/first-study/plate.step", folder));
        QVERIFY2(said("Give the part a material: Study, Add Material."), qPrintable(hint->text()));
        picture("1-meshed");
        bool chose = false;
        inMaterialWindow([&](gf::gui::MaterialWindow *mw) { chose = chooseCard(mw, "Steel-Generic", "Steel"); });
        w.findChild<QAction *>("addMaterial")->trigger();
        QVERIFY(chose);
        picture("2-material");
        QVERIFY2(said("Hold the part:"), qPrintable(hint->text() + "\n" + messages->toPlainText()));
        // Its left end, seen from the left.
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        w.findChild<QAction *>("pqXPlus")->trigger();
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 0, 6, 2));
        auto *props = w.findChild<QWidget *>("properties");
        QTest::mouseClick(props->findChild<QToolButton *>("kind:fixed"), Qt::LeftButton);
        picture("3-held");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QVERIFY2(said("Load it:"), qPrintable(hint->text()));
        QVERIFY(messages->toPlainText().endsWith("Added in study.json: Fixed: Face 1"));
        w.findChild<QTreeWidget *>("studyTree")->setCurrentItem(nullptr);
        w.findChild<QAction *>("pqXMinus")->trigger();
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 100, 6, 2));
        props = w.findChild<QWidget *>("properties");
        QTest::mouseClick(props->findChild<QToolButton *>("kind:force"), Qt::LeftButton);
        QTest::mouseClick(props->findChild<QToolButton *>("dir:normal"), Qt::LeftButton);
        QTest::keyClicks(props->findChild<QLineEdit *>("magnitude"), "5000");
        QVERIFY2(props->findChild<QLabel *>("direction")->text().endsWith("x 1, y 0, z 0"),
                 qPrintable(props->findChild<QLabel *>("direction")->text()));
        picture("4-pulled");
        clickLaidOut(props->findChild<QPushButton *>("applyLoad"));
        QVERIFY2(said("Mesh ready. Press Run (F5) to solve with CalculiX."), qPrintable(hint->text()));
        if (!qEnvironmentVariableIsSet("GF_REAL_CCX"))
            return;
        const QByteArray was = qgetenv("GF_CCX");
        qputenv("GF_CCX", qgetenv("GF_REAL_CCX"));
        w.findChild<QAction *>("run")->trigger();
        QVERIFY2(said("Run 1 solved."), qPrintable(hint->text() + "\n" + messages->toPlainText()));
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        w.findChild<QAction *>("pqIsometricView")->trigger();
        picture("5-solved");
        // By hand: 5000 N over the 15 x 5 mm beside the hole, by Heywood's
        // 2 + (1 - 5 / 20)^3 = 2.422: 161.5 MPa. The first mesh is short of
        // it, as the guide says; refined by its error, within 1 %.
        const double hand = 5000. / 75 * (2 + std::pow(0.75, 3));
        const double first = gf::core::resultPeaks(folder + "/steps/solve/runs/1/results/results.vtkhdf").vonMises;
        QVERIFY2(first > 0.92 * hand && first < 0.98 * hand, qPrintable(QString::number(first)));
        QTimer::singleShot(0, &w, [&] {
            if (auto *d = w.findChild<QInputDialog *>("refineTarget"))
                d->accept();  // 5 %, as offered
        });
        w.findChild<QAction *>("refine")->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("Refined: "), 180000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        qputenv("GF_CCX", was);
        const double last =
            gf::core::resultPeaks(folder + "/steps/refine-2-solve/runs/1/results/results.vtkhdf").vonMises;
        QVERIFY2(std::abs(last / hand - 1) < 0.01, qPrintable(QString::number(last)));
        picture("6-refined");
    }

    // The review of 2026-12-23 (docs/review): Return in a field's form,
    // which its own slot builds anew, ended the window (use after free).
    void return_in_a_properties_field_applies_it()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *props = w.findChild<QWidget *>("properties");
        auto type = [&](const char *field, const char *text) {
            auto *e = props->findChild<QLineEdit *>(field);
            if (!e)
                return false;
            e->setFocus();
            e->selectAll();
            QTest::keyClicks(e, text);
            QTest::keyClick(e, Qt::Key_Return);
            QTest::qWait(50);
            return true;
        };
        QString error;
        tree->setCurrentItem(findItem(tree, "Steel"));
        QVERIFY(type("edit:YoungsModulus", "200000"));
        QCOMPARE(gf::core::readStudy(study, &error).setup.material("Steel")->values.at("YoungsModulus"), 200000.);
        tree->setCurrentItem(findItem(tree, "Back"));
        QVERIFY(type("groupRename", "Rear"));
        QVERIFY(gf::core::readStudy(study, &error).setup.group("Rear"));
        QVERIFY(type("finerMesh", "4"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("addStep")->trigger();
        QVERIFY(type("stepName", "Second"));
        QCOMPARE(gf::core::readStudy(study, &error).setup.steps.back().name, QString("Second"));
    }

    // A mesh being made for one study was taken for the next one opened,
    // when that one's own was read and not made; Run then solved it.
    void a_mesh_still_being_made_is_not_taken_for_another_study()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        const QString box = boxStudy(dir);
        QVERIFY(w.openStudy(box));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        const auto cells = w.mesh().points.front().grid->GetNumberOfCells();
        QVERIFY(w.openStudy(dogboneStudy()));
        QVERIFY(w.meshing());
        QVERIFY(w.openStudy(box));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(!w.findChild<QAction *>("stop")->isEnabled());  // the dogbone's is ended
        QTest::qWait(5000);
        QCOMPARE(w.mesh().points.front().grid->GetNumberOfCells(), cells);
    }

    // File, Reload after the geometry's file was replaced: its mesh is made
    // again, not kept because the name is the same.
    void a_geometry_replaced_on_disk_is_meshed_on_reload()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        const QString box = boxStudy(dir);
        QVERIFY(w.openStudy(box));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(QFile::remove(box + "/box.step"));
        QVERIFY(QFile::copy(QString(GF_FIXTURES) + "/step/column.step", box + "/box.step"));
        w.findChild<QAction *>("reloadStudy")->trigger();
        QVERIFY(w.meshing());
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("reloadStudy")->trigger();
        QVERIFY(!w.meshing());  // unchanged since: kept
    }

    // A curve pasted with its unit stated is converted, as one read from a
    // file is: 301 MPa into a study in m, N, s is 301e6 Pa.
    void a_pasted_plastic_curve_keeps_its_units()
    {
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        {
            QFile f(study + "/study.json");
            QVERIFY(f.open(QIODevice::ReadOnly));
            QByteArray t = f.readAll();
            f.close();
            t.replace("mm-N-s", "m-N-s").replace("210000", "210e9");
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(t);
        }
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Steel"));
        auto *table = w.findChild<QWidget *>("properties")->findChild<QTableWidget *>("plasticTable");
        QVERIFY(table);
        QFile block(QString(GF_FIXTURES) + "/studies/dogbone/materials/tensense-ro-plastic.inp");
        QVERIFY(block.open(QIODevice::ReadOnly | QIODevice::Text));
        QApplication::clipboard()->setText(QString::fromUtf8(block.readAll()));
        QTest::keySequence(table, QKeySequence::Paste);
        QVERIFY2(std::abs(table->item(0, 0)->text().toDouble() / 301.05504e6 - 1) < 1e-6,
                 qPrintable(table->item(0, 0)->text()));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
    }

    // What is typed in one part of a material's form stays when another
    // part of it is applied.
    void what_is_typed_stays_when_another_part_is_applied()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        auto *props = w.findChild<QWidget *>("properties");
        tree->setCurrentItem(findItem(tree, "Steel"));
        auto table = [&] { return props->findChild<QTableWidget *>("plasticTable"); };
        auto modulus = [&] { return props->findChild<QLineEdit *>("edit:YoungsModulus"); };
        for (int i = 0; i < 2; ++i)
            props->findChild<QPushButton *>("plasticAddRow")->click();
        const char *rows[2][2] = {{"300", "0"}, {"400", "0.1"}};
        for (int r = 0; r < 2; ++r)
            for (int c = 0; c < 2; ++c)
                table()->setItem(r, c, new QTableWidgetItem(rows[r][c]));
        modulus()->selectAll();
        QTest::keyClicks(modulus(), "200000");
        props->findChild<QPushButton *>("apply")->click();
        QCOMPARE(table()->rowCount(), 2);
        QCOMPARE(table()->item(1, 0)->text(), QString("400"));
        QVERIFY(props->findChild<QPushButton *>("plasticApply")->isEnabled());
        modulus()->selectAll();
        QTest::keyClicks(modulus(), "70000");
        props->findChild<QPushButton *>("plasticApply")->click();
        QCOMPARE(modulus()->text(), QString("70000"));
        QVERIFY(props->findChild<QPushButton *>("apply")->isEnabled());
    }

    // "Make group" with the name left empty takes the name shown there.
    void a_group_left_unnamed_takes_the_name_shown()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 5, 10, 30));
        auto *props = w.findChild<QWidget *>("properties");
        auto *name = props->findChild<QLineEdit *>("groupName");
        QVERIFY(name);
        const QString shown = name->placeholderText();
        QString error;
        QVERIFY(!gf::core::readStudy(study, &error).setup.group(shown));
        props->findChild<QPushButton *>("makeGroup")->click();
        QVERIFY(gf::core::readStudy(study, &error).setup.group(shown));
        // Picked again: they are that group, and it is shown, not refused.
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(nullptr);
        QTest::mouseClick(view, Qt::LeftButton, {}, onScreen(w, 5, 10, 30));
        props->findChild<QPushButton *>("makeGroup")->click();
        QCOMPARE(tree->currentItem()->text(0), shown);
        QVERIFY(!w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains("Problem"));
    }

    // Solved, then changed: the status bar does not go on saying it is solved,
    // and says so again once the change is taken back.
    void a_study_changed_since_its_solve_is_not_called_solved()
    {
        stand_in_ccx(false);
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *hint = w.findChild<QLabel *>("nextStep");
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().startsWith("Run 1 solved."), 60000);
        QString error;
        QVERIFY(gf::core::editStudy(study, "material:Steel", {{"YoungsModulus", 70000.}}, &error));
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(hint->text() == "The study has changed since run 1 was solved: its results are the "
                                                   "old ones. Press Run (F5) to solve it as it is now.",
                                 30000);
        // In Messages too, once, where it stays.
        QTRY_COMPARE(w.findChild<QPlainTextEdit *>("messages")->toPlainText().count("The study has changed since run 1 was solved"), 1);
        QVERIFY(gf::core::editStudy(study, "material:Steel", {{"YoungsModulus", 210000.}}, &error));
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().startsWith("Run 1 solved."), 30000);
    }

    // Remove takes the row the cursor is in, not the last.
    void remove_takes_the_parameter_studys_chosen_row()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        w.findChild<QAction *>("parameterStudy")->trigger();
        auto *panel = w.findChild<QWidget *>("sweepPanel");
        auto *plan = panel->findChild<QTableWidget *>("sweepPlan");
        while (plan->rowCount() < 2)
            panel->findChild<QPushButton *>("sweepAdd")->click();
        QTest::qWait(100);
        auto values = [&](int row) { return static_cast<QLineEdit *>(plan->cellWidget(row, 2)); };
        values(0)->setText("1, 2");
        values(1)->setText("3, 4");
        const int rows = plan->rowCount();
        QTest::mouseClick(values(1), Qt::LeftButton);
        QTest::mouseClick(values(0), Qt::LeftButton);
        panel->findChild<QPushButton *>("sweepRemove")->click();
        QCOMPARE(plan->rowCount(), rows - 1);
        QCOMPARE(values(0)->text(), QString("3, 4"));
    }

    // The next study's mesh fails: Information does not go on about the
    // last one's.
    void the_last_studys_mesh_report_goes_with_it()
    {
        QTemporaryDir dir, other;
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *information = w.findChild<QLabel *>("information");
        QVERIFY(information->text().contains("tetrahedra"));
        const QString broken = boxStudy(other);
        {
            QFile f(broken + "/box.step");
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("not a step");
        }
        QVERIFY(w.openStudy(broken));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY2(!information->text().contains("tetrahedra"), qPrintable(information->text()));
    }

    // Refine by Error needs a stress: not offered where nothing gives one.
    void refining_is_offered_only_where_there_is_a_stress()
    {
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        auto *refine = w.findChild<QAction *>("refine");
        QTRY_VERIFY_WITH_TIMEOUT(refine->isEnabled(), 60000);
        {
            QFile f(study + "/study.json");
            QVERIFY(f.open(QIODevice::ReadOnly));
            QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
            QJsonObject setup = o["setup"].toObject();
            setup["steps"] = QJsonArray{QJsonObject{{"name", "Modes"}, {"kind", "frequency"}, {"output", QJsonArray{"displacement"}}}};
            o["setup"] = setup;
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(o).toJson());
        }
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        QVERIFY(!refine->isEnabled());
        QVERIFY(refine->toolTip().contains("stress"));
    }

    void a_drag_turns_the_view_and_picks_nothing()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        const QPoint side = onScreen(w, 10, 5, 22);  // off face 2's centre, where its arrow starts
        const QPoint top = onScreen(w, 5, 10, 30);
        QTest::mousePress(view, Qt::LeftButton, {}, side);
        QTest::mouseMove(view, top);
        // Turning the view: no face is taken to be under the mouse (the
        // camera turns too, so the status bar, not the pixels, tells).
        QVERIFY2(!w.statusBar()->currentMessage().startsWith("Face"), qPrintable(w.statusBar()->currentMessage()));
        QTest::mouseMove(view, side + QPoint(40, 0));
        QTest::mouseRelease(view, Qt::LeftButton, {}, side + QPoint(40, 0));
        QCOMPARE(propertyValue(w.findChild<QWidget *>("properties"), "Picked"), QString());
    }

    void selecting_a_group_lights_its_faces_in_the_view()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        const QPoint side = onScreen(w, 10, 5, 22), top = onScreen(w, 5, 10, 30);  // off face 2's centre, where its arrow starts
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        tree->setCurrentItem(findItem(tree, "Pulled"));
        QVERIFY(emberAt(w, side));
        QVERIFY(!emberAt(w, top));
        tree->setCurrentItem(findItem(tree, "Steel"));
        QVERIFY(!emberAt(w, side));
    }

    void the_results_are_shown_deformed_and_say_by_how_much()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *label = w.findChild<QLabel *>("incrementLabel");
        QTRY_VERIFY_WITH_TIMEOUT(label->text().contains("increment 1 of 1"), 60000);
        auto *factor = w.findChild<QDoubleSpinBox *>("deformFactor");
        QVERIFY(factor && factor->isEnabled());
        QCOMPARE(factor->value(), 1.0);  // true scale first
        QVERIFY2(label->text().contains("true scale"), qPrintable(label->text()));
        // Looking along the pull (+X), the stretch is seen end-on.
        w.findChild<QAction *>("pqXPlus")->trigger();
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        vtkCamera *camera = view->renderWindow()->GetRenderers()->GetFirstRenderer()->GetActiveCamera();
        auto *exaggerate = w.findChild<QAction *>("autoDeform");
        QVERIFY(!exaggerate->isChecked());
        exaggerate->trigger();
        QVERIFY(factor->value() > 1);
        QVERIFY(exaggerate->isChecked());
        // Turned to look across the largest displacement, known by hand: the
        // far corner (10, 20, 30) moves (10, -6, -9) x the strain (Poisson's
        // ratio 0.3); at least 70 degrees from it, less a degree for ccx's
        // own numbers against the hand ones.
        auto angle = [&] {
            double d[3];
            camera->GetDirectionOfProjection(d);
            const double u[3] = {10, -6, -9};
            const double c = (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / std::sqrt(100.0 + 36 + 81);
            return std::acos(std::abs(c)) * 180 / M_PI;
        };
        QVERIFY2(angle() > 69, qPrintable(QString::number(angle())));
        if (!screenshot.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-deformed.png");
        }
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);  // read on a worker, then drawn
        QVERIFY2(label->text().contains(QString("deformed \u00d7%1").arg(factor->value())), qPrintable(label->text()));
        // Clicked again: true scale, the view left where it is.
        double before[3], after[3];
        camera->GetDirectionOfProjection(before);
        exaggerate->trigger();
        QCOMPARE(factor->value(), 1.0);
        QVERIFY(!exaggerate->isChecked());
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        QVERIFY2(label->text().contains("true scale"), qPrintable(label->text()));
        camera->GetDirectionOfProjection(after);
        QVERIFY(std::abs(before[0] - after[0]) + std::abs(before[1] - after[1]) + std::abs(before[2] - after[2]) < 1e-12);
        // A factor typed in lights it too.
        factor->setValue(0);
        QTRY_VERIFY_WITH_TIMEOUT(!w.readingResults(), 30000);
        QVERIFY2(label->text().contains("undeformed"), qPrintable(label->text()));
        QVERIFY(exaggerate->isChecked());
    }

    void a_view_along_the_displacement_is_turned_across_it()
    {
        using V = std::array<double, 3>;
        auto dot = [](const V &a, const V &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
        auto norm = [&](V a) {
            const double n = std::sqrt(dot(a, a));
            return V{a[0] / n, a[1] / n, a[2] / n};
        };
        auto degrees = [&](const V &a, const V &b) { return std::acos(std::abs(dot(norm(a), norm(b)))) * 180 / M_PI; };
        // The bent dogbone seen from the isometric view, its tip moving -z:
        // 54.7 degrees from it, turned to 70, in the same plane, from the
        // same side, z still up.
        const V iso{-1, -1, -1}, z{0, 0, 1}, down{0, 0, -1};
        auto [v, up] = MainWindow::viewAcross(iso, z, down);
        QVERIFY(std::abs(degrees(v, down) - 70) < 1e-9);
        const V across{iso[1] * down[2] - iso[2] * down[1], iso[2] * down[0] - iso[0] * down[2],
                       iso[0] * down[1] - iso[1] * down[0]};
        QVERIFY(std::abs(dot(v, across)) < 1e-12);  // only tipped, not swung round
        QVERIFY(dot(v, down) > 0);
        QVERIFY(std::abs(dot(up, v)) < 1e-12 && dot(up, z) > 0.9);
        // Already across (a side view): left as it is.
        auto [side, sideUp] = MainWindow::viewAcross({0, 1, 0}, z, down);
        QVERIFY(side == (V{0, 1, 0}) && sideUp == z);
        // Straight along it: turned to 70 degrees all the same, up across.
        auto [along, alongUp] = MainWindow::viewAcross(down, {0, 1, 0}, down);
        QVERIFY(std::abs(degrees(along, down) - 70) < 1e-9);
        QVERIFY(std::abs(dot(alongUp, along)) < 1e-12 && std::abs(dot(alongUp, alongUp) - 1) < 1e-12);
        // Nothing moved: nothing to turn.
        auto [still, stillUp] = MainWindow::viewAcross(iso, z, {0, 0, 0});
        QVERIFY(still == iso && stillUp == z);
    }

    void the_steps_dock_shows_each_load_by_step_and_a_click_opens_it()
    {
        MainWindow w;
        w.show();
        w.openStudy(dogboneStudy());
        auto *table = w.findChild<QTableWidget *>("stepsTable");
        QVERIFY(table);
        QCOMPARE(table->columnCount(), 1);
        QCOMPARE(table->horizontalHeaderItem(0)->text(), QString("Pull"));
        QCOMPARE(table->rowCount(), 2);
        QCOMPARE(table->verticalHeaderItem(0)->text(), QString("Fixed: Fixed grip"));
        QCOMPARE(table->item(0, 0)->text(), QString("fixed"));
        QCOMPARE(table->verticalHeaderItem(1)->text(), QString("Displacement: Pulled grip"));
        QCOMPARE(table->item(1, 0)->text(), QString("x 1.5, y 0, z 0 mm"));
        // A click on a value selects what set it, to edit in Properties.
        table->setCurrentCell(1, 0);
        emit table->cellClicked(1, 0);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QVERIFY(tree->currentItem());
        QCOMPARE(tree->currentItem()->data(0, Qt::UserRole).toString(), QString("load:0:0"));
        QCOMPARE(propertyValue(w.findChild<QWidget *>("properties"), "Name"), QString("Displacement: Pulled grip"));
        if (!screenshot.isEmpty()) {
            w.findChild<QDockWidget *>("stepsDock")->raise();
            QTest::qWait(100);
            w.grab().save(screenshot.chopped(4) + "-steps.png");
        }
    }

    void paraview_is_found_on_path_or_as_its_flatpak()
    {
        QCOMPARE(MainWindow::paraviewCommand("/r/results.vtkhdf", "paraview", true),
                 QStringList({"paraview", "/r/results.vtkhdf"}));
#ifdef Q_OS_LINUX
        // Flatpak is Linux's alone (elsewhere "/r" is made absolute: "D:/r").
        QCOMPARE(MainWindow::paraviewCommand("/r/results.vtkhdf", {}, true),
                 QStringList({"flatpak", "run", "--filesystem=/r", "org.paraview.ParaView", "/r/results.vtkhdf"}));
#endif
        QVERIFY(MainWindow::paraviewCommand("/r/results.vtkhdf", {}, false).isEmpty());
        // Where its Windows installer puts it, the newest of two.
        QTemporaryDir installs;
        for (const char *v : {"ParaView 5.13.3", "ParaView 6.0.1", "ParaView 6.1.0"})
            QVERIFY(QDir(installs.path()).mkpath(QString(v) + "/bin"));
        for (const char *v : {"ParaView 5.13.3", "ParaView 6.0.1"}) {
            QFile f(installs.filePath(QString(v) + "/bin/paraview.exe"));
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", "");
        const QString found = MainWindow::paraviewProgram({QString(), installs.path()}),
                      none = MainWindow::paraviewProgram({QString()});
        qputenv("PATH", path);
        QVERIFY2(found.endsWith("ParaView 6.0.1/bin/paraview.exe"), qPrintable(found));
        QVERIFY(none.isEmpty());
    }

    // Run's files are checked and written on a worker: on the window's own
    // thread it held still 4 s at 596,000 cells (review 2026-12-23). Stop
    // holds meanwhile, and the solver is then never started.
    void run_is_prepared_beside_the_window_and_stop_ends_it_there()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        auto *hint = w.findChild<QLabel *>("nextStep");
        QTRY_COMPARE_WITH_TIMEOUT(hint->text(), QString("Mesh ready. Press Run (F5) to solve with CalculiX."), 60000);
        auto *run = w.findChild<QAction *>("run"), *stop = w.findChild<QAction *>("stop");
        run->trigger();
        QVERIFY(w.preparingRun());
        QVERIFY(!run->isEnabled() && stop->isEnabled());
        QVERIFY2(hint->text().startsWith("Solving with CalculiX, run 1"), qPrintable(hint->text()));
        stop->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!w.preparingRun(), 60000);
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QCOMPARE(findItem(tree, "solve")->text(1), QString("CalculiX, cancelled (run 1)"));
        QTest::qWait(300);
        QVERIFY(QDir(QDir(study).filePath("steps/solve/runs/1/work")).isEmpty());  // no solver was there
        QVERIFY(run->isEnabled() && !stop->isEnabled());
        // And the next is solved as ever.
        run->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().contains("solved. Step through"), 60000);
    }

    // Another study opened while a run is prepared: the run goes on for its
    // own study, and the one open is not said to be solving.
    void a_run_being_prepared_stays_its_own_studys()
    {
        stand_in_ccx(false);
        MainWindow w;
        w.show();
        QTemporaryDir dir, other;
        const QString study = boxStudy(dir), second = boxStudy(other);
        QVERIFY(w.openStudy(study));
        auto *hint = w.findChild<QLabel *>("nextStep");
        QTRY_COMPARE_WITH_TIMEOUT(hint->text(), QString("Mesh ready. Press Run (F5) to solve with CalculiX."), 60000);
        w.findChild<QAction *>("run")->trigger();
        QVERIFY(w.preparingRun());
        QVERIFY(w.openStudy(second));
        QVERIFY2(!hint->text().startsWith("Solving"), qPrintable(hint->text()));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(QDir(study).filePath("steps/solve/runs/1/results/results.json")), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        QVERIFY(!QDir(second).exists("steps/solve/runs"));
        QVERIFY2(hint->text().startsWith("Mesh ready"), qPrintable(hint->text()));
    }

    void stop_cancels_a_running_solve()
    {
        stand_in_ccx(true);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *job = w.findChild<QPlainTextEdit *>("job");
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("step 1, increment 1"), 30000);
        auto *stop = w.findChild<QAction *>("stop");
        QVERIFY(stop->isEnabled());
        stop->trigger();
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, cancelled (run 1)"), 15000);
#ifndef Q_OS_WIN
        // The toolkit asked, it says where ccx had got to. Windows cannot
        // ask a console program: there the adapter is ended, ccx with it,
        // and has nothing more to say (core/ProcessTree).
        QVERIFY(job->toPlainText().contains("cancelled: ccx stopped after step 1, increment 1"));
#endif
        stand_in_ccx(false);
    }

    // Stop during Refine by Error: gf-study refine ends as gf-study run
    // does (SIGTERM, the toolkit asked to stop), the window says so, and
    // nothing of the solve is left running. The stand-in ccx waits a
    // minute in the study's first solve, which refine runs first.
    void stop_ends_a_refine_and_leaves_nothing_running()
    {
        stand_in_ccx(true);
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        auto *refine = w.findChild<QAction *>("refine");
        QTRY_VERIFY_WITH_TIMEOUT(refine->isEnabled(), 60000);
        QTimer::singleShot(0, &w, [&] {
            if (auto *d = w.findChild<QInputDialog *>("refineTarget"))
                d->accept();
        });
        refine->trigger();
        auto *job = w.findChild<QPlainTextEdit *>("job");
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("step 1, increment 1"), 60000);
        auto *stop = w.findChild<QAction *>("stop");
        QVERIFY(stop->isEnabled());
        stop->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
                                     "Refining stopped; the passes made are kept"),
                                 30000);
        QTRY_VERIFY_WITH_TIMEOUT(refine->isEnabled(), 15000);
        QVERIFY(QFile::exists(standInPidFile()));  // it ran
        QTRY_VERIFY_WITH_TIMEOUT(!standInRunning(), 10000);  // and ended with its toolkit
        stand_in_ccx(false);
    }

    // Closing the window while a solve runs: the solve is stopped, and its
    // end reaches nothing of the window (review 2026-11-28: the runner's
    // end called the window while it was being destroyed, a use after
    // free the sanitized build reports). The stand-in ccx then waits a
    // minute; stopped, it is gone at once.
    void closing_the_window_during_a_solve_stops_the_solve_and_nothing_after()
    {
        stand_in_ccx(true);
        QTemporaryDir dir;
        auto *w = new MainWindow;
        w->show();
        QVERIFY(w->openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w->findChild<QAction *>("run")->isEnabled(), 60000);
        w->findChild<QAction *>("run")->trigger();
        auto *job = w->findChild<QPlainTextEdit *>("job");
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("step 1, increment 1"), 30000);
        QElapsedTimer closing;
        closing.start();
        delete w;
        QVERIFY2(closing.elapsed() < 5000, qPrintable(QString("closing took %1 ms").arg(closing.elapsed())));
        // Nothing of the solve left running: no stand-in still waiting.
        QVERIFY(QFile::exists(standInPidFile()));  // it ran
        QTRY_VERIFY_WITH_TIMEOUT(!standInRunning(), 10000);  // and ended with its toolkit
        stand_in_ccx(false);
    }

    // A solve belongs to the study that started it. Another study opened
    // while it runs is not given its results: the window said "Run 0
    // solved" and showed them as the new study's run 1 (review 2026-11-28).
    void another_study_opened_during_a_solve_is_not_given_its_results()
    {
        stand_in_ccx(false);
        QTemporaryDir dirA, dirB, gateDir;
        const QString gate = QDir(gateDir.path()).filePath("go");
        qputenv("FAKE_CCX_GATE", gate.toUtf8());
        MainWindow w;
        w.show();
        const QString a = boxStudy(dirA), b = boxStudy(dirB);
        QVERIFY(w.openStudy(a));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *job = w.findChild<QPlainTextEdit *>("job");
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("step 1, increment 1"), 30000);
        QVERIFY(w.openStudy(b));
        QVERIFY(QFile(gate).open(QIODevice::WriteOnly));  // the solve may end now
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains(QString("Run 1 of %1 solved").arg(a)), 30000);
        qunsetenv("FAKE_CCX_GATE");
        QVERIFY(!messages->toPlainText().contains("Run 0"));
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTreeWidgetItem *results = findItem(tree, "Results");
        QVERIFY(!results || !results->text(1).contains("run 1"));
        QVERIFY(!findItem(tree, "solve")->text(1).contains("solved"));
        QVERIFY(!QDir(b + "/steps/solve").exists());
    }

    // Every Apply opens the study again; a solve running meanwhile keeps
    // its number (review 2026-11-28: it ended as "Run 0").
    void an_edit_during_a_solve_keeps_the_runs_number()
    {
        stand_in_ccx(false);
        QTemporaryDir dir, gateDir;
        const QString gate = QDir(gateDir.path()).filePath("go");
        qputenv("FAKE_CCX_GATE", gate.toUtf8());
        MainWindow w;
        w.show();
        const QString study = boxStudy(dir);
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *job = w.findChild<QPlainTextEdit *>("job");
        QTRY_VERIFY_WITH_TIMEOUT(job->toPlainText().contains("step 1, increment 1"), 30000);
        QVERIFY(w.openStudy(study));  // as an Apply does
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QCOMPARE(findItem(tree, "solve")->text(1), QString("CalculiX, running (run 1)"));
        QVERIFY(QFile(gate).open(QIODevice::WriteOnly));
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 30000);
        qunsetenv("FAKE_CCX_GATE");
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QVERIFY(messages->toPlainText().contains("Run 1 solved"));
        QVERIFY(!messages->toPlainText().contains("Run 0"));
    }

    // A study without results shows none: the last study's coloured model,
    // legend, increment and curves had stayed (review 2026-11-28).
    void a_study_without_results_shows_none_of_the_last_ones()
    {
        stand_in_ccx(false);
        QTemporaryDir dirA, dirB;
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(boxStudy(dirA)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        auto *tree = w.findChild<QTreeWidget *>("studyTree");
        QTRY_COMPARE_WITH_TIMEOUT(findItem(tree, "solve")->text(1), QString("CalculiX, solved (run 1)"), 60000);
        QVERIFY(!w.findChild<QLabel *>("incrementLabel")->text().trimmed().isEmpty());
        QVERIFY(w.openStudy(boxStudy(dirB)));
        w.findChild<QTabBar *>("layouts")->setCurrentIndex(1);  // Results
        QVERIFY(w.findChild<QLabel *>("incrementLabel")->text().trimmed().isEmpty());
        QCOMPARE(w.findChild<QComboBox *>("colourBy")->count(), 0);
        QVERIFY(w.findChild<gf::gui::CurvePlot *>("curvePlot")->predicted().strain.empty());
        auto *view = w.findChild<QVTKOpenGLNativeWidget *>("view");
        vtkRenderer *r = view ? view->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr;
        QVERIFY(r);
        QCOMPARE(r->GetActors2D()->GetNumberOfItems(), 0);  // no legend
    }

    void no_ccx_is_said_and_nothing_runs()
    {
        qputenv("GF_CCX", "/no/such/ccx");
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        w.findChild<QAction *>("run")->trigger();
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
            "Cannot run: CalculiX cannot solve here: not found: ccx"));
        QVERIFY(!QDir(QDir(dir.path()).filePath("box-tension/steps/solve")).exists());
        stand_in_ccx(false);
    }

    // A study for a solver that is not here: its maker's installer is
    // offered, and opened only when it is the one the manifest names.
    void a_missing_solver_is_offered_from_its_maker()
    {
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QFile f(study + "/study.json");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QByteArray text = f.readAll();
        f.close();
        QVERIFY(text.contains("calculix"));
        text.replace("calculix", "openfoam");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
        f.close();
        for (const char *v : {"GF_FOAMRUN", "GF_SIMPLEFOAM"})
            qputenv(v, "/no/such/solver");
        qputenv("GF_INSTALL_PLATFORM", "windows");
        qputenv("XDG_CACHE_HOME", dir.filePath("cache").toLocal8Bit());
        QFile other(dir.filePath("other.exe"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write("not OpenFOAM");
        other.close();
        qputenv("GF_INSTALL_FROM", QUrl::fromLocalFile(other.fileName()).toEncoded());
        MainWindow w;
        w.show();
        auto *installer = w.findChild<gf::core::ToolkitInstaller *>();
        bool opened = false;
        installer->open = [&](const QString &, QString *) { return opened = true; };
        QVERIFY(w.findChild<QAction *>("install-openfoam") && !w.findChild<QAction *>("install-calculix"));
        QVERIFY(w.openStudy(study));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QAction *>("run")->isEnabled(), 60000);
        QString asked;
        auto run = [&](QMessageBox::StandardButton b) {
            asked.clear();
            QTimer::singleShot(0, &w, [&w, &asked, b] {
                if (auto *box = w.findChild<QMessageBox *>("installToolkit")) {
                    asked = box->text() + box->informativeText();
                    box->button(b)->click();
                }
            });
            w.findChild<QAction *>("run")->trigger();
        };
        run(QMessageBox::Cancel);
        QVERIFY2(asked.contains("is not on this computer") && asked.contains("206 MB, from dl.openfoam.com")
                     && asked.contains("Microsoft MPI") && asked.contains("not approved or endorsed by OpenCFD"), qPrintable(asked));
        QVERIFY(!installer->running());
        run(QMessageBox::Ok);
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        QTRY_VERIFY_WITH_TIMEOUT(messages->toPlainText().contains("was not installed: what was fetched is not the installer"), 30000);
        QVERIFY(!opened && !installer->running());
        for (const char *v : {"GF_FOAMRUN", "GF_SIMPLEFOAM", "GF_INSTALL_PLATFORM", "GF_INSTALL_FROM", "XDG_CACHE_HOME"})
            qunsetenv(v);
    }

    void messages_are_coloured_by_what_they_mean()
    {
        MainWindow w;
        w.show();
        QTemporaryDir empty;
        w.openStudy(empty.path());  // a problem
        QTemporaryDir dir;
        QVERIFY(w.openStudy(boxStudy(dir)));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        auto *messages = w.findChild<QPlainTextEdit *>("messages");
        auto colourOf = [&](const QString &start) {
            for (QTextBlock b = messages->document()->begin(); b.isValid(); b = b.next())
                if (b.text().startsWith(start) && b.begin() != b.end())
                    return b.begin().fragment().charFormat().foreground().color();
            return QColor();
        };
        QCOMPARE(colourOf("Problem: Cannot open the study"), gf::gui::toneColour(gf::gui::Tone::Problem));
        QCOMPARE(colourOf("Meshed: "), gf::gui::toneColour(gf::gui::Tone::Done));
        QCOMPARE(colourOf("Opened "), w.palette().color(QPalette::Text));
    }

    void a_long_message_is_shortened_in_the_status_bar_not_in_messages()
    {
        // Seen by David: a long note ran over the units in the status bar.
        stand_in_ccx(false);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QTemporaryDir dir;
        const QString longName = QString("a-folder-with-a-very-long-name-").repeated(6);
        QVERIFY(QDir(dir.path()).mkpath(longName));  // there, but no study.json in it: said in full
        QVERIFY(!w.openStudy(QDir(dir.path()).filePath(longName)));
        const QString shown = w.statusBar()->currentMessage();
        QVERIFY(shown.endsWith(QChar(0x2026)));  // shortened, with an ellipsis
        QVERIFY(w.statusBar()->fontMetrics().horizontalAdvance(shown) < w.statusBar()->width());
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(longName));
    }

    // A load looked at while the part is meshed: its direction, measured on the
    // mesh, is said once there is one, and Apply takes it (2026-12-25: "the mesh is
    // not made yet" stayed, in red, and Apply was refused).
    void a_load_opened_while_meshing_finds_its_direction_once_meshed()
    {
        QTemporaryDir dir;
        const QString study = boxStudy(dir);
        QString error;
        const gf::core::Study before = gf::core::readStudy(study, &error);
        const QString group = before.setup.steps[0].loads[0].group;
        const QString key = gf::core::addItem(study, "step:0", QJsonObject{{"group", group}, {"force", QJsonObject{{"y", 5}}}, {"direction", "+y"}}, &error);
        QVERIFY2(!key.isEmpty(), qPrintable(error));
        MainWindow w;
        w.show();
        QVERIFY(w.openStudy(study));
        QVERIFY(w.meshing());
        w.findChild<QTreeWidget *>("studyTree")->setCurrentItem(findItem(w.findChild<QTreeWidget *>("studyTree"), "Force: " + group));
        auto *props = w.findChild<QWidget *>("properties");
        QVERIFY(props->findChild<QToolButton *>("dir:normal"));
        props->findChild<QToolButton *>("dir:normal")->click();
        auto says = [&](const char *words) {
            for (const QLabel *l : props->findChildren<QLabel *>())
                if (l->text().contains(words))
                    return true;
            return false;
        };
        QVERIFY(w.meshing() && says("the mesh is not made yet"));
        QTRY_VERIFY_WITH_TIMEOUT(!w.meshing(), 60000);
        QVERIFY(!says("the mesh is not made yet") && says("normal of face"));
    }

    void a_study_that_cannot_be_read_is_said_in_messages()
    {
        MainWindow w;
        w.show();
        QTemporaryDir empty;
        QVERIFY(!w.openStudy(empty.path()));
        QVERIFY(w.findChild<QPlainTextEdit *>("messages")->toPlainText().contains(
            "Cannot open the study: no study.json in " + empty.path()));
        QVERIFY(w.statusBar()->currentMessage().startsWith("Cannot open the study"));
        QTRY_VERIFY_WITH_TIMEOUT(w.findChild<QLabel *>("nextStep")->isVisible(), 12000);  // it gives way
    }
};

// HEADLESS BY CONSTRUCTION (TenSense's lesson): the test shows real windows,
// so it puts itself on a private X server unless asked to use the desktop.
static void ensureHeadless(char *argv[])
{
#ifndef Q_OS_LINUX
    // Windows and macOS: CI's runners only, which have no desktop of
    // anyone's; the window opens on theirs.
    (void)argv;
#else
    if (qEnvironmentVariableIsSet("GF_WALKTHROUGH_XVFB") || qEnvironmentVariable("GF_WALKTHROUGH_ON_DESKTOP") == "1")
        return;
    qputenv("GF_WALKTHROUGH_XVFB", "1");
    // Its folders on disk, not in /tmp, which may be memory: a run stopped
    // midway leaves them (tools/test-temp.sh, where the suite's go).
    if (!qEnvironmentVariableIsSet("TMPDIR")) {
        const QString own = "/var/tmp/gridforge-tests-" + QString::number(::getuid());
        if (QDir("/var/tmp").exists() && (QFileInfo(own).isDir() || ::mkdir(own.toLocal8Bit(), 0700) == 0)
            && !QFileInfo(own).isSymLink() && QFileInfo(own).ownerId() == ::getuid())
            qputenv("TMPDIR", own.toLocal8Bit());
    }
    qputenv("QT_QPA_PLATFORM", "xcb");
    qputenv("LIBGL_ALWAYS_SOFTWARE", "1");
    qunsetenv("WAYLAND_DISPLAY");
    std::vector<char *> args{const_cast<char *>("xvfb-run"), const_cast<char *>("-a"), const_cast<char *>("-s"),
                             const_cast<char *>("-screen 0 1700x1100x24")};
    for (char **a = argv; *a; ++a)
        args.push_back(*a);
    args.push_back(nullptr);
    execvp("xvfb-run", args.data());
    std::perror("walkthrough: cannot start xvfb-run (install xvfb, or set GF_WALKTHROUGH_ON_DESKTOP=1)");
    std::exit(2);
#endif
}

int main(int argc, char *argv[])
{
    // Each line out as written: a run killed at its time limit (Windows,
    // where a pipe's output is otherwise held back) still says how far it got.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
#ifdef Q_OS_WIN
    // No dialog for a library that will not load or a crash: on CI's
    // runner no one closes it, and the run waits out its time limit
    // saying nothing (ports, 2026-12-14). It fails at once instead.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
    ensureHeadless(argv);
    gf::core::endChildrenWithThisProcess();  // nothing it started outlives it (Windows)
    std::vector<char *> rest;
    std::vector<QByteArray> cases;
    for (int i = 0; i < argc; ++i) {
        if (QByteArray(argv[i]) == "--screenshot" && i + 1 < argc) {
            screenshot = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (QByteArray(argv[i]) == "--part" && i + 1 < argc) {
            const QList<QByteArray> of = QByteArray(argv[++i]).split('/');
            const int part = of[0].toInt(), parts = of.size() == 2 ? of[1].toInt() : 0;
            if (part < 1 || part > parts) {
                std::printf("--part %s: not one of so many, as 1/6\n", argv[i]);
                return 2;
            }
            // As QTest finds them: the private slots without arguments, its own four left out.
            const QMetaObject &all = MainWindowWalkthrough::staticMetaObject;
            int k = 0;
            for (int m = all.methodOffset(); m < all.methodCount(); ++m) {
                const QMetaMethod method = all.method(m);
                const QByteArray name = method.name();
                if (method.methodType() != QMetaMethod::Slot || method.access() != QMetaMethod::Private || method.parameterCount() != 0
                    || name.endsWith("_data") || name == "initTestCase" || name == "cleanupTestCase" || name == "init" || name == "cleanup")
                    continue;
                if (k++ % parts == part - 1)
                    cases.push_back(name);
            }
            continue;
        }
        rest.push_back(argv[i]);
    }
    for (QByteArray &name : cases)
        rest.push_back(name.data());
    int n = static_cast<int>(rest.size());
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    QApplication app(n, rest.data());
    gf::gui::applyStyle(app);
    Q_INIT_RESOURCE(icons);
    // The CalculiX adapter, as the window finds it beside itself when
    // installed; here it is in the build's src/.
    qputenv("PATH", QByteArray(GF_ADAPTER_DIR) + QDir::listSeparator().toLatin1() + qgetenv("PATH"));
    MainWindowWalkthrough test;
    return QTest::qExec(&test, n, rest.data());
}

#include "test_main_window_walkthrough.moc"
