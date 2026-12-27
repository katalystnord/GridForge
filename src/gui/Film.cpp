#include "gui/Film.h"

#include "core/ProcessTree.h"
#include "core/Toolkit.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QtConcurrent>

#include <vtkCamera.h>
#include <vtkPolyData.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gf::gui {

double swingShare(int i, int count)
{
    return std::cos(2 * std::numbers::pi * i / std::max(1, count));
}

QStringList ffmpegArguments(const QString &pictures, int perSecond, const QString &to, bool plain)
{
    QStringList a{"-hide_banner", "-loglevel", "error", "-y", "-framerate", QString::number(perSecond), "-i",
                  QDir(pictures).filePath("%05d.png")};
    if (to.endsWith(".gif", Qt::CaseInsensitive))
        // Its 256 colors chosen from the film's own.
        a << "-vf" << "split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=bayer" << "-loop" << "0";
    else {
        // yuv420p, which every player shows, and which needs even sides.
        a << "-vf" << "scale=trunc(iw/2)*2:trunc(ih/2)*2";
        if (!plain)
            a << "-c:v" << "libx264" << "-crf" << "18";
        a << "-pix_fmt" << "yuv420p" << "-movflags" << "+faststart";
    }
    return a << to;
}

QString ffmpegProgram()
{
    const std::optional<QString> named = core::namedProgram("ffmpeg");
    return named ? *named : QStandardPaths::findExecutable("ffmpeg");
}

Film::Film(QObject *parent) : QObject(parent)
{
    connect(&m_read, &QFutureWatcher<Read>::finished, this, &Film::drawn);
    m_ffmpeg.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_ffmpeg, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (m_running && e == QProcess::FailedToStart)
            fail(tr("ffmpeg did not start: %1").arg(m_ffmpeg.errorString()));
    });
    connect(&m_ffmpeg, &QProcess::finished, this, [this](int code, QProcess::ExitStatus how) {
        if (!m_running)
            return;
        if (how == QProcess::NormalExit && code == 0 && QFileInfo(m_ask.to).size() > 0) {
            m_running = false;
            m_kept.reset();
            emit done(m_ask.to, m_count);
        } else if (!m_plain && m_ask.to.endsWith(".mp4", Qt::CaseInsensitive)) {
            m_plain = true;  // an ffmpeg without x264: by its own way
            put();
        } else
            fail(tr("ffmpeg made no film: %1").arg(QString::fromUtf8(m_ffmpeg.readAll()).simplified().right(300)));
    });
}

Film::~Film()
{
    stop();
    m_read.waitForFinished();
}

void Film::start(const FilmAsk &what, vtkCamera *camera, const Words &words, const QMap<QString, QString> &about)
{
    stop();
    m_ask = what;
    m_words = words;
    m_about = about;
    m_camera = vtkSmartPointer<vtkCamera>::New();
    m_camera->DeepCopy(camera);
    m_running = true;
    m_plain = false;
    m_at = 0;
    m_count = what.kind == FilmAsk::TimePoints ? 0 : what.pictures;
    m_file.reset();
    m_held = {};
    ++m_film;
    const bool film = what.to.endsWith(".mp4", Qt::CaseInsensitive) || what.to.endsWith(".gif", Qt::CaseInsensitive);
    if (film) {
        m_kept = std::make_unique<QTemporaryDir>();
        m_folder = m_kept->path();
        if (ffmpegProgram().isEmpty() || !m_kept->isValid()) {
            fail(m_kept->isValid() ? tr("no ffmpeg on this computer to make a film with: install it, or save the pictures")
                                   : m_kept->errorString());
            return;
        }
    } else {
        m_kept.reset();
        m_folder = what.to;
        // Never among another film's pictures: the two would be one.
        if (!QDir().mkpath(m_folder) || !QDir(m_folder).entryList({"*.png"}, QDir::Files).isEmpty()) {
            fail(tr("%1 holds pictures already, or cannot be made").arg(m_folder));
            return;
        }
    }
    if (!m_read.isRunning())  // else once the one before has ended (drawn)
        ask();
}

void Film::stop()
{
    m_running = false;
    if (m_ffmpeg.state() != QProcess::NotRunning) {
        core::stopAndWait(m_ffmpeg, 2000);
        QFile::remove(m_ask.to);
    }
    m_kept.reset();
}

void Film::fail(const QString &why)
{
    m_running = false;
    m_kept.reset();
    emit failed(why);
}

void Film::ask()
{
    const FilmAsk a = m_ask;
    const std::shared_ptr<ResultsFile> file = m_file;
    const int at = m_at, count = m_count, film = m_film;
    const ResultsFrame held = m_held;
    m_read.setFuture(QtConcurrent::run([a, file, at, count, film, held] {
        Read r;
        r.file = file;
        r.film = film;
        if (held.surface) {
            r.frame = held;
            return r;
        }
        if (!r.file) {
            // Its own, so the window reads on beside it.
            r.file = std::make_shared<ResultsFile>();
            if (!r.file->open(a.results, &r.error))
                return r;
        }
        const double deform = a.deform * (a.kind == FilmAsk::Swing ? swingShare(at, count) : 1);
        r.frame = r.file->frame(a.kind == FilmAsk::TimePoints ? at : a.k, a.field, deform, a.slice);
        if (!r.frame.surface)
            r.error = QStringLiteral("time point %1 cannot be read").arg((a.kind == FilmAsk::TimePoints ? at : a.k) + 1);
        return r;
    }));
}

void Film::drawn()
{
    if (!m_running)
        return;
    const Read r = m_read.result();
    // Of the film before this one, stopped: this one's first is next.
    if (r.film != m_film) {
        ask();
        return;
    }
    if (!r.error.isEmpty()) {
        fail(r.error);
        return;
    }
    m_file = r.file;
    if (m_ask.kind == FilmAsk::Turn)
        m_held = r.frame;
    if (m_ask.kind == FilmAsk::TimePoints)
        m_count = m_file->timeCount();
    if (!m_maker)
        m_maker = std::make_unique<PictureMaker>();
    if (m_at == 0)
        m_maker->newFilm(m_ask.kind == FilmAsk::Turn);
    QString error;
    const double turn = m_ask.kind == FilmAsk::Turn ? 360.0 * m_at / m_count : 0;
    ResultsFrame frame = r.frame;
    // Said by its furthest: that is the scale of the film.
    ResultsFrame said = r.frame;
    said.deform = m_ask.deform;
    if (m_ask.kind == FilmAsk::Swing)
        frame.outline = nullptr;  // it comes and goes where the shape passes by
    const QImage image = m_maker->draw(frame, m_words(said), m_camera, m_ask.picture, &error, turn);
    if (image.isNull() || !savePng(image, m_about, QDir(m_folder).filePath(QString("%1.png").arg(m_at, 5, 10, QChar('0'))), &error)) {
        fail(error);
        return;
    }
    emit progress(++m_at, m_count);
    if (!m_running)
        return;  // stopped by who heard it
    if (m_at < m_count)
        ask();
    else if (m_kept)
        put();
    else {
        m_running = false;
        emit done(m_ask.to, m_count);
    }
}

void Film::put()
{
    core::endsWithThisProcess(m_ffmpeg);
    m_ffmpeg.start(ffmpegProgram(), ffmpegArguments(m_folder, m_ask.perSecond, m_ask.to, m_plain));
}

} // namespace gf::gui
