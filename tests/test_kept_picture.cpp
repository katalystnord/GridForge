// A picture kept with its study (gui/KeptPicture): written and read back
// whole, put in place of one by its name, taken from the latest run, and a
// file that cannot be read said and left as it is. Drawing them is in the
// window's walkthrough, against the window's own picture.

#include "gui/KeptPicture.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <vtkCamera.h>
#include <vtkNew.h>

using namespace gf::gui;

namespace {

KeptPicture one()
{
    KeptPicture p;
    p.name = "Notch, close";
    p.results = "steps/solve/runs/*/results/results.vtkhdf";
    p.field = "von Mises stress";
    p.k = 3;
    p.deform = 12.5;
    p.slice = {true, 2, 0.25, false};
    p.over = KeptPicture::Set, p.from = -1.5, p.to = 262.875;
    p.bands = true;
    p.map = "viridis";
    p.position = {1, 2, 3}, p.focus = {0.1, 0.2, 0.3}, p.up = {0, 0, 1};
    p.angle = 25, p.parallel = 7.5;
    p.ask.size = {900, 500}, p.ask.textScale = 1.25, p.ask.dpi = 96, p.ask.seenAspect = 1.8;
    p.ask.ground = PictureAsk::Transparent, p.ask.caption = false;
    return p;
}

void put(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(bytes);
}

QByteArray bytesOf(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

class KeptPictures : public QObject
{
    Q_OBJECT
private slots:
    void it_is_read_back_whole()
    {
        QTemporaryDir dir;
        QString error;
        QVERIFY(keptPictures(dir.path(), &error).empty() && error.isEmpty());  // none yet is no fault
        const KeptPicture p = one();
        QVERIFY2(keepPicture(dir.path(), p, &error), qPrintable(error));
        const std::vector<KeptPicture> read = keptPictures(dir.path(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(read.size(), size_t(1));
        const KeptPicture &q = read[0];
        QCOMPARE(q.name, p.name);
        QCOMPARE(q.results, p.results);
        QCOMPARE(q.field, p.field);
        QCOMPARE(q.k, 3);
        QCOMPARE(q.deform, 12.5);
        QVERIFY(q.slice.shown && q.slice.axis == 2 && q.slice.fraction == 0.25 && !q.slice.arrows);
        QVERIFY(q.over == KeptPicture::Set && q.from == -1.5 && q.to == 262.875 && q.bands && q.map == "viridis");
        QVERIFY(q.position == p.position && q.focus == p.focus && q.up == p.up && q.angle == 25 && q.parallel == 7.5);
        QCOMPARE(q.ask.size, QSize(900, 500));
        QVERIFY(q.ask.textScale == 1.25 && q.ask.dpi == 96 && q.ask.seenAspect == 1.8);
        QVERIFY(q.ask.ground == PictureAsk::Transparent && !q.ask.caption);
    }

    void the_same_name_takes_its_place_and_others_stay()
    {
        QTemporaryDir dir;
        QString error;
        KeptPicture a = one(), b = one();
        b.name = "Whole", b.k = -1, b.slice = {}, b.over = KeptPicture::ThisTime, b.parallel.reset();
        QVERIFY(keepPicture(dir.path(), a, &error) && keepPicture(dir.path(), b, &error));
        a.deform = 1;
        QVERIFY(keepPicture(dir.path(), a, &error));
        const std::vector<KeptPicture> all = keptPictures(dir.path(), &error);
        QCOMPARE(all.size(), size_t(2));
        QVERIFY(all[0].name == a.name && all[0].deform == 1);
        QVERIFY(all[1].k == -1 && !all[1].slice.shown && all[1].over == KeptPicture::ThisTime && !all[1].parallel);
    }

    // Kept before the colors could be chosen: drawn in those it was kept in,
    // whatever its field would get now. One not known is refused by name.
    void one_kept_without_its_color_map_keeps_the_old_colors()
    {
        QTemporaryDir dir;
        QString error;
        KeptPicture p = one();
        p.field = "NDTEMP", p.map.clear();
        QVERIFY(keepPicture(dir.path(), p, &error));
        QCOMPARE(keptPictures(dir.path(), &error)[0].map, QString("heat"));  // written down, not left to be guessed
        const QByteArray now = bytesOf(dir.filePath("pictures.json"));
        QVERIFY(now.contains("\"map\": \"heat\""));
        put(dir.filePath("pictures.json"), QByteArray(now).replace("\"map\": \"heat\"", "\"other\": 1"));
        QCOMPARE(keptPictures(dir.path(), &error)[0].map, QString("cool to warm"));
        put(dir.filePath("pictures.json"), QByteArray(now).replace("\"heat\"", "\"rainbow\""));
        QVERIFY(keptPictures(dir.path(), &error).empty() && error.contains("no color map is called \"rainbow\""));
    }

    void a_file_not_understood_is_said_and_left()
    {
        QTemporaryDir dir;
        QString error;
        const QString file = dir.filePath("pictures.json");
        for (const auto &[bytes, says] : {std::pair<QByteArray, const char *>{"{ broken", "pictures.json"},
                                          {R"({"format":"gridforge-pictures","version":"2.0","pictures":[]})", "later GridForge"},
                                          {R"({"format":"gridforge-pictures","version":"1.0","pictures":[{"name":"A"}]})", "A: \"results\" is missing"}}) {
            put(file, bytes);
            QVERIFY(keptPictures(dir.path(), &error).empty());
            QVERIFY2(error.contains(says), qPrintable(error));
            QVERIFY(!keepPicture(dir.path(), one(), &error) && !error.isEmpty());
            QCOMPARE(bytesOf(file), bytes);
        }
        // A name, or results, that would lead out of the study's folder.
        QVERIFY(QFile::remove(file) && keepPicture(dir.path(), one(), &error));
        const QByteArray good = bytesOf(file);
        put(file, QByteArray(good).replace("Notch, close", "../../out"));
        QVERIFY(keptPictures(dir.path(), &error).empty() && error.contains("without a folder"));
        put(file, QByteArray(good).replace("steps/solve/runs", "steps/../runs"));
        QVERIFY(keptPictures(dir.path(), &error).empty() && error.contains("runs/*/results"));
    }

    // Run 10 is later than run 9; one without results is passed by.
    void the_latest_run_is_taken()
    {
        QTemporaryDir dir;
        for (const char *n : {"1", "9", "10"})
            put(dir.filePath(QString("steps/solve/runs/%1/results/results.vtkhdf").arg(n)), "x");
        QDir(dir.path()).mkpath("steps/solve/runs/11/results");
        const QString form = resultsOf(dir.path(), dir.filePath("steps/solve/runs/9/results/results.vtkhdf"));
        QCOMPARE(form, QString("steps/solve/runs/*/results/results.vtkhdf"));
        QCOMPARE(latestOf(dir.path(), form), dir.filePath("steps/solve/runs/10/results/results.vtkhdf"));
        QVERIFY(latestOf(dir.path(), "steps/other/runs/*/results/results.vtkhdf").isEmpty());
        QVERIFY(resultsOf(dir.path(), "/elsewhere/steps/solve/runs/9/results/results.vtkhdf").isEmpty());
    }

    void the_eye_stands_where_it_stood()
    {
        vtkNew<vtkCamera> camera, back;
        camera->SetPosition(4, 5, 6), camera->SetFocalPoint(1, 1, 1), camera->SetViewUp(0, 0, 1), camera->SetViewAngle(20);
        camera->SetParallelProjection(1), camera->SetParallelScale(3);
        KeptPicture p;
        setEye(p, camera);
        placeEye(back, p);
        double at[3];
        back->GetPosition(at);
        QVERIFY(at[0] == 4 && at[1] == 5 && at[2] == 6 && back->GetViewAngle() == 20);
        QVERIFY(back->GetParallelProjection() && back->GetParallelScale() == 3);
    }
};

QTEST_GUILESS_MAIN(KeptPictures)
#include "test_kept_picture.moc"
