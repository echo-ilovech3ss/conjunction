#include <QCoreApplication>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusAbstractAdaptor>
#include <QDBusError>
#include <iostream>

#include "notification_manager.h"

// Qt derives signal names from the sender's metaobject even if registerObject
// overrides the interface name. Give the shell its own signal sender.
class ShellNotifications final : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.conjunction.Notifications")

public:
    explicit ShellNotifications(NotificationManager *manager)
        : QDBusAbstractAdaptor(manager), m_manager(manager)
    {
        setAutoRelaySignals(true);
    }

public Q_SLOTS:
    QString GetHistoryJson() const { return m_manager->GetHistoryJson(); }
    QString GetActiveBannersJson() const { return m_manager->GetActiveBannersJson(); }
    void Dismiss(uint id) { m_manager->Dismiss(id); }
    void ClearAll() { m_manager->ClearAll(); }
    void TriggerAction(uint id, const QString &key) { m_manager->TriggerAction(id, key); }
    void SetDoNotDisturb(bool enabled) { m_manager->SetDoNotDisturb(enabled); }
    bool IsDoNotDisturb() const { return m_manager->IsDoNotDisturb(); }

Q_SIGNALS:
    void NotificationAdded(uint id, const QString &json);
    void NotificationUpdated(uint id, const QString &json);
    void NotificationRemoved(uint id);
    void HistoryChanged();

private:
    NotificationManager *m_manager;
};

// Forward declaration for self-tests
int runSelfTests();

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("conj-notificationd"));
    QCoreApplication::setOrganizationName(QStringLiteral("Conjunction"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Conjunction Notification Daemon"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption testModeOption(QStringLiteral("test-mode"), QStringLiteral("Run automated notification unit tests"));
    QCommandLineOption replaceOption(QStringLiteral("replace"), QStringLiteral("Replace existing notification daemon"));

    parser.addOption(testModeOption);
    parser.addOption(replaceOption);
    parser.process(app);

    if (parser.isSet(testModeOption)) {
        return runSelfTests();
    }

    QDBusConnection sessionBus = QDBusConnection::sessionBus();
    if (!sessionBus.isConnected()) {
        std::cerr << "conj-notificationd: Error: Cannot connect to session D-Bus: "
                  << sessionBus.lastError().message().toStdString() << std::endl;
        return 1;
    }

    auto *mgr = new NotificationManager(&app);

    // Register primary FreeDesktop service: org.freedesktop.Notifications
    QDBusConnection::RegisterOptions opts = QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals;
    if (!sessionBus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), mgr, opts)) {
        std::cerr << "conj-notificationd: Error registering D-Bus object /org/freedesktop/Notifications: "
                  << sessionBus.lastError().message().toStdString() << std::endl;
        return 1;
    }

    // Register Conjunction internal interface on /org/conjunction/Notifications
    new ShellNotifications(mgr);
    if (!sessionBus.registerObject(QStringLiteral("/org/conjunction/Notifications"), mgr,
                                   QDBusConnection::ExportAdaptors)) {
        std::cerr << "conj-notificationd: Error registering D-Bus object /org/conjunction/Notifications: "
                  << sessionBus.lastError().message().toStdString() << std::endl;
        return 1;
    }

    if (!sessionBus.registerService(QStringLiteral("org.freedesktop.Notifications"))) {
        std::cerr << "conj-notificationd: Notice: Could not claim org.freedesktop.Notifications immediately: "
                  << sessionBus.lastError().message().toStdString() << std::endl;
    }

    if (!sessionBus.registerService(QStringLiteral("org.conjunction.Notifications"))) {
        std::cerr << "conj-notificationd: Warning: Could not claim org.conjunction.Notifications: "
                  << sessionBus.lastError().message().toStdString() << std::endl;
    }

    // Also claim org.freedesktop.impl.portal.desktop.plasmanotify so flatpaks routed to plasmanotify reach here
    sessionBus.registerService(QStringLiteral("org.freedesktop.impl.portal.desktop.plasmanotify"));
    sessionBus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), mgr, opts);

    std::cout << "conj-notificationd: Ready, listening on org.freedesktop.Notifications and org.conjunction.Notifications" << std::endl;

    return app.exec();
}

#include "main.moc"
