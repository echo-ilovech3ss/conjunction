#include "shell_state.h"
#include "spotlight_engine.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QTemporaryDir>
#include <QtQuickTest/quicktest.h>

// The real panel on the real engine, with a private home and an empty PATH so that
// nothing it starts can reach the desktop the test runs on.
class SpotlightSetup final : public QObject
{
    Q_OBJECT
public slots:
    void applicationAvailable()
    {
        for (const char *name : {"HOME", "PATH"}) qputenv(name, m_home.path().toLocal8Bit());
        for (const char *name : {"XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME"}) qunsetenv(name);
        QDir().mkpath(m_home.filePath(QStringLiteral("Documents")));
        QFile file(m_home.filePath(QStringLiteral("Documents/dock-notes.html")));
        if (!file.open(QIODevice::WriteOnly) || file.write("<b>bold</b> text") < 0) qFatal("Cannot write the test file");
    }
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        auto *shell = new ShellState(new WindowManager(engine), new MenuRegistrar(engine), engine);
        auto *spotlight = new SpotlightEngine(shell, engine);
        spotlight->setLauncher([](const QString &, const QStringList &) {});
        engine->rootContext()->setContextProperty(QStringLiteral("ShellState"), shell);
        engine->rootContext()->setContextProperty(QStringLiteral("SpotlightEngine"), spotlight);
    }

private:
    QTemporaryDir m_home;
};

QUICK_TEST_MAIN_WITH_SETUP(spotlight, SpotlightSetup)
#include "spotlight_ui_test.moc"
