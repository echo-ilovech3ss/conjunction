#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QtQuickTest/quicktest.h>

class DockSetup final : public QObject
{
    Q_OBJECT
public slots:
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        QQmlComponent component(engine, QUrl::fromLocalFile(QStringLiteral(QUICK_TEST_SOURCE_DIR "/DockState.qml")));
        auto *state = component.create();
        if (!state) qFatal("%s", qPrintable(component.errorString()));
        state->setParent(engine);
        engine->rootContext()->setContextProperty(QStringLiteral("ShellState"), state);
    }
};

QUICK_TEST_MAIN_WITH_SETUP(dock, DockSetup)
#include "dock_test.moc"
