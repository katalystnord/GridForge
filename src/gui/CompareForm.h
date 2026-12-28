#pragma once

// A comparison with a test's Properties form (homework 3d, 2026-12-15,
// out of the window): the test's curve (TenSense's .vtp), the group of
// faces the force acts on, the extensometer's two points and the model's
// share of the test piece. Or a field a camera measured (SurView's .vtu):
// then the face it saw, its landmarks' points on the part, typed or clicked,
// and the symmetry faces the model is mirrored in, in place of the
// extensometer. A new one kept in the study, a kept one changed
// or taken out, by the form; it says what it did (edited) or why not
// (problem). The window says it, opens the study again, and runs a kept
// or changed comparison on the results there are.

#include <QJsonObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <array>
#include <utility>
#include <vector>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLineEdit;

namespace gf::gui {

class CompareForm : public QWidget
{
    Q_OBJECT
public:
    struct Context {
        QString folder;          // the study's
        QStringList faceGroups;  // the study's groups of faces, in order
        // A kept comparison's (kind "compare"): its step's id, its curve's
        // file, and its parameters. Empty id for a new one.
        QString id;
        QString file;
        QString forceOn;
        QString gaugeFrom, gaugeTo;  // "x, y, z"
        int modelShare = 1;
        QJsonObject seen;            // a kept field's own parameters (study spec 2.5)
        QStringList symmetryGroups;  // the groups held as planes of symmetry
    };

    explicit CompareForm(const Context &context, QWidget *parent = nullptr);

    // The landmark waiting for a click on the part, empty for none; and the
    // place clicked, put into its field.
    QString landmarkWanted() const { return m_wanted; }
    void setLandmark(const std::array<double, 3> &at);

signals:
    // The study changed: `message` to say, and the tree row to select once
    // it is opened again ("compare:<id>" for one kept or changed, which
    // the window then runs; empty once taken out).
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);
    // A landmark's button: the window takes the next click on the part for it.
    void landmarkClickWanted(const QString &name);

private:
    // The rows for the file named: a curve's or a field's.
    void showRows(const QString &path);
    QJsonObject seenParameters(QString *why) const;

    Context m_context;
    QFormLayout *m_form = nullptr;
    QComboBox *m_forceOn = nullptr, *m_seenOn = nullptr;
    QLineEdit *m_from = nullptr, *m_to = nullptr, *m_time = nullptr;
    QWidget *m_marks = nullptr, *m_mirrors = nullptr;
    std::vector<std::pair<QString, QLineEdit *>> m_landmarks;
    std::vector<std::pair<QString, QCheckBox *>> m_mirrorIn;
    QString m_wanted, m_shown;
    bool m_field = false;
};

} // namespace gf::gui
