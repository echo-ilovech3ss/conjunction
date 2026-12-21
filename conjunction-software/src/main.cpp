#include "software_backend.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("conjunction-software"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Software"));
    QGuiApplication::setOrganizationName(QStringLiteral("Conjunction"));
    QGuiApplication::setDesktopFileName(QStringLiteral("org.conjunction.software"));

    SoftwareBackend backend;

    const QStringList args = app.arguments();
    for (int i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == QLatin1String("--search")) {
            backend.setSearchQuery(args[i + 1]);
        }
    }

    QQmlApplicationEngine engine;
    engine.addImportPath(QStringLiteral("/usr/share/conjunction/qml"));
    engine.addImportPath(QStringLiteral("/usr/lib64/qt6/qml"));
    engine.rootContext()->setContextProperty(QStringLiteral("SoftwareBackend"), &backend);

    const QString installedQml = QStringLiteral("/usr/share/conjunction/software/SoftwareWindow.qml");
    const QString localQml = QDir(QGuiApplication::applicationDirPath())
                                 .filePath(QStringLiteral("../qml/SoftwareWindow.qml"));
    engine.load(QUrl::fromLocalFile(QFile::exists(installedQml) ? installedQml : localQml));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }
    return app.exec();
}
