#include "gui/PredictPanel.h"

#include "core/FileWrite.h"
#include "core/Sweep.h"
#include "gui/Tone.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace gf::gui {

namespace {

QJsonObject object(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

void tint(QLabel *label, Tone tone)
{
    QPalette p = label->palette();
    p.setColor(QPalette::WindowText, toneColour(tone));
    label->setPalette(p);
}

} // namespace

QString predictionFolder(const QString &studyFolder)
{
    return QDir::cleanPath(QFileInfo(studyFolder).absoluteFilePath()) + "-prediction";
}

namespace {
int lastPrediction(const QString &studyFolder)
{
    int last = 0;
    for (const QString &n : QDir(predictionFolder(studyFolder)).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        last = std::max(last, n.toInt());
    return last;
}
} // namespace

QString latestPrediction(const QString &studyFolder)
{
    // results.json is written last: without it one was cut short.
    for (int n = lastPrediction(studyFolder); n > 0; --n)
        if (const QString at = QString("%1/%2/results/results").arg(predictionFolder(studyFolder)).arg(n);
            QFile::exists(at + ".json"))
            return at + ".vtkhdf";
    return {};
}

PredictPanel::PredictPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("predictPanel"));
    // Scrolled when low, as the Parameter Study's.
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    all->addWidget(scroll);
    auto *inside = new QWidget(scroll);
    scroll->setWidget(inside);
    auto *sides = new QHBoxLayout(inside);
    sides->setContentsMargins(6, 4, 6, 4);
    sides->setSpacing(16);

    // Asked, on the left.
    auto *left = new QVBoxLayout;
    left->setSpacing(4);
    auto *of = new QHBoxLayout;
    m_of = new QLabel(inside);
    m_of->setObjectName(QStringLiteral("predictModel"));
    m_of->setWordWrap(true);
    m_choose = new QPushButton(tr("Model..."), inside);
    m_choose->setObjectName(QStringLiteral("predictChoose"));
    m_choose->setToolTip(tr("The folder of a model trained on this study (its model.json)"));
    of->addWidget(m_of, 1);
    of->addWidget(m_choose, 0, Qt::AlignTop);
    m_form = new QWidget(inside);
    m_grid = new QGridLayout(m_form);
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setVerticalSpacing(3);
    m_grid->setColumnStretch(2, 1);
    m_state = new QLabel(inside);
    m_state->setObjectName(QStringLiteral("predictState"));
    m_state->setWordWrap(true);
    auto *go = new QHBoxLayout;
    m_predict = new QPushButton(tr("Predict"), inside);
    m_predict->setObjectName(QStringLiteral("predictRun"));
    m_predict->setToolTip(tr("What the model says at these values, in place of a solve"));
    m_solve = new QPushButton(tr("Solve This One"), inside);
    m_solve->setObjectName(QStringLiteral("predictSolve"));
    m_solve->setToolTip(tr("The same values solved, a study of its own beside this one, and the prediction set against it"));
    go->addWidget(m_predict);
    go->addWidget(m_solve);
    go->addStretch();
    left->addLayout(of);
    left->addWidget(m_form);
    left->addWidget(m_state);
    left->addLayout(go);
    left->addStretch();

    // Said, on the right.
    auto *right = new QVBoxLayout;
    right->setSpacing(6);
    m_said = new QLabel(inside);
    m_said->setObjectName(QStringLiteral("predictSaid"));
    m_against = new QLabel(inside);
    m_against->setObjectName(QStringLiteral("predictAgainst"));
    for (QLabel *l : {m_said, m_against}) {
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }
    auto *after = new QHBoxLayout;
    m_open = new QPushButton(tr("Open the Solved One"), inside);
    m_open->setObjectName(QStringLiteral("predictOpen"));
    m_back = new QPushButton(tr("Show the Study's Results"), inside);
    m_back->setObjectName(QStringLiteral("predictBack"));
    after->addWidget(m_open);
    after->addWidget(m_back);
    after->addStretch();
    right->addWidget(m_said);
    right->addWidget(m_against);
    right->addLayout(after);
    right->addStretch();
    sides->addLayout(left, 1);
    sides->addLayout(right, 1);

    connect(m_choose, &QPushButton::clicked, this, [this] {
        const QString folder = QFileDialog::getExistingDirectory(this, tr("The model's folder"),
                                                                 QFileInfo(m_study.folder).absolutePath());
        if (!folder.isEmpty())
            setModel(folder);
    });
    connect(m_predict, &QPushButton::clicked, this, &PredictPanel::predict);
    connect(m_solve, &QPushButton::clicked, this, &PredictPanel::solve);
    connect(m_open, &QPushButton::clicked, this, [this] {
        const core::SweepTable t = core::readSweepTable(predictionFolder(m_study.folder) + "/solved");
        if (!t.cases.empty())
            emit openAsked(t.cases[0].folder);
    });
    connect(m_back, &QPushButton::clicked, this, [this] {
        if (m_opened == m_study.folder)
            emit solvedAsked();
        else
            emit openAsked(m_study.folder);
    });
    setStudy({});
}

void PredictPanel::setStudy(const core::Study &open)
{
    // The prediction solved leaves the panel on the study it is of, with
    // the way back to it.
    core::Study study = open;
    m_opened = open.folder;
    const QString at = QDir::cleanPath(QFileInfo(open.folder).absoluteFilePath());
    if (const qsizetype end = at.lastIndexOf("-prediction/solved/cases/"); end > 0 && QFile::exists(at.left(end) + "/study.json")) {
        QString error;
        study = core::readStudy(at.left(end), &error);
    }
    const bool same = study.folder == m_study.folder;
    m_study = study;
    if (!same) {
        m_folder.clear();
        m_model = {};
        // The one chosen for it before, else one beside it.
        const QDir folder(predictionFolder(study.folder));
        const QString kept = object(folder.filePath("model.json"))["model"].toString();
        if (!study.folder.isEmpty())
            for (const QString &at : {kept.isEmpty() ? QString() : QDir::cleanPath(folder.absoluteFilePath(kept)),
                                      QFileInfo(study.folder).absoluteDir().filePath("model")})
                if (m_folder.isEmpty() && !at.isEmpty() && QFile::exists(at + "/model.json")) {
                    QString error;
                    const core::ReducedModel m = core::readReducedModel(at, &error, false);
                    if (error.isEmpty()) {
                        m_model = m;
                        m_folder = at;
                    }
                }
        fillForm();
    }
    m_fits = !m_folder.isEmpty()
             && core::modelIsOf(m_model, object(QDir(study.folder).filePath("study.json")), study.folder);
    m_choose->setEnabled(!study.folder.isEmpty());
    reload();
}

bool PredictPanel::setModel(const QString &folder)
{
    QString error;
    const core::ReducedModel m = core::readReducedModel(folder, &error, false);
    if (!error.isEmpty()) {
        emit problem(error);
        return false;
    }
    const QDir keep(predictionFolder(m_study.folder));
    if (!QDir().mkpath(keep.path())
        || !core::replaceFile(keep.filePath("model.json"),
                              QJsonDocument(QJsonObject{{"model", keep.relativeFilePath(folder)}}).toJson(), &error)) {
        emit problem(tr("Cannot keep which model: %1").arg(error.isEmpty() ? keep.path() : error));
        return false;
    }
    m_model = m;
    m_folder = folder;
    m_fits = core::modelIsOf(m, object(QDir(m_study.folder).filePath("study.json")), m_study.folder);
    fillForm();
    reload();
    return true;
}

QString PredictPanel::measured() const
{
    const QJsonObject held = m_model.json["measured error"].toObject()["held out"].toObject();
    if (held["cases"].toInt() < 1)
        return tr("its error was not measured");
    auto percent = [&](const char *what) {
        const double v = held[what].toDouble();
        return v < 0.01 ? tr("under 0.01") : core::tableNumber(QString::number(v, 'g', 2).toDouble());
    };
    return tr("on %1 solves it had not seen, its peak von Mises stress was %2 % off on average, %3 % at worst")
        .arg(held["cases"].toInt())
        .arg(percent("peak von Mises, mean %"), percent("peak von Mises, worst %"));
}

void PredictPanel::setBusy(bool busy)
{
    m_busy = busy;
    changed();
}

void PredictPanel::fillForm()
{
    for (const Row &r : m_rows) {
        const int at = m_grid->indexOf(r.value);
        int row = 0, column = 0, down = 0, across = 0;
        m_grid->getItemPosition(at, &row, &column, &down, &across);
        delete m_grid->itemAtPosition(row, 0)->widget();
        delete r.value;
        delete r.said;
    }
    m_rows.clear();
    const std::vector<core::Variable> now = core::studyVariables(m_study);
    auto add = [&](const QString &name, const QString &unit, double usual, const core::SweepParameter &where) {
        Row r{name, unit};
        double value = usual;
        for (const core::Variable &v : now)  // as the study has it
            if (!where.item.isEmpty() && v.item == where.item && v.field == where.field)
                value = v.value;
        const int row = int(m_rows.size());
        r.value = new QLineEdit(core::tableNumber(value), m_form);
        r.value->setObjectName(QStringLiteral("predictValue"));
        r.value->setProperty("input", name);
        r.value->setMaximumWidth(fontMetrics().horizontalAdvance("0000000000") + 16);
        r.said = new QLabel(m_form);
        auto *label = new QLabel(unit.isEmpty() ? name : QString("%1 (%2)").arg(name, unit), m_form);
        label->setBuddy(r.value);
        m_grid->addWidget(label, row, 0);
        m_grid->addWidget(r.value, row, 1);
        m_grid->addWidget(r.said, row, 2);
        connect(r.value, &QLineEdit::textChanged, this, &PredictPanel::changed);
        m_rows.push_back(r);
    };
    for (const auto &p : m_model.parameters) {
        add(p.name, p.unit, p.usual, p.where);
        m_rows.back().from = p.from;
        m_rows.back().to = p.to;
        m_rows.back().ranged = true;
    }
    for (const auto &f : m_model.factors)
        add(f.name, f.unit, f.usual, f.where);
}

std::map<QString, double> PredictPanel::inputs(QString *error) const
{
    error->clear();
    std::map<QString, double> out;
    for (const Row &r : m_rows) {
        bool ok = false;
        const double v = r.value->text().trimmed().toDouble(&ok);
        // What it learnt over a range may be of either sign (a force along
        // -z); what it scales by is above 0.
        if ((!ok || !std::isfinite(v) || !(r.ranged || v > 0)) && error->isEmpty())
            *error = (r.ranged ? tr("%1: a number") : tr("%1: a number above 0")).arg(r.name);
        out[r.name] = v;
    }
    return out;
}

void PredictPanel::changed()
{
    m_of->setText(m_study.folder.isEmpty() ? tr("Open a study to ask a model of it.")
                  : m_folder.isEmpty()     ? tr("No model of this study. One is trained on a parameter study's solves "
                                                "(Parameter Study, Train a Model); or choose its folder.")
                                           : tr("Model: %1, trained on %2; %3")
                                             .arg(m_model.name, m_model.json["trained on"].toString(), measured()));
    QString error;
    inputs(&error);
    bool outside = false;
    for (const Row &r : m_rows) {
        bool ok = false;
        const double v = r.value->text().trimmed().toDouble(&ok);
        const bool out = r.ranged && ok && (v < r.from || v > r.to);
        outside = outside || out;
        r.said->setText(!r.ranged ? tr("any")
                        : out     ? tr("outside %1 to %2").arg(core::tableNumber(r.from), core::tableNumber(r.to))
                                  : tr("%1 to %2").arg(core::tableNumber(r.from), core::tableNumber(r.to)));
        tint(r.said, out ? Tone::Warning : Tone::Detail);
    }
    const bool model = !m_folder.isEmpty();
    m_state->setVisible(model && (!m_fits || !error.isEmpty() || outside));
    m_state->setText(!m_fits ? tr("The model was trained on another study: this one's part, mesh, supports or material "
                                  "are not the same, so it cannot be asked of it.")
                     : !error.isEmpty() ? error
                                        : tr("Outside what the model was trained over: it answers, but how far off is "
                                             "not known. Solve it to be sure."));
    tint(m_state, Tone::Warning);
    m_form->setEnabled(model && m_fits);
    const bool ready = model && m_fits && error.isEmpty() && !m_busy;
    m_predict->setEnabled(ready);
    m_solve->setEnabled(ready && !m_report.isEmpty());
    m_open->setEnabled(!m_busy);
    m_back->setEnabled(!m_busy);
}

void PredictPanel::reload()
{
    const QDir folder(predictionFolder(m_study.folder));
    const QString latest = m_study.folder.isEmpty() || !m_fits ? QString() : latestPrediction(m_study.folder);
    m_report = latest.isEmpty() ? QJsonObject() : object(QFileInfo(latest).dir().filePath("results.json"));
    m_checked = m_report.isEmpty() ? QString() : core::againstSolve(m_report, core::readSweepTable(folder.filePath("solved")));
    const QJsonObject p = m_report.value("prediction").toObject();
    QStringList said;
    if (!m_report.isEmpty()) {
        said = core::predictionWords(m_report);
        const double peak = p["largest von Mises stress"].toDouble();
        said << tr("largest von Mises stress %1 MPa%2")
                    .arg(QString::number(peak, 'g', 5),
                         p["inside"].toBool()
                             ? tr(", give or take %1").arg(QString::number(2 * p["its standard deviation"].toDouble(), 'g', 2))
                             : QString())
             << tr("largest displacement %1 mm").arg(QString::number(p["largest displacement"].toDouble(), 'g', 5));
    }
    m_said->setText(said.join("\n"));
    m_said->setVisible(!said.isEmpty());
    tint(m_said, Tone::Warning);
    m_against->setText(m_checked);
    m_against->setVisible(!m_checked.isEmpty());
    tint(m_against, Tone::Done);
    const bool here = m_opened == m_study.folder;
    m_open->setVisible(!m_checked.isEmpty() && here);
    m_back->setText(here ? tr("Show the Study's Results") : tr("Back to %1").arg(QDir(m_study.folder).dirName()));
    m_back->setVisible(!m_report.isEmpty());
    changed();
}

void PredictPanel::predict()
{
    QString error;
    const auto values = inputs(&error);
    QStringList arguments{"predict", m_folder, "-o",
                          QString("%1/%2").arg(predictionFolder(m_study.folder)).arg(lastPrediction(m_study.folder) + 1)};
    for (const auto &[name, v] : values)
        arguments << "--set" << name + "=" + core::tableNumber(v);
    emit predictAsked(arguments);
}

// The values of the prediction shown, not what was typed since.
void PredictPanel::solve()
{
    std::map<QString, double> values;
    const QJsonObject asked = m_report.value("prediction").toObject()["inputs"].toObject();
    for (auto it = asked.begin(); it != asked.end(); ++it)
        values[it.key()] = it.value().toDouble();
    const QDir folder(predictionFolder(m_study.folder) + "/solved");
    QString error;
    core::Sweep plan = core::solveInstead(m_model, m_folder, values, folder.relativeFilePath(m_study.folder), &error);
    for (core::SweepParameter &p : plan.parameters)
        if (!p.script.isEmpty())
            p.script = folder.relativeFilePath(p.script);
    if (error.isEmpty() && !QDir().mkpath(folder.path()))
        error = tr("cannot make %1").arg(folder.path());
    if (error.isEmpty())
        core::replaceFile(folder.filePath("plan.json"), QJsonDocument(core::sweepJson(plan)).toJson(), &error);
    if (!error.isEmpty()) {
        emit problem(tr("Cannot solve it: %1").arg(error));
        return;
    }
    emit solveAsked(folder.filePath("plan.json"), folder.path());
}

} // namespace gf::gui
