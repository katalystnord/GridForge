#include "core/MaterialLibrary.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include <algorithm>
#include <map>

namespace gf::core {

namespace {

// Fills `index`'s values from its parent, the parent's own parent first,
// as FreeCAD's MaterialLoader::dereference does; `state` marks cards
// done (2) and on the way (1), so a loop is caught, not followed.
void inherit(std::vector<LibraryCard> &cards, size_t index, const std::map<QString, size_t> &byUuid,
             std::vector<int> &state)
{
    if (state[index] == 2)
        return;
    LibraryCard &card = cards[index];
    const QString parentUuid = card.card.parentUuid;
    const auto parent = parentUuid.isEmpty() ? byUuid.end() : byUuid.find(parentUuid);
    if (!card.card.ok() || parentUuid.isEmpty() || parent == byUuid.end()) {
        if (!parentUuid.isEmpty() && parent == byUuid.end())
            card.parentMissing = parentUuid;
        state[index] = 2;
        return;
    }
    state[index] = 1;
    if (state[parent->second] == 1) {
        // Every card on the loop is refused, each saying so.
        for (size_t i = 0; i < cards.size(); ++i)
            if (state[i] == 1) {
                cards[i].card.values.clear();
                cards[i].card.error = QString("%1: inherits from itself through %2")
                                          .arg(QFileInfo(cards[i].path).fileName(),
                                               QFileInfo(cards[parent->second].path).fileName());
                state[i] = 2;
            }
        return;
    }
    inherit(cards, parent->second, byUuid, state);
    if (state[index] == 2)  // refused on the way, as part of a loop
        return;
    const LibraryCard &from = cards[parent->second];
    if (!from.card.ok()) {
        card.card.values.clear();
        card.card.error = QString("%1: its parent cannot be used: %2")
                              .arg(QFileInfo(card.path).fileName(), from.card.error);
    } else {
        card.parents = QStringList{from.path} + from.parents;
        for (const auto &[key, value] : from.card.values)
            if (!card.card.values.count(key) && !card.card.unread.count(key)) {
                CardValue inherited = value;
                if (inherited.from.isEmpty())
                    inherited.from = from.path;
                card.card.values[key] = inherited;
            }
    }
    state[index] = 2;
}

} // namespace

std::vector<LibraryCard> readLibrary(const std::vector<LibraryFolder> &folders, Units units)
{
    std::vector<LibraryCard> cards;
    for (const LibraryFolder &folder : folders) {
        const QDir top(folder.path);
        if (!QFileInfo(folder.path).isDir())
            continue;
        std::vector<LibraryCard> here;
        QDirIterator it(folder.path, {"*.FCMat"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            LibraryCard c;
            c.library = folder.name;
            c.libraryId = folder.id.isEmpty() ? folder.name : folder.id;
            c.path = path;
            c.group = top.relativeFilePath(QFileInfo(path).path());
            if (c.group == ".")
                c.group.clear();
            c.card = readMaterialCard(path, units);
            here.push_back(std::move(c));
        }
        std::sort(here.begin(), here.end(), [](const LibraryCard &a, const LibraryCard &b) {
            const QString fa = QFileInfo(a.path).fileName(), fb = QFileInfo(b.path).fileName();
            return a.group != b.group ? a.group < b.group : fa < fb;
        });
        for (LibraryCard &c : here)
            cards.push_back(std::move(c));
    }
    // A parent is looked for in every folder read, as FreeCAD looks in
    // every library; with two cards of one UUID, the first one read.
    std::map<QString, size_t> byUuid;
    for (size_t i = 0; i < cards.size(); ++i)
        if (!cards[i].card.uuid.isEmpty())
            byUuid.emplace(cards[i].card.uuid, i);
    std::vector<int> state(cards.size(), 0);
    for (size_t i = 0; i < cards.size(); ++i)
        inherit(cards, i, byUuid, state);
    return cards;
}

QStringList parentCards(const std::vector<LibraryFolder> &folders, const QString &path)
{
    const QString wanted = QFileInfo(path).canonicalFilePath();
    for (const LibraryCard &c : readLibrary(folders, Units::MetreNewtonSecond)) {
        if (wanted.isEmpty() || QFileInfo(c.path).canonicalFilePath() != wanted)
            continue;
        QStringList out;
        for (const QString &parent : c.parents)
            for (const auto &[key, value] : c.card.values)
                if (value.from == parent && !out.contains(parent))
                    out << parent;
        return out;
    }
    return {};
}

QString valueSource(const LibraryCard &card, const QString &key)
{
    const auto it = card.card.values.find(key);
    if (it == card.card.values.end())
        return {};
    const CardValue &v = it->second;
    const QString file = QFileInfo(v.from.isEmpty() ? card.path : v.from).fileName();
    return QString("%1, %2 line %3%4")
        .arg(v.asWritten, file)
        .arg(v.line)
        .arg(v.from.isEmpty() ? QString() : QString(", inherited"));
}

std::vector<LibraryFolder> shippedMaterialFolders(const QString &programDir, const QString &compiled)
{
    const QString name = "GridForge (FreeCAD 26.3)";  // resources/materials/freecad/README.md
    const QString installed = QDir::cleanPath(programDir + "/../share/gridforge/materials/freecad");
    if (QFileInfo(installed).isDir())
        return {{name, installed, "gridforge"}};
    const QString sources = QDir::cleanPath(compiled + "/freecad");
    if (QFileInfo(sources).isDir())
        return {{name, sources, "gridforge"}};
    return {};
}

} // namespace gf::core
