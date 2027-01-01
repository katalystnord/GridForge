#include "febio/PlotFile.h"

#include <QStringList>

#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>

namespace gf::febio {

namespace {

struct Chunk {
    uint32_t id = 0;
    const char *data = nullptr;
    size_t size = 0;
};

uint32_t word(const char *at)
{
    uint32_t w;
    std::memcpy(&w, at, 4);
    return w;
}

// The chunks side by side in `size` bytes; one that runs past the end is left out.
std::vector<Chunk> inside(const char *data, size_t size)
{
    std::vector<Chunk> out;
    for (size_t at = 0; at + 8 <= size;) {
        const Chunk c{word(data + at), data + at + 8, word(data + at + 4)};
        if (c.size > size - at - 8)
            break;
        out.push_back(c);
        at += 8 + c.size;
    }
    return out;
}

constexpr uint32_t kFile = 0x00464542, kRoot = 0x01000000, kHeader = 0x01010000, kCompression = 0x01010004, kDictionary = 0x01020000,
                   kName = 0x01020004, kNodal = 0x01023000, kDomain = 0x01024000, kState = 0x02000000, kStateHeader = 0x02010000,
                   kTime = 0x02010002, kData = 0x02020000, kNodeData = 0x02020300, kElementData = 0x02020400, kVariable = 0x02020001,
                   kVariableId = 0x02020002, kVariableData = 0x02020003;

} // namespace

std::vector<PlotState> readPlotFile(const QByteArray &file, QString *error)
{
    if (file.size() < 12 || word(file.constData()) != kFile) {
        *error = "FEBio's plot file is not one, or is empty";
        return {};
    }
    std::map<uint32_t, QStringList> names;  // kNodal and kDomain: the variables, in order
    std::vector<PlotState> out;
    for (const Chunk &top : inside(file.constData() + 4, size_t(file.size()) - 4)) {
        if (top.id == kRoot) {
            for (const Chunk &c : inside(top.data, top.size)) {
                if (c.id == kHeader)
                    for (const Chunk &h : inside(c.data, c.size))
                        if (h.id == kCompression && h.size == 4 && word(h.data) != 0) {
                            *error = "FEBio's plot file is compressed, which is not read here";
                            return {};
                        }
                if (c.id == kDictionary)
                    for (const Chunk &kind : inside(c.data, c.size))
                        if (kind.id == kNodal || kind.id == kDomain)
                            for (const Chunk &item : inside(kind.data, kind.size))
                                for (const Chunk &part : inside(item.data, item.size))
                                    if (part.id == kName)
                                        names[kind.id] << QString::fromLatin1(part.data, qsizetype(qstrnlen(part.data, part.size)));
            }
        } else if (top.id == kState) {
            PlotState state;
            for (const Chunk &c : inside(top.data, top.size)) {
                if (c.id == kStateHeader)
                    for (const Chunk &h : inside(c.data, c.size))
                        if (h.id == kTime && h.size == 4) {
                            float t;
                            std::memcpy(&t, h.data, 4);
                            state.time = double(t);
                        }
                if (c.id != kData)
                    continue;
                for (const Chunk &kind : inside(c.data, c.size)) {
                    if (kind.id != kNodeData && kind.id != kElementData)
                        continue;
                    const QStringList &of = names[kind.id == kNodeData ? kNodal : kDomain];
                    for (const Chunk &variable : inside(kind.data, kind.size)) {
                        uint32_t id = 0;
                        for (const Chunk &part : inside(variable.data, variable.size)) {
                            if (part.id == kVariableId && part.size == 4)
                                id = word(part.data);
                            if (part.id != kVariableData || id < 1 || id > uint32_t(of.size()))
                                continue;
                            // Each region: its number, the bytes in it, and they.
                            for (const Chunk &region : inside(part.data, part.size)) {
                                std::vector<float> &to = state.values[of[qsizetype(id) - 1]][int(region.id)];
                                to.resize(region.size / 4);
                                std::memcpy(to.data(), region.data, to.size() * 4);
                            }
                        }
                    }
                }
            }
            out.push_back(std::move(state));
        }
    }
    return out;
}

} // namespace gf::febio
