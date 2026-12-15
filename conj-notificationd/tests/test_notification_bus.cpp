#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

// CTest starts a private bus. Exercise the two paths exactly as a posting
// client and the shell use them, including the interface on every signal.
class NotificationBusTest : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    QProcess daemon;
    const QString service = QStringLiteral("org.conjunction.Notifications");
    const QString path = QStringLiteral("/org/conjunction/Notifications");
    const QString desktop = QStringLiteral("org.freedesktop.Notifications");
    const QString desktopPath = QStringLiteral("/org/freedesktop/Notifications");
    uint added = 0, updated = 0, removed = 0, closed = 0, reason = 0;
    int changes = 0;
    QString summary;

public Q_SLOTS:
    void onAdded(uint id, const QString &) { added = id; }
    void onUpdated(uint id, const QString &json) {
        updated = id;
        summary = QJsonDocument::fromJson(json.toUtf8()).object()["summary"].toString();
    }
    void onRemoved(uint id) { removed = id; }
    void onClosed(uint id, uint why) { closed = id; reason = why; }
    void onHistoryChanged() { ++changes; }

private Q_SLOTS:
    void initTestCase() {
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        QVERIFY(!bus.interface()->isServiceRegistered(service).value());
        QVERIFY(!bus.interface()->isServiceRegistered(desktop).value());
        QVERIFY(home.isValid());
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("HOME", home.path());
        env.insert("XDG_DATA_HOME", home.path());
        daemon.setProcessEnvironment(env);
        daemon.start(qEnvironmentVariable("NOTIFICATION_DAEMON"), QStringList());
        QVERIFY(daemon.waitForStarted(2000));
        QTRY_VERIFY_WITH_TIMEOUT(bus.interface()->isServiceRegistered(service).value(), 3000);
        QVERIFY(bus.connect(service, path, service, "NotificationAdded", this, SLOT(onAdded(uint,QString))));
        QVERIFY(bus.connect(service, path, service, "NotificationUpdated", this, SLOT(onUpdated(uint,QString))));
        QVERIFY(bus.connect(service, path, service, "NotificationRemoved", this, SLOT(onRemoved(uint))));
        QVERIFY(bus.connect(service, path, service, "HistoryChanged", this, SLOT(onHistoryChanged())));
        QVERIFY(bus.connect(desktop, desktopPath, desktop, "NotificationClosed", this, SLOT(onClosed(uint,uint))));
    }

    void replaceAndExpire() {
        QDBusInterface api(desktop, desktopPath, desktop);
        QDBusInterface shell(service, path, service);
        api.setTimeout(1500);
        shell.setTimeout(1500);
        auto notify = [&](uint id, const QString &title, int ms) -> QDBusReply<uint> {
            return api.call("Notify", QString("Files"), id, QString(), title,
                            QString("Document"), QStringList(), QVariantMap(), ms);
        };
        auto banners = [&]() -> QDBusReply<QString> { return shell.call("GetActiveBannersJson"); };
        const auto first = notify(0, "Saving", 0);
        QVERIFY2(first.isValid(), qPrintable(first.error().message()));
        const auto id = first.value();
        QVERIFY(id != 0);
        QTRY_COMPARE_WITH_TIMEOUT(added, id, 1500);
        QTRY_COMPARE_WITH_TIMEOUT(changes, 1, 1500);
        const auto active = banners();
        QVERIFY(active.isValid());
        QCOMPARE(QJsonDocument::fromJson(active.value().toUtf8()).array().size(), 1);
        QCOMPARE(notify(id, "Saved", 100).value(), id);
        QTRY_COMPARE_WITH_TIMEOUT(updated, id, 1500);
        QCOMPARE(summary, "Saved");
        QTRY_COMPARE_WITH_TIMEOUT(changes, 2, 1500);
        QTRY_COMPARE_WITH_TIMEOUT(removed, id, 1500);
        QTRY_COMPARE_WITH_TIMEOUT(closed, id, 1500);
        QCOMPARE(reason, 1u);
        QCOMPARE(banners().value(), "[]");
        QDBusReply<QString> history = shell.call("GetHistoryJson");
        const auto items = QJsonDocument::fromJson(history.value().toUtf8()).array();
        QCOMPARE(items.size(), 1);
        QCOMPARE(items.first().toObject()["summary"].toString(), "Saved");
    }

    void cleanupTestCase() {
        daemon.terminate();
        if (!daemon.waitForFinished(1500)) {
            daemon.kill();
            daemon.waitForFinished(1000);
        }
    }
};

QTEST_GUILESS_MAIN(NotificationBusTest)
#include "test_notification_bus.moc"
