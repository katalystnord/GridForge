#include "gui/Picture.h"

#include "core/FileWrite.h"
#include "gui/Style.h"

#include <QBuffer>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QSaveFile>
#include <QScopeGuard>

#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkLightKit.h>
#include <vtkMatrix4x4.h>
#include <vtkNew.h>
#include <vtkPolyData.h>
#include <vtkRenderer.h>
#include <vtkWindowToImageFilter.h>

#include <algorithm>

namespace gf::gui {

struct PictureMaker::Stage {
    QOffscreenSurface surface;
    QOpenGLContext context;
    vtkNew<vtkGenericOpenGLRenderWindow> window;
    vtkNew<vtkRenderer> renderer;
    vtkNew<vtkLightKit> lights;
    vtkNew<vtkCallbackCommand> makeCurrent, isCurrent;
    ResultsView view;
    bool ready = false;
    QString why = QStringLiteral("this computer gave no OpenGL to draw it with (with no display, install xvfb)");

    Stage()
    {
        surface.create();
        ready = context.create() && context.makeCurrent(&surface);
        if (!ready)
            return;
        // VTK's shaders need 3.2; a PC with no graphics driver may give less
        // (Windows' port, 2026-12-28: 3.0, and every shader failed).
        if (const auto [major, minor] = context.format().version(); major < 3 || (major == 3 && minor < 2)) {
            ready = false;
            why = QStringLiteral("this computer gives OpenGL %1.%2, and pictures need 3.2 or later: its graphics driver may be missing or old").arg(major).arg(minor);
            return;
        }
        window->SetOwnContext(0);
        makeCurrent->SetClientData(this);
        makeCurrent->SetCallback([](vtkObject *, unsigned long, void *self, void *) {
            auto *s = static_cast<Stage *>(self);
            s->context.makeCurrent(&s->surface);
        });
        isCurrent->SetClientData(this);
        isCurrent->SetCallback([](vtkObject *, unsigned long, void *self, void *said) {
            *static_cast<bool *>(said) = QOpenGLContext::currentContext() == &static_cast<Stage *>(self)->context;
        });
        window->AddObserver(vtkCommand::WindowMakeCurrentEvent, makeCurrent);
        window->AddObserver(vtkCommand::WindowIsCurrentEvent, isCurrent);
        window->SetSupportsOpenGL(1);
        window->SetIsDirect(1);
        // Its own, or it draws only where a view has loaded them before it.
        window->SetOpenGLSymbolLoader(
            [](void *of, const char *name) -> vtkGenericOpenGLRenderWindow::VTKOpenGLAPIProc {
                return static_cast<QOpenGLContext *>(of)->getProcAddress(name);
            },
            &context);
        window->SetReadyForRendering(true);
        window->SetMultiSamples(8);
        window->SetAlphaBitPlanes(1);
        lights->AddLightsToRenderer(renderer);
        window->AddRenderer(renderer);
        window->vtkOpenGLRenderWindow::OpenGLInitContext();  // loads them, as QVTKRenderWindowAdapter does
        ready = window->InitializeFromCurrentContext();
    }
    ~Stage()
    {
        if (context.isValid())
            context.makeCurrent(&surface);
        renderer->RemoveAllViewProps();
        if (ready)
            window->Finalize();
        context.doneCurrent();
    }
};

PictureMaker::PictureMaker() = default;
PictureMaker::~PictureMaker()
{
    QOpenGLContext *before = QOpenGLContext::currentContext();
    QSurface *on = before ? before->surface() : nullptr;
    m_stage.reset();
    if (before)
        before->makeCurrent(on);
}

Aside besideLegend(double from, double to, double width, double legend, double margin)
{
    const double limit = legend - margin;
    if (from < 0 || to > width || !(to > from) || to <= limit || limit <= margin)
        return {};
    Aside a;
    a.zoom = std::min(1.0, (limit - margin) / (to - from));
    a.left = width / 2 + (to - width / 2) * a.zoom - limit;
    return a;
}

void PictureMaker::newFilm(bool allRound)
{
    m_film = true;
    m_allRound = allRound;
    m_settled = false;
}

QImage PictureMaker::draw(const ResultsFrame &frame, const FrameWords &words, vtkCamera *camera, const PictureAsk &ask,
                          QString *error, double turn)
{
    // The window's own drawing goes on where it was. With none (gf-study), this
    // one is not left current: the next call took it for the window's, and the
    // destructor handed back to it once it was gone.
    QOpenGLContext *before = QOpenGLContext::currentContext();
    QSurface *on = before ? before->surface() : nullptr;
    const auto back = qScopeGuard([&] {
        if (before)
            before->makeCurrent(on);
        else if (m_stage)
            m_stage->context.doneCurrent();
    });
    if (!m_stage)
        m_stage = std::make_unique<Stage>();
    Stage &s = *m_stage;
    if (!s.ready || !frame.surface || !camera || ask.size.width() < 16 || ask.size.height() < 16) {
        *error = !s.ready ? s.why : QStringLiteral("there is nothing to draw");
        return {};
    }
    s.context.makeCurrent(&s.surface);
    s.window->SetSize(ask.size.width(), ask.size.height());
    s.window->SetDPI(ask.dpi);
    vtkRenderer *r = s.renderer;
    const bool light = ask.ground == PictureAsk::White;
    r->SetGradientBackground(ask.ground == PictureAsk::AsShown);
    if (ask.ground == PictureAsk::AsShown) {
        r->SetBackground(graphiteBottom[0], graphiteBottom[1], graphiteBottom[2]);
        r->SetBackground2(graphiteTop[0], graphiteTop[1], graphiteTop[2]);
    } else {
        r->SetBackground(1, 1, 1);
    }
    // On nothing the words are dark: such a picture goes on a page.
    r->SetBackgroundAlpha(ask.ground == PictureAsk::Transparent ? 0 : 1);
    s.view.setLook(ask.textScale, light || ask.ground == PictureAsk::Transparent);
    r->RemoveAllViewProps();
    s.view.draw(frame, words.title, words.labels, ask.caption ? words.caption : QString(), words.warns, words.scale);
    s.view.addTo(r);
    vtkCamera *c = r->GetActiveCamera();
    const double aspect = double(ask.size.width()) / ask.size.height();
    const auto stand = [&](double turned) {
        c->DeepCopy(camera);
        // Narrower than the view: from further off, or its sides were cut away.
        if (ask.seenAspect > aspect)
            c->Zoom(aspect / ask.seenAspect);
        if (m_allRound || turned != 0) {
            // About the part's middle, not where the eye happened to look.
            double b[6], p[3], f[3];
            frame.surface->GetBounds(b);
            c->GetPosition(p);
            c->GetFocalPoint(f);
            const double middle[3] = {(b[0] + b[1]) / 2, (b[2] + b[3]) / 2, (b[4] + b[5]) / 2};
            for (int k = 0; k < 3; ++k)
                p[k] += middle[k] - f[k];
            c->SetFocalPoint(middle);
            c->SetPosition(p);
            c->Azimuth(turned);
        }
    };
    stand(turn);
    r->ResetCameraClippingRange();
    s.view.place(r, s.window->GetDPI());
    if (!m_film || !m_settled) {
        // Every point of it as seen, at each of 24 turns if it goes round.
        const double width = ask.size.width(), height = ask.size.height();
        double from = width, to = 0, low = height, high = 0;
        vtkNew<vtkMatrix4x4> see;
        const vtkIdType points = frame.surface->GetNumberOfPoints(), every = m_allRound ? std::max<vtkIdType>(1, points / 20000) : 1;
        for (int k = 0; k < (m_allRound ? 24 : 1); ++k) {
            if (m_allRound)
                stand(15.0 * k);
            see->DeepCopy(c->GetCompositeProjectionTransformMatrix(aspect, -1, 1));
            for (vtkIdType i = 0; i < points; i += every) {
                double x[4] = {0, 0, 0, 1};
                frame.surface->GetPoint(i, x);
                see->MultiplyPoint(x, x);
                if (!(x[3] > 0))
                    continue;
                from = std::min(from, (x[0] / x[3] + 1) / 2 * width), to = std::max(to, (x[0] / x[3] + 1) / 2 * width);
                low = std::min(low, (x[1] / x[3] + 1) / 2 * height), high = std::max(high, (x[1] / x[3] + 1) / 2 * height);
            }
        }
        m_aside = low < 0 || high > height ? Aside{} : besideLegend(from, to, width, s.view.legendLeft(), 16 * ask.textScale);
        m_settled = true;
        stand(turn);
    }
    c->Zoom(m_aside.zoom);
    c->SetWindowCenter(c->GetWindowCenter()[0] + 2 * m_aside.left / ask.size.width(), c->GetWindowCenter()[1]);
    r->ResetCameraClippingRange();
    s.window->Render();
    vtkNew<vtkWindowToImageFilter> grab;
    grab->SetInput(s.window);
    grab->SetInputBufferTypeToRGBA();
    grab->ReadFrontBufferOff();
    grab->ShouldRerenderOff();
    grab->Update();
    vtkImageData *got = grab->GetOutput();
    int size[3];
    got->GetDimensions(size);
    if (size[0] != ask.size.width() || size[1] != ask.size.height() || got->GetNumberOfScalarComponents() != 4) {
        *error = QStringLiteral("drawn %1 x %2, not the size asked").arg(size[0]).arg(size[1]);
        return {};
    }
    QImage image(size[0], size[1], QImage::Format_RGBA8888);
    for (int y = 0; y < size[1]; ++y)
        std::copy_n(static_cast<const uchar *>(got->GetScalarPointer(0, size[1] - 1 - y, 0)), size_t(size[0]) * 4, image.scanLine(y));
    // Only one asked for on nothing is seen through.
    if (ask.ground != PictureAsk::Transparent)
        return image.convertToFormat(QImage::Format_RGBX8888).convertToFormat(QImage::Format_RGB888);
    return image;
}

bool savePng(QImage image, const QMap<QString, QString> &about, const QString &path, QString *error)
{
    for (auto it = about.begin(); it != about.end(); ++it)
        image.setText(it.key(), it.value());
    QByteArray bytes;
    QBuffer buffer(&bytes);
    QSaveFile file(path);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG") || !file.open(QIODevice::WriteOnly)
        || !core::writeAll(file, bytes) || !file.commit()) {
        *error = QStringLiteral("cannot write %1%2").arg(path, file.errorString().isEmpty() ? QString() : ": " + file.errorString());
        return false;
    }
    return true;
}

} // namespace gf::gui
