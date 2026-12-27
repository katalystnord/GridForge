#pragma once

// The material window (docs/material-window.md, step 3): a dialog for
// choosing a material card. Left, the libraries as a tree (Favorites and
// Recent first, then each library by its groups), a search box and a
// value range above it; right, the chosen card in full, its values in the
// study's units with where each came from and what the study needs, and
// the ticked cards side by side. "Import cards..." copies cards into the
// user's library (core/MaterialImport). OK gives the card; library cards
// are never written from here. Its logic is core/MaterialChoice and
// core/MaterialSearch; Favorites and Recent come in and go out by value,
// for the caller to keep in the settings.

#include "core/MaterialChoice.h"
#include "core/MaterialLibrary.h"

#include <QDialog>
#include <QStringList>

#include <vector>

class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace gf::gui {

class MaterialWindow : public QDialog
{
    Q_OBJECT
public:
    struct Context {
        std::vector<core::LibraryFolder> libraries;  // GridForge's own, then the user's
        QString userLibrary;                         // where imported cards go
        core::Units units = core::Units::MillimetreNewtonSecond;
        QStringList needed;  // core::neededValues of the study
        QStringList favorites, recent;  // core::cardKey's
        bool offerBlank = false;        // "Blank material": no card, values typed
        bool ceramics = false;          // the piezoelectric ceramics (core/Ceramic) too, first
    };

    explicit MaterialWindow(const Context &context, QWidget *parent = nullptr);

    // The card chosen (after OK), or the one shown; null for none.
    const core::LibraryCard *chosen() const;
    QStringList favorites() const { return m_favorites; }
    QStringList recent() const { return m_recent; }
    // True when closed by "Blank material" (chosen() is then null).
    bool blank() const { return m_blank; }
    // Whether a card is one of the ceramics; its name is core::ceramic's.
    static bool isCeramic(const core::LibraryCard &card);

public slots:
    // Copies cards and folders of cards into the user's library, shows
    // them, and says what was imported and what was not, and why.
    void importFrom(const QStringList &sources);

private:
    void load();      // reads the libraries again
    void fillTree();  // the tree from the cards, Favorites and Recent
    void filter();    // shows the cards the search and range match
    void show(const core::LibraryCard *card);
    void compare();
    void accept() override;

    Context m_context;
    std::vector<core::LibraryCard> m_cards;
    QStringList m_favorites, m_recent;
    int m_shown = -1;
    bool m_blank = false;  // the card in the right pane, an index in m_cards

    QLineEdit *m_search = nullptr;
    QComboBox *m_rangeKey = nullptr;
    QLineEdit *m_rangeMin = nullptr, *m_rangeMax = nullptr;
    QTreeWidget *m_tree = nullptr;
    QLabel *m_about = nullptr;
    QPushButton *m_favorite = nullptr;
    QTableWidget *m_values = nullptr, *m_compare = nullptr;
    QTabWidget *m_tabs = nullptr;
    QLabel *m_imported = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
};

} // namespace gf::gui
