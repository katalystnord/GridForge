#pragma once

// A film of results (docs/pictures-and-animations.md): the time points one
// after another; one shape swung to and fro, a loop that closes; or the part
// turned round. One range of colors and one scale for all of it. Read on a
// worker and drawn a picture at a time, so the window goes on. Numbered PNGs,
// or an MP4 or GIF made of them by ffmpeg, a program of its own, run where
// there is one and never linked.

#include "gui/Picture.h"

#include <QFutureWatcher>
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>

#include <vtkSmartPointer.h>

#include <functional>

namespace gf::gui {

struct FilmAsk {
    enum Kind { TimePoints = 0, Swing = 1, Turn = 2 };
    Kind kind = TimePoints;
    PictureAsk picture;
    QString results;  // results.vtkhdf
    QString field;
    double deform = 1;
    SliceAsk slice;
    int k = 0;          // the time point swung or turned
    int pictures = 48;  // of a swing or a turn; every time point has its one
    int perSecond = 15;
    QString to;  // film.mp4, film.gif, or a folder for the pictures
};

// How far picture `i` of `count` has the shape moved, of its furthest: a
// cosine, the last one step short of the first, so it goes round unseen.
double swingShare(int i, int count);

// ffmpeg's arguments for `pictures`/%05d.png as `to` (.mp4 or .gif);
// `plain`: without asking for x264, which not every ffmpeg has.
QStringList ffmpegArguments(const QString &pictures, int perSecond, const QString &to, bool plain = false);

// The ffmpeg to run: GF_FFMPEG's, else on PATH; empty if none.
QString ffmpegProgram();

class Film : public QObject
{
    Q_OBJECT
public:
    // The words beside a frame, asked for as each is drawn.
    using Words = std::function<FrameWords(const ResultsFrame &)>;

    explicit Film(QObject *parent = nullptr);
    ~Film() override;

    bool running() const { return m_running; }
    void start(const FilmAsk &ask, vtkCamera *camera, const Words &words, const QMap<QString, QString> &about);
    // What was made of it goes.
    void stop();

signals:
    void progress(int picture, int of);
    void done(const QString &to, int pictures);
    void failed(const QString &why);

private:
    void ask();       // the next picture's frame, read on the worker
    void drawn();     // it has been read
    void put();       // the pictures together, by ffmpeg
    void fail(const QString &why);

    struct Read {
        std::shared_ptr<ResultsFile> file;
        ResultsFrame frame;
        QString error;
        int film = 0;
    };
    FilmAsk m_ask;
    Words m_words;
    QMap<QString, QString> m_about;
    vtkSmartPointer<vtkCamera> m_camera;
    std::shared_ptr<ResultsFile> m_file;
    std::unique_ptr<PictureMaker> m_maker;
    std::unique_ptr<QTemporaryDir> m_kept;
    QFutureWatcher<Read> m_read;
    QProcess m_ffmpeg;
    QString m_folder;
    bool m_running = false, m_plain = false;
    int m_at = 0, m_count = 0;
    int m_film = 0;       // which one: a read for the one before is let go
    ResultsFrame m_held;  // the one frame a turn is of
};

} // namespace gf::gui
