// gui/MaterialWindow: choosing a material card (docs/material-window.md,
// step 3), apart from the main window: the libraries as a tree, search,
// a card's values with their sources and what the study needs, cards
// compared, Favorites and Recent, importing. Qt's offscreen platform: no
// display needed. Fixtures: fixtures/material-library, fixtures/materials.

#include "gui/MaterialWindow.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTreeWidget>

#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::gui;
using gf::core::Units;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif

namespace {

int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                           \
    void name();                             \
    static Register reg_##name(#name, name); \
    void name()
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

const QString root = QString(GF_FIXTURES) + "/material-library";

MaterialWindow::Context context(const QString &mine = root + "/user")
{
    MaterialWindow::Context c;
    c.libraries = {{"Built-in", root + "/builtin"}, {"Mine", mine}};
    c.userLibrary = mine;
    c.units = Units::MillimetreNewtonSecond;
    c.needed = {"YoungsModulus", "PoissonRatio"};
    return c;
}

template <class T> T *field(MaterialWindow &w, const char *name)
{
    return w.findChild<T *>(name);
}

QTreeWidgetItem *cardItem(QTreeWidget *tree, const QString &name)
{
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->text(0) == name && (*it)->data(0, Qt::UserRole).isValid())
            return *it;
    return nullptr;
}

// The cards the tree shows now (an item and every one above it shown).
QStringList shownCards(QTreeWidget *tree)
{
    QStringList out;
    for (QTreeWidgetItemIterator it(tree); *it; ++it) {
        if (!(*it)->data(0, Qt::UserRole).isValid())
            continue;
        bool shown = true;
        for (QTreeWidgetItem *i = *it; i; i = i->parent())
            shown = shown && !i->isHidden();
        if (shown && (*it)->parent() && (*it)->parent()->text(0) != "Recent"
            && (*it)->parent()->text(0) != "Favorites")
            out << (*it)->text(0);
    }
    out.sort();
    return out;
}

QStringList tableColumn(QTableWidget *t, int column)
{
    QStringList out;
    for (int r = 0; t && r < t->rowCount(); ++r)
        out << (t->item(r, column) ? t->item(r, column)->text() : QString());
    return out;
}

void choose(MaterialWindow &w, const QString &name)
{
    auto *tree = field<QTreeWidget>(w, "materialTree");
    tree->setCurrentItem(cardItem(tree, name));
}

QPushButton *ok(MaterialWindow &w)
{
    return field<QDialogButtonBox>(w, "materialButtons")->button(QDialogButtonBox::Ok);
}

} // namespace

CASE(every_library_is_a_branch_with_its_groups_under_it)
{
    MaterialWindow w(context());
    auto *tree = field<QTreeWidget>(w, "materialTree");
    CHECK(tree && tree->topLevelItemCount() == 2);
    CHECK(tree && tree->topLevelItem(0)->text(0) == "Built-in" && tree->topLevelItem(1)->text(0) == "Mine");
    QStringList groups;
    for (int i = 0; tree && i < tree->topLevelItem(0)->childCount(); ++i)
        groups << tree->topLevelItem(0)->child(i)->text(0);
    CHECK(groups == QStringList({"Fluid", "Standard"}));
    CHECK(shownCards(tree).size() == 7);
}

// FreeCAD's appearance cards hold colors and no value a solver reads:
// not offered for a study (docs/material-window.md, left for the window).
CASE(a_card_with_only_an_appearance_is_not_offered)
{
    MaterialWindow w(context());
    CHECK(!cardItem(field<QTreeWidget>(w, "materialTree"), "Steel"));
}

CASE(nothing_is_chosen_until_a_card_is_and_ok_waits_for_one)
{
    MaterialWindow w(context());
    CHECK(!w.chosen());
    CHECK(!ok(w)->isEnabled());
}

CASE(search_shows_only_the_cards_that_match)
{
    MaterialWindow w(context());
    field<QLineEdit>(w, "materialSearch")->setText("s235");
    CHECK(shownCards(field<QTreeWidget>(w, "materialTree")) == QStringList({"My-S235", "S235JR"}));
    field<QLineEdit>(w, "materialSearch")->setText("en10025");
    CHECK(shownCards(field<QTreeWidget>(w, "materialTree")) == QStringList({"S235JR"}));
}

CASE(a_range_shows_only_the_cards_within_it)
{
    MaterialWindow w(context());
    field<QComboBox>(w, "rangeKey")->setCurrentIndex(1);  // Young's modulus (MPa)
    field<QLineEdit>(w, "rangeMin")->setText("200000");
    // S235JR 210000 MPa, My-S235 205000; Orphan 70000 and Loop-A 1000 not.
    CHECK(shownCards(field<QTreeWidget>(w, "materialTree")) == QStringList({"My-S235", "S235JR"}));
    field<QLineEdit>(w, "rangeMax")->setText("206000");
    CHECK(shownCards(field<QTreeWidget>(w, "materialTree")) == QStringList({"My-S235"}));
}

CASE(choosing_a_card_shows_its_values_and_where_each_came_from)
{
    MaterialWindow w(context());
    choose(w, "S235JR");
    auto *values = field<QTableWidget>(w, "materialValues");
    CHECK(tableColumn(values, 0) == QStringList({"Young's modulus", "Poisson's ratio", "Density", "Thermal expansion"}));
    CHECK(tableColumn(values, 1) == QStringList({"210000", "0.3", "7.8e-09", "1.1e-05"}));
    CHECK(tableColumn(values, 2) == QStringList({"MPa", "", "t/mm^3", "1/K"}));
    CHECK(tableColumn(values, 3) == QStringList({"needed", "needed", "", ""}));
    CHECK(tableColumn(values, 4).value(0) == "210000 MPa, Steel-S235JR.FCMat line 28");
    // The card in full, never cut short.
    CHECK(field<QLabel>(w, "materialAbout")->text().contains(root + "/builtin/Standard/Metal/Steel/Steel-S235JR.FCMat"));
    CHECK(field<QLabel>(w, "materialAbout")->text().contains("EN 10025"));
    CHECK(ok(w)->isEnabled());
}

CASE(a_needed_value_the_card_lacks_is_marked_missing)
{
    MaterialWindow w(context());
    choose(w, "Water");
    auto *values = field<QTableWidget>(w, "materialValues");
    CHECK(tableColumn(values, 3).contains("missing"));
    CHECK(field<QLabel>(w, "materialAbout")->text().contains("no Young's modulus, no Poisson's ratio"));
    CHECK(ok(w)->isEnabled());  // chosen, then given in Properties
}

CASE(a_card_that_cannot_be_used_cannot_be_chosen_and_says_why)
{
    MaterialWindow w(context());
    choose(w, "Loop-A");
    CHECK(!ok(w)->isEnabled());
    CHECK(field<QLabel>(w, "materialAbout")->text().contains("inherits from itself"));
}

CASE(ticking_cards_compares_them_side_by_side)
{
    MaterialWindow w(context());
    auto *tree = field<QTreeWidget>(w, "materialTree");
    cardItem(tree, "S235JR")->setCheckState(0, Qt::Checked);
    cardItem(tree, "My-S235")->setCheckState(0, Qt::Checked);
    auto *compare = field<QTableWidget>(w, "materialCompare");
    CHECK(compare && compare->columnCount() == 2);
    CHECK(compare && compare->horizontalHeaderItem(0)->text() == "S235JR");
    CHECK(tableColumn(compare, 1).value(0) == "205000");
    CHECK(compare && compare->verticalHeaderItem(0)->text() == "Young's modulus (MPa)");
}

CASE(ok_gives_the_card_and_puts_it_first_in_recent)
{
    auto c = context();
    c.recent = {"Built-in:Fluid/Water.FCMat"};
    MaterialWindow w(c);
    choose(w, "S235JR");
    ok(w)->click();
    CHECK(w.result() == QDialog::Accepted);
    CHECK(w.chosen() && w.chosen()->card.name == "S235JR");
    CHECK(w.recent() == QStringList({"Built-in:Standard/Metal/Steel/Steel-S235JR.FCMat", "Built-in:Fluid/Water.FCMat"}));
}

CASE(recent_and_favorites_are_branches_of_their_own)
{
    auto c = context();
    c.recent = {"Built-in:Fluid/Water.FCMat", "Gone:Nowhere.FCMat"};  // a card no longer there: left out
    c.favorites = {"Mine:Orphan.FCMat"};
    MaterialWindow w(c);
    auto *tree = field<QTreeWidget>(w, "materialTree");
    CHECK(tree->topLevelItem(0)->text(0) == "Favorites" && tree->topLevelItem(0)->childCount() == 1
          && tree->topLevelItem(0)->child(0)->text(0) == "Orphan");
    CHECK(tree->topLevelItem(1)->text(0) == "Recent" && tree->topLevelItem(1)->childCount() == 1
          && tree->topLevelItem(1)->child(0)->text(0) == "Water");
}

CASE(a_card_is_made_a_favorite_and_unmade)
{
    MaterialWindow w(context());
    choose(w, "S235JR");
    auto *star = field<QPushButton>(w, "materialFavorite");
    star->click();
    CHECK(w.favorites() == QStringList({"Built-in:Standard/Metal/Steel/Steel-S235JR.FCMat"}));
    CHECK(field<QTreeWidget>(w, "materialTree")->topLevelItem(0)->text(0) == "Favorites");
    choose(w, "S235JR");
    field<QPushButton>(w, "materialFavorite")->click();
    CHECK(w.favorites().isEmpty());
}

// COMSOL's Blank Material: a material with no card, its values typed.
// Offered when adding a material, not when changing a material's card.
CASE(a_blank_material_is_offered_when_adding_one)
{
    auto c = context();
    {
        MaterialWindow w(c);
        CHECK(!field<QPushButton>(w, "blankMaterial") || !field<QPushButton>(w, "blankMaterial")->isVisibleTo(&w));
    }
    c.offerBlank = true;
    MaterialWindow w(c);
    auto *blank = field<QPushButton>(w, "blankMaterial");
    CHECK(blank && blank->isVisibleTo(&w));
    if (blank)
        blank->click();
    CHECK(w.result() == QDialog::Accepted && w.blank() && !w.chosen());
}

CASE(imported_cards_appear_in_the_users_library_and_it_says_so)
{
    QTemporaryDir mine;
    MaterialWindow w(context(mine.path()));
    w.importFrom({QString(GF_FIXTURES) + "/materials/Steel-Generic.FCMat",
                  QString(GF_FIXTURES) + "/materials/broken.FCMat"});
    CHECK(cardItem(field<QTreeWidget>(w, "materialTree"), "Steel-Generic"));
    const QString said = field<QLabel>(w, "materialImported")->text();
    CHECK(said.contains("1 card imported"));
    CHECK(said.contains("broken.FCMat: not a material card"));
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_LOGGING_RULES", "qt.svg=false");
    QApplication app(argc, argv);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
