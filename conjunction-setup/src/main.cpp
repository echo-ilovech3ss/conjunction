#include <QApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickImageProvider>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QStandardPaths>
#include <QTimer>

#include "setup_backend.h"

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
        QPixmap pix(path);
        if (!pix.isNull() && requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0) {
            pix = pix.scaled(requestedSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        }
        if (size) *size = pix.size();
        return pix;
    }
};

int main(int argc, char *argv[])
{
    QApplication::setApplicationName(QStringLiteral("conjunction-setup"));
    QApplication::setApplicationDisplayName(QStringLiteral("Conjunction Setup Assistant"));
    QApplication::setOrganizationName(QStringLiteral("Conjunction"));
    QApplication::setDesktopFileName(QStringLiteral("org.conjunction.setup"));

    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor")) {
        QIcon::setThemeName(QStringLiteral("MacTahoe-dark"));
    }

    QApplication app(argc, argv);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Conjunction OS First-Boot & Customization Assistant"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption stepOption(QStringLiteral("step"), QStringLiteral("Jump to setup step (0-5)"), QStringLiteral("idx"));
    QCommandLineOption screenshotOption(QStringLiteral("screenshot"), QStringLiteral("Capture setup window to PNG and exit"), QStringLiteral("file"));
    parser.addOption(stepOption);
    parser.addOption(screenshotOption);
    parser.process(app);

    auto *backend = new SetupBackend(&app);
    if (parser.isSet(stepOption)) {
        backend->setStepIndex(parser.value(stepOption).toInt());
    }

    QObject::connect(backend, &SetupBackend::setupFinished, &app, &QCoreApplication::quit);

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("avatar"), new AvatarImageProvider());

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
        QTimer::singleShot(450, &app, [win, shotPath, &app]() {
            if (win) {
                QImage img = win->grabWindow();
                img.save(shotPath, "PNG");
            }
            app.quit();
        });
    }

    return app.exec();
}
