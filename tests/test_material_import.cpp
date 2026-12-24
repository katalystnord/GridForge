// Importing cards into the user's library (docs/material-window.md, step
// 1b): copied unchanged, each import recorded, a taken name renamed, an
// identical card not copied twice, a card that cannot be read refused.
// Sources: the committed fixtures (fixtures/materials, material-library).

#include "core/MaterialImport.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::core;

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
#define CASE(name)                                  \
    void name();                                    \
    static Register reg_##name(#name, name);        \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

const QString materials = QString(GF_FIXTURES) + "/materials";
const QDateTime when = QDateTime(QDate(2026, 12, 19), QTime(14, 30), QTimeZone::UTC);

QByteArray bytes(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QJsonArray imports(const QString &library)
{
    return QJsonDocument::fromJson(bytes(library + "/imports.json")).object().value("imports").toArray();
}

} // namespace

CASE(a_card_is_copied_unchanged_into_the_library_and_the_import_recorded)
{
    QTemporaryDir lib;
    const QString from = materials + "/Steel-S235JR.FCMat";
    const auto result = importCards({from}, lib.path(), when);
    CHECK(result.size() == 1);
    CHECK(result.size() == 1 && result[0].copied && result[0].from == from
          && result[0].to == lib.path() + "/Steel-S235JR.FCMat" && result[0].note == "imported");
    CHECK(bytes(lib.path() + "/Steel-S235JR.FCMat") == bytes(from));
    const QJsonArray log = imports(lib.path());
    CHECK(log.size() == 1);
    const QJsonObject entry = log.at(0).toObject();
    CHECK(entry.value("file").toString() == "Steel-S235JR.FCMat");
    CHECK(entry.value("from").toString() == from);
    CHECK(entry.value("sha256").toString()
          == QString(QCryptographicHash::hash(bytes(from), QCryptographicHash::Sha256).toHex()));
    CHECK(entry.value("when").toString() == "2026-12-19T14:30:00Z");
}

CASE(a_folder_is_imported_with_its_subfolders_as_its_groups)
{
    QTemporaryDir lib;
    const QString from = QString(GF_FIXTURES) + "/material-library/builtin";
    const auto result = importCards({from}, lib.path(), when);
    QStringList copied;
    for (const ImportedCard &c : result)
        if (c.copied)
            copied << QDir(lib.path()).relativeFilePath(c.to);
    copied.sort();
    CHECK(copied == QStringList({"builtin/Appearance/Steel.FCMat", "builtin/Fluid/Water.FCMat",
                                 "builtin/Standard/Metal/Steel/Steel-S235JR.FCMat"}));
    CHECK(imports(lib.path()).size() == 3);
}

CASE(a_damaged_record_of_imports_is_kept_not_written_over)
{
    QTemporaryDir lib;
    QFile f(lib.filePath("imports.json"));
    CHECK(f.open(QIODevice::WriteOnly) && f.write("{\"imports\": [ {\"file\"") > 0);
    f.close();
    importCards({QString(GF_FIXTURES) + "/materials/Steel-S235JR.FCMat"}, lib.path(), QDateTime::currentDateTime());
    QFile kept(lib.filePath("imports-damaged.json"));
    CHECK(kept.open(QIODevice::ReadOnly) && kept.readAll() == "{\"imports\": [ {\"file\"");
}

CASE(an_identical_card_is_not_copied_twice)
{
    QTemporaryDir lib;
    const QString from = materials + "/Steel-S235JR.FCMat";
    importCards({from}, lib.path(), when);
    const auto again = importCards({from}, lib.path(), when);
    CHECK(again.size() == 1 && !again[0].copied && again[0].note == "already in the library as Steel-S235JR.FCMat");
    CHECK(QDir(lib.path()).entryList({"*.FCMat"}) == QStringList({"Steel-S235JR.FCMat"}));
    CHECK(imports(lib.path()).size() == 1);
}

CASE(a_different_card_of_a_name_already_taken_is_renamed_and_says_so)
{
    QTemporaryDir lib, other;
    importCards({materials + "/Steel-Generic.FCMat"}, lib.path(), when);
    // Another card under the same file name: S235JR's bytes.
    const QString clash = other.path() + "/Steel-Generic.FCMat";
    QFile::copy(materials + "/Steel-S235JR.FCMat", clash);
    const auto result = importCards({clash}, lib.path(), when);
    CHECK(result.size() == 1 && result[0].copied && result[0].to == lib.path() + "/Steel-Generic-2.FCMat");
    CHECK(result.size() == 1 && result[0].note == "imported as Steel-Generic-2.FCMat: Steel-Generic.FCMat was taken");
    CHECK(bytes(lib.path() + "/Steel-Generic.FCMat") == bytes(materials + "/Steel-Generic.FCMat"));
    CHECK(bytes(lib.path() + "/Steel-Generic-2.FCMat") == bytes(clash));
}

CASE(a_file_that_is_not_a_card_is_refused_with_the_reason)
{
    QTemporaryDir lib;
    const auto result = importCards({materials + "/broken.FCMat", materials + "/README.md"}, lib.path(), when);
    CHECK(result.size() == 2);
    CHECK(result.size() == 2 && !result[0].copied && result[0].note.startsWith("broken.FCMat: not a material card"));
    CHECK(result.size() == 2 && !result[1].copied && result[1].note == "README.md: not a material card (.FCMat)");
    CHECK(QDir(lib.path()).entryList(QDir::Files).isEmpty());  // no card, no record
}

CASE(a_card_with_a_value_that_cannot_be_read_is_refused_with_the_reason)
{
    QTemporaryDir lib;
    const auto result = importCards({materials + "/odd-unit.FCMat"}, lib.path(), when);
    CHECK(result.size() == 1 && !result[0].copied && result[0].note.startsWith("odd-unit.FCMat: YoungsModulus"));
}

CASE(the_users_library_is_in_gridforges_data_folder)
{
    const LibraryFolder mine = userMaterialFolder();
    CHECK(mine.name == "My cards");
    CHECK(mine.path.endsWith("/GridForge/materials"));
}

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
