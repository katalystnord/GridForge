#include "gui/SweepPanel.h"

#include "core/DrawnPart.h"
#include "core/Convergence.h"
#include "core/FileWrite.h"
#include "gui/CurvePlot.h"
#include "gui/Style.h"
#include "gui/Tone.h"

#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QEvent>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QThread>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace gf::gui {

// ---- the plot

struct SweepPlot::Axes {
    std::vector<double> xs, ys;
    QRectF area;
    QPointF at(double x, double y) const
    {
        return {area.left() + area.width() * (x - xs.front()) / (xs.back() - xs.front()),
                area.bottom() - area.height() * (y - ys.front()) / (ys.back() - ys.front())};
    }
};

SweepPlot::SweepPlot(QWidget *parent) : Graph(parent)
{
    setObjectName(QStringLiteral("sweepPlot"));
    setMinimumSize(180, 80);
}

void SweepPlot::setSeries(std::vector<core::SweepSeries> series, const QString &x, const QString &y, const QString &lines)
{
    m_series = std::move(series);
    m_x = x;
    m_y = y;
    m_lines = lines;
    update();
}

void SweepPlot::setChosen(int number)
{
    m_chosen = number;
    update();
}

SweepPlot::Axes SweepPlot::axes() const
{
    double x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY;
    for (const core::SweepSeries &s : m_series)
        for (const auto &p : s.points) {
            x0 = std::min(x0, p.x), x1 = std::max(x1, p.x);
            y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
        }
    // One value only: room around it, or its axis has no length.
    auto widen = [](double &lo, double &hi) {
        if (!(hi > lo)) {
            const double by = lo == 0 ? 1 : std::abs(lo) * 0.1;
            lo -= by, hi += by;
        }
    };
    Axes a;
    if (!(x0 <= x1))
        return a;
    widen(x0, x1), widen(y0, y1);
    a.xs = niceTicks(x0, x1, 4), a.ys = niceTicks(y0, y1, 4);
    const QFontMetrics fm(font());
    int left = 0;
    for (double y : a.ys)
        left = std::max(left, fm.horizontalAdvance(QString::number(y)));
    left += 10;
    // Room at the right for the lines' names.
    int right = 14;
    for (const core::SweepSeries &s : m_series)
        right = std::max(right, std::min(page().width() / 3, fm.horizontalAdvance(s.name) + 14));
    a.area = QRectF(left, fm.height() + 6, std::max(20, page().width() - left - right),
                    std::max(20, page().height() - 3 * fm.height() - 14));
    return a;
}

QPointF SweepPlot::pointOf(int number) const
{
    const Axes a = axes();
    for (const core::SweepSeries &s : m_series)
        for (const auto &p : s.points)
            if (p.number == number)
                return a.at(p.x, p.y);
    return {};
}

void SweepPlot::mousePressEvent(QMouseEvent *e)
{
    int nearest = 0;
    double best = 12;  // pixels
    for (const core::SweepSeries &s : m_series)
        for (const auto &p : s.points) {
            const QPointF d = pointOf(p.number) - e->position();
            if (const double away = std::hypot(d.x(), d.y()); away < best) {
                best = away;
                nearest = p.number;
            }
        }
    if (nearest)
        emit chosen(nearest);
}

bool SweepPlot::hasGraph() const { return !axes().xs.empty(); }

void SweepPlot::draw(QPainter &p)
{
    p.fillRect(page(), colors().base());
    const Axes a = axes();
    if (a.xs.empty()) {
        p.setPen(colors().color(QPalette::PlaceholderText));
        p.drawText(page().adjusted(8, 0, -8, 0), Qt::AlignCenter | Qt::TextWordWrap,
                   tr("What each case gave, drawn here as they are solved"));
        return;
    }
    const QFontMetrics fm(font());
    const QColor text = colors().color(QPalette::Text);
    QColor grid = text;
    grid.setAlpha(45);
    for (double x : a.xs) {
        const QPointF foot = a.at(x, a.ys.front());
        p.setPen(QPen(grid, 0.5));
        p.drawLine(foot, a.at(x, a.ys.back()));
        p.setPen(text);
        p.drawText(QRectF(foot.x() - 40, foot.y() + 2, 80, fm.height()), Qt::AlignCenter, QString::number(x));
    }
    for (double y : a.ys) {
        const QPointF foot = a.at(a.xs.front(), y);
        p.setPen(QPen(grid, 0.5));
        p.drawLine(foot, a.at(a.xs.back(), y));
        p.setPen(text);
        p.drawText(QRectF(0, foot.y() - fm.height() / 2.0, a.area.left() - 5, fm.height()),
                   Qt::AlignRight | Qt::AlignVCenter, QString::number(y));
    }
    p.drawText(QRectF(4, 0, page().width() - 8, fm.height() + 2), Qt::AlignLeft | Qt::AlignVCenter,
               fm.elidedText(m_lines.isEmpty() ? m_y : tr("%1; a line for each %2").arg(m_y, m_lines), Qt::ElideRight,
                             page().width() - 8));
    p.drawText(QRectF(a.area.left(), a.area.bottom() + fm.height() + 4, a.area.width(), fm.height()), Qt::AlignCenter, m_x);
    std::vector<QRectF> named;
    for (const core::SweepSeries &s : m_series) {
        p.setPen(QPen(ember, 1.5));
        if (s.joined)
            for (size_t i = 1; i < s.points.size(); ++i)
                p.drawLine(a.at(s.points[i - 1].x, s.points[i - 1].y), a.at(s.points[i].x, s.points[i].y));
        p.setBrush(ember);
        for (const auto &q : s.points)
            p.drawEllipse(a.at(q.x, q.y), 2.5, 2.5);
        if (s.points.empty() || s.name.isEmpty())
            continue;
        // Its name at its end, unless another's is there.
        const QPointF end = a.at(s.points.back().x, s.points.back().y);
        const QRectF where(end.x() + 7, end.y() - fm.height() / 2.0, page().width() - end.x() - 9, fm.height());
        if (std::none_of(named.begin(), named.end(), [&](const QRectF &r) { return r.intersects(where); })) {
            named.push_back(where);
            p.setPen(text);
            p.drawText(where, Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(s.name, Qt::ElideRight, int(where.width())));
        }
    }
    if (const QPointF c = pointOf(m_chosen); !onPaper() && !c.isNull()) {
        p.setPen(QPen(text, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, 6, 6);
    }
}

// ---- the panel

namespace {
enum Column { What, Now, Values };

// "<study>" for "<study>-sweep/cases/<n>"; empty for any other folder.
QString studyOfCase(const QString &folder)
{
    const QDir cases = QFileInfo(QDir::cleanPath(QFileInfo(folder).absoluteFilePath())).dir();
    const QString sweep = QFileInfo(cases.absolutePath()).absolutePath();
    if (cases.dirName() != "cases" || !sweep.endsWith("-sweep") || !QFile::exists(sweep + "/sweep.json"))
        return {};
    const QString study = sweep.chopped(6);
    return QFile::exists(study + "/study.json") ? study : QString();
}

QTableWidgetItem *cell(const QString &text, bool number = false)
{
    auto *item = new QTableWidgetItem(text);
    item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
    if (number)
        item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return item;
}
} // namespace

SweepPanel::SweepPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("sweepPanel"));
    // Scrolled when low: the docks it is tabbed with start low under the
    // view (docs/window-redesign.md, step 1), and it must not hold them up.
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *split = new QSplitter(Qt::Horizontal, scroll);
    scroll->setWidget(split);
    auto *all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    all->addWidget(scroll);

    // The plan.
    auto *left = new QWidget(split);
    auto *form = new QVBoxLayout(left);
    form->setContentsMargins(6, 4, 6, 4);
    form->setSpacing(4);
    m_of = new QLabel(left);
    m_of->setWordWrap(true);
    m_back = new QPushButton(left);
    m_back->setObjectName(QStringLiteral("sweepBack"));
    m_rows = new QTableWidget(0, 3, left);
    m_rows->setObjectName(QStringLiteral("sweepPlan"));
    m_rows->setHorizontalHeaderLabels({tr("What varies"), tr("Now"), tr("Values")});
    m_rows->horizontalHeader()->setSectionResizeMode(What, QHeaderView::Stretch);
    m_rows->horizontalHeader()->setSectionResizeMode(Now, QHeaderView::ResizeToContents);
    m_rows->setColumnWidth(Values, fontMetrics().horizontalAdvance("100000 to 300000 in 5") + 24);
    m_rows->verticalHeader()->hide();
    m_rows->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rows->setMinimumHeight(60);
    auto *buttons = new QHBoxLayout;
    m_add = new QPushButton(tr("Add"), left);
    m_add->setObjectName(QStringLiteral("sweepAdd"));
    m_remove = new QPushButton(tr("Remove"), left);
    m_remove->setObjectName(QStringLiteral("sweepRemove"));
    m_script = new QPushButton(tr("Dimensions..."), left);
    m_script->setObjectName(QStringLiteral("sweepScript"));
    m_script->setToolTip(tr("Dimensions of the part, from what draws it: a Gmsh script's (.geo) set with "
                            "DefineConstant[ ], or a FreeCAD file's (.FCStd): a spreadsheet's cells with an alias, a "
                            "VarSet's properties, a sketch's named constraints"));
    for (QPushButton *b : {m_add, m_remove, m_script})
        buttons->addWidget(b);
    buttons->addStretch();
    auto *how = new QHBoxLayout;
    m_kind = new QComboBox(left);
    m_kind->setObjectName(QStringLiteral("sweepCases"));
    m_kind->addItems({tr("Every combination"), tr("Listed together"), tr("Spread evenly")});
    m_kind->setToolTip(tr("Every combination of the values; the first values together, then the second; or so many "
                          "cases spread evenly over each range (a Latin hypercube)"));
    m_sample = new QSpinBox(left);
    m_sample->setObjectName(QStringLiteral("sweepSample"));
    m_sample->setRange(2, 10000);
    m_sample->setValue(50);
    m_sample->setSuffix(tr(" cases"));
    m_jobs = new QSpinBox(left);
    m_jobs->setObjectName(QStringLiteral("sweepJobs"));
    m_jobs->setRange(1, std::max(2, QThread::idealThreadCount()));
    m_jobs->setValue(2);
    m_jobs->setSuffix(tr(" at once"));
    m_jobs->setToolTip(tr("How many cases are solved at the same time; each takes a whole solve's memory"));
    how->addWidget(m_kind);
    how->addWidget(m_sample);
    how->addWidget(m_jobs);
    how->addStretch();
    auto *go = new QHBoxLayout;
    m_run = new QPushButton(tr("Run"), left);
    m_run->setObjectName(QStringLiteral("sweepRun"));
    m_count = new QLabel(left);
    m_count->setObjectName(QStringLiteral("sweepCount"));
    m_count->setWordWrap(true);
    go->addWidget(m_run);
    go->addWidget(m_count, 1);
    form->addWidget(m_of);
    form->addWidget(m_back, 0, Qt::AlignLeft);
    form->addWidget(m_rows, 1);
    form->addLayout(buttons);
    form->addLayout(how);
    form->addLayout(go);

    // The cases.
    auto *middle = new QWidget(split);
    auto *list = new QVBoxLayout(middle);
    list->setContentsMargins(6, 4, 6, 4);
    list->setSpacing(4);
    m_old = new QLabel(tr("Made before the study was changed; Run brings it up to date."), middle);
    m_old->setObjectName(QStringLiteral("sweepOld"));
    m_old->setWordWrap(true);
    QPalette amber = m_old->palette();
    amber.setColor(QPalette::WindowText, toneColour(Tone::Warning));
    m_old->setPalette(amber);
    m_cases = new QTableWidget(0, 0, middle);
    m_cases->setObjectName(QStringLiteral("sweepTable"));
    m_cases->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_cases->setSelectionMode(QAbstractItemView::SingleSelection);
    m_cases->verticalHeader()->hide();
    m_cases->horizontalHeader()->setDefaultAlignment(Qt::Alignment(Qt::AlignCenter | Qt::TextWordWrap));
    m_cases->horizontalHeader()->setFixedHeight(3 * fontMetrics().lineSpacing() + 6);
    m_cases->setMinimumHeight(110);  // its header and two cases
    auto *under = new QHBoxLayout;
    m_open = new QPushButton(tr("Open Case"), middle);
    m_open->setObjectName(QStringLiteral("sweepOpen"));
    m_open->setToolTip(tr("The chosen case's own study, with its mesh and results (or double-click its line)"));
    under->addWidget(m_open);
    m_train = new QPushButton(tr("Train a Model"), middle);
    m_train->setObjectName(QStringLiteral("sweepTrain"));
    under->addWidget(m_train);
    connect(m_train, &QPushButton::clicked, this, [this] {
        const QDir models(QDir(core::sweepFolder(m_study.folder)).filePath("models"));
        int n = 1;
        while (QFileInfo::exists(models.filePath(QString::number(n))))
            ++n;
        emit trainAsked(core::sweepFolder(m_study.folder), models.filePath(QString::number(n)));
    });
    under->addStretch();
    list->addWidget(m_old);
    list->addWidget(m_cases, 1);
    list->addLayout(under);

    // The plot.
    auto *right = new QWidget(split);
    auto *drawn = new QVBoxLayout(right);
    drawn->setContentsMargins(6, 4, 6, 4);
    drawn->setSpacing(4);
    auto *axes = new QHBoxLayout;
    m_y = new QComboBox(right);
    m_y->setObjectName(QStringLiteral("sweepY"));
    m_x = new QComboBox(right);
    m_x->setObjectName(QStringLiteral("sweepX"));
    for (QComboBox *c : {m_y, m_x}) {
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(10);
    }
    axes->addWidget(m_y, 1);
    axes->addWidget(new QLabel(tr("against"), right));
    axes->addWidget(m_x, 1);
    m_plot = new SweepPlot(right);
    drawn->addLayout(axes);
    drawn->addWidget(m_plot, 1);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 4);
    split->setStretchFactor(2, 4);
    split->setSizes({400, 400, 330});
    for (int i = 0; i < 3; ++i)
        split->setCollapsible(i, false);

    connect(m_add, &QPushButton::clicked, this, [this] { addRow(); });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        // The row last clicked or typed in: its cells are widgets, which a
        // click does not make the table's current row.
        int row = -1;
        for (int r = 0; r < m_rows->rowCount(); ++r)
            if (m_touched && (m_rows->cellWidget(r, What) == m_touched || m_rows->cellWidget(r, Values) == m_touched))
                row = r;
        if (row < 0)
            row = m_rows->currentRow() >= 0 ? m_rows->currentRow() : m_rows->rowCount() - 1;
        if (row >= 0)
            m_rows->removeRow(row);
        changed();
    });
    connect(m_script, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("The Gmsh script or FreeCAD file that draws the part"), m_study.folder,
                                                          tr("What draws the part (*.geo *.FCStd)"));
        if (!path.isEmpty())
            addScript(path);
    });
    connect(m_kind, &QComboBox::currentIndexChanged, this, &SweepPanel::changed);
    connect(m_sample, &QSpinBox::valueChanged, this, &SweepPanel::changed);
    connect(m_run, &QPushButton::clicked, this, &SweepPanel::run);
    connect(m_back, &QPushButton::clicked, this, [this] { emit openAsked(m_study.folder); });
    auto openChosen = [this] {
        const int row = m_cases->currentRow();
        if (row >= 0 && row < int(m_table.cases.size()) && QFile::exists(m_table.cases[row].folder + "/study.json"))
            emit openAsked(m_table.cases[row].folder);
    };
    connect(m_open, &QPushButton::clicked, this, openChosen);
    connect(m_cases, &QTableWidget::cellDoubleClicked, this, openChosen);
    connect(m_cases, &QTableWidget::itemSelectionChanged, this, [this] {
        const int row = m_cases->currentRow();
        const bool one = !m_filling && row >= 0 && row < int(m_table.cases.size());
        m_plot->setChosen(one ? m_table.cases[row].number : 0);
        m_open->setEnabled(one && QFile::exists(m_table.cases[row].folder + "/study.json"));
    });
    connect(m_plot, &SweepPlot::chosen, this, &SweepPanel::choose);
    for (QComboBox *c : {m_x, m_y})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            if (!m_filling)
                draw();
        });
    m_soon.setSingleShot(true);
    m_soon.setInterval(200);
    connect(&m_soon, &QTimer::timeout, this, &SweepPanel::reload);
    setStudy({});
}

void SweepPanel::setStudy(const core::Study &study)
{
    const QString home = study.folder.isEmpty() ? QString() : studyOfCase(study.folder);
    const QString was = m_study.folder;
    m_opened = study.folder;
    m_study = study;
    if (!home.isEmpty()) {
        QString error;
        m_study = core::readStudy(home, &error);
    }
    const bool inCase = !home.isEmpty();
    m_of->setText(m_study.folder.isEmpty() ? tr("Open a study to vary it.")
                  : inCase ? tr("Case %1 of %2 is open.").arg(QDir(m_opened).dirName(), QDir(home).dirName())
                           : tr("%1, solved over a range of values").arg(QDir(m_study.folder).dirName()));
    m_back->setVisible(inCase);
    m_back->setText(tr("Back to %1").arg(QDir(home).dirName()));
    if (m_study.folder != was) {
        m_scripts.clear();
        m_nearest = core::Sweep().nearest;
        m_seed = core::Sweep().seed;
        m_rows->setRowCount(0);
        fillChoices();
        readPlan();
    } else {
        fillChoices();  // the values now; what was typed stays
    }
    changed();
    reload();
}

void SweepPanel::setBusy(bool busy)
{
    m_busy = busy;
    changed();
}

void SweepPanel::refresh()
{
    if (!m_soon.isActive())
        m_soon.start();
}

void SweepPanel::fillChoices()
{
    m_choices.clear();
    for (const core::Variable &v : core::studyVariables(m_study)) {
        Choice c;
        c.text = QString("%1, %2").arg(v.title, v.label);
        c.now = core::tableNumber(v.value) + (v.unit.isEmpty() ? QString() : " " + v.unit);
        // Shorter in the plan and the table: what it is on and its value,
        // "Pulled x", the kind of load left out.
        c.parameter.name = v.title.section(": ", -1) + " " + v.label;
        c.parameter.item = v.item;
        c.parameter.field = v.field;
        m_choices.push_back(c);
    }
    // The input the first mesh is made from.
    QString geometry;
    if (const auto meshes = m_study.stepsOf("mesh"); !meshes.empty())
        if (const auto it = meshes.front()->inputs.find("geometry"); it != meshes.front()->inputs.end())
            if (!it->second.isEmpty())
                geometry = it->second.front().section('.', 0, 0);
    for (const QString &script : m_scripts) {
        if (geometry.isEmpty())
            continue;
        std::vector<core::ScriptConstant> dimensions;
        if (core::isFreeCadFile(script)) {
            if (m_dimensions[script].of != QFileInfo(script).lastModified())
                readDimensions(script);  // what is known of it meanwhile
            dimensions = m_dimensions[script].are;
        } else {
            QString unread;
            dimensions = core::PartDrawer().dimensionsOf(script, &unread);
        }
        for (const core::ScriptConstant &k : dimensions) {
            Choice c;
            c.text = tr("%1, in %2").arg(k.name, QFileInfo(script).fileName());
            c.now = k.number ? core::tableNumber(k.value) + (k.unit.isEmpty() ? QString() : " " + k.unit) : QString();
            c.parameter.name = k.name.section('.', -1);  // "radius" of "Spreadsheet.radius"
            c.parameter.geometry = geometry;
            c.parameter.script = script;
            c.parameter.constant = k.name;
            m_choices.push_back(c);
        }
    }
    // Two of one name (two loads on one group) told apart.
    for (size_t i = 0; i < m_choices.size(); ++i) {
        int same = 1;
        for (size_t j = i + 1; j < m_choices.size(); ++j)
            if (m_choices[j].parameter.name == m_choices[i].parameter.name) {
                const QString n = QString(" (%1)").arg(++same);
                m_choices[j].parameter.name += n;
                m_choices[j].text += n;
            }
    }
    // The rows' lists, each still on what it was.
    m_filling = true;
    for (int row = 0; row < m_rows->rowCount(); ++row) {
        auto *what = static_cast<QComboBox *>(m_rows->cellWidget(row, What));
        const QString was = what->currentText();
        what->clear();
        for (const Choice &c : m_choices)
            what->addItem(c.text);
        what->setCurrentIndex(what->findText(was));
    }
    m_filling = false;
}

bool SweepPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::FocusIn || event->type() == QEvent::MouseButtonPress)
        m_touched = qobject_cast<QWidget *>(watched);
    return QWidget::eventFilter(watched, event);
}

void SweepPanel::addRow(const core::SweepParameter *parameter)
{
    const int row = m_rows->rowCount();
    m_rows->insertRow(row);
    auto *what = new QComboBox(m_rows);
    what->setObjectName(QStringLiteral("sweepWhat"));
    what->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    what->setMinimumContentsLength(12);
    auto *values = new QLineEdit(m_rows);
    values->setObjectName(QStringLiteral("sweepValues"));
    m_filling = true;
    for (const Choice &c : m_choices)
        what->addItem(c.text);
    int chosen = -1;
    if (parameter) {
        for (size_t i = 0; i < m_choices.size(); ++i) {
            const core::SweepParameter &p = m_choices[i].parameter;
            if (p.item == parameter->item && p.field == parameter->field && p.constant == parameter->constant
                && (p.script.isEmpty() || QFileInfo(p.script) == QFileInfo(parameter->script)))
                chosen = int(i);
        }
        QStringList typed;
        for (double v : parameter->values)
            typed << core::tableNumber(v);
        values->setText(parameter->values.empty()
                            ? tr("%1 to %2").arg(core::tableNumber(parameter->from), core::tableNumber(parameter->to))
                            : typed.join(", "));
    } else {
        // The first not varied yet, a load before the mesh's size.
        for (int pass = 0; pass < 2 && chosen < 0; ++pass)
            for (size_t i = 0; i < m_choices.size() && chosen < 0; ++i) {
                bool taken = pass == 0 && !m_choices[i].parameter.item.startsWith("load:");
                for (int r = 0; r < row; ++r)
                    taken = taken || static_cast<QComboBox *>(m_rows->cellWidget(r, What))->currentIndex() == int(i);
                if (!taken)
                    chosen = int(i);
            }
    }
    what->setCurrentIndex(chosen);
    if (parameter && chosen >= 0) {
        what->setProperty("name", parameter->name);
        what->setProperty("namedFor", m_choices[chosen].text);
    }
    m_rows->setCellWidget(row, What, what);
    m_rows->setItem(row, Now, cell({}));
    m_rows->setCellWidget(row, Values, values);
    m_filling = false;
    what->installEventFilter(this);
    values->installEventFilter(this);
    connect(what, &QComboBox::currentIndexChanged, this, &SweepPanel::changed);
    connect(values, &QLineEdit::textChanged, this, &SweepPanel::changed);
    changed();
}

bool SweepPanel::addScript(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        emit problem(tr("Cannot read %1").arg(path));
        return false;
    }
    if (core::isFreeCadFile(path)) {
        readDimensions(QFileInfo(path).absoluteFilePath());  // offered once they are read
        return true;
    }
    if (core::scriptConstants(QString::fromUtf8(f.readAll())).empty()) {
        emit problem(tr("%1 sets no dimension that can be varied: write it as DefineConstant[ r = 2.5 ];")
                         .arg(QFileInfo(path).fileName()));
        return false;
    }
    const QString whole = QFileInfo(path).absoluteFilePath();
    if (!m_scripts.contains(whole))
        m_scripts << whole;
    fillChoices();
    changed();
    return true;
}

void SweepPanel::showReading()
{
    m_script->setEnabled(!m_study.folder.isEmpty() && m_reading.isEmpty());
    m_script->setText(m_reading.isEmpty() ? tr("Dimensions...")
                                          : tr("Reading %1...").arg(QFileInfo(m_reading.first()).fileName()));
}

void SweepPanel::readDimensions(const QString &file)
{
    if (m_reading.contains(file))
        return;
    m_reading << file;
    showReading();
    struct Read {
        std::vector<core::ScriptConstant> are;
        QString error;
    };
    const QDateTime of = QFileInfo(file).lastModified();
    auto *watch = new QFutureWatcher<Read>(this);
    connect(watch, &QFutureWatcher<Read>::finished, this, [this, watch, file, of, study = m_study.folder] {
        watch->deleteLater();
        m_reading.removeAll(file);
        showReading();
        const Read read = watch->result();
        // Kept even if it failed, so that it is not tried again and again.
        Dimensions &known = m_dimensions[file];
        known.of = of;
        if (!read.error.isEmpty()) {
            emit problem(read.error);
            return;
        }
        known.are = read.are;
        if (study != m_study.folder)
            return;
        if (read.are.empty()) {
            emit problem(tr("%1 has no dimension that can be varied: give a spreadsheet's cell an alias, a VarSet a "
                            "property, or a sketch's constraint a name")
                             .arg(QFileInfo(file).fileName()));
            return;
        }
        if (!m_scripts.contains(file))
            m_scripts << file;
        fillChoices();
        changed();
    });
    watch->setFuture(QtConcurrent::run([file] {
        Read read;
        read.are = core::PartDrawer().dimensionsOf(file, &read.error);
        return read;
    }));
}

void SweepPanel::readPlan()
{
    if (m_study.folder.isEmpty())
        return;
    const QDir folder(core::sweepFolder(m_study.folder));
    QFile f(folder.filePath("plan.json"));
    if (!f.open(QIODevice::ReadOnly))
        return;
    QString error;
    core::Sweep s = core::readSweep(QJsonDocument::fromJson(f.readAll()).object(), &error);
    if (!error.isEmpty()) {
        emit problem(tr("The study's parameter study cannot be read: %1").arg(error));
        return;
    }
    for (core::SweepParameter &p : s.parameters)
        if (!p.script.isEmpty()) {
            p.script = QDir::cleanPath(folder.absoluteFilePath(p.script));
            if (!m_scripts.contains(p.script))
                m_scripts << p.script;
            // What the plan varies is known before FreeCAD has read the file.
            if (auto &known = m_dimensions[p.script]; core::isFreeCadFile(p.script) && !known.of.isValid()
                && std::none_of(known.are.begin(), known.are.end(), [&](const auto &k) { return k.name == p.constant; }))
                known.are.push_back({p.constant});
        }
    fillChoices();
    m_filling = true;
    m_kind->setCurrentIndex(int(s.cases));
    if (s.sample > 0)
        m_sample->setValue(s.sample);
    m_nearest = s.nearest;
    m_seed = s.seed;
    m_filling = false;
    for (const core::SweepParameter &p : s.parameters)
        addRow(&p);
}

core::Sweep SweepPanel::plan(QString *error) const
{
    core::Sweep s;
    s.cases = core::Sweep::Cases(m_kind->currentIndex());
    const bool sampled = s.cases == core::Sweep::Cases::Sample;
    s.sample = sampled ? m_sample->value() : 0;
    s.nearest = m_nearest;
    s.seed = m_seed;
    const QDir folder(core::sweepFolder(m_study.folder));
    s.study = folder.relativeFilePath(m_study.folder);
    for (int row = 0; row < m_rows->rowCount(); ++row) {
        const int i = static_cast<QComboBox *>(m_rows->cellWidget(row, What))->currentIndex();
        if (i < 0 || i >= int(m_choices.size())) {
            *error = tr("Line %1: choose what varies").arg(row + 1);
            return {};
        }
        core::SweepParameter p = m_choices[i].parameter;
        // The name a plan written by hand gave it, while the row is still that.
        const QWidget *what = m_rows->cellWidget(row, What);
        if (what->property("namedFor").toString() == m_choices[i].text)
            p.name = what->property("name").toString();
        if (!p.script.isEmpty())
            p.script = folder.relativeFilePath(p.script);
        QString why;
        if (!core::readValues(static_cast<QLineEdit *>(m_rows->cellWidget(row, Values))->text(), sampled, &p, &why)) {
            *error = QString("%1: %2").arg(p.name, why);
            return {};
        }
        s.parameters.push_back(p);
    }
    if (s.parameters.empty()) {
        *error = tr("Add what varies: a load, a material's value, a dimension");
        return {};
    }
    // As the file will be read.
    return core::readSweep(core::sweepJson(s), error);
}

void SweepPanel::changed()
{
    if (m_filling)
        return;
    const bool sampled = m_kind->currentIndex() == 2, open = !m_study.folder.isEmpty();
    for (int row = 0; row < m_rows->rowCount(); ++row) {
        const int i = static_cast<QComboBox *>(m_rows->cellWidget(row, What))->currentIndex();
        m_rows->cellWidget(row, What)->setToolTip(static_cast<QComboBox *>(m_rows->cellWidget(row, What))->currentText());
        m_rows->item(row, Now)->setText(i >= 0 && i < int(m_choices.size()) ? m_choices[i].now : QString());
        static_cast<QLineEdit *>(m_rows->cellWidget(row, Values))
            ->setPlaceholderText(sampled ? tr("1000 to 3000") : tr("1000, 2000 or 1000 to 3000 in 5"));
    }
    m_sample->setVisible(sampled);
    for (QWidget *w : std::initializer_list<QWidget *>{m_add, m_kind, m_sample, m_jobs, m_rows})
        w->setEnabled(open);
    showReading();
    m_add->setEnabled(open && !m_choices.empty());
    m_remove->setEnabled(open && m_rows->rowCount() > 0);
    QString error;
    const core::Sweep s = open ? plan(&error) : core::Sweep{};
    const size_t n = open && error.isEmpty() ? core::sweepCases(s).size() : 0;
    m_count->setText(!open ? QString() : !error.isEmpty() ? error : n == 1 ? tr("1 case") : tr("%1 cases").arg(n));
    m_run->setEnabled(n > 0 && !m_busy);
    const QString why = whyNotTrained();
    m_train->setEnabled(why.isEmpty() && !m_busy);
    m_train->setToolTip(!why.isEmpty() ? why
                                       : tr("A model of these cases, asked in the Prediction dock in place of a solve. Every "
                                            "fifth case is held out, to say how far off it is. Needs Python with "
                                            "scikit-learn."));
}

QString SweepPanel::whyNotTrained() const
{
    const auto solved =
        std::count_if(m_table.cases.begin(), m_table.cases.end(), [](const auto &c) { return c.state == "solved"; });
    if (solved < 10)
        return tr("A model is trained on 10 solved cases or more; there are %1").arg(solved);
    if (m_isOld)
        return tr("The study was changed since these cases were solved: Run solves them again");
    return {};
}

void SweepPanel::run()
{
    QString error;
    const core::Sweep s = plan(&error);
    if (!error.isEmpty()) {
        emit problem(error);
        return;
    }
    const QDir folder(core::sweepFolder(m_study.folder));
    if (folder.exists() && !folder.isEmpty() && !folder.exists("plan.json") && !folder.exists("sweep.json")) {
        emit problem(tr("Cannot run: %1 is there already, and is not a parameter study's").arg(folder.path()));
        return;
    }
    if (!QDir().mkpath(folder.path())
        || !core::replaceFile(folder.filePath("plan.json"), QJsonDocument(core::sweepJson(s)).toJson(), &error)) {
        emit problem(tr("Cannot keep the plan: %1").arg(error.isEmpty() ? folder.path() : error));
        return;
    }
    emit runAsked(folder.filePath("plan.json"), folder.path(), m_jobs->value());
}

void SweepPanel::reload()
{
    m_soon.stop();
    m_table = m_study.folder.isEmpty() ? core::SweepTable{} : core::readSweepTable(core::sweepFolder(m_study.folder));
    bool old = false;
    if (!m_table.cases.empty()) {
        QFile f(QDir(m_study.folder).filePath("study.json"));
        if (f.open(QIODevice::ReadOnly))
            old = core::studyFingerprint(QFileInfo(m_study.folder).absoluteFilePath(),
                                         QJsonDocument::fromJson(f.readAll()).object())
                  != m_table.fingerprint;
    }
    m_old->setVisible(old);
    m_isOld = old;
    fillTable();
    changed();
}

void SweepPanel::fillTable()
{
    m_filling = true;
    const int row = m_cases->currentRow();
    const QString x = m_x->currentText(), y = m_y->currentText();
    m_cases->clear();
    const QStringList head = QStringList{tr("Case")} + m_table.parameters + m_table.quantities + QStringList{tr("State")};
    m_cases->setColumnCount(m_table.cases.empty() ? 0 : int(head.size()));
    m_cases->setRowCount(int(m_table.cases.size()));
    if (!m_table.cases.empty())
        m_cases->setHorizontalHeaderLabels(head);
    for (int r = 0; r < int(m_table.cases.size()); ++r) {
        const core::SweepTable::Case &c = m_table.cases[r];
        int k = 0;
        m_cases->setItem(r, k++, cell(QString::number(c.number), true));
        for (double v : c.values)
            m_cases->setItem(r, k++, cell(QString::number(v, 'g', 6), true));
        for (const QString &q : m_table.quantities) {
            const auto it = c.gave.find(q);
            m_cases->setItem(r, k++, cell(it == c.gave.end() ? QString() : QString::number(it->second, 'g', 6), true));
        }
        auto *state = cell(c.why.isEmpty() ? c.state : QString("%1: %2").arg(c.state, c.why));
        state->setToolTip(state->text());
        state->setForeground(toneColour(c.state == "solved" ? Tone::Done : c.state == "failed" ? Tone::Problem : Tone::Detail));
        m_cases->setItem(r, k, state);
    }
    // Narrow, their names on several lines: the results beside the values.
    const QFontMetrics fm(m_cases->font());
    for (int c = 0; c < m_cases->columnCount(); ++c)
        m_cases->setColumnWidth(c, c == 0 ? fm.horizontalAdvance("Case") + 24
                                          : fm.horizontalAdvance("0.0000000000") + 10);
    m_cases->horizontalHeader()->setStretchLastSection(true);
    auto refill = [](QComboBox *box, const QStringList &items, const QString &was, int first) {
        box->clear();
        box->addItems(items);
        const int i = box->findText(was);
        box->setCurrentIndex(i >= 0 ? i : items.isEmpty() ? -1 : std::min(first, int(items.size()) - 1));
    };
    refill(m_x, m_table.parameters, x, 0);
    // A part's peak stress first: it is what a part fails by.
    refill(m_y, m_table.quantities, y,
           std::max(0, int(m_table.quantities.indexOf(QRegularExpression("^largest von Mises.*")))));
    if (row >= 0 && row < m_cases->rowCount())
        m_cases->selectRow(row);
    m_filling = false;
    const int now = m_cases->currentRow();
    m_open->setEnabled(now >= 0);
    m_plot->setChosen(now >= 0 ? m_table.cases[now].number : 0);
    draw();
}

void SweepPanel::draw()
{
    auto series = core::sweepSeries(m_table, m_x->currentIndex(), m_y->currentText());
    QStringList others;
    static const QRegularExpression unit(" \\([^()]+\\)$");
    for (int p = 0; p < m_table.parameters.size(); ++p)
        if (p != m_x->currentIndex())
            others << QString(m_table.parameters[p]).remove(unit);
    const bool lines = !series.empty() && series.front().joined;
    m_plot->setSeries(std::move(series), m_x->currentText(), m_y->currentText(), lines ? others.join(", ") : QString());
}

void SweepPanel::choose(int number)
{
    for (int r = 0; r < int(m_table.cases.size()); ++r)
        if (m_table.cases[r].number == number) {
            m_cases->selectRow(r);
            m_cases->scrollToItem(m_cases->item(r, 0));
        }
}

} // namespace gf::gui
