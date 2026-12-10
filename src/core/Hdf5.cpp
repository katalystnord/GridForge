#include "core/Hdf5.h"

#include <QFile>

#include <vtk_hdf5.h>  // VTK's own HDF5: the one its writer wrote with

#include <cstring>
#include <vector>

namespace gf::core {

std::unique_lock<std::recursive_mutex> lockHdf5()
{
    static std::recursive_mutex hdf5;
    return std::unique_lock<std::recursive_mutex>(hdf5);
}

namespace {

herr_t collect(hid_t, const char *, const H5O_info1_t *info, void *data)
{
    static_cast<std::vector<haddr_t> *>(data)->push_back(info->addr);
    return 0;
}

quint64 little(const QByteArray &b, qsizetype at, int size)
{
    quint64 v = 0;
    for (int k = size - 1; k >= 0; --k)
        v = (v << 8) | static_cast<unsigned char>(b[at + k]);
    return v;
}

} // namespace

bool clearObjectTimes(const QString &path, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = path + ": " + why;
        return false;
    };
    std::vector<haddr_t> headers;
    {
        const auto hdf5 = lockHdf5();
        const hid_t file = H5Fopen(path.toLocal8Bit().constData(), H5F_ACC_RDONLY, H5P_DEFAULT);
        if (file < 0)
            return fail("not an HDF5 file HDF5 opens");
        // VTK's headers ask HDF5's 1.10 interface (H5_USE_110_API): its
        // object information says each object's address.
        const herr_t visited = H5Ovisit1(file, H5_INDEX_NAME, H5_ITER_NATIVE, collect, &headers);
        H5Fclose(file);
        if (visited < 0)
            return fail("its objects could not be listed");
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite))
        return fail("cannot be changed");
    QByteArray bytes = f.readAll();
    // The superblock (version 0 or 1): the size of an address, and of a
    // length, in the file.
    if (!bytes.startsWith(QByteArray("\x89HDF\r\n\x1a\n", 8)) || bytes.size() < 16)
        return fail("no HDF5 superblock at its start");
    const int superblock = static_cast<unsigned char>(bytes[8]);
    if (superblock > 1)
        return fail(QString("superblock version %1, not 0 or 1").arg(superblock));
    const int offsets = static_cast<unsigned char>(bytes[13]), lengths = static_cast<unsigned char>(bytes[14]);
    bool changed = false;
    for (const haddr_t at : headers) {
        const qsizetype h = static_cast<qsizetype>(at);
        if (h < 0 || h + 16 > bytes.size())
            return fail(QString("an object header at %1, outside the file").arg(at));
        if (static_cast<unsigned char>(bytes[h]) != 1)
            return fail(QString("an object header of version %1 at %2, not 1").arg(static_cast<unsigned char>(bytes[h])).arg(at));
        int messages = static_cast<int>(little(bytes, h + 2, 2));
        // The first chunk follows the 12-byte prefix, aligned to 8.
        std::vector<std::pair<qsizetype, qsizetype>> chunks{{h + 16, static_cast<qsizetype>(little(bytes, h + 8, 4))}};
        for (size_t c = 0; c < chunks.size() && messages > 0; ++c) {
            qsizetype m = chunks[c].first;
            const qsizetype end = chunks[c].first + chunks[c].second;
            if (end > bytes.size())
                return fail(QString("an object header's chunk at %1 runs past the file's end").arg(chunks[c].first));
            while (m + 8 <= end && messages > 0) {
                const int type = static_cast<int>(little(bytes, m, 2));
                const qsizetype size = static_cast<qsizetype>(little(bytes, m + 2, 2));
                const qsizetype data = m + 8;
                if (data + size > end)
                    return fail(QString("a message at %1 runs past its chunk").arg(m));
                if (type == 0x12 && size >= 8) {  // object modification time: version, 3 reserved, seconds
                    if (little(bytes, data + 4, 4) != 0) {
                        std::memset(bytes.data() + data + 4, 0, 4);
                        changed = true;
                    }
                } else if (type == 0x0E) {  // the old, text form of the same time
                    return fail(QString("an old-style modification time at %1").arg(m));
                } else if (type == 0x10) {  // continuation: another chunk
                    chunks.push_back({static_cast<qsizetype>(little(bytes, data, offsets)),
                                      static_cast<qsizetype>(little(bytes, data + offsets, lengths))});
                }
                --messages;
                m = data + size;
            }
        }
    }
    if (changed && (!f.seek(0) || f.write(bytes) != bytes.size()))
        return fail("could not be written back");
    return true;
}

} // namespace gf::core
