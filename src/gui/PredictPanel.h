#pragma once

// The Prediction dock (docs/parameter-studies.md): what a trained model
// (core/ReducedModel) says of the study open, at values typed here, in
// place of a solve; and the same values solved, to check it. The model is
// asked, and the solve run, by gf-study in a process of its own, into
// <study>-prediction beside the study, which itself is not touched.

#include "core/ReducedModel.h"
#include "core/Study.h"

#include <QJsonObject>
#include <QWidget>

#include <vector>

class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;

namespace gf::gui {

// "<study>-prediction" beside it: each prediction kept in a folder of its
// own, 1, 2, ..., as runs are (and on Windows a file the window shows
// cannot be written over).
QString predictionFolder(const QString &studyFolder);
// The latest one's results; empty before any.
QString latestPrediction(const QString &studyFolder);

class PredictPanel : public QWidget
{
    Q_OBJECT
public:
    explicit PredictPanel(QWidget *parent = nullptr);

    // The study open: the model kept for it, or one in the folder "model"
    // beside it, taken up.
    void setStudy(const core::Study &study);
    void setBusy(bool busy);
    // What was predicted, and solved to check it, read again.
    void reload();
    bool setModel(const QString &folder);

    QString study() const { return m_study.folder; }
    // The error the model showed on the solves held out of its training.
    QString measured() const;
    // How the prediction did against its solve; empty before one.
    QString checked() const { return m_checked; }

signals:
    // To be run by gf-study predict; its results in a new folder.
    void predictAsked(const QStringList &arguments);
    // To be run by gf-study sweep: the same values, one case.
    void solveAsked(const QString &plan, const QString &folder);
    void openAsked(const QString &study);
    void solvedAsked();  // the study's own results shown again
    void problem(const QString &message);

private:
    void fillForm();
    void changed();
    // The values typed; *error, by name, if one is no number.
    std::map<QString, double> inputs(QString *error) const;
    void predict();
    void solve();

    struct Row {
        QString name, unit;
        double from = 0, to = 0;
        bool ranged = false;
        QLineEdit *value = nullptr;
        QLabel *said = nullptr;
    };
    core::Study m_study;  // the one asked about
    QString m_opened;     // the one open: m_study, or its prediction solved
    core::ReducedModel m_model;
    QString m_folder;  // the model's; empty for none
    bool m_fits = false, m_busy = false;
    QJsonObject m_report;  // the last prediction's
    QString m_checked;
    std::vector<Row> m_rows;
    QLabel *m_of = nullptr, *m_state = nullptr, *m_said = nullptr, *m_against = nullptr;
    QWidget *m_form = nullptr;
    QGridLayout *m_grid = nullptr;
    QPushButton *m_choose = nullptr, *m_predict = nullptr, *m_solve = nullptr, *m_open = nullptr, *m_back = nullptr;
};

} // namespace gf::gui
