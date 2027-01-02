#include "core/QuickLook.h"
#include "core/ToolkitTrust.h"
#include "core/ProcessTree.h"
#include "gui/MainWindow.h"
#include "core/StudyLengths.h"
#include "core/TestCurve.h"
#include "gui/CurvePlot.h"
#include "gui/Legend.h"
#include "gui/ResultsView.h"
#include "gui/GroupForm.h"
#include "gui/ValueTableForm.h"
#include "gui/ContactForm.h"
#include "gui/CompareForm.h"
#include "gui/StepForms.h"
#include "gui/StudyProcess.h"
#include "gui/CameraFit.h"
#include "gui/PredictPanel.h"
#include "gui/SweepPanel.h"
#include "gui/Icon.h"
#include "gui/FlowForm.h"
#include "gui/PotentialForm.h"
#include "gui/OrientationForm.h"
#include "gui/LimitsForm.h"
#include "gui/FilmForm.h"
#include "gui/SwellingForm.h"
#include "gui/MappedForm.h"
#include "gui/PictureForm.h"
#include "gui/GravityForm.h"
#include "gui/SpinForm.h"
#include "gui/LoadForm.h"
#include "gui/MeasuredForm.h"
#include "gui/MaterialWindow.h"
#include "gui/MetricPlot.h"
#include "gui/PlasticCurveView.h"
#include "gui/Markers.h"
#include "gui/Style.h"
#include "gui/TimePlot.h"
#include "gui/Graph.h"
#include "gui/KeptPicture.h"
#include "gui/WrapLayout.h"

#include "core/ApplicationInfo.h"
#include "core/Job.h"
#include "core/LoadChoice.h"
#include "core/MaterialChoice.h"
#include "core/MaterialImport.h"
#include "core/MaterialSave.h"
#include "core/MaterialCard.h"
#include "core/FoamFit.h"
#include "core/PlasticCurve.h"
#include "core/StudyEdit.h"
#include "mesh/Surface.h"
#include "core/StudyOutline.h"
#include "core/StudyRun.h"
#include "core/Toolkit.h"
#include "mesh/Groups.h"
#include "mesh/GroupsFile.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"
#include "core/FileWrite.h"

#include <QActionGroup>
#include <QDialog>
#include <QDialogButtonBox>
#include <QToolButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QDockWidget>
#include <QSaveFile>
#include <QSpinBox>
#include <QFileDialog>
#include <QCryptographicHash>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QInputDialog>
#include <QEventLoop>
#include <QCloseEvent>
#include <QMessageBox>
#include <QRegularExpression>
#include <QVersionNumber>
#include <QProgressDialog>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QDropEvent>
#include <QDragEnterEvent>
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QFont>
#include <QPainter>
#include <QPalette>
#include <QProgressBar>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QScrollArea>
#include <QSlider>
#include <QSplitter>
#include <QSettings>
#include <QTimer>
#include <QTableWidget>
#include <QMouseEvent>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>
#include <utility>
#include <tuple>
#include <memory>
#include <array>
#include <set>
#include <QStatusBar>
#include <QStyle>
#include <QTabBar>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <QVTKOpenGLNativeWidget.h>
#include <vtkActor.h>
#include <vtkAppendPolyData.h>
#include <vtkArrowSource.h>
#include <vtkConeSource.h>
#include <vtkTransform.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkCamera.h>
#include <vtkDataSetSurfaceFilter.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkLightKit.h>
#include <vtkNew.h>
#include <vtkPolyDataMapper.h>
#include <vtkPointData.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkCellPicker.h>
#include <vtkIdList.h>
#include <vtkCellArray.h>
#include <vtkPoints.h>
#include <vtkStaticCellLocator.h>
#include <vtkCellData.h>
#include <vtkUnsignedCharArray.h>
#include <vtkTubeFilter.h>
#include <vtkLineSource.h>
#include <vtkPolyData.h>
#include <vtkCommand.h>

#include <QProcess>
#include <QStandardPaths>

namespace gf::gui {

namespace {


// GridForge's identity (David, 2026-11-17): ParaView's layout, but its own
// colours, so the two are told apart at a glance. Ember orange for the
// accent (selections, the selected tab's line, Apply: gui/Style),
// dark graphite for the view.
// How long a message shows over the next step, milliseconds; it stays in Messages.
constexpr int messageTime = 4000, problemTime = 8000;

// One line, shortened to the room there is; the whole of it in its tip.
class HintLabel : public QLabel
{
public:
    using QLabel::QLabel;
    QSize minimumSizeHint() const override { return {60, QLabel::minimumSizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setPen(parentWidget()->palette().color(QPalette::WindowText));  // as the status bar's messages
        p.drawText(contentsRect(), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(text(), Qt::ElideRight, contentsRect().width()));
    }
};

// The tree's icon for an outline item: FreeCAD's FEM icons for what FreeCAD
// users know (supports, loads, materials, the mesh), ParaView's for the rest.
QIcon iconFor(const core::OutlineItem &item)
{
    const QString &t = item.title;
    if (item.kind == "mesh")
        return icon("FEM_MeshNetgenFromShape");
    if (item.kind == "material" || item.kind == "materials")
        return icon("FEM_MaterialSolid");
    if (item.kind == "step" || item.kind == "steps")
        return icon("FEM_Analysis");
    if (item.kind == "results")
        return icon("FEM_PostPipelineFromResult");
    if (item.kind == "group" || item.kind == "groups")
        return icon("pqSelectBlock");
    if (item.kind == "jobs" || item.kind == "job")
        return icon("pqVcrPlay");
    if (item.kind == "geometry")
        return icon("pqOpen");
    if (item.kind == "contact" || item.kind == "contacts")
        return icon("FEM_ConstraintContact");
    if (t.startsWith("Fixed"))
        return icon("FEM_ConstraintFixed");
    if (t.startsWith("Force"))
        return icon("FEM_ConstraintForce");
    if (t.startsWith("Pressure"))
        return icon("FEM_ConstraintPressure");
    if (t.startsWith("Gravity"))
        return icon("FEM_ConstraintSelfWeight");
    if (item.kind == "support" || item.kind == "load" || item.kind == "supports")
        return icon("FEM_ConstraintDisplacement");
    return {};
}

// An icon with a round badge in its lower right corner, as Range FEA marks
// its icons' variants: the checklist's mark (window redesign, step 7).
QIcon badged(const QIcon &base, const QColor &colour)
{
    QIcon out;
    for (int size : {16, 24, 32}) {
        QPixmap p = base.pixmap(size, size);
        if (p.isNull()) {
            p = QPixmap(size, size);
            p.fill(Qt::transparent);
        }
        QPainter paint(&p);
        paint.setRenderHint(QPainter::Antialiasing);
        const double r = size * 0.25;
        const QPointF centre(size - r - 0.5, size - r - 0.5);
        paint.setPen(QPen(Qt::white, size / 16.0));
        paint.setBrush(colour);
        paint.drawEllipse(centre, r, r);
        paint.end();
        out.addPixmap(p);
    }
    return out;
}

void addItems(QTreeWidgetItem *parent, QTreeWidget *tree, const std::vector<core::OutlineItem> &items)
{
    for (const core::OutlineItem &i : items) {
        auto *row = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree);
        row->setText(0, i.title);
        row->setText(1, i.detail);
        row->setToolTip(0, i.detail.isEmpty() ? i.title : i.title + ": " + i.detail);
        row->setToolTip(1, i.detail);
        row->setIcon(0, iconFor(i));
        // The checklist: done in green, missing in amber, and why.
        if (i.status == "done") {
            row->setIcon(0, badged(iconFor(i), toneColour(Tone::Done)));
        } else if (i.status == "missing") {
            row->setIcon(0, badged(iconFor(i), toneColour(Tone::Warning)));
            row->setToolTip(0, i.statusNote);
        }
        row->setData(0, Qt::UserRole + 2, i.status);
        row->setData(0, Qt::UserRole, i.key);
        row->setData(0, Qt::UserRole + 1, i.kind);
        addItems(row, tree, i.children);
    }
}

QString unitsText(core::Units u)
{
    return u == core::Units::MetreNewtonSecond ? QStringLiteral("m, N, s, Pa") : QStringLiteral("mm, N, s, MPa");
}

QDockWidget *dock(QMainWindow *w, const QString &title, const QString &name, QWidget *content)
{
    auto *d = new QDockWidget(title, w);
    d->setObjectName(name);
    d->setWidget(content);
    return d;
}

// A tree item in words: its name, and its value when it has one.
QString itemWords(const QTreeWidgetItem *item)
{
    return item->text(1).isEmpty() ? item->text(0) : item->text(0) + ", " + item->text(1);
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(core::applicationName());  // the name alone, as FreeCAD and ParaView
    // GridForge's mark (packaging/gridforge.svg) as the application's icon,
    // so the window, its taskbar button and every dialog carry it.
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/gridforge.svg")));
    // On Wayland the dock and the task switcher look it up by this name instead:
    // packaging/gridforge.desktop, without its ending.
    QGuiApplication::setDesktopFileName(QStringLiteral("gridforge"));
    QPalette accent = palette();
    accent.setColor(QPalette::Highlight, emberTint);
    accent.setColor(QPalette::HighlightedText, accent.color(QPalette::WindowText));
    setPalette(accent);
    setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowTabbedDocks);
    setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);  // as ParaView

    // The centre: layout tabs over the view, as ParaView's.
    auto *centre = new QWidget(this);
    auto *column = new QVBoxLayout(centre);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    m_layouts = new QTabBar(centre);
    m_layouts->setObjectName(QStringLiteral("layouts"));
    m_layouts->setExpanding(false);  // tabs at the left, as ParaView's
    // Both tabs always whole, however full the row beside them.
    m_layouts->setUsesScrollButtons(false);
    m_layouts->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_layouts->addTab(tr("Model"));
    m_layouts->addTab(tr("Results"));
    connect(m_layouts, &QTabBar::currentChanged, this, &MainWindow::showLayer);
    m_view = new QVTKOpenGLNativeWidget(centre);
    m_view->setObjectName(QStringLiteral("view"));
    vtkNew<vtkGenericOpenGLRenderWindow> window;
    vtkNew<vtkRenderer> renderer;
    renderer->GradientBackgroundOn();  // graphite, lighter towards the top: not ParaView's blue-grey
    renderer->SetBackground(graphiteBottom[0], graphiteBottom[1], graphiteBottom[2]);
    renderer->SetBackground2(graphiteTop[0], graphiteTop[1], graphiteTop[2]);
    window->AddRenderer(renderer);
    m_renderer = renderer;
    // The legend placed for the view's size as it is drawn, resized or not.
    renderer->AddObserver(vtkCommand::StartEvent, this, &MainWindow::placeLegend);
    vtkNew<vtkLightKit> lights;  // a key, fill and back light, as ParaView's light kit
    lights->AddLightsToRenderer(renderer);
    // What is drawn over all of it, by the same camera and lights.
    vtkNew<vtkRenderer> over;
    window->SetNumberOfLayers(2);
    over->SetLayer(1);
    over->InteractiveOff();
    over->SetActiveCamera(renderer->GetActiveCamera());
    lights->AddLightsToRenderer(over);
    window->AddRenderer(over);
    m_over = over;
    m_view->setRenderWindow(window);
    m_view->installEventFilter(this);
    m_view->setMouseTracking(true);  // the face under the mouse, before a click
    // The row over the view: its Model and Results tabs, then the step
    // chooser and the result controls (buildActions), near what they act
    // on rather than in a toolbar row of their own (docs/window-redesign.md).
    auto *viewRow = new QWidget(centre);
    viewRow->setObjectName(QStringLiteral("viewRow"));
    m_viewBar = new QHBoxLayout(viewRow);
    m_viewBar->setContentsMargins(0, 0, 0, 0);
    m_viewBar->setSpacing(6);
    m_viewBar->addWidget(m_layouts, 0, Qt::AlignBottom);
    column->addWidget(viewRow);
    column->addWidget(m_view, 1);
    setCentralWidget(centre);

    // The one next step, in the status bar as FreeCAD's hints and Abaqus' prompt (David,
    // 2026-12-25; an ember banner over the view before). A message shows over it for a while.
    m_nextStep = new HintLabel(this);
    m_nextStep->setObjectName(QStringLiteral("nextStep"));
    statusBar()->addWidget(m_nextStep, 1);

    buildDocks();
    buildActions();

    m_progress = new QProgressBar(this);
    m_progress->setObjectName(QStringLiteral("jobProgress"));
    m_progress->setRange(0, 100);
    m_progress->setMaximumWidth(160);
    m_progress->setVisible(false);
    statusBar()->addPermanentWidget(m_progress);
    m_hiddenSays = new QLabel(this);
    m_hiddenSays->setObjectName(QStringLiteral("hiddenSolids"));
    m_hiddenSays->setToolTip(tr("Not drawn, and still in the study. View, Show All Solids brings them back."));
    m_hiddenSays->hide();
    statusBar()->addPermanentWidget(m_hiddenSays);
    m_units = new QLabel(this);
    m_units->setObjectName(QStringLiteral("units"));
    statusBar()->addPermanentWidget(m_units);
    connect(&m_runner, &core::JobRunner::line, this, &MainWindow::onJobLine);
    connect(&m_runner, &core::JobRunner::finished, this, &MainWindow::onJobFinished);

    connect(&m_prepareWatch, &QFutureWatcher<RunReady>::finished, this, &MainWindow::onRunPrepared);
    connect(&m_mappedWatch, &QFutureWatcher<MappedSeen>::finished, this, &MainWindow::onMappedRead);
    connect(&m_lookWatch, &QFutureWatcher<Looked>::finished, this, &MainWindow::onLooked);
    connect(&m_lookDrawWatch, &QFutureWatcher<LookDrawn>::finished, this, &MainWindow::onLookDrawn);
    connect(&m_meshWatch, &QFutureWatcher<MeshDone>::finished, this, &MainWindow::onMeshed);
    connect(&m_resultsWatch, &QFutureWatcher<ResultsRead>::finished, this, &MainWindow::onResultsRead);
    connect(&m_compareWatch, &QFutureWatcher<ComparisonsDone>::finished, this, &MainWindow::onCompared);
    connect(&m_meshRun, &core::MeshRun::finished, this, &MainWindow::onMeshRunEnded);
    connect(&m_studyRun, &StudyRun::line, this, &MainWindow::onStudyLine);
    connect(&m_studyRun, &StudyRun::finished, this, &MainWindow::onRestFinished);
    connect(&m_statusQuery, &StatusQuery::answered, this, &MainWindow::onStatus);
    resize(1400, 900);
    // Messages and its neighbours start low, once the window has its size.
    if (auto *messages = findChild<QDockWidget *>(QStringLiteral("messagesDock")))
        resizeDocks({messages}, {110}, Qt::Vertical);
    // The Study tree two thirds of the left column, Properties the rest, as
    // FreeCAD's tree has most of its column (David, 2026-12-14).
    auto *study = findChild<QDockWidget *>(QStringLiteral("studyDock"));
    auto *properties = findChild<QDockWidget *>(QStringLiteral("propertiesDock"));
    if (study && properties) {
        const int both = study->height() + properties->height();
        resizeDocks({study, properties}, {both * 2 / 3, both - both * 2 / 3}, Qt::Vertical);
    }
    // Each dock named once: by its tab in a group, else by its title bar.
    // A tab dragged away takes its dock out of the group, as the title bar
    // it no longer shows would (Qt does so only with GroupedDragging).
    setDockOptions(dockOptions() | QMainWindow::GroupedDragging);
    for (QDockWidget *d : findChildren<QDockWidget *>()) {
        connect(d, &QDockWidget::topLevelChanged, this, &MainWindow::nameDocksOnce);
        connect(d, &QDockWidget::dockLocationChanged, this, &MainWindow::nameDocksOnce);
        connect(d, &QDockWidget::visibilityChanged, this, &MainWindow::nameDocksOnce);
    }
    nameDocksOnce();
}

MainWindow::~MainWindow()
{
    // First, nothing that ends while the window goes may call it: the
    // runner stops a running solve as it is destroyed, after the members
    // declared after it, and its end called onJobFinished on a half-gone
    // window (review 2026-11-28; the walkthrough's closing case).
    m_runner.disconnect(this);
    m_meshRun.disconnect(this);
    // QWidget's destructor hides the docks, and each says so (nameDocksOnce)
    // to a window already past its own destructor (UBSan, 2026-12-14).
    for (QDockWidget *d : findChildren<QDockWidget *>())
        d->disconnect(this);
    // gf-study's two processes end as their objects go (gui/StudyProcess):
    // the status at once, the other steps as Stop stops them.
    m_statusQuery.disconnect(this);
    m_studyRun.disconnect(this);
    m_prepareWatch.disconnect(this);
    m_prepareWatch.waitForFinished();
    m_mappedWatch.disconnect(this);
    m_mappedWatch.waitForFinished();
    m_lookWatch.disconnect(this);
    m_lookWatch.waitForFinished();
    m_lookDrawWatch.disconnect(this);
    m_lookDrawWatch.waitForFinished();
    m_meshWatch.disconnect(this);
    m_meshWatch.waitForFinished();
    m_resultsWatch.disconnect(this);
    m_resultsWatch.waitForFinished();
    m_compareWatch.disconnect(this);
    m_compareWatch.waitForFinished();
    for (vtkObject *o : std::initializer_list<vtkObject *>{m_meshActor, m_edgesActor})
        if (o)
            o->UnRegister(nullptr);
}

void MainWindow::buildDocks()
{
    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("studyTree"));
    m_tree->setColumnCount(2);
    m_tree->setHeaderHidden(true);
    // Names only, as FreeCAD's and ParaView's trees: an item's value is
    // shown in Properties when it is selected, so the column stays narrow
    // and the view keeps the room (David, 2026-12-14). The values are kept
    // in the second column, hidden.
    m_tree->setColumnHidden(1, true);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    auto chosen = [this](QTreeWidgetItem *now) {
        if (now && m_readAgain) {
            m_readAgain = false;
            QTimer::singleShot(0, this, [this, folder = m_study.folder, key = now->data(0, Qt::UserRole).toString()] {
                if (m_study.folder == folder && openStudy(folder) && !key.isEmpty())
                    selectKey(key);
            });
        }
        showProperties(now);
        updateActions();  // Run Again: on a step under Runs
        // A step's support or load shown in its step, lit in ember.
        const QString key = now ? now->data(0, Qt::UserRole).toString() : QString();
        const QStringList parts = key.split(':');
        if ((parts.value(0) == "load" || parts.value(0) == "support") && parts.size() == 3 && m_step
            && parts[1].toInt() < m_step->count() && parts[1].toInt() != m_step->currentIndex())
            m_step->setCurrentIndex(parts[1].toInt());  // redraws
        else
            refreshMarkers();
    };
    connect(m_tree, &QTreeWidget::currentItemChanged, this, chosen);
    // The item that is chosen already, clicked: back to it from a form that
    // adds something, which a click on it did not leave.
    connect(m_tree, &QTreeWidget::itemClicked, this, [this, chosen](QTreeWidgetItem *item) {
        if (item == m_tree->currentItem() && fillingInNew())
            chosen(item);
    });

    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, &MainWindow::treeMenu);
    // Named anew in place, as FreeCAD's tree does.
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int column) {
        if (item != m_renaming || column != 0)
            return;
        m_renaming = nullptr;
        // Once the editor is done with the item: the tree is made again.
        QTimer::singleShot(0, this, [this, key = item->data(0, Qt::UserRole).toString(), to = item->text(0)] {
            renamed(key, key.startsWith("step:") ? m_study.setup.steps.at(size_t(key.mid(5).toInt())).name : key.section(':', 1), to);
        });
    });

    m_properties = new QWidget(this);
    m_properties->setObjectName(QStringLiteral("properties"));
    m_propertyForm = new MeasuredForm(m_properties);
    // A long label over its field where the panel is too narrow for both.
    m_propertyForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_information = new QLabel(this);
    m_information->setObjectName(QStringLiteral("information"));
    m_information->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_information->setWordWrap(true);
    m_information->setMargin(8);

    m_messages = new QPlainTextEdit(this);
    m_messages->setObjectName(QStringLiteral("messages"));
    m_messages->setReadOnly(true);
    m_job = new QPlainTextEdit(this);
    m_job->setObjectName(QStringLiteral("job"));
    m_job->setReadOnly(true);
    // The run's residuals drawn beside its lines, shown from the first.
    m_metricPlot = new MetricPlot(this);
    m_metricPlot->setObjectName(QStringLiteral("jobPlot"));
    m_metricPlot->hide();
    auto *jobSplit = new QSplitter(Qt::Horizontal, this);
    jobSplit->setObjectName(QStringLiteral("jobSplit"));
    jobSplit->addWidget(m_job);
    jobSplit->addWidget(m_metricPlot);
    jobSplit->setStretchFactor(0, 1);
    jobSplit->setStretchFactor(1, 1);
    m_deck = new QPlainTextEdit(this);
    m_deck->setObjectName(QStringLiteral("deck"));
    m_deck->setReadOnly(true);
    m_deck->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_deck->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_deck->setPlaceholderText(tr("The solver's input deck, as the toolkit writes it when a run starts."));
    // Loads and supports by step: a row each, a column per step; a click
    // selects what set the value, to edit in Properties.
    m_steps = new QTableWidget(this);
    m_steps->setObjectName(QStringLiteral("stepsTable"));
    m_steps->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_steps->setSelectionMode(QAbstractItemView::SingleSelection);
    m_steps->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    connect(m_steps, &QTableWidget::cellClicked, this, [this](int row, int column) {
        const QTableWidgetItem *cell = m_steps->item(row, column);
        const QString key = cell ? cell->data(Qt::UserRole).toString() : QString();
        selectKey(key);
    });
    auto *steps = m_steps;

    QDockWidget *study = dock(this, tr("Study"), "studyDock", m_tree);
    // Scrolled when taller than its dock; long text wraps rather than
    // scrolling sideways.
    auto *propertiesScroll = new QScrollArea(this);
    propertiesScroll->setObjectName(QStringLiteral("propertiesScroll"));
    propertiesScroll->setWidget(m_properties);
    propertiesScroll->setWidgetResizable(true);
    propertiesScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    propertiesScroll->setFrameShape(QFrame::NoFrame);
    QDockWidget *properties = dock(this, tr("Properties"), "propertiesDock", propertiesScroll);
    QDockWidget *information = dock(this, tr("Information"), "informationDock", m_information);
    addDockWidget(Qt::LeftDockWidgetArea, study);
    addDockWidget(Qt::LeftDockWidgetArea, properties);
    splitDockWidget(study, properties, Qt::Vertical);
    tabifyDockWidget(properties, information);
    properties->raise();

    QDockWidget *messages = dock(this, tr("Messages"), "messagesDock", m_messages);
    QDockWidget *job = dock(this, tr("Job"), "jobDock", jobSplit);
    QDockWidget *stepsDock = dock(this, tr("Steps"), "stepsDock", steps);
    QDockWidget *deck = dock(this, tr("Deck"), "deckDock", m_deck);
    m_curvePlot = new CurvePlot(this);
    connect(m_curvePlot, &Graph::saveAsked, this, &MainWindow::saveGraph);
    QDockWidget *compare = dock(this, tr("Measured against Predicted"), "compareDock", m_curvePlot);
    m_sweep = new SweepPanel(this);
    QDockWidget *sweep = dock(this, tr("Parameter Study"), "sweepDock", m_sweep);
    connect(m_sweep, &SweepPanel::runAsked, this, &MainWindow::sweepStudy);
    connect(m_sweep, &SweepPanel::trainAsked, this, &MainWindow::trainModel);
    connect(m_sweep->findChild<SweepPlot *>(), &Graph::saveAsked, this, &MainWindow::saveGraph);
    connect(m_sweep, &SweepPanel::openAsked, this, [this](const QString &folder) { openStudy(folder); });
    connect(m_sweep, &SweepPanel::problem, this, [this](const QString &m) { say(m, Tone::Problem); });
    addDockWidget(Qt::BottomDockWidgetArea, messages);
    tabifyDockWidget(messages, job);
    tabifyDockWidget(job, stepsDock);
    tabifyDockWidget(stepsDock, deck);
    tabifyDockWidget(deck, compare);
    tabifyDockWidget(compare, sweep);
    m_timePlot = new TimePlot(this);
    connect(m_timePlot, &Graph::saveAsked, this, &MainWindow::saveGraph);
    QDockWidget *overTime = dock(this, tr("Over Time"), "overTimeDock", m_timePlot);
    tabifyDockWidget(stepsDock, overTime);
    overTime->hide();  // there with a flow over time (onResultsRead)
    connect(m_timePlot, &TimePlot::timeAsked, this, &MainWindow::showIncrement);
    m_predict = new PredictPanel(this);
    QDockWidget *predict = dock(this, tr("Prediction"), "predictDock", m_predict);
    tabifyDockWidget(sweep, predict);
    connect(m_predict, &PredictPanel::predictAsked, this, [this](const QStringList &arguments) {
        say(tr("Asking the model..."));
        runForPrediction(Predicting::Asked, arguments);
    });
    connect(m_predict, &PredictPanel::solveAsked, this, [this](const QString &plan, const QString &folder) {
        say(tr("Solving what was predicted..."));
        runForPrediction(Predicting::Solving, {"sweep", plan, "-o", folder});
    });
    connect(m_predict, &PredictPanel::openAsked, this, [this](const QString &folder) { openStudy(folder); });
    connect(m_predict, &PredictPanel::solvedAsked, this, [this] {
        const QString latest = latestResults();
        if (latest.isEmpty())
            say(tr("The study has not been solved: press Run (F5)"), Tone::Warning);
        else
            showResults(latest);
    });
    connect(m_predict, &PredictPanel::problem, this, [this](const QString &m) { say(m, Tone::Problem); });
    messages->raise();
    // The left docks run the window's full height and the bottom docks
    // sit under the view only, so the view gets most of the window
    // (docs/window-redesign.md, step 1).
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    resizeDocks({study}, {280}, Qt::Horizontal);  // as FreeCAD's and tomviz's; the user drags it wider
}

void MainWindow::buildActions()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    QAction *open = file->addAction(icon("pqOpen"), tr("&Open Study..."));
    open->setObjectName(QStringLiteral("openStudy"));
    open->setShortcut(QKeySequence::Open);
    connect(open, &QAction::triggered, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Open a study folder"));
        if (!dir.isEmpty())
            openStudy(dir);
    });
    QAction *create = file->addAction(tr("&New Study from Geometry..."));
    create->setObjectName(QStringLiteral("newStudy"));
    create->setShortcut(QKeySequence::New);
    create->setToolTip(tr("A study for a STEP, or a .brep from FreeCAD with its groups"));
    connect(create, &QAction::triggered, this, [this] {
        const QString geometry = QFileDialog::getOpenFileName(
            this, tr("The geometry to study"), {}, tr("Geometry (*.step *.stp *.brep *.brp)"));
        if (!geometry.isEmpty())
            newStudyFrom(geometry);
    });
    setAcceptDrops(true);
    QMenu *examples = file->addMenu(tr("New Study from an &Example"));
    examples->setObjectName(QStringLiteral("examplesMenu"));
    examples->setToolTipsVisible(true);
    for (const core::Example &e :
         core::examples(core::shippedExamplesFolder(QCoreApplication::applicationDirPath(), GF_SHIPPED_EXAMPLES))) {
        QAction *a = examples->addAction(QString(e.title).replace('&', "&&"));
        a->setObjectName("example " + e.name);
        a->setToolTip(tr("Copied into a folder of yours as %1, and opened").arg(e.name));
        connect(a, &QAction::triggered, this, [this, e] {
            const QString into = QFileDialog::getExistingDirectory(this, tr("Where to put the folder %1").arg(e.name));
            if (!into.isEmpty())
                newStudyFromExample(e, into);
        });
    }
    examples->menuAction()->setVisible(!examples->isEmpty());
    QAction *reload = file->addAction(icon("pqReloadFile"), tr("&Reload"));
    reload->setObjectName(QStringLiteral("reloadStudy"));
    connect(reload, &QAction::triggered, this, [this] {
        if (!m_study.folder.isEmpty())
            openStudy(m_study.folder);
    });
    file->addSeparator();
    file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);

    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    edit->setObjectName(QStringLiteral("editMenu"));
    m_undo = edit->addAction(icon("pqUndo"), tr("&Undo"));
    m_undo->setObjectName(QStringLiteral("undo"));
    m_undo->setShortcut(QKeySequence::Undo);
    m_redo = edit->addAction(icon("pqRedo"), tr("&Redo"));
    m_redo->setObjectName(QStringLiteral("redo"));
    m_redo->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});
    for (QAction *a : {m_undo, m_redo}) {
        a->setEnabled(false);
        a->setToolTip(tr("The study's last change, taken back or made again. Runs and files brought in are kept"));
    }
    connect(m_undo, &QAction::triggered, this, [this] { stepBack(false); });
    connect(m_redo, &QAction::triggered, this, [this] { stepBack(true); });

    edit->addSeparator();
    m_renameItem = edit->addAction(tr("Rena&me"));
    m_renameItem->setObjectName(QStringLiteral("renameItem"));
    m_renameItem->setShortcut(Qt::Key_F2);
    m_deleteItem = edit->addAction(icon("pqDelete"), tr("&Delete"));
    m_deleteItem->setObjectName(QStringLiteral("deleteItem"));
    m_deleteItem->setShortcut(QKeySequence::Delete);
    for (QAction *a : {m_renameItem, m_deleteItem}) {
        a->setShortcutContext(Qt::WidgetShortcut);  // in the tree: Delete in a field is the field's
        a->setToolTip(tr("What is chosen in the Study tree"));
        m_tree->addAction(a);
    }
    connect(m_renameItem, &QAction::triggered, this, &MainWindow::renameShown);
    connect(m_deleteItem, &QAction::triggered, this, &MainWindow::deleteShown);

    QMenu *view = menuBar()->addMenu(tr("&View"));
    for (QDockWidget *d : findChildren<QDockWidget *>())
        view->addAction(d->toggleViewAction());
    view->addSeparator();
    // Space as FreeCAD's, and only in the view: elsewhere it presses a button.
    m_hideSolid = view->addAction(tr("Hide Picked Solid"));
    m_hideSolid->setObjectName(QStringLiteral("hideSolid"));
    m_hideSolid->setShortcut(Qt::Key_Space);
    m_hideSolid->setShortcutContext(Qt::WidgetShortcut);
    m_hideSolid->setToolTip(tr("Not drawn, so that the face it is joined by can be picked; it stays in the study"));
    m_view->addAction(m_hideSolid);
    connect(m_hideSolid, &QAction::triggered, this, [this] {
        std::set<int> hidden = m_hidden;
        for (int v : solidsOf(m_picked))
            hidden.insert(v);
        if (std::any_of(m_picked.begin(), m_picked.end(), [this](int f) { return mesh::solidsOfFace(m_mesh, f).empty(); }) || hidden == m_hidden)
            return;
        const std::vector<int> shown = shownSolids();
        if (std::all_of(shown.begin(), shown.end(), [&](int v) { return hidden.count(v) > 0; }))
            say(tr("Not hidden: nothing would be left to see."), Tone::Warning);
        else
            hideSolids(hidden);
    });
    m_showSolids = view->addAction(tr("Show All Solids"));
    m_showSolids->setObjectName(QStringLiteral("showSolids"));
    connect(m_showSolids, &QAction::triggered, this, [this] { hideSolids({}); });
    QMenu *studyMenu = menuBar()->addMenu(tr("&Study"));
    m_replaceGeometry = studyMenu->addAction(tr("Replace Geometry..."));
    m_replaceGeometry->setObjectName(QStringLiteral("replaceGeometry"));
    m_replaceGeometry->setToolTip(tr("A new version of the part in place of this one; the old file is kept, and each "
                                     "group's faces are checked on the new one"));
    connect(m_replaceGeometry, &QAction::triggered, this, [this] {
        const QString geometry = QFileDialog::getOpenFileName(this, tr("The new geometry"), m_study.folder,
                                                              tr("Geometry (*.step *.stp *.brep *.brp)"));
        if (!geometry.isEmpty())
            replaceGeometry(geometry);
    });
    studyMenu->addSeparator();
    m_addFreecadGroups = studyMenu->addAction(tr("Add Groups From FreeCAD"));
    m_addFreecadGroups->setObjectName(QStringLiteral("addFreecadGroups"));
    m_addFreecadGroups->setToolTip(tr("The groups named in FreeCAD, from the group file beside the geometry"));
    connect(m_addFreecadGroups, &QAction::triggered, this, &MainWindow::addFreecadGroups);
    m_solveWith = studyMenu->addMenu(tr("Solve With"));
    m_solveWith->setObjectName(QStringLiteral("solveWith"));
    connect(m_solveWith, &QMenu::aboutToShow, this, &MainWindow::offerSolvers);
    m_addMaterial = studyMenu->addAction(tr("Add Material..."));
    m_addMaterial->setObjectName(QStringLiteral("addMaterial"));
    m_addMaterial->setToolTip(tr("A material from a FreeCAD card or its values, or a hyperfoam by its terms, for a group of solids"));
    connect(m_addMaterial, &QAction::triggered, this, &MainWindow::addMaterialFromWindow);
    m_saveCard = studyMenu->addAction(tr("Save Material to My Cards"));
    m_saveCard->setObjectName(QStringLiteral("saveCard"));
    m_saveCard->setToolTip(tr("The material chosen in the Study tree, its values as a card to choose in other studies"));
    connect(m_saveCard, &QAction::triggered, this, &MainWindow::saveShownCard);
    // For those who want them; nothing asks for them.
    m_giveDirections = studyMenu->addAction(tr("Values by Direction"));
    m_giveDirections->setObjectName(QStringLiteral("giveDirections"));
    m_giveDirections->setToolTip(tr("The material chosen in the Study tree gets a stiffness for each of its own X, Y and Z, all alike until you change them. A card may have them already"));
    connect(m_giveDirections, &QAction::triggered, this, [this] {
        const QString material = selectedKey().section(':', 1);
        QString error;
        if (!core::makeByDirection(m_study.folder, material, &error)) {
            say(tr("Cannot: %1").arg(error), Tone::Problem);
            return;
        }
        say(tr("%1 now has a stiffness for each direction, all alike until you change them").arg(material), Tone::Done);
        reopenAt("material:" + material);
    });
    m_giveLimits = studyMenu->addAction(tr("Strength Limits..."));
    m_giveLimits->setObjectName(QStringLiteral("giveLimits"));
    m_giveLimits->setToolTip(tr("How much the material chosen in the Study tree takes, pulled, pressed and sheared, along its own X, Y and Z; a solve then says how near each part comes"));
    connect(m_giveLimits, &QAction::triggered, this, [this] {
        m_limitsFor = selectedKey().section(':', 1);
        showProperties(m_tree->currentItem());
        if (auto *first = m_properties->findChild<QLineEdit *>("limit:" + core::limitKey("X", false)))
            first->setFocus();
    });
    m_giveSwelling = studyMenu->addAction(tr("Swelling in Water..."));
    m_giveSwelling->setObjectName(QStringLiteral("giveSwelling"));
    m_giveSwelling->setToolTip(tr("The material chosen in the Study tree takes up water from a salt bath and swells, as gels and tissues do; solved by FEBio"));
    connect(m_giveSwelling, &QAction::triggered, this, [this] {
        m_swellingFor = selectedKey().section(':', 1);
        showProperties(m_tree->currentItem());
        if (auto *first = m_properties->findChild<QLineEdit *>("swelling:charge"))
            first->setFocus();
    });
    m_giveFilm = studyMenu->addAction(tr("Mesh as a Thin Film..."));
    m_giveFilm->setObjectName(QStringLiteral("giveFilm"));
    m_giveFilm->setToolTip(tr("A tape, a foil, a coating or a board: meshed by prisms straight through it, layer by layer, where tetrahedra would need millions"));
    connect(m_giveFilm, &QAction::triggered, this, [this] {
        m_filmFor = selectedKey().section(':', 1);
        showProperties(m_tree->currentItem());
        if (auto *form = m_properties->findChild<QWidget *>("filmForm"))
            QTimer::singleShot(0, form, [form] {
                for (QWidget *up = form->parentWidget(); up; up = up->parentWidget())
                    if (auto *area = qobject_cast<QScrollArea *>(up))
                        area->ensureWidgetVisible(form);
            });
    });
    m_giveMapped = studyMenu->addAction(tr("Values from a File..."));
    m_giveMapped->setObjectName(QStringLiteral("giveMapped"));
    m_giveMapped->setToolTip(tr("The group of solids chosen in the Study tree takes its density or its material's directions place by place, from a file of voxels (.vti) or cells (.vtu)"));
    connect(m_giveMapped, &QAction::triggered, this, [this] {
        const QString group = selectedKey().section(':', 1);
        const QString path = QFileDialog::getOpenFileName(this, tr("Values place by place for %1").arg(group), m_study.folder, tr("VTK files (*.vti *.vtu);;All files (*)"));
        if (!path.isEmpty())
            readMapped(group, path);
    });
    m_askMaterialAxes = studyMenu->addAction(tr("Stress in the Material's Axes"));
    m_askMaterialAxes->setObjectName(QStringLiteral("askMaterialAxes"));
    m_askMaterialAxes->setCheckable(true);
    m_askMaterialAxes->setToolTip(tr("The step chosen in the Study tree also gives its stress along each material's own X, Y and Z"));
    connect(m_askMaterialAxes, &QAction::triggered, this, [this](bool on) {
        const QString key = selectedKey();
        QString error;
        if (!core::setStepOutput(m_study.folder, key.section(':', 1).toInt(), core::kStressInMaterialAxes, on, &error)) {
            say(tr("Cannot: %1").arg(error), Tone::Problem);
            return;
        }
        say(on ? tr("The step also gives the stress in the material's axes") : tr("The step no longer gives the stress in the material's axes"), Tone::Done);
        reopenAt(key);
    });
    m_askLayers = studyMenu->addAction(tr("Stress by Layer"));
    m_askLayers->setObjectName(QStringLiteral("askLayers"));
    m_askLayers->setCheckable(true);
    m_askLayers->setToolTip(tr("The step chosen in the Study tree also gives a film's stress at both sides of each layer, with what pulls and shears the layers apart"));
    connect(m_askLayers, &QAction::triggered, this, [this](bool on) {
        const QString key = selectedKey();
        QString error;
        if (!core::setStepOutput(m_study.folder, key.section(':', 1).toInt(), core::kStressByLayer, on, &error)) {
            say(tr("Cannot: %1").arg(error), Tone::Problem);
            return;
        }
        say(on ? tr("The step also gives the stress layer by layer") : tr("The step no longer gives the stress layer by layer"), Tone::Done);
        reopenAt(key);
    });
    m_addStep = studyMenu->addAction(tr("Add Step..."));
    m_addStep->setObjectName(QStringLiteral("addStep"));
    m_addStep->setToolTip(tr("A static, buckling or natural frequency step after the last; what a step changes stays for the next, "
                             "unless it replaces what came before"));
    connect(m_addStep, &QAction::triggered, this, &MainWindow::showStepForm);
    m_addContact = studyMenu->addAction(tr("Add Contact..."));
    m_addContact->setObjectName(QStringLiteral("addContact"));
    m_addContact->setToolTip(tr("Two groups of faces that may touch, face to face; the mesh then keeps touching "
                                "solids apart"));
    connect(m_addContact, &QAction::triggered, this, &MainWindow::showContactForm);
    studyMenu->addSeparator();
    m_compareTest = studyMenu->addAction(tr("Compare with a Test..."));
    m_compareTest->setObjectName(QStringLiteral("compareTest"));
    m_compareTest->setToolTip(tr("A test's curve, as MatterSense analyzed it, beside the run's"));
    connect(m_compareTest, &QAction::triggered, this, [this] { showCompareForm(); });
    QMenu *run = menuBar()->addMenu(tr("&Run"));
    QMenu *resultsMenu = menuBar()->addMenu(tr("R&esults"));
    resultsMenu->setObjectName(QStringLiteral("resultsMenu"));
    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->setObjectName(QStringLiteral("helpMenu"));
    for (const auto &[name, text, page] :
         {std::tuple{"helpFirstStudy", tr("&Your First Study"), "docs/first-study.md"},
          std::tuple{"helpExamples", tr("&Examples"), "examples"},
          std::tuple{"helpReadme", tr("GridForge on the &Web"), "README.md"}}) {
        QAction *a = help->addAction(text);
        a->setObjectName(QLatin1String(name));
        const QString url = QStringLiteral("https://github.com/katalystnord/GridForge/blob/main/") + QLatin1String(page);
        a->setToolTip(url);
        connect(a, &QAction::triggered, this, [url] { QDesktopServices::openUrl(QUrl(url)); });
    }

    QToolBar *main = addToolBar(tr("Main"));
    main->setObjectName(QStringLiteral("mainToolbar"));
    main->addAction(open);
    main->addAction(reload);

    QToolBar *runBar = addToolBar(tr("Run"));
    runBar->setObjectName(QStringLiteral("runToolbar"));
    m_runAction = run->addAction(icon("pqVcrPlay"), tr("&Run"));
    m_runAction->setObjectName(QStringLiteral("run"));
    m_runAction->setShortcut(Qt::Key_F5);
    m_runAction->setToolTip(tr("Solve the study (F5)"));
    connect(m_runAction, &QAction::triggered, this, &MainWindow::run);
    m_runAgain = run->addAction(icon("pqVcrPlay"), tr("Run &Again"));
    m_runAgain->setObjectName(QStringLiteral("runAgain"));
    m_runAgain->setToolTip(tr("Run the step chosen under Runs again, though it is up to date, and what then "
                              "comes after it (gf-study run --again)"));
    connect(m_runAgain, &QAction::triggered, this, [this] {
        if (const QString id = chosenRun(); !id.isEmpty() && !unapplied())
            runRest({id});
    });
    m_refine = run->addAction(tr("Re&fine by Error..."));
    m_refine->setObjectName(QStringLiteral("refine"));
    m_refine->setToolTip(tr("Mesh the study again by its last solve's stress error, a finer mesh and a solve on it "
                            "added each pass, until every node is under the target or the peak settles "
                            "(gf-study refine)"));
    m_refineTip = m_refine->toolTip();
    connect(m_refine, &QAction::triggered, this, [this] {
        if (unapplied())
            return;
        QInputDialog d(this);
        d.setObjectName(QStringLiteral("refineTarget"));
        d.setWindowTitle(tr("Refine by Error"));
        d.setLabelText(tr("The stress error to bring every node under, in percent of the part's highest stress:"));
        d.setInputMode(QInputDialog::DoubleInput);
        d.setDoubleRange(0.1, 100);
        d.setDoubleDecimals(1);
        d.setDoubleValue(5);
        if (d.exec() == QDialog::Accepted && !m_study.folder.isEmpty())
            refineStudy(d.doubleValue());
    });
    m_quickLook = run->addAction(tr("&Quick Look"));
    m_quickLook->setObjectName(QStringLiteral("quickLook"));
    m_quickLook->setToolTip(tr("Solve the study on elements twice as large, beside it, to see sooner whether its loads and "
                               "supports do what was meant; the study itself is not touched (gf-study look)"));
    m_quickLookTip = m_quickLook->toolTip();
    connect(m_quickLook, &QAction::triggered, this, [this] {
        if (!unapplied())
            quickLook();
    });
    m_checkMesh = run->addAction(tr("&Check Against the Mesh..."));
    m_checkMesh->setObjectName(QStringLiteral("checkMesh"));
    m_checkMesh->setToolTip(tr("Solve the study on three meshes, each finer, and say how far its results can be "
                               "trusted against the mesh; the study itself is not touched (gf-study converge)"));
    connect(m_checkMesh, &QAction::triggered, this, [this] {
        if (unapplied())
            return;
        // What it costs, before it starts: sizes over 1.5 twice, so 1.5^6
        // times the elements.
        double elements = 0;
        if (!m_mesh.points.empty())
            elements = double(m_mesh.points.front().grid->GetNumberOfCells());
        QMessageBox ask(QMessageBox::Question, tr("Check Against the Mesh"),
                        tr("The study is solved three times: on its own mesh, then with every element 1.5 and 2.25 "
                           "times smaller. The finest has about 11 times the elements%1, and takes that much longer "
                           "or more.\n\nThe three are kept in %2; the study is not touched. Stop ends it.")
                            .arg(elements > 0 ? tr(", some %L1").arg(qRound64(elements * std::pow(1.5, 6) / 1000) * 1000)
                                              : QString(),
                                 core::meshCheckFolder(m_study.folder)),
                        QMessageBox::Ok | QMessageBox::Cancel, this);
        ask.setObjectName(QStringLiteral("meshCheck"));
        ask.button(QMessageBox::Ok)->setText(tr("Check"));
        if (ask.exec() == QMessageBox::Ok && !m_study.folder.isEmpty())
            checkAgainstMesh();
    });
    QAction *vary = run->addAction(tr("&Parameter Study..."));
    vary->setObjectName(QStringLiteral("parameterStudy"));
    vary->setToolTip(tr("Solve the study over a range of values: a load, a material's value, a dimension of the part; "
                        "every case kept, the study itself not touched (gf-study sweep)"));
    auto raised = [this](const char *name) {
        if (auto *d = findChild<QDockWidget *>(QLatin1String(name))) {
            d->show();
            d->raise();
            if (d->height() < 290 && !d->isFloating())
                resizeDocks({d}, {290}, Qt::Vertical);  // room for the plan; dragged as the others
        }
    };
    connect(vary, &QAction::triggered, this, [raised] { raised("sweepDock"); });
    QAction *ask = run->addAction(tr("P&redict..."));
    ask->setObjectName(QStringLiteral("predict"));
    ask->setToolTip(tr("What a model trained on this study's solves says at other values, in place of a solve; always "
                       "said to be a prediction (gf-study predict)"));
    connect(ask, &QAction::triggered, this, [raised] { raised("predictDock"); });
    m_installer = new core::ToolkitInstaller(this);
    connect(m_installer, &core::ToolkitInstaller::progress, this, [this](qint64 done, qint64 total) {
        statusBar()->showMessage(tr("Downloading: %1 of %2 MB").arg(done / 1000000).arg(total / 1000000));
    });
    // One for each toolkit with an installer for this system.
    for (const core::Toolkit &t :
         core::findToolkits(core::shippedToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS)).toolkits)
        if (const core::ToolkitInstall *i = core::installFor(t)) {
            QAction *get = run->addAction(tr("Install %1...").arg(t.name));
            get->setObjectName("install-" + t.id);
            get->setToolTip(i->name);
            connect(get, &QAction::triggered, this, [this, t] { offerInstall(t, false); });
        }
    m_stopAction = run->addAction(icon("pqCancel"), tr("&Stop"));
    m_stopAction->setObjectName(QStringLiteral("stop"));
    m_stopAction->setToolTip(tr("Stop the meshing, or the solve, or the study's other steps (their files are kept)"));
    connect(m_stopAction, &QAction::triggered, this, [this] {
        if (m_installer->running()) {
            m_installer->stop();
        } else if (m_meshRun.running()) {
            m_meshRun.stop();
        } else if (m_studyRun.running()) {
            // gf-study asks its toolkit to stop, as the window's own run does.
            m_studyRun.stop();
        } else if (m_preparing) {
            m_prepareStopped = true;  // the solver is then not started
            m_stopAction->setEnabled(false);
        } else {
            m_runner.stop();
        }
    });
    runBar->addAction(m_runAction);
    runBar->addAction(m_stopAction);

    QToolBar *camera = addToolBar(tr("Camera"));
    camera->setObjectName(QStringLiteral("cameraToolbar"));
    QAction *reset = camera->addAction(icon("pqResetCamera"), tr("Reset Camera"));
    reset->setObjectName(QStringLiteral("resetCamera"));
    connect(reset, &QAction::triggered, this, [this] {
        fitCamera();
        m_view->renderWindow()->Render();
    });
    struct Axis {
        const char *name, *text;
        double d[3], up[3];
    };
    // As ParaView's: +X looks down +X (from -X), with z or y up.
    const Axis axes[] = {{"pqXPlus", "Set view direction to +X", {1, 0, 0}, {0, 0, 1}},
                         {"pqXMinus", "Set view direction to -X", {-1, 0, 0}, {0, 0, 1}},
                         {"pqYPlus", "Set view direction to +Y", {0, 1, 0}, {0, 0, 1}},
                         {"pqYMinus", "Set view direction to -Y", {0, -1, 0}, {0, 0, 1}},
                         {"pqZPlus", "Set view direction to +Z", {0, 0, 1}, {0, 1, 0}},
                         {"pqZMinus", "Set view direction to -Z", {0, 0, -1}, {0, 1, 0}},
                         {"pqIsometricView", "Apply isometric view", {-1, -1, -1}, {0, 0, 1}}};
    for (const Axis &a : axes) {
        QAction *act = camera->addAction(icon(a.name), tr(a.text));
        act->setObjectName(a.name);
        const Axis copy = a;
        connect(act, &QAction::triggered, this,
                [this, copy] { setCamera(copy.d[0], copy.d[1], copy.d[2], copy.up[0], copy.up[1], copy.up[2]); });
    }

    QToolBar *vcr = addToolBar(tr("Increments"));
    vcr->setObjectName(QStringLiteral("vcrToolbar"));
    const struct {
        const char *icon, *name, *text;
        int step;  // -2 first, -1 back, +1 forward, +2 last
    } buttons[] = {{"pqVcrFirst", "firstIncrement", "First increment", -2},
                   {"pqVcrBack", "previousIncrement", "Previous increment", -1},
                   {"pqVcrForward", "nextIncrement", "Next increment", 1},
                   {"pqVcrLast", "lastIncrement", "Last increment", 2}};
    for (const auto &b : buttons) {
        QAction *a = vcr->addAction(icon(b.icon), tr(b.text));
        a->setObjectName(b.name);
        const int step = b.step;
        connect(a, &QAction::triggered, this, [this, step] {
            const int last = m_results->timeCount() - 1;
            showIncrement(step == -2 ? 0 : step == 2 ? last : std::clamp(m_increment + step, 0, last));
        });
        m_vcr << a;
        if (step != -1)
            continue;
        // Played, as ParaView's: from the one shown to the last, or round
        // and round; from the last, from the first again.
        m_play = vcr->addAction(icon("pqVcrPlay"), tr("Play"));
        m_play->setObjectName(QStringLiteral("play"));
        m_play->setCheckable(true);
        connect(m_play, &QAction::toggled, this, [this](bool on) {
            m_play->setIcon(icon(on ? "pqVcrPause" : "pqVcrPlay"));
            m_play->setText(on ? tr("Pause") : tr("Play"));
            if (on && m_results->timeCount() > 1) {
                m_playedAt.start();
                showIncrement(m_increment == m_results->timeCount() - 1 ? 0 : m_increment + 1);
            }
        });
        m_vcr << m_play;
    }
    m_loop = vcr->addAction(icon("pqVcrLoop"), tr("Play round and round"));
    m_loop->setObjectName(QStringLiteral("loop"));
    m_loop->setCheckable(true);
    m_vcr << m_loop;
    m_increments = new QLabel(this);
    m_increments->setObjectName(QStringLiteral("incrementLabel"));
    vcr->addWidget(m_increments);
    vcr->setVisible(false);  // on the Results tab only (showLayer)

    auto *stepBar = new QToolBar(tr("Step"), this);
    m_viewBar->addWidget(stepBar);
    stepBar->setObjectName(QStringLiteral("stepToolbar"));
    stepBar->addWidget(new QLabel(tr(" Step: "), this));
    m_step = new QComboBox(this);
    m_step->setObjectName(QStringLiteral("stepChooser"));
    m_step->setMinimumContentsLength(16);
    m_step->setToolTip(tr("The step whose supports and loads are drawn on the model"));
    stepBar->addWidget(m_step);
    connect(m_step, &QComboBox::currentIndexChanged, this, [this] {
        if (m_renderer)
            refreshMarkers();
    });

    auto *results = new QToolBar(tr("Results"), this);
    results->setObjectName(QStringLiteral("resultsToolbar"));
    m_viewBar->addWidget(results);
    m_viewBar->addStretch(1);
    m_resultsBar = results;
    results->setVisible(false);  // on the Results tab only (showLayer)
    results->addWidget(new QLabel(tr(" Color by: "), this));
    m_colourBy = new QComboBox(this);
    m_colourBy->setObjectName(QStringLiteral("colourBy"));
    m_colourBy->setMinimumContentsLength(16);
    // Its width set, not grown to the longest field's name (shown whole in
    // its list), so the row over the view is not squeezed.
    m_colourBy->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    connect(m_colourBy, &QComboBox::currentTextChanged, this, [this] { showIncrement(m_increment); });
    results->addWidget(m_colourBy);
    // Its colors: a strip of them on the button, the others in its menu.
    m_colorMap = new QToolButton(this);
    m_colorMap->setObjectName(QStringLiteral("colorMap"));
    m_colorMap->setPopupMode(QToolButton::InstantPopup);
    m_colorMap->setIconSize({28, 12});
    auto *maps = new QMenu(m_colorMap);
    auto *oneMap = new QActionGroup(maps);
    for (const ColorMap &m : colorMaps()) {
        QAction *a = maps->addAction(QIcon(colorStrip(m, {28, 12})), tr(m.name));
        a->setObjectName(QStringLiteral("colorMap:") + m.key);
        a->setData(QString::fromLatin1(m.key));
        a->setCheckable(true);
        oneMap->addAction(a);
        connect(a, &QAction::triggered, this, [this, a] {
            const QString property = legendTitle(m_frame.field, m_study.setup.units).name;
            // The usual one again is no choice kept.
            if (a->data().toString() == usualColorMap(m_frame.field))
                m_colorMapOf.erase(property);
            else
                m_colorMapOf[property] = a->data().toString();
            redraw();
        });
    }
    m_colorMap->setMenu(maps);
    results->addWidget(m_colorMap);
    m_rescale = results->addAction(icon("pqResetRange"), tr("Rescale to data range"));
    m_rescale->setObjectName(QStringLiteral("rescale"));
    m_rescale->setToolTip(tr("The colors over the data's own range again; the arrow beside it: over what"));
    connect(m_rescale, &QAction::triggered, this, [this] {
        m_rangeSet.erase(m_frame.field);
        redraw();
    });
    if (auto *button = qobject_cast<QToolButton *>(results->widgetForAction(m_rescale))) {
        auto *menu = new QMenu(button);
        auto *over = new QActionGroup(menu);
        m_overAll = menu->addAction(tr("Over all time points"));
        m_overAll->setObjectName(QStringLiteral("colorsOverAll"));
        m_overAll->setToolTip(tr("A color means the same value at every time point"));
        m_overThis = menu->addAction(tr("Over the time point shown"));
        m_overThis->setObjectName(QStringLiteral("colorsOverThis"));
        m_overSet = menu->addAction(icon("pqResetRangeCustom"), tr("Set the range..."));
        m_overSet->setObjectName(QStringLiteral("colorsSet"));
        for (QAction *a : {m_overAll, m_overThis}) {
            a->setCheckable(true);
            over->addAction(a);
            connect(a, &QAction::triggered, this, [this] {
                m_rangeSet.erase(m_frame.field);
                redraw();
            });
        }
        m_overAll->setChecked(true);
        connect(m_overSet, &QAction::triggered, this, &MainWindow::askRange);
        menu->addSeparator();
        m_bands = menu->addAction(tr("In ten bands"));
        m_bands->setObjectName(QStringLiteral("colorBands"));
        m_bands->setCheckable(true);
        m_bands->setToolTip(tr("Ten colors with edges between them, easier to read a value from than a smooth scale"));
        connect(m_bands, &QAction::toggled, this, &MainWindow::redraw);
        button->setMenu(menu);
        button->setPopupMode(QToolButton::MenuButtonPopup);
    }
    // The deformed shape, as ParaView's Warp By Vector: true scale first.
    m_deformShown << results->addWidget(new QLabel(tr(" Deform \u00d7 "), this));
    m_deform = new QDoubleSpinBox(this);
    m_deform->setObjectName(QStringLiteral("deformFactor"));
    m_deform->setRange(0, 1e7);
    m_deform->setDecimals(2);
    m_deform->setValue(1);
    m_deform->setToolTip(tr("The displacements times this: 1 is true scale, 0 the undeformed shape"));
    m_deform->setEnabled(false);
    connect(m_deform, &QDoubleSpinBox::valueChanged, this, [this] { showIncrement(m_increment); });
    m_deformShown << results->addWidget(m_deform);
    m_autoDeform = results->addAction(icon("pqWarp"), tr("Exaggerate the deformation to see it"));
    m_autoDeform->setObjectName(QStringLiteral("autoDeform"));
    m_deformShown << m_autoDeform;
    m_autoDeform->setToolTip(tr("Exaggerate the deformation so the largest displacement is about a tenth of the "
                                "model, and look across it; again: true scale"));
    // Lit while the shape is not at true scale, however the factor was set.
    m_autoDeform->setCheckable(true);
    connect(m_deform, &QDoubleSpinBox::valueChanged, this, [this](double f) { m_autoDeform->setChecked(f != 1); });
    connect(m_autoDeform, &QAction::triggered, this, [this](bool on) {
        if (!on) {
            m_deform->setValue(1);
            return;
        }
        // From the time point's sizes, read with it on the worker; asked
        // for before they are read, done when they are.
        if (m_frame.surface && m_frame.k == m_increment && !m_frameWanted)
            exaggerate();
        else
            m_autoWanted = true;
    });
    // A flow's quick look (docs/flow-quick-look.md): a slice through the
    // fluid, as ParaView's Slice, across x first; the velocity's arrows on
    // it, as its Glyph. Offered when the results hold a velocity.
    m_slice = results->addAction(icon("pqSlice"), tr("Slice"));
    m_slice->setObjectName(QStringLiteral("slice"));
    m_slice->setCheckable(true);
    m_slice->setToolTip(tr("A slice through the fluid, colored as the model, the part made faint around it"));
    m_sliceAxis = new QComboBox(this);
    m_sliceAxis->setObjectName(QStringLiteral("sliceAxis"));
    m_sliceAxis->addItems({tr("across x"), tr("across y"), tr("across z")});
    m_sliceAxis->setToolTip(tr("The axis the slice lies across"));
    m_sliceShown << m_slice << results->addWidget(m_sliceAxis);
    m_slicePosition = new QSlider(Qt::Horizontal, this);
    m_slicePosition->setObjectName(QStringLiteral("slicePosition"));
    m_slicePosition->setRange(0, 100);
    m_slicePosition->setValue(50);
    m_slicePosition->setFixedWidth(110);
    m_slicePosition->setToolTip(tr("Where the slice lies along its axis, from one end of the model to the other"));
    m_sliceShown << results->addWidget(m_slicePosition);
    m_arrows = results->addAction(icon("pqGlyph"), tr("Arrows"));
    m_arrows->setObjectName(QStringLiteral("arrows"));
    m_arrows->setCheckable(true);
    m_arrows->setChecked(true);
    m_arrows->setToolTip(tr("The velocity as arrows on the slice, each as long as its speed"));
    m_sliceShown << m_arrows;
    for (QAction *a : {m_slice, m_arrows})
        connect(a, &QAction::toggled, this, [this] { showIncrement(m_increment); });
    connect(m_sliceAxis, &QComboBox::currentIndexChanged, this, [this] { showIncrement(m_increment); });
    connect(m_slicePosition, &QSlider::valueChanged, this, [this] { showIncrement(m_increment); });
    m_openParaView = results->addAction(icon("pqOpen"), tr("Open in ParaView"));
    m_openParaView->setObjectName(QStringLiteral("openInParaView"));
    m_openParaView->setToolTip(tr("Hand the results file to ParaView, for everything beyond a quick look"));
    resultsMenu->addAction(m_openParaView);
    m_savePicture = resultsMenu->addAction(icon("pqCaptureScreenshot"), tr("Save Picture..."), this, [this] { askPicture(false); });
    m_savePicture->setObjectName(QStringLiteral("savePictureAs"));
    m_saveFilm = resultsMenu->addAction(tr("Save Animation..."), this, [this] { askPicture(true); });
    m_saveFilm->setObjectName(QStringLiteral("saveFilmAs"));
    camera->addAction(m_savePicture);
    QAction *graph = resultsMenu->addAction(tr("Save Graph..."), this, [this] {
        for (Graph *g : findChildren<Graph *>())
            if (g->hasGraph() && !g->visibleRegion().isEmpty())
                return saveGraph(g);
        say(tr("No graph is in sight: bring its tab to the front first, Over Time or Parameter Study say"), Tone::Warning);
    });
    graph->setObjectName(QStringLiteral("saveGraph"));
    graph->setToolTip(tr("The graph in sight as SVG or PDF, sharp at any size, or as a picture"));
    resultsMenu->addSeparator();
    resultsMenu->addActions(m_vcr);
    connect(m_openParaView, &QAction::triggered, this, [this] {
        const QStringList cmd =
            paraviewCommand(m_results->path(), paraviewProgram({qEnvironmentVariable("ProgramFiles")}),
                            !QStandardPaths::findExecutable("flatpak").isEmpty()
                                && QProcess::execute("flatpak", {"info", "org.paraview.ParaView"}) == 0);
        if (cmd.isEmpty())
            say(tr("ParaView was not found: not on PATH, not where its installer puts it, and no Flatpak of it"), Tone::Problem);
        else {
            // ParaView stays open when GridForge closes.
            QProcess paraview;
            paraview.setProgram(cmd.first());
            paraview.setArguments(cmd.mid(1));
            core::outlivesThisProcess(paraview);
            if (paraview.startDetached())
                say(tr("Opened in ParaView: %1").arg(m_results->path()));
            else
                say(tr("ParaView did not start: %1").arg(cmd.join(' ')), Tone::Problem);
        }
    });
    updateActions();  // every action and control now exists
}

void MainWindow::exaggerate()
{
    const double factor = autoDeform(m_frame.length, m_frame.largestDisplacement,
                                     m_results && m_results->name(m_frame.k).contains("mode"));
    // A mode in meters may be drawn at 0.002 of what the solver gave.
    m_deform->setDecimals(factor < 0.1 ? int(std::ceil(-std::log10(factor))) + 1 : 2);
    m_deform->setValue(factor);
    // Seen end-on, a movement does not show however large it is drawn
    // (a bend looked at from above it, 2026-11-18).
    vtkCamera *c = m_renderer->GetActiveCamera();
    std::array<double, 3> view, up;
    c->GetDirectionOfProjection(view.data());
    c->GetViewUp(up.data());
    const auto [turned, upright] = viewAcross(view, up, m_frame.largestDisplacementVector);
    if (turned != view) {
        double focal[3];
        c->GetFocalPoint(focal);
        const double distance = c->GetDistance();
        c->SetPosition(focal[0] - distance * turned[0], focal[1] - distance * turned[1], focal[2] - distance * turned[2]);
        c->SetViewUp(upright.data());
        fitCamera();
    }
    m_view->renderWindow()->Render();
}

void MainWindow::drawSurface()
{
    m_drawn = vtkSmartPointer<vtkPolyData>::New();
    {
        vtkNew<vtkPoints> points;
        points->SetDataTypeToDouble();
        vtkNew<vtkCellArray> triangles;
        vtkIdType n = 0;
        const vtkIdType *ids;
        vtkCellArray *polys = m_surface->GetPolys();
        polys->InitTraversal();
        while (polys->GetNextCell(n, ids)) {
            const vtkIdType first = points->GetNumberOfPoints();
            for (vtkIdType k = 0; k < n; ++k)
                points->InsertNextPoint(m_surface->GetPoint(ids[k]));
            triangles->InsertNextCell({first, first + 1, first + 2});
        }
        m_drawn->SetPoints(points);
        m_drawn->SetPolys(triangles);
    }
}

std::vector<int> MainWindow::shownSolids() const
{
    std::vector<int> out;
    for (int v = 1; mesh::solidSignature(m_mesh, v); ++v)
        if (!m_hidden.count(v))
            out.push_back(v);
    return out;
}

void MainWindow::hideSolids(const std::set<int> &hidden)
{
    if (!m_solidSurfaces || !m_meshActor || hidden == m_hidden)
        return;
    m_hidden = hidden;
    m_surface = hidden.empty() ? m_outside : mesh::withoutSolids(m_solidSurfaces, hidden);
    drawSurface();
    m_surfaceLocator = nullptr;
    m_hovered = 0;
    vtkPolyDataMapper::SafeDownCast(m_meshActor->GetMapper())->SetInputData(m_drawn);
    vtkPolyDataMapper::SafeDownCast(m_edgesActor->GetMapper())
        ->SetInputData(hidden.empty() ? m_outsideEdges : mesh::withoutSolids(m_solidEdges, hidden));
    m_renderer->ResetCameraClippingRange();  // else what comes back may be cut off
    m_hiddenSays->setText(tr("Hidden: %1").arg(solidsText({hidden.begin(), hidden.end()})));
    m_hiddenSays->setVisible(!hidden.empty());
    // A face no longer seen is no longer picked.
    vtkDataArray *face = m_surface->GetCellData()->GetArray("face");
    std::set<int> seen;
    for (vtkIdType c = 0; face && c < face->GetNumberOfTuples(); ++c)
        seen.insert(int(face->GetComponent(c, 0)));
    const size_t before = m_picked.size();
    std::erase_if(m_picked, [&](int f) { return !seen.count(f); });
    if (m_picked.size() != before)
        showPick(true);
    else
        lightFaces(m_lit);
    refreshMarkers();
    updateActions();
}

void MainWindow::solidMenu(const QPoint &at)
{
    const int face = faceAt(at);
    const std::vector<int> shown = shownSolids();
    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("solidMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    for (int v : face > 0 ? mesh::solidsOfFace(m_mesh, face) : std::vector<int>{}) {
        if (m_hidden.count(v) || shown.size() < 2)
            continue;
        QString name = tr("Solid %1").arg(v);
        for (const auto &[group, material] : m_study.setup.assign)
            if (const core::Group *g = m_study.setup.group(group); g && std::count(g->solids.begin(), g->solids.end(), v))
                name += QString(" (%1)").arg(material);
        connect(menu->addAction(tr("Hide %1").arg(name)), &QAction::triggered, this, [this, v] {
            std::set<int> hidden = m_hidden;
            hidden.insert(v);
            hideSolids(hidden);
        });
        connect(menu->addAction(tr("Show Only %1").arg(name)), &QAction::triggered, this, [this, v, shown] {
            std::set<int> hidden = m_hidden;
            hidden.insert(shown.begin(), shown.end());
            hidden.erase(v);
            hideSolids(hidden);
        });
    }
    if (!m_hidden.empty())
        menu->addAction(m_showSolids);
    if (menu->isEmpty())
        delete menu;
    else
        menu->popup(m_view->mapToGlobal(at));
}

void MainWindow::setCamera(double dx, double dy, double dz, double ux, double uy, double uz)
{
    vtkCamera *c = m_renderer->GetActiveCamera();
    c->SetFocalPoint(0, 0, 0);
    c->SetPosition(-dx, -dy, -dz);
    c->SetViewUp(ux, uy, uz);
    m_viewPlaced = true;
    fitCamera();
    m_view->renderWindow()->Render();
}

void MainWindow::fitCamera()
{
    m_renderer->ResetCamera();
    const int *size = m_renderer->GetSize();
    double b[6];
    m_renderer->ComputeVisiblePropBounds(b);
    if (size[0] < 2 || size[1] < 2 || b[0] > b[1])
        return;  // not drawn yet, or nothing shown: VTK's reset alone
    // VTK's own fits the ball round the part: small in the view when the
    // part is long. Nearer, not a narrower lens: the view angle stays.
    vtkCamera *c = m_renderer->GetActiveCamera();
    std::array<double, 3> ahead, up;
    c->GetDirectionOfProjection(ahead.data());
    c->GetViewUp(up.data());
    const CameraPlace at = fitBox(b, ahead, up, c->GetViewAngle(), double(size[0]) / size[1]);
    c->SetPosition(at.position.data());
    c->SetFocalPoint(at.focal.data());
    m_renderer->ResetCameraClippingRange();
}

void MainWindow::say(const QString &message, Tone tone)
{
    // "Problem:" in words as well as red, for whoever cannot tell the colours.
    appendLine(m_messages, (tone == Tone::Problem ? QStringLiteral("Problem: ") : QString()) + message, tone);
    // Shortened to fit beside the units; the whole of it is in Messages.
    const int room = statusBar()->width() - m_units->sizeHint().width()
                     - (m_progress->isVisible() ? m_progress->width() : 0) - 48;
    statusBar()->showMessage(statusBar()->fontMetrics().elidedText(message, Qt::ElideRight, std::max(200, room)),
                             tone == Tone::Problem ? problemTime : messageTime);
}

namespace {

// A file as it is now: its size and when it was last written.
QString fileStamp(const QString &path)
{
    const QFileInfo f(path);
    return QStringLiteral("%1 %2").arg(f.size()).arg(f.lastModified().toMSecsSinceEpoch());
}

} // namespace

bool MainWindow::openStudy(const QString &path)
{
    QString error;
    core::Study study = core::readStudy(path, &error);
    if (!error.isEmpty()) {
        say(tr("Cannot open the study: %1").arg(error), Tone::Problem);
        return false;
    }
    m_readAgain = false;
    // The mesh is kept when nothing it is made from changed (an edited load,
    // say): the same folder, geometry, mesh recipe and groups.
    auto meshInputs = [](const core::Study &s) {
        // Not the groups: they are sets on the mesh, made again on it;
        // but a refined group's faces are part of the recipe.
        QJsonObject o{{"folder", s.folder}, {"lengths", core::lengthScale(s.setup.units)}};
        // The inputs the mesh steps take (the geometry), not every input:
        // a test's curve brought in for a comparison does not touch it.
        for (const core::StudyStep *m : s.stepsOf("mesh")) {
            o[m->id] = core::meshParameters(m->parameters, s.setup, nullptr);
            o["by:" + m->id] = m->by;  // another mesher, another mesh
            for (const auto &[name, links] : m->inputs)
                for (const QString &link : links)
                    if (const core::StudyStep *i = s.step(link.section('.', 0, 0)); i && i->kind == "input")
                        o["input:" + i->id] =
                            i->file + ' ' + fileStamp(QDir(s.folder).filePath(i->file));  // replaced on disk, perhaps
        }
        return o;
    };
    const QJsonObject madeFrom = meshInputs(study);
    const bool keepMesh = !m_mesh.points.empty() && !m_meshPending && madeFrom == m_meshInputs && meshIsLatest();
    // Being made still, from the same: gone on with, not begun again.
    const bool keepMeshing = m_meshPending && m_meshRun.running() && madeFrom == m_meshInputs;
    m_meshInputs = madeFrom;
    core::ResultsSeries keptMesh = std::move(m_mesh);
    const bool sameStudy = study.folder == m_study.folder;
    if (QFile f(QDir(study.folder).filePath("study.json")); f.open(QIODevice::ReadOnly))
        m_history.read(study.folder, f.readAll(), sameStudy ? core::changeWords(m_study, study) : QString());
    m_study = study;
    ++m_opening;
    endLook();
    m_meshProblem.clear();
    m_meshStopped = false;
    if (jobRunning() && m_jobStudy == study.folder) {
        // Opened again (every Apply does) while its own solve runs: that
        // run is still this study's.
        m_runNumber = m_jobRun;
        m_toolkitName = m_jobToolkit;
    } else {
        m_runNumber = 0;
        m_toolkitName.clear();
    }
    m_outcome = WindowState::Outcome::None;
    if (!sameStudy)
        m_resultsOld = false;
    m_mesh = {};
    endEdgePick();
    m_geometryEdges = nullptr;
    m_renderer->RemoveAllViewProps();
    m_tree->clear();
    m_deck->clear();
    if (auto *d = findChild<QDockWidget *>(QStringLiteral("deckDock"))) {
        d->setWindowTitle(tr("Deck"));
        d->setToolTip({});
    }
    addItems(nullptr, m_tree, core::studyOutline(m_study));
    {
        // Every step that runs, its state beside it (refreshRuns), before
        // the Results.
        auto *runs = new QTreeWidgetItem;
        runs->setText(0, tr("Runs"));
        // ParaView's recent files (a page, a clock): what has run, told from
        // Jobs' play at a glance (David, 2026-12-14).
        runs->setIcon(0, icon("pqRecentFile"));
        runs->setData(0, Qt::UserRole + 1, QStringLiteral("runs"));
        runs->setToolTip(0, tr("Each step of the study that runs: up to date and from which run, "
                               "or out of date and what changed"));
        for (const core::StudyStep &st : m_study.steps) {
            if (st.kind == "input")
                continue;
            auto *item = new QTreeWidgetItem(runs);
            item->setText(0, st.id);
            item->setText(1, tr("checking..."));
            // The record's icon, as Runs has; the badge comes with its
            // state (refreshRuns).
            item->setIcon(0, icon("pqRecentFile"));
            item->setToolTip(0, tr("%1: checking...").arg(st.id));
            item->setData(0, Qt::UserRole + 1, QStringLiteral("run"));
        }
        const int results = m_tree->topLevelItemCount() - 1;  // the outline ends with Results
        m_tree->insertTopLevelItem(std::max(0, results), runs);
    }
    fillSteps();
    m_tree->expandAll();
    {
        // Quietly: the markers are drawn below, once, with the mesh.
        const QSignalBlocker quiet(m_step);
        m_step->clear();
        for (const core::AnalysisStep &s : m_study.setup.steps)
            m_step->addItem(s.name);
    }
    m_units->setText(unitsText(m_study.setup.units));
    m_meshCheck = core::readMeshCheck(m_study.folder);
    m_sweep->setStudy(m_study);
    m_predict->setStudy(m_study);
    m_picked.clear();         // the faces picked were the last study's, or before this edit
    showProperties(nullptr);  // the study, until an item is selected
    setWindowTitle(QStringLiteral("%1 - %2").arg(core::applicationName(), QDir(m_study.folder).dirName()));
    say(tr("Opened %1").arg(m_study.folder));
    // A material whose card no longer matches the library's it was chosen
    // from, said once when the study is opened (step 5).
    if (!sameStudy) {
        const std::vector<core::LibraryFolder> libraries = materialLibraries();
        for (const core::Material &m : m_study.setup.materials) {
            const core::CardLink link = core::cardLink(m, m_study.folder, libraries, nullptr);
            if (link == core::CardLink::Differs)
                say(tr("Material %1: its card differs from the library's card it was chosen from; see its "
                       "Properties").arg(m.name),
                    Tone::Warning);
            else if (link == core::CardLink::Missing)
                say(tr("Material %1: the library's card it was chosen from is not on this computer (%2); the "
                       "study's copy is used").arg(m.name, m.library),
                    Tone::Warning);
        }
    }
    refreshRuns();
    // The same study opened again (every Apply does) with the same latest
    // results: they stay as shown, field, increment and shape, not read and
    // drawn again on the window's thread (review 2026-11-28: 0.4 to 1.6 s).
    const QString earlier = latestResults();
    const QString shown = shownResults();
    const bool keepResults = sameStudy && !shown.isEmpty() && shown == m_results->path() &&
                             fileStamp(shown) == m_resultsStamp;
    if (!keepResults) {
        // A read still on the worker keeps its own file, and is not taken.
        m_results = std::make_shared<ResultsFile>();
        m_frame = {};
        m_openWanted.clear();
        m_frameWanted = m_autoWanted = false;
        m_resultsStamp.clear();
        // Nothing of the last study's results stays on screen: its coloured
        // model, legend, increment, fields and curves (review 2026-11-28).
        m_resultsView.clear();
        m_rangeSet.clear();
        m_play->setChecked(false);
        if (m_film && m_film->running()) {
            m_film->stop();
            statusBar()->clearMessage();
            say(tr("The animation was not saved: its results are no longer open"), Tone::Warning);
        }
        delete findChild<PictureForm *>();
        if (auto *d = findChild<QDialog *>(QStringLiteral("rangeDialog")))
            d->close();
        m_increments->clear();
        {
            const QSignalBlocker quiet(m_colourBy);
            m_colourBy->clear();
        }
        m_curvePlot->setCurves({}, {});
        m_timePlot->setTable({}, {});
        if (auto *d = findChild<QDockWidget *>("overTimeDock"))
            d->hide();
    }
    if (m_meshActor && !keepMesh) {
        m_meshActor->UnRegister(nullptr);
        m_meshActor = nullptr;
        m_edgesActor->UnRegister(nullptr);
        m_edgesActor = nullptr;
        m_surface = m_outside = m_outsideEdges = m_solidSurfaces = m_solidEdges = nullptr;
        m_hidden.clear();
        m_hiddenSays->hide();
        m_drawn = nullptr;
        m_surfaceLocator = nullptr;
        m_hovered = 0;
        m_viewPlaced = false;  // another part's
    }
    m_layouts->setCurrentIndex(0);
    if (!earlier.isEmpty() && showResults(earlier, keepResults))
        m_layouts->setCurrentIndex(0);  // the model first; the results are a tab away
    if (keepMesh) {
        m_mesh = std::move(keptMesh);
        // The groups' sets made again, as they are in the study now.
        m_mesh.sets.resize(std::min(m_mesh.sets.size(), m_meshOwnSets));
        QString groupProblem;
        const bool fits = mesh::addGroupSets(m_mesh, m_study.setup, &groupProblem);
        checkGroups();
        offerFreecadGroups();
        if (!fits && m_changedGroup.isEmpty())
            say(tr("The groups do not fit the mesh: %1").arg(groupProblem), Tone::Problem);
        lightFaces({});
        // The same mesh: said as measured when it arrived, not measured again.
        if (QTreeWidgetItem *item = meshItem()) {
            item->setText(1, m_meshDetail);
            item->setToolTip(1, m_meshDetail);
        }
        refreshMarkers();
        showLayer(m_layouts->currentIndex());
    } else {
        m_information->clear();  // the last mesh's
        if (keepMeshing) {
            m_meshOpening = m_opening;
            m_meshSetup = m_study.setup;
            updateActions();
        } else {
            startMeshing();
        }
    }
    if (jobRunning() && jobIsThisStudys())
        setJobState(tr("running (run %1)").arg(m_jobRun));  // m_solveStep: set by run()
    updateActions();
    return true;
}

void MainWindow::showProperties(QTreeWidgetItem *item)
{
    endEdgePick();  // the form it was for is going
    if (!m_lookGroup.isEmpty() && (!item || item->data(0, Qt::UserRole).toString() != "group:" + m_lookGroup))
        endLook();
    while (m_propertyForm->count() > 0) {
        QLayoutItem *row = m_propertyForm->takeAt(0);
        delete row->widget();
        delete row;
    }
    auto value = [this](const QString &text) {
        auto *l = new QLabel(text, m_properties);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        l->setWordWrap(true);
        return l;
    };
    if (item) {
        // A tree item replaces a pick; the faces it acts on are lit in the
        // view: a group's, a support's, a load's, a contact's two sides.
        m_picked.clear();
        lightFaces(core::facesOf(m_study.setup, item->data(0, Qt::UserRole).toString()));
    } else if (!m_picked.empty()) {
        showPicked();
        return;
    } else {
        lightFaces({});
    }
    if (!item) {
        // Nothing selected: the study itself, and how to see more.
        if (m_study.folder.isEmpty()) {
            m_propertyForm->addRow(value(tr("Open a study to see it here.")));
            return;
        }
        m_propertyForm->addRow(tr("Study"), value(QDir(m_study.folder).dirName()));
        // A long path shortened in the middle to fit, whole on hover.
        QLabel *folder = value(m_study.folder);
        folder->setWordWrap(false);
        folder->setText(folder->fontMetrics().elidedText(m_study.folder, Qt::ElideMiddle,
                                                          std::max(120, m_properties->width() - 110)));
        folder->setToolTip(m_study.folder);
        m_propertyForm->addRow(tr("Folder"), folder);
        m_propertyForm->addRow(tr("Units"), value(m_units->text()));
        m_propertyForm->addRow(tr("Steps"), value(QString::number(m_study.setup.steps.size())));
        const QString latest = latestResults();
        m_propertyForm->addRow(tr("Runs"), value(latest.isEmpty() ? tr("none yet")
                                                                  : tr("latest: run %1").arg(latest.section('/', -3, -3))));
        showMeshCheck();
        m_propertyForm->addRow(value(tr("Select an item in the Study tree to see it here. Click a face of the "
                                        "mesh to pick it, Ctrl+click to pick more, and make them a group.")));
        return;
    }
    m_propertyForm->addRow(tr("Name"), value(item->text(0)));
    if (!item->text(1).isEmpty())
        m_propertyForm->addRow(tr("Value"), value(item->text(1)));
    m_propertyForm->addRow(tr("Kind"), value(item->data(0, Qt::UserRole + 1).toString()));

    if (item->data(0, Qt::UserRole + 1).toString() == "results")
        showMeshCheck();
    // What can be edited: a field each, Apply and Reset as ParaView's.
    m_editKey = item->data(0, Qt::UserRole).toString();
    if (m_editKey.startsWith("group:")) {
        showGroupEditing(m_editKey.mid(6));
        showPart(m_editKey.mid(6));
        return;
    }
    if (m_editKey.startsWith("compare:")) {
        showCompareForm(m_editKey.mid(8));
        return;
    }
    const QJsonObject entry = core::itemEntry(m_study.setupJson, m_editKey);
    if (!entry.isEmpty()
        && (m_editKey.startsWith("inlet:") || m_editKey.startsWith("outlet:") || m_editKey.startsWith("symmetry:"))) {
        showFlowForm(m_editKey, entry);
        return;
    }
    if (!entry.isEmpty() && m_editKey.startsWith("opening:")) {
        showOpeningForm(m_editKey, entry);
        return;
    }
    if (!entry.isEmpty() && m_editKey.startsWith("poling:")) {
        showPoling(m_editKey, entry);
        return;
    }
    if (!entry.isEmpty() && m_editKey.startsWith("potential:")) {
        showPotentialForm(m_editKey, entry);
        return;
    }
    if (entry.contains("gravity")) {
        showGravityForm(m_editKey, entry);
        return;
    }
    if (entry.contains("spin")) {
        QStringList solids;
        for (const core::Group &g : m_study.setup.groups)
            if (!g.solids.empty())
                solids << g.name;
        auto *form = new SpinForm(entry, solids, m_study.setup.units == core::Units::MetreNewtonSecond ? "m" : "mm", m_properties);
        m_propertyForm->addRow(form);
        wireBodyLoad(form, m_editKey);
        return;
    }
    if (!entry.isEmpty()) {
        showLoadForm(m_editKey, entry);
        return;
    }
    const std::vector<core::EditableField> fields = core::editableFields(m_study, m_editKey);
    if (fields.empty())
        return;
    auto *buttons = new QWidget(m_properties);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *apply = new QPushButton(icon("pqApply"), tr("Apply"), buttons);
    apply->setObjectName(QStringLiteral("apply"));
    apply->setEnabled(false);
    auto *reset = new QPushButton(icon("pqCancel"), tr("Reset"), buttons);
    reset->setObjectName(QStringLiteral("reset"));
    reset->setEnabled(false);
    row->addWidget(apply);
    row->addWidget(reset);
    row->addStretch();
    m_propertyForm->addRow(buttons);
    auto changed = [apply, reset] {
        // As ParaView's Apply: lit up when there is something to apply.
        QPalette lit = apply->palette();
        lit.setColor(QPalette::Button, ember);
        lit.setColor(QPalette::ButtonText, Qt::white);
        apply->setPalette(lit);
        apply->setEnabled(true);
        reset->setEnabled(true);
    };
    for (const core::EditableField &f : fields) {
        const QString label = f.unit.isEmpty() ? f.label : QString("%1 (%2)").arg(f.label, f.unit);
        if (!f.choices.isEmpty()) {
            // A choice: the default first when there is one (no value), named
            // by its hint; each item's data its value.
            auto *box = new QComboBox(m_properties);
            box->setObjectName("edit:" + f.name);
            // As wide as the panel, not as its longest choice (LoadForm's too).
            box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            box->setMinimumContentsLength(6);
            box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            if (!f.hint.isEmpty())
                box->addItem(f.hint, QVariant());
            for (int k = 0; k < f.choices.size(); ++k)
                box->addItem(f.choices[k], double(k));
            const int at = f.value ? box->findData(*f.value) : 0;
            box->setCurrentIndex(std::max(0, at));
            box->setProperty("given", box->currentIndex());
            connect(box, &QComboBox::currentIndexChanged, this, changed);
            m_propertyForm->addRow(label, box);
            continue;
        }
        auto *edit = new QLineEdit(m_properties);
        edit->setObjectName("edit:" + f.name);
        edit->setText(f.value ? QString::number(*f.value, 'g', 12) : QString());
        edit->setCursorPosition(0);  // a number too long for it shows its start
        edit->setPlaceholderText(f.hint);
        edit->setProperty("given", edit->text());
        connect(edit, &QLineEdit::textEdited, this, changed);
        connect(edit, &QLineEdit::returnPressed, this, &MainWindow::applyEdits, Qt::QueuedConnection);  // the form goes with it
        m_propertyForm->addRow(label, edit);
    }
    connect(apply, &QPushButton::clicked, this, &MainWindow::applyEdits);
    connect(reset, &QPushButton::clicked, this, [this] { showProperties(m_tree->currentItem()); });
    if (m_editKey.startsWith("step:"))
        showStepEditing(m_editKey.mid(5).toInt());
    if (m_editKey.startsWith("material:"))
        showMaterialEditing(m_editKey.mid(9));
    if (m_editKey.startsWith("mesh:")) {
        const core::StudyStep *mesh = m_study.step(m_editKey.mid(5));
        if (mesh && mesh->parameters.contains("inside")) {
            auto *part = new QPushButton(tr("Mesh the part itself"), m_properties);
            part->setObjectName(QStringLiteral("meshPart"));
            part->setToolTip(tr("The part again, not the fluid inside it"));
            m_propertyForm->addRow(part);
            connect(part, &QPushButton::clicked, this, [this] { meshFluidInside({}); });
        }
        if (mesh && mesh->by == "gridforge" && (mesh->parameters.contains("film") || m_filmFor == mesh->id)) {
            QStringList sides;
            for (const core::Group &g : m_study.setup.groups)
                if (!g.faces.empty())
                    sides << g.name;
            auto *form = new FilmForm(m_study.folder, mesh->id, mesh->parameters.value("film").toObject(), mesh->parameters.contains("film"), sides,
                                      m_study.setup.units == core::Units::MetreNewtonSecond ? "m" : "mm", m_properties);
            m_propertyForm->addRow(form);
            connectEdits(form);
        }
    }
    if (m_editKey.startsWith("contact:")) {
        const int index = m_editKey.mid(8).toInt();
        auto *remove = new QPushButton(icon("pqDelete"), tr("Remove contact"), m_properties);
        remove->setObjectName(QStringLiteral("removeContact"));
        m_propertyForm->addRow(remove);
        connect(remove, &QPushButton::clicked, this, [this, index] {
            QString error;
            const core::Contact c = m_study.setup.contacts.at(index);
            if (!core::removeContact(m_study.folder, index, &error)) {
                say(tr("Cannot remove the contact: %1").arg(error), Tone::Problem);
                return;
            }
            say(tr("Contact between %1 and %2 removed").arg(c.dependent, c.independent), Tone::Done);
            openStudy(m_study.folder);
        });
    }
}

void MainWindow::showContactForm()
{
    endEdgePick();
    while (m_propertyForm->count() > 0) {
        QLayoutItem *row = m_propertyForm->takeAt(0);
        delete row->widget();
        delete row;
    }
    // Two groups of faces, and how they meet (gui/ContactForm).
    ContactForm::Context c;
    c.folder = m_study.folder;
    for (const core::Group &g : m_study.setup.groups)
        if (!g.faces.empty())
            c.faceGroups << g.name;
    c.mortarFirst = !m_study.setup.contacts.empty() && m_study.setup.contacts.front().mortar;
    c.contactsBefore = int(m_study.setup.contacts.size());
    const auto &steps = m_study.setup.steps;
    c.hot = std::any_of(steps.begin(), steps.end(), [](const core::AnalysisStep &s) { return core::isHeat(s); });
    c.heatAlone = !steps.empty() && std::all_of(steps.begin(), steps.end(), [](const core::AnalysisStep &s) { return s.kind == "heat"; });
    c.impact = !steps.empty() && steps.front().kind == core::kImpact;
    c.conductanceUnit = core::conductanceUnit(m_study.setup.units);
    c.perLength = m_study.setup.units == core::Units::MetreNewtonSecond ? "Pa/m" : "MPa/mm";
    // Proposed: 50 times the first Young's modulus given in the study, ccx's
    // own rule for its penalty (5 to 50 times), per unit length.
    for (const core::Material &m : m_study.setup.materials)
        if (const auto e = m.values.find("YoungsModulus"); e != m.values.end() && c.proposedStiffness.isEmpty())
            c.proposedStiffness = QString::number(50 * e->second, 'g', 12);
    auto *form = new ContactForm(c, m_properties);
    m_propertyForm->addRow(form);
    connectEdits(form);
}

void MainWindow::showStepEditing(int index)
{
    // A step renamed, moved among the others, or deleted with its loads
    // (gui/StepForms).
    const int count = int(m_study.setup.steps.size());
    if (index < 0 || index >= count)
        return;
    const core::AnalysisStep &step = m_study.setup.steps[index];
    QStringList solids;
    std::map<QString, std::array<double, 3>> moving;
    for (const core::Group &g : m_study.setup.groups)
        if (!g.solids.empty())
            solids << g.name;
    for (const core::Moving &m : step.moving)
        moving[m.group] = m.velocity;
    auto *form = new StepEditForm({m_study.folder, index, count, step.name, int(step.loads.size()),
                                   int(step.supports.size()),
                                   step.kind == "flow" || core::byOpenCfs(step) || step.kind == "heat" || step.kind == "frequency" ? 0.0
                                   : m_study.setup.units == core::Units::MetreNewtonSecond                ? 9.81
                                                                                                          : 9810.0,
                                   core::ofModes(step), step.kind == "static" || step.kind == "thermal stress",
                                   step.dampingByMode, step.dampingLaw, step.kind == core::kImpact || step.kind == core::kResponseOverTime, solids, moving,
                                   m_study.setup.units == core::Units::MetreNewtonSecond ? "m/s" : "mm/s"},
                                  m_properties);
    m_propertyForm->addRow(form);
    connectEdits(form);
}

void MainWindow::startMeshing()
{
    // One still being made, for a study or a recipe since left, is not
    // wanted: its end would be taken for this one's (review 2026-12-23).
    m_meshRun.drop();
    m_meshPending = false;
    m_meshHeld.clear();
    const std::vector<const core::StudyStep *> meshes = m_study.stepsOf("mesh");
    // GridForge's own mesher, or a toolkit through the same worker
    // (gf-study mesh-worker runs it on a job folder beside the mesh file).
    if (meshes.empty())
        return;
    const core::ToolkitSet toolkits = meshes.front()->by == "gridforge" ? core::ToolkitSet{} : studyToolkits();
    const core::Toolkit *mesher = toolkits.find(meshes.front()->by);
    if (!mesher)
        for (const QString &problem : toolkits.problems)
            say(tr("A toolkit is left out: %1").arg(problem), Tone::Problem);
    // A study is opened without a program of its own being run, not even to
    // ask its version: Run asks for leave first (core/ToolkitTrust).
    if (mesher && mesher->held) {
        m_meshHeld = mesher->name;
        say(tr("Not meshed: the study brings its own mesher, %1, and it has not been allowed to run").arg(mesher->name),
            Tone::Warning);
        updateActions();
        return;
    }
    const core::StudyStep &step = *meshes.front();
    m_meshStepId = step.id;
    const QString link = step.inputs.count("geometry") ? step.inputs.at("geometry").value(0) : QString();
    const core::StudyStep *input = m_study.step(link.section('.', 0, 0));
    if (!input) {
        say(tr("The mesh step has no geometry"), Tone::Problem);
        return;
    }
    const QString file = QDir(m_study.folder).filePath(input->file);
    m_meshSetup = m_study.setup;
    m_meshOpening = m_opening;
    m_meshPending = true;
    // In a process of its own (core/MeshRun): the window keeps answering
    // (tenet 7), a crash in Netgen or OpenCASCADE ends that process and
    // not the window, and Stop ends it at once. A meshing for a study
    // opened before is replaced, and its end not said. GF_MESH_WORKER
    // names another worker, as GF_CCX another ccx.
    const QString worker = qEnvironmentVariableIsSet("GF_MESH_WORKER")
                               ? qEnvironmentVariable("GF_MESH_WORKER")
                               : core::meshWorkerProgram(QCoreApplication::applicationDirPath(), GF_BUILT_STUDY);
    // The recipe as the mesher takes it: "refine"'s groups as their faces.
    QString unresolved;
    QJsonObject parameters = core::meshParameters(step.parameters, m_study.setup, &unresolved);
    if (step.by != "gridforge")
        parameters["toolkit"] = step.by;
    if (!unresolved.isEmpty()) {
        MeshDone done;
        done.opening = m_meshOpening;
        done.error = unresolved;
        meshArrived(done);
        return;
    }
    // The mesh step's run (study spec 2.2): read from its latest run when
    // that was made from what the step is made from now; else made in a
    // run folder of its own, with its record when done. A study whose
    // folder cannot be written is meshed in the window's own, unrecorded.
    QJsonObject who = mesh::mesherWho();
    if (step.by != "gridforge") {
        const core::Toolkit *t = mesher;
        who = t ? core::toolkitWho(*t) : QJsonObject{{"toolkit", step.by}};
        m_meshRepeatable = false;
        for (const core::ToolkitStage &stage : t ? t->stages : std::vector<core::ToolkitStage>{})
            m_meshRepeatable = m_meshRepeatable || (stage.stage == "mesh" && stage.repeatable);
    } else {
        m_meshRepeatable = true;  // study spec 2.3: gf_mesh is (tested)
    }
    QString why;
    core::HashCache hashes(m_study.folder);
    const QJsonObject fingerprint = core::fingerprint(m_study, step, who, &why, &hashes);
    hashes.save(nullptr);
    if (!fingerprint.isEmpty() && !core::outOfDate(m_study, step, fingerprint)) {
        const core::RunRecord last = core::latestRun(m_study, step.id);
        if (QFileInfo(last.output("mesh")).isFile()) {
            say(tr("The mesh of run %1 is up to date: read, not made again").arg(last.run));
            m_meshPending = true;
            readMesh(last.output("mesh"));
            updateActions();
            return;
        }
    }
    say(step.by == "gridforge" ? tr("Meshing %1...").arg(input->file) : tr("Meshing %1 with %2...").arg(input->file, mesher ? mesher->name : step.by));
    m_meshStepRun = step;
    m_meshFingerprint = fingerprint;
    m_meshRunFolder = core::nextRunFolder(m_study, step.id);
    if (!QFileInfo(m_meshRunFolder).isDir() || !QFileInfo(m_meshRunFolder).isWritable()) {
        m_meshRunFolder = m_meshFolder.path();
        m_meshFingerprint = {};
    }
    m_meshClock.start();
    m_meshRun.start(worker, file, parameters, QDir(m_meshRunFolder).filePath("mesh.vtu"), m_study.folder);
    updateActions();
}

// The mesh measured and in words, its surface and edges made: the slow
// part of showing a mesh, done where the mesh is read (a worker thread).
void MainWindow::describeMesh(MeshDone &done)
{
    vtkUnstructuredGrid *grid = done.mesh.points.front().grid;
    const mesh::Quality quality = mesh::measure(grid);
    done.solverReady = quality.solverReady();
    done.summary = mesh::summary(quality);
    done.detail = QCoreApplication::translate("gf::gui::MainWindow", "%1, %2 nodes; %3")
                      .arg(mesh::elementsInWords(grid))
                      .arg(grid->GetNumberOfPoints())
                      .arg(done.solverReady ? QCoreApplication::translate("gf::gui::MainWindow", "ready for a solver")
                                            : QCoreApplication::translate("gf::gui::MainWindow", "NOT ready for a solver"));
    if (const QString flat = mesh::flatWords(quality); done.solverReady && !flat.isEmpty())
        done.detail += ", " + flat;
    done.surface = mesh::outerSurface(done.mesh);
    done.edges = mesh::outerEdges(done.mesh);
    if (std::count_if(done.mesh.sets.begin(), done.mesh.sets.end(), [](const core::NamedSet &s) { return !s.nodes && s.name.startsWith("Solid"); }) > 1) {
        done.solidSurfaces = mesh::solidSurfaces(done.mesh);
        done.solidEdges = mesh::solidEdges(done.mesh);
    }
}

void MainWindow::onMeshRunEnded(const core::MeshEnd &end)
{
    if (m_meshOpening != m_opening)
        return;  // for a study since replaced
    using Kind = core::MeshEnd::Kind;
    if (end.kind == Kind::Stopped) {
        m_meshPending = false;
        m_meshStopped = true;
        say(tr("Meshing stopped"), Tone::Warning);
        updateActions();
        return;
    }
    if (end.kind != Kind::Made) {
        MeshDone done;
        done.opening = m_meshOpening;
        done.error = end.message;
        meshArrived(done);
        return;
    }
    const QString made = QDir(m_meshRunFolder).filePath("mesh.vtu");
    if (!m_meshFingerprint.isEmpty()) {
        QString error;
        core::HashCache hashes(m_study.folder);
        // The mesh worker's account, mesh.log, is the run's log.
        QJsonObject extra{{"repeatable", m_meshRepeatable}};
        if (QFileInfo(QDir(m_meshRunFolder).filePath("mesh.log")).isFile())
            extra["log"] = "mesh.log";
        if (!core::writeRunRecord(m_meshRunFolder, m_meshStepRun, m_meshFingerprint, core::meshRunOutputs(m_meshRunFolder),
                                  m_meshClock.elapsed() / 1000.0, &error, &hashes, extra)
            || !hashes.save(&error))
            say(tr("The mesh's run is not recorded: %1").arg(error), Tone::Warning);
        refreshRuns();
    }
    readMesh(made);
}

void MainWindow::readMesh(const QString &file)
{
    // Read on another thread, and the groups' sets added there: a large
    // mesh takes a moment, and the window never waits (tenet 7).
    m_meshFile = file;
    const core::Setup setup = m_meshSetup;
    const int opening = m_meshOpening;
    m_meshWatch.setFuture(QtConcurrent::run([file, setup, opening] {
        MeshDone done;
        done.opening = opening;
        done.mesh = core::readMeshFile(file, &done.error);
        done.ownSets = done.mesh.sets.size();
        if (done.error.isEmpty()) {
            // Made in the geometry's millimetres, brought to the study's
            // lengths (core/StudyLengths).
            core::toStudyLengths(done.mesh, setup.units);
            mesh::addGroupSets(done.mesh, setup, &done.groupProblem);
            describeMesh(done);
        }
        return done;
    }));
}

void MainWindow::onMeshed()
{
    meshArrived(m_meshWatch.result());
}

void MainWindow::meshArrived(const MeshDone &done)
{
    if (done.opening != m_opening)
        return;  // for a study since replaced
    m_meshPending = false;
    if (!done.error.isEmpty() || done.mesh.points.empty()) {
        m_meshProblem = done.error;
        say(tr("The mesh could not be made: %1").arg(done.error), Tone::Problem);
        updateActions();
        return;
    }
    endLook();
    m_mesh = done.mesh;
    m_meshOwnSets = done.ownSets;
    if (!done.surface) {
        MeshDone described = done;  // a mesh not read by the worker: described here
        describeMesh(described);
        meshArrived(described);
        return;
    }
    m_meshDetail = done.detail;

    // The surface with its edges, as ParaView's "Surface With Edges": the
    // outer faces of the elements, each knowing its geometry face, so a
    // face can be picked and a group's faces lit (in ember).
    m_surface = m_outside = done.surface;
    m_outsideEdges = done.edges;
    m_solidSurfaces = done.solidSurfaces;
    m_solidEdges = done.solidEdges;
    m_hidden.clear();  // a new mesh is shown whole
    m_hiddenSays->hide();
    m_surfaceLocator = nullptr;
    // Drawn with three points of its own per triangle, coloured by point:
    // colours given per triangle (cell scalars) were not drawn at all on a
    // software GL (Mesa's llvmpipe, 2026-11-17) once the faces' own edges
    // were off. Triangle k drawn is triangle k of the surface, so a pick
    // still names its face.
    drawSurface();
    m_hovered = 0;
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(m_drawn);
    mapper->SetScalarModeToUsePointData();
    mapper->SetColorModeToDirectScalars();
    mapper->ScalarVisibilityOn();
    // The faces a little behind the edges drawn on them, so the edges show.
    mapper->SetRelativeCoincidentTopologyPolygonOffsetParameters(1, 1);
    lightFaces(m_picked);
    vtkNew<vtkActor> actor;
    actor->SetMapper(mapper);
    // Light faces and soft edges, so the part reads on graphite.
    actor->GetProperty()->SetColor(0.86, 0.87, 0.89);
    actor->GetProperty()->SetAmbient(0.15);
    actor->GetProperty()->SetDiffuse(0.85);
    m_meshActor = actor;
    actor->Register(nullptr);  // kept while the Results layer is shown instead
    // The elements' own edges (through their middle nodes, for a quadratic
    // mesh), not the four triangles a curved face is drawn with.
    vtkNew<vtkPolyDataMapper> edgesMapper;
    edgesMapper->SetInputData(done.edges);
    edgesMapper->ScalarVisibilityOff();
    vtkNew<vtkActor> edges;
    edges->SetMapper(edgesMapper);
    edges->GetProperty()->SetColor(0.52, 0.55, 0.60);
    edges->GetProperty()->LightingOff();
    edges->PickableOff();
    m_edgesActor = edges;
    edges->Register(nullptr);
    refreshMarkers();
    if (auto *form = m_properties->findChild<LoadForm *>())
        form->meshChanged();
    showLayer(m_layouts->currentIndex());
    setCamera(-1, -1, -1, 0, 0, 1);
    checkGroups();
    offerFreecadGroups();
    if (!done.groupProblem.isEmpty() && m_changedGroup.isEmpty())
        say(tr("The groups do not fit the mesh: %1").arg(done.groupProblem), Tone::Problem);

    if (QTreeWidgetItem *item = meshItem()) {
        item->setText(1, done.detail);
        item->setToolTip(1, done.detail);
    }
    m_information->setText(done.summary.join('\n'));
    say(tr("Meshed: %1").arg(done.detail), done.solverReady ? Tone::Done : Tone::Warning);
    // Wall layers, face by face, as the mesher said them (mesh/Layers):
    // amber where a wall did not get its full thickness.
    for (const QString &line : m_mesh.provenance) {
        if (line.startsWith("wall layers"))
            say(line, line.contains(" made ") || line.contains("thinned") ? Tone::Warning : Tone::Detail);
        else if (line.startsWith("not joined"))
            say(line, Tone::Warning);
        else if (line.startsWith("finite-volume case"))
            say(line, Tone::Detail);  // in the mesh's run folder, case/ (study spec 2.2)
    }
    updateActions();
    emit meshReady();
    if (const QString material = std::exchange(m_placeWhenMeshed, {});
        !material.isEmpty() && m_study.setup.material(material) && m_study.setup.assign.empty()) {
        // What was selected and typed meanwhile stays.
        const QString key = selectedKey();
        const Typed rest = typed();
        placeNewMaterial(material);
        if (!key.isEmpty() && selectKey(key))
            typeAgain(rest);
    }
}

QString MainWindow::selectedKey() const
{
    return m_tree->currentItem() ? m_tree->currentItem()->data(0, Qt::UserRole).toString() : QString();
}

void MainWindow::applyEdits()
{
    core::Edit edit;
    for (QLineEdit *e : m_properties->findChildren<QLineEdit *>()) {
        if (!e->objectName().startsWith("edit:") || e->text() == e->property("given").toString())
            continue;
        const QString name = e->objectName().mid(5);
        if (e->text().trimmed().isEmpty()) {
            edit[name] = std::nullopt;
            continue;
        }
        bool ok = false;
        const double v = e->text().trimmed().toDouble(&ok);
        if (!ok) {
            say(tr("Cannot apply: \"%1\" is not a number").arg(e->text()), Tone::Problem);
            return;
        }
        edit[name] = v;
    }
    for (QComboBox *b : m_properties->findChildren<QComboBox *>()) {
        if (!b->objectName().startsWith("edit:") || b->currentIndex() == b->property("given").toInt())
            continue;
        const QVariant v = b->currentData();
        edit[b->objectName().mid(5)] = v.isValid() ? std::optional<double>(v.toDouble()) : std::nullopt;
    }
    if (edit.empty())
        return;
    QString error;
    const QString key = m_editKey;
    if (!core::editStudy(m_study.folder, key, edit, &error)) {
        say(tr("Cannot apply: %1").arg(error), Tone::Problem);
        return;
    }
    say(tr("Applied to study.json: %1").arg(key));
    Typed rest = typed();  // in the form's other parts
    std::erase_if(rest.lines, [](const auto &l) { return l.first.startsWith("edit:"); });
    rest.choices.clear();
    openStudy(m_study.folder);
    // The same item selected again.
    selectKey(key);
    typeAgain(rest);
}

MainWindow::Typed MainWindow::typed() const
{
    Typed t;
    for (const QLineEdit *e : m_properties->findChildren<QLineEdit *>()) {
        const QVariant given = e->property("given");
        if (!e->objectName().isEmpty() && (given.isValid() ? e->text() != given.toString() : e->isModified()))
            t.lines[e->objectName()] = e->text();
    }
    for (const QComboBox *b : m_properties->findChildren<QComboBox *>())
        if (const QVariant given = b->property("given"); given.isValid() && b->currentIndex() != given.toInt())
            t.choices[b->objectName()] = b->currentIndex();
    if (m_plasticTable && (m_plasticRead || m_plasticTyped)) {
        t.plastic = true;
        t.plasticRead = m_plasticRead;
        t.plasticTyped = m_plasticTyped;
        t.notes = m_plasticNotes;
        for (int r = 0; r < m_plasticTable->rowCount(); ++r) {
            const auto *a = m_plasticTable->item(r, 0), *b = m_plasticTable->item(r, 1);
            t.rows.emplace_back(a ? a->text() : QString(), b ? b->text() : QString());
        }
    }
    return t;
}

bool MainWindow::unapplied(const QString &what)
{
    const Typed t = typed();
    const auto *load = m_properties->findChild<LoadForm *>();
    const auto *flow = m_properties->findChild<FlowForm *>();
    const auto *potential = m_properties->findChild<PotentialForm *>();
    if (t.lines.empty() && t.choices.empty() && !t.plastic && !(load && load->pending()) && !(flow && flow->pending())
        && !(potential && potential->pending()))
        return false;
    // Solved without them, the old values' answer was taken for the new
    // ones' (review 2026-12-26).
    say(tr("%1: Properties holds values that are not applied yet. Press its button to apply them, or choose another "
           "item in the Study tree to leave them")
            .arg(what.isEmpty() ? tr("Not run") : what),
        Tone::Problem);
    return true;
}

void MainWindow::stepBack(bool redo)
{
    if (unapplied(redo ? tr("Not redone") : tr("Not undone")))
        return;
    const QString path = QDir(m_study.folder).filePath("study.json");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.readAll() != m_history.now()) {
        say(tr("study.json was changed outside this window: File, Reload reads it, and Undo can then take that change back too"),
            Tone::Problem);
        return;
    }
    f.close();  // before it is replaced
    const QString words = redo ? m_history.redoWords() : m_history.undoWords();
    const std::optional<QByteArray> then = redo ? m_history.redo() : m_history.undo();
    if (!then)
        return;
    // It may name a file that is gone since: then the study stays as it is.
    QString error;
    core::readStudyJson(QJsonDocument::fromJson(*then).object(), m_study.folder, &error);
    if (!error.isEmpty() || !core::replaceFile(path, *then, &error)) {
        redo ? m_history.undo() : m_history.redo();
        say((redo ? tr("Cannot redo: %1") : tr("Cannot undo: %1")).arg(error), Tone::Problem);
        return;
    }
    openStudy(m_study.folder);
    say((redo ? tr("Done again: %1") : tr("Undone: %1")).arg(words), Tone::Done);
}

bool MainWindow::meshIsLatest() const
{
    const QString made = core::latestRun(m_study, m_meshStepId).output("mesh");
    return made.isEmpty() || QFileInfo(made) == QFileInfo(m_meshFile);
}

void MainWindow::typeAgain(const Typed &t)
{
    for (const auto &[name, text] : t.lines)
        if (auto *e = m_properties->findChild<QLineEdit *>(name)) {
            e->setText(text);
            e->setModified(true);
            emit e->textEdited(text);  // as typed: Apply is lit
        }
    for (const auto &[name, index] : t.choices)
        if (auto *b = m_properties->findChild<QComboBox *>(name); b && index < b->count()) {
            b->setCurrentIndex(index);
            emit b->activated(index);
        }
    if (t.plastic && m_plasticTable) {
        {
            const QSignalBlocker quiet(m_plasticTable);
            m_plasticTable->setRowCount(int(t.rows.size()));
            for (size_t i = 0; i < t.rows.size(); ++i) {
                m_plasticTable->setItem(int(i), 0, new QTableWidgetItem(t.rows[i].first));
                m_plasticTable->setItem(int(i), 1, new QTableWidgetItem(t.rows[i].second));
            }
        }
        m_plasticNotes = t.notes;
        m_plasticRead = t.plasticRead;
        m_plasticTyped = t.plasticTyped;
        plasticRowsChanged();
    }
}

void MainWindow::updateNextStep()
{
    WindowState s;
    s.studyOpen = !m_study.folder.isEmpty();
    for (const core::StudyStep *i : m_study.stepsOf("input"))
        s.geometry = QFileInfo(i->file).fileName();
    s.meshing = m_meshPending;
    s.meshProblem = m_meshProblem;
    s.meshHeld = m_meshHeld;
    s.meshStopped = m_meshStopped;
    s.changedGroup = m_changedGroup;
    if (!m_mesh.points.empty())
        s.freecadGroups = freecadGroupsMissing();
    s.hasMaterial = !m_study.setup.assign.empty();
    s.flow = isFlow();
    if (const core::StudyStep *mesh = m_study.step(m_meshStepId))
        s.fluid = mesh->parameters.contains("inside") || mesh->parameters.contains("around");
    if (s.flow) {
        s.hasInlet = !m_study.setup.steps.front().inlets.empty();
        s.hasOutlet = !m_study.setup.steps.front().outlets.empty();
    }
    s.sound = core::isAcoustic(m_study.setup);
    if (isElectric()) {
        const core::AnalysisStep &st = m_study.setup.steps.front();
        s.current = core::takesCurrent(st);
        s.magnetic = core::isMagnetic(m_study.setup);
        s.electric = !s.current;
        s.potentials = int(std::count_if(st.potentials.begin(), st.potentials.end(), [](const core::Potential &p) { return !p.amps; }));
        s.potentialsDiffer = core::electricDriven(st);
    }
    if (core::isPiezo(m_study.setup)) {
        const core::AnalysisStep &st = m_study.setup.steps.front();
        s.piezo = true;
        s.rings = st.kind == core::kPiezoResonance;
        std::set<int> poled;
        for (const core::Poling &p : st.poling)
            if (const core::Group *g = m_study.setup.group(p.group))
                poled.insert(g->solids.begin(), g->solids.end());
        s.allPoled = true;
        for (int v = 1; mesh::solidSignature(m_mesh, v); ++v)
            if (isCeramic(v)) {
                s.hasCeramic = true;
                s.allPoled = s.allPoled && poled.count(v);
            }
        std::set<double> volts;
        for (const core::Potential &p : st.potentials)
            if (!p.unconnected)
                volts.insert(p.volts);
        s.potentials = int(st.potentials.size());
        s.potentialsDiffer = volts.size() > 1;
    }
    s.hasSupport = !m_study.setup.supports.empty();
    s.hasLoad = core::loadsSet(m_study.setup);
    if (!m_study.setup.steps.empty() && core::isHeat(m_study.setup.steps.front())) {
        const core::AnalysisStep &st = m_study.setup.steps.front();
        s.heat = true;
        s.needsSupport = st.kind != "heat";
        s.hasLoad = core::hasHeat(st);
    }
    s.shaken = !m_study.setup.steps.empty() && core::ofModes(m_study.setup.steps.back());
    if (s.shaken)
        s.hasLoad = !m_study.setup.steps.back().loads.empty() || !m_study.setup.steps.back().moving.empty();
    s.impact = !m_study.setup.steps.empty() && m_study.setup.steps.front().kind == core::kImpact;
    s.hasContact = !m_study.setup.contacts.empty()
                   || std::any_of(m_study.setup.supports.begin(), m_study.setup.supports.end(), [](const auto &held) { return held.elastic.has_value(); });
    if (s.impact)
        s.hasLoad = !m_study.setup.steps.front().moving.empty() || !m_study.setup.steps.front().loads.empty();
    for (const core::AnalysisStep &st : m_study.setup.steps)
        s.hasSupport = s.hasSupport || !st.supports.empty();
    s.meshed = !m_mesh.points.empty();
    const std::vector<const core::StudyStep *> solves = m_study.stepsOf("solve");
    s.canSolve = !solves.empty();
    if (!m_toolkitName.isEmpty())
        s.toolkit = m_toolkitName;
    else if (!solves.empty())
        s.toolkit = solves.front()->by == "calculix"   ? QStringLiteral("CalculiX")
                    : solves.front()->by == "openfoam" ? QStringLiteral("OpenFOAM")
                    : solves.front()->by == "opencfs"  ? QStringLiteral("openCFS")
                    : solves.front()->by == "febio"    ? QStringLiteral("FEBio")
                                                       : solves.front()->by;
    const bool solving = jobRunning() && jobIsThisStudys();
    const bool steps = m_studyRun.running() && m_studyRun.folder() == m_study.folder;
    s.running = solving || steps;
    s.steps = steps && !solving;
    if (!s.running && (jobRunning() || m_studyRun.running()))
        s.elsewhere = QDir(jobRunning() ? m_jobStudy : m_studyRun.folder()).dirName();
    s.resultsOld = m_resultsOld;
    s.run = m_runNumber;
    s.progress = m_progressText;
    s.percent = m_percent;
    s.outcome = m_outcome;
    s.predictionSolved = !m_predict->checked().isEmpty();
    const QString next = nextStep(s);
    m_nextStep->setText(next);
    m_nextStep->setToolTip(next);
    // What must not be missed is in Messages too, once, where it stays.
    using O = WindowState::Outcome;
    const bool stays = !s.running && ((s.outcome == O::Solved && s.resultsOld) || s.outcome == O::Unrecorded);
    const QString noted = stays ? m_study.folder + "\n" + next : QString();
    if (stays && noted != m_noted)
        appendLine(m_messages, next, Tone::Warning);
    m_noted = noted;
}

void MainWindow::updateActions()
{
    m_hideSolid->setEnabled(m_solidSurfaces && !m_picked.empty() && m_layouts->currentIndex() == 0);
    m_showSolids->setEnabled(!m_hidden.empty());
    const QString chosen = selectedKey(), sort = chosen.section(':', 0, 0);
    const core::Material *shown = sort == "material" ? m_study.setup.material(chosen.section(':', 1)) : nullptr;
    m_saveCard->setEnabled(shown && core::canBeCard(*shown));
    m_giveDirections->setEnabled(shown && shown->hyperfoam.empty() && shown->ceramic.isEmpty() && shown->plastic.isEmpty() && !shown->strike
                                 && core::neededValues(m_study.setup).contains("YoungsModulus") && !core::byDirection(*shown, m_study.folder, m_study.setup.units));
    m_giveLimits->setEnabled(shown && shown->limits.empty() && shown->ceramic.isEmpty() && core::neededValues(m_study.setup).contains("YoungsModulus"));
    m_giveSwelling->setEnabled(shown && !shown->swelling && !shown->neoHookean && shown->hyperfoam.empty() && shown->ceramic.isEmpty()
                               && shown->plastic.isEmpty() && !shown->shrinkage && core::neededValues(m_study.setup).contains("YoungsModulus"));
    m_solveWith->menuAction()->setEnabled(!m_study.stepsOf("solve").empty() && !jobRunning() && !m_studyRun.running());
    const core::Group *part = sort == "group" ? m_study.setup.group(chosen.section(':', 1)) : nullptr;
    m_giveMapped->setEnabled(part && !part->solids.empty());
    const size_t at = sort == "step" ? size_t(chosen.section(':', 1).toInt()) : m_study.setup.steps.size();
    const bool stepShown = at < m_study.setup.steps.size() && m_study.setup.steps[at].output.contains("stress") && !core::ofModes(m_study.setup.steps[at]);
    // Not offered at all in a study where no material has axes of its own.
    m_askMaterialAxes->setVisible(std::any_of(m_study.setup.materials.begin(), m_study.setup.materials.end(),
                                              [&](const core::Material &m) { return core::byDirection(m, m_study.folder, m_study.setup.units); }));
    m_askMaterialAxes->setEnabled(stepShown);
    m_askMaterialAxes->setChecked(stepShown && m_study.setup.steps[at].output.contains(core::kStressInMaterialAxes));
    const std::vector<const core::StudyStep *> meshSteps = m_study.stepsOf("mesh");
    const core::StudyStep *meshShown = sort == "mesh" ? m_study.step(chosen.section(':', 1)) : nullptr;
    m_giveFilm->setEnabled(meshShown && meshShown->by == "gridforge" && !meshShown->parameters.contains("film"));
    // Offered where there is a film.
    m_askLayers->setVisible(std::any_of(meshSteps.begin(), meshSteps.end(), [](const core::StudyStep *m) { return m->parameters.contains("film"); }));
    m_askLayers->setEnabled(stepShown);
    m_askLayers->setChecked(stepShown && m_study.setup.steps[at].output.contains(core::kStressByLayer));
    m_renameItem->setEnabled(QStringList{"group", "material", "step"}.contains(sort) && chosen.contains(':'));
    m_deleteItem->setEnabled(m_renameItem->isEnabled() || (chosen.contains(':') && QStringList{"contact", "compare", "support", "load", "inlet", "outlet", "symmetry", "potential", "opening", "poling"}.contains(sort)));
    const bool meshed = !m_mesh.points.empty();
    m_addFreecadGroups->setEnabled(meshed && !freecadGroupsFile().isEmpty());
    m_addMaterial->setEnabled(!m_study.folder.isEmpty());
    m_addStep->setEnabled(!m_study.folder.isEmpty());
    m_replaceGeometry->setEnabled(!m_study.folder.isEmpty());
    // Not while the study's steps run: a refinement writes its passes in it.
    for (const auto &[action, words, name] : {std::tuple{m_undo, m_history.undoWords(), tr("&Undo")}, std::tuple{m_redo, m_history.redoWords(), tr("&Redo")}}) {
        action->setEnabled(!words.isEmpty() && !m_studyRun.running());
        action->setText(words.isEmpty() ? name : name + ": " + QString(words).replace('&', "&&"));
    }
    m_addContact->setEnabled(!m_study.folder.isEmpty());
    m_runAction->setEnabled((meshed || !m_meshHeld.isEmpty()) && m_changedGroup.isEmpty() && !jobRunning() && !m_studyRun.running()
                            && !m_study.stepsOf("solve").empty());
    m_stopAction->setEnabled(m_installer->running() || jobRunning() || m_meshRun.running() || m_studyRun.running());
    m_runAgain->setEnabled(!chosenRun().isEmpty() && !jobRunning() && !m_meshRun.running() && !m_studyRun.running());
    m_refine->setEnabled(!m_study.stepsOf("solve").empty() && m_changedGroup.isEmpty() && !jobRunning()
                         && !m_meshRun.running() && !m_studyRun.running());
    m_checkMesh->setEnabled(m_refine->isEnabled());
    const QString noLook = core::whyNoQuickLook(m_study);
    m_quickLook->setEnabled(m_refine->isEnabled() && noLook.isEmpty());
    m_quickLook->setToolTip(noLook.isEmpty() ? m_quickLookTip : tr("Not for this study: %1").arg(noLook));
    // Refined by the stress error: not where there is no stress.
    const QString noStress = core::whyNotRefined(m_study.setup);
    m_refine->setEnabled(m_refine->isEnabled() && noStress.isEmpty());
    m_refine->setToolTip(noStress.isEmpty() ? m_refineTip : tr("Not for this study: %1").arg(noStress));
    m_sweep->setBusy(jobRunning() || m_meshRun.running() || m_studyRun.running());
    m_predict->setBusy(jobRunning() || m_meshRun.running() || m_studyRun.running());
    const bool results = m_results->timeCount() > 0;
    m_compareTest->setEnabled(results);
    for (QAction *a : m_vcr)
        a->setEnabled(results);
    m_colourBy->setEnabled(results);
    m_colorMap->setEnabled(results && m_frame.surface);
    m_rescale->setEnabled(results);
    m_play->setEnabled(m_results->timeCount() > 1);
    m_savePicture->setEnabled(results && m_frame.surface);
    m_saveFilm->setEnabled(results && m_frame.surface && !(m_film && m_film->running()));
    m_loop->setEnabled(m_results->timeCount() > 1);
    m_deform->setEnabled(results && m_results->canDeform());
    m_autoDeform->setEnabled(results && m_results->canDeform());
    // A flow's controls in a flow's results, the shape's in the others':
    // one row, never squeezed (the view keeps its room). Decided from the
    // results: a hidden action says it is disabled.
    const bool flow = results && m_results->hasVelocity();
    for (QAction *a : m_sliceShown)
        a->setVisible(flow);
    for (QAction *a : m_deformShown)
        a->setVisible(!flow || m_results->canDeform());
    m_slice->setEnabled(flow);
    const bool sliced = flow && m_slice->isChecked();
    m_sliceAxis->setEnabled(sliced);
    m_slicePosition->setEnabled(sliced);
    m_arrows->setEnabled(sliced);
    m_openParaView->setEnabled(results);
    updateNextStep();
}

void MainWindow::setJobState(const QString &state)
{
    QTreeWidgetItem *item = nullptr;
    for (QTreeWidgetItem *i : m_tree->findItems(m_solveStep, Qt::MatchExactly | Qt::MatchRecursive))
        if (i->data(0, Qt::UserRole + 1).toString() == "job")
            item = i;
    if (item) {
        item->setText(1, QString("%1, %2").arg(m_toolkitName, state));
        item->setToolTip(1, item->text(1));
    }
}

void MainWindow::run()
{
    const std::vector<const core::StudyStep *> solves = m_study.stepsOf("solve");
    if (!m_meshHeld.isEmpty() && !jobRunning()) {  // allowed, it is meshed first, as on opening
        if (allowOwnToolkits(m_study.folder))
            startMeshing();
        return;
    }
    if (solves.empty() || m_mesh.points.empty() || jobRunning() || unapplied())
        return;
    const core::StudyStep &step = *solves.front();
    if (!allowOwnToolkits(m_study.folder))
        return;

    // The toolkit, found by its manifest; the shipped adapters sit beside
    // the window's own program.
    const QString here = QCoreApplication::applicationDirPath();
    qputenv("PATH", core::pathWith(here, qEnvironmentVariable("PATH")).toLocal8Bit());
    const core::ToolkitSet toolkits = studyToolkits();
    for (const QString &note : toolkits.notes)
        say(note, Tone::Warning);
    for (const QString &problem : toolkits.problems)
        say(tr("A toolkit is left out: %1").arg(problem), Tone::Problem);
    QString why;
    const core::Toolkit *toolkit = core::namedToolkit(
        toolkits, step.by, "solve", step.parameters["kind"].toString("structural.static"), &why);
    if (!toolkit) {
        say(tr("Cannot run: %1").arg(why), Tone::Problem);
        if (const core::Toolkit *named = toolkits.find(step.by);
            named && core::installFor(*named) && !core::availability(*named).ready)
            offerInstall(*named, true);
        return;
    }

    // The set-up filled from its cards; the job folder for this run.
    core::Setup setup = m_study.setup;
    if (!core::fillFromCards(setup, m_study.folder, &why)) {
        say(tr("Cannot run: %1").arg(why), Tone::Problem);
        return;
    }
    // The run's record (study spec 2.2), when the mesh solved is the one
    // its mesh step's latest run made.
    const QString meshLink = step.inputs.count("mesh") ? step.inputs.at("mesh").value(0) : QString();
    m_solveFingerprint = {};
    m_solveStepRun = step;
    const bool recorded = !m_meshFile.isEmpty() && core::linkedFile(m_study, meshLink, &why) == m_meshFile;
    m_solveClock.start();
    m_solveLog.clear();
    m_solveRepeatable = false;
    for (const core::ToolkitStage &stage : toolkit->stages)
        m_solveRepeatable = m_solveRepeatable || (stage.stage == "solve" && stage.repeatable);
    const QString folder = core::nextRunFolder(m_study, step.id);
    m_solveStep = step.id;
    m_toolkitName = toolkit->name;
    m_runNumber = QDir(folder).dirName().toInt();
    m_runFolder = folder;
    m_job->clear();
    m_metricPlot->clear();
    m_metricPlot->hide();
    appendLine(m_job, tr("Run %1 with %2, in %3").arg(m_runNumber).arg(toolkit->name, folder), Tone::Detail);
    if (auto *d = findChild<QDockWidget *>("jobDock")) {
        d->raise();
        resizeDocks({d}, {160}, Qt::Vertical);  // the view keeps its room
    }
    m_jobStudy = m_study.folder;
    m_jobRun = m_runNumber;
    m_jobToolkit = m_toolkitName;
    setJobState(tr("running (run %1)").arg(m_runNumber));
    m_outcome = WindowState::Outcome::None;
    m_progressText.clear();
    m_percent = 0;
    m_progress->setValue(0);
    m_progress->setVisible(true);
    say(tr("Preparing run %1...").arg(m_runNumber));
    // The study's files checked and the mesh written: seconds for a large
    // mesh, so beside the window, on copies of its own. The mesh's grid is
    // only read, here and there.
    core::ResultsSeries mesh = m_mesh;
    for (core::TimePoint &t : mesh.points) {
        auto own = vtkSmartPointer<vtkUnstructuredGrid>::New();
        own->ShallowCopy(t.grid);
        t.grid = own;
    }
    m_preparing = true;
    m_prepareStopped = false;
    m_prepareWatch.setFuture(QtConcurrent::run([study = m_study, step, setup, mesh, recorded, folder, toolkit = *toolkit] {
        RunReady out;
        out.toolkit = toolkit;
        out.folder = folder;
        if (recorded) {
            QString unrecorded;  // no record then, as before; the solve goes on
            core::HashCache hashes(study.folder);
            out.fingerprint = core::fingerprint(study, step, core::toolkitWho(toolkit), &unrecorded, &hashes);
            hashes.save(nullptr);
        }
        core::writeSolveJob(folder, step.parameters["kind"].toString("structural.static"), setup, study.setupJson,
                            study.folder, mesh, &out.why);
        return out;
    }));
    updateActions();
}

void MainWindow::onRunPrepared()
{
    const RunReady ready = m_prepareWatch.result();
    m_preparing = false;
    if (m_prepareStopped) {
        onJobFinished(3, {}, false);
        return;
    }
    QString why = ready.why;
    if (why.isEmpty()) {
        m_solveFingerprint = ready.fingerprint;
        if (m_runner.start(ready.toolkit, ready.folder, &why)) {
            if (jobIsThisStudys())
                say(tr("Solving with %1 (run %2)...").arg(ready.toolkit.name).arg(m_jobRun));
            updateActions();
            return;
        }
    }
    m_progress->setVisible(false);
    if (jobIsThisStudys()) {
        m_outcome = WindowState::Outcome::Failed;
        setJobState(tr("failed (run %1)").arg(m_jobRun));
        say(tr("Cannot run: %1").arg(why), Tone::Problem);
    } else {
        say(tr("Cannot run %1: %2").arg(m_jobStudy, why), Tone::Problem);
    }
    updateActions();
}

// The shipped ones, the user's and the study's own (toolkits spec 3), the
// last held until allowed.
// The toolkits that solve what the study asks, the one it has checked; one whose program is not on this computer can be
// chosen all the same, for the study may be run on another.
void MainWindow::offerSolvers()
{
    m_solveWith->clear();
    const std::vector<const core::StudyStep *> solves = m_study.stepsOf("solve");
    if (solves.empty())
        return;
    const core::ToolkitSet toolkits = studyToolkits();
    for (const core::Offer &o : toolkits.offers("solve", solves.front()->parameters["kind"].toString("structural.static"), {})) {
        if (!o.can)
            continue;
        const QString id = o.toolkit->id, name = o.toolkit->name;
        QAction *a = m_solveWith->addAction(core::availability(*o.toolkit).ready ? name : tr("%1 (not installed here)").arg(name));
        a->setObjectName("solveWith:" + id);
        a->setCheckable(true);
        a->setChecked(solves.front()->by == id);
        connect(a, &QAction::triggered, this, [this, id, name] {
            QString error;
            if (!core::solveWith(m_study.folder, id, &error)) {
                say(tr("Cannot: %1").arg(error), Tone::Problem);
                return;
            }
            say(tr("%1 solves the study from here on").arg(name), Tone::Done);
            reopenAt(selectedKey());
        });
    }
}

core::ToolkitSet MainWindow::studyToolkits() const
{
    core::ToolkitSet toolkits = core::findToolkits(
        core::studyToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS, m_study.folder));
    core::holdUntrusted(toolkits, m_study.folder);
    return toolkits;
}

bool MainWindow::hasMoreSteps() const
{
    // The window meshes the first mesh step and solves the first solve;
    // a mesh, solve or derive step after that solve is the rest of the
    // study (a comparison is made as the results are shown).
    bool afterSolve = false;
    for (const core::StudyStep &s : m_study.steps) {
        if (afterSolve && (s.kind == "mesh" || s.kind == "solve" || s.kind == "derive"))
            return true;
        afterSolve = afterSolve || s.kind == "solve";
    }
    return false;
}

QString MainWindow::chosenRun() const
{
    const QTreeWidgetItem *item = m_tree->currentItem();
    return item && item->data(0, Qt::UserRole + 1).toString() == "run" ? item->text(0) : QString();
}

void MainWindow::runRest(const QStringList &again)
{
    if (!allowOwnToolkits(m_study.folder))
        return;
    // gf-study run (study spec 2.2): the first mesh and solve are up to
    // date by their records, so only the rest runs.
    QStringList arguments{"run"};
    for (const QString &id : again)
        arguments << "--again" << id;
    arguments << m_study.folder;
    if (again.isEmpty()) {
        appendLine(m_job, tr("The rest of the study, by gf-study run %1").arg(m_study.folder), Tone::Detail);
        say(tr("Running the study's other steps..."));
    } else {
        appendLine(m_job, tr("%1 again, by gf-study run --again %1 %2").arg(again.join(" --again "), m_study.folder),
                   Tone::Detail);
        say(tr("Running %1 again...").arg(again.join(", ")));
    }
    m_restRefine = m_restCheck = m_restSweep = m_restLook = false;
    m_restPredict = Predicting::No;
    startStudyProcess(arguments);
}

void MainWindow::checkAgainstMesh()
{
    if (!allowOwnToolkits(m_study.folder))
        return;
    const QString folder = core::meshCheckFolder(m_study.folder);
    const QDir there(folder);
    if (there.exists() && !there.isEmpty() && !there.exists("convergence.json")) {
        say(tr("Cannot check: %1 is there already, and is not a check's").arg(folder), Tone::Problem);
        return;
    }
    appendLine(m_job, tr("Checked against its mesh, by gf-study converge %1 -o %2").arg(m_study.folder, folder), Tone::Detail);
    say(tr("Checking the study against its mesh, on three of them..."));
    m_restRefine = m_restSweep = m_restLook = false;
    m_restPredict = Predicting::No;
    m_restCheck = true;
    startStudyProcess({"converge", m_study.folder, "-o", folder});
}

void MainWindow::sweepStudy(const QString &plan, const QString &folder, int jobs)
{
    if ((m_sweep->study() == m_study.folder && unapplied()) || !allowOwnToolkits(m_sweep->study())
        || !allowScripts(plan))
        return;
    appendLine(m_job, tr("A parameter study, by gf-study sweep %1 -o %2").arg(plan, folder), Tone::Detail);
    say(tr("Solving the parameter study..."));
    m_restRefine = m_restCheck = m_restLook = false;
    m_restSweep = true;
    m_restPredict = Predicting::No;
    // Of the study varied, which need not be the one open (a case of it).
    m_studyRun.start(studyProgram(), {"sweep", plan, "-o", folder, "--jobs", QString::number(jobs)}, m_sweep->study());
    updateActions();
}

void MainWindow::trainModel(const QString &sweep, const QString &model)
{
    appendLine(m_job, tr("A model trained, by gf-study train %1 -o %2").arg(sweep, model), Tone::Detail);
    say(tr("Training a model on the solved cases..."));
    m_restRefine = m_restCheck = m_restSweep = m_restLook = false;
    m_restPredict = Predicting::Training;
    m_training = model;
    m_progressText.clear();
    m_studyRun.start(studyProgram(), {"train", sweep, "-o", model}, m_sweep->study());
    updateActions();
}

void MainWindow::offerInstall(const core::Toolkit &toolkit, bool missing)
{
    if (m_installer->running()) {
        say(tr("An installer is being downloaded already; Stop ends it"), Tone::Warning);
        return;
    }
    const core::ToolkitInstall what = *core::installFor(toolkit);
    const bool here = core::availability(toolkit).ready;
    QMessageBox ask(QMessageBox::Question, tr("Install %1").arg(toolkit.name),
                    (missing ? tr("This study is solved by %1, which is not on this computer.").arg(toolkit.name)
                     : here  ? tr("%1 is on this computer already.").arg(toolkit.name)
                             : tr("%1 is not on this computer.").arg(toolkit.name))
                        + "\n\n"
                        + tr("Download %1 (%2 MB, from %3) and open it?")
                              .arg(what.name).arg(what.bytes / 1000000).arg(QUrl(what.url).host())
                        + "\n\n" + what.note,
                    QMessageBox::Ok | QMessageBox::Cancel, this);
    ask.setObjectName(QStringLiteral("installToolkit"));
    ask.button(QMessageBox::Ok)->setText(tr("Download"));
    ask.setInformativeText(toolkit.notices.join("\n"));
    if (ask.exec() != QMessageBox::Ok)
        return;
    connect(m_installer, &core::ToolkitInstaller::finished, this,
            [this, name = toolkit.name, what](const QString &path, const QString &why) {
                statusBar()->clearMessage();
                if (why.isEmpty())
                    say(tr("The installer of %1 is open (%2). %3 When it is done, press Run (F5).").arg(name, path, what.note),
                        Tone::Done);
                else if (why == "stopped")
                    say(tr("The download was stopped"), Tone::Warning);
                else
                    say(tr("%1 was not installed: %2").arg(name, why), Tone::Problem);
                updateActions();
            },
            Qt::SingleShotConnection);
    say(tr("Downloading %1 from %2...").arg(what.name, what.url));
    m_installer->start(what, QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/installers");
    updateActions();
}

void MainWindow::runForPrediction(Predicting what, const QStringList &arguments)
{
    // Solving is a parameter study of one case, its plan the second word.
    if (!allowOwnToolkits(m_predict->study()) || (what == Predicting::Solving && !allowScripts(arguments.value(1))))
        return;
    appendLine(m_job, tr("By gf-study %1").arg(arguments.join(' ')), Tone::Detail);
    m_restRefine = m_restCheck = m_restSweep = m_restLook = false;
    m_restPredict = what;
    // Of the study asked about, which need not be the one open.
    m_progressText.clear();
    m_studyRun.start(studyProgram(), arguments, m_predict->study());
    updateActions();
}

void MainWindow::showPrediction(const QString &resultsFile)
{
    for (QTreeWidgetItem *i : m_tree->findItems(tr("Results"), Qt::MatchExactly)) {
        i->setText(1, tr("a prediction, not solved"));
        i->setToolTip(1, resultsFile);
    }
    m_outcome = WindowState::Outcome::Predicted;
    readResultsFile(resultsFile, tr(" reading the prediction... "));
    updateActions();
    updateNextStep();
}

void MainWindow::quickLook()
{
    if (!allowOwnToolkits(m_study.folder))
        return;
    appendLine(m_job, tr("A quick look, by gf-study look %1").arg(m_study.folder), Tone::Detail);
    say(tr("A quick look, on elements twice as large..."));
    m_restRefine = m_restCheck = m_restSweep = false;
    m_restPredict = Predicting::No;
    m_restLook = true;
    startStudyProcess({"look", m_study.folder});
}

void MainWindow::showQuickLook(const QString &resultsFile)
{
    for (QTreeWidgetItem *i : m_tree->findItems(tr("Results"), Qt::MatchExactly)) {
        i->setText(1, tr("a quick look, coarse"));
        i->setToolTip(1, resultsFile);
    }
    m_outcome = WindowState::Outcome::QuickLook;
    readResultsFile(resultsFile, tr(" reading the quick look... "));
    updateActions();
    updateNextStep();
}

void MainWindow::showMeshCheck()
{
    if (m_meshCheck.verdicts.empty())
        return;
    QStringList lines;
    for (const core::MeshCheck::Verdict &v : m_meshCheck.verdicts)
        lines << v.words;
    if (!m_meshCheck.current)
        lines.prepend(tr("Checked before the study was changed:"));
    auto *said = new QLabel(lines.join("\n\n"), m_properties);
    said->setObjectName(QStringLiteral("meshCheckSaid"));
    said->setWordWrap(true);
    said->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_propertyForm->addRow(tr("Against the mesh"), said);
}

void MainWindow::refineStudy(double targetError)
{
    if (!allowOwnToolkits(m_study.folder))
        return;
    const QString target = QString::number(targetError, 'g', 6);
    appendLine(m_job,
               tr("Refined by its error, under %1 %, by gf-study refine --target-error %1 %2").arg(target, m_study.folder),
               Tone::Detail);
    say(tr("Refining the study by its error, under %1 %...").arg(target));
    m_restRefine = true;
    m_restCheck = m_restSweep = m_restLook = false;
    m_restPredict = Predicting::No;
    m_refineVerdict.clear();
    startStudyProcess({"refine", "--target-error", target, m_study.folder});
}

QString MainWindow::studyProgram() const
{
    return qEnvironmentVariableIsSet("GF_STUDY")
               ? qEnvironmentVariable("GF_STUDY")
               : core::meshWorkerProgram(QCoreApplication::applicationDirPath(), GF_BUILT_STUDY);
}

// A toolkit a study brings with it is a program its maker chose: run only
// when the user says so, once, until it changes (core/ToolkitTrust).
bool MainWindow::allowOwnToolkits(const QString &studyFolder)
{
    core::ToolkitSet toolkits = core::findToolkits(
        core::studyToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS, studyFolder));
    core::holdUntrusted(toolkits, studyFolder);
    const std::vector<core::Toolkit> held = core::heldToolkits(toolkits);
    if (held.empty())
        return true;
    QStringList named;
    for (const core::Toolkit &t : held)
        named << tr("%1, in %2\nIts command: %3")
                     .arg(t.name, QDir::toNativeSeparators(t.folder), core::commandFor(t, QStringLiteral("JOB")).join(' '));
    QString error;
    if (!askTrust(tr("The Study's Own Program"),
                  (held.size() == 1 ? tr("This study brings a program of its own, and wants to run it:")
                                    : tr("This study brings programs of its own, and wants to run them:"))
                      + "\n\n" + named.join("\n"),
                  tr("It can do anything you can do on this computer. Run it only if you trust who made "
                     "the study. You are asked again if it changes."))) {
        say(tr("Not run: the study's own program was not allowed"), Tone::Warning);
        return false;
    }
    for (const core::Toolkit &t : held)
        if (!core::trustToolkit(t, studyFolder, &error)) {
            say(tr("Not run: %1").arg(error), Tone::Problem);
            return false;
        }
    return true;
}

bool MainWindow::askTrust(const QString &title, const QString &text, const QString &detail)
{
    QMessageBox ask(QMessageBox::Warning, title, text, QMessageBox::Ok | QMessageBox::Cancel, this);
    ask.setObjectName(QStringLiteral("trustToolkit"));
    ask.setTextFormat(Qt::PlainText);
    ask.setInformativeText(detail);
    ask.button(QMessageBox::Ok)->setText(tr("Trust and Run"));
    ask.setDefaultButton(QMessageBox::Cancel);
    return ask.exec() == QMessageBox::Ok;
}

bool MainWindow::allowScripts(const QString &plan)
{
    QString error;
    std::map<QString, QByteArray> held;
    for (const QString &script : core::planScripts(plan, &error)) {
        QFile file(script);
        if (!file.open(QIODevice::ReadOnly)) {
            error = tr("cannot read %1").arg(script);
            break;
        }
        if (const QByteArray text = file.readAll(); !core::scriptTrusted(text))
            held[script] = text;
    }
    if (!error.isEmpty()) {
        say(tr("Not run: %1").arg(error), Tone::Problem);
        return false;
    }
    if (held.empty())
        return true;
    QStringList named;
    for (const auto &[script, text] : held)
        named << QDir::toNativeSeparators(script);
    if (!askTrust(tr("The Script That Draws the Part"),
                  tr("This parameter study draws its part with Gmsh, from:") + "\n\n" + named.join("\n"),
                  tr("A Gmsh script can run any program on this computer. Run it only if it is yours, or you trust "
                     "who made it. You are asked again if it changes."))) {
        say(tr("Not run: the script that draws the part was not allowed"), Tone::Warning);
        return false;
    }
    for (const auto &[script, text] : held)
        if (!core::trustScript(text, script, &error)) {
            say(tr("Not run: %1").arg(error), Tone::Problem);
            return false;
        }
    return true;
}

void MainWindow::startStudyProcess(const QStringList &arguments)
{
    // In a process, so the window keeps answering (tenet 7), its lines in
    // the Job dock (gui/StudyProcess).
    m_progressText.clear();  // the last solve's
    m_studyRun.start(studyProgram(), arguments, m_study.folder);
    updateActions();
}

void MainWindow::onStudyLine(const StudyLine &line)
{
    appendLine(m_job, line.text, line.problem ? Tone::Problem : Tone::Detail);
    if (!line.verdict.isEmpty())
        m_refineVerdict = line.verdict;
    if (m_restSweep && line.text.startsWith("case "))
        m_sweep->refresh();
    // A step's own lines go in the status bar's sentence, its tool's only in the Job dock.
    if (!line.detail && !line.problem && m_studyRun.folder() == m_study.folder) {
        m_progressText = line.text;
        updateNextStep();
    }
}

void MainWindow::refreshRuns()
{
    if (!m_study.folder.isEmpty())
        m_statusQuery.ask(studyProgram(), m_study.folder);
}

void MainWindow::onStatus(const QString &folder, const std::map<QString, QString> &said, int code, const QString &err)
{
    if (folder != m_study.folder)
        return;
    {
        // The step whose results are the latest: "steps/<id>/runs/...".
        const QString of = QDir(folder).relativeFilePath(shownResults()).section('/', 1, 1);
        const auto found = said.find(of);
        m_resultsOld = found != said.end() && runMark(found->second) == RunMark::Pending;
        updateNextStep();
    }
    QTreeWidgetItem *runs = nullptr;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        if (m_tree->topLevelItem(i)->data(0, Qt::UserRole + 1).toString() == "runs")
            runs = m_tree->topLevelItem(i);
    for (int k = 0; runs && k < runs->childCount(); ++k) {
        QTreeWidgetItem *item = runs->child(k);
        const auto found = said.find(item->text(0));
        const QString words = found != said.end() ? found->second
                              : code != 0         ? tr("not known: %1").arg(err)
                                                  : tr("not known");
        item->setText(1, words);
        item->setToolTip(1, words);
        item->setToolTip(0, QStringLiteral("%1: %2").arg(item->text(0), words));
        // The checklist's badges (StepState::words gives the words).
        const RunMark mark = runMark(words);
        const Tone tone = mark == RunMark::Done ? Tone::Done : mark == RunMark::Pending ? Tone::Warning : Tone::Problem;
        item->setData(0, Qt::UserRole + 2, mark == RunMark::Done      ? QStringLiteral("done")
                                           : mark == RunMark::Pending ? QStringLiteral("pending")
                                                                      : QStringLiteral("problem"));
        item->setIcon(0, badged(icon("pqRecentFile"), toneColour(tone)));
        // The name too, so the state is seen without finding the badge
        // (David, 2026-12-14); plain when up to date.
        item->setForeground(0, mark == RunMark::Done ? QBrush() : QBrush(toneColour(tone)));
        item->setForeground(1, mark == RunMark::Done ? QBrush() : QBrush(toneColour(tone)));
    }
    // A run row selected: Properties says its state as now, not as before
    // the run (a form holding what was typed is left alone).
    const QTreeWidgetItem *current = m_tree->currentItem();
    if (current && current->parent() == runs && !propertiesTakeInput())
        showProperties(m_tree->currentItem());
}

void MainWindow::onRestFinished(int exitCode)
{
    m_progressText.clear();
    const bool here = m_studyRun.folder() == m_study.folder;
    if (m_restPredict == Predicting::Training) {
        m_sweep->reload();
        if (m_studyRun.stopped()) {
            say(tr("The training was stopped"), Tone::Warning);
        } else if (exitCode != 0) {
            say(tr("No model was trained (exit code %1): see the Job dock").arg(exitCode), Tone::Problem);
        } else if (m_predict->study() != m_studyRun.folder()) {
            say(tr("The model of %1 is trained: %2").arg(m_studyRun.folder(), m_training), Tone::Done);
        } else if (m_predict->setModel(m_training)) {
            say(tr("The model is trained; %1").arg(m_predict->measured()), Tone::Done);
            if (auto *d = findChild<QDockWidget *>("predictDock")) {
                d->show();
                d->raise();
            }
        }
        updateActions();
        return;
    }
    if (m_restPredict != Predicting::No) {
        const bool asked = m_restPredict == Predicting::Asked;
        m_predict->reload();
        if (m_studyRun.stopped())
            say(asked ? tr("The model was stopped") : tr("The solve of what was predicted stopped"), Tone::Warning);
        else if (exitCode != 0)
            say(asked ? tr("The model could not be asked (exit code %1): see the Job dock").arg(exitCode)
                      : tr("What was predicted could not be solved (exit code %1): see the Job dock").arg(exitCode),
                Tone::Problem);
        else if (m_predict->study() != m_studyRun.folder())
            // Another study was opened meanwhile, and is what is shown.
            say((asked ? tr("The prediction for %1 is made; open that study to see it")
                       : tr("What was predicted for %1 is solved; open that study to compare them"))
                    .arg(m_studyRun.folder()),
                Tone::Done);
        else if (!asked)
            say(m_predict->checked(), Tone::Done);
        else if (const QString made = latestPrediction(m_study.folder); here && !made.isEmpty()) {
            say(tr("Predicted, not solved: see the Prediction dock"), Tone::Warning);
            showPrediction(made);
        }
        updateActions();
        updateNextStep();
        return;
    }
    if (m_restLook) {
        const QString folder = core::quickLookFolder(m_studyRun.folder());
        if (m_studyRun.stopped())
            say(tr("The quick look was stopped"), Tone::Warning);
        else if (exitCode != 0)
            say(tr("The quick look failed (exit code %1): see the Job dock").arg(exitCode), Tone::Problem);
        else if (!here)
            say(tr("The quick look at %1 is solved, in %2").arg(m_studyRun.folder(), folder), Tone::Done);
        else {
            QString error;
            const core::Study coarse = core::readStudy(folder, &error);
            const std::vector<const core::StudyStep *> solves = coarse.stepsOf("solve");
            const QString made = solves.empty() ? QString() : core::latestRun(coarse, solves.front()->id).output("results");
            if (made.isEmpty()) {
                say(tr("The quick look cannot be shown: %1").arg(error.isEmpty() ? tr("no results in %1").arg(folder) : error), Tone::Problem);
            } else {
                say(tr("A quick look, not the study's own solve; it is kept in %1").arg(folder), Tone::Warning);
                showQuickLook(made);
            }
        }
        updateActions();
        updateNextStep();
        return;
    }
    if (m_restSweep) {
        // The study itself is as it was; its cases are in the dock.
        m_sweep->reload();
        const core::SweepTable t = core::readSweepTable(core::sweepFolder(m_studyRun.folder()));
        const auto solved =
            std::count_if(t.cases.begin(), t.cases.end(), [](const auto &c) { return c.state == "solved"; });
        const QString words = tr("%1 of %2 cases solved").arg(solved).arg(t.cases.size());
        if (m_studyRun.stopped())
            say(tr("The parameter study stopped, %1; Run goes on with it").arg(words), Tone::Warning);
        else if (exitCode != 0 && solved == 0)
            say(tr("The parameter study failed (exit code %1): see the Job dock").arg(exitCode), Tone::Problem);
        else
            say(tr("The parameter study: %1").arg(words), exitCode == 0 ? Tone::Done : Tone::Warning);
        updateActions();
        return;
    }
    if (m_restCheck) {
        // The study itself is as it was: its results stay as shown.
        if (m_studyRun.stopped()) {
            say(tr("The check against the mesh stopped; the solves made are kept"), Tone::Warning);
        } else if (exitCode != 0) {
            say(tr("The check against the mesh failed (exit code %1): see the Job dock").arg(exitCode), Tone::Problem);
        } else {
            const core::MeshCheck check = core::readMeshCheck(m_studyRun.folder());
            for (const core::MeshCheck::Verdict &v : check.verdicts)
                say(tr("Against the mesh, %1").arg(v.words), v.settles ? Tone::Done : Tone::Warning);
            if (here) {
                m_meshCheck = check;
                if (!propertiesTakeInput())
                    showProperties(m_tree->currentItem());
            }
        }
        updateActions();
        updateNextStep();
        return;
    }
    if (m_restRefine) {
        // Its passes are steps of study.json now: the study read again
        // (the mesh kept when what it is made from is unchanged).
        if (here) {
            const QString key = selectedKey();
            const Typed rest = typed();
            // Something new being filled in is kept as it is (review
            // 2026-12-26): the study is read again once it is added or left.
            if (fillingInNew())
                m_readAgain = true;
            else {
                openStudy(m_study.folder);
                if (!key.isEmpty() && selectKey(key))
                    typeAgain(rest);
            }
        }
        if (m_studyRun.stopped())
            say(tr("Refining stopped; the passes made are kept"), Tone::Warning);
        else if (exitCode != 0)
            say(tr("Refining failed (exit code %1): see the Job dock").arg(exitCode), Tone::Problem);
        else
            say(tr("Refined: %1").arg(m_refineVerdict), Tone::Done);
    } else if (m_studyRun.stopped())
        say(tr("The study's other steps stopped; what they made is kept"), Tone::Warning);
    else if (exitCode != 0)
        say(tr("The study's other steps failed (exit code %1): see the Job dock").arg(exitCode), Tone::Problem);
    else
        say(here ? tr("The study's other steps run") : tr("The other steps of %1 run").arg(m_studyRun.folder()), Tone::Done);
    refreshRuns();
    if (here) {
        // Meshed again by gf-study: that mesh is the one to show and to solve
        // on. With the old one no later run was recorded (review 2026-12-26).
        if (!m_meshPending && !meshIsLatest())
            startMeshing();
        const QString latest = latestResults();
        if (!latest.isEmpty())
            showResults(latest);
    }
    updateActions();
}

void MainWindow::onJobLine(const core::ProtocolLine &l)
{
    using Type = core::ProtocolLine::Type;
    // Kept for the run's log (study spec 2.2), as gf-study keeps it.
    if (l.type == Type::Progress)
        m_solveLog << QString("  %1%  %2").arg(100 * l.fraction, 3, 'f', 0).arg(l.text);
    else if (l.type == Type::Metric)
        m_solveLog << "        " + core::metricLogText(l);
    else if (l.type == Type::Log)
        m_solveLog << QString("  %1: %2").arg(l.level, l.text);
    else if (l.type == Type::Other)
        m_solveLog << "  " + l.text;
    switch (l.type) {
    case Type::Progress:
        appendLine(m_job, QString("%1%  %2").arg(100 * l.fraction, 3, 'f', 0).arg(l.text), toneOf(l));
        m_progress->setValue(qRound(100 * l.fraction));
        m_progressText = l.text;
        m_percent = qRound(100 * l.fraction);
        updateNextStep();
        break;
    case Type::Metric:
        appendLine(m_job, "        " + core::metricLogText(l), toneOf(l));
        m_metricPlot->add(l);
        m_metricPlot->show();
        break;
    case Type::Log:
        appendLine(m_job, QString("  %1: %2").arg(l.level, l.text), toneOf(l));
        if (l.level == "warning" || l.level == "error")
            say(QString("%1 (%2): %3").arg(m_toolkitName, l.level, l.text), toneOf(l));
        break;
    case Type::File:
        if (l.role == "deck" && jobIsThisStudys())
            showDeck(QDir(m_runFolder).filePath(l.path), m_runNumber);
        break;
    case Type::Other:
        appendLine(m_job, "  " + l.text, toneOf(l));
        break;
    }
}

bool MainWindow::fillingInNew() const
{
    return m_properties->findChild<QLineEdit *>(QStringLiteral("materialName"))
           || m_properties->findChild<QLineEdit *>(QStringLiteral("groupName"));
}

bool MainWindow::propertiesTakeInput() const
{
    for (const QWidget *w : m_properties->findChildren<QWidget *>()) {
        const auto *button = qobject_cast<const QAbstractButton *>(w);
        if (qobject_cast<const QLineEdit *>(w) || qobject_cast<const QComboBox *>(w) ||
            qobject_cast<const QAbstractSpinBox *>(w) || (button && button->isCheckable()))
            return true;
    }
    return false;
}

bool MainWindow::jobIsThisStudys() const { return m_jobStudy == m_study.folder; }

void MainWindow::onJobFinished(int exitCode, const QString &results, bool)
{
    m_progress->setVisible(false);
    if (exitCode == 0 && !results.isEmpty() && !m_solveFingerprint.isEmpty()) {
        QString error;
        core::HashCache hashes(m_jobStudy);
        const QString folder = QDir::cleanPath(QFileInfo(results).absolutePath() + "/..");
        QSaveFile log(QDir(folder).filePath("log.txt"));
        const bool logged = log.open(QIODevice::WriteOnly) && gf::core::writeAll(log, (m_solveLog.join('\n') + '\n').toUtf8())
                            && log.commit();
        QJsonObject extra{{"repeatable", m_solveRepeatable}};
        if (logged)
            extra["log"] = "log.txt";
        if (!core::writeRunRecord(folder, m_solveStepRun, m_solveFingerprint,
                                  {{"results", core::outputFile("solve", "results")}},
                                  m_solveClock.elapsed() / 1000.0, &error, &hashes, extra)
            || !hashes.save(&error))
            say(tr("Run %1 is not recorded: %2").arg(m_jobRun).arg(error), Tone::Warning);
        refreshRuns();
    }
    if (!jobIsThisStudys()) {
        // Another study is open now: the run is said, its results left to
        // its own study, which shows them when opened.
        const QString how = exitCode == 3                          ? tr("cancelled")
                            : (exitCode != 0 || results.isEmpty()) ? tr("failed (exit code %1)").arg(exitCode)
                                                                   : tr("solved");
        say(tr("Run %1 of %2 %3, while another study was open; open that study for its results")
                .arg(m_jobRun)
                .arg(m_jobStudy, how),
            exitCode == 0 && !results.isEmpty() ? Tone::Done : Tone::Warning);
        updateActions();
        return;
    }
    m_outcome = exitCode == 3 ? WindowState::Outcome::Cancelled
                : (exitCode != 0 || results.isEmpty()) ? WindowState::Outcome::Failed
                                                       : WindowState::Outcome::Solved;
    if (exitCode == 3) {
        setJobState(tr("cancelled (run %1)").arg(m_runNumber));
        say(tr("Run %1 cancelled; its files are kept").arg(m_runNumber), Tone::Warning);
    } else if (exitCode != 0 || results.isEmpty()) {
        setJobState(tr("failed (run %1)").arg(m_runNumber));
        say(tr("Run %1 failed (exit code %2): see the Job dock").arg(m_runNumber).arg(exitCode), Tone::Problem);
    } else {
        m_resultsOld = false;
        // Solved, but not converged: never in green (review 2026-12-26).
        QFile report(QFileInfo(results).absoluteDir().filePath("results.json"));
        const QJsonObject flow = report.open(QIODevice::ReadOnly)
                                     ? QJsonDocument::fromJson(report.readAll()).object()["flow"].toObject()
                                     : QJsonObject();
        if (flow.contains("converged") && !flow["converged"].toBool()) {
            setJobState(tr("NOT converged (run %1)").arg(m_runNumber));
            say(tr("Run %1 did NOT converge; its last iteration is shown: %2").arg(m_runNumber).arg(results), Tone::Warning);
        } else {
            setJobState(tr("solved (run %1)").arg(m_runNumber));
            say(tr("Run %1 solved: %2").arg(m_runNumber).arg(results), Tone::Done);
        }
        showResults(results);
        if (hasMoreSteps())
            runRest();
    }
    // Properties says the run that just finished when it shows only words.
    // A form is left as it is: what is typed, chosen or picked there is the
    // user's, in every form, and never wiped (review 2026-11-28).
    if (!propertiesTakeInput())
        showProperties(m_tree->currentItem());
    updateActions();
}

void MainWindow::nameDocksOnce()
{
    if (m_namingAsked)
        return;
    m_namingAsked = true;
    // After the move is done: a dock tabbed or taken out is told so first.
    QTimer::singleShot(0, this, [this] {
        m_namingAsked = false;
        for (QDockWidget *d : findChildren<QDockWidget *>()) {
            const bool tabbed = !d->isFloating() && !tabifiedDockWidgets(d).isEmpty();
            if (tabbed && !d->titleBarWidget()) {
                auto *none = new QWidget(d);
                none->setFixedHeight(0);
                d->setTitleBarWidget(none);
            } else if (!tabbed && d->titleBarWidget()) {
                QWidget *none = d->titleBarWidget();
                d->setTitleBarWidget(nullptr);
                none->deleteLater();
            }
        }
    });
}

namespace {
// Raised when the docks change so much that a layout kept by an older
// GridForge would misplace them: that one is then set aside.
constexpr int layoutVersion = 1;
} // namespace

void MainWindow::saveLayout(QSettings &settings) const
{
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/state"), saveState(layoutVersion));
    settings.setValue(QStringLiteral("materials/favorites"), m_materialFavorites);
    settings.setValue(QStringLiteral("materials/recent"), m_materialRecent);
    QVariantMap maps;
    for (const auto &[property, map] : m_colorMapOf)
        maps[property] = map;
    settings.setValue(QStringLiteral("results/colorMaps"), maps);
}

bool MainWindow::restoreLayout(const QSettings &settings)
{
    m_materialFavorites = settings.value(QStringLiteral("materials/favorites")).toStringList();
    m_materialRecent = settings.value(QStringLiteral("materials/recent")).toStringList();
    m_colorMapOf.clear();
    const QVariantMap maps = settings.value(QStringLiteral("results/colorMaps")).toMap();
    for (auto it = maps.begin(); it != maps.end(); ++it)
        m_colorMapOf[it.key()] = it.value().toString();
    const QByteArray geometry = settings.value(QStringLiteral("window/geometry")).toByteArray();
    const QByteArray state = settings.value(QStringLiteral("window/state")).toByteArray();
    if (geometry.isEmpty() || state.isEmpty())
        return false;
    const bool restored = restoreGeometry(geometry) && restoreState(state, layoutVersion);
    // A layout kept while Results was shown: the increments follow the tab
    // shown now, not the one shown then (Qt shows the toolbar again in the
    // full walkthrough, not when its case runs alone; 2026-12-14).
    if (auto *vcr = findChild<QToolBar *>(QStringLiteral("vcrToolbar")))
        vcr->setVisible(m_layouts && m_layouts->currentIndex() == 1);
    if (auto *d = findChild<QDockWidget *>("overTimeDock"))
        d->setVisible(m_timePlot->table().rows() > 0);
    nameDocksOnce();
    return restored;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Hours of a solve went with a click on the window's cross (review 2026-12-26).
    if (jobRunning() || m_studyRun.running()) {
        QMessageBox ask(QMessageBox::Question, tr("Close GridForge"), tr("A solve is still running."),
                        QMessageBox::Close | QMessageBox::Cancel, this);
        ask.setObjectName(QStringLiteral("closeWhileRunning"));
        ask.setInformativeText(tr("Closing the window stops it. The runs that are done are kept."));
        ask.button(QMessageBox::Close)->setText(tr("Stop and Close"));
        ask.button(QMessageBox::Cancel)->setText(tr("Keep It Running"));
        ask.setDefaultButton(QMessageBox::Cancel);
        if (ask.exec() != QMessageBox::Close) {
            event->ignore();
            return;
        }
    }
    QMainWindow::closeEvent(event);
}

QString MainWindow::paraviewProgram(const QStringList &installs)
{
    if (const QString found = QStandardPaths::findExecutable("paraview"); !found.isEmpty())
        return found;
    QString best;
    QVersionNumber newest;
    for (const QString &at : installs) {
        if (at.isEmpty())
            continue;
        for (const QFileInfo &folder : QDir(at).entryInfoList({"ParaView*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString program = folder.absoluteFilePath() + "/bin/paraview.exe";
            const QVersionNumber is =
                QVersionNumber::fromString(QRegularExpression("[0-9]+(\\.[0-9]+)*").match(folder.fileName()).captured(0));
            if (QFileInfo::exists(program) && (best.isEmpty() || is > newest))
                best = program, newest = is;
        }
    }
    return best;
}

QStringList MainWindow::paraviewCommand(const QString &file, const QString &paraview, bool flatpak)
{
    if (!paraview.isEmpty())
        return {paraview, file};
    if (flatpak)
        return {"flatpak", "run", "--filesystem=" + QFileInfo(file).absolutePath(), "org.paraview.ParaView", file};
    return {};
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_view && event->type() == QEvent::MouseMove) {
        auto *e = static_cast<QMouseEvent *>(event);
        // While a button is held the view turns: no tint then.
        hover(e->buttons() == Qt::NoButton && m_layouts->currentIndex() == 0 ? faceAt(e->position().toPoint()) : 0);
    } else if (watched == m_view && event->type() == QEvent::Leave) {
        hover(0);
    }
    if (watched == m_view && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease)) {
        auto *e = static_cast<QMouseEvent *>(event);
        if (e->button() == Qt::LeftButton) {
            if (event->type() == QEvent::MouseButtonPress) {
                m_pressedAt = e->position().toPoint();
            } else if (m_pressedAt.x() >= 0) {
                // Let go where it was pressed: a click, not a turn of the view.
                if ((e->position().toPoint() - m_pressedAt).manhattanLength() < 4 && m_layouts->currentIndex() == 0)
                    pickAt(e->position().toPoint(), e->modifiers() & Qt::ControlModifier);
                m_pressedAt = {-1, -1};
            }
        } else if (e->button() == Qt::RightButton && m_solidSurfaces && m_layouts->currentIndex() == 0) {
            if (event->type() == QEvent::MouseButtonPress) {
                m_rightAt = e->position().toPoint();
            } else if (m_rightAt.x() >= 0) {
                // The same for the solid's menu, once the view has the release.
                const QPoint at = e->position().toPoint();
                if ((at - m_rightAt).manhattanLength() < 4)
                    QTimer::singleShot(0, this, [this, at] { solidMenu(at); });
                m_rightAt = {-1, -1};
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);  // the view still gets it
}

int MainWindow::faceAt(const QPoint &at, std::array<double, 3> *where)
{
    if (!m_surface || !m_meshActor)
        return 0;
    if (!m_surfaceLocator) {
        // Built once per mesh: a ray finds its triangle without trying all.
        m_surfaceLocator = vtkSmartPointer<vtkStaticCellLocator>::New();
        m_surfaceLocator->SetDataSet(m_drawn);  // what the picker sees
        m_surfaceLocator->BuildLocator();
    }
    vtkNew<vtkCellPicker> picker;
    picker->SetTolerance(0.0005);
    picker->PickFromListOn();
    picker->AddPickList(m_meshActor);
    picker->AddLocator(m_surfaceLocator);
    const double k = m_view->devicePixelRatioF();
    if (!picker->Pick(at.x() * k, (m_view->height() - at.y()) * k, 0, m_renderer) || picker->GetCellId() < 0)
        return 0;
    if (where)
        picker->GetPickPosition(where->data());
    vtkDataArray *faces = m_surface->GetCellData()->GetArray("face");
    return faces && picker->GetCellId() < faces->GetNumberOfTuples() ? int(faces->GetComponent(picker->GetCellId(), 0))
                                                                     : 0;
}

void MainWindow::hover(int face)
{
    if (face == m_hovered)
        return;
    m_hovered = face;
    if (face > 0)
        statusBar()->showMessage(tr("Face %1: click to pick it, Ctrl+click to add it").arg(face));
    else if (statusBar()->currentMessage().startsWith(tr("Face ")))
        statusBar()->clearMessage();  // the name goes with the tint
    lightFaces(m_lit);
}

void MainWindow::pickAt(const QPoint &at, bool add)
{
    if (m_edgesPickActor && m_landmarkFor) {
        pickLandmarkAt(at);
        return;
    }
    if (m_edgesPickActor && m_edgeFor && !m_edgeFor->wantsEdge())
        endEdgePick();  // another direction chosen since
    if (m_edgesPickActor) {
        // Waiting for an edge: the click is for that, not for a face.
        pickEdgeAt(at);
        return;
    }
    if (!m_surface || !m_meshActor)
        return;
    const int face = faceAt(at);
    if (!add) {
        m_picked = face > 0 ? std::vector<int>{face} : std::vector<int>{};
    } else if (face > 0) {
        // Ctrl+click: a face added, or taken out again.
        const auto at = std::find(m_picked.begin(), m_picked.end(), face);
        if (at == m_picked.end())
            m_picked.push_back(face);
        else
            m_picked.erase(at);
    }
    showPick(add);
}

void MainWindow::showPick(bool add)
{
    m_hideSolid->setEnabled(m_solidSurfaces && !m_picked.empty());
    // The pick, not a tree item, is what Properties shows now.
    const QSignalBlocker quiet(m_tree);
    const bool lit = m_tree->currentItem();
    m_tree->setCurrentItem(nullptr);
    m_tree->clearSelection();
    if (lit)
        refreshMarkers();  // what was chosen in the tree is ember no more
    lightFaces(m_picked);
    // One more face, or one less, for the load being filled in: what is
    // typed and chosen stays (it was wiped; review 2026-12-26).
    std::unique_ptr<LoadForm> load;
    std::unique_ptr<FlowForm> flow;
    std::unique_ptr<PotentialForm> potential;
    QString named;
    if (auto *name = m_properties->findChild<QLineEdit *>(QStringLiteral("groupName")); name && add) {
        named = name->isModified() ? name->text() : QString();
        for (QWidget *form : {static_cast<QWidget *>(m_properties->findChild<LoadForm *>()),
                              static_cast<QWidget *>(m_properties->findChild<FlowForm *>()),
                              static_cast<QWidget *>(m_properties->findChild<PotentialForm *>())})
            if (form) {
                m_propertyForm->removeWidget(form);
                form->hide();
                form->setParent(nullptr);
                if (auto *l = qobject_cast<LoadForm *>(form))
                    load.reset(l);
                else if (auto *p = qobject_cast<PotentialForm *>(form))
                    potential.reset(p);
                else
                    flow.reset(qobject_cast<FlowForm *>(form));
            }
    }
    showProperties(nullptr);
    if (auto *now = m_properties->findChild<LoadForm *>(); now && load)
        now->takeFrom(*load);
    if (auto *now = m_properties->findChild<FlowForm *>(); now && flow)
        now->takeFrom(*flow);
    if (auto *now = m_properties->findChild<PotentialForm *>(); now && potential)
        now->takeFrom(*potential);
    if (auto *name = m_properties->findChild<QLineEdit *>(QStringLiteral("groupName")); name && !named.isEmpty()) {
        name->setText(named);
        name->setModified(true);
    }
}

void MainWindow::lightFaces(const std::vector<int> &faces)
{
    m_lit = faces;
    if (!m_surface || !m_drawn)
        return;
    vtkDataArray *face = m_surface->GetCellData()->GetArray("face");
    vtkNew<vtkUnsignedCharArray> colours;
    colours->SetName("colours");
    colours->SetNumberOfComponents(3);
    colours->SetNumberOfTuples(m_drawn->GetNumberOfPoints());
    for (vtkIdType c = 0; c < m_surface->GetNumberOfCells(); ++c) {
        const int f = face ? int(face->GetComponent(c, 0)) : 0;
        const bool lit = std::find(faces.begin(), faces.end(), f) != faces.end();
        // Light grey so the part reads on graphite; ember where lit; pale
        // ember under the mouse (FreeCAD's preselection, in our colour).
        const QColor c3 = lit ? ember : f > 0 && f == m_hovered ? QColor(250, 160, 110) : QColor(219, 222, 227);
        const std::array<unsigned char, 3> rgb{uchar(c3.red()), uchar(c3.green()), uchar(c3.blue())};
        for (int k = 0; k < 3; ++k)  // the triangle's own three points
            colours->SetTypedTuple(3 * c + k, rgb.data());
    }
    m_drawn->GetPointData()->SetScalars(colours);
    m_drawn->Modified();
    m_view->renderWindow()->Render();
}

void MainWindow::showPicked()
{
    auto *picked = new QLabel(facesText(m_picked), m_properties);
    picked->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_propertyForm->addRow(tr("Picked"), picked);
    auto *name = new QLineEdit(m_properties);
    name->setObjectName(QStringLiteral("groupName"));
    // The group these faces are already, or a name for a new one: used
    // when the field is left empty.
    name->setPlaceholderText(groupFor(m_picked));
    name->setToolTip(tr("Left empty: %1").arg(name->placeholderText()));
    // In one row, and how to pick more said on the face pointed at: what the faces are
    // to be comes next, and is what they were picked for.
    auto *buttons = new QWidget(m_properties);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(name, 1);
    m_propertyForm->addRow(tr("Group"), buttons);
    picked->setToolTip(tr("Ctrl+click adds a face or takes it out; a click where there is no model lets the pick go."));
    auto *make = new QPushButton(icon("pqApply"), tr("Make"), buttons);
    make->setToolTip(tr("Make these faces a group by this name, and nothing else yet"));
    make->setObjectName(QStringLiteral("makeGroup"));
    // Plain: the form below is where the faces usually go, and its Apply
    // is the one lit.
    row->addWidget(make);
    // A bore and the ends around it: the fluid inside may be what is meant.
    const core::StudyStep *mesh = m_study.step(m_meshStepId);
    if (m_picked.size() > 1 && mesh && mesh->by == "gridforge" && !mesh->parameters.contains("inside")
        && !mesh->parameters.contains("around")) {
        auto *inside = new QPushButton(tr("Mesh the fluid inside"), m_properties);
        inside->setObjectName(QStringLiteral("fluidInside"));
        inside->setToolTip(tr("Mesh the space inside the part instead of the part, for a flow through it: from face %1, "
                              "the first picked, which the fluid touches, closed flat at the openings in %2")
                               .arg(m_picked.front())
                               .arg(facesText({m_picked.begin() + 1, m_picked.end()})));
        auto *own = new QWidget(m_properties);  // its own width, on the left
        auto *line = new QHBoxLayout(own);
        line->setContentsMargins(0, 0, 0, 0);
        line->addWidget(inside);
        line->addStretch();
        m_propertyForm->addRow(own);
        connect(inside, &QPushButton::clicked, this, [this] { meshFluidInside(m_picked); });
    }
    connect(make, &QPushButton::clicked, this, &MainWindow::makeGroup);
    connect(name, &QLineEdit::returnPressed, this, &MainWindow::makeGroup, Qt::QueuedConnection);
    showLoadForm({}, {});
}

QString MainWindow::groupFor(const std::vector<int> &faces) const
{
    std::vector<int> sorted = faces;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    for (const core::Group &g : m_study.setup.groups) {
        std::vector<int> own = g.faces;
        std::sort(own.begin(), own.end());
        if (own == sorted && g.solids.empty())
            return g.name;
    }
    QString name = facesText(sorted);
    name[0] = name[0].toUpper();
    for (int n = 2; m_study.setup.group(name); ++n)
        name = QString("%1 (%2)").arg(facesText(sorted)).arg(n).replace(0, 1, facesText(sorted)[0].toUpper());
    return name;
}

std::vector<int> MainWindow::solidsOf(const std::vector<int> &faces) const
{
    std::set<int> all;
    for (int f : faces)
        for (int v : mesh::solidsOfFace(m_mesh, f))
            all.insert(v);
    return {all.begin(), all.end()};
}

QString MainWindow::groupForSolids(const std::vector<int> &solids) const
{
    for (const core::Group &g : m_study.setup.groups)
        if (g.faces.empty() && std::set<int>(g.solids.begin(), g.solids.end()) == std::set<int>(solids.begin(), solids.end()))
            return g.name;
    const QString words = solidsText(solids);
    const QString plain = words.left(1).toUpper() + words.mid(1);
    QString name = plain;
    for (int n = 2; m_study.setup.group(name); ++n)
        name = QString("%1 (%2)").arg(plain).arg(n);
    return name;
}

bool MainWindow::isFlow() const
{
    return !m_study.setup.steps.empty() && m_study.setup.steps.front().kind == "flow";
}

bool MainWindow::isElectric() const
{
    return core::isElectric(m_study.setup);
}

// Faces open to the air, in an acoustic resonance (study spec 4.18): there is
// nothing to give but which.
void MainWindow::showOpeningForm(const QString &key, const QJsonObject &entry)
{
    if (!key.isEmpty()) {
        const core::Group *g = m_study.setup.group(entry["group"].toString());
        lightFaces(g ? g->faces : std::vector<int>{});
    }
    auto *note = new QLabel(tr("Open to the air: the sound pressure is 0 there. Every other face is a rigid wall. A real opening "
                               "rings a little lower than this: the air just outside it moves along."), m_properties);
    note->setWordWrap(true);
    m_propertyForm->addRow(note);
    auto *button = new QPushButton(key.isEmpty() ? tr("Open") : tr("Close (delete)"), m_properties);
    button->setObjectName(key.isEmpty() ? QStringLiteral("applyOpening") : QStringLiteral("removeOpening"));
    m_propertyForm->addRow(button);
    connect(button, &QPushButton::clicked, this, [this, key] {
        if (key.isEmpty())
            applyCondition([](const QString &group, QString *) { return QJsonObject{{"group", group}}; }, key);
        else
            removeCondition(key);
    });
}

// Which way ceramic is poled (study spec 4.20): straight out of the face picked, or
// into it (David, 2026-12-27); the solid is the one seen that the face is of.
void MainWindow::showPoling(const QString &key, const QJsonObject &entry)
{
    auto *buttons = new QWidget(m_properties);
    auto *row = new WrapLayout(buttons);
    auto button = [&](const QString &text, const char *name) {
        auto *b = new QPushButton(text, buttons);
        b->setObjectName(QLatin1String(name));
        row->addWidget(b);
        return b;
    };
    if (key.isEmpty()) {
        std::vector<int> ceramic;
        for (int v : solidsOf(m_picked))
            if (!m_hidden.count(v) && isCeramic(v))
                ceramic.push_back(v);
        if (ceramic.empty()) {
            delete buttons;
            return;  // of a metal's face there is no poling to say
        }
        connect(button(tr("Out of this face"), "poleOut"), &QPushButton::clicked, this, [this] { pole(false); });
        connect(button(tr("Into it"), "poleInto"), &QPushButton::clicked, this, [this] { pole(true); });
        buttons->setToolTip(tr("Which way %1 is poled: square to the face picked, by the arrow drawn through it").arg(solidsText(ceramic)));
        m_propertyForm->addRow(tr("Poled"), buttons);
        return;
    }
    std::vector<int> faces;
    if (const core::Group *g = m_study.setup.group(entry["group"].toString()))
        for (int v : g->solids)
            for (int f : mesh::facesOfSolid(m_mesh, v))
                faces.push_back(f);
    lightFaces(faces);
    connect(button(tr("The other way"), "poleReverse"), &QPushButton::clicked, this, [this, key, entry] {
        QJsonObject along = entry["along"].toObject(), turned{{"group", entry["group"]}};
        for (const QString &k : along.keys())
            along[k] = along[k].toDouble() == 0 ? 0 : -along[k].toDouble();
        turned["along"] = along;
        if (auto d = core::parseDirection(entry["direction"].toString())) {
            d->reversed = !d->reversed;
            turned["direction"] = core::directionText(*d);
        }
        QString error;
        if (core::replaceItem(m_study.folder, key, turned, &error).isEmpty()) {
            say(tr("Cannot apply: %1").arg(error), Tone::Problem);
            return;
        }
        openStudy(m_study.folder);
        selectKey(key);
    });
    connect(button(tr("Delete"), "removePoling"), &QPushButton::clicked, this, [this, key] { removeCondition(key); });
    m_propertyForm->addRow(buttons);
    auto *note = new QLabel(tr("To pole it another way, click the face it is to point out of."), m_properties);
    note->setWordWrap(true);
    m_propertyForm->addRow(note);
}

// The group whose material has values by direction and that has a solid seen behind these faces.
QString MainWindow::groupTurned(const std::vector<int> &faces) const
{
    for (int v : solidsOf(faces))
        for (const auto &[group, material] : m_study.setup.assign) {
            const core::Group *g = m_study.setup.group(group);
            const core::Material *m = m_study.setup.material(material);
            if (g && m && !m_hidden.count(v) && std::count(g->solids.begin(), g->solids.end(), v)
                && core::byDirection(*m, m_study.folder, m_study.setup.units))
                return group;
        }
    return {};
}

void MainWindow::orient(const QString &group, const std::optional<core::Orientation> &turned)
{
    QString error;
    if (!(turned ? core::orient(m_study.folder, group, *turned, &error) : core::removeOrientation(m_study.folder, group, &error))) {
        say(tr("Cannot turn it so: %1").arg(error), Tone::Problem);
        return;
    }
    say(tr("%1 in %2: %3").arg(m_study.setup.assign.at(group), group, turned ? core::orientationWords(*turned) : tr("its X, Y and Z as the model's")), Tone::Done);
    reopenAt("group:" + group);
}

// As SolidWorks takes a plane or an axis and Abaqus a face's normal: a flat face gives the way
// out of it, a round one its axis.
void MainWindow::showAxesOfFace()
{
    const QString group = groupTurned(m_picked);
    if (group.isEmpty())
        return;
    const QString material = m_study.setup.assign.at(group);
    const auto lies = m_study.setup.orientations.find(group);
    const std::optional<core::Orientation> now = lies == m_study.setup.orientations.end() ? std::nullopt : std::optional(lies->second);
    vtkPolyData *seen = m_hidden.empty() ? m_outside : m_surface;
    auto *buttons = new QWidget(m_properties);
    auto *row = new WrapLayout(buttons);
    auto button = [&](const QString &text, const char *name, const QString &tip, const core::Orientation &turned) {
        auto *b = new QPushButton(text, buttons);
        b->setObjectName(QLatin1String(name));
        b->setToolTip(tip);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, group, turned] { orient(group, turned); });
    };
    if (auto n = mesh::outwardNormal(seen, m_picked, nullptr)) {
        for (double &x : *n)
            x = std::abs(x) < 1e-9 ? 0 : x;
        button(tr("X out of this face"), "xOut", tr("The own X of %1 points square out of this face, in %2").arg(material, group), core::turnedX(now, *n));
        button(tr("Y out of this face"), "yOut", tr("The own Y of %1 points square out of this face, in %2").arg(material, group), core::turnedY(now, *n));
    } else if (const auto round = mesh::roundAxis(seen, m_picked, nullptr)) {
        button(tr("About this face's axis"), "aboutAxis", tr("The own X of %1 along the axis of this face in %2, its Y straight out from it, as in a wound tube").arg(material, group),
               core::Orientation{round->along, {0, 1, 0}, round->at});
    } else {
        delete buttons;
        return;
    }
    m_propertyForm->addRow(tr("Turn %1").arg(material), buttons);
}

// A file of values place by place, for one part: looked at, chosen from in its Properties, copied into the study.
void MainWindow::readMapped(const QString &group, const QString &path)
{
    if (m_mappedWatch.isRunning()) {
        say(tr("A file is being read; wait for it"), Tone::Warning);
        return;
    }
    say(tr("Reading %1...").arg(QFileInfo(path).fileName()));
    m_mappedWatch.setFuture(QtConcurrent::run([folder = m_study.folder, group, path] {
        MappedSeen seen{folder, group, path, {}, {}, false, {}};
        seen.file = core::lookAtMapped(path, &seen.error);
        return seen;
    }));
}

void MainWindow::useMapped(const core::Mapped &chosen)
{
    if (m_mappedWatch.isRunning())
        return;
    say(tr("Copying %1 into the study...").arg(QFileInfo(m_mappedSeen.path).fileName()));
    m_mappedWatch.setFuture(QtConcurrent::run([seen = m_mappedSeen, chosen]() mutable {
        seen.chosen = chosen;
        seen.kept = core::keepMapped(seen.folder, seen.path, &seen.chosen.file, &seen.error);
        return seen;
    }));
}

void MainWindow::onMappedRead()
{
    const MappedSeen seen = m_mappedWatch.result();
    if (seen.folder != m_study.folder)
        return;  // another study was opened meanwhile
    if (!seen.error.isEmpty()) {
        say(tr("Cannot take the file: %1").arg(seen.error), Tone::Problem);
        return;
    }
    if (!m_study.setup.group(seen.group)) {
        say(tr("Cannot take the file: there is no %1 now").arg(seen.group), Tone::Problem);
        return;
    }
    const QString key = "group:" + seen.group;
    if (!seen.kept) {
        m_mappedSeen = seen;
        say(tr("%1: say what its lengths are in and what to take from it, in Properties").arg(QFileInfo(seen.path).fileName()));
        if (selectedKey() == key)
            showProperties(m_tree->currentItem());
        else
            selectKey(key);
        if (auto *form = m_properties->findChild<MappedForm *>())
            QTimer::singleShot(0, form, [this, form] {
                for (QWidget *up = m_properties; up; up = up->parentWidget())
                    if (auto *area = qobject_cast<QScrollArea *>(up)) {
                        area->ensureWidgetVisible(form);
                        break;
                    }
            });
        return;
    }
    QString error;
    if (!core::giveMapped(m_study.folder, seen.group, seen.chosen, &error)) {
        say(tr("Cannot use the file: %1").arg(error), Tone::Problem);
        return;
    }
    m_mappedSeen = {};
    say(tr("%1 takes values place by place from %2").arg(seen.group, seen.chosen.file), Tone::Done);
    if (const QStringList by = core::materialGroupsOf(m_study.setup, seen.group); !by.contains(seen.group))
        say(by.isEmpty() ? tr("%1 has no material yet; it needs one of its own before a solve").arg(seen.group)
                         : tr("%1's solids take their material by %2: give the values to that instead, or they cannot be solved").arg(seen.group, by.join(tr(" and "))),
            Tone::Warning);
    reopenAt(key);
}

// In a part's Properties: how its material is turned, where that has values by direction; and the values it takes
// place by place, where it takes any. Nothing for a part without them.
void MainWindow::showPart(const QString &group)
{
    const auto given = m_study.setup.assign.find(group);
    const core::Material *m = given == m_study.setup.assign.end() ? nullptr : m_study.setup.material(given->second);
    const QString length = m_study.setup.units == core::Units::MetreNewtonSecond ? "m" : "mm";
    if (m && core::byDirection(*m, m_study.folder, m_study.setup.units)) {
        const auto turned = m_study.setup.orientations.find(group);
        const bool said = turned != m_study.setup.orientations.end();
        auto *how = new QLabel(said ? core::orientationWords(turned->second) : tr("its X, Y and Z as the model's"), m_properties);
        how->setObjectName("turned:" + group);
        how->setWordWrap(true);
        m_propertyForm->addRow(m->name, how);
        auto *form = new OrientationForm(said ? std::optional(turned->second) : std::nullopt, length, m_properties);
        m_propertyForm->addRow(form);
        connect(form, &OrientationForm::applyClicked, this, [this, form, group] {
            QString problem;
            std::optional<core::Orientation> typed;
            if (!form->orientation(&typed, &problem)) {
                say(tr("Cannot turn it so: %1").arg(problem), Tone::Problem);
                return;
            }
            orient(group, typed);
        });
    }
    if (m_mappedSeen.group == group && m_mappedSeen.folder == m_study.folder) {
        double b[6] = {0, 0, 0, 0, 0, 0};
        if (m_outside)
            m_outside->GetBounds(b);
        auto *form = new MappedForm(m_mappedSeen.file, {b[1] - b[0], b[3] - b[2], b[5] - b[4]}, length, m_properties);
        auto *title = new QLabel(tr("From %1:").arg(QFileInfo(m_mappedSeen.path).fileName()), m_properties);
        title->setWordWrap(true);
        m_propertyForm->addRow(title);
        m_propertyForm->addRow(form);
        connect(form, &MappedForm::cancelClicked, this, [this] {
            m_mappedSeen = {};
            QTimer::singleShot(0, this, [this] { showProperties(m_tree->currentItem()); });  // the form goes with it
        });
        connect(form, &MappedForm::applyClicked, this, [this, form] {
            QString problem;
            if (const auto chosen = form->chosen(&problem))
                useMapped(*chosen);
            else
                say(tr("Cannot use the file: %1").arg(problem), Tone::Problem);
        });
        return;
    }
    if (const auto has = m_study.setup.mapped.find(group); has != m_study.setup.mapped.end()) {
        const core::Mapped &from = has->second;
        QStringList gives;
        if (!from.density.isEmpty())
            gives << tr("density");
        if (!from.x.isEmpty())
            gives << tr("the material's X");
        if (!from.y.isEmpty())
            gives << tr("the material's Y");
        auto *words = new QLabel(tr("%1: %2").arg(from.file, gives.join(", ")), m_properties);
        words->setObjectName("mapped:" + group);
        words->setWordWrap(true);
        m_propertyForm->addRow(tr("Place by place"), words);
        auto *see = new QPushButton(tr("Show its values"), m_properties);
        see->setObjectName("showMapped:" + group);
        see->setToolTip(tr("On the part in the view, before a solve: what each element takes from the file"));
        see->setCheckable(true);
        see->setChecked(m_lookGroup == group);
        m_propertyForm->addRow(QString(), see);
        connect(see, &QPushButton::toggled, this, [this, group](bool on) {
            if (on)
                lookAtValues(group);
            else
                endLook();
            QTimer::singleShot(0, this, [this] { showProperties(m_tree->currentItem()); });  // the button goes with it
        });
        if (m_look && m_lookGroup == group)
            showLookChoices();
        auto *out = new QPushButton(tr("Take it out"), m_properties);
        out->setObjectName("removeMapped:" + group);
        m_propertyForm->addRow(QString(), out);
        connect(out, &QPushButton::clicked, this, [this, group] {
            QString error;
            if (!core::removeMapped(m_study.folder, group, &error)) {
                say(tr("Cannot: %1").arg(error), Tone::Problem);
                return;
            }
            say(tr("%1 is the same throughout again; the file stays in the study's inputs").arg(group), Tone::Done);
            reopenAt("group:" + group);
        });
    }
}

void MainWindow::lookAtValues(const QString &group)
{
    if (m_mesh.points.empty()) {
        say(tr("There is no mesh yet to show the values on"), Tone::Warning);
        return;
    }
    if (m_lookWatch.isRunning()) {
        say(tr("Values are being read; wait for them"), Tone::Warning);
        return;
    }
    m_lookGroup = group;
    m_lookKey.clear();
    m_lookCut = {};
    say(tr("Reading what each element of %1 takes from %2...").arg(group, m_study.setup.mapped.at(group).file));
    m_lookWatch.setFuture(QtConcurrent::run([mesh = m_mesh, setup = m_study.setup, group, folder = m_study.folder, opening = m_opening] {
        return Looked{opening, std::make_shared<const MappedLook>(lookAtPart(mesh, setup, group, folder))};
    }));
}

void MainWindow::onLooked()
{
    const Looked done = m_lookWatch.result();
    if (done.opening != m_opening || done.look->group != m_lookGroup)
        return;  // left meanwhile
    if (!done.look->error.isEmpty() || done.look->shown.empty()) {
        say(tr("Cannot show the values: %1").arg(done.look->error), Tone::Problem);
        endLook();
    } else {
        m_look = done.look;
        m_lookKey = m_look->shown.front().key;
        say(tr("%1 shown with what each element takes, as a solve will read it").arg(m_lookGroup), Tone::Done);
        for (const QString &note : m_look->notes)
            say(note, Tone::Warning);
        m_layouts->setCurrentIndex(0);
        drawLook();
    }
    showProperties(m_tree->currentItem());
}

// Cut and colored on a worker, one at a time; the last asked for is the last drawn.
void MainWindow::drawLook()
{
    if (!m_look)
        return;
    m_lookAgain = m_lookDrawWatch.isRunning();
    if (!m_lookAgain)
        m_lookDrawWatch.setFuture(QtConcurrent::run([look = m_look, key = m_lookKey, cut = m_lookCut] { return LookDrawn{look, mappedFrame(*look, key, cut)}; }));
}

void MainWindow::onLookDrawn()
{
    const LookDrawn done = m_lookDrawWatch.result();
    if (m_lookAgain)
        drawLook();
    if (!m_look || done.look != m_look || !done.frame.surface)
        return;
    const MappedWords words = mappedWords(*m_look, m_study.setup, done.frame);
    m_lookView.draw(done.frame, words.title, legendLabels(done.frame.range.first, done.frame.range.second), words.caption);
    showLayer(m_layouts->currentIndex());
}

void MainWindow::endLook()
{
    const bool drawn = !m_lookView.empty();
    m_lookGroup.clear();
    m_look = nullptr;
    m_lookAgain = false;
    m_lookView.clear();
    if (drawn)
        showLayer(m_layouts->currentIndex());
}

// Which of its values, and where the part is cut to see inside.
void MainWindow::showLookChoices()
{
    auto *what = new QComboBox(m_properties);
    what->setObjectName(QStringLiteral("lookKey"));
    for (const MappedLook::Shown &s : m_look->shown)
        what->addItem(s.ways.empty() ? core::valueLabel(s.key) : tr("The material's %1").arg(s.key), s.key);
    what->setCurrentIndex(what->findData(m_lookKey));
    m_propertyForm->addRow(tr("Shown"), what);
    auto *across = new QComboBox(m_properties);
    across->setObjectName(QStringLiteral("lookCut"));
    across->addItems({tr("Not cut"), tr("Across x"), tr("Across y"), tr("Across z")});
    across->setCurrentIndex(m_lookCut.shown ? m_lookCut.axis + 1 : 0);
    m_propertyForm->addRow(tr("Inside"), across);
    auto *where = new QSlider(Qt::Horizontal, m_properties);
    where->setObjectName(QStringLiteral("lookCutAt"));
    where->setRange(0, 100);
    where->setValue(int(std::lround(100 * m_lookCut.fraction)));
    where->setEnabled(m_lookCut.shown);
    m_propertyForm->addRow(QString(), where);
    connect(what, &QComboBox::currentIndexChanged, this, [this, what] {
        m_lookKey = what->currentData().toString();
        drawLook();
    });
    connect(across, &QComboBox::currentIndexChanged, this, [this, where](int at) {
        m_lookCut.shown = at > 0;
        m_lookCut.axis = std::max(0, at - 1);
        where->setEnabled(at > 0);
        drawLook();
    });
    connect(where, &QSlider::valueChanged, this, [this](int at) {
        m_lookCut.fraction = at / 100.0;
        drawLook();
    });
}

bool MainWindow::isCeramic(int solid) const
{
    for (const auto &[group, material] : m_study.setup.assign)
        if (const core::Group *g = m_study.setup.group(group); g && std::count(g->solids.begin(), g->solids.end(), solid))
            if (const core::Material *m = m_study.setup.material(material); m && !m->ceramic.isEmpty())
                return true;
    return false;
}

void MainWindow::pole(bool into)
{
    QString problem;
    std::vector<int> ceramic;
    for (int v : solidsOf(m_picked))
        if (!m_hidden.count(v) && isCeramic(v))
            ceramic.push_back(v);
    auto n = mesh::outwardNormal(m_outside, m_picked, &problem);
    if (!n && !m_hidden.empty())
        n = mesh::outwardNormal(m_surface, m_picked, &problem);
    if (!n) {
        say(tr("Cannot pole it: %1").arg(problem), Tone::Problem);
        return;
    }
    for (double &x : *n)
        x = std::abs(x) < 1e-12 ? 0 : into ? -x : x;
    core::Direction d;
    d.from = core::Direction::From::Normal;
    d.number = m_picked.front();
    d.reversed = into;
    const QString now = core::poleSolids(m_study.folder, groupForSolids(ceramic), ceramic, *n, core::directionText(d), &problem);
    if (now.isEmpty()) {
        say(tr("Cannot pole it: %1").arg(problem), Tone::Problem);
        return;
    }
    openStudy(m_study.folder);
    if (selectKey(now))
        say(tr("%1 in study.json: %2").arg(tr("Added"), itemWords(m_tree->currentItem())), Tone::Done);
}

void MainWindow::showPotentialForm(const QString &key, const QJsonObject &entry)
{
    if (!key.isEmpty()) {
        const core::Group *g = m_study.setup.group(entry["group"].toString());
        lightFaces(g ? g->faces : std::vector<int>{});
    }
    auto *form = new PotentialForm(!key.isEmpty(), entry,
                                   core::isPiezo(m_study.setup) ? (m_study.setup.steps.front().kind == core::kPiezoResonance ? PotentialForm::Of::RingingElectrode : PotentialForm::Of::Electrode)
                                   : core::takesCurrent(m_study.setup.steps.front()) ? PotentialForm::Of::Current
                                                                                    : PotentialForm::Of::Field,
                                   m_properties);
    m_propertyForm->addRow(form);
    connect(form, &PotentialForm::applyClicked, this, [this, form, key] {
        applyCondition([form](const QString &group, QString *problem) { return form->entry(group, problem); }, key);
    });
    connect(form, &PotentialForm::removeClicked, this, [this, key] { removeCondition(key); });
}

void MainWindow::showFlowForm(const QString &key, const QJsonObject &entry)
{
    if (!key.isEmpty()) {
        const core::Group *g = m_study.setup.group(entry["group"].toString());
        lightFaces(g ? g->faces : std::vector<int>{});
    }
    FlowForm::Start start;
    const bool metres = m_study.setup.units == core::Units::MetreNewtonSecond;
    start.length = metres ? "m" : "mm";
    start.stress = metres ? "Pa" : "MPa";
    start.editing = !key.isEmpty();
    if (key.startsWith("inlet:"))
        start.kind = FlowForm::Inlet, start.byPressure = entry.contains("total pressure"),
        start.developed = entry["profile"] == "fully developed",
        start.value = entry[start.byPressure ? "total pressure" : "speed"].toDouble(), start.was = entry;
    else if (key.startsWith("outlet:"))
        start.kind = FlowForm::Outlet, start.value = entry["pressure"].toDouble();
    else if (key.startsWith("symmetry:"))
        start.kind = FlowForm::Symmetry;
    start.turbulent = !m_study.setup.steps.front().turbulence.isEmpty();
    start.overTime = m_study.setup.steps.front().overTime.has_value();
    start.intensity = entry["turbulence intensity"].toDouble(start.intensity);
    auto *form = new FlowForm(start, m_properties);
    m_propertyForm->addRow(form);
    connect(form, &FlowForm::applyClicked, this, [this, form, key] {
        applyCondition([form](const QString &group, QString *problem) { return form->entry(group, problem); }, key);
    });
    connect(form, &FlowForm::refused, this, [this](const QString &why) { say(tr("Cannot paste: %1").arg(why), Tone::Problem); });
    connect(form, &FlowForm::removeClicked, this, [this, key] { removeCondition(key); });
}

void MainWindow::treeMenu(const QPoint &at)
{
    QTreeWidgetItem *item = m_tree->itemAt(at);
    if (!item)
        return;
    m_tree->setCurrentItem(item);
    const QString kind = item->data(0, Qt::UserRole + 1).toString();
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("treeMenu"));
    // What belongs to it, by the menus' own actions; one that cannot be done now is gray.
    const std::map<QString, std::vector<QAction *>> own{
        {"geometry", {m_replaceGeometry}},   {"mesh", {m_checkMesh, m_refine, m_giveFilm}},
        {"materials", {m_addMaterial}},      {"material", {m_giveDirections, m_giveLimits, m_giveSwelling, m_saveCard}},
        {"groups", {m_addFreecadGroups}},    {"group", {m_giveMapped}},    {"contacts", {m_addContact}},
        {"steps", {m_addStep}},              {"step", {m_askMaterialAxes, m_askLayers, m_addStep}},
        {"jobs", {m_runAction}},             {"job", {m_runAction, m_stopAction}},
        {"run", {m_runAgain}},               {"results", {m_savePicture, m_saveFilm, m_openParaView, m_compareTest}}};
    if (const auto of = own.find(kind); of != own.end())
        for (QAction *a : of->second)
            if (a->isVisible())
                menu.addAction(a);
    if (m_deleteItem->isEnabled()) {
        menu.addSeparator();
        if (m_renameItem->isEnabled())
            menu.addAction(m_renameItem);
        menu.addAction(m_deleteItem);
    }
    if (!menu.isEmpty())
        menu.exec(m_tree->viewport()->mapToGlobal(at));
}

void MainWindow::renameShown()
{
    QTreeWidgetItem *item = m_tree->currentItem();
    if (!item || !m_renameItem->isEnabled())
        return;
    m_renaming = nullptr;
    item->setFlags(item->flags() | Qt::ItemIsEditable);
    m_renaming = item;
    m_tree->editItem(item, 0);
}

void MainWindow::renamed(const QString &key, const QString &from, const QString &to)
{
    const QString sort = key.section(':', 0, 0);
    QString error;
    if (to.trimmed() == from)
        openStudy(m_study.folder);  // spaces typed round it, gone again
    else if (sort == "group"      ? core::renameGroup(m_study.folder, from, to, &error)
             : sort == "material" ? core::renameMaterial(m_study.folder, from, to, &error)
                                  : core::renameStep(m_study.folder, key.mid(5).toInt(), to, &error)) {
        openStudy(m_study.folder);
        say(tr("%1 renamed %2, wherever the study uses it").arg(from, to.trimmed()), Tone::Done);
    } else {
        openStudy(m_study.folder);  // its name as it was
        say(tr("Cannot rename %1: %2").arg(from, error), Tone::Problem);
        selectKey(key);
        return;
    }
    selectKey(sort == "step" ? key : sort + ":" + to.trimmed());
}

void MainWindow::deleteShown()
{
    if (!m_deleteItem->isEnabled() || !m_tree->currentItem())
        return;
    const QString key = selectedKey(), sort = key.section(':', 0, 0), name = key.section(':', 1);
    const QString title = m_tree->currentItem()->text(0);
    QString error, note;
    bool gone = false;
    if (sort == "group") {
        gone = core::deleteGroup(m_study.folder, name, &error);
    } else if (sort == "material") {
        QStringList from;
        gone = core::deleteMaterial(m_study.folder, name, &error, &from);
        if (!from.isEmpty())
            note = tr("; %1 has no material now").arg(from.join(", "));
    } else if (sort == "step") {
        gone = core::deleteStep(m_study.folder, name.toInt(), &error);
        note = tr(", with what was set in it");
    } else if (sort == "contact") {
        gone = core::removeContact(m_study.folder, name.toInt(), &error);
    } else if (sort == "compare") {
        gone = core::removeComparison(m_study.folder, name, &error);
    } else {
        gone = core::removeItem(m_study.folder, key, &error);
    }
    if (!gone) {
        say(tr("Cannot delete %1: %2").arg(title, error), Tone::Problem);
        return;
    }
    openStudy(m_study.folder);
    say(tr("Deleted: %1%2. Undo brings it back").arg(title, note), Tone::Done);
}

void MainWindow::saveGraph(Graph *graph)
{
    const QString svg = tr("SVG drawing (*.svg)"), pdf = tr("PDF page (*.pdf)"), png = tr("PNG picture (*.png)");
    QString kind = svg;
    QString path = QFileDialog::getSaveFileName(this, tr("Save the graph as"),
                                                QDir(m_study.folder).filePath(QDir(m_study.folder).dirName() + "-graph.svg"),
                                                QStringList{svg, pdf, png}.join(";;"), &kind);
    if (path.isEmpty())
        return;
    if (!QStringList{"svg", "pdf", "png"}.contains(QFileInfo(path).suffix().toLower()))
        path += kind == pdf ? ".pdf" : kind == png ? ".png" : ".svg";
    if (QString error; graph->save(path, &error))
        say(tr("Graph saved: %1").arg(QDir::toNativeSeparators(path)), Tone::Done);
    else
        say(tr("The graph was not saved: %1").arg(error), Tone::Problem);
}

void MainWindow::saveShownCard()
{
    const QString name = selectedKey().section(':', 1);
    const core::SavedCard saved =
        core::saveMaterialCard(m_study.setup, m_study.folder, name, core::userMaterialFolder().path);
    if (!saved.error.isEmpty()) {
        say(tr("Cannot save %1 to your cards: %2").arg(name, saved.error), Tone::Problem);
        return;
    }
    say(saved.already ? tr("%1 is among your cards already: %2").arg(name, saved.path)
                      : tr("%1 saved to your cards, for Add Material in any study: %2").arg(name, saved.path),
        Tone::Done);
    if (!saved.left.isEmpty())
        say(tr("Not in the card, which has no place for it: %1. It stays in this study").arg(saved.left.join(", ")), Tone::Warning);
}

void MainWindow::newStudyFrom(const QString &geometry)
{
    const QString folder =
        QFileDialog::getExistingDirectory(this, tr("An empty folder for the study"), QFileInfo(geometry).absolutePath());
    if (!folder.isEmpty())
        newStudy(geometry, folder);
}

namespace {

// What a drag holds that the window opens: a study's folder, or a part's geometry; else empty.
QString openable(const QMimeData *data)
{
    if (data->urls().size() != 1 || !data->urls().front().isLocalFile())
        return {};
    const QFileInfo file(data->urls().front().toLocalFile());
    if (file.isDir())
        return QFileInfo::exists(QDir(file.filePath()).filePath("study.json")) ? file.absoluteFilePath() : QString();
    if (file.fileName() == "study.json")
        return file.absolutePath();
    return QStringList{"step", "stp", "brep", "brp"}.contains(file.suffix().toLower()) ? file.absoluteFilePath() : QString();
}

} // namespace

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (!openable(event->mimeData()).isEmpty())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QString what = openable(event->mimeData());
    if (what.isEmpty())
        return;
    event->acceptProposedAction();
    // Once the other program's drag is over: a dialog in it would hold that program.
    QTimer::singleShot(0, this, [this, what] {
        if (QFileInfo(what).isDir())
            openStudy(what);
        else
            newStudyFrom(what);
    });
}

void MainWindow::removeCondition(const QString &key)
{
    const QString title = m_tree->currentItem() ? m_tree->currentItem()->text(0) : key;
    QString error;
    if (!core::removeItem(m_study.folder, key, &error)) {
        say(tr("Cannot delete: %1").arg(error), Tone::Problem);
        return;
    }
    say(tr("Deleted from study.json: %1").arg(title), Tone::Done);
    openStudy(m_study.folder);
}

void MainWindow::applyCondition(const std::function<QJsonObject(const QString &, QString *)> &entryOn, const QString &key)
{
    QString group;
    if (key.isEmpty()) {
        auto *name = m_properties->findChild<QLineEdit *>(QStringLiteral("groupName"));
        group = name && !name->text().trimmed().isEmpty() ? name->text().trimmed() : groupFor(m_picked);
    } else
        group = core::itemEntry(m_study.setupJson, key)["group"].toString();
    QString error, made;
    const QJsonObject entry = entryOn(group, &error);
    if (entry.isEmpty()) {
        say(tr("Cannot apply: %1").arg(error), Tone::Problem);
        return;
    }
    if (key.isEmpty() && !m_study.setup.group(group)) {
        if (!core::addFaceGroup(m_study.folder, group, m_picked, &error, signaturesOf(m_picked))) {
            say(tr("Cannot make the group: %1").arg(error), Tone::Problem);
            return;
        }
        made = group;
    } else if (key.isEmpty() && groupFor(m_picked) != group) {
        say(tr("Cannot apply: there is a group named %1 already, of other faces").arg(group), Tone::Problem);
        return;
    }
    const QString now = key.isEmpty() ? core::addItem(m_study.folder, "step:0", entry, &error)
                                      : core::replaceItem(m_study.folder, key, entry, &error);
    if (now.isEmpty()) {
        if (!made.isEmpty())
            core::deleteGroup(m_study.folder, made, nullptr);  // as it was
        say(tr("Cannot apply: %1").arg(error), Tone::Problem);
        return;
    }
    openStudy(m_study.folder);
    if (selectKey(now))
        say(tr("%1 in study.json: %2")
                .arg(key.isEmpty() ? tr("Added") : tr("Applied"), itemWords(m_tree->currentItem())),
            Tone::Done);
}

void MainWindow::showLoadForm(const QString &key, const QJsonObject &entry, const QString &placed, const core::LoadChoice *so)
{
    if (isFlow()) {
        showFlowForm(key, entry);
        return;
    }
    if (core::isAcoustic(m_study.setup)) {
        showOpeningForm(key, entry);
        return;
    }
    if (isElectric()) {
        showPotentialForm(key, entry);
        return;
    }
    const bool piezo = core::isPiezo(m_study.setup), rings = piezo && m_study.setup.steps.front().kind == core::kPiezoResonance;
    if (piezo && key.isEmpty() && placed.isEmpty() && !so) {
        showPoling({}, {});
        showPotentialForm({}, {});
    }
    if (!piezo && key.isEmpty() && placed.isEmpty() && !so)
        showAxesOfFace();
    // The faces it acts on: the picked ones, or its group's.
    std::vector<int> faces = m_picked;
    if (!key.isEmpty()) {
        const core::Group *g = m_study.setup.group(entry["group"].toString());
        faces = g ? g->faces : std::vector<int>{};
        // A heat source is in solids: lit by the faces around them.
        if (entry.contains("heat source"))
            for (int v = 1; mesh::solidSignature(m_mesh, v); ++v)
                if (!g || std::count(g->solids.begin(), g->solids.end(), v))
                    for (int f : mesh::facesOfSolid(m_mesh, v))
                        faces.push_back(f);
        lightFaces(faces);
    }
    std::sort(faces.begin(), faces.end());
    LoadForm::Context context;
    if (const std::vector<int> solids = solidsOf(faces); !solids.empty())
        context.solids = solidsText(solids);
    const bool metres = m_study.setup.units == core::Units::MetreNewtonSecond;
    context.length = metres ? "m" : "mm";
    context.stress = metres ? "Pa" : "MPa";
    context.piezo = piezo;
    for (const core::AnalysisStep &st : m_study.setup.steps)
        if (!rings)  // it takes no load
            context.steps << st.name;
    // Where it is, or where a new one goes: the step chosen in the Steps
    // dock, else the first.
    QString place = QString("step:%1").arg(std::max(0, m_steps ? m_steps->currentColumn() : 0));
    if (!placed.isEmpty())
        place = placed;
    else if (key.startsWith("support:"))
        place = key.count(':') == 1 ? QString("supports") : "step:" + key.section(':', 1, 1);
    else if (key.startsWith("load:"))
        place = "step:" + key.section(':', 1, 1);
    if (!m_study.setup.steps.empty()) {
        const core::AnalysisStep &into = m_study.setup.steps.at(std::min(size_t(std::max(0, place.section(':', 1, 1).toInt())), m_study.setup.steps.size() - 1));
        context.heat = core::isHeat(into);
        context.mechanical = into.kind != "heat";
        context.shaken = core::ofModes(into) || into.kind == core::kImpact;  // the same loads, by tables over time
        context.lags = into.kind == core::kFrequencyResponse;
        context.shares = into.kind == core::kResponseOverTime || into.kind == core::kImpact;
        if (const auto &r = into.response)
            context.range = {r->from, r->to};
        context.overTime = into.overTime.has_value();
        for (const core::Load &l : into.loads)
            if (!l.cavity.isEmpty() && !context.cavities.contains(l.cavity))
                context.cavities << l.cavity;
    }
    context.power = metres ? "W" : "mW";
    context.firstFace = faces.empty() ? 0 : faces.front();
    // On the mesh there is when it is asked: a form opened while meshing outlives that.
    context.normal = [this, faces](QString *problem) -> std::optional<core::Vec3> {
        if (!m_surface || faces.empty()) {
            if (problem)
                *problem = faces.empty() ? QString("no faces") : QString("the mesh is not made yet");
            return std::nullopt;
        }
        // A face between two solids has a normal out of the one shown.
        auto n = mesh::outwardNormal(m_outside, faces, problem);
        if (!n && !m_hidden.empty())
            n = mesh::outwardNormal(m_surface, faces, problem);
        if (!n)
            return std::nullopt;
        return core::Vec3{(*n)[0], (*n)[1], (*n)[2]};
    };
    context.edge = [this](int edge, QString *problem) -> std::optional<core::Vec3> {
        const auto d = mesh::edgeDirection(m_mesh, edge, problem);
        if (!d)
            return std::nullopt;
        return core::Vec3{(*d)[0], (*d)[1], (*d)[2]};
    };
    context.editing = !key.isEmpty();
    context.placed = !placed.isEmpty();
    auto *form = new LoadForm(context, so ? *so : core::choiceOf(entry, key.startsWith("support:")), place, m_properties);
    m_propertyForm->addRow(form);
    // A load that shakes the part has other fields than one it stands under: the form
    // is made again for the step chosen, with what was given.
    connect(form, &LoadForm::placeChosen, this, [this, form, key, was = context.shaken](const QString &at) {
        const bool now = at.startsWith("step:") && core::ofModes(m_study.setup.steps.at(size_t(at.section(':', 1, 1).toInt())));
        if (now == was || !at.startsWith("step:"))
            return;
        const core::LoadChoice given = core::carried(form->choice(), now);
        m_propertyForm->removeRow(form);
        showLoadForm(key, {}, at, &given);
    }, Qt::QueuedConnection);
    connect(form, &LoadForm::applyClicked, this, [this, form, key] { applyLoad(form, key); });
    connect(form, &LoadForm::refused, this, [this](const QString &why) { say(tr("Cannot paste: %1").arg(why), Tone::Problem); });
    connect(form, &LoadForm::edgeWanted, this, [this, form] { startEdgePick(form); });
    connect(form, &LoadForm::removeClicked, this, [this, key] { removeShownItem(key); });
}

void MainWindow::removeShownItem(const QString &key)
{
    const QString title = m_tree->currentItem() ? m_tree->currentItem()->text(0) : key;
    QString error;
    if (!core::removeItem(m_study.folder, key, &error)) {
        say(tr("Cannot delete: %1").arg(error), Tone::Problem);
        return;
    }
    say(tr("Deleted from study.json: %1").arg(title), Tone::Done);
    openStudy(m_study.folder);
}

// What gravity's and a spin's form ask, done.
template<class Form> void MainWindow::wireBodyLoad(Form *form, const QString &key)
{
    connect(form, &Form::refused, this, [this](const QString &why) { say(tr("Cannot apply: %1").arg(why), Tone::Problem); });
    connect(form, &Form::applied, this, [this, key](const QJsonObject &now) {
        QString error;
        const QString at = core::replaceItem(m_study.folder, key, now, &error);
        if (at.isEmpty()) {
            say(tr("Cannot apply: %1").arg(error), Tone::Problem);
            return;
        }
        openStudy(m_study.folder);
        if (selectKey(at))
            say(tr("Applied in study.json: %1").arg(itemWords(m_tree->currentItem())), Tone::Done);
    });
    connect(form, &Form::removeClicked, this, [this, key] { removeShownItem(key); });
}

void MainWindow::showGravityForm(const QString &key, const QJsonObject &entry)
{
    const core::AnalysisStep &step = m_study.setup.steps.at(size_t(key.section(':', 1, 1).toInt()));
    auto *form = new GravityForm(entry, m_study.setup.units == core::Units::MetreNewtonSecond ? "m/s2" : "mm/s2", core::ofModes(step),
                                 step.kind == core::kResponseOverTime || step.kind == core::kImpact,
                                 step.response ? std::optional(std::array{step.response->from, step.response->to}) : std::nullopt, m_properties);
    m_propertyForm->addRow(form);
    wireBodyLoad(form, key);
}

void MainWindow::applyLoad(LoadForm *form, const QString &key)
{
    const QString problem = form->problem();
    if (!problem.isEmpty()) {
        say(tr("Cannot apply: %1").arg(problem), Tone::Problem);
        return;
    }
    core::LoadChoice choice = form->choice();
    // Heat made inside: in the solids the picked faces are of.
    const bool inSolids = choice.kind == core::LoadChoice::Kind::HeatSource;
    const std::vector<int> solids = inSolids ? solidsOf(m_picked) : std::vector<int>{};
    QString error, made;
    if (key.isEmpty()) {
        // New, on the picked faces: their group, made first if need be.
        auto *name = m_properties->findChild<QLineEdit *>(QStringLiteral("groupName"));
        choice.group = name && !name->text().trimmed().isEmpty() ? name->text().trimmed()
                       : inSolids                                ? groupForSolids(solids)
                                                                 : groupFor(m_picked);
    }
    const QJsonObject entry = core::entryOf(choice, &error);
    if (entry.isEmpty()) {
        say(tr("Cannot apply: %1").arg(error), Tone::Problem);
        return;
    }
    if (key.isEmpty() && !m_study.setup.group(choice.group)) {
        if (inSolids ? !core::addGroup(m_study.folder, core::Group{choice.group, {}, solids, {}}, &error)
                     : !core::addFaceGroup(m_study.folder, choice.group, m_picked, &error, signaturesOf(m_picked))) {
            say(tr("Cannot make the group: %1").arg(error), Tone::Problem);
            return;
        }
        made = choice.group;
    } else if (key.isEmpty() && (inSolids ? groupForSolids(solids) : groupFor(m_picked)) != choice.group) {
        say((inSolids ? tr("Cannot apply: there is a group named %1 already, not of %2 alone")
                            .arg(choice.group, solidsText(solids))
                      : tr("Cannot apply: there is a group named %1 already, of other faces").arg(choice.group)),
            Tone::Problem);
        return;
    }
    const QString now = key.isEmpty() ? core::addItem(m_study.folder, form->place(), entry, &error)
                                      : core::replaceItem(m_study.folder, key, entry, &error);
    if (now.isEmpty()) {
        if (!made.isEmpty())
            core::deleteGroup(m_study.folder, made, nullptr);  // as it was
        say(tr("Cannot apply: %1").arg(error), Tone::Problem);
        return;
    }
    openStudy(m_study.folder);
    if (selectKey(now))
        say(tr("%1 in study.json: %2")
                .arg(key.isEmpty() ? tr("Added") : tr("Applied"), itemWords(m_tree->currentItem())),
            Tone::Done);
}

void MainWindow::fillSteps()
{
    const core::StepTable t = core::stepTable(m_study);
    m_steps->clear();
    m_steps->setColumnCount(int(t.steps.size()));
    m_steps->setRowCount(int(t.rows.size()));
    m_steps->setHorizontalHeaderLabels(t.steps);
    for (int r = 0; r < int(t.rows.size()); ++r) {
        m_steps->setVerticalHeaderItem(r, new QTableWidgetItem(t.rows[r].title));
        for (int c = 0; c < int(t.rows[r].cells.size()); ++c) {
            const core::StepCell &cell = t.rows[r].cells[c];
            if (cell.text.isEmpty())
                continue;
            auto *item = new QTableWidgetItem(cell.kept ? tr("%1 (kept)").arg(cell.text) : cell.text);
            item->setData(Qt::UserRole, cell.key);
            if (cell.kept) {
                // Kept from an earlier step: said, and quieter than a value set here.
                item->setForeground(toneColour(Tone::Detail));
                QFont italic = item->font();
                italic.setItalic(true);
                item->setFont(italic);
                item->setToolTip(tr("Set in an earlier step and kept in this one"));
            }
            m_steps->setItem(r, c, item);
        }
    }
}

void MainWindow::showDeck(const QString &path, int run)
{
    // The toolkit's own input deck, as it wrote it: read-only, whole.
    QFile f(path);
    auto *dock = findChild<QDockWidget *>(QStringLiteral("deckDock"));
    if (!f.open(QIODevice::ReadOnly)) {
        m_deck->setPlainText(tr("Cannot read %1").arg(path));
        return;
    }
    m_deck->setPlainText(QString::fromUtf8(f.readAll()));
    if (dock) {
        dock->setWindowTitle(tr("Deck (run %1)").arg(run));
        dock->setToolTip(QDir::cleanPath(path));
    }
}

void MainWindow::showGroupEditing(const QString &group)
{
    GroupForm::Context c;
    c.folder = m_study.folder;
    c.group = group;
    const core::Group *g = m_study.setup.group(group);
    if (g) {
        c.faces = g->faces;
        c.solids = g->solids;
    }
    // A finer mesh, where the mesh step can make one (GridForge's, Gmsh's).
    const std::vector<const core::StudyStep *> meshes = m_study.stepsOf("mesh");
    if (g && !g->faces.empty() && !meshes.empty() && (meshes.front()->by == "gridforge" || meshes.front()->by == "gmsh")) {
        c.finerShown = true;
        c.unit = m_study.setup.units == core::Units::MillimetreNewtonSecond ? "mm" : "m";
        const QJsonValue now = meshes.front()->parameters["refine"].toObject()[group];
        c.finer = now.isDouble() ? now.toDouble() : 0;
    }
    if (g) {
        c.changed = mesh::faceChange(*g, m_mesh, m_study.setup.units);
        if (!c.changed.isEmpty()) {
            const mesh::FaceFollowing following = mesh::followFaces(*g, m_mesh);
            c.moved = following.moved;
            c.lostAny = !following.lost.empty();
            c.signatures = signaturesOf(g->faces);
        }
    }
    auto *form = new GroupForm(c, m_properties);
    m_propertyForm->addRow(form);
    connectEdits(form);
}

void MainWindow::reopenAt(const QString &key)
{
    openStudy(m_study.folder);
    selectKey(key);
}

bool MainWindow::selectKey(const QString &key)
{
    if (key.isEmpty())
        return false;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == key) {
            m_tree->setCurrentItem(*it);
            return true;
        }
    return false;
}

std::map<int, core::FaceSignature> MainWindow::signaturesOf(const std::vector<int> &faces) const
{
    std::map<int, core::FaceSignature> out;
    for (int f : faces)
        if (const auto s = mesh::faceSignature(m_mesh, f))
            out[f] = *s;
    return out;
}

void MainWindow::checkGroups()
{
    m_changedGroup.clear();
    if (m_mesh.points.empty())
        return;
    for (const core::Group &g : m_study.setup.groups) {
        const QString changed = mesh::faceChange(g, m_mesh, m_study.setup.units);
        if (changed.isEmpty())
            continue;
        if (m_changedGroup.isEmpty())
            m_changedGroup = g.name;
        // Every face changed found again, the same face numbered anew: said
        // so, not "keep them as they are now", which would put the group on
        // whatever face has its old number.
        if (const mesh::FaceFollowing f = mesh::followFaces(g, m_mesh); !f.moved.empty() && f.lost.empty()) {
            QStringList moves;
            for (const auto &[from, to] : f.moved)
                moves << tr("face %1 is face %2 now").arg(from).arg(to);
            say(tr("Group %1: the same faces, numbered anew on this geometry (%2): follow them in the group's "
                   "Properties")
                    .arg(g.name, moves.join(", ")),
                Tone::Warning);
        } else {
            say(changed, Tone::Problem);
        }
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == "group:" + g.name) {
                (*it)->setText(1, tr("%1; its faces changed").arg((*it)->text(1)));
                (*it)->setForeground(1, toneColour(Tone::Problem));
                (*it)->setToolTip(1, changed);
            }
    }
    updateActions();
}

bool MainWindow::replaceGeometry(const QString &geometry)
{
    QString error;
    if (!core::replaceGeometry(m_study.folder, geometry, &error)) {
        say(tr("Cannot replace the geometry: %1").arg(error), Tone::Problem);
        return false;
    }
    say(tr("Geometry replaced by %1, the old file kept; meshing it, and checking each group's faces on it")
            .arg(QFileInfo(geometry).fileName()),
        Tone::Done);
    return openStudy(m_study.folder);
}

// The size gf-study suggests, read in a process of its own: a damaged file
// can end or hang the program that reads it (fixtures/damaged). After two
// seconds a dialog says what is read, with Cancel. 0, with *error, if none.
double MainWindow::suggestedSize(const QString &geometry, QString *error)
{
    const QString file = QFileInfo(geometry).fileName();
    QProgressDialog reading(tr("Reading %1").arg(file), tr("Cancel"), 0, 0, this);
    reading.setObjectName(QStringLiteral("readingGeometry"));
    reading.setWindowTitle(tr("New Study"));
    reading.setWindowModality(Qt::WindowModal);
    reading.setMinimumDuration(2000);
    reading.setAutoClose(false);
    QProcess p;
    QEventLoop loop;
    bool cancelled = false;
    connect(&p, &QProcess::finished, &loop, &QEventLoop::quit);
    connect(&p, &QProcess::errorOccurred, &loop, [&](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            loop.quit();
    });
    connect(&reading, &QProgressDialog::canceled, &p, [&] {
        cancelled = true;
        p.kill();
    });
    core::endsWithThisProcess(p);
    const QString program = studyProgram();
    p.start(program, {"size", geometry});
    reading.setValue(0);
    if (p.state() != QProcess::NotRunning)
        loop.exec();
    if (p.error() == QProcess::FailedToStart) {
        *error = tr("%1 could not be started").arg(program);
        return 0;
    }
    if (cancelled) {
        *error = tr("reading %1 was cancelled").arg(file);
        return 0;
    }
    if (p.exitStatus() != QProcess::NormalExit) {
        *error = tr("%1 is damaged: reading it ended the reader").arg(file);
        return 0;
    }
    if (p.exitCode() != 0) {
        *error = core::meshEnd(p.exitStatus(), p.exitCode(), p.readAllStandardError(), false, file).message;
        return 0;
    }
    // Its last line: OpenCASCADE writes its own messages before it.
    return p.readAllStandardOutput().trimmed().split('\n').last().toDouble();
}

bool MainWindow::newStudy(const QString &geometry, const QString &folder)
{
    QString error;
    const double size = suggestedSize(geometry, &error);
    if (size <= 0 || !core::createStudy(folder, geometry, size, &error)) {
        say(tr("Cannot make the study: %1").arg(error), Tone::Problem);
        return false;
    }
    say(tr("Study made in %1 for %2, its largest element %3 (a 25th of the part's size; change it in the Mesh "
           "step's Properties)")
            .arg(folder, QFileInfo(geometry).fileName())
            .arg(size),
        Tone::Done);
    return openStudy(folder);
}

bool MainWindow::newStudyFromExample(const core::Example &example, const QString &into)
{
    QString error;
    const QString study = core::copyExample(example, into, &error);
    if (study.isEmpty()) {
        say(tr("Cannot copy the example: %1").arg(error), Tone::Problem);
        return false;
    }
    say(tr("The example is in %1; its README.md there tells what it shows and what to expect")
            .arg(QDir::toNativeSeparators(example.study.isEmpty() ? study : QFileInfo(study).path())),
        Tone::Done);
    return openStudy(study);
}

QString MainWindow::freecadGroupsFile() const
{
    for (const core::StudyStep *i : m_study.stepsOf("input")) {
        const QFileInfo part(QDir(m_study.folder).filePath(i->file));
        const QString path = part.dir().filePath(part.completeBaseName() + ".groups.json");
        if (QFile::exists(path))
            return path;
    }
    return {};
}

int MainWindow::freecadGroupsMissing() const
{
    QFile f(freecadGroupsFile());
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    int missing = 0;
    const QJsonObject groups = QJsonDocument::fromJson(f.readAll()).object()["groups"].toObject();
    for (auto it = groups.begin(); it != groups.end(); ++it)
        missing += m_study.setup.group(it.key()) ? 0 : 1;
    return missing;
}

void MainWindow::offerFreecadGroups()
{
    const QString path = freecadGroupsFile();
    if (path.isEmpty() || m_mesh.points.empty())
        return;
    const int missing = freecadGroupsMissing();
    if (missing > 0)
        say(tr("%1 beside the geometry holds %2 not in the study: Study, Add Groups From FreeCAD")
                .arg(QFileInfo(path).fileName(), missing == 1 ? tr("1 group") : tr("%1 groups").arg(missing)));
}

void MainWindow::addFreecadGroups()
{
    const QString path = freecadGroupsFile();
    const std::vector<const core::StudyStep *> inputs = m_study.stepsOf("input");
    if (path.isEmpty() || inputs.empty() || m_mesh.points.empty())
        return;
    const mesh::GroupsFile found =
        mesh::readGroupsFile(path, QFileInfo(inputs.front()->file).fileName(), m_mesh, m_study.setup.units);
    const QString file = QFileInfo(path).fileName();
    if (!found.error.isEmpty()) {
        say(tr("%1: %2").arg(file, found.error), Tone::Problem);
        return;
    }
    for (const QString &problem : found.problems)
        say(problem, Tone::Problem);
    int added = 0;
    for (const core::Group &g : found.groups) {
        if (m_study.setup.group(g.name)) {
            say(tr("a group named %1 is in the study already; left as it is").arg(g.name), Tone::Warning);
            continue;
        }
        QString error;
        if (core::addGroup(m_study.folder, g, &error))
            ++added;
        else
            say(tr("Cannot add group %1: %2").arg(g.name, error), Tone::Problem);
    }
    if (added > 0) {
        say(tr("%1 from %2 added").arg(added == 1 ? tr("1 group") : tr("%1 groups").arg(added), file), Tone::Done);
        openStudy(m_study.folder);
    }
}

void MainWindow::showCompareForm(const QString &id)
{
    endEdgePick();
    while (m_propertyForm->count() > 0) {
        QLayoutItem *row = m_propertyForm->takeAt(0);
        delete row->widget();
        delete row;
    }
    // A comparison kept in the study (kind "compare"), or a new one
    // (gui/CompareForm).
    CompareForm::Context c;
    c.folder = m_study.folder;
    for (const core::Group &g : m_study.setup.groups)
        if (!g.faces.empty())
            c.faceGroups << g.name;
    auto held = [&](const std::vector<core::Support> &supports) {
        for (const core::Support &s : supports)
            if (s.symmetry && !c.symmetryGroups.contains(s.group))
                c.symmetryGroups << s.group;
    };
    held(m_study.setup.supports);
    for (const core::AnalysisStep &step : m_study.setup.steps)
        held(step.supports);
    if (const core::StudyStep *kept = id.isEmpty() ? nullptr : m_study.step(id)) {
        c.id = id;
        if (kept->inputs.count("measured"))
            if (const core::StudyStep *test = m_study.step(kept->inputs.at("measured").value(0).section('.', 0, 0)))
                c.file = test->file;
        c.forceOn = kept->parameters["forceOn"].toString();
        auto pointText = [&](int k) {
            const QJsonArray p = kept->parameters["gauge"].toArray()[k].toArray();
            return QString("%1, %2, %3").arg(p[0].toDouble()).arg(p[1].toDouble()).arg(p[2].toDouble());
        };
        if (kept->parameters.contains("seenOn")) {
            c.seen = kept->parameters;  // a camera's field: no extensometer
        } else {
            c.gaugeFrom = pointText(0);
            c.gaugeTo = pointText(1);
        }
        c.modelShare = kept->parameters["modelShare"].toInt(1);
    }
    auto *form = new CompareForm(c, m_properties);
    m_propertyForm->addRow(form);
    connect(form, &CompareForm::problem, this, [this](const QString &m) { say(m, Tone::Problem); });
    connect(form, &CompareForm::landmarkClickWanted, this, [this, form](const QString &name) { startLandmarkPick(form, name); });
    connect(form, &CompareForm::edited, this, [this](const QString &m, const QString &key) {
        say(m, Tone::Done);
        reopenAt(key);
        if (!key.startsWith("compare:"))
            return;  // taken out
        // Kept or changed: run on the results there are, and shown.
        if (m_results->timeCount() > 0)
            runComparisons(m_results->path(), key.mid(QStringLiteral("compare:").size()));
        // A curve is plotted; a camera's field is for ParaView, and what came
        // of it is said in Messages.
        const core::StudyStep *made = m_study.step(key.mid(QStringLiteral("compare:").size()));
        const bool field = made && made->parameters.contains("seenOn");
        if (auto *d = findChild<QDockWidget *>(field ? "messagesDock" : "compareDock")) {
            d->show();
            d->raise();
        }
    });
}

// The material window (gui/MaterialWindow) opened over the study: the
// built-in cards and the user's, in the study's units, marked with what
// the study needs. The chosen card (a copy: the window's list goes with
// it), or none; *blank when "Blank material" closed it.
// The material libraries: GridForge's own, then the user's.
std::vector<core::LibraryFolder> MainWindow::materialLibraries() const
{
    std::vector<core::LibraryFolder> out =
        core::shippedMaterialFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_MATERIALS);
    out.push_back(core::userMaterialFolder());
    return out;
}

std::optional<core::LibraryCard> MainWindow::chooseMaterialCard(bool offerBlank, bool *blank)
{
    MaterialWindow::Context context;
    context.libraries = materialLibraries();
    context.userLibrary = core::userMaterialFolder().path;
    context.units = m_study.setup.units;
    context.needed = core::neededValues(m_study.setup);
    context.favorites = m_materialFavorites;
    context.recent = m_materialRecent;
    context.offerBlank = offerBlank;
    context.ceramics = offerBlank && core::isPiezo(m_study.setup);
    MaterialWindow window(context, this);
    window.setObjectName(QStringLiteral("materialWindow"));
    const int answer = window.exec();
    m_materialFavorites = window.favorites();  // kept, OK or not
    if (blank)
        *blank = answer == QDialog::Accepted && window.blank();
    if (answer != QDialog::Accepted || !window.chosen())
        return std::nullopt;
    m_materialRecent = window.recent();
    return *window.chosen();
}

// Study, Add Material: the material window (docs/material-window.md);
// the chosen card becomes a material named after it, or "Blank
// material" opens the form for typed values.
void MainWindow::addMaterialFromWindow()
{
    bool blank = false;
    const std::optional<core::LibraryCard> chosen = chooseMaterialCard(true, &blank);
    if (blank) {
        showMaterialForm();
        return;
    }
    if (!chosen)
        return;
    const QString name = core::freeMaterialName(m_study.setup, chosen->card.name);
    QString error;
    if (MaterialWindow::isCeramic(*chosen) ? !core::addCeramic(m_study.folder, name, chosen->card.name, &error)
                                           : !core::addMaterial(m_study.folder, name, {}, chosen->path, &error, core::cardKey(*chosen),
                                                                core::parentCards(materialLibraries(), chosen->path))) {
        say(tr("Cannot add the material: %1").arg(error), Tone::Problem);
        return;
    }
    placeNewMaterial(name);
}

// A material just added: the first goes on every solid (COMSOL's rule,
// docs/material-window.md answer 2), on the group that holds them all or
// a new group, Part; a later one waits to be given a group in Properties.
// Then the material is shown in Properties.
void MainWindow::placeNewMaterial(const QString &material)
{
    QString error;
    if (!m_study.setup.assign.empty()) {
        say(tr("Material %1 added: give it a group of solids in Properties").arg(material), Tone::Done);
        reopenAt("material:" + material);
        return;
    }
    if (m_mesh.points.empty() && m_meshPending) {
        // How many solids there are is known when it is meshed: taken for
        // one, a part of two had the first alone (review 2026-12-26).
        m_placeWhenMeshed = material;
        say(tr("Material %1 added; it goes on every solid when the part is meshed").arg(material), Tone::Done);
        reopenAt("material:" + material);
        return;
    }
    int solids = 0;
    while (mesh::solidSignature(m_mesh, solids + 1))
        ++solids;
    QString group = core::groupOfEverySolid(m_study.setup, std::max(1, solids));
    if (group.isEmpty()) {
        group = QStringLiteral("Part");
        std::vector<int> every;
        for (int k = 1; k <= std::max(1, solids); ++k)  // no mesh yet: a part of one solid
            every.push_back(k);
        if (!core::addGroup(m_study.folder, core::Group{group, {}, every, {}}, &error)) {
            say(tr("Cannot make the group of every solid: %1").arg(error), Tone::Problem);
            reopenAt("material:" + material);
            return;
        }
    }
    QString note;
    if (!core::giveMaterial(m_study.folder, group, material, &note, &error)) {
        say(tr("Cannot give %1 the material: %2").arg(group, error), Tone::Problem);
        reopenAt("material:" + material);
        return;
    }
    say(tr("Material %1 added, on every solid (group %2)").arg(material, group), Tone::Done);
    reopenAt("material:" + material);
}

// A material's row in Properties (docs/material-window.md, step 4), below
// its values: the card in full, never cut short, and Change card...; the
// groups it is on, and a group to give it; for each value typed over the
// card's, a button back to the card's.
void MainWindow::showMaterialEditing(const QString &material)
{
    const core::Material *m = m_study.setup.material(material);
    if (!m)
        return;
    const QString key = m_editKey;
    // Values against temperature, where there are temperatures.
    if (m->hyperfoam.empty()) {
        QStringList keys;
        for (const QString &one : core::valuesByTemperature())
            if (m->byTemperature.count(one)
                || (!m_study.setup.steps.empty() && core::isHeat(m_study.setup.steps.front())
                    && core::neededValues(m_study.setup).contains(one)))
                keys << one;
        if (!keys.isEmpty()) {
            core::Material known = *m;  // with what its card gives, for a table to start from
            for (const core::EditableField &f : core::editableFields(m_study, key))
                if (!f.value && f.inherited)
                    known.values[f.name] = *f.inherited;
            auto *form = new ValueTableForm(m_study.folder, known, keys, m_study.setup.units, false, m_properties);
            m_propertyForm->addRow(form);
            connectEdits(form);
        }
    }
    if (m->hyperfoam.empty()) {
        auto *path = new QLabel(m->card.isEmpty() ? tr("none: values in the study")
                                                  : QDir(m_study.folder).filePath(m->card),
                                m_properties);
        path->setObjectName(QStringLiteral("materialCardPath"));
        path->setWordWrap(true);
        path->setMinimumWidth(60);  // not as wide as its longest word
        path->setToolTip(path->text());
        path->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_propertyForm->addRow(tr("Card"), path);
        auto *change = new QPushButton(m->card.isEmpty() ? tr("Choose a card...") : tr("Change card..."),
                                       m_properties);
        change->setObjectName(QStringLiteral("changeCard"));
        change->setToolTip(tr("Another card in place of this one; values typed over the old card are dropped"));
        auto *cardRow = new QWidget(m_properties);
        auto *cardLayout = new WrapLayout(cardRow);
        cardLayout->addWidget(change);
        if (core::canBeCard(*m)) {
            auto *save = new QPushButton(tr("Save to my cards"), cardRow);
            save->setObjectName(QStringLiteral("saveCardButton"));
            save->setToolTip(m_saveCard->toolTip());
            connect(save, &QPushButton::clicked, this, &MainWindow::saveShownCard);
            cardLayout->addWidget(save);
        }
        m_propertyForm->addRow(QString(), cardRow);
        // The link to the library's card it was chosen from (step 5): the
        // study's copy against it, as ANSYS and COMSOL say.
        QString libraryPath;
        const core::CardLink link = core::cardLink(*m, m_study.folder, materialLibraries(), &libraryPath);
        if (link != core::CardLink::None) {
            QString text;
            Tone tone = Tone::Detail;
            if (link == core::CardLink::Matches) {
                text = tr("matches the library's card: %1").arg(libraryPath);
            } else if (link == core::CardLink::Differs) {
                text = tr("differs from the library's card (one of them changed since it was chosen): %1")
                           .arg(libraryPath);
                tone = Tone::Warning;
            } else {
                text = tr("the library's card is not on this computer: %1").arg(m->library);
                tone = Tone::Warning;
            }
            auto *state = new QLabel(text, m_properties);
            state->setObjectName(QStringLiteral("materialCardLink"));
            state->setWordWrap(true);
            state->setTextInteractionFlags(Qt::TextSelectableByMouse);
            QPalette p = state->palette();
            p.setColor(QPalette::WindowText, toneColour(tone));
            state->setPalette(p);
            m_propertyForm->addRow(tr("Library"), state);
            auto *linkRow = new QWidget(m_properties);
            auto *linkLayout = new QHBoxLayout(linkRow);
            linkLayout->setContentsMargins(0, 0, 0, 0);
            if (link == core::CardLink::Differs) {
                auto *update = new QPushButton(tr("Update from the library"), linkRow);
                update->setObjectName(QStringLiteral("updateCard"));
                update->setToolTip(tr("The library's card in place of the study's copy, which stays in inputs/; "
                                      "typed values kept"));
                linkLayout->addWidget(update);
                connect(update, &QPushButton::clicked, this, [this, material, libraryPath] {
                    QString kept, error;
                    if (!core::updateMaterialCard(m_study.folder, material, libraryPath, &kept, &error,
                                                  core::parentCards(materialLibraries(), libraryPath))) {
                        say(tr("Cannot update the card: %1").arg(error), Tone::Problem);
                        return;
                    }
                    say(tr("%1 now from the library's card, kept as %2; the old copy stays").arg(material, kept),
                        Tone::Done);
                    reopenAt("material:" + material);
                });
            }
            auto *unlink = new QPushButton(tr("Unlink"), linkRow);
            unlink->setObjectName(QStringLiteral("unlinkCard"));
            unlink->setToolTip(tr("Keep the study's copy of the card and stop comparing it with the library's"));
            linkLayout->addWidget(unlink);
            linkLayout->addStretch(1);
            m_propertyForm->addRow(QString(), linkRow);
            connect(unlink, &QPushButton::clicked, this, [this, material] {
                QString error;
                if (!core::unlinkMaterial(m_study.folder, material, &error)) {
                    say(tr("Cannot unlink the card: %1").arg(error), Tone::Problem);
                    return;
                }
                say(tr("%1 unlinked from its library card; its copy in the study stays").arg(material), Tone::Done);
                reopenAt("material:" + material);
            });
        }
        connect(change, &QPushButton::clicked, this, [this, material] {
            const std::optional<core::LibraryCard> chosen = chooseMaterialCard(false, nullptr);
            if (!chosen)
                return;
            QStringList dropped;
            QString error;
            if (!core::setMaterialCard(m_study.folder, material, chosen->path, &dropped, &error,
                                       core::cardKey(*chosen), core::parentCards(materialLibraries(), chosen->path))) {
                say(tr("Cannot change the card: %1").arg(error), Tone::Problem);
                return;
            }
            QString said = tr("%1 now from %2").arg(material, QFileInfo(chosen->path).fileName());
            if (dropped.size() == 1)
                said += tr("; dropped the value typed over the old card: %1").arg(dropped.first());
            else if (dropped.size() > 1)
                said += tr("; dropped the values typed over the old card: %1").arg(dropped.join(", "));
            say(said, Tone::Done);
            reopenAt("material:" + material);
        });
    }
    // Where it is used; every solid has one material, so giving it a group
    // takes that group's solids from the material they had.
    QStringList usedBy;
    for (const auto &[group, given] : m_study.setup.assign)
        if (given == material)
            usedBy << group;
    auto *used = new QLabel(usedBy.isEmpty() ? tr("no solid yet") : usedBy.join(", "), m_properties);
    used->setObjectName(QStringLiteral("materialUsedBy"));
    used->setWordWrap(true);
    m_propertyForm->addRow(tr("Used by"), used);
    auto *giveRow = new QWidget(m_properties);
    auto *giveLayout = new QHBoxLayout(giveRow);
    giveLayout->setContentsMargins(0, 0, 0, 0);
    auto *giveTo = new QComboBox(giveRow);
    giveTo->setObjectName(QStringLiteral("materialGiveTo"));
    for (const core::Group &g : m_study.setup.groups)
        if (!g.solids.empty() && !usedBy.contains(g.name))
            giveTo->addItem(g.name);
    // And each solid by itself, where the part has several.
    if (mesh::solidSignature(m_mesh, 2))
        for (int k = 1; mesh::solidSignature(m_mesh, k); ++k)
            if (const QString name = groupForSolids({k}); !m_study.setup.group(name))
                giveTo->addItem(name, k);
    auto *give = new QPushButton(tr("Give it"), giveRow);
    give->setObjectName(QStringLiteral("materialGive"));
    give->setEnabled(giveTo->count() > 0);
    giveLayout->addWidget(giveTo, 1);
    giveLayout->addWidget(give);
    m_propertyForm->addRow(tr("Group of solids"), giveRow);
    connect(give, &QPushButton::clicked, this, [this, material, giveTo] {
        const QString group = giveTo->currentText();
        QString note, error;
        if (const int solid = giveTo->currentData().toInt();
            solid > 0 && !core::addGroup(m_study.folder, core::Group{group, {}, {solid}, {}}, &error)) {
            say(tr("Cannot make the group: %1").arg(error), Tone::Problem);
            return;
        }
        if (!core::giveMaterial(m_study.folder, group, material, &note, &error)) {
            say(tr("Cannot give %1 the material: %2").arg(group, error), Tone::Problem);
            return;
        }
        say(note.isEmpty() ? tr("%1 given to %2").arg(material, group)
                           : tr("%1 given to %2, %3").arg(material, group, note),
            Tone::Done);
        reopenAt("material:" + material);
    });
    // Its limits, where it has some or they were just asked for.
    if (!m->limits.empty() || m_limitsFor == material) {
        auto *form = new LimitsForm(m_study.folder, *m, m_study.setup.units, m_properties);
        m_propertyForm->addRow(form);
        connectEdits(form);
    }
    if (m->swelling || m->neoHookean || m_swellingFor == material) {
        const auto solves = m_study.stepsOf("solve");
        auto *form = new SwellingForm(m_study.folder, *m, !solves.empty() && solves.front()->by == "febio", m_properties);
        m_propertyForm->addRow(form);
        connectEdits(form);
    }
    // Against density, where a file gives a part made of it one, or a table is there already.
    const bool dense = std::any_of(m_study.setup.mapped.begin(), m_study.setup.mapped.end(), [&](const auto &p) {
        const auto given = m_study.setup.assign.find(p.first);
        return !p.second.density.isEmpty() && given != m_study.setup.assign.end() && given->second == material;
    });
    if (dense || !m->byDensity.empty()) {
        auto *form = new ValueTableForm(m_study.folder, *m,
                                        core::byDirection(*m, m_study.folder, m_study.setup.units) ? core::valuesByDirection() : QStringList{"YoungsModulus", "PoissonRatio"},
                                        m_study.setup.units, true, m_properties);
        m_propertyForm->addRow(form);
        connectEdits(form);
    }
    if (m->hyperfoam.empty() && !core::byDirection(*m, m_study.folder, m_study.setup.units))
        showPlasticCurve(material);
    // Back to the card's value, for each value typed over one the card gives.
    if (m->card.isEmpty() || m->values.empty())
        return;
    const core::MaterialCard card =
        core::readMaterialCard(QDir(m_study.folder).filePath(m->card), m_study.setup.units);
    for (const auto &[name, typed] : m->values) {
        const auto it = card.values.find(name);
        if (it == card.values.end())
            continue;
        const QString unit = core::valueUnit(name, m_study.setup.units);
        auto *back = new QPushButton(tr("Use the card's %1 (%2%3)")
                                         .arg(core::valueLabel(name), QString::number(it->second.value, 'g', 6),
                                              unit.isEmpty() ? QString() : " " + unit),
                                     m_properties);
        back->setObjectName("useCard:" + name);
        back->setToolTip(
            tr("%1 is typed over the card's; this removes the typed value").arg(QString::number(typed, 'g', 6)));
        m_propertyForm->addRow(QString(), back);
        connect(back, &QPushButton::clicked, this, [this, key, name] {
            QString error;
            if (!core::editStudy(m_study.folder, key, {{name, std::nullopt}}, &error)) {
                say(tr("Cannot apply: %1").arg(error), Tone::Problem);
                return;
            }
            say(tr("Applied to study.json: %1 from the card again").arg(core::valueLabel(name)));
            reopenAt(key);
        });
    }
}

namespace {

// The stress unit of the study's units: MPa for mm-N-s, Pa for m-N-s
QString stressUnit(core::Units units) { return units == core::Units::MetreNewtonSecond ? "Pa" : "MPa"; }

} // namespace

// The plastic curve's rows in Properties, as every program surveyed shows
// one (docs/material-window.md): a table of yield stress and plastic
// strain on the material, typed or pasted into or read from a file, its
// plot beside it and its check said as it is edited; Apply keeps it in
// the study (core::setMaterialPlastic), where it is a *PLASTIC block.
void MainWindow::showPlasticCurve(const QString &material)
{
    const core::Material *m = m_study.setup.material(material);
    if (!m)
        return;
    m_plasticMaterial = material;
    m_plasticNotes.clear();
    m_plasticRead = m_plasticTyped = false;
    std::vector<core::PlasticPoint> points;
    QString fault;
    if (!m->plastic.isEmpty()) {
        QFile file(QDir(m_study.folder).filePath(m->plastic));
        QString why;
        std::optional<core::PlasticCurve> curve;
        if (file.open(QIODevice::ReadOnly | QIODevice::Text))
            curve = core::readPlasticText(QString::fromUtf8(file.readAll()), &why);
        else
            why = "cannot be read";
        if (curve) {
            points = curve->points;
            m_plasticNotes = curve->notes;
        } else {
            fault = tr("%1: %2").arg(m->plastic, why);
        }
    }
    const QString unit = stressUnit(m_study.setup.units);

    m_plasticSource = new QLabel(m_properties);
    m_plasticSource->setObjectName(QStringLiteral("plasticSource"));
    m_plasticSource->setWordWrap(true);
    m_plasticSource->setMinimumWidth(60);  // not as wide as its longest word, a file's name
    m_plasticSource->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_propertyForm->addRow(tr("Plastic curve"), m_plasticSource);

    m_plasticTable = new PlasticTable(m_properties);
    m_plasticTable->setObjectName(QStringLiteral("plasticTable"));
    m_plasticTable->setUnits(m_study.setup.units);
    m_plasticTable->setHorizontalHeaderLabels({tr("Yield stress (%1)").arg(unit), tr("Plastic strain")});
    m_plasticTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_plasticTable->verticalHeader()->setDefaultSectionSize(m_plasticTable->fontMetrics().height() + 6);
    m_plasticTable->setMinimumHeight(8 * (m_plasticTable->fontMetrics().height() + 6));
    m_plasticTable->setToolTip(tr("True yield stress against true plastic strain, the first row at yield (plastic "
                                  "strain 0); rows can be pasted (Ctrl+V) from a sheet or a text file"));
    m_plasticTable->setRowCount(int(points.size()));
    for (size_t i = 0; i < points.size(); ++i) {
        m_plasticTable->setItem(int(i), 0, new QTableWidgetItem(core::plasticNumber(points[i].stress)));
        m_plasticTable->setItem(int(i), 1, new QTableWidgetItem(core::plasticNumber(points[i].strain)));
    }
    m_propertyForm->addRow(m_plasticTable);

    m_plasticPlot = new PlasticPlot(m_properties);
    connect(m_plasticPlot, &Graph::saveAsked, this, &MainWindow::saveGraph);
    m_plasticPlot->setObjectName(QStringLiteral("plasticPlot"));
    m_propertyForm->addRow(m_plasticPlot);

    m_plasticCheck = new QLabel(m_properties);
    m_plasticCheck->setObjectName(QStringLiteral("plasticCheck"));
    m_plasticCheck->setWordWrap(true);
    m_propertyForm->addRow(QString(), m_plasticCheck);

    auto *rowButtons = new QWidget(m_properties);
    auto *rowLayout = new WrapLayout(rowButtons);  // in one line they pushed the form past the panel's edge
    auto *read = new QPushButton(tr("Read from file..."), rowButtons);
    read->setObjectName(QStringLiteral("plasticRead"));
    read->setToolTip(tr("Rows from MatterSense's plastic curve (a *PLASTIC block) or a text file of two columns, stress "
                        "and plastic strain, separated by commas, semicolons, tabs or spaces"));
    auto *addRow = new QPushButton(tr("Add row"), rowButtons);
    addRow->setObjectName(QStringLiteral("plasticAddRow"));
    auto *removeRow = new QPushButton(tr("Remove row"), rowButtons);
    removeRow->setObjectName(QStringLiteral("plasticRemoveRow"));
    rowLayout->addWidget(read);
    rowLayout->addWidget(addRow);
    rowLayout->addWidget(removeRow);
    m_propertyForm->addRow(QString(), rowButtons);

    auto *applyRow = new QWidget(m_properties);
    auto *applyLayout = new QHBoxLayout(applyRow);
    applyLayout->setContentsMargins(0, 0, 0, 0);
    m_plasticApply = new QPushButton(tr("Apply curve"), applyRow);
    m_plasticApply->setObjectName(QStringLiteral("plasticApply"));
    m_plasticApply->setToolTip(tr("Keep these rows as the material's plastic curve, in the study's inputs/; a curve "
                                  "it had before stays there"));
    applyLayout->addWidget(m_plasticApply);
    if (!m->plastic.isEmpty()) {
        auto *remove = new QPushButton(tr("Take it off"), applyRow);
        remove->setObjectName(QStringLiteral("plasticRemove"));
        remove->setToolTip(tr("The material elastic again; the curve's file stays in the study"));
        applyLayout->addWidget(remove);
        connect(remove, &QPushButton::clicked, this, [this, material] {
            QString error;
            if (!core::removeMaterialPlastic(m_study.folder, material, &error)) {
                say(tr("Cannot take the plastic curve off: %1").arg(error), Tone::Problem);
                return;
            }
            say(tr("%1 is elastic again; its plastic curve's file stays in the study").arg(material), Tone::Done);
            reopenAt("material:" + material);
        });
    }
    applyLayout->addStretch(1);
    m_propertyForm->addRow(QString(), applyRow);

    connect(m_plasticTable, &QTableWidget::itemChanged, this, [this] {
        m_plasticTyped = true;
        plasticRowsChanged();
    });
    connect(m_plasticTable, &PlasticTable::pasteRefused, this,
            [this](const QString &why) { say(tr("Cannot paste those rows: %1").arg(why), Tone::Problem); });
    connect(addRow, &QPushButton::clicked, this, [this] {
        m_plasticTable->setRowCount(m_plasticTable->rowCount() + 1);
        m_plasticTyped = true;
        plasticRowsChanged();
    });
    connect(removeRow, &QPushButton::clicked, this, [this] {
        const int row = m_plasticTable->currentRow() < 0 ? m_plasticTable->rowCount() - 1 : m_plasticTable->currentRow();
        if (row < 0)
            return;
        m_plasticTable->removeRow(row);
        m_plasticTyped = true;
        plasticRowsChanged();
    });
    connect(read, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("A plastic curve"), m_study.folder,
                                                          tr("Plastic curves (*.inp *.csv *.txt);;All files (*)"));
        if (!path.isEmpty())
            readPlasticCurveFile(path);
    });
    connect(m_plasticApply, &QPushButton::clicked, this, [this, material] {
        std::vector<core::PlasticPoint> rows;
        for (int r = 0; r < m_plasticTable->rowCount(); ++r) {
            const auto *a = m_plasticTable->item(r, 0), *b = m_plasticTable->item(r, 1);
            rows.push_back({a ? a->text().toDouble() : 0, b ? b->text().toDouble() : 0});
        }
        core::PlasticCurve curve{rows, m_plasticNotes};
        if (curve.notes.isEmpty())
            curve.notes << QStringLiteral("Typed in GridForge");
        else if (m_plasticTyped)
            curve.notes << QStringLiteral("Rows changed by hand in GridForge after the above");
        if (core::statedStressUnit(curve).isEmpty()) {
            const bool si = m_study.setup.units == core::Units::MetreNewtonSecond;
            curve.notes << QString("Units: %1 and true plastic strain, for a model in %2, N, s.")
                               .arg(si ? "Pa (N/m2)" : "MPa (N/mm2)", si ? "m" : "mm");
        }
        QString error;
        if (!core::setMaterialPlastic(m_study.folder, material, curve, &error)) {
            say(tr("Cannot keep the plastic curve: %1").arg(error), Tone::Problem);
            return;
        }
        say(tr("%1 is plastic: its curve of %2 rows kept in the study").arg(material).arg(rows.size()), Tone::Done);
        Typed rest = typed();  // in the form's other parts
        rest.plastic = false;
        reopenAt("material:" + material);
        typeAgain(rest);
    });
    plasticRowsChanged();
    if (!fault.isEmpty())
        say(tr("The plastic curve of %1: %2").arg(material, fault), Tone::Problem);
}

// The rows as they stand: read, plotted, checked and said; Apply only for
// rows that pass, changed since shown.
void MainWindow::plasticRowsChanged()
{
    if (!m_plasticTable)
        return;
    std::vector<core::PlasticPoint> points;
    QStringList unread;
    for (int r = 0; r < m_plasticTable->rowCount(); ++r) {
        const auto *a = m_plasticTable->item(r, 0), *b = m_plasticTable->item(r, 1);
        bool okA = false, okB = false;
        const double stress = a ? a->text().trimmed().toDouble(&okA) : 0;
        const double strain = b ? b->text().trimmed().toDouble(&okB) : 0;
        if (okA && okB)
            points.push_back({stress, strain});
        else
            unread << tr("row %1 is not two numbers").arg(r + 1);
    }
    m_plasticPlot->setCurve(points, stressUnit(m_study.setup.units));
    const core::PlasticCheck check = unread.isEmpty() ? core::checkPlasticCurve(points) : core::PlasticCheck{unread, {}};
    const bool any = m_plasticTable->rowCount() > 0;
    QString text;
    Tone tone = Tone::Detail;
    if (!any) {
        text = tr("none: the material is elastic");
    } else if (!check.problems.isEmpty()) {
        text = tr("Problem: ") + check.problems.join("; ");
        tone = Tone::Problem;
    } else if (!check.warnings.isEmpty()) {
        text = tr("Warning: ") + check.warnings.join("; ");
        tone = Tone::Warning;
    } else {
        text = (points.size() == 1 ? tr("1 row") : tr("%1 rows").arg(points.size())) +
               tr(", true stress against true plastic strain, isotropic hardening");
    }
    m_plasticCheck->setText(text);
    QPalette p = m_plasticCheck->palette();
    p.setColor(QPalette::WindowText, toneColour(tone));
    m_plasticCheck->setPalette(p);
    m_plasticSource->setText(m_plasticNotes.isEmpty() ? (any ? tr("typed here") : tr("none"))
                                                      : m_plasticNotes.join("\n"));
    m_plasticSource->setToolTip(m_plasticNotes.join("\n"));
    m_plasticApply->setEnabled(any && check.problems.isEmpty() && (m_plasticRead || m_plasticTyped));
}

bool MainWindow::readPlasticCurveFile(const QString &path)
{
    if (!m_plasticTable) {
        say(tr("Select a material first: its plastic curve is read into its Properties"), Tone::Problem);
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        say(tr("Cannot read %1").arg(path), Tone::Problem);
        return false;
    }
    const QByteArray bytes = file.readAll();
    QString why;
    std::optional<core::PlasticCurve> curve = core::readPlasticText(QString::fromUtf8(bytes), &why);
    if (!curve) {
        say(tr("%1 is not a plastic curve: %2").arg(QFileInfo(path).fileName(), why), Tone::Problem);
        return false;
    }
    curve->notes << QString("Read by GridForge from %1 (SHA-256 %2)")
                        .arg(QFileInfo(path).fileName(),
                             QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()));
    *curve = core::inStudyUnits(*curve, m_study.setup.units);
    {
        const QSignalBlocker quiet(m_plasticTable);
        m_plasticTable->setRowCount(int(curve->points.size()));
        for (size_t i = 0; i < curve->points.size(); ++i) {
            m_plasticTable->setItem(int(i), 0, new QTableWidgetItem(core::plasticNumber(curve->points[i].stress)));
            m_plasticTable->setItem(int(i), 1, new QTableWidgetItem(core::plasticNumber(curve->points[i].strain)));
        }
    }
    m_plasticNotes = curve->notes;
    m_plasticRead = true;
    m_plasticTyped = false;
    plasticRowsChanged();
    say(tr("%1 rows read from %2 into %3's plastic curve; Apply curve keeps them")
            .arg(curve->points.size())
            .arg(QFileInfo(path).fileName(), m_plasticMaterial));
    return true;
}

QStringList MainWindow::foamFields() const
{
    QStringList out;
    for (int t = 1; t <= 3; ++t)
        for (const char *name : {"mu", "alpha", "nu"})
            if (const auto *field = m_properties->findChild<QLineEdit *>(QString("foam:%1%2").arg(name).arg(t)))
                out << field->text().trimmed();
    return out;
}

bool MainWindow::fitFoamTo(const QString &path)
{
    auto refuse = [&](const QString &why) {
        say(tr("Cannot fit a foam to %1: %2").arg(QFileInfo(path).fileName(), why), Tone::Problem);
        return false;
    };
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return refuse(file.errorString());
    QString error;
    const std::vector<std::array<double, 2>> rows = core::readPairs(QString::fromUtf8(file.readAll()), &error);
    if (rows.empty())
        return refuse(error);
    const auto *first = m_properties->findChild<QLineEdit *>(QStringLiteral("foam:nu1"));
    if (!first)
        return refuse(tr("no foam is being added"));
    const QString nu = first->text().trimmed();
    bool number = true;
    const double poisson = nu.isEmpty() ? 0 : nu.toDouble(&number);
    if (!number)
        return refuse(tr("nu is not a number"));
    const std::optional<core::FoamFit> fit = core::fitFoam(rows, poisson, 0, &error);
    if (!fit)
        return refuse(error);
    for (int t = 1; t <= 3; ++t) {
        const bool there = size_t(t) <= fit->terms.size();
        const core::FoamTerm term = there ? fit->terms[size_t(t - 1)] : core::FoamTerm();
        for (const auto &[name, value] : {std::pair{"mu", term.mu}, std::pair{"alpha", term.alpha}, std::pair{"nu", term.nu}})
            m_properties->findChild<QLineEdit *>(QString("foam:%1%2").arg(name).arg(t))->setText(there ? QString::number(value, 'g', 7) : QString());
    }
    m_foamCurve = path;
    m_foamFit = fit;
    const QString how = core::foamFitWords(*fit);
    m_foamTexts = foamFields();
    m_foamFitted->setText(tr("Fitted to %1: %2").arg(QFileInfo(path).fileName(), how));
    say(tr("The foam is fitted to %1: %2").arg(QFileInfo(path).fileName(), how), fit->mean > 0.1 ? Tone::Warning : Tone::Done);
    return true;
}

// "Blank material": a material of values typed here, no card: elastic (E,
// nu, density) or a hyperfoam by its terms (study spec 4.3).
void MainWindow::showMaterialForm()
{
    endEdgePick();
    while (m_propertyForm->count() > 0) {
        QLayoutItem *row = m_propertyForm->takeAt(0);
        delete row->widget();
        delete row;
    }
    const bool metres = m_study.setup.units == core::Units::MetreNewtonSecond;
    auto *name = new QLineEdit(m_properties);
    name->setObjectName(QStringLiteral("materialName"));
    name->setPlaceholderText(tr("e.g. Steel"));
    m_propertyForm->addRow(tr("Name"), name);
    auto *model = new QComboBox(m_properties);
    model->setObjectName(QStringLiteral("materialModel"));
    model->addItems({tr("Elastic"), tr("Hyperfoam")});
    model->setToolTip(tr("Hyperfoam: an elastomeric foam, 1 to 3 terms of mu, alpha and nu (ccx's *HYPERFOAM)"));
    m_propertyForm->addRow(tr("Model"), model);
    auto *e = new QLineEdit(m_properties);
    e->setObjectName(QStringLiteral("materialE"));
    m_propertyForm->addRow(tr("Young's modulus (%1)").arg(metres ? "Pa" : "MPa"), e);
    auto *nu = new QLineEdit(m_properties);
    nu->setObjectName(QStringLiteral("materialNu"));
    m_propertyForm->addRow(tr("Poisson's ratio"), nu);
    auto *density = new QLineEdit(m_properties);
    density->setObjectName(QStringLiteral("materialDensity"));
    density->setPlaceholderText(tr("needed for gravity, vibration and flow"));
    m_propertyForm->addRow(tr("Density (%1)").arg(metres ? "kg/m^3" : "t/mm^3"), density);
    auto *conductivity = new QLineEdit(m_properties);
    conductivity->setObjectName(QStringLiteral("materialConductivity"));
    conductivity->setPlaceholderText(tr("needed for heat"));
    m_propertyForm->addRow(tr("Conductivity (W/(m K))"), conductivity);
    auto *expansion = new QLineEdit(m_properties);
    expansion->setObjectName(QStringLiteral("materialExpansion"));
    expansion->setPlaceholderText(tr("needed for thermal stress"));
    m_propertyForm->addRow(tr("Thermal expansion (1/K)"), expansion);
    auto *specificHeat = new QLineEdit(m_properties);
    specificHeat->setObjectName(QStringLiteral("materialSpecificHeat"));
    specificHeat->setPlaceholderText(tr("needed for heat over time"));
    m_propertyForm->addRow(tr("Specific heat (%1)").arg(core::valueUnit("SpecificHeat", m_study.setup.units)), specificHeat);
    // A foam's terms, one row each: mu, alpha, nu; the second and third
    // left empty for a foam of one term.
    std::vector<std::array<QLineEdit *, 3>> terms;
    std::vector<QWidget *> termRows;
    const QStringList shown = {tr("mu (%1)").arg(metres ? "Pa" : "MPa"), tr("alpha"), tr("nu")};
    {
        // Column names, so a filled term still says which number is which.
        auto *heads = new QWidget(m_properties);
        heads->setObjectName(QStringLiteral("foamHeads"));
        auto *layout = new QHBoxLayout(heads);
        layout->setContentsMargins(0, 0, 0, 0);
        for (const QString &h : shown)
            layout->addWidget(new QLabel(h, heads), 1);
        termRows.push_back(heads);
        m_propertyForm->addRow(QString(), heads);
    }
    for (int t = 1; t <= 3; ++t) {
        auto *row = new QWidget(m_properties);
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        std::array<QLineEdit *, 3> fields{};
        const QStringList names = {"mu", "alpha", "nu"};
        for (int k = 0; k < 3; ++k) {
            fields[k] = new QLineEdit(row);
            fields[k]->setObjectName(QString("foam:%1%2").arg(names[k]).arg(t));
            fields[k]->setPlaceholderText(t == 1 ? QString() : tr("none"));
            fields[k]->setToolTip(shown[k]);
            layout->addWidget(fields[k], 1);
        }
        terms.push_back(fields);
        termRows.push_back(row);
        m_propertyForm->addRow(tr("Term %1").arg(t), row);
    }
    // Or fitted to a compression test (core/FoamFit): the terms are filled in, to be
    // looked at and added, or changed.
    m_foamCurve.clear();
    auto *fit = new QPushButton(tr("Fit to a test..."), m_properties);
    fit->setObjectName(QStringLiteral("foamFit"));
    fit->setToolTip(tr("Rows of strain (a part of 1) and stress (%1) of a block pressed with its sides free, as engineering "
                       "strain and stress; Poisson's ratio is the first term's nu, or 0")
                        .arg(metres ? "Pa" : "MPa"));
    m_foamFitted = new QLabel(m_properties);
    m_foamFitted->setObjectName(QStringLiteral("foamFitted"));
    m_foamFitted->setWordWrap(true);
    termRows.push_back(fit);
    termRows.push_back(m_foamFitted);
    m_propertyForm->addRow(fit);
    m_propertyForm->addRow(m_foamFitted);
    connect(fit, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("A foam's compression test"), m_study.folder,
                                                          tr("Rows of strain and stress (*.csv *.txt *.tsv);;All files (*)"));
        if (!path.isEmpty())
            fitFoamTo(path);
    });
    auto showModel = [this, e, nu, density, conductivity, expansion, specificHeat, termRows](int foam) {
        m_propertyForm->setRowVisible(e, !foam);
        m_propertyForm->setRowVisible(nu, !foam);
        m_propertyForm->setRowVisible(density, !foam);
        m_propertyForm->setRowVisible(conductivity, !foam);
        m_propertyForm->setRowVisible(expansion, !foam);
        m_propertyForm->setRowVisible(specificHeat, !foam);
        for (QWidget *r : termRows)
            m_propertyForm->setRowVisible(r, foam);
    };
    showModel(0);
    connect(model, &QComboBox::currentIndexChanged, this, showModel);
    auto *apply = new QPushButton(icon("pqApply"), tr("Add material"), m_properties);
    apply->setObjectName(QStringLiteral("applyMaterial"));
    m_propertyForm->addRow(apply);
    connect(apply, &QPushButton::clicked, this, [this, name, model, e, nu, density, conductivity, expansion, specificHeat, terms] {
        const QString material = name->text().trimmed();
        QString error;
        if (model->currentIndex() == 1) {
            // A term is all three numbers or none; an empty term is left out.
            std::vector<core::FoamTerm> foam;
            for (size_t t = 0; t < terms.size(); ++t) {
                double v[3] = {0, 0, 0};
                int given = 0;
                bool numbers = true;
                for (int k = 0; k < 3; ++k) {
                    const QString text = terms[t][k]->text().trimmed();
                    if (text.isEmpty())
                        continue;
                    ++given;
                    bool ok = false;
                    v[k] = text.toDouble(&ok);
                    numbers = numbers && ok;
                }
                if (!numbers) {
                    say(tr("Cannot add the material: a value is not a number"), Tone::Problem);
                    return;
                }
                if (given == 0)
                    continue;
                if (given < 3) {
                    say(tr("Cannot add the material: term %1 needs mu, alpha and nu").arg(t + 1), Tone::Problem);
                    return;
                }
                foam.push_back({v[0], v[1], v[2]});
            }
            const bool asFitted = !m_foamCurve.isEmpty() && foamFields() == m_foamTexts;
            if (!core::addFoamMaterial(m_study.folder, material, foam, &error, m_foamCurve, asFitted ? &*m_foamFit : nullptr)) {
                say(tr("Cannot add the material: %1").arg(error), Tone::Problem);
                return;
            }
        } else {
            std::map<QString, double> values;
            bool ok = true;
            if (!e->text().trimmed().isEmpty())
                values["YoungsModulus"] = e->text().trimmed().toDouble(&ok);
            bool okNu = true, okRho = true;
            if (!nu->text().trimmed().isEmpty())
                values["PoissonRatio"] = nu->text().trimmed().toDouble(&okNu);
            if (!density->text().trimmed().isEmpty())
                values["Density"] = density->text().trimmed().toDouble(&okRho);
            bool okK = true, okA = true, okC = true;
            if (!conductivity->text().trimmed().isEmpty())
                values["ThermalConductivity"] = conductivity->text().trimmed().toDouble(&okK);
            if (!expansion->text().trimmed().isEmpty())
                values["ThermalExpansionCoefficient"] = expansion->text().trimmed().toDouble(&okA);
            if (!specificHeat->text().trimmed().isEmpty())
                values["SpecificHeat"] = specificHeat->text().trimmed().toDouble(&okC);
            if (!ok || !okNu || !okRho || !okK || !okA || !okC) {
                say(tr("Cannot add the material: a value is not a number"), Tone::Problem);
                return;
            }
            if (!core::addMaterial(m_study.folder, material, values, QString(), &error)) {
                say(tr("Cannot add the material: %1").arg(error), Tone::Problem);
                return;
            }
        }
        placeNewMaterial(material);
    });
    name->setFocus();
}

void MainWindow::showStepForm()
{
    endEdgePick();
    while (m_propertyForm->count() > 0) {
        QLayoutItem *row = m_propertyForm->takeAt(0);
        delete row->widget();
        delete row;
    }
    // A name not taken, to keep or change, and the kind (gui/StepForms).
    QStringList names;
    for (const core::AnalysisStep &st : m_study.setup.steps)
        names << st.name;
    auto *form = new NewStepForm({m_study.folder, names}, m_properties);
    m_propertyForm->addRow(form);
    connectEdits(form);
}

void MainWindow::meshFluidInside(const std::vector<int> &faces)
{
    QString error;
    const int wet = faces.empty() ? 0 : faces.front();
    const std::vector<int> openings = faces.empty() ? faces : std::vector<int>(faces.begin() + 1, faces.end());
    if (!core::setFluidInside(m_study.folder, wet, openings, &error)) {
        say(tr("Cannot change what is meshed: %1").arg(error), Tone::Problem);
        return;
    }
    if (wet == 0)
        say(tr("The part itself is meshed again"), Tone::Done);
    else
        say(tr("The fluid inside is meshed now, from face %1, closed at %2. Its ends are faces of its own: pick them "
               "for the inlet and the outlet.")
                .arg(wet)
                .arg(facesText(openings)),
            Tone::Done);
    reopenAt("mesh:" + m_meshStepId);
}

void MainWindow::makeGroup()
{
    auto *name = m_properties->findChild<QLineEdit *>(QStringLiteral("groupName"));
    const std::vector<int> faces = m_picked;
    QString named = name ? name->text().trimmed() : QString();
    if (named.isEmpty() && !faces.empty()) {
        named = groupFor(faces);  // the name shown in the empty field
        if (m_study.setup.group(named)) {
            say(tr("These faces are the group %1 already").arg(named));
            selectKey("group:" + named);
            return;
        }
    }
    QString error;
    if (!core::addFaceGroup(m_study.folder, named, faces, &error, signaturesOf(faces))) {
        say(tr("Cannot make the group: %1").arg(error), Tone::Problem);
        return;
    }
    say(tr("Group %1 made of %2, in study.json").arg(named, facesText(faces)), Tone::Done);
    reopenAt("group:" + named);
}

std::pair<std::array<double, 3>, std::array<double, 3>>
MainWindow::viewAcross(const std::array<double, 3> &view, const std::array<double, 3> &up, const std::array<double, 3> &moved)
{
    using V = std::array<double, 3>;
    auto dot = [](const V &a, const V &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    auto less = [](const V &a, double k, const V &b) { return V{a[0] - k * b[0], a[1] - k * b[1], a[2] - k * b[2]}; };
    auto unit = [&](const V &a) {
        const double n = std::sqrt(dot(a, a));
        return n > 1e-9 ? V{a[0] / n, a[1] / n, a[2] / n} : V{0, 0, 0};
    };
    const V d = unit(moved), v = unit(view);
    const double reach = std::cos(70 * M_PI / 180);
    if (dot(d, d) == 0 || dot(v, v) == 0)
        return {view, up};
    const double c = dot(v, d);
    if (std::abs(c) <= reach)
        return {view, up};
    // The way to tip towards: the view's own part across the movement;
    // looking straight along it, away from up, so the top comes into view.
    V across = unit(less(v, c, d));
    if (dot(across, across) == 0)
        across = unit(less(V{-up[0], -up[1], -up[2]}, -dot(up, d), d));
    if (dot(across, across) == 0) {
        const int i = std::abs(d[0]) <= std::abs(d[1]) && std::abs(d[0]) <= std::abs(d[2]) ? 0
                      : std::abs(d[1]) <= std::abs(d[2])                                   ? 1
                                                                                           : 2;
        V axis{0, 0, 0};
        axis[i] = 1;
        across = unit(less(axis, d[i], d));
    }
    const double side = c > 0 ? 1 : -1, tipped = std::sin(70 * M_PI / 180);
    const V turned{side * reach * d[0] + tipped * across[0], side * reach * d[1] + tipped * across[1],
                   side * reach * d[2] + tipped * across[2]};
    V upright = unit(less(up, dot(up, turned), turned));
    if (dot(upright, upright) == 0)
        upright = unit(less(V{-d[0], -d[1], -d[2]}, -dot(d, turned), turned));
    return {turned, upright};
}

void MainWindow::placeLegend()
{
    (m_layouts->currentIndex() == 0 ? m_lookView : m_resultsView).place(m_renderer, m_view->renderWindow()->GetDPI());
}

QString MainWindow::latestResults() const
{
    // The last solve step's with any (a study meshed again by a solve's
    // error: the solve on the finer mesh), its latest run.
    const std::vector<const core::StudyStep *> solves = m_study.stepsOf("solve");
    for (auto s = solves.rbegin(); s != solves.rend(); ++s) {
        const QDir runs(QDir(m_study.folder).filePath("steps/" + (*s)->id + "/runs"));
        int best = 0;
        for (const QString &n : runs.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (QFileInfo(runs.filePath(n + "/results/results.vtkhdf")).isFile())
                best = std::max(best, n.toInt());
        if (best)
            return runs.filePath(QString("%1/results/results.vtkhdf").arg(best));
    }
    return {};
}

QString MainWindow::shownResults() const
{
    const QString solved = latestResults(), derived = core::derivedResults(m_study, solved);
    return derived.isEmpty() ? solved : derived;
}

// `resultsFile` is a solve's. What was derived from it is shown in its
// place, as a filter's output is in ParaView: it holds the solve's fields
// and its own.
bool MainWindow::showResults(const QString &resultsFile, bool loaded)
{
    const QString derived = core::derivedResults(m_study, resultsFile);
    const QString shown = derived.isEmpty() ? resultsFile : derived;
    QJsonObject more;
    if (QFile f(QFileInfo(shown).absoluteDir().filePath("results.json")); !derived.isEmpty() && f.open(QIODevice::ReadOnly))
        more = QJsonDocument::fromJson(f.readAll()).object();
    const QString run = QFileInfo(resultsFile).absoluteDir().absolutePath().section('/', -2, -2);
    // steps/<solve>/runs/<n>/results/: which solve, said when there are several.
    const QString solveId = QFileInfo(resultsFile).absoluteDir().absolutePath().section('/', -4, -4);
    const QString runOf = m_study.stepsOf("solve").size() > 1 ? tr("run %1 of %2").arg(run, solveId) : tr("run %1").arg(run);
    // Who solved them and how far to trust them (tenet 9): from results.json
    // beside them; if it is missing, that is said, never left blank.
    QFile report(QFileInfo(resultsFile).absoluteDir().filePath("results.json"));
    const bool reported = report.open(QIODevice::ReadOnly);
    const QJsonObject r = reported ? QJsonDocument::fromJson(report.readAll()).object() : QJsonObject();
    if (!reported)
        say(tr("Run %1 has no results.json: who solved it, and how far to trust it, is not known").arg(run),
            Tone::Warning);
    for (QTreeWidgetItem *i : m_tree->findItems(tr("Results"), Qt::MatchExactly)) {
        i->setText(1, reported ? tr("%1, %2 by %3").arg(runOf, r["trust"].toString(), r["solver"].toString())
                               : tr("%1, who solved it not known").arg(runOf));
        if (!derived.isEmpty())
            i->setText(1, tr("%1; then %2 by %3").arg(i->text(1), more["trust"].toString("derived"),
                                                      more["solver"].toString(derived.section('/', -5, -5))));
        i->setToolTip(1, shown);
    }
    // The job that made them, and what the results say about themselves
    // (tenet 9: a value that cannot be, extrapolated by the solver).
    if (!(jobRunning() && jobIsThisStudys())) {
        const std::vector<const core::StudyStep *> solves = m_study.stepsOf("solve");
        const core::StudyStep *solve = m_study.step(solveId);
        if (!solve || solve->kind != "solve")
            solve = solves.empty() ? nullptr : solves.front();
        if (solve) {
            m_solveStep = solve->id;
            const core::ToolkitSet toolkits = studyToolkits();
            const core::Toolkit *t = toolkits.find(solve->by);
            m_toolkitName = t ? t->name : solve->by;
            // Solved only with its run's record: without it the run cannot
            // be traced, and the tree's Runs says "not run yet" (tenet 10).
            const bool recorded = QFileInfo(QFileInfo(resultsFile).absoluteDir().filePath("../run.json")).isFile();
            const QJsonObject flow = r["flow"].toObject();
            setJobState(recorded && flow.contains("converged") && !flow["converged"].toBool()
                            ? tr("NOT converged (run %1)").arg(run)
                        : recorded ? tr("solved (run %1)").arg(run) : tr("results of run %1 shown, not recorded").arg(run));
            m_runNumber = run.toInt();
            m_outcome = recorded ? WindowState::Outcome::Solved : WindowState::Outcome::Unrecorded;
        }
    }
    if (r.contains("deck"))
        showDeck(QFileInfo(resultsFile).absoluteDir().filePath("../" + r["deck"].toString()), run.toInt());
    // What to beware of in amber, how it was made in gray; results made
    // before the two were told apart, all in amber.
    const QJsonArray beware = r["warnings"].toArray();
    for (const QJsonValue &note : r["notes"].toArray())
        say(tr("Note on run %1: %2").arg(run, note.toString()),
            !r.contains("warnings") || beware.contains(note) || note.toString().startsWith("NOT converged") ? Tone::Warning
                                                                                                             : Tone::Detail);
    for (const QJsonValue &note : more["notes"].toArray())
        say(tr("Note from %1: %2").arg(derived.section('/', -5, -5), note.toString()), Tone::Warning);
    if (!loaded) {
        readResultsFile(shown, tr(" reading the results of run %1... ").arg(run));
    }
    updateActions();
    runComparisons(resultsFile);
    return true;
}

void MainWindow::readResultsFile(const QString &resultsFile, const QString &reading)
{
    // Read on the worker (the window never waits on a file, tenet 7);
    // drawn by onResultsRead. Until then the old ones are not offered.
    m_results = std::make_shared<ResultsFile>();
    m_frame = {};
    m_frameWanted = m_autoWanted = false;
    m_openWanted = resultsFile;
    m_openWantedOpening = m_opening;
    m_increments->setText(reading);
    {
        const QSignalBlocker quiet(m_colourBy);
        m_colourBy->clear();
    }
    m_layouts->setCurrentIndex(1);
    readNextResults();
}

void MainWindow::readNextResults()
{
    if (m_resultsBusy)
        return;  // asked again when the read on the worker ends
    ResultsRead ask;
    if (!m_openWanted.isEmpty()) {
        ask.file = std::make_shared<ResultsFile>();
        ask.opened = true;
        ask.path = m_openWanted;
        ask.opening = m_openWantedOpening;
        m_openWanted.clear();
        m_frameWanted = false;  // the opened file's first time point comes with it
        const double deform = m_deform->value();
        const SliceAsk slice = sliceAsk();
        m_resultsBusy = true;
        m_resultsWatch.setFuture(QtConcurrent::run([ask, deform, slice]() mutable {
            if (!ask.file->open(ask.path, &ask.error))
                return ask;
            ask.frame = ask.file->frame(ask.file->firstShown(), ask.file->preferredField(), deform, slice);
            return ask;
        }));
    } else if (m_frameWanted && m_results->timeCount() > 0) {
        m_frameWanted = false;
        ask.file = m_results;
        ask.opening = m_opening;
        const int k = m_increment;
        const QString field = m_colourBy->currentText();
        const double deform = m_deform->value();
        const SliceAsk slice = sliceAsk();
        m_resultsBusy = true;
        m_resultsWatch.setFuture(QtConcurrent::run([ask, k, field, deform, slice]() mutable {
            ask.frame = ask.file->frame(k, field, deform, slice);
            return ask;
        }));
    } else {
        m_frameWanted = false;
    }
}

void MainWindow::onResultsRead()
{
    m_resultsBusy = false;
    const ResultsRead done = m_resultsWatch.result();
    if (done.opened && done.opening == m_opening && m_openWanted.isEmpty()) {
        if (!done.error.isEmpty()) {
            say(tr("Cannot show the results: %1").arg(done.error), Tone::Problem);
            m_increments->clear();
        } else {
            m_results = done.file;
            m_resultsStamp = fileStamp(done.path);
            {
                const QSignalBlocker quiet(m_colourBy);
                m_colourBy->clear();
                m_colourBy->addItems(m_results->fields());
                // The file's own names, as ParaView lists them; in words where pointed at.
                for (int i = 0; i < m_colourBy->count(); ++i) {
                    const LegendTitle t = legendTitle(m_colourBy->itemText(i), m_study.setup.units);
                    m_colourBy->setItemData(i, t.unit.isEmpty() ? t.name : t.name + ", " + t.unit, Qt::ToolTipRole);
                }
                m_colourBy->setCurrentText(done.frame.field);
            }
            m_increment = done.frame.k;
            std::vector<double> kept;
            for (int k = 0; k < m_results->timeCount(); ++k)
                kept.push_back(m_results->time(k));
            m_timePlot->setTable(m_results->table(), kept);
            if (auto *d = findChild<QDockWidget *>("overTimeDock")) {
                d->setVisible(m_results->table().rows() > 0);
                d->setWindowTitle(core::byFrequency(m_results->table()) ? tr("Over Frequency") : tr("Over Time"));
            }
            drawFrame(done.frame);
            // A mode's size is arbitrary (ccx scales each to its own): drawn
            // so it shows, as Auto would.
            if (m_results->name(m_increment).contains("mode") && m_deform->value() == 1 && m_results->canDeform())
                m_autoDeform->trigger();
        }
    } else if (!done.opened && done.file == m_results) {
        drawFrame(done.frame);
        playOn();
    }
    // A read for a study, run or file since replaced is let go.
    readNextResults();
    if (m_autoWanted && !readingResults() && m_frame.k == m_increment) {
        m_autoWanted = false;
        exaggerate();
    }
    updateActions();
}

void MainWindow::runComparisons(const QString &resultsFile, const QString &shown)
{
    if (m_study.stepsOf("compare").empty())
        return;  // nothing to compare: no worker started
    m_compareWanted = std::make_pair(resultsFile, shown);
    compareNext();
}

void MainWindow::compareNext()
{
    if (m_comparing || !m_compareWanted)
        return;  // asked again when the comparisons on the worker end
    const auto [resultsFile, shown] = *m_compareWanted;
    m_compareWanted.reset();
    const core::Study study = m_study;
    const int opening = m_opening;
    m_comparing = true;
    m_compareWatch.setFuture(QtConcurrent::run([study, resultsFile, shown, opening] {
        auto tr = [](const char *text) { return QCoreApplication::translate("gf::gui::MainWindow", text); };
        ComparisonsDone out;
        out.opening = opening;
        // The run the results are from: <study>/steps/<solve>/runs/<n>/results/.
        QDir runFolder = QFileInfo(resultsFile).absoluteDir();
        runFolder.cdUp();
        const int run = runFolder.dirName().toInt();
        const QString solve = QFileInfo(runFolder.absolutePath()).absoluteDir().absolutePath().section('/', -2, -2);
        for (const core::StudyStep *c : study.stepsOf("compare")) {
            const auto from = c->inputs.find("results");
            if (from == c->inputs.end() || from->second.value(0).section('.', 0, 0) != solve)
                continue;
            QString error, unrecorded;
            QElapsedTimer clock;
            clock.start();
            const core::ComparisonRun done = core::runComparison(study, *c, resultsFile, run, &error);
            if (!error.isEmpty()) {
                out.said.push_back(
                    {tr("Cannot compare %1 with run %2: %3").arg(c->id).arg(run).arg(error), Tone::Problem});
                continue;
            }
            // Its record, as gf-study run writes it: what it was made from.
            // Results that are not the solve's latest run's have none.
            if (core::latestRun(study, solve).run == run) {
                core::HashCache hashes(study.folder);
                const QJsonObject from = core::fingerprint(study, *c, core::gridforgeWho(), &unrecorded, &hashes);
                if (!from.isEmpty()
                    && core::writeRunRecord(QFileInfo(done.file).absolutePath(), *c, from,
                                            {{"comparison", QFileInfo(done.file).fileName()}}, clock.elapsed() / 1000.0,
                                            &unrecorded, &hashes, {{"repeatable", true}}))
                    hashes.save(&unrecorded);
                if (!unrecorded.isEmpty())
                    out.said.push_back({tr("The comparison's run is not recorded: %1").arg(unrecorded), Tone::Warning});
            }
            const core::StudyStep *test = study.step(c->inputs.at("measured").value(0).section('.', 0, 0));
            out.said.push_back({tr("Run %1 against %2: %3")
                                    .arg(run)
                                    .arg(test ? QFileInfo(test->file).fileName() : c->id,
                                         done.predicted.force.empty() ? tr("%1. For ParaView: %2").arg(done.words, QDir(study.folder).relativeFilePath(done.file)) : done.words),
                                Tone::Done});
            if (!done.predicted.force.empty() && !out.plot && (shown.isEmpty() || shown == c->id))
                out.plot = std::make_pair(done.measured, done.predicted);
        }
        return out;
    }));
}

void MainWindow::onCompared()
{
    m_comparing = false;
    const ComparisonsDone done = m_compareWatch.result();
    // For a study since opened again (every Apply does), or replaced: let go,
    // as comparisons asked for since say it again.
    if (done.opening == m_opening && !m_compareWanted) {
        for (const auto &[text, tone] : done.said)
            say(text, tone);
        if (done.plot)
            m_curvePlot->setCurves(done.plot->first, done.plot->second);
        refreshRuns();  // asked when the study opened, before these were made
    }
    compareNext();
}

SliceAsk MainWindow::sliceAsk() const
{
    return {m_slice->isChecked(), m_sliceAxis->currentIndex(), m_slicePosition->value() / 100.0, m_arrows->isChecked()};
}

void MainWindow::showIncrement(int k)
{
    if (m_results->timeCount() == 0)
        return;
    m_increment = std::clamp(k, 0, m_results->timeCount() - 1);
    // Read on the worker, drawn when read (onResultsRead); asked for again
    // while a read runs, only the last asked is read next.
    m_frameWanted = true;
    readNextResults();
    updateActions();
}

ColorScale MainWindow::colorScale(const ResultsFrame &frame) const
{
    const auto set = m_rangeSet.find(frame.field);
    const bool bands = m_bands && m_bands->isChecked();
    const QString map = colorMapFor(frame.field);
    return set != m_rangeSet.end() ? colorsOver(frame, KeptPicture::Set, set->second.first, set->second.second, bands, map)
                                   : colorsOver(frame, m_overThis && m_overThis->isChecked() ? KeptPicture::ThisTime : KeptPicture::AllTimes, 0, 0, bands, map);
}

QString MainWindow::colorMapFor(const QString &field) const
{
    const auto chosen = m_colorMapOf.find(legendTitle(field, m_study.setup.units).name);
    return chosen != m_colorMapOf.end() && colorMap(chosen->second) ? chosen->second : usualColorMap(field);
}

// The strip on the button and the tick in its menu, for the field shown.
void MainWindow::showColorMap()
{
    const QString now = colorMapFor(m_frame.field), usual = usualColorMap(m_frame.field);
    const QString property = legendTitle(m_frame.field, m_study.setup.units).name;
    for (QAction *a : m_colorMap->menu()->actions()) {
        const ColorMap *m = colorMap(a->data().toString());
        a->setText(a->data().toString() == usual ? tr("%1, usual for this").arg(tr(m->name)) : tr(m->name));
        a->setChecked(a->data().toString() == now);
        if (a->isChecked())
            m_colorMap->setIcon(a->icon());
    }
    m_colorMap->setToolTip(tr("The colors for %1; kept for it in every study").arg(property));
}

void MainWindow::redraw()
{
    if (m_frame.surface)
        drawFrame(ResultsFrame(m_frame));
}

void MainWindow::playOn()
{
    if (!m_play->isChecked())
        return;
    const int last = m_results->timeCount() - 1;
    if (last < 1 || (m_increment == last && !m_loop->isChecked())) {
        m_play->setChecked(false);
        return;
    }
    // Fifteen a second, or as fast as they are read.
    const auto next = std::max<qint64>(0, 66 - m_playedAt.elapsed());
    const std::shared_ptr<ResultsFile> of = m_results;
    QTimer::singleShot(int(next), this, [this, of] {
        if (!m_play->isChecked() || of != m_results)
            return;
        m_playedAt.start();
        showIncrement(m_increment >= m_results->timeCount() - 1 ? 0 : m_increment + 1);
    });
}

// The range set by hand, beside the view so its effect is seen; as
// ParaView's "Rescale to custom data range".
void MainWindow::askRange()
{
    if (!m_frame.surface)
        return;
    delete findChild<QDialog *>(QStringLiteral("rangeDialog"));
    const QString field = m_frame.field;
    const LegendTitle title = legendTitle(field, m_study.setup.units);
    const ColorScale now = colorScale(m_frame);
    auto *d = new QDialog(this);
    d->setObjectName(QStringLiteral("rangeDialog"));
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tr("Color range"));
    auto *form = new QFormLayout(d);
    const QString in = title.unit.isEmpty() ? QString() : " " + title.unit;
    form->addRow(new QLabel(tr("%1: %2 to %3%4 over all time points").arg(title.name).arg(m_frame.overall.first, 0, 'g', 4)
                                .arg(m_frame.overall.second, 0, 'g', 4).arg(in), d));
    auto *lo = new QLineEdit(QString::number(now.lo, 'g', 6), d), *hi = new QLineEdit(QString::number(now.hi, 'g', 6), d);
    lo->setObjectName(QStringLiteral("rangeFrom"));
    hi->setObjectName(QStringLiteral("rangeTo"));
    form->addRow(tr("From"), lo);
    form->addRow(tr("To"), hi);
    auto *wrong = new QLabel(d);
    wrong->setObjectName(QStringLiteral("rangeProblem"));
    wrong->hide();
    form->addRow(wrong);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Close, d);
    form->addRow(buttons);
    auto apply = [this, field, lo, hi, wrong, now] {
        bool a = false, b = false;
        double from = lo->text().trimmed().toDouble(&a), to = hi->text().trimmed().toDouble(&b);
        // An end left as it was is that end, not as it is written, rounded.
        if (lo->text() == QString::number(now.lo, 'g', 6))
            from = now.lo;
        if (hi->text() == QString::number(now.hi, 'g', 6))
            to = now.hi;
        const bool good = a && b && std::isfinite(from) && std::isfinite(to) && from < to;
        wrong->setText(a && b ? tr("The first is to be below the second") : tr("Not a number"));
        wrong->setVisible(!good);
        if (!good)
            return;
        m_rangeSet[field] = {from, to};
        redraw();
    };
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, d, apply);
    connect(lo, &QLineEdit::returnPressed, d, apply);
    connect(hi, &QLineEdit::returnPressed, d, apply);
    connect(buttons, &QDialogButtonBox::rejected, d, &QDialog::close);
    d->show();
}

void MainWindow::drawFrame(const ResultsFrame &frame)
{
    if (!frame.surface)
        return;
    m_frame = frame;
    QString timePoint;
    const FrameWords words = wordsOf(frame, &timePoint);
    m_increments->setText(' ' + timePoint + ' ');
    m_timePlot->setShown(frame.k);
    showColorMap();
    m_resultsView.draw(frame, words.title, words.labels, words.caption, words.warns, words.scale);
    showLayer(m_layouts->currentIndex());
    updateActions();
}

FrameWords MainWindow::wordsOf(const ResultsFrame &frame, QString *timePoint) const
{
    return frameWords(*m_results, frame, colorScale(frame), m_study.setup.units, timePoint);
}

// A picture or a film of what the view shows: asked for beside it.
void MainWindow::askPicture(bool film)
{
    if (!m_frame.surface)
        return;
    delete findChild<PictureForm *>();
    PictureForm::Seen seen;
    const int *size = m_renderer->GetSize();
    seen.view = {std::max(16, size[0]), std::max(16, size[1])};
    seen.dpi = m_view->renderWindow()->GetDPI();
    seen.several = m_results->timeCount() > 1;
    seen.moves = m_results->canDeform() && m_frame.moves && m_frame.deform != 0 && m_frame.largestDisplacement > 0;
    auto *form = new PictureForm(film, seen, this);
    connect(form, &PictureForm::saveClicked, this, [this, film, form] {
        // The study's folder first; its name for it.
        const QString base = QDir(m_study.folder).filePath(QDir(m_study.folder).dirName());
        if (!film) {
            QString path = QFileDialog::getSaveFileName(form, tr("Save the picture as"), base + ".png", tr("PNG picture (*.png)"));
            if (path.isEmpty())
                return;
            if (!path.endsWith(".png", Qt::CaseInsensitive))
                path += ".png";
            savePicture(form->picture(), path);
            if (form->keep())
                keepPicture(form->picture(), QFileInfo(path).completeBaseName());
        } else {
            const QString mp4 = tr("MP4 film (*.mp4)"), gif = tr("GIF film (*.gif)"), pictures = tr("Numbered PNG pictures, in a new folder (*)");
            QString kind = ffmpegProgram().isEmpty() ? pictures : mp4;
            QString path = QFileDialog::getSaveFileName(form, tr("Save the animation as"), base + (kind == mp4 ? ".mp4" : "-pictures"),
                                                        ffmpegProgram().isEmpty() ? pictures : QStringList{mp4, gif, pictures}.join(";;"), &kind);
            if (path.isEmpty())
                return;
            if (kind != pictures && !path.endsWith(".mp4", Qt::CaseInsensitive) && !path.endsWith(".gif", Qt::CaseInsensitive))
                path += kind == gif ? ".gif" : ".mp4";
            FilmAsk ask;
            ask.kind = form->kind();
            ask.picture = form->picture();
            ask.to = path;
            saveFilm(ask);
        }
        form->close();
    });
    form->show();
}

QMap<QString, QString> MainWindow::aboutPicture() const
{
    return gui::aboutPicture(m_study.folder, m_results->path(), wordsOf(m_frame).caption);
}

// How the view's picture is made, kept in the study under `name`.
void MainWindow::keepPicture(const PictureAsk &ask, const QString &name)
{
    if (!m_frame.surface)
        return;
    KeptPicture p;
    p.name = name;
    p.results = resultsOf(m_study.folder, m_results->path());
    p.field = m_frame.field;
    // The last moment stays the last, however many the next solve gives; a mode is that mode.
    p.k = m_frame.k == m_results->timeCount() - 1 && m_results->name(m_frame.k).isEmpty() ? -1 : m_frame.k;
    p.deform = m_frame.deform;
    p.slice = sliceAsk();
    p.bands = m_bands->isChecked();
    p.map = colorMapFor(m_frame.field);
    if (const auto set = m_rangeSet.find(m_frame.field); set != m_rangeSet.end())
        p.over = KeptPicture::Set, p.from = set->second.first, p.to = set->second.second;
    else if (m_overThis->isChecked())
        p.over = KeptPicture::ThisTime;
    setEye(p, m_renderer->GetActiveCamera());
    p.ask = ask;
    if (QString error; gui::keepPicture(m_study.folder, p, &error))
        say(tr("Kept with the study as %1: gf-study picture draws it again from its latest run").arg(name), Tone::Done);
    else
        say(tr("The picture was not kept with the study: %1").arg(error), Tone::Problem);
}

void MainWindow::savePicture(const PictureAsk &ask, const QString &path)
{
    if (!m_frame.surface)
        return;
    QString error;
    const FrameWords words = wordsOf(m_frame);
    PictureMaker maker;
    const QImage image = maker.draw(m_frame, words, m_renderer->GetActiveCamera(), ask, &error);
    if (image.isNull() || !savePng(image, aboutPicture(), path, &error))
        say(tr("The picture was not saved: %1").arg(error), Tone::Problem);
    else
        say(tr("Picture saved: %1, %2 x %3").arg(QDir::toNativeSeparators(path)).arg(image.width()).arg(image.height()), Tone::Done);
}

void MainWindow::saveFilm(FilmAsk ask)
{
    if (!m_frame.surface || (m_film && m_film->running()))
        return;
    if (!m_film) {
        m_film = new Film(this);
        connect(m_film, &Film::progress, this, [this](int at, int of) {
            statusBar()->showMessage(tr("Drawing the animation: picture %1 of %2").arg(at).arg(of));
        });
        connect(m_film, &Film::done, this, [this](const QString &to, int pictures) {
            statusBar()->clearMessage();
            say(tr("Animation saved: %1, %2 pictures").arg(QDir::toNativeSeparators(to)).arg(pictures), Tone::Done);
            updateActions();
        });
        connect(m_film, &Film::failed, this, [this](const QString &why) {
            statusBar()->clearMessage();
            say(tr("The animation was not saved: %1").arg(why), Tone::Problem);
            updateActions();
        });
    }
    ask.results = m_results->path();
    ask.field = m_frame.field;
    ask.deform = m_frame.deform;
    ask.slice = sliceAsk();
    ask.k = m_frame.k;
    const FilmAsk::Kind kind = ask.kind;
    m_film->start(ask, m_renderer->GetActiveCamera(), [this, kind](const ResultsFrame &frame) {
        FrameWords words = wordsOf(frame);
        if (kind == FilmAsk::Swing)
            words.caption += "\n" + tr("One shape swung to and fro, not solved over time; the colors are those of its furthest");
        return words;
    }, aboutPicture());
    updateActions();
}

QTreeWidgetItem *MainWindow::meshItem() const
{
    // The row of the mesh step the window meshes, by its key: a study may
    // have more than one, each of its own (review 2026-12-12: the plate's
    // quadratic mesh showed the linear one's counts).
    const QString key = "mesh:" + m_meshStepId;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == key)
            return *it;
    return nullptr;
}

void MainWindow::showLayer(int layout)
{
    if (m_resultsBar)
        m_resultsBar->setVisible(layout == 1);
    // The increments' buttons and words are Results' too: not over the
    // model (David, 2026-12-14).
    if (auto *vcr = findChild<QToolBar *>(QStringLiteral("vcrToolbar")))
        vcr->setVisible(layout == 1);
    m_renderer->RemoveAllViewProps();
    m_over->RemoveAllViewProps();
    if (layout == 1 && !m_resultsView.empty()) {
        m_resultsView.addTo(m_renderer);
        // No mesh drawn yet to have placed the camera: as it would.
        if (!m_viewPlaced)
            setCamera(-1, -1, -1, 0, 0, 1);
    } else if (!m_lookView.empty()) {
        m_lookView.addTo(m_renderer);
    } else if (m_meshActor) {
        m_renderer->AddActor(m_meshActor);
        m_renderer->AddActor(m_edgesActor);
        if (m_markersActor)
            m_renderer->AddActor(m_markersActor);
        if (m_polingActor)
            m_over->AddActor(m_polingActor);
    }
    m_view->renderWindow()->Render();
}

namespace {

// A turn about +x by the right hand, 0.4 in radius: a ring open for a quarter,
// a tip at its end.
vtkSmartPointer<vtkPolyDataAlgorithm> turnSource()
{
    constexpr double radius = 0.4, pi = 3.14159265358979323846;
    constexpr int pieces = 36;
    vtkNew<vtkPoints> points;
    vtkNew<vtkCellArray> line;
    line->InsertNextCell(pieces + 1);
    for (int k = 0; k <= pieces; ++k) {
        const double t = 1.5 * pi * k / pieces;
        line->InsertCellPoint(points->InsertNextPoint(0, radius * std::cos(t), radius * std::sin(t)));
    }
    vtkNew<vtkPolyData> ring;
    ring->SetPoints(points);
    ring->SetLines(line);
    vtkNew<vtkTubeFilter> tube;
    tube->SetInputData(ring);
    tube->SetRadius(0.05);
    tube->SetNumberOfSides(12);
    tube->CappingOn();
    vtkNew<vtkConeSource> tip;
    tip->SetResolution(16);
    tip->SetHeight(0.3);
    tip->SetRadius(0.13);
    tip->SetCenter(0, 0.12, -radius);  // on from the ring's end, which goes along +y there
    tip->SetDirection(0, 1, 0);
    auto both = vtkSmartPointer<vtkAppendPolyData>::New();
    both->AddInputConnection(tube->GetOutputPort());
    both->AddInputConnection(tip->GetOutputPort());
    return both;
}

} // namespace

void MainWindow::refreshMarkers()
{
    if (m_markersActor) {
        m_renderer->RemoveActor(m_markersActor);
        m_markersActor->Delete();
        m_markersActor = nullptr;
    }
    if (m_polingActor) {
        m_over->RemoveActor(m_polingActor);
        m_polingActor->Delete();
        m_polingActor = nullptr;
    }
    const std::vector<Marker> markers = markersFor(m_study, m_step ? m_step->currentIndex() : 0, m_surface, [this](int solid) -> std::optional<std::array<double, 3>> {
        const auto s = m_hidden.count(solid) ? std::nullopt : mesh::solidSignature(m_mesh, solid);
        return s ? std::optional(s->centre) : std::nullopt;
    });
    if (markers.empty()) {
        m_view->renderWindow()->Render();
        return;
    }
    // One size for all, a part of the model's (not scaled by the load).
    double b[6];
    m_outside->GetBounds(b);
    const double length = 0.15 * std::sqrt((b[1] - b[0]) * (b[1] - b[0]) + (b[3] - b[2]) * (b[3] - b[2])
                                           + (b[5] - b[4]) * (b[5] - b[4]));
    // Coloured by kind (ANSYS, PrePoMax), each far from ember, which is
    // selection's alone: supports blue, moves violet, forces yellow (as
    // Abaqus/CAE's), pressures magenta, heat teal.
    auto colourOf = [](const QString &role) -> std::array<unsigned char, 3> {
        if (role == "support")
            return {70, 130, 220};
        if (role == "move")
            return {160, 110, 230};
        if (role == "force" || role == "moment")
            return {235, 200, 40};
        if (role == "heat")
            return {40, 180, 160};
        if (role == "poling")
            return {120, 200, 60};
        if (role == "material X")
            return {165, 105, 55};
        if (role == "material Y")
            return {215, 180, 130};
        return {210, 70, 170};  // pressure
    };
    const QString selected = selectedKey();
    vtkNew<vtkAppendPolyData> all, poled;
    for (const Marker &m : markers) {
        vtkSmartPointer<vtkPolyDataAlgorithm> source;
        // Both sources lie along +x; placed, turned onto the direction, sized.
        double start[3];
        double scale = m.role == "material Y" ? 0.6 * length : length;
        if (m.shape == Marker::Shape::Arrow) {
            vtkNew<vtkArrowSource> arrow;
            arrow->SetTipResolution(16);
            arrow->SetShaftResolution(12);
            arrow->SetShaftRadius(0.05);  // bolder than VTK's 0.03, to read at a glance
            arrow->SetTipRadius(0.13);
            arrow->SetTipLength(0.3);
            source = arrow;
            for (int k = 0; k < 3; ++k)
                start[k] = m.role == "poling" || m.role == "material X" ? m.at[k] - 0.5 * length * m.direction[k] : m.outward ? m.at[k] : m.at[k] - length * m.direction[k];
        } else if (m.shape == Marker::Shape::Line) {
            // As it lies: neither turned nor sized.
            vtkNew<vtkLineSource> line;
            line->SetPoint1(0, 0, 0);
            line->SetPoint2(m.to[0] - m.at[0], m.to[1] - m.at[1], m.to[2] - m.at[2]);
            vtkNew<vtkTubeFilter> tube;
            tube->SetInputConnection(line->GetOutputPort());
            tube->SetRadius(0.012 * length);
            tube->SetNumberOfSides(8);
            source = tube;
            scale = 1;
            for (int k = 0; k < 3; ++k)
                start[k] = m.at[k];
        } else if (m.shape == Marker::Shape::Turn) {
            // Three quarters of a ring about +x with a tip, off the faces.
            source = turnSource();
            for (int k = 0; k < 3; ++k)
                start[k] = m.at[k] + (m.outward ? 0.25 : -0.25) * length * m.direction[k];
        } else {
            vtkNew<vtkConeSource> cone;
            cone->SetResolution(16);
            cone->SetHeight(0.3);
            cone->SetRadius(0.1);
            cone->SetCenter(-0.15, 0, 0);  // its tip at the origin
            source = cone;
            for (int k = 0; k < 3; ++k)
                start[k] = m.at[k];
        }
        vtkNew<vtkTransform> place;
        place->Translate(start);
        // Turned from +x onto the direction, about their cross product.
        const bool lies = m.shape == Marker::Shape::Line;
        const double d[3] = {lies ? 1 : m.direction[0], m.direction[1], m.direction[2]};
        const double cross[3] = {0, -d[2], d[1]};
        const double sine = std::sqrt(cross[1] * cross[1] + cross[2] * cross[2]);
        const double angle = std::atan2(sine, d[0]) * 180 / 3.14159265358979323846;
        if (sine > 1e-12)
            place->RotateWXYZ(angle, cross[0], cross[1], cross[2]);
        else if (d[0] < 0)
            place->RotateWXYZ(180, 0, 0, 1);
        place->Scale(scale, scale, scale);
        vtkNew<vtkTransformPolyDataFilter> placed;
        placed->SetInputConnection(source->GetOutputPort());
        placed->SetTransform(place);
        placed->Update();
        auto piece = vtkSmartPointer<vtkPolyData>::New();
        piece->DeepCopy(placed->GetOutput());
        vtkNew<vtkUnsignedCharArray> colours;
        colours->SetName("colour");
        colours->SetNumberOfComponents(3);
        const std::array<unsigned char, 3> c =
            m.key == selected ? std::array<unsigned char, 3>{226, 92, 29} : colourOf(m.role);
        for (vtkIdType i = 0; i < piece->GetNumberOfPoints(); ++i)
            colours->InsertNextTypedTuple(c.data());
        piece->GetPointData()->SetScalars(colours);
        (m.role == "poling" || m.role == "material X" || m.role == "material Y" ? poled : all)->AddInputData(piece);
    }
    // The polings' go through their solids: drawn over all, else never seen.
    for (const bool over : {false, true}) {
        vtkAppendPolyData *pieces = over ? poled : all;
        if (pieces->GetNumberOfInputConnections(0) == 0)
            continue;
        pieces->Update();
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputConnection(pieces->GetOutputPort());
        mapper->SetScalarModeToUsePointData();
        mapper->SetColorModeToDirectScalars();
        vtkNew<vtkActor> actor;
        actor->SetMapper(mapper);
        actor->PickableOff();  // a click goes through to the face under it
        (over ? m_polingActor : m_markersActor) = actor;
        actor->Register(nullptr);
        if (m_layouts->currentIndex() == 0 && m_lookView.empty())
            (over ? m_over : m_renderer)->AddActor(actor);
    }
    m_view->renderWindow()->Render();
}

void MainWindow::startEdgePick(LoadForm *form)
{
    endEdgePick();
    if (m_mesh.points.empty())
        return;
    m_edgeFor = form;
    showEdgesToPick();
    statusBar()->showMessage(tr("Click an edge of the model: the direction is along it. Another direction "
                                "in the form leaves it."));
}

void MainWindow::startLandmarkPick(CompareForm *form, const QString &name)
{
    endEdgePick();
    if (m_mesh.points.empty())
        return;
    m_layouts->setCurrentIndex(0);  // asked for after a run, when the results show: only the model is clicked
    m_landmarkFor = form;
    showEdgesToPick();
    statusBar()->showMessage(tr("Click %1 on the part: a corner, a round edge for its center, or a place on a face").arg(name));
}

void MainWindow::pickLandmarkAt(const QPoint &at)
{
    const double k = m_view->devicePixelRatioF();
    auto drawn = [&](const double *p) {
        m_renderer->SetWorldPoint(p[0], p[1], p[2], 1);
        m_renderer->WorldToDisplay();
        double d[3];
        m_renderer->GetDisplayPoint(d);
        return std::array<double, 3>{d[0] / k, m_view->height() - d[1] / k, d[2]};
    };
    std::array<double, 3> place{};
    QString what;
    if (const auto named = mesh::cornerOrCenter(m_geometryEdges, {double(at.x()), double(at.y())}, 8, drawn)) {
        place = named->at;
        what = named->center ? tr("the center of edge %1").arg(named->edge) : tr("a corner");
    } else if (const int face = faceAt(at, &place); face > 0) {
        what = tr("a place on face %1").arg(face);
    } else {
        statusBar()->showMessage(tr("Nothing of the part there: click a corner, a round edge or a face"));
        return;  // still waiting
    }
    CompareForm *form = m_landmarkFor;
    const QString name = form->landmarkWanted();
    endEdgePick();
    form->setLandmark(place);
    statusBar()->showMessage(tr("%1 is %2").arg(name, what), 4000);
}

void MainWindow::showEdgesToPick()
{
    if (!m_geometryEdges)
        m_geometryEdges = mesh::geometryEdges(m_mesh);
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(m_geometryEdges);
    mapper->ScalarVisibilityOff();
    // Over the faces, so every edge can be seen and clicked.
    mapper->SetRelativeCoincidentTopologyLineOffsetParameters(-2, -2);
    vtkNew<vtkActor> actor;
    actor->SetMapper(mapper);
    actor->GetProperty()->SetColor(0.96, 0.96, 0.98);
    actor->GetProperty()->SetLineWidth(3);
    actor->GetProperty()->LightingOff();
    actor->PickableOff();
    m_edgesPickActor = actor;
    actor->Register(nullptr);
    m_renderer->AddActor(actor);
    m_view->renderWindow()->Render();
}

void MainWindow::pickEdgeAt(const QPoint &at)
{
    if (!m_edgeFor) {
        endEdgePick();
        return;
    }
    // The edges' segments where they are drawn, in the view's pixels (Qt's:
    // y down), as onScreen in the walkthrough finds them.
    vtkDataArray *edge = m_geometryEdges->GetCellData()->GetArray("edge");
    std::vector<std::array<double, 4>> drawn;
    std::vector<int> edgeOf;
    const double k = m_view->devicePixelRatioF();
    auto toView = [&](const double *p, double &x, double &y) {
        m_renderer->SetWorldPoint(p[0], p[1], p[2], 1);
        m_renderer->WorldToDisplay();
        double d[3];
        m_renderer->GetDisplayPoint(d);
        x = d[0] / k;
        y = m_view->height() - d[1] / k;
    };
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; c < m_geometryEdges->GetNumberOfCells(); ++c) {
        m_geometryEdges->GetCellPoints(c, ids);
        std::array<double, 4> s;
        toView(m_geometryEdges->GetPoint(ids->GetId(0)), s[0], s[1]);
        toView(m_geometryEdges->GetPoint(ids->GetId(1)), s[2], s[3]);
        drawn.push_back(s);
        edgeOf.push_back(int(edge->GetComponent(c, 0)));
    }
    const int picked = nearestEdge(drawn, edgeOf, at.x(), at.y(), 10);
    if (picked == 0) {
        statusBar()->showMessage(tr("No edge there: click on one of the lines drawn."));
        return;
    }
    LoadForm *form = m_edgeFor;
    endEdgePick();
    form->setEdge(picked);
    statusBar()->showMessage(tr("Edge %1 picked").arg(picked), 4000);
}

void MainWindow::endEdgePick()
{
    m_edgeFor = nullptr;
    m_landmarkFor = nullptr;
    if (!m_edgesPickActor)
        return;
    m_renderer->RemoveActor(m_edgesPickActor);
    m_edgesPickActor->UnRegister(nullptr);
    m_edgesPickActor = nullptr;
    statusBar()->clearMessage();
    m_view->renderWindow()->Render();
}

} // namespace gf::gui
