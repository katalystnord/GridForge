#pragma once

// The Parameter Study dock (docs/parameter-studies.md): what varies and
// over which values, on the left; a line a case, as gf-study sweep ends
// each; and one quantity drawn against one parameter. The plan is kept in
// <study>-sweep/plan.json beside the study, which itself is not touched.
// The window runs it, in a process of its own, and opens a case's study.

#include "core/Study.h"
#include "core/Sweep.h"

#include <QDateTime>
#include <QTimer>
#include <QPointer>
#include "gui/Graph.h"

#include <QWidget>

#include <map>
#include <vector>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace gf::gui {

// One quantity against one parameter: a point a case, joined where only
// that parameter changes, each line named by the others' values. The case
// chosen ringed; a click on a point chooses its case.
class SweepPlot : public Graph
{
    Q_OBJECT
public:
    explicit SweepPlot(QWidget *parent = nullptr);
    void setSeries(std::vector<core::SweepSeries> series, const QString &x, const QString &y,
                   const QString &lines = {});
    void setChosen(int number);
    int chosenCase() const { return m_chosen; }
    const std::vector<core::SweepSeries> &series() const { return m_series; }
    // Where a case's point is drawn; null if it has none.
    QPointF pointOf(int number) const;
    bool hasGraph() const override;
    QSize sizeHint() const override { return {360, 220}; }

signals:
    void chosen(int number);

protected:
    void draw(QPainter &p) override;
    void mousePressEvent(QMouseEvent *) override;

private:
    struct Axes;
    Axes axes() const;
    std::vector<core::SweepSeries> m_series;
    QString m_x, m_y, m_lines;  // m_lines: what the lines differ in
    int m_chosen = 0;
};

class SweepPanel : public QWidget
{
    Q_OBJECT
public:
    explicit SweepPanel(QWidget *parent = nullptr);

    // The study open: its plan and cases, read from beside it. A case's own
    // study (<study>-sweep/cases/<n>) leaves the panel on the study it is a
    // case of, with the way back to it.
    void setStudy(const core::Study &study);
    // Another program at work: the plan cannot be run.
    void setBusy(bool busy);
    // The cases read again, soon: many ask as cases end.
    void refresh();
    void reload();

    QString study() const { return m_study.folder; }  // the one varied
    const core::SweepTable &table() const { return m_table; }
    // A Gmsh script's or a FreeCAD file's dimensions offered; a FreeCAD
    // file's once FreeCAD has read them.
    bool addScript(const QString &path);

    // The plan as the rows say it; *error if it cannot be run yet.
    core::Sweep plan(QString *error) const;

signals:
    // The plan is written; to be run by gf-study sweep.
    void runAsked(const QString &plan, const QString &folder, int jobs);
    // A study to open: a case's, or the one varied.
    void openAsked(const QString &folder);
    // To be run by gf-study train: a model of the cases, in a new folder.
    void trainAsked(const QString &sweep, const QString &model);
    void problem(const QString &message);

private:
    struct Choice {  // what a row may vary
        QString text, now;
        core::SweepParameter parameter;  // without its values
    };
    void fillChoices();
    void addRow(const core::SweepParameter *parameter = nullptr);
    void readPlan();
    void changed();
    // Why no model can be trained on the cases; empty if one can.
    QString whyNotTrained() const;
    void run();
    void fillTable();
    void draw();
    void choose(int number);

    core::Study m_study;
    QString m_opened;  // the study open in the window, m_study's or a case's
    // What a kept plan says that the panel has no field for goes on.
    bool m_nearest = core::Sweep().nearest;
    decltype(core::Sweep::seed) m_seed = core::Sweep().seed;
    std::vector<Choice> m_choices;
    QStringList m_scripts;
    // A FreeCAD file's dimensions, read by FreeCAD (seconds, so not on this
    // thread), and the time of the file they were read from.
    struct Dimensions {
        std::vector<core::ScriptConstant> are;
        QDateTime of;
    };
    std::map<QString, Dimensions> m_dimensions;
    QStringList m_reading;  // files being read
    void readDimensions(const QString &file);
    void showReading();
    core::SweepTable m_table;
    bool m_busy = false, m_filling = false, m_isOld = false;
    QTimer m_soon;

    QLabel *m_of = nullptr, *m_count = nullptr, *m_old = nullptr;
    QTableWidget *m_rows = nullptr, *m_cases = nullptr;
    QComboBox *m_kind = nullptr, *m_x = nullptr, *m_y = nullptr;
    QSpinBox *m_sample = nullptr, *m_jobs = nullptr;
    bool eventFilter(QObject *watched, QEvent *event) override;
    QPointer<QWidget> m_touched;  // the plan's cell last clicked or typed in
    QPushButton *m_run = nullptr, *m_remove = nullptr, *m_add = nullptr, *m_script = nullptr, *m_open = nullptr, *m_train = nullptr,
                *m_back = nullptr;
    SweepPlot *m_plot = nullptr;
};

} // namespace gf::gui
