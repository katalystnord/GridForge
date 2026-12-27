#pragma once

// The Properties form for a group of faces held at a potential (study spec
// 4.16), in place of the load form when the study is an electric field or
// current (4.17), which may be given its amperes instead:
//
//   Potential  1000 V
//   [Apply] [Delete]
//
// Every face given none has no charge on it, or no current through it.

#include <QJsonObject>
#include <QWidget>

class QComboBox;
class QLineEdit;

namespace gf::gui {

class PotentialForm : public QWidget
{
    Q_OBJECT
public:
    // `editing` one that is there, as `entry` has it; else one for new faces.
    // `current`: a current's, which may be given in place of the potential.
    PotentialForm(bool editing, const QJsonObject &entry, bool current, QWidget *parent = nullptr);

    // The entry study.json holds for it on `group`; empty, with *problem, if
    // what is typed is no potential.
    QJsonObject entry(const QString &group, QString *problem) const;
    // What another form of new faces was given, kept as one more is picked.
    void takeFrom(const PotentialForm &other);
    bool pending() const;  // typed, and not applied

signals:
    void applyClicked();
    void removeClicked();

private:
    bool amps() const;
    QComboBox *m_what = nullptr;  // a current's: "potential" or "current"
    QLineEdit *m_value = nullptr;
};

} // namespace gf::gui
