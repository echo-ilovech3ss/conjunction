#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QImage>
#include <QLockFile>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>

#include "app_installer.h"
#include "driver_installer.h"
#include "network_model.h"
#include "setup_backend.h"

// Serves the profile picture already cut to a circle.
class AvatarImageProvider : public QQuickImageProvider {
public:
    AvatarImageProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override {
        Q_UNUSED(id);
        QString path = QDir::homePath() + QStringLiteral("/.face.icon");
        if (!QFile::exists(path)) {
            path = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                   + QStringLiteral("/conjunction/avatar.png");
        }
        const QPixmap src(path);
        if (src.isNull()) return src;
        const int side = requestedSize.width() > 0 ? requestedSize.width() : 256;
        const QPixmap scaled = src.scaled(side, side, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        QPixmap round(side, side);
        round.fill(Qt::transparent);
        QPainter p(&round);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath circle;
        circle.addEllipse(0, 0, side, side);
        p.setClipPath(circle);
        p.drawPixmap((side - scaled.width()) / 2, (side - scaled.height()) / 2, scaled);
        p.end();
        if (size) *size = round.size();
        return round;
    }
};

static int runInstallWorker(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/conjunction");
    QDir().mkpath(dir);
    QLockFile lock(dir + QStringLiteral("/pending-apps.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return 0; // the running one re-reads the queue
    if (AppCatalog::readQueue().isEmpty()) return 0;
    AppInstallWorker worker;
    QObject::connect(&worker, &AppInstallWorker::done, &app, &QCoreApplication::quit);
    worker.start();
    return app.exec();
}

int main(int argc, char *argv[])
{
    QCoreApplication::setApplicationName(QStringLiteral("conjunction-setup"));
    QCoreApplication::setOrganizationName(QStringLiteral("Conjunction"));

    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--install-apps") == 0) return runInstallWorker(argc, argv);
    }

    QApplication::setApplicationDisplayName(QStringLiteral("Welcome"));
    QApplication::setDesktopFileName(QStringLiteral("org.conjunction.setup"));

    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor")) {
        QIcon::setThemeName(QStringLiteral("MacTahoe-dark"));
    }

    QApplication app(argc, argv);
    // The graphics driver may still be installing when the window closes.
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Conjunction OS first-time setup"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption stepOption(QStringLiteral("step"),
        QStringLiteral("Open at a step: welcome, wifi, you, look, graphics, apps, done, or its number"), QStringLiteral("step"));
    QCommandLineOption installOption(QStringLiteral("install-apps"), QStringLiteral("Install queued apps in the background, without a window"));
    QCommandLineOption screenshotOption(QStringLiteral("screenshot"), QStringLiteral("Capture setup window to PNG and exit"), QStringLiteral("file"));
    parser.addOption(stepOption);
    parser.addOption(installOption);
    parser.addOption(screenshotOption);
    parser.process(app);

    auto *backend = new SetupBackend(&app);
    auto *network = new NetworkModel(&app);
    auto *driver = new DriverInstaller(&app);
    auto *apps = new AppCatalog(&app);

    if (!backend->isFirstRun()) apps->clearSelection(); // suggestions are for new computers only

    if (parser.isSet(stepOption)) backend->goToStep(parser.value(stepOption));
    else backend->resumeStep();

    QObject::connect(driver, &DriverInstaller::changed, backend, [=, &parser, &stepOption] {
        const bool wasVisible = backend->steps().contains(QStringLiteral("graphics"));
        backend->setGraphicsStepVisible(driver->recommended());
        if (!wasVisible && driver->recommended() && parser.value(stepOption) == QLatin1String("graphics")) {
            backend->goToStep(QStringLiteral("graphics"));
        }
    });
    driver->probe();
    apps->probeInstalled();
    backend->probeScreens();

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("avatar"), new AvatarImageProvider());

    // Ends the program, but never while a driver is half installed.
    auto quitWhenIdle = [&app, driver] {
        if (driver->state() == QLatin1String("installing")) {
            QObject::connect(driver, &DriverInstaller::finished, &app, &QCoreApplication::quit);
        } else {
            // Let the last settings messages leave first.
            QTimer::singleShot(400, &app, &QCoreApplication::quit);
        }
    };
    QObject::connect(backend, &SetupBackend::setupFinished, &app, quitWhenIdle);

    const QString appDir = QCoreApplication::applicationDirPath();
    engine.addImportPath(QStringLiteral("/usr/lib/qt6/qml"));
    engine.addImportPath(QStringLiteral("/usr/lib64/qt6/qml"));
    auto addCompiledImportPath = [&](const QString &p) {
        if (QFile::exists(p + QStringLiteral("/Conjunction/Design/shaders/liquid_glass.frag.qsb"))) {
            engine.addImportPath(p);
        }
    };
    addCompiledImportPath(QStringLiteral("/usr/share/conjunction/qml"));
    addCompiledImportPath(appDir + QStringLiteral("/../share/conjunction/qml"));

    engine.rootContext()->setContextProperty(QStringLiteral("Setup"), backend);
    engine.rootContext()->setContextProperty(QStringLiteral("Net"), network);
    engine.rootContext()->setContextProperty(QStringLiteral("Driver"), driver);
    engine.rootContext()->setContextProperty(QStringLiteral("Apps"), apps);

    QString qmlFile = appDir + QStringLiteral("/../share/conjunction/setup/SetupWindow.qml");
    if (!QFile::exists(qmlFile)) qmlFile = QStringLiteral("/usr/share/conjunction/setup/SetupWindow.qml");
    if (!QFile::exists(qmlFile)) qmlFile = QDir::currentPath() + QStringLiteral("/conjunction-setup/qml/SetupWindow.qml");

    engine.load(QUrl::fromLocalFile(qmlFile));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    if (parser.isSet(screenshotOption)) {
        const QString shotPath = parser.value(screenshotOption);
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QTimer::singleShot(1200, &app, [win, shotPath, &app]() {
            if (win) {
                QImage img = win->grabWindow();
                img.save(shotPath, "PNG");
            }
            app.quit();
        });
    }

    return app.exec();
}
