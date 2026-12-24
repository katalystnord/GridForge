#include "core/MaterialImport.h"

#include "core/FileWrite.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace gf::core {

namespace {

QByteArray bytesOf(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// One card into `target` (a path in the library), or not, and why.
ImportedCard importOne(const QString &from, const QString &target, const QString &library, QJsonArray &log,
                       const QDateTime &when)
{
    ImportedCard out;
    out.from = from;
    const QString file = QFileInfo(from).fileName();
    if (!file.endsWith(".FCMat")) {
        out.note = file + ": not a material card (.FCMat)";
        return out;
    }
    // Read as a study would read it: what it cannot use is said now.
    const MaterialCard card = readMaterialCard(from, Units::MetreNewtonSecond);
    if (!card.ok()) {
        out.note = card.error;
        return out;
    }
    const QByteArray bytes = bytesOf(from);
    // The first free name: X.FCMat, X-2.FCMat, ...; an identical card
    // already under one of them is not copied again.
    const QFileInfo wanted(target);
    QString path = target;
    for (int n = 2; QFileInfo::exists(path); ++n) {
        if (bytesOf(path) == bytes) {
            out.note = "already in the library as " + QDir(library).relativeFilePath(path);
            return out;
        }
        path = wanted.path() + "/" + wanted.completeBaseName() + QString("-%1.").arg(n) + wanted.suffix();
    }
    QString error;
    if (!QDir().mkpath(QFileInfo(path).path()) || !replaceFile(path, bytes, &error)) {
        out.note = error.isEmpty() ? "cannot make the folder for " + path : error;
        return out;
    }
    out.copied = true;
    out.to = path;
    out.note = path == target ? QString("imported")
                              : QString("imported as %1: %2 was taken")
                                    .arg(QFileInfo(path).fileName(), wanted.fileName());
    log.append(QJsonObject{
        {"file", QDir(library).relativeFilePath(path)},
        {"from", from},
        {"sha256", QString(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())},
        {"when", when.toUTC().toString(Qt::ISODate)},
    });
    return out;
}

} // namespace

std::vector<ImportedCard> importCards(const QStringList &sources, const QString &library, const QDateTime &when)
{
    const QString record = library + "/imports.json";
    const QJsonDocument was = QJsonDocument::fromJson(bytesOf(record));
    if (QFileInfo::exists(record) && !was.isObject()) {
        // Not to be read, so not to be written over: beside the new one.
        QString aside = library + "/imports-damaged.json";
        for (int n = 2; QFile::exists(aside); ++n)
            aside = library + QString("/imports-damaged-%1.json").arg(n);
        QFile::rename(record, aside);
    }
    QJsonArray log = was.object().value("imports").toArray();
    const qsizetype before = log.size();
    std::vector<ImportedCard> out;
    for (const QString &source : sources) {
        const QFileInfo info(source);
        if (!info.isDir()) {
            out.push_back(importOne(source, library + "/" + info.fileName(), library, log, when));
            continue;
        }
        // A folder: its cards in name order, under <library>/<folder name>.
        QStringList cards;
        QDirIterator it(source, {"*.FCMat"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
            cards << it.next();
        cards.sort();
        const QDir top(source);
        for (const QString &card : cards)
            out.push_back(importOne(card, library + "/" + info.fileName() + "/" + top.relativeFilePath(card),
                                    library, log, when));
    }
    if (log.size() != before) {
        QString error;
        if (!replaceFile(record, QJsonDocument(QJsonObject{{"imports", log}}).toJson(), &error))
            for (ImportedCard &c : out)
                if (c.copied)
                    c.note += " (not recorded: " + error + ")";
    }
    return out;
}

LibraryFolder userMaterialFolder()
{
    return {"My cards",
            QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("GridForge/materials"),
            "user"};
}

} // namespace gf::core
