#include "core/ProcessTree.h"
#include "gui/MainWindow.h"
#include "core/StudyLengths.h"
#include "core/TestCurve.h"
#include "gui/CurvePlot.h"
#include "gui/Legend.h"
#include "gui/FlowForm.h"
#include "gui/LoadForm.h"
#include "gui/Markers.h"
#include "gui/Style.h"

#include "core/ApplicationInfo.h"
#include "core/Job.h"
#include "core/LoadChoice.h"
#include "core/MaterialCard.h"
#include "core/StudyEdit.h"
#include "mesh/Surface.h"
#include "core/StudyOutline.h"
#include "core/StudyRun.h"
#include "core/Toolkit.h"
#include "mesh/Groups.h"
#include "mesh/GroupsFile.h"
#include "mesh/Mesher.h"
#include "mesh/Quality.h"

#include <QAction>
#include <QCheckBox>
#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QSaveFile>
#include <QSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QInputDialog>
#include <QMenu>
#include <QMenuBar>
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
#include <QSettings>
#include <QTimer>
#include <QTableWidget>
#include <QMouseEvent>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>
#include <array>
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
#include <vtkColorTransferFunction.h>
#include <vtkPointData.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkScalarBarActor.h>
#include <vtkObjectFactory.h>
#include <vtkDoubleArray.h>
#include <vtkCellPicker.h>
#include <vtkIdList.h>
#include <vtkCellArray.h>
#include <vtkPoints.h>
#include <vtkStaticCellLocator.h>
#include <vtkCellData.h>
#include <vtkUnsignedCharArray.h>
#include <vtkPolyData.h>
#include <vtkTextRenderer.h>
#include <vtkCommand.h>
#include <vtkTextProperty.h>

#include <QProcess>
#include <QStandardPaths>

namespace gf::gui {

namespace {

QIcon icon(const QString &name) { return QIcon(":/icons/" + name + ".svg"); }

// GridForge's identity (David, 2026-11-17): ParaView's layout, but its own
// colours, so the two are told apart at a glance. Ember orange for the
// accent (the banner, selections, the selected tab's line: gui/Style),
// dark graphite for the view.
// A shade lighter than first (David, 2026-11-18; was 0.105 to 0.305).
const double graphiteBottom[3] = {0.180, 0.188, 0.200};
const double graphiteTop[3] = {0.400, 0.412, 0.431};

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

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(core::applicationName());  // the name alone, as FreeCAD and ParaView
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
    // The one next step, across the top of the view (as TenSense's banner).
    m_banner = new QLabel(centre);
    m_banner->setObjectName(QStringLiteral("nextStep"));
    m_banner->setAutoFillBackground(true);
    QPalette bannerColours = m_banner->palette();
    bannerColours.setColor(QPalette::Window, ember);
    bannerColours.setColor(QPalette::WindowText, Qt::white);
    m_banner->setPalette(bannerColours);
    m_banner->setMargin(7);
    QFont bannerFont = m_banner->font();
    bannerFont.setPointSizeF(bannerFont.pointSizeF() * 1.08);
    bannerFont.setWeight(QFont::DemiBold);
    m_banner->setFont(bannerFont);
    m_banner->setWordWrap(true);
    column->addWidget(m_banner);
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

    buildDocks();
    buildActions();

    m_progress = new QProgressBar(this);
    m_progress->setObjectName(QStringLiteral("jobProgress"));
    m_progress->setRange(0, 100);
    m_progress->setMaximumWidth(160);
    m_progress->setVisible(false);
    statusBar()->addPermanentWidget(m_progress);
    m_units = new QLabel(this);
    m_units->setObjectName(QStringLiteral("units"));
    statusBar()->addPermanentWidget(m_units);
    connect(&m_runner, &core::JobRunner::line, this, &MainWindow::onJobLine);
    connect(&m_runner, &core::JobRunner::finished, this, &MainWindow::onJobFinished);
    statusBar()->showMessage(tr("Open a study (File, Open Study)"));

    connect(&m_meshWatch, &QFutureWatcher<MeshDone>::finished, this, &MainWindow::onMeshed);
    connect(&m_resultsWatch, &QFutureWatcher<ResultsRead>::finished, this, &MainWindow::onResultsRead);
    connect(&m_compareWatch, &QFutureWatcher<ComparisonsDone>::finished, this, &MainWindow::onCompared);
    connect(&m_meshRun, &core::MeshRun::finished, this, &MainWindow::onMeshRunEnded);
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
    if (m_status) {
        m_status->disconnect(this);
        m_status->kill();
        m_status->waitForFinished(2000);
    }
    if (m_rest) {
        // The study's other steps stopped as Stop stops them, the toolkit
        // given its time to end (toolkits spec 5).
        m_rest->disconnect(this);
        core::askToStop(*m_rest);
        if (!m_rest->waitForFinished(15000))
            m_rest->kill();
        m_rest->waitForFinished(1000);
    }
    m_meshWatch.disconnect(this);
    m_meshWatch.waitForFinished();
    m_resultsWatch.disconnect(this);
    m_resultsWatch.waitForFinished();
    m_compareWatch.disconnect(this);
    m_compareWatch.waitForFinished();
    for (vtkObject *o : std::initializer_list<vtkObject *>{m_meshActor, m_edgesActor, m_resultsActor, m_scalarBar})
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
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *now, QTreeWidgetItem *) {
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
    });

    // A step under Runs: Run Again, from its own menu too.
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, [this](const QPoint &at) {
        QTreeWidgetItem *item = m_tree->itemAt(at);
        if (!item || item->data(0, Qt::UserRole + 1).toString() != "run")
            return;
        m_tree->setCurrentItem(item);
        QMenu menu(this);
        menu.addAction(m_runAgain);
        menu.exec(m_tree->viewport()->mapToGlobal(at));
    });

    m_properties = new QWidget(this);
    m_properties->setObjectName(QStringLiteral("properties"));
    m_propertyForm = new QFormLayout(m_properties);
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
        for (QTreeWidgetItemIterator it(m_tree); *it && !key.isEmpty(); ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == key) {
                m_tree->setCurrentItem(*it);
                break;
            }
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
    QDockWidget *job = dock(this, tr("Job"), "jobDock", m_job);
    QDockWidget *stepsDock = dock(this, tr("Steps"), "stepsDock", steps);
    QDockWidget *deck = dock(this, tr("Deck"), "deckDock", m_deck);
    m_curvePlot = new CurvePlot(this);
    QDockWidget *compare = dock(this, tr("Measured against Predicted"), "compareDock", m_curvePlot);
    addDockWidget(Qt::BottomDockWidgetArea, messages);
    tabifyDockWidget(messages, job);
    tabifyDockWidget(job, stepsDock);
    tabifyDockWidget(stepsDock, deck);
    tabifyDockWidget(deck, compare);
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
        if (geometry.isEmpty())
            return;
        const QString folder =
            QFileDialog::getExistingDirectory(this, tr("An empty folder for the study"), QFileInfo(geometry).absolutePath());
        if (!folder.isEmpty())
            newStudy(geometry, folder);
    });
    QAction *reload = file->addAction(icon("pqReloadFile"), tr("&Reload"));
    reload->setObjectName(QStringLiteral("reloadStudy"));
    connect(reload, &QAction::triggered, this, [this] {
        if (!m_study.folder.isEmpty())
            openStudy(m_study.folder);
    });
    file->addSeparator();
    file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);

    QMenu *view = menuBar()->addMenu(tr("&View"));
    for (QDockWidget *d : findChildren<QDockWidget *>())
        view->addAction(d->toggleViewAction());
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
    m_addMaterial = studyMenu->addAction(tr("Add Material..."));
    m_addMaterial->setObjectName(QStringLiteral("addMaterial"));
    m_addMaterial->setToolTip(tr("A material from a FreeCAD card or its values, or a hyperfoam by its terms, for a group of solids"));
    connect(m_addMaterial, &QAction::triggered, this, &MainWindow::showMaterialForm);
    m_addStep = studyMenu->addAction(tr("Add Step..."));
    m_addStep->setObjectName(QStringLiteral("addStep"));
    m_addStep->setToolTip(tr("A static or buckling step after the last; what a step changes stays for the next, "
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
    m_compareTest->setToolTip(tr("A test's curve, as TenSense analysed it, beside the run's"));
    connect(m_compareTest, &QAction::triggered, this, [this] { showCompareForm(); });
    menuBar()->addMenu(tr("&Mesh"));
    QMenu *run = menuBar()->addMenu(tr("&Run"));
    menuBar()->addMenu(tr("R&esults"));
    menuBar()->addMenu(tr("&Help"));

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
        if (const QString id = chosenRun(); !id.isEmpty())
            runRest({id});
    });
    m_refine = run->addAction(tr("Re&fine by Error..."));
    m_refine->setObjectName(QStringLiteral("refine"));
    m_refine->setToolTip(tr("Mesh the study again by its last solve's stress error, a finer mesh and a solve on it "
                            "added each pass, until every node is under the target or the peak settles "
                            "(gf-study refine)"));
    connect(m_refine, &QAction::triggered, this, [this] {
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
    m_stopAction = run->addAction(icon("pqCancel"), tr("&Stop"));
    m_stopAction->setObjectName(QStringLiteral("stop"));
    m_stopAction->setToolTip(tr("Stop the meshing, or the solve, or the study's other steps (their files are kept)"));
    connect(m_stopAction, &QAction::triggered, this, [this] {
        if (m_meshRun.running()) {
            m_meshRun.stop();
        } else if (m_rest) {
            // gf-study asks its toolkit to stop, as the window's own run does.
            m_restStopped = true;
            core::askToStop(*m_rest);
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
    }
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
    results->addWidget(new QLabel(tr(" Colour by: "), this));
    m_colourBy = new QComboBox(this);
    m_colourBy->setObjectName(QStringLiteral("colourBy"));
    m_colourBy->setMinimumContentsLength(22);
    // Its width set, not grown to the longest field's name (shown whole in
    // its list), so the row over the view is not squeezed.
    m_colourBy->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    connect(m_colourBy, &QComboBox::currentTextChanged, this, [this] { showIncrement(m_increment); });
    results->addWidget(m_colourBy);
    m_rescale = results->addAction(icon("pqResetRange"), tr("Rescale to data range"));
    m_rescale->setObjectName(QStringLiteral("rescale"));
    connect(m_rescale, &QAction::triggered, this, [this] { showIncrement(m_increment); });
    // The deformed shape, as ParaView's Warp By Vector: true scale first.
    results->addWidget(new QLabel(tr(" Deform \u00d7 "), this));
    m_deform = new QDoubleSpinBox(this);
    m_deform->setObjectName(QStringLiteral("deformFactor"));
    m_deform->setRange(0, 1e7);
    m_deform->setDecimals(2);
    m_deform->setValue(1);
    m_deform->setToolTip(tr("The displacements times this: 1 is true scale, 0 the undeformed shape"));
    m_deform->setEnabled(false);
    connect(m_deform, &QDoubleSpinBox::valueChanged, this, [this] { showIncrement(m_increment); });
    results->addWidget(m_deform);
    m_autoDeform = results->addAction(icon("pqWarp"), tr("Exaggerate the deformation to see it"));
    m_autoDeform->setObjectName(QStringLiteral("autoDeform"));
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
    m_openParaView = results->addAction(icon("pqOpen"), tr("Open in ParaView"));
    m_openParaView->setObjectName(QStringLiteral("openInParaView"));
    m_openParaView->setToolTip(tr("Hand the results file to ParaView, for everything beyond a quick look"));
    connect(m_openParaView, &QAction::triggered, this, [this] {
        const QStringList cmd =
            paraviewCommand(m_results->path(), !QStandardPaths::findExecutable("paraview").isEmpty(),
                            !QStandardPaths::findExecutable("flatpak").isEmpty()
                                && QProcess::execute("flatpak", {"info", "org.paraview.ParaView"}) == 0);
        if (cmd.isEmpty())
            say(tr("ParaView was not found (neither paraview on PATH nor its Flatpak)"), Tone::Problem);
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
    m_deform->setValue(autoDeform(m_frame.length, m_frame.largestDisplacement));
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

void MainWindow::setCamera(double dx, double dy, double dz, double ux, double uy, double uz)
{
    vtkCamera *c = m_renderer->GetActiveCamera();
    c->SetFocalPoint(0, 0, 0);
    c->SetPosition(-dx, -dy, -dz);
    c->SetViewUp(ux, uy, uz);
    fitCamera();
    m_view->renderWindow()->Render();
}

void MainWindow::fitCamera()
{
    m_renderer->ResetCamera();
    const int *size = m_renderer->GetSize();
    if (size[0] < 2 || size[1] < 2)
        return;  // not drawn yet: VTK's reset alone
    vtkCamera *c = m_renderer->GetActiveCamera();
    // A few times: in perspective the near side of the box grows more than
    // the far as the camera nears, so its picture is centred and sized
    // again, each pass closer.
    for (int pass = 0; pass < 4; ++pass) {
        double b[6];
        m_renderer->ComputeVisiblePropBounds(b);
        if (b[0] > b[1])
            return;  // nothing shown
        double lo[2] = {1e300, 1e300}, hi[2] = {-1e300, -1e300};
        for (int i = 0; i < 8; ++i) {
            m_renderer->SetWorldPoint(b[i & 1], b[2 + ((i >> 1) & 1)], b[4 + ((i >> 2) & 1)], 1);
            m_renderer->WorldToDisplay();
            const double *d = m_renderer->GetDisplayPoint();
            for (int k = 0; k < 2; ++k) {
                lo[k] = std::min(lo[k], d[k]);
                hi[k] = std::max(hi[k], d[k]);
            }
        }
        const double share = std::max((hi[0] - lo[0]) / size[0], (hi[1] - lo[1]) / size[1]);
        if (!(share > 0))
            return;
        // The picture's middle moved to the view's: the camera slid
        // sideways, at the focal point's depth, by what that is in the world.
        double focal[3], position[3], from[4], to[4];
        c->GetFocalPoint(focal);
        c->GetPosition(position);
        m_renderer->SetWorldPoint(focal[0], focal[1], focal[2], 1);
        m_renderer->WorldToDisplay();
        const double depth = m_renderer->GetDisplayPoint()[2];
        m_renderer->SetDisplayPoint((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, depth);
        m_renderer->DisplayToWorld();
        std::copy_n(m_renderer->GetWorldPoint(), 4, from);
        m_renderer->SetDisplayPoint(size[0] / 2.0, size[1] / 2.0, depth);
        m_renderer->DisplayToWorld();
        std::copy_n(m_renderer->GetWorldPoint(), 4, to);
        if (from[3] != 0 && to[3] != 0)
            for (int k = 0; k < 3; ++k) {
                const double slide = from[k] / from[3] - to[k] / to[3];
                focal[k] += slide;
                position[k] += slide;
            }
        c->SetFocalPoint(focal);
        c->SetPosition(position);
        // Nearer, not a narrower lens (Zoom): the view angle stays as set.
        c->Dolly(0.9 / share);
        m_renderer->ResetCameraClippingRange();
    }
}

void MainWindow::say(const QString &message, Tone tone)
{
    // "Problem:" in words as well as red, for whoever cannot tell the colours.
    appendLine(m_messages, (tone == Tone::Problem ? QStringLiteral("Problem: ") : QString()) + message, tone);
    // Shortened to fit beside the units; the whole of it is in Messages.
    const int room = statusBar()->width() - m_units->sizeHint().width()
                     - (m_progress->isVisible() ? m_progress->width() : 0) - 48;
    statusBar()->showMessage(statusBar()->fontMetrics().elidedText(message, Qt::ElideRight, std::max(200, room)));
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
                        o["input:" + i->id] = i->file;
        }
        return o;
    };
    const bool keepMesh = !m_mesh.points.empty() && !m_meshPending && meshInputs(study) == meshInputs(m_study);
    const core::ResultsSeries keptMesh = m_mesh;
    const bool sameStudy = study.folder == m_study.folder;
    m_study = study;
    ++m_opening;
    m_meshProblem.clear();
    m_meshStopped = false;
    if (m_runner.running() && m_jobStudy == study.folder) {
        // Opened again (every Apply does) while its own solve runs: that
        // run is still this study's.
        m_runNumber = m_jobRun;
        m_toolkitName = m_jobToolkit;
    } else {
        m_runNumber = 0;
        m_toolkitName.clear();
    }
    m_outcome = WindowState::Outcome::None;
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
    m_step->clear();
    for (const core::AnalysisStep &s : m_study.setup.steps)
        m_step->addItem(s.name);
    m_units->setText(unitsText(m_study.setup.units));
    m_picked.clear();         // the faces picked were the last study's, or before this edit
    showProperties(nullptr);  // the study, until an item is selected
    setWindowTitle(QStringLiteral("%1 - %2").arg(core::applicationName(), QDir(m_study.folder).dirName()));
    say(tr("Opened %1").arg(m_study.folder));
    refreshRuns();
    // The same study opened again (every Apply does) with the same latest
    // results: they stay as shown, field, increment and shape, not read and
    // drawn again on the window's thread (review 2026-11-28: 0.4 to 1.6 s).
    const QString earlier = latestResults();
    const bool keepResults = sameStudy && !earlier.isEmpty() && earlier == m_results->path() &&
                             fileStamp(earlier) == m_resultsStamp;
    if (!keepResults) {
        // A read still on the worker keeps its own file, and is not taken.
        m_results = std::make_shared<ResultsFile>();
        m_frame = {};
        m_openWanted.clear();
        m_frameWanted = m_autoWanted = false;
        m_resultsStamp.clear();
        // Nothing of the last study's results stays on screen: its coloured
        // model, legend, increment, fields and curves (review 2026-11-28).
        for (vtkObject *o : std::initializer_list<vtkObject *>{m_resultsActor, m_scalarBar})
            if (o)
                o->UnRegister(nullptr);
        m_resultsActor = nullptr;
        m_scalarBar = nullptr;
        m_legendTitle = nullptr;
        m_legendPlaced.clear();
        m_caption = nullptr;
        m_resultEdges = nullptr;
        m_outline = nullptr;
        m_increments->clear();
        {
            const QSignalBlocker quiet(m_colourBy);
            m_colourBy->clear();
        }
        m_curvePlot->setCurves({}, {});
    }
    if (m_meshActor && !keepMesh) {
        m_meshActor->UnRegister(nullptr);
        m_meshActor = nullptr;
        m_edgesActor->UnRegister(nullptr);
        m_edgesActor = nullptr;
        m_surface = nullptr;
        m_drawn = nullptr;
        m_surfaceLocator = nullptr;
        m_hovered = 0;
    }
    m_layouts->setCurrentIndex(0);
    if (!earlier.isEmpty() && showResults(earlier, keepResults))
        m_layouts->setCurrentIndex(0);  // the model first; the results are a tab away
    if (keepMesh) {
        m_mesh = keptMesh;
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
        startMeshing();
    }
    if (m_runner.running() && jobIsThisStudys())
        setJobState(tr("running (run %1)").arg(m_jobRun));  // m_solveStep: set by run()
    updateActions();
    return true;
}

void MainWindow::showProperties(QTreeWidgetItem *item)
{
    endEdgePick();  // the form it was for is going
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
        m_propertyForm->addRow(value(tr("Select an item in the Study tree to see it here. Click a face of the "
                                        "mesh to pick it, Ctrl+click to pick more, and make them a group.")));
        return;
    }
    m_propertyForm->addRow(tr("Name"), value(item->text(0)));
    if (!item->text(1).isEmpty())
        m_propertyForm->addRow(tr("Value"), value(item->text(1)));
    m_propertyForm->addRow(tr("Kind"), value(item->data(0, Qt::UserRole + 1).toString()));

    // What can be edited: a field each, Apply and Reset as ParaView's.
    m_editKey = item->data(0, Qt::UserRole).toString();
    if (m_editKey.startsWith("group:")) {
        showGroupEditing(m_editKey.mid(6));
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
    if (!entry.isEmpty() && !entry.contains("gravity")) {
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
        edit->setPlaceholderText(f.hint);
        edit->setProperty("given", edit->text());
        connect(edit, &QLineEdit::textEdited, this, changed);
        connect(edit, &QLineEdit::returnPressed, this, &MainWindow::applyEdits);
        m_propertyForm->addRow(label, edit);
    }
    connect(apply, &QPushButton::clicked, this, &MainWindow::applyEdits);
    connect(reset, &QPushButton::clicked, this, [this] { showProperties(m_tree->currentItem()); });
    if (m_editKey.startsWith("step:"))
        showStepEditing(m_editKey.mid(5).toInt());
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
    // Two groups of faces; ccx's face-to-face penalty contact between them.
    QStringList faceGroups;
    for (const core::Group &g : m_study.setup.groups)
        if (!g.faces.empty())
            faceGroups << g.name;
    auto *dependent = new QComboBox(m_properties);
    dependent->setObjectName(QStringLiteral("contactDependent"));
    dependent->addItems(faceGroups);
    auto *independent = new QComboBox(m_properties);
    independent->setObjectName(QStringLiteral("contactIndependent"));
    independent->addItems(faceGroups);
    if (faceGroups.size() > 1)
        independent->setCurrentIndex(1);
    m_propertyForm->addRow(tr("Faces"), dependent);
    m_propertyForm->addRow(tr("Against"), independent);
    // Face to face (penalty: a stiffness, friction, tied) or mortar (hard
    // without a stiffness): ccx takes one kind in a deck.
    auto *method = new QComboBox(m_properties);
    method->setObjectName(QStringLiteral("contactMethod"));
    method->addItem(tr("Face to face"), QStringLiteral("face to face"));
    method->addItem(tr("Mortar"), QStringLiteral("mortar"));
    if (!m_study.setup.contacts.empty())
        method->setCurrentIndex(m_study.setup.contacts.front().mortar ? 1 : 0);
    m_propertyForm->addRow(tr("Method"), method);
    const bool metres = m_study.setup.units == core::Units::MetreNewtonSecond;
    const QString perLength = metres ? "Pa/m" : "MPa/mm";
    // Proposed: 50 times the first Young's modulus given in the study, ccx's
    // own rule for its penalty (5 to 50 times), per unit length.
    QString proposed;
    for (const core::Material &m : m_study.setup.materials)
        if (const auto e = m.values.find("YoungsModulus"); e != m.values.end() && proposed.isEmpty())
            proposed = QString::number(50 * e->second, 'g', 12);
    auto *stiffness = new QLineEdit(proposed, m_properties);
    stiffness->setObjectName(QStringLiteral("contactStiffness"));
    stiffness->setToolTip(tr("Contact pressure per length the faces go into each other; ccx advises 5 to 50 "
                             "times Young's modulus. Stiffer is closer to hard contact, and harder to solve."));
    m_propertyForm->addRow(tr("Stiffness (%1)").arg(perLength), stiffness);
    auto *friction = new QLineEdit(m_properties);
    friction->setObjectName(QStringLiteral("contactFriction"));
    friction->setPlaceholderText(tr("frictionless"));
    m_propertyForm->addRow(tr("Friction coefficient"), friction);
    // Tied: held together in tension too, and sideways by a stick slope
    // (ccx needs one for tied faces; friction means nothing to them).
    auto *tied = new QCheckBox(tr("Tied: held together, pulled as well as pushed"), m_properties);
    tied->setObjectName(QStringLiteral("contactTied"));
    m_propertyForm->addRow(QString(), tied);
    auto *stick = new QLineEdit(m_properties);
    stick->setObjectName(QStringLiteral("contactStickSlope"));
    stick->setToolTip(tr("The shear stress per length the tied faces slip by; as stiff as the stiffness holds them "
                         "sideways as firmly as across"));
    m_propertyForm->addRow(tr("Stick slope (%1)").arg(perLength), stick);
    auto setRowVisible = [this](QWidget *field, bool on) {
        field->setVisible(on);
        if (QWidget *label = m_propertyForm->labelForField(field))
            label->setVisible(on);
    };
    setRowVisible(stick, false);
    connect(method, &QComboBox::currentIndexChanged, this, [=] {
        const bool mortar = method->currentData().toString() == "mortar";
        if (mortar) {
            tied->setChecked(false);
            friction->clear();
            stiffness->clear();
            stiffness->setPlaceholderText(tr("hard: none goes into the other"));
        } else {
            stiffness->setPlaceholderText({});
        }
        setRowVisible(friction, !mortar);
        tied->setVisible(!mortar);
    });
    connect(tied, &QCheckBox::toggled, this, [=](bool on) {
        setRowVisible(friction, !on);
        setRowVisible(stick, on);
        if (on && stick->text().isEmpty())
            stick->setText(stiffness->text());
    });
    auto *about = new QLabel(tr("The mesh keeps solids that touch apart, a face each, so each side "
                                "has its own surface: mesh again, and pick each side's faces for its group."),
                             m_properties);
    about->setWordWrap(true);
    m_propertyForm->addRow(about);
    auto *apply = new QPushButton(icon("pqApply"), tr("Add contact"), m_properties);
    apply->setObjectName(QStringLiteral("applyContact"));
    m_propertyForm->addRow(apply);
    connect(apply, &QPushButton::clicked, this, [this, dependent, independent, method, stiffness, friction, tied, stick] {
        bool ok = false;
        core::Contact c;
        c.dependent = dependent->currentText();
        c.independent = independent->currentText();
        c.mortar = method->currentData().toString() == "mortar";
        c.stiffness = c.mortar && stiffness->text().trimmed().isEmpty() ? 0 : stiffness->text().trimmed().toDouble(&ok);
        if (!ok && !(c.mortar && stiffness->text().trimmed().isEmpty())) {
            say(tr("Cannot add the contact: the stiffness is a number"), Tone::Problem);
            return;
        }
        c.tied = tied->isChecked();
        if (c.tied) {
            c.stickSlope = stick->text().trimmed().toDouble(&ok);
            if (!ok) {
                say(tr("Cannot add the contact: tied faces need a stick slope, a number"), Tone::Problem);
                return;
            }
        } else if (!friction->text().trimmed().isEmpty()) {
            c.friction = friction->text().trimmed().toDouble(&ok);
            if (!ok) {
                say(tr("Cannot add the contact: the friction coefficient is a number, or blank"), Tone::Problem);
                return;
            }
        }
        QString error;
        if (!core::addContact(m_study.folder, c, &error)) {
            say(tr("Cannot add the contact: %1").arg(error), Tone::Problem);
            return;
        }
        say(tr("Contact between %1 and %2 added; the mesh keeps touching solids apart").arg(c.dependent, c.independent),
            Tone::Done);
        openStudy(m_study.folder);
        const QString key = QString("contact:%1").arg(m_study.setup.contacts.size() - 1);
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == key) {
                m_tree->setCurrentItem(*it);
                break;
            }
    });
}

void MainWindow::showStepEditing(int index)
{
    // A step renamed, moved among the others, or deleted with its loads.
    const int count = int(m_study.setup.steps.size());
    if (index < 0 || index >= count)
        return;
    const core::AnalysisStep step = m_study.setup.steps[index];
    auto *name = new QLineEdit(step.name, m_properties);
    name->setObjectName(QStringLiteral("stepRename"));
    m_propertyForm->addRow(tr("New name"), name);
    auto *buttons = new QWidget(m_properties);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *rename = new QPushButton(icon("pqApply"), tr("Rename"), buttons);
    rename->setObjectName(QStringLiteral("renameStep"));
    auto *up = new QPushButton(style()->standardIcon(QStyle::SP_ArrowUp), tr("Earlier"), buttons);
    up->setObjectName(QStringLiteral("stepEarlier"));
    up->setToolTip(tr("Before the step above it; what a step sets stays for the steps after it"));
    up->setEnabled(index > 0);
    auto *down = new QPushButton(style()->standardIcon(QStyle::SP_ArrowDown), tr("Later"), buttons);
    down->setObjectName(QStringLiteral("stepLater"));
    down->setToolTip(tr("After the step below it; what a step sets stays for the steps after it"));
    down->setEnabled(index + 1 < count);
    auto *remove = new QPushButton(icon("pqDelete"), tr("Delete step"), buttons);
    remove->setObjectName(QStringLiteral("deleteStep"));
    remove->setToolTip(count > 1 ? tr("The step and its own loads and supports") : tr("A study needs at least one step"));
    remove->setEnabled(count > 1);
    row->addWidget(rename);
    row->addWidget(up);
    row->addWidget(down);
    row->addWidget(remove);
    row->addStretch();
    m_propertyForm->addRow(buttons);

    // The study opened again, and the step selected where it is now.
    auto reopenAt = [this](int at) {
        openStudy(m_study.folder);
        const QString key = QString("step:%1").arg(at);
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == key) {
                m_tree->setCurrentItem(*it);
                break;
            }
    };
    auto doRename = [this, name, index, step, reopenAt] {
        const QString to = name->text().trimmed();
        if (to == step.name)
            return;
        QString error;
        if (!core::renameStep(m_study.folder, index, to, &error)) {
            say(tr("Cannot rename %1: %2").arg(step.name, error), Tone::Problem);
            return;
        }
        say(tr("Step %1 renamed %2").arg(step.name, to), Tone::Done);
        reopenAt(index);
    };
    connect(rename, &QPushButton::clicked, this, doRename);
    connect(name, &QLineEdit::returnPressed, this, doRename);
    auto doMove = [this, index, step, reopenAt](int to) {
        QString error;
        if (!core::moveStep(m_study.folder, index, to, &error)) {
            say(tr("Cannot move %1: %2").arg(step.name, error), Tone::Problem);
            return;
        }
        say(tr("Step %1 moved to place %2 of %3; what it sets now stays from there on")
                .arg(step.name)
                .arg(to + 1)
                .arg(m_study.setup.steps.size()),
            Tone::Done);
        reopenAt(to);
    };
    connect(up, &QPushButton::clicked, this, [doMove, index] { doMove(index - 1); });
    connect(down, &QPushButton::clicked, this, [doMove, index] { doMove(index + 1); });
    connect(remove, &QPushButton::clicked, this, [this, index, step] {
        QString error;
        if (!core::deleteStep(m_study.folder, index, &error)) {
            say(tr("Cannot delete %1: %2").arg(step.name, error), Tone::Problem);
            return;
        }
        QStringList own;
        if (const size_t n = step.loads.size())
            own << (n == 1 ? tr("1 load") : tr("%1 loads").arg(n));
        if (const size_t n = step.supports.size())
            own << (n == 1 ? tr("1 support") : tr("%1 supports").arg(n));
        say(own.isEmpty() ? tr("Step %1 deleted").arg(step.name)
                          : tr("Step %1 deleted, with its %2").arg(step.name, own.join(tr(" and "))),
            Tone::Done);
        openStudy(m_study.folder);
    });
}

void MainWindow::startMeshing()
{
    const std::vector<const core::StudyStep *> meshes = m_study.stepsOf("mesh");
    // GridForge's own mesher, or the Gmsh toolkit through the same worker
    // (gf-study mesh-worker runs it on a job folder beside the mesh file).
    if (meshes.empty() || (meshes.front()->by != "gridforge" && meshes.front()->by != "gmsh"))
        return;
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
        const core::ToolkitSet toolkits = core::findToolkits(
            core::shippedToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS));
        const core::Toolkit *t = toolkits.find(step.by);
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
    say(step.by == "gridforge" ? tr("Meshing %1...").arg(input->file) : tr("Meshing %1 with Gmsh...").arg(input->file));
    m_meshStepRun = step;
    m_meshFingerprint = fingerprint;
    m_meshRunFolder = core::nextRunFolder(m_study, step.id);
    if (!QFileInfo(m_meshRunFolder).isDir() || !QFileInfo(m_meshRunFolder).isWritable()) {
        m_meshRunFolder = m_meshFolder.path();
        m_meshFingerprint = {};
    }
    m_meshClock.start();
    m_meshRun.start(worker, file, parameters, QDir(m_meshRunFolder).filePath("mesh.vtu"));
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
    done.surface = mesh::outerSurface(done.mesh);
    done.edges = mesh::outerEdges(done.mesh);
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
    m_surface = done.surface;
    m_surfaceLocator = nullptr;
    // Drawn with three points of its own per triangle, coloured by point:
    // colours given per triangle (cell scalars) were not drawn at all on a
    // software GL (Mesa's llvmpipe, 2026-11-17) once the faces' own edges
    // were off. Triangle k drawn is triangle k of the surface, so a pick
    // still names its face.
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
        else if (line.startsWith("finite-volume case"))
            say(line, Tone::Detail);  // in the mesh's run folder, case/ (study spec 2.2)
    }
    updateActions();
    emit meshReady();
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
    openStudy(m_study.folder);
    // The same item selected again.
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == key) {
            m_tree->setCurrentItem(*it);
            break;
        }
}

void MainWindow::updateBanner()
{
    WindowState s;
    s.studyOpen = !m_study.folder.isEmpty();
    for (const core::StudyStep *i : m_study.stepsOf("input"))
        s.geometry = QFileInfo(i->file).fileName();
    s.meshing = m_meshPending;
    s.meshProblem = m_meshProblem;
    s.meshStopped = m_meshStopped;
    s.changedGroup = m_changedGroup;
    if (!m_mesh.points.empty())
        s.freecadGroups = freecadGroupsMissing();
    s.hasMaterial = !m_study.setup.assign.empty();
    s.flow = isFlow();
    if (s.flow) {
        s.hasInlet = !m_study.setup.steps.front().inlets.empty();
        s.hasOutlet = !m_study.setup.steps.front().outlets.empty();
    }
    s.hasSupport = !m_study.setup.supports.empty();
    s.hasLoad = false;
    for (const core::AnalysisStep &st : m_study.setup.steps) {
        s.hasSupport = s.hasSupport || !st.supports.empty();
        s.hasLoad = s.hasLoad || !st.loads.empty();
    }
    s.meshed = !m_mesh.points.empty();
    const std::vector<const core::StudyStep *> solves = m_study.stepsOf("solve");
    s.canSolve = !solves.empty();
    if (!m_toolkitName.isEmpty())
        s.toolkit = m_toolkitName;
    else if (!solves.empty())
        s.toolkit = solves.front()->by == "calculix"   ? QStringLiteral("CalculiX")
                    : solves.front()->by == "openfoam" ? QStringLiteral("OpenFOAM")
                                                       : solves.front()->by;
    s.running = m_runner.running() || (m_rest && m_restStudy == m_study.folder);
    s.run = m_runNumber;
    s.progress = m_progressText;
    s.percent = m_percent;
    s.outcome = m_outcome;
    m_banner->setText(nextStep(s));
}

void MainWindow::updateActions()
{
    const bool meshed = !m_mesh.points.empty();
    m_addFreecadGroups->setEnabled(meshed && !freecadGroupsFile().isEmpty());
    m_addMaterial->setEnabled(!m_study.folder.isEmpty());
    m_addStep->setEnabled(!m_study.folder.isEmpty());
    m_replaceGeometry->setEnabled(!m_study.folder.isEmpty());
    m_addContact->setEnabled(!m_study.folder.isEmpty());
    m_runAction->setEnabled(meshed && m_changedGroup.isEmpty() && !m_runner.running() && !m_rest
                            && !m_study.stepsOf("solve").empty());
    m_stopAction->setEnabled(m_runner.running() || m_meshRun.running() || m_rest);
    m_runAgain->setEnabled(!chosenRun().isEmpty() && !m_runner.running() && !m_meshRun.running() && !m_rest);
    m_refine->setEnabled(!m_study.stepsOf("solve").empty() && m_changedGroup.isEmpty() && !m_runner.running()
                         && !m_meshRun.running() && !m_rest);
    const bool results = m_results->timeCount() > 0;
    m_compareTest->setEnabled(results);
    for (QAction *a : m_vcr)
        a->setEnabled(results);
    m_colourBy->setEnabled(results);
    m_rescale->setEnabled(results);
    m_deform->setEnabled(results && m_results->canDeform());
    m_autoDeform->setEnabled(results && m_results->canDeform());
    m_openParaView->setEnabled(results);
    updateBanner();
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
    if (solves.empty() || m_mesh.points.empty() || m_runner.running())
        return;
    const core::StudyStep &step = *solves.front();

    // The toolkit, found by its manifest; the shipped adapters sit beside
    // the window's own program.
    const QString here = QCoreApplication::applicationDirPath();
    qputenv("PATH", core::pathWith(here, qEnvironmentVariable("PATH")).toLocal8Bit());
    const core::ToolkitSet toolkits = core::findToolkits(core::shippedToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS));
    QString why;
    const core::Toolkit *toolkit = core::readyToolkit(toolkits, "solve", step.parameters["kind"].toString("structural.static"), &why);
    if (!toolkit) {
        say(tr("Cannot run: %1").arg(why), Tone::Problem);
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
    if (!m_meshFile.isEmpty() && core::linkedFile(m_study, meshLink, &why) == m_meshFile) {
        core::HashCache hashes(m_study.folder);
        m_solveFingerprint = core::fingerprint(m_study, step, core::toolkitWho(*toolkit), &why, &hashes);
        hashes.save(nullptr);
    }
    m_solveClock.start();
    m_solveLog.clear();
    m_solveRepeatable = false;
    for (const core::ToolkitStage &stage : toolkit->stages)
        m_solveRepeatable = m_solveRepeatable || (stage.stage == "solve" && stage.repeatable);
    const QString folder = core::nextRunFolder(m_study, step.id);
    if (!core::writeSolveJob(folder, step.parameters["kind"].toString("structural.static"), setup,
                             m_study.setupJson, m_study.folder, m_mesh, &why)) {
        say(tr("Cannot run: %1").arg(why), Tone::Problem);
        return;
    }
    m_solveStep = step.id;
    m_toolkitName = toolkit->name;
    m_runNumber = QDir(folder).dirName().toInt();
    m_runFolder = folder;
    m_job->clear();
    appendLine(m_job, tr("Run %1 with %2, in %3").arg(m_runNumber).arg(toolkit->name, folder), Tone::Detail);
    if (auto *d = findChild<QDockWidget *>("jobDock")) {
        d->raise();
        resizeDocks({d}, {160}, Qt::Vertical);  // the view keeps its room
    }
    if (!m_runner.start(*toolkit, folder, &why)) {
        say(tr("Cannot run: %1").arg(why), Tone::Problem);
        return;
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
    say(tr("Solving with %1 (run %2)...").arg(toolkit->name).arg(m_runNumber));
    updateActions();
}

bool MainWindow::hasMoreSteps() const
{
    // The window meshes the first mesh step and solves the first solve;
    // a mesh or solve step after that solve is the rest of the study.
    bool afterSolve = false;
    for (const core::StudyStep &s : m_study.steps) {
        if (afterSolve && (s.kind == "mesh" || s.kind == "solve"))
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
    m_restRefine = false;
    startStudyProcess(arguments);
}

void MainWindow::refineStudy(double targetError)
{
    const QString target = QString::number(targetError, 'g', 6);
    appendLine(m_job,
               tr("Refined by its error, under %1 %, by gf-study refine --target-error %1 %2").arg(target, m_study.folder),
               Tone::Detail);
    say(tr("Refining the study by its error, under %1 %...").arg(target));
    m_restRefine = true;
    m_refineVerdict.clear();
    startStudyProcess({"refine", "--target-error", target, m_study.folder});
}

void MainWindow::startStudyProcess(const QStringList &arguments)
{
    // In a process, so the window keeps answering (tenet 7), its lines in
    // the Job dock.
    const QString program = qEnvironmentVariableIsSet("GF_STUDY")
                                ? qEnvironmentVariable("GF_STUDY")
                                : core::meshWorkerProgram(QCoreApplication::applicationDirPath(), GF_BUILT_STUDY);
    m_rest = new QProcess(this);
    m_rest->setProcessChannelMode(QProcess::MergedChannels);
    m_restStudy = m_study.folder;
    m_restLine.clear();
    m_restStopped = false;
    connect(m_rest, &QProcess::readyRead, this, [this] {
        QProcess *p = m_rest;
        while (p && p->canReadLine()) {
            const QString line = QString::fromUtf8(p->readLine()).trimmed();
            if (line.isEmpty())
                continue;
            const bool problem = line.startsWith("gf-study:");
            appendLine(m_job, line, problem ? Tone::Problem : Tone::Detail);
            if (line.startsWith("refine: stopped: "))
                m_refineVerdict = line.mid(int(qstrlen("refine: stopped: ")));
            // "<step>: <what>": a step's own lines lead the status bar, its
            // tool's (indented after the id) only the Job dock.
            const qsizetype colon = line.indexOf(": ");
            const bool detail = colon > 0 && line.mid(colon + 2).startsWith(' ');
            if (!detail && !problem && m_restStudy == m_study.folder) {
                m_restLine = line;
                m_progressText = line;
                updateBanner();
                statusBar()->showMessage(line);
            }
        }
    });
    connect(m_rest, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        onRestFinished(status == QProcess::NormalExit ? code : -1);
    });
    core::endsWithThisProcess(*m_rest);
    // In text mode: Windows ends gf-study's lines with "\r\n", read as "\n".
    m_rest->start(program, arguments, QIODevice::ReadWrite | QIODevice::Text);
    updateActions();
}

void MainWindow::refreshRuns()
{
    if (m_study.folder.isEmpty())
        return;
    if (m_status) {
        m_statusAgain = true;  // asked again when this answer is in
        return;
    }
    const QString program = qEnvironmentVariableIsSet("GF_STUDY")
                                ? qEnvironmentVariable("GF_STUDY")
                                : core::meshWorkerProgram(QCoreApplication::applicationDirPath(), GF_BUILT_STUDY);
    m_status = new QProcess(this);
    const QString folder = m_study.folder;
    connect(m_status, &QProcess::finished, this, [this, folder](int code, QProcess::ExitStatus) {
        QProcess *p = m_status;
        m_status = nullptr;
        const QString out = QString::fromUtf8(p->readAllStandardOutput());
        QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        if (err.isEmpty() && p->error() == QProcess::FailedToStart)
            err = tr("%1 cannot be started (%2)").arg(p->program(), p->errorString());
        p->deleteLater();
        if (folder == m_study.folder) {
            QTreeWidgetItem *runs = nullptr;
            for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
                if (m_tree->topLevelItem(i)->data(0, Qt::UserRole + 1).toString() == "runs")
                    runs = m_tree->topLevelItem(i);
            std::map<QString, QString> said;
            for (const QString &line : out.split('\n', Qt::SkipEmptyParts))
                said[line.section(": ", 0, 0)] = line.section(": ", 1);
            for (int k = 0; runs && k < runs->childCount(); ++k) {
                QTreeWidgetItem *item = runs->child(k);
                const auto found = said.find(item->text(0));
                const QString words = found != said.end() ? found->second
                                      : code != 0         ? tr("not known: %1").arg(err)
                                                          : tr("not known");
                item->setText(1, words);
                item->setToolTip(1, words);
                item->setToolTip(0, QStringLiteral("%1: %2").arg(item->text(0), words));
                // Up to date green, to run (not yet, out of date, after
                // another) amber, anything else (its state not taken) red:
                // the checklist's badges (StepState::words gives the words).
                const QString mark = words.startsWith("up to date") ? QStringLiteral("done")
                                     : words.startsWith("not run yet") || words.startsWith("out of date")
                                             || words.startsWith("runs after") || words.startsWith("run ")
                                         ? QStringLiteral("pending")
                                         : QStringLiteral("problem");
                const Tone tone = mark == "done" ? Tone::Done : mark == "pending" ? Tone::Warning : Tone::Problem;
                item->setData(0, Qt::UserRole + 2, mark);
                item->setIcon(0, badged(icon("pqRecentFile"), toneColour(tone)));
                // The name too, so the state is seen without finding the
                // badge (David, 2026-12-14); plain when up to date.
                item->setForeground(0, mark == "done" ? QBrush() : QBrush(toneColour(tone)));
                item->setForeground(1, mark == "done" ? QBrush() : QBrush(toneColour(tone)));
            }
            // A run row selected: Properties says its state as now, not as
            // before the run (a form holding what was typed is left alone).
            const QTreeWidgetItem *current = m_tree->currentItem();
            if (current && current->parent() == runs && !propertiesTakeInput())
                showProperties(m_tree->currentItem());
        }
        if (m_statusAgain) {
            m_statusAgain = false;
            refreshRuns();
        }
    });
    // Not started (gf-study not found): said on the rows as not known, as
    // a status that ended badly is, else they would say "checking..." for
    // good and no state would be asked again.
    connect(m_status, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && m_status)
            emit m_status->finished(-1, QProcess::CrashExit);
    });
    core::endsWithThisProcess(*m_status);
    m_status->start(program, {"status", folder}, QIODevice::ReadOnly | QIODevice::Text);  // "\r\n" read as "\n"
}

void MainWindow::onRestFinished(int exitCode)
{
    QProcess *p = m_rest;
    m_rest = nullptr;
    if (p) {
        const QString left = QString::fromUtf8(p->readAll()).trimmed();
        for (const QString &line : left.split('\n', Qt::SkipEmptyParts))
            appendLine(m_job, line, line.startsWith("gf-study:") ? Tone::Problem : Tone::Detail);
        p->deleteLater();
    }
    m_progressText.clear();
    const bool here = m_restStudy == m_study.folder;
    if (m_restRefine) {
        // Its passes are steps of study.json now: the study read again
        // (the mesh kept when what it is made from is unchanged).
        if (here)
            openStudy(m_study.folder);
        if (m_restStopped)
            say(tr("Refining stopped; the passes made are kept"), Tone::Warning);
        else if (exitCode != 0)
            say(tr("Refining failed (exit code %1): see the Job dock").arg(exitCode), Tone::Problem);
        else
            say(tr("Refined: %1").arg(m_refineVerdict), Tone::Done);
    } else if (m_restStopped)
        say(tr("The study's other steps stopped; what they made is kept"), Tone::Warning);
    else if (exitCode != 0)
        say(tr("The study's other steps failed (exit code %1): see the Job dock").arg(exitCode), Tone::Problem);
    else
        say(here ? tr("The study's other steps run") : tr("The other steps of %1 run").arg(m_restStudy), Tone::Done);
    refreshRuns();
    if (here) {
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
        m_solveLog << QString("        %1: %2 (%3)").arg(l.name).arg(l.value).arg(l.text);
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
        updateBanner();
        statusBar()->showMessage(tr("%1: %2").arg(m_toolkitName, l.text));
        break;
    case Type::Metric:
        appendLine(m_job, QString("        %1: %2 (%3)").arg(l.name).arg(l.value).arg(l.text), toneOf(l));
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
        const bool logged = log.open(QIODevice::WriteOnly) && log.write((m_solveLog.join('\n') + '\n').toUtf8()) >= 0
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
        setJobState(tr("solved (run %1)").arg(m_runNumber));
        say(tr("Run %1 solved: %2").arg(m_runNumber).arg(results), Tone::Done);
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
}

bool MainWindow::restoreLayout(const QSettings &settings)
{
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
    nameDocksOnce();
    return restored;
}

QStringList MainWindow::paraviewCommand(const QString &file, bool paraviewOnPath, bool flatpak)
{
    if (paraviewOnPath)
        return {"paraview", file};
    if (flatpak)
        return {"flatpak", "run", "--filesystem=" + QFileInfo(file).absolutePath(), "org.paraview.ParaView", file};
    return {};
}

namespace {

QString facesText(const std::vector<int> &faces)
{
    QStringList n;
    for (int f : faces)
        n << QString::number(f);
    return (faces.size() == 1 ? QStringLiteral("face ") : QStringLiteral("faces ")) + n.join(", ");
}

} // namespace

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
        }
    }
    return QMainWindow::eventFilter(watched, event);  // the view still gets it
}

int MainWindow::faceAt(const QPoint &at)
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
    // The pick, not a tree item, is what Properties shows now.
    const QSignalBlocker quiet(m_tree);
    m_tree->setCurrentItem(nullptr);
    m_tree->clearSelection();
    lightFaces(m_picked);
    showProperties(nullptr);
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
    m_propertyForm->addRow(tr("Group"), name);
    auto *buttons = new QWidget(m_properties);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *make = new QPushButton(icon("pqApply"), tr("Make group"), buttons);
    make->setObjectName(QStringLiteral("makeGroup"));
    // Plain: the form below is where the faces usually go, and its Apply
    // is the one lit.
    row->addWidget(make);
    row->addStretch();
    m_propertyForm->addRow(buttons);  // as Apply: its own width, on the left
    auto *hint = new QLabel(tr("Ctrl+click adds a face or takes it out; a click where there is no model lets "
                               "the pick go."),
                            m_properties);
    hint->setWordWrap(true);
    m_propertyForm->addRow(hint);
    connect(make, &QPushButton::clicked, this, &MainWindow::makeGroup);
    connect(name, &QLineEdit::returnPressed, this, &MainWindow::makeGroup);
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

bool MainWindow::isFlow() const
{
    return !m_study.setup.steps.empty() && m_study.setup.steps.front().kind == "flow";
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
        start.kind = FlowForm::Inlet, start.value = entry["speed"].toDouble();
    else if (key.startsWith("outlet:"))
        start.kind = FlowForm::Outlet, start.value = entry["pressure"].toDouble();
    else if (key.startsWith("symmetry:"))
        start.kind = FlowForm::Symmetry;
    auto *form = new FlowForm(start, m_properties);
    m_propertyForm->addRow(form);
    connect(form, &FlowForm::applyClicked, this, [this, form, key] { applyFlow(form, key); });
    connect(form, &FlowForm::removeClicked, this, [this, key] {
        const QString title = m_tree->currentItem() ? m_tree->currentItem()->text(0) : key;
        QString error;
        if (!core::removeItem(m_study.folder, key, &error)) {
            say(tr("Cannot delete: %1").arg(error), Tone::Problem);
            return;
        }
        say(tr("Deleted from study.json: %1").arg(title), Tone::Done);
        openStudy(m_study.folder);
    });
}

void MainWindow::applyFlow(FlowForm *form, const QString &key)
{
    QString group;
    if (key.isEmpty()) {
        auto *name = m_properties->findChild<QLineEdit *>(QStringLiteral("groupName"));
        group = name && !name->text().trimmed().isEmpty() ? name->text().trimmed() : groupFor(m_picked);
    } else
        group = core::itemEntry(m_study.setupJson, key)["group"].toString();
    QString error, made;
    const QJsonObject entry = form->entry(group, &error);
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
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == now) {
            m_tree->setCurrentItem(*it);
            say(tr("%1 in study.json: %2, %3")
                    .arg(key.isEmpty() ? tr("Added") : tr("Applied"), (*it)->text(0), (*it)->text(1)),
                Tone::Done);
            break;
        }
}

void MainWindow::showLoadForm(const QString &key, const QJsonObject &entry)
{
    if (isFlow()) {
        showFlowForm(key, entry);
        return;
    }
    // The faces it acts on: the picked ones, or its group's.
    std::vector<int> faces = m_picked;
    if (!key.isEmpty()) {
        const core::Group *g = m_study.setup.group(entry["group"].toString());
        faces = g ? g->faces : std::vector<int>{};
        lightFaces(faces);
    }
    std::sort(faces.begin(), faces.end());
    LoadForm::Context context;
    const bool metres = m_study.setup.units == core::Units::MetreNewtonSecond;
    context.length = metres ? "m" : "mm";
    context.stress = metres ? "Pa" : "MPa";
    for (const core::AnalysisStep &st : m_study.setup.steps)
        context.steps << st.name;
    context.firstFace = faces.empty() ? 0 : faces.front();
    vtkSmartPointer<vtkPolyData> surface = m_surface;
    context.normal = [surface, faces](QString *problem) -> std::optional<core::Vec3> {
        if (!surface || faces.empty()) {
            if (problem)
                *problem = faces.empty() ? QString("no faces") : QString("the mesh is not made yet");
            return std::nullopt;
        }
        const auto n = mesh::outwardNormal(surface, faces, problem);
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
    // Where it is, or where a new one goes: the step chosen in the Steps
    // dock, else the first.
    QString place = QString("step:%1").arg(std::max(0, m_steps ? m_steps->currentColumn() : 0));
    if (key.startsWith("support:"))
        place = key.count(':') == 1 ? QString("supports") : "step:" + key.section(':', 1, 1);
    else if (key.startsWith("load:"))
        place = "step:" + key.section(':', 1, 1);
    const core::LoadChoice start = core::choiceOf(entry, key.startsWith("support:"));
    auto *form = new LoadForm(context, start, place, m_properties);
    m_propertyForm->addRow(form);
    connect(form, &LoadForm::applyClicked, this, [this, form, key] { applyLoad(form, key); });
    connect(form, &LoadForm::edgeWanted, this, [this, form] { startEdgePick(form); });
    connect(form, &LoadForm::removeClicked, this, [this, key] {
        const QString title = m_tree->currentItem() ? m_tree->currentItem()->text(0) : key;
        QString error;
        if (!core::removeItem(m_study.folder, key, &error)) {
            say(tr("Cannot delete: %1").arg(error), Tone::Problem);
            return;
        }
        say(tr("Deleted from study.json: %1").arg(title), Tone::Done);
        openStudy(m_study.folder);
    });
}

void MainWindow::applyLoad(LoadForm *form, const QString &key)
{
    const QString problem = form->problem();
    if (!problem.isEmpty()) {
        say(tr("Cannot apply: %1").arg(problem), Tone::Problem);
        return;
    }
    core::LoadChoice choice = form->choice();
    QString error, made;
    if (key.isEmpty()) {
        // New, on the picked faces: their group, made first if need be.
        auto *name = m_properties->findChild<QLineEdit *>(QStringLiteral("groupName"));
        choice.group = name && !name->text().trimmed().isEmpty() ? name->text().trimmed() : groupFor(m_picked);
    }
    const QJsonObject entry = core::entryOf(choice, &error);
    if (entry.isEmpty()) {
        say(tr("Cannot apply: %1").arg(error), Tone::Problem);
        return;
    }
    if (key.isEmpty() && !m_study.setup.group(choice.group)) {
        if (!core::addFaceGroup(m_study.folder, choice.group, m_picked, &error, signaturesOf(m_picked))) {
            say(tr("Cannot make the group: %1").arg(error), Tone::Problem);
            return;
        }
        made = choice.group;
    } else if (key.isEmpty() && groupFor(m_picked) != choice.group) {
        say(tr("Cannot apply: there is a group named %1 already, of other faces").arg(choice.group), Tone::Problem);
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
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == now) {
            m_tree->setCurrentItem(*it);
            say(tr("%1 in study.json: %2, %3")
                    .arg(key.isEmpty() ? tr("Added") : tr("Applied"), (*it)->text(0), (*it)->text(1)),
                Tone::Done);
            break;
        }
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
    // A group's name changed (followed wherever the study uses it), or the
    // group deleted if nothing does.
    auto *name = new QLineEdit(group, m_properties);
    name->setObjectName(QStringLiteral("groupRename"));
    m_propertyForm->addRow(tr("New name"), name);
    auto *buttons = new QWidget(m_properties);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *rename = new QPushButton(icon("pqApply"), tr("Rename"), buttons);
    rename->setObjectName(QStringLiteral("renameGroup"));
    auto *remove = new QPushButton(icon("pqDelete"), tr("Delete group"), buttons);
    remove->setObjectName(QStringLiteral("deleteGroup"));
    remove->setToolTip(tr("Only a group no support, load or material uses"));
    row->addWidget(rename);
    row->addWidget(remove);
    row->addStretch();
    m_propertyForm->addRow(buttons);
    // A finer mesh on a group of faces (the mesh step's "refine"): its
    // largest element there; empty, as the rest of the mesh.
    const core::Group *faceGroup = m_study.setup.group(group);
    const std::vector<const core::StudyStep *> meshes = m_study.stepsOf("mesh");
    if (faceGroup && !faceGroup->faces.empty() && !meshes.empty()
        && (meshes.front()->by == "gridforge" || meshes.front()->by == "gmsh")) {
        const QJsonValue now = meshes.front()->parameters["refine"].toObject()[group];
        const QString unit = m_study.setup.units == core::Units::MillimetreNewtonSecond ? "mm" : "m";
        auto *finer = new QLineEdit(now.isDouble() ? QString::number(now.toDouble()) : QString(), m_properties);
        finer->setObjectName(QStringLiteral("finerMesh"));
        finer->setPlaceholderText(tr("as the rest of the mesh"));
        finer->setToolTip(tr("The largest element on this group's faces, finer than the rest of the mesh"));
        auto *finerRow = new QWidget(m_properties);
        auto *finerLayout = new QHBoxLayout(finerRow);
        finerLayout->setContentsMargins(0, 0, 0, 0);
        finerLayout->addWidget(finer);
        finerLayout->addWidget(new QLabel(unit, finerRow));
        auto *setFiner = new QPushButton(icon("pqApply"), tr("Set"), finerRow);
        setFiner->setObjectName(QStringLiteral("applyFinerMesh"));
        finerLayout->addWidget(setFiner);
        m_propertyForm->addRow(tr("Mesh finer here"), finerRow);
        auto doFiner = [this, finer, group, unit] {
            bool ok = true;
            const QString text = finer->text().trimmed();
            const double size = text.isEmpty() ? 0 : text.toDouble(&ok);
            QString error;
            if (!ok || !core::setFinerMesh(m_study.folder, group, size, &error)) {
                say(tr("Cannot mesh %1 finer: %2").arg(group, ok ? error : tr("%1 is not a size").arg(text)),
                    Tone::Problem);
                return;
            }
            say(size > 0 ? tr("%1 meshed finer: %2 %3").arg(group, QString::number(size), unit)
                         : tr("%1 meshed as the rest").arg(group),
                Tone::Done);
            openStudy(m_study.folder);
            for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
                if ((*it)->data(0, Qt::UserRole).toString() == "group:" + group) {
                    m_tree->setCurrentItem(*it);
                    break;
                }
        };
        connect(setFiner, &QPushButton::clicked, this, doFiner);
        connect(finer, &QLineEdit::returnPressed, this, doFiner);
    }
    // Faces no longer those it was made on: said, and kept as they are
    // now only when asked (study spec 4.2).
    if (const core::Group *g = m_study.setup.group(group)) {
        const QString changed = mesh::faceChange(*g, m_mesh, m_study.setup.units);
        if (!changed.isEmpty()) {
            // The same faces, numbered anew on this geometry (exactly one
            // face matches each one's signature): offered, never done
            // unasked. When every changed face is found so, keeping the
            // faces "as they are now" would put the group on whatever face
            // has its old number: not offered then.
            const mesh::FaceFollowing following = mesh::followFaces(*g, m_mesh);
            const bool allFound = !following.moved.empty() && following.lost.empty();
            if (!allFound) {
                auto *why = new QLabel(changed, m_properties);
                why->setObjectName(QStringLiteral("facesChanged"));
                why->setWordWrap(true);
                QPalette p = why->palette();
                p.setColor(QPalette::WindowText, toneColour(Tone::Problem));
                why->setPalette(p);
                m_propertyForm->addRow(tr("Faces"), why);
            }
            if (!following.moved.empty()) {
                QStringList moves;
                for (const auto &[from, to] : following.moved)
                    moves << tr("face %1 is face %2 now").arg(from).arg(to);
                auto *same = new QLabel(tr("The same faces, numbered anew: %1 (kind, area and centre as they were)")
                                            .arg(moves.join(", ")),
                                        m_properties);
                same->setObjectName(QStringLiteral("facesFollow"));
                same->setWordWrap(true);
                m_propertyForm->addRow(QString(), same);
                auto *follow = new QPushButton(icon("pqApply"), tr("Follow them to their new numbers"), m_properties);
                follow->setObjectName(QStringLiteral("followFaces"));
                m_propertyForm->addRow(follow);
                const std::map<int, int> moved = following.moved;
                connect(follow, &QPushButton::clicked, this, [this, group, moved] {
                    QString error;
                    if (!core::moveGroupFaces(m_study.folder, group, moved, &error)) {
                        say(tr("Cannot follow the faces: %1").arg(error), Tone::Problem);
                        return;
                    }
                    QStringList moves;
                    for (const auto &[from, to] : moved)
                        moves << tr("%1 to %2").arg(from).arg(to);
                    say(tr("Group %1 followed its faces to their new numbers: %2").arg(group, moves.join(", ")), Tone::Done);
                    openStudy(m_study.folder);
                    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
                        if ((*it)->data(0, Qt::UserRole).toString() == "group:" + group) {
                            m_tree->setCurrentItem(*it);
                            break;
                        }
                });
            }
            auto *keep = new QPushButton(icon("pqApply"), tr("Keep the faces as they are now"), m_properties);
            keep->setObjectName(QStringLiteral("keepFaces"));
            keep->setVisible(!allFound);
            if (allFound)
                keep->setEnabled(false);
            keep->setToolTip(tr("Sign the group's faces again as the geometry has them now"));
            m_propertyForm->addRow(keep);
            const std::vector<int> faces = g->faces;
            connect(keep, &QPushButton::clicked, this, [this, group, faces] {
                QString error;
                if (!core::signGroup(m_study.folder, group, signaturesOf(faces), &error)) {
                    say(tr("Cannot keep the faces: %1").arg(error), Tone::Problem);
                    return;
                }
                say(tr("Group %1 kept on %2 as they are now").arg(group, facesText(faces)), Tone::Done);
                openStudy(m_study.folder);
                for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
                    if ((*it)->data(0, Qt::UserRole).toString() == "group:" + group) {
                        m_tree->setCurrentItem(*it);
                        break;
                    }
            });
        }
    }
    auto doRename = [this, name, group] {
        const QString to = name->text().trimmed();
        if (to == group)
            return;
        QString error;
        if (!core::renameGroup(m_study.folder, group, to, &error)) {
            say(tr("Cannot rename %1: %2").arg(group, error), Tone::Problem);
            return;
        }
        say(tr("Group %1 renamed %2, wherever the study uses it").arg(group, to), Tone::Done);
        openStudy(m_study.folder);
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == "group:" + to) {
                m_tree->setCurrentItem(*it);
                break;
            }
    };
    connect(rename, &QPushButton::clicked, this, doRename);
    connect(name, &QLineEdit::returnPressed, this, doRename);
    connect(remove, &QPushButton::clicked, this, [this, group] {
        const core::Group *g = m_study.setup.group(group);
        QStringList what;
        if (g && !g->faces.empty())
            what << facesText(g->faces);
        if (g && !g->solids.empty())
            what << (g->solids.size() == 1 ? tr("solid %1").arg(g->solids[0]) : tr("%1 solids").arg(g->solids.size()));
        QString error;
        if (!core::deleteGroup(m_study.folder, group, &error)) {
            say(tr("Cannot delete: %1").arg(error), Tone::Problem);
            return;
        }
        say(tr("Group %1 deleted (%2)").arg(group, what.join("; ")), Tone::Done);
        openStudy(m_study.folder);
    });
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

bool MainWindow::newStudy(const QString &geometry, const QString &folder)
{
    QString error;
    const double size = mesh::suggestedSize(geometry, &error);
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
    // A comparison kept in the study (kind "compare"), or a new one.
    const core::StudyStep *kept = id.isEmpty() ? nullptr : m_study.step(id);
    const core::StudyStep *test = nullptr;
    if (kept && kept->inputs.count("measured"))
        test = m_study.step(kept->inputs.at("measured").value(0).section('.', 0, 0));
    auto *fileRow = new QWidget(m_properties);
    auto *fileLayout = new QHBoxLayout(fileRow);
    fileLayout->setContentsMargins(0, 0, 0, 0);
    auto *file = new QLineEdit(test ? test->file : QString(), fileRow);
    file->setObjectName(QStringLiteral("testFile"));
    file->setPlaceholderText(tr("TenSense's analysed curve, a .vtp"));
    file->setEnabled(!kept);  // a kept comparison's curve is in the study's inputs
    auto *choose = new QPushButton(tr("Choose..."), fileRow);
    choose->setEnabled(!kept);
    fileLayout->addWidget(file, 1);
    fileLayout->addWidget(choose);
    m_propertyForm->addRow(tr("Test"), fileRow);
    connect(choose, &QPushButton::clicked, this, [this, file] {
        const QString f = QFileDialog::getOpenFileName(this, tr("A test's curve"), m_study.folder,
                                                       tr("TenSense curves (*.vtp)"));
        if (!f.isEmpty())
            file->setText(f);
    });
    // Where the force acts: a group of faces.
    auto *group = new QComboBox(m_properties);
    group->setObjectName(QStringLiteral("forceOn"));
    for (const core::Group &g : m_study.setup.groups)
        if (!g.faces.empty())
            group->addItem(g.name);
    if (kept)
        group->setCurrentText(kept->parameters["forceOn"].toString());
    m_propertyForm->addRow(tr("Force on"), group);
    // The extensometer: two points of the part as it was made.
    auto pointText = [&](int k) {
        if (!kept)
            return QString();
        const QJsonArray p = kept->parameters["gauge"].toArray()[k].toArray();
        return QString("%1, %2, %3").arg(p[0].toDouble()).arg(p[1].toDouble()).arg(p[2].toDouble());
    };
    auto *from = new QLineEdit(pointText(0), m_properties), *to = new QLineEdit(pointText(1), m_properties);
    from->setObjectName(QStringLiteral("gaugeFrom"));
    to->setObjectName(QStringLiteral("gaugeTo"));
    from->setPlaceholderText(tr("x, y, z"));
    to->setPlaceholderText(tr("x, y, z"));
    m_propertyForm->addRow(tr("Extensometer from"), from);
    m_propertyForm->addRow(tr("to"), to);
    auto *share = new QSpinBox(m_properties);
    share->setObjectName(QStringLiteral("modelShare"));
    share->setRange(1, 64);
    share->setPrefix(tr("1/"));
    share->setValue(kept ? kept->parameters["modelShare"].toInt(1) : 1);
    share->setToolTip(tr("The model's part of the test piece by symmetry (a quarter: 1/4); its force is taken that "
                         "many times"));
    m_propertyForm->addRow(tr("Model is"), share);
    auto *buttons = new QWidget(m_properties);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 6, 0, 6);
    auto *apply = new QPushButton(icon("pqApply"), kept ? tr("Apply") : tr("Compare"), buttons);
    apply->setObjectName(QStringLiteral("applyCompare"));
    row->addWidget(apply);
    if (kept) {
        auto *remove = new QPushButton(icon("pqDelete"), tr("Remove comparison"), buttons);
        remove->setObjectName(QStringLiteral("removeCompare"));
        row->addWidget(remove);
        connect(remove, &QPushButton::clicked, this, [this, id] {
            QString error;
            if (!core::removeComparison(m_study.folder, id, &error)) {
                say(tr("Cannot remove the comparison: %1").arg(error), Tone::Problem);
                return;
            }
            say(tr("Comparison %1 taken out of the study").arg(id), Tone::Done);
            openStudy(m_study.folder);
        });
    }
    row->addStretch();
    m_propertyForm->addRow(buttons);
    connect(apply, &QPushButton::clicked, this, [this, id, file, group, from, to, share] {
        auto point = [](const QString &text, std::array<double, 3> *out) {
            const QStringList xyz = text.split(',');
            bool ok = xyz.size() == 3;
            for (int d = 0; ok && d < 3; ++d)
                (*out)[d] = xyz[d].trimmed().toDouble(&ok);
            return ok;
        };
        std::array<double, 3> a{}, b{};
        if (!point(from->text(), &a) || !point(to->text(), &b)) {
            say(tr("Cannot compare: the gauge's points are each x, y, z"), Tone::Problem);
            return;
        }
        QString error, kept = id;
        const bool done = id.isEmpty()
                              ? core::addComparison(m_study.folder, file->text().trimmed(), group->currentText(), a, b,
                                                    share->value(), &kept, &error)
                              : core::setComparison(m_study.folder, id, group->currentText(), a, b, share->value(),
                                                    &error);
        if (!done) {
            say(tr("Cannot compare: %1").arg(error), Tone::Problem);
            return;
        }
        say(id.isEmpty() ? tr("Comparison %1 kept in the study; it runs again with every solve").arg(kept)
                         : tr("Comparison %1 changed").arg(kept),
            Tone::Done);
        openStudy(m_study.folder);
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == "compare:" + kept) {
                m_tree->setCurrentItem(*it);
                break;
            }
        if (m_results->timeCount() > 0)
            runComparisons(m_results->path(), kept);
        if (auto *d = findChild<QDockWidget *>("compareDock")) {
            d->show();
            d->raise();
        }
    });
}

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
    // Elastic (a card or its values), or a hyperfoam by its terms (study
    // spec 4.3); each shows only its own rows.
    auto *model = new QComboBox(m_properties);
    model->setObjectName(QStringLiteral("materialModel"));
    model->addItems({tr("Elastic"), tr("Hyperfoam")});
    model->setToolTip(tr("Hyperfoam: an elastomeric foam, 1 to 3 terms of mu, alpha and nu (ccx's *HYPERFOAM)"));
    m_propertyForm->addRow(tr("Model"), model);
    // A FreeCAD card, or the values by hand; values typed override the card's.
    auto *cardRow = new QWidget(m_properties);
    auto *cardLayout = new QHBoxLayout(cardRow);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    auto *card = new QLineEdit(cardRow);
    card->setObjectName(QStringLiteral("materialCard"));
    card->setPlaceholderText(tr("a FreeCAD .FCMat, or leave empty"));
    auto *choose = new QPushButton(tr("Choose..."), cardRow);
    cardLayout->addWidget(card);
    cardLayout->addWidget(choose);
    connect(choose, &QPushButton::clicked, this, [this, card] {
        const QString f = QFileDialog::getOpenFileName(this, tr("A FreeCAD material card"), {},
                                                       tr("FreeCAD materials (*.FCMat)"));
        if (!f.isEmpty())
            card->setText(f);
    });
    m_propertyForm->addRow(tr("FreeCAD card"), cardRow);
    auto *e = new QLineEdit(m_properties);
    e->setObjectName(QStringLiteral("materialE"));
    e->setPlaceholderText(tr("from the card"));
    m_propertyForm->addRow(tr("Young's modulus (%1)").arg(metres ? "Pa" : "MPa"), e);
    auto *nu = new QLineEdit(m_properties);
    nu->setObjectName(QStringLiteral("materialNu"));
    nu->setPlaceholderText(tr("from the card"));
    m_propertyForm->addRow(tr("Poisson's ratio"), nu);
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
    auto showModel = [this, cardRow, e, nu, termRows](int foam) {
        m_propertyForm->setRowVisible(cardRow, !foam);
        m_propertyForm->setRowVisible(e, !foam);
        m_propertyForm->setRowVisible(nu, !foam);
        for (QWidget *r : termRows)
            m_propertyForm->setRowVisible(r, foam);
    };
    showModel(0);
    connect(model, &QComboBox::currentIndexChanged, this, showModel);
    // For a group of solids; with none, a group of every solid is made.
    auto *assign = new QComboBox(m_properties);
    assign->setObjectName(QStringLiteral("materialAssign"));
    for (const core::Group &g : m_study.setup.groups)
        if (!g.solids.empty())
            assign->addItem(g.name);
    const QString everySolid = tr("Every solid (a new group, Part)");
    if (assign->count() == 0)
        assign->addItem(everySolid);
    m_propertyForm->addRow(tr("For"), assign);
    auto *apply = new QPushButton(icon("pqApply"), tr("Add material"), m_properties);
    apply->setObjectName(QStringLiteral("applyMaterial"));
    m_propertyForm->addRow(apply);
    connect(apply, &QPushButton::clicked, this, [this, name, model, card, e, nu, terms, assign, everySolid] {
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
            if (!core::addFoamMaterial(m_study.folder, material, foam, &error)) {
                say(tr("Cannot add the material: %1").arg(error), Tone::Problem);
                return;
            }
        } else {
            std::map<QString, double> values;
            bool ok = true;
            if (!e->text().trimmed().isEmpty())
                values["YoungsModulus"] = e->text().trimmed().toDouble(&ok);
            bool okNu = true;
            if (!nu->text().trimmed().isEmpty())
                values["PoissonRatio"] = nu->text().trimmed().toDouble(&okNu);
            if (!ok || !okNu) {
                say(tr("Cannot add the material: a value is not a number"), Tone::Problem);
                return;
            }
            if (!core::addMaterial(m_study.folder, material, values, card->text().trimmed(), &error)) {
                say(tr("Cannot add the material: %1").arg(error), Tone::Problem);
                return;
            }
        }
        QString group = assign->currentText();
        if (group == everySolid) {
            group = QStringLiteral("Part");
            std::vector<int> solids;
            while (mesh::solidSignature(m_mesh, static_cast<int>(solids.size()) + 1))
                solids.push_back(static_cast<int>(solids.size()) + 1);
            if (solids.empty())
                solids.push_back(1);  // no mesh yet: a part of one solid
            if (!core::addGroup(m_study.folder, core::Group{group, {}, solids, {}}, &error)) {
                say(tr("Cannot make the group of every solid: %1").arg(error), Tone::Problem);
                return;
            }
        }
        if (!core::assignMaterial(m_study.folder, group, material, &error)) {
            say(tr("Cannot assign the material: %1").arg(error), Tone::Problem);
            return;
        }
        say(tr("Material %1 added, for %2").arg(material, group), Tone::Done);
        openStudy(m_study.folder);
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
    // A name not taken, to keep or change.
    QString proposed;
    for (int n = int(m_study.setup.steps.size()) + 1; proposed.isEmpty(); ++n) {
        const QString candidate = tr("Step %1").arg(n);
        bool taken = false;
        for (const core::AnalysisStep &st : m_study.setup.steps)
            taken = taken || st.name == candidate;
        if (!taken)
            proposed = candidate;
    }
    auto *name = new QLineEdit(proposed, m_properties);
    name->setObjectName(QStringLiteral("stepName"));
    m_propertyForm->addRow(tr("Name"), name);
    auto *kind = new QComboBox(m_properties);
    kind->setObjectName(QStringLiteral("stepKind"));
    kind->addItem(tr("Static"), QStringLiteral("static"));
    kind->addItem(tr("Buckling"), QStringLiteral("buckle"));
    kind->addItem(tr("Flow"), QStringLiteral("flow"));
    m_propertyForm->addRow(tr("Kind"), kind);
    auto *about = new QLabel(m_properties);
    about->setWordWrap(true);
    m_propertyForm->addRow(about);
    auto explain = [about, kind] {
        if (kind->currentData().toString() == "flow") {
            about->setText(tr("Flow: the steady flow of the fluid that fills the part, laminar. It becomes the "
                              "study's one step; the mesh gets straight edges and the solve goes to OpenFOAM. Its "
                              "inlets and outlets are set on faces after."));
            return;
        }
        about->setText(kind->currentData().toString() == "buckle"
                           ? tr("Buckling, after the last step and the last of all: the factors its own loads are "
                                "multiplied by to buckle, and each mode's shape. The supports hold in it; earlier "
                                "loads are no part of it.")
                           : tr("Static, after the last step. What it sets stays for the steps after it; its "
                                "Properties say whether it replaces what came before."));
    };
    explain();
    connect(kind, &QComboBox::currentIndexChanged, this, explain);
    auto *apply = new QPushButton(icon("pqApply"), tr("Add step"), m_properties);
    apply->setObjectName(QStringLiteral("applyStep"));
    m_propertyForm->addRow(apply);
    auto add = [this, name, kind] {
        const QString named = name->text().trimmed();
        QString error;
        if (!core::addStep(m_study.folder, named, &error, kind->currentData().toString())) {
            say(tr("Cannot add the step: %1").arg(error), Tone::Problem);
            return;
        }
        if (kind->currentData().toString() == "flow")
            say(tr("The study is a flow now, its one step %1: the mesh has straight edges and the solve goes to "
                   "OpenFOAM. Pick the inlet's faces next.")
                    .arg(named),
                Tone::Done);
        else
            say(tr("Step %1 added, after the last").arg(named), Tone::Done);
        openStudy(m_study.folder);
        const QString key = QString("step:%1").arg(m_study.setup.steps.size() - 1);
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == key) {
                m_tree->setCurrentItem(*it);
                break;
            }
    };
    connect(apply, &QPushButton::clicked, this, add);
    connect(name, &QLineEdit::returnPressed, this, add);
    name->setFocus();
    name->selectAll();
}

void MainWindow::makeGroup()
{
    auto *name = m_properties->findChild<QLineEdit *>(QStringLiteral("groupName"));
    const QString named = name ? name->text().trimmed() : QString();
    const std::vector<int> faces = m_picked;
    QString error;
    if (!core::addFaceGroup(m_study.folder, named, faces, &error, signaturesOf(faces))) {
        say(tr("Cannot make the group: %1").arg(error), Tone::Problem);
        return;
    }
    say(tr("Group %1 made of %2, in study.json").arg(named, facesText(faces)), Tone::Done);
    openStudy(m_study.folder);
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == "group:" + named) {
            m_tree->setCurrentItem(*it);
            break;
        }
}

double MainWindow::autoDeform(double modelSize, double largestDisplacement)
{
    if (!(largestDisplacement > 0) || !(modelSize > 0))
        return 1;
    // A hair over: 0.1 x 5 / 1e-5 is 49999.99999999999 in doubles, and must
    // still give 50000, not 20000.
    const double raw = 0.1 * modelSize / largestDisplacement * (1 + 1e-9);
    if (raw <= 1)
        return 1;
    const double power = std::pow(10.0, std::floor(std::log10(raw)));
    const double m = raw / power;
    return (m >= 5 ? 5 : m >= 2 ? 2 : 1) * power;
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

MainWindow::LegendPlace MainWindow::legendPlace(double viewWidth, double viewHeight, double titleWidth,
                                                double titleHeight, double barWidth, double labelsWidth,
                                                double labelHalf)
{
    constexpr double margin = 16, gap = 8;  // from the view's edges; title to the top label
    LegendPlace p;
    // The bar 0.6 of the view, shorter when the view is too low for it.
    const double room = viewHeight - 2 * margin - titleHeight - gap - 2 * labelHalf;
    p.barLength = std::max(1.0, std::min(0.6 * viewHeight, room));
    const double total = titleHeight + gap + 2 * labelHalf + p.barLength;
    const double foot = std::max(0.0, (viewHeight - total) / 2);
    p.barBottom = foot + labelHalf;
    p.titleTop = p.barBottom + p.barLength + labelHalf + gap + titleHeight;
    // Across: the bar's middle as far right as its labels and the title,
    // centred on it, let it; never past the left margin.
    const double right = std::max(barWidth / 2 + labelsWidth, titleWidth / 2);
    const double left = std::max(barWidth / 2, titleWidth / 2);
    const double middle = std::max(viewWidth - margin - right, margin + left);
    p.barLeft = middle - barWidth / 2;
    p.titleCentre = middle;
    return p;
}

namespace {

// VTK's scalar bar, its layout made on asking: placeLegend reads where the
// bar falls in the actor before it is drawn, not one frame late.
class LegendBar : public vtkScalarBarActor
{
public:
    static LegendBar *New();
    vtkTypeMacro(LegendBar, vtkScalarBarActor);
    void layOut(vtkViewport *viewport) { RebuildLayoutIfNeeded(viewport); }
};
vtkStandardNewMacro(LegendBar);

}  // namespace

void MainWindow::placeLegend()
{
    if (!m_scalarBar || !m_legendTitle || !m_legendTitle->GetInput())
        return;
    const int *size = m_renderer->GetSize();
    if (size[0] <= 0 || size[1] <= 0)
        return;
    vtkDoubleArray *labels = m_scalarBar->GetCustomLabels();
    const QString key = QString("%1x%2|%3|%4|%5")
                            .arg(size[0])
                            .arg(size[1])
                            .arg(m_legendTitle->GetInput())
                            .arg(labels ? labels->GetMTime() : 0)
                            .arg(m_captionWide);
    if (key == m_legendPlaced)
        return;
    m_legendPlaced = key;
    const int dpi = m_view->renderWindow()->GetDPI();
    auto measure = [&](vtkTextProperty *t, const QString &text) {
        int box[4] = {0, 0, 0, 0};
        vtkTextRenderer::GetInstance()->GetBoundingBox(t, text.toUtf8().constData(), box, dpi);
        return std::pair<double, double>(box[1] - box[0], box[3] - box[2]);
    };
    const auto [titleW, titleH] = measure(m_legendTitle->GetTextProperty(), m_legendTitle->GetInput());
    double labelsW = 0, labelH = 0;
    for (vtkIdType k = 0; labels && k < labels->GetNumberOfTuples(); ++k) {
        char text[64];
        std::snprintf(text, sizeof text, m_scalarBar->GetLabelFormat(), labels->GetValue(k));
        const auto [w, h] = measure(m_scalarBar->GetLabelTextProperty(), QString::fromUtf8(text));
        labelsW = std::max(labelsW, w);
        labelH = std::max(labelH, h);
    }
    // Where VTK puts the bar inside its actor, laid out once where it is.
    auto *bar = static_cast<LegendBar *>(m_scalarBar);
    const double width = std::min(0.12 * size[0], double(bar->GetMaximumWidthInPixels()));
    const double trial = 0.8 * size[1];
    bar->SetPosition(0, 0);
    bar->SetWidth(width / size[0]);
    bar->SetHeight(trial / size[1]);
    bar->layOut(m_renderer);
    int rect[4];
    bar->GetScalarBarRect(rect, m_renderer);
    const double beside = rect[2] + bar->GetTextPad() + 2;  // the labels start past the bar and its pad
    const LegendPlace p = legendPlace(size[0], size[1], titleW, titleH, rect[2], beside - rect[2] + labelsW, labelH / 2);
    bar->SetHeight((p.barLength + trial - rect[3]) / size[1]);
    bar->SetPosition((p.barLeft - rect[0]) / size[0], (p.barBottom - rect[1]) / size[1]);
    m_legendTitle->SetPosition(p.titleCentre, p.titleTop);
    // The caption, split at its notes' semicolons when it would reach the
    // legend.
    if (m_caption) {
        m_caption->SetPosition(10, size[1] - 10);
        const double legendLeft = std::min(p.barLeft, p.titleCentre - titleW / 2);
        const bool fits = 10 + measure(m_caption->GetTextProperty(), m_captionWide).first < legendLeft - 16;
        m_caption->SetInput((fits ? m_captionWide : m_captionNarrow).toUtf8().constData());
    }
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

bool MainWindow::showResults(const QString &resultsFile, bool loaded)
{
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
        i->setToolTip(1, resultsFile);
    }
    // The job that made them, and what the results say about themselves
    // (tenet 9: a value that cannot be, extrapolated by the solver).
    if (!(m_runner.running() && jobIsThisStudys())) {
        const std::vector<const core::StudyStep *> solves = m_study.stepsOf("solve");
        const core::StudyStep *solve = m_study.step(solveId);
        if (!solve || solve->kind != "solve")
            solve = solves.empty() ? nullptr : solves.front();
        if (solve) {
            m_solveStep = solve->id;
            const core::ToolkitSet toolkits = core::findToolkits(core::shippedToolkitFolders(QCoreApplication::applicationDirPath(), GF_SHIPPED_TOOLKITS));
            const core::Toolkit *t = toolkits.find(solve->by);
            m_toolkitName = t ? t->name : solve->by;
            // Solved only with its run's record: without it the run cannot
            // be traced, and the tree's Runs says "not run yet" (tenet 10).
            const bool recorded = QFileInfo(QFileInfo(resultsFile).absoluteDir().filePath("../run.json")).isFile();
            setJobState(recorded ? tr("solved (run %1)").arg(run) : tr("results of run %1 shown, not recorded").arg(run));
            m_runNumber = run.toInt();
            m_outcome = recorded ? WindowState::Outcome::Solved : WindowState::Outcome::Unrecorded;
        }
    }
    if (r.contains("deck"))
        showDeck(QFileInfo(resultsFile).absoluteDir().filePath("../" + r["deck"].toString()), run.toInt());
    for (const QJsonValue &note : r["notes"].toArray())
        say(tr("Note on run %1: %2").arg(run, note.toString()), Tone::Warning);
    if (!loaded) {
        // Read on the worker (the window never waits on a file, tenet 7);
        // drawn by onResultsRead. Until then the old ones are not offered.
        m_results = std::make_shared<ResultsFile>();
        m_frame = {};
        m_frameWanted = m_autoWanted = false;
        m_openWanted = resultsFile;
        m_openWantedOpening = m_opening;
        m_increments->setText(tr(" reading the results of run %1... ").arg(run));
        {
            const QSignalBlocker quiet(m_colourBy);
            m_colourBy->clear();
        }
        m_layouts->setCurrentIndex(1);
        readNextResults();
    }
    updateActions();
    runComparisons(resultsFile);
    return true;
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
        m_resultsBusy = true;
        m_resultsWatch.setFuture(QtConcurrent::run([ask, deform]() mutable {
            if (!ask.file->open(ask.path, &ask.error))
                return ask;
            ask.frame = ask.file->frame(ask.file->firstShown(), ask.file->preferredField(), deform);
            return ask;
        }));
    } else if (m_frameWanted && m_results->timeCount() > 0) {
        m_frameWanted = false;
        ask.file = m_results;
        ask.opening = m_opening;
        const int k = m_increment;
        const QString field = m_colourBy->currentText();
        const double deform = m_deform->value();
        m_resultsBusy = true;
        m_resultsWatch.setFuture(QtConcurrent::run([ask, k, field, deform]() mutable {
            ask.frame = ask.file->frame(k, field, deform);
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
                m_colourBy->setCurrentText(done.frame.field);
            }
            m_increment = done.frame.k;
            drawFrame(done.frame);
            // A mode's size is arbitrary (ccx scales each to its own): drawn
            // so it shows, as Auto would.
            if (m_results->name(m_increment).contains("mode") && m_deform->value() == 1 && m_results->canDeform())
                m_autoDeform->trigger();
        }
    } else if (!done.opened && done.file == m_results) {
        drawFrame(done.frame);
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
            QString error;
            const core::ComparisonRun done = core::runComparison(study, *c, resultsFile, run, &error);
            if (!error.isEmpty()) {
                out.said.push_back(
                    {tr("Cannot compare %1 with run %2: %3").arg(c->id).arg(run).arg(error), Tone::Problem});
                continue;
            }
            const core::StudyStep *test = study.step(c->inputs.at("measured").value(0).section('.', 0, 0));
            out.said.push_back({tr("Run %1 against %2: %3")
                                    .arg(run)
                                    .arg(test ? QFileInfo(test->file).fileName() : c->id, done.words),
                                Tone::Done});
            if (!out.plot && (shown.isEmpty() || shown == c->id))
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
    }
    compareNext();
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

void MainWindow::drawFrame(const ResultsFrame &frame)
{
    if (!frame.surface)
        return;
    m_frame = frame;
    const QString field = frame.field;
    const double deform = frame.deform;
    double range[2] = {frame.range.first, frame.range.second};
    if (range[1] <= range[0])
        range[1] = range[0] + 1e-12;

    // ParaView's default colours, "Cool to Warm".
    vtkNew<vtkColorTransferFunction> colours;
    colours->SetColorSpaceToDiverging();
    colours->AddRGBPoint(range[0], 0.231373, 0.298039, 0.752941);
    colours->AddRGBPoint((range[0] + range[1]) / 2, 0.865003, 0.865003, 0.865003);
    colours->AddRGBPoint(range[1], 0.705882, 0.0156863, 0.14902);
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(frame.surface);
    mapper->SetLookupTable(colours);
    mapper->SetScalarModeToUsePointFieldData();
    mapper->SelectColorArray("shown");
    mapper->SetScalarRange(range);
    mapper->ScalarVisibilityOn();
    // The faces a little behind the mesh's edges drawn on them.
    mapper->SetRelativeCoincidentTopologyPolygonOffsetParameters(1, 1);
    if (!m_resultsActor) {
        m_resultsActor = vtkActor::New();
        m_scalarBar = LegendBar::New();
        // As ParaView's legend: plain text at fixed sizes, four digits.
        // The true extremes at the ends, round values between (gui/Legend).
        m_scalarBar->SetUseCustomLabels(true);
        m_scalarBar->SetLabelFormat("%-.4g");
        m_scalarBar->UnconstrainedFontSizeOn();
        m_scalarBar->SetBarRatio(0.28);  // the bar about 24 pixels wide, as when VTK drew the title
        m_scalarBar->SetMaximumWidthInPixels(130);
        for (vtkTextProperty *t : {m_scalarBar->GetTitleTextProperty(), m_scalarBar->GetLabelTextProperty()}) {
            t->BoldOff();
            t->ItalicOff();
            t->ShadowOff();
            t->SetColor(1, 1, 1);
        }
        m_scalarBar->GetTitleTextProperty()->SetFontSize(14);
        m_scalarBar->GetLabelTextProperty()->SetFontSize(13);
        // Its title drawn apart, centred over the bar (placeLegend).
        m_legendTitle = vtkSmartPointer<vtkTextActor>::New();
        vtkTextProperty *lt = m_legendTitle->GetTextProperty();
        lt->ShallowCopy(m_scalarBar->GetTitleTextProperty());
        lt->SetJustificationToCentered();
        lt->SetVerticalJustificationToTop();
        m_caption = vtkSmartPointer<vtkTextActor>::New();
        vtkTextProperty *ct = m_caption->GetTextProperty();
        ct->SetFontSize(13);
        ct->SetColor(0.86, 0.87, 0.89);
        ct->SetVerticalJustificationToTop();
        ct->ShadowOff();
        m_resultEdges = vtkSmartPointer<vtkActor>::New();
        m_resultEdges->GetProperty()->SetColor(0.08, 0.09, 0.1);
        m_resultEdges->GetProperty()->SetOpacity(0.18);
        m_resultEdges->GetProperty()->LightingOff();
        m_resultEdges->PickableOff();
        m_outline = vtkSmartPointer<vtkActor>::New();
        m_outline->GetProperty()->SetColor(0.92, 0.93, 0.95);
        m_outline->GetProperty()->SetOpacity(0.7);
        m_outline->GetProperty()->LightingOff();
        m_outline->PickableOff();
    }
    m_resultsActor->SetMapper(mapper);
    vtkNew<vtkPolyDataMapper> edgesMapper;
    edgesMapper->SetInputData(frame.edges);
    edgesMapper->ScalarVisibilityOff();
    m_resultEdges->SetMapper(edgesMapper);
    m_resultEdges->SetVisibility(frame.edges != nullptr);
    vtkNew<vtkPolyDataMapper> outlineMapper;
    outlineMapper->SetInputData(frame.outline);
    outlineMapper->ScalarVisibilityOff();
    m_outline->SetMapper(outlineMapper);
    m_scalarBar->SetLookupTable(colours);
    // The field in words, its unit on a line of its own (gui/Legend).
    const LegendTitle title = legendTitle(field, m_study.setup.units);
    const QString titleText = title.unit.isEmpty() ? title.name : title.name + "\n" + title.unit;
    m_legendTitle->SetInput(titleText.toUtf8().constData());
    vtkNew<vtkDoubleArray> labels;
    for (double v : legendLabels(range[0], range[1]))
        labels->InsertNextValue(v);
    m_scalarBar->SetCustomLabels(labels);
    // Said beside the increment, so an exaggerated shape is never taken
    // for the real one (tenet 9).
    const QString name = m_results->name(frame.k);
    // A mode's shape has no size of its own: never "true scale".
    const bool mode = name.contains("mode");
    const QString shape = !m_results->canDeform() ? tr("undeformed (no displacements)")
                          : deform == 0          ? tr("undeformed")
                          : mode                 ? tr("drawn \u00d7%1, a mode's size is arbitrary").arg(deform)
                          : deform == 1          ? tr("true scale")
                                                 : tr("deformed \u00d7%1").arg(deform);
    if (name.isEmpty())
        m_increments->setText(tr(" increment %1 of %2, time %3, %4 ")
                                  .arg(frame.k + 1)
                                  .arg(m_results->timeCount())
                                  .arg(m_results->time(frame.k))
                                  .arg(shape));
    else
        m_increments->setText(tr(" %1 (%2 of %3), %4 ").arg(name).arg(frame.k + 1).arg(m_results->timeCount()).arg(shape));
    // The view says what it shows (tenet 9): the step, run and solver,
    // the increment and the shape's scale.
    const QString source = resultsSource(m_results->path(), m_results->solver());
    // And how the values were made (David, 2026-12-14: with the other
    // notes, not under the bar), split at its semicolons where narrow.
    const QString note = legendNoteLine(title.name, legendNote(field, m_results->provenance()));
    m_captionWide = (source.isEmpty() ? QString() : source + "\n") + m_increments->text().trimmed()
                    + (note.isEmpty() ? QString() : "\n" + note);
    m_captionNarrow = QString(m_captionWide).replace("; ", ";\n    ");
    m_caption->SetInput(m_captionWide.toUtf8().constData());
    m_legendPlaced.clear();
    showLayer(m_layouts->currentIndex());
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

bool MainWindow::outlineShown(double deform, double largestDisplacement, double modelSize)
{
    return modelSize > 0 && std::abs(deform) * largestDisplacement > modelSize / 200;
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
    if (layout == 1 && m_resultsActor) {
        m_renderer->AddActor(m_resultsActor);
        if (m_resultEdges && m_resultEdges->GetVisibility())
            m_renderer->AddActor(m_resultEdges);
        if (m_outline && outlineShown(m_frame.deform, m_frame.largestDisplacement, m_frame.length))
            m_renderer->AddActor(m_outline);
        m_renderer->AddViewProp(m_scalarBar);
        if (m_legendTitle)
            m_renderer->AddViewProp(m_legendTitle);
        if (m_caption)
            m_renderer->AddViewProp(m_caption);
    } else if (m_meshActor) {
        m_renderer->AddActor(m_meshActor);
        m_renderer->AddActor(m_edgesActor);
        if (m_markersActor)
            m_renderer->AddActor(m_markersActor);
    }
    m_view->renderWindow()->Render();
}

void MainWindow::refreshMarkers()
{
    if (m_markersActor) {
        m_renderer->RemoveActor(m_markersActor);
        m_markersActor->Delete();
        m_markersActor = nullptr;
    }
    const std::vector<Marker> markers = markersFor(m_study, m_step ? m_step->currentIndex() : 0, m_surface);
    if (markers.empty()) {
        m_view->renderWindow()->Render();
        return;
    }
    // One size for all, a part of the model's (not scaled by the load).
    double b[6];
    m_surface->GetBounds(b);
    const double length = 0.15 * std::sqrt((b[1] - b[0]) * (b[1] - b[0]) + (b[3] - b[2]) * (b[3] - b[2])
                                           + (b[5] - b[4]) * (b[5] - b[4]));
    // Coloured by kind (ANSYS, PrePoMax), each far from ember, which is
    // selection's alone: supports blue, moves violet, forces yellow (as
    // Abaqus/CAE's), pressures magenta.
    auto colourOf = [](const QString &role) -> std::array<unsigned char, 3> {
        if (role == "support")
            return {70, 130, 220};
        if (role == "move")
            return {160, 110, 230};
        if (role == "force")
            return {235, 200, 40};
        return {210, 70, 170};  // pressure
    };
    const QString selected = selectedKey();
    vtkNew<vtkAppendPolyData> all;
    for (const Marker &m : markers) {
        vtkSmartPointer<vtkPolyDataAlgorithm> source;
        // Both sources lie along +x; placed, turned onto the direction, sized.
        double start[3];
        double scale = length;
        if (m.shape == Marker::Shape::Arrow) {
            vtkNew<vtkArrowSource> arrow;
            arrow->SetTipResolution(16);
            arrow->SetShaftResolution(12);
            arrow->SetShaftRadius(0.05);  // bolder than VTK's 0.03, to read at a glance
            arrow->SetTipRadius(0.13);
            arrow->SetTipLength(0.3);
            source = arrow;
            for (int k = 0; k < 3; ++k)
                start[k] = m.outward ? m.at[k] : m.at[k] - length * m.direction[k];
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
        const double d[3] = {m.direction[0], m.direction[1], m.direction[2]};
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
        all->AddInputData(piece);
    }
    all->Update();
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputConnection(all->GetOutputPort());
    mapper->SetScalarModeToUsePointData();
    mapper->SetColorModeToDirectScalars();
    vtkNew<vtkActor> actor;
    actor->SetMapper(mapper);
    actor->PickableOff();  // a click goes through to the face under it
    m_markersActor = actor;
    actor->Register(nullptr);
    if (m_layouts->currentIndex() == 0)
        m_renderer->AddActor(actor);
    m_view->renderWindow()->Render();
}

void MainWindow::startEdgePick(LoadForm *form)
{
    endEdgePick();
    if (m_mesh.points.empty())
        return;
    if (!m_geometryEdges)
        m_geometryEdges = mesh::geometryEdges(m_mesh);
    m_edgeFor = form;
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
    statusBar()->showMessage(tr("Click an edge of the model: the direction is along it. Another direction "
                                "in the form leaves it."));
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
    if (!m_edgesPickActor)
        return;
    m_renderer->RemoveActor(m_edgesPickActor);
    m_edgesPickActor->UnRegister(nullptr);
    m_edgesPickActor = nullptr;
    statusBar()->clearMessage();
    m_view->renderWindow()->Render();
}

} // namespace gf::gui
