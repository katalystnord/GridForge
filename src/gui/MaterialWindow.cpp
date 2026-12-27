#include "gui/MaterialWindow.h"
#include "core/Ceramic.h"

#include "core/MaterialImport.h"
#include "core/MaterialSearch.h"
#include "gui/Tone.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <limits>
#include <map>

namespace gf::gui {

namespace {

const QString ceramicLibrary = QStringLiteral("Piezoelectric ceramics");

const QStringList rangeKeys = {"", "YoungsModulus", "PoissonRatio", "Density", "KinematicViscosity",
                               "ThermalConductivity", "ThermalExpansionCoefficient", "SpecificHeat", "RelativePermittivity", "ElectricalConductivity", "SpeedOfSound", "RelativePermeability"};

QTableWidgetItem *cell(const QString &text)
{
    auto *item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

// A number typed in a range field, or none for an empty field.
std::optional<double> bound(const QLineEdit *field)
{
    bool ok = false;
    const double v = field->text().trimmed().toDouble(&ok);
    return ok ? std::optional<double>(v) : std::nullopt;
}

} // namespace

MaterialWindow::MaterialWindow(const Context &context, QWidget *parent)
    : QDialog(parent), m_context(context), m_favorites(context.favorites), m_recent(context.recent)
{
    setWindowTitle(tr("Material"));
    resize(980, 620);

    // Left: search, a range, the tree; import beneath.
    auto *left = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    m_search = new QLineEdit(left);
    m_search->setObjectName(QStringLiteral("materialSearch"));
    m_search->setPlaceholderText(tr("Search: a name, a standard (EN 10025) or a number (1.0037)"));
    m_search->setClearButtonEnabled(true);
    leftLayout->addWidget(m_search);
    auto *range = new QWidget(left);
    auto *rangeLayout = new QHBoxLayout(range);
    rangeLayout->setContentsMargins(0, 0, 0, 0);
    m_rangeKey = new QComboBox(range);
    m_rangeKey->setObjectName(QStringLiteral("rangeKey"));
    for (const QString &key : rangeKeys) {
        if (key.isEmpty()) {
            m_rangeKey->addItem(tr("Any values"));
            continue;
        }
        const QString unit = core::valueUnit(key, context.units);
        m_rangeKey->addItem(unit.isEmpty() ? core::valueLabel(key)
                                           : QString("%1 (%2)").arg(core::valueLabel(key), unit));
    }
    m_rangeMin = new QLineEdit(range);
    m_rangeMin->setObjectName(QStringLiteral("rangeMin"));
    m_rangeMin->setPlaceholderText(tr("from"));
    m_rangeMax = new QLineEdit(range);
    m_rangeMax->setObjectName(QStringLiteral("rangeMax"));
    m_rangeMax->setPlaceholderText(tr("to"));
    rangeLayout->addWidget(m_rangeKey, 2);
    rangeLayout->addWidget(m_rangeMin, 1);
    rangeLayout->addWidget(m_rangeMax, 1);
    leftLayout->addWidget(range);
    m_tree = new QTreeWidget(left);
    m_tree->setObjectName(QStringLiteral("materialTree"));
    m_tree->setHeaderHidden(true);
    m_tree->setToolTip(tr("Tick two or more cards to compare them"));
    leftLayout->addWidget(m_tree, 1);
    auto *imports = new QWidget(left);
    auto *importLayout = new QHBoxLayout(imports);
    importLayout->setContentsMargins(0, 0, 0, 0);
    auto *importCards = new QPushButton(tr("Import cards..."), imports);
    importCards->setObjectName(QStringLiteral("importCards"));
    importCards->setToolTip(tr("Copy FreeCAD material cards (.FCMat) into your own library"));
    auto *importFolder = new QPushButton(tr("Import a folder..."), imports);
    importFolder->setObjectName(QStringLiteral("importFolder"));
    importFolder->setToolTip(tr("Copy every card in a folder into your own library, its subfolders as groups"));
    importLayout->addWidget(importCards);
    importLayout->addWidget(importFolder);
    importLayout->addStretch(1);
    leftLayout->addWidget(imports);
    m_imported = new QLabel(left);
    m_imported->setObjectName(QStringLiteral("materialImported"));
    m_imported->setWordWrap(true);
    m_imported->setTextInteractionFlags(Qt::TextSelectableByMouse);
    leftLayout->addWidget(m_imported);

    // Right: the card in full and its values; the ticked cards compared.
    m_tabs = new QTabWidget(this);
    auto *cardPage = new QWidget(m_tabs);
    auto *cardLayout = new QVBoxLayout(cardPage);
    m_about = new QLabel(cardPage);
    m_about->setTextFormat(Qt::RichText);  // its own words, each value escaped
    m_about->setObjectName(QStringLiteral("materialAbout"));
    m_about->setWordWrap(true);  // the card's path in full, never cut short
    m_about->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_about->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_about->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    m_about->setText(tr("Choose a card on the left."));
    cardLayout->addWidget(m_about);
    m_favorite = new QPushButton(tr("Add to Favorites"), cardPage);
    m_favorite->setObjectName(QStringLiteral("materialFavorite"));
    m_favorite->setEnabled(false);
    cardLayout->addWidget(m_favorite, 0, Qt::AlignLeft);
    m_values = new QTableWidget(0, 5, cardPage);
    m_values->setObjectName(QStringLiteral("materialValues"));
    m_values->setHorizontalHeaderLabels({tr("Value"), tr("Amount"), tr("Unit"), tr("This study"), tr("From")});
    m_values->verticalHeader()->hide();
    // Every column as wide as its contents; "From" takes the rest and
    // wraps, so a source is never cut short.
    m_values->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_values->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_values->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_values->setWordWrap(true);
    m_values->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_values->setSelectionMode(QAbstractItemView::NoSelection);
    cardLayout->addWidget(m_values, 1);
    m_tabs->addTab(cardPage, tr("Card"));
    m_compare = new QTableWidget(0, 0, m_tabs);
    m_compare->setObjectName(QStringLiteral("materialCompare"));
    m_compare->setSelectionMode(QAbstractItemView::NoSelection);
    m_tabs->addTab(m_compare, tr("Compare"));

    auto *split = new QSplitter(this);
    split->addWidget(left);
    split->addWidget(m_tabs);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->setObjectName(QStringLiteral("materialButtons"));
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
    // COMSOL's Blank Material: a material of typed values, no card.
    if (context.offerBlank) {
        auto *blank = m_buttons->addButton(tr("Blank material"), QDialogButtonBox::ActionRole);
        blank->setObjectName(QStringLiteral("blankMaterial"));
        blank->setToolTip(tr("A material with no card: its values typed in Properties"));
        connect(blank, &QPushButton::clicked, this, [this] {
            m_blank = true;
            m_shown = -1;
            QDialog::accept();
        });
    }
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(split, 1);
    layout->addWidget(m_buttons);

    connect(m_buttons, &QDialogButtonBox::accepted, this, &MaterialWindow::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_search, &QLineEdit::textChanged, this, &MaterialWindow::filter);
    connect(m_rangeKey, &QComboBox::currentIndexChanged, this, &MaterialWindow::filter);
    connect(m_rangeMin, &QLineEdit::textChanged, this, &MaterialWindow::filter);
    connect(m_rangeMax, &QLineEdit::textChanged, this, &MaterialWindow::filter);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        const QVariant index = item ? item->data(0, Qt::UserRole) : QVariant();
        show(index.isValid() ? &m_cards[index.toULongLong()] : nullptr);
    });
    connect(m_tree, &QTreeWidget::itemChanged, this, [this] { compare(); });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
        if (item && item->data(0, Qt::UserRole).isValid() && m_buttons->button(QDialogButtonBox::Ok)->isEnabled())
            accept();
    });
    connect(m_favorite, &QPushButton::clicked, this, [this] {
        if (m_shown < 0)
            return;
        const QString key = core::cardKey(m_cards[m_shown]);
        if (m_favorites.contains(key))
            m_favorites.removeAll(key);
        else
            m_favorites << key;
        fillTree();
    });
    connect(importCards, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, tr("Material cards to import"), QDir::homePath(),
                                                                tr("FreeCAD material cards (*.FCMat)"));
        if (!files.isEmpty())
            importFrom(files);
    });
    connect(importFolder, &QPushButton::clicked, this, [this] {
        const QString folder = QFileDialog::getExistingDirectory(this, tr("A folder of material cards to import"),
                                                                 QDir::homePath());
        if (!folder.isEmpty())
            importFrom({folder});
    });

    load();
    m_search->setFocus();
}

const core::LibraryCard *MaterialWindow::chosen() const
{
    return m_shown < 0 ? nullptr : &m_cards[m_shown];
}

bool MaterialWindow::isCeramic(const core::LibraryCard &card) { return card.library == ceramicLibrary; }

void MaterialWindow::load()
{
    m_cards = core::readLibrary(m_context.libraries, m_context.units);
    if (m_context.ceramics) {
        std::vector<core::LibraryCard> first;
        for (const core::Ceramic &c : core::ceramics()) {
            core::LibraryCard card;
            card.card.name = c.name;
            card.library = card.libraryId = ceramicLibrary;
            card.path = c.name;
            card.card.values["Density"] = {c.density * (m_context.units == core::Units::MetreNewtonSecond ? 1 : 1e-12), QStringLiteral("TP-226")};
            first.push_back(card);
        }
        m_cards.insert(m_cards.begin(), first.begin(), first.end());
    }
    m_shown = -1;
    fillTree();
}

void MaterialWindow::fillTree()
{
    const QString current = m_shown < 0 ? QString() : core::cardKey(m_cards[m_shown]);
    QSignalBlocker block(m_tree);
    m_tree->clear();
    std::map<QString, size_t> byKey;
    for (size_t i = 0; i < m_cards.size(); ++i)
        byKey.emplace(core::cardKey(m_cards[i]), i);
    QTreeWidgetItem *select = nullptr;
    auto cardItem = [&](QTreeWidgetItem *parent, size_t i, bool tickable) {
        const core::LibraryCard &c = m_cards[i];
        auto *item = new QTreeWidgetItem(parent, {c.card.name});
        item->setData(0, Qt::UserRole, QVariant::fromValue<qulonglong>(i));
        item->setToolTip(0, c.path);
        if (tickable)
            item->setCheckState(0, Qt::Unchecked);
        const QString why = isCeramic(c) ? QString() : core::unusableReason(c, m_context.needed);
        if (!why.isEmpty()) {
            item->setForeground(0, toneColour(c.card.ok() ? Tone::Detail : Tone::Problem));
            item->setToolTip(0, c.path + "\n" + why);
        }
        if (core::cardKey(c) == current && tickable)
            select = item;
        return item;
    };
    // Favorites and Recent first, as ANSYS and FreeCAD put them; a card no
    // longer in any library is left out.
    for (const auto &[title, keys] : {std::pair{tr("Favorites"), m_favorites}, std::pair{tr("Recent"), m_recent}}) {
        QStringList present;
        for (const QString &k : keys)
            if (byKey.count(k))
                present << k;
        if (present.isEmpty())
            continue;
        auto *branch = new QTreeWidgetItem(m_tree, {title});
        for (const QString &k : present)
            cardItem(branch, byKey.at(k), false);
        branch->setExpanded(true);
    }
    // Each library by its groups (its folders), as FreeCAD groups them.
    std::map<QString, QTreeWidgetItem *> branches;
    for (size_t i = 0; i < m_cards.size(); ++i) {
        const core::LibraryCard &c = m_cards[i];
        // An appearance card (colors only, no value a solver reads) is
        // not offered; a card that cannot be read is, with the reason.
        if (c.card.ok() && c.card.values.empty())
            continue;
        QString path = c.library;
        if (!branches.count(path))
            branches[path] = new QTreeWidgetItem(m_tree, {c.library});
        QTreeWidgetItem *parent = branches[path];
        for (const QString &part : c.group.split('/', Qt::SkipEmptyParts)) {
            path += "/" + part;
            if (!branches.count(path))
                branches[path] = new QTreeWidgetItem(parent, {part});
            parent = branches[path];
        }
        cardItem(parent, i, !isCeramic(c))->setToolTip(0, isCeramic(c) ? tr("Poled ceramic, %1").arg(c.card.name) : c.path);
        if (isCeramic(c))
            parent->setExpanded(true);
    }
    // A library with no cards yet is still shown, so the user's own is
    // there to import into.
    for (const core::LibraryFolder &f : m_context.libraries)
        if (!branches.count(f.name))
            branches[f.name] = new QTreeWidgetItem(m_tree, {f.name});
    filter();
    if (select)
        m_tree->setCurrentItem(select);
    else
        show(nullptr);
    compare();
}

void MaterialWindow::filter()
{
    core::MaterialQuery query;
    query.words = m_search->text();
    const QString key = rangeKeys.value(m_rangeKey->currentIndex());
    const auto from = bound(m_rangeMin), to = bound(m_rangeMax);
    if (!key.isEmpty() && (from || to))
        query.ranges.push_back({key, from.value_or(-std::numeric_limits<double>::infinity()),
                                to.value_or(std::numeric_limits<double>::infinity())});
    const bool narrowed = !query.words.trimmed().isEmpty() || !query.ranges.empty();
    // A branch shows when a card under it does; searching opens them.
    std::function<bool(QTreeWidgetItem *)> apply = [&](QTreeWidgetItem *item) -> bool {
        const QVariant index = item->data(0, Qt::UserRole);
        if (index.isValid()) {
            const bool match = core::matches(m_cards[index.toULongLong()], query);
            item->setHidden(!match);
            return match;
        }
        bool any = false;
        for (int i = 0; i < item->childCount(); ++i)
            any = apply(item->child(i)) || any;
        item->setHidden(narrowed && !any);
        if (narrowed && any)
            item->setExpanded(true);
        return any;
    };
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        apply(m_tree->topLevelItem(i));
}

void MaterialWindow::show(const core::LibraryCard *card)
{
    m_shown = card ? static_cast<int>(card - m_cards.data()) : -1;
    m_values->setRowCount(0);
    m_favorite->setEnabled(card);
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(card && card->card.ok());
    if (!card) {
        m_about->setText(tr("Choose a card on the left."));
        return;
    }
    m_favorite->setEnabled(!isCeramic(*card));
    if (isCeramic(*card)) {
        const core::Ceramic &c = *core::ceramic(card->card.name);
        QStringList about{QString("<b>%1</b>").arg(c.name), tr("Poled piezoelectric ceramic. Typical numbers at room temperature, from Morgan Electro Ceramics' TP-226; they vary from batch to batch."),
                          tr("Its poling is lost at %1 \u00b0C.").arg(c.curie)};
        if (!c.note.isEmpty())
            about << c.note.toHtmlEscaped();
        m_about->setText(about.join("<br>"));
        const std::tuple<QString, double, QString> rows[] = {
            {tr("Strain along the poling for a field, d33"), c.d33 * 1e12, "pm/V"}, {tr("Strain across it, d31"), c.d31 * 1e12, "pm/V"},
            {tr("Shear, d15"), c.d15 * 1e12, "pm/V"}, {tr("Young's modulus across the poling, joined"), 1e-9 / c.s11, "GPa"},
            {tr("Young's modulus along it, joined"), 1e-9 / c.s33, "GPa"}, {tr("Relative permittivity along it, free"), c.k33, ""},
            {tr("Relative permittivity across it, free"), c.k11, ""}, {tr("Density"), c.density, "kg/m3"}};
        m_values->setRowCount(int(std::size(rows)));
        for (int r = 0; r < int(std::size(rows)); ++r) {
            const auto &[label, number, unit] = rows[r];
            m_values->setItem(r, 0, cell(label));
            m_values->setItem(r, 1, cell(QString::number(number, 'g', 4)));
            m_values->setItem(r, 2, cell(unit));
            m_values->setItem(r, 3, cell(tr("needed")));
            m_values->setItem(r, 4, cell(QStringLiteral("TP-226")));
        }
        return;
    }
    m_favorite->setText(m_favorites.contains(core::cardKey(*card)) ? tr("Remove from Favorites")
                                                                    : tr("Add to Favorites"));
    QStringList about;
    about << QString("<b>%1</b>").arg(card->card.name.toHtmlEscaped());
    about << tr("%1, in %2").arg(card->path.toHtmlEscaped(), card->library.toHtmlEscaped());
    QStringList standard;
    if (!card->card.standardCode.isEmpty())
        standard << card->card.standardCode;
    if (!card->card.materialNumber.isEmpty())
        standard << card->card.materialNumber;
    if (!standard.isEmpty())
        about << tr("Standard: %1").arg(standard.join(", ").toHtmlEscaped());
    QStringList by;
    if (!card->card.author.isEmpty())
        by << tr("by %1").arg(card->card.author.toHtmlEscaped());
    if (!card->card.license.isEmpty())
        by << card->card.license.toHtmlEscaped();
    if (!by.isEmpty())
        about << by.join(", ");
    const QString why = core::unusableReason(*card, m_context.needed);
    if (!why.isEmpty()) {
        const Tone tone = card->card.ok() ? Tone::Warning : Tone::Problem;
        const QString said = card->card.ok() ? tr("For this study: %1; give them in Properties after choosing it.").arg(why)
                                             : tr("Problem: cannot be used: %1").arg(why);
        about << QString("<span style=\"color:%1\">%2</span>").arg(toneColour(tone).name(), said.toHtmlEscaped());
    }
    m_about->setText(about.join("<br>"));
    const std::vector<core::ValueRow> rows = core::valueRows(*card, m_context.needed, m_context.units);
    m_values->setRowCount(static_cast<int>(rows.size()));
    for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
        const core::ValueRow &row = rows[r];
        const bool missing = row.value.isEmpty();
        m_values->setItem(r, 0, cell(row.label));
        m_values->setItem(r, 1, cell(row.value));
        m_values->setItem(r, 2, cell(row.unit));
        auto *need = cell(missing && row.needed ? tr("missing") : row.needed ? tr("needed") : QString());
        if (missing && row.needed)
            need->setForeground(toneColour(Tone::Problem));
        m_values->setItem(r, 3, need);
        auto *from = cell(row.source);
        from->setForeground(toneColour(Tone::Detail));
        m_values->setItem(r, 4, from);
    }
}

void MaterialWindow::compare()
{
    std::vector<const core::LibraryCard *> ticked;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->checkState(0) == Qt::Checked && (*it)->data(0, Qt::UserRole).isValid())
            ticked.push_back(&m_cards[(*it)->data(0, Qt::UserRole).toULongLong()]);
    const core::CompareTable t = core::compareCards(ticked, m_context.units);
    m_compare->clear();
    m_compare->setColumnCount(static_cast<int>(t.columns.size()));
    m_compare->setRowCount(static_cast<int>(t.rows.size()));
    m_compare->setHorizontalHeaderLabels(t.columns);
    QStringList labels;
    for (const core::CompareRow &row : t.rows)
        labels << row.label;
    m_compare->setVerticalHeaderLabels(labels);
    for (int r = 0; r < static_cast<int>(t.rows.size()); ++r)
        for (int c = 0; c < t.rows[r].cells.size(); ++c)
            m_compare->setItem(r, c, cell(t.rows[r].cells[c]));
    m_tabs->setTabText(1, ticked.size() < 2 ? tr("Compare") : tr("Compare (%1)").arg(ticked.size()));
    if (ticked.size() >= 2)
        m_tabs->setCurrentIndex(1);
}

void MaterialWindow::importFrom(const QStringList &sources)
{
    const std::vector<core::ImportedCard> result = core::importCards(sources, m_context.userLibrary);
    int imported = 0;
    QStringList notImported;
    for (const core::ImportedCard &c : result) {
        if (c.copied)
            ++imported;
        else
            notImported << c.note;
    }
    QStringList said;
    said << (imported == 1 ? tr("1 card imported.") : tr("%1 cards imported.").arg(imported));
    if (!notImported.isEmpty())
        said << tr("Not imported: %1").arg(notImported.join("; "));
    m_imported->setText(said.join(" "));
    QPalette p = m_imported->palette();
    p.setColor(QPalette::WindowText, toneColour(notImported.isEmpty() ? Tone::Done : Tone::Warning));
    m_imported->setPalette(p);
    load();
}

void MaterialWindow::accept()
{
    if (m_shown < 0 || !m_cards[m_shown].card.ok())
        return;
    if (!isCeramic(m_cards[m_shown]))
        m_recent = core::remembered(m_recent, core::cardKey(m_cards[m_shown]));
    QDialog::accept();
}

} // namespace gf::gui
