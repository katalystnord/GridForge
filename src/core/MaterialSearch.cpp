#include "core/MaterialSearch.h"

#include <QFileInfo>
#include <QRegularExpression>

namespace gf::core {

namespace {

// Lower case, without spaces, hyphens and underscores.
QString compact(const QString &text)
{
    QString out = text.toLower();
    out.remove(' ').remove('-').remove('_');
    return out;
}

} // namespace

bool matches(const LibraryCard &card, const MaterialQuery &query)
{
    const QString haystack = compact(QStringList({card.card.name, QFileInfo(card.path).completeBaseName(),
                                                  card.group, card.card.standardCode, card.card.materialNumber})
                                         .join('|'));
    static const QRegularExpression space("\\s+");
    for (const QString &word : query.words.split(space, Qt::SkipEmptyParts))
        if (!haystack.contains(compact(word)))
            return false;
    for (const ValueRange &range : query.ranges) {
        if (!card.card.ok())
            return false;
        const auto it = card.card.values.find(range.key);
        if (it == card.card.values.end() || it->second.value < range.min || it->second.value > range.max)
            return false;
    }
    return true;
}

std::vector<size_t> searchLibrary(const std::vector<LibraryCard> &cards, const MaterialQuery &query)
{
    std::vector<size_t> out;
    for (size_t i = 0; i < cards.size(); ++i)
        if (matches(cards[i], query))
            out.push_back(i);
    return out;
}

} // namespace gf::core
