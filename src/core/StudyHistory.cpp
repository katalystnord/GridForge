#include "core/StudyHistory.h"

#include "core/StudyOutline.h"

#include <QStringList>

#include <algorithm>

namespace gf::core {

void StudyHistory::read(const QString &folder, const QByteArray &file, const QString &words)
{
    if (folder != m_folder) {
        m_folder = folder;
        m_steps.clear();
        m_done = 0;
    } else if (file != m_now) {
        m_steps.resize(m_done);
        m_steps.push_back({m_now, file, words});
        if (m_steps.size() > kMostSteps)
            m_steps.erase(m_steps.begin());
        m_done = m_steps.size();
    }
    m_now = file;
}

QString StudyHistory::undoWords() const
{
    return m_done > 0 ? m_steps[m_done - 1].words : QString();
}

QString StudyHistory::redoWords() const
{
    return m_done < m_steps.size() ? m_steps[m_done].words : QString();
}

std::optional<QByteArray> StudyHistory::undo()
{
    if (m_done == 0)
        return {};
    return m_now = m_steps[--m_done].before;
}

std::optional<QByteArray> StudyHistory::redo()
{
    if (m_done == m_steps.size())
        return {};
    return m_now = m_steps[m_done++].after;
}

namespace {

struct Item {
    QString title, detail;
};

// The items one can edit or delete (those with a key), not the headings.
void itemsOf(const std::vector<OutlineItem> &from, std::vector<Item> &out)
{
    for (const OutlineItem &i : from) {
        if (i.key.contains(':'))
            out.push_back({i.title, i.detail});
        itemsOf(i.children, out);
    }
}

} // namespace

QString changeWords(const Study &before, const Study &after)
{
    std::vector<Item> was, is;
    itemsOf(studyOutline(before), was);
    itemsOf(studyOutline(after), is);
    // Those that are the same in both, by their words: an item's place is no
    // name for it, since a deleted one's is the next one's.
    for (size_t k = 0; k < was.size();) {
        const auto same = std::find_if(is.begin(), is.end(),
                                       [&](const Item &i) { return i.title == was[k].title && i.detail == was[k].detail; });
        if (same == is.end()) {
            ++k;
            continue;
        }
        is.erase(same);
        was.erase(was.begin() + long(k));
    }
    QStringList added, changed, removed;
    for (const Item &i : is) {
        const auto old = std::find_if(was.begin(), was.end(), [&](const Item &w) { return w.title == i.title; });
        (old == was.end() ? added : changed) << i.title + (old == was.end() ? " added" : " changed");
        if (old != was.end())
            was.erase(old);
    }
    for (const Item &i : was)
        removed << i.title + " removed";
    const QStringList all = added + removed + changed;
    if (all.isEmpty())
        return "the set-up";
    return all.size() == 1 ? all[0] : QString("%1, and %2 more").arg(all[0]).arg(all.size() - 1);
}

} // namespace gf::core
