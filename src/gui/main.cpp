#include "core/ProcessTree.h"
#include "core/ApplicationInfo.h"
#include "gui/KeptPicture.h"
#include "gui/MainWindow.h"
#include "gui/Style.h"

#include <QApplication>
#include <QDir>
#include <QSettings>
#include <QSurfaceFormat>
#include <QVTKOpenGLNativeWidget.h>

#include <cstdio>
#include <cstring>

// The pictures kept with a study, drawn with no window (gf-study picture runs
// this): GridForge --pictures STUDY FOLDER. 0 when all of them were.
static int drawPictures(int argc, char *argv[])
{
    if (argc != 4) {
        std::fprintf(stderr, "GridForge: --pictures needs STUDY and the folder to put them in\n");
        return 1;
    }
#ifdef Q_OS_LINUX
    // On a machine with no display, as a server's.
    if (qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");  // gives no OpenGL: said, where a missing display would abort
#endif
    QGuiApplication app(argc, argv);
    const QStringList args = QGuiApplication::arguments();
    QString error;
    const std::vector<gf::gui::Drawn> drawn = gf::gui::drawKept(args[2], args[3], &error);
    if (error.isEmpty() && drawn.empty())
        error = "no pictures are kept with this study: in the window, Results, Save Picture, Keep with the study";
    if (!error.isEmpty()) {
        std::fprintf(stderr, "gf-study: %s\n", qPrintable(error));
        return 1;
    }
    int failed = 0;
    for (const gf::gui::Drawn &d : drawn) {
        if (d.file.isEmpty()) {
            std::fprintf(stderr, "gf-study: %s was not drawn: %s\n", qPrintable(d.name), qPrintable(d.error));
            ++failed;
        } else {
            std::printf("wrote %s (%s)\n", qPrintable(QDir::toNativeSeparators(d.file)), qPrintable(d.of));
        }
    }
    return failed ? 1 : 0;
}

int main(int argc, char *argv[])
{
    gf::core::endChildrenWithThisProcess();  // what it starts ends with it (Windows)
    // Answered before any window system is touched, so a package or a
    // script can ask on a machine with no display.
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--version")) {
            std::printf("%s %s (build %s)\n", qPrintable(gf::core::applicationName()),
                        qPrintable(gf::core::applicationVersion()),
                        qPrintable(gf::core::applicationBuild()));
            return 0;
        }
    }

    // Must precede QApplication: QVTKOpenGLNativeWidget needs its own default
    // surface format to get a usable OpenGL context.
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    if (argc > 1 && !std::strcmp(argv[1], "--pictures"))
        return drawPictures(argc, argv);

    QApplication app(argc, argv);
    gf::gui::applyStyle(app);
    QApplication::setApplicationName(gf::core::applicationName());
    QApplication::setOrganizationName(QStringLiteral("Katalyst Nord"));
    QApplication::setApplicationVersion(gf::core::applicationVersion());

    Q_INIT_RESOURCE(icons);  // the icons live in the static gf_gui library

    gf::gui::MainWindow window;
    // The window's size and docks as the user left them last time.
    QSettings settings;
    window.restoreLayout(settings);
    QObject::connect(&app, &QApplication::aboutToQuit, &window, [&window, &settings] { window.saveLayout(settings); });
    window.show();
    // A study folder named on the command line is opened.
    const QStringList args = QApplication::arguments();
    if (args.size() > 1)
        window.openStudy(args.last());
    return app.exec();
}
