#include "MainWindow.h"
#include "Splash.h"
#include "Theme.h"

#include <QApplication>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

#include <memory>

int main(int argc, char** argv)
{
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    QApplication::setApplicationName("AnimationStationPlus");
    QApplication::setOrganizationName("AnimationStationPlus");
    QApplication::setApplicationVersion(ASP_VERSION);
    QApplication::setWindowIcon(QIcon(":/app.ico"));
    QApplication::setQuitOnLastWindowClosed(false); // (until the main window is there)
    QFont f = app.font();
    if (f.pointSizeF() > 0)
        f.setPointSizeF(std::max(9.0, f.pointSizeF()));
    app.setFont(f);

    std::unique_ptr<Splash> splash;
    if (QSettings().value("view/intro", true).toBool()) {
        splash = std::make_unique<Splash>();
        splash->say("Colors and icons");
        splash->show();
    }
    std::unique_ptr<MainWindow> window;
    const QString recovery = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/Recovery";
    auto begin = [&] {
        window->show();
        QApplication::setQuitOnLastWindowClosed(true);
        if (splash) {
            splash->hide();
            splash.release()->deleteLater();
        }
        window->activateWindow();
        const QStringList args = app.arguments();
        // After the window has been drawn
        QTimer::singleShot(0, window.get(), [&window, args] {
            window->offerRecovery();
            if (args.size() > 1 && QFileInfo::exists(args[1]))
                window->openFile(args[1]);
        });
    };
    // In steps, with the animation getting its turn in between.
    QTimer::singleShot(120, &app, [&] {
        Theme::set(QSettings().value("view/dark", true).toBool());
        if (splash)
            splash->say("The window");
        QTimer::singleShot(120, &app, [&] {
            window = std::make_unique<MainWindow>(recovery);
            if (!splash)
                return begin();
            QObject::connect(splash.get(), &Splash::finished, &app, begin);
            splash->ready();
        });
    });
    const int code = app.exec();
    window.reset();
    return code;
}
