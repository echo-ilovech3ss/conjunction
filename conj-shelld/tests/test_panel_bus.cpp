#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

// Hold each player request until the test has exercised the shell around it.
class DelayedPlayer : public QDBusVirtualObject {
public:
    QList<QDBusMessage> pending;

    QString introspect(const QString &) const override {
        return R"(<interface name="org.mpris.MediaPlayer2.Player">
                    <property name="PlaybackStatus" type="s" access="read"/>
                    <property name="Metadata" type="a{sv}" access="read"/>
                  </interface>)";
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &) override {
        if (message.interface() != "org.freedesktop.DBus.Properties"
            || (message.member() != "Get" && message.member() != "GetAll")
            || message.arguments().value(0).toString() != "org.mpris.MediaPlayer2.Player")
            return false;
        message.setDelayedReply(true);
        pending.append(message);
        return true;
    }

    bool reply(int index, const QString &status, const QString &title, const QVariant &artist) {
        const QVariantMap metadata{{"xesam:title", title}, {"xesam:artist", artist}};
        const QVariantMap properties{{"PlaybackStatus", status}, {"Metadata", metadata}};
        return QDBusConnection::sessionBus().send(pending.takeAt(index).createReply(properties));
    }
};

class DelayedHistory : public QDBusVirtualObject {
public:
    QList<QDBusMessage> pending;
    bool cleared = false;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override {
        if (message.interface() != "org.conjunction.Notifications") return false;
        if (message.member() == "ClearAll") {
            cleared = true;
            return !message.isReplyRequired() || bus.send(message.createReply());
        }
        if (message.member() != "GetHistoryJson") return false;
        message.setDelayedReply(true);
        pending.append(message);
        return true;
    }

    bool reply(int index, const QString &title) {
        const auto json = QStringLiteral(R"([{"id":1,"appName":"Files","summary":"%1"}])").arg(title);
        return QDBusConnection::sessionBus().send(pending.takeAt(index).createReply(json));
    }
};

class PanelBusTest : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    QProcess shell;
    DelayedPlayer player;
    DelayedHistory history;
    const QString service = QStringLiteral("org.conjunction.Settings");
    const QString path = QStringLiteral("/org/conjunction/Settings");
    const QString playerName = QStringLiteral("org.mpris.MediaPlayer2.MotionTest");

    QDBusPendingReply<> request(const QString &method) {
        const auto message = QDBusMessage::createMethodCall(service, path, service, method);
        return QDBusConnection::sessionBus().asyncCall(message, 1500);
    }

    QVariant read(const QString &name) {
        auto message = QDBusMessage::createMethodCall(service, path, "org.freedesktop.DBus.Properties", "Get");
        message << service << name;
        const QDBusReply<QDBusVariant> reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 500);
        return reply.isValid() ? reply.value().variant() : QVariant();
    }

    QStringList rows(const QString &property, const QString &key) {
        const auto list = qdbus_cast<QVariantList>(read(property));
        QStringList values;
        for (const auto &row : list) values.append(qdbus_cast<QVariantMap>(row).value(key).toString());
        return values;
    }

private Q_SLOTS:
    void initTestCase() {
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(home.isValid());
        QVERIFY(bus.isConnected());
        QVERIFY(!bus.interface()->isServiceRegistered(service).value());
        QVERIFY(bus.registerVirtualObject("/org/mpris/MediaPlayer2", &player));
        QVERIFY(bus.registerService(playerName));

        auto env = QProcessEnvironment::systemEnvironment();
        for (const auto *key : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "PATH"})
            env.insert(key, home.path());
        env.insert("QT_QPA_PLATFORM", "offscreen");
        env.insert("QT_QUICK_BACKEND", "software");
        env.insert("QT_QUICK_CONTROLS_STYLE", "Basic");
        env.insert("QML_DISABLE_DISK_CACHE", "1");
        env.insert("QML_IMPORT_PATH", QDir::current().filePath("conjunction-design/qml"));
        shell.setProcessEnvironment(env);
        shell.start(qEnvironmentVariable("SHELL_DAEMON"),
                    {"--composite", "--width", "1120", "--height", "740", "--timeout", "15000"});
        QVERIFY(shell.waitForStarted(2000));
        // The initial hardware poll also establishes that the shell entered its event loop.
        QTRY_VERIFY_WITH_TIMEOUT(!player.pending.isEmpty() || shell.state() == QProcess::NotRunning, 4000);
        QVERIFY2(!player.pending.isEmpty(), shell.readAllStandardError().constData());
    }

    void slowPlayerDoesNotBlockDismissal() {
        auto open = request("toggleControlCenter");
        QTRY_VERIFY_WITH_TIMEOUT(open.isFinished(), 1000);
        QVERIFY2(open.isValid(), qPrintable(open.error().message()));
        QCOMPARE(read("controlCenterVisible"), QVariant(true));
        QTRY_COMPARE_WITH_TIMEOUT(player.pending.size(), 2, 1000);
        auto close = request("toggleControlCenter");
        QTRY_VERIFY_WITH_TIMEOUT(close.isFinished(), 1000);
        QVERIFY2(close.isValid(), qPrintable(close.error().message()));
        QCOMPARE(read("controlCenterVisible"), QVariant(false));
        QCOMPARE(player.pending.at(1).member(), "GetAll");

        // A slow startup reply must not overwrite the more recent panel refresh.
        QVERIFY(player.reply(1, "Playing", "Current", QStringList{"S", "A"}));
        QTRY_COMPARE_WITH_TIMEOUT(read("mediaTitle"), QVariant("Current"), 1000);
        QVERIFY(player.reply(0, "Paused", "Stale", "Old artist"));
        QCOMPARE(read("mediaAvailable"), QVariant(true));
        QCOMPARE(read("mediaPlaying"), QVariant(true));
        QCOMPARE(read("mediaArtist"), QVariant("S, A"));
        QCOMPARE(read("mediaTitle"), QVariant("Current"));
        QCOMPARE(read("controlCenterVisible"), QVariant(false));

        auto refresh = request("refreshHardwareState");
        QTRY_VERIFY_WITH_TIMEOUT(refresh.isFinished() && !player.pending.isEmpty(), 1000);
        QVERIFY(refresh.isValid());
        QVERIFY(player.reply(0, "Paused", "", "Solo"));
        QTRY_COMPARE_WITH_TIMEOUT(read("mediaTitle"), QVariant("MotionTest"), 1000);
        QCOMPARE(read("mediaPlaying"), QVariant(false));
        QCOMPARE(read("mediaArtist"), QVariant("Solo"));

        QVERIFY(QDBusConnection::sessionBus().unregisterService(playerName));
        auto clear = request("refreshHardwareState");
        QTRY_VERIFY_WITH_TIMEOUT(clear.isFinished(), 1000);
        QVERIFY(clear.isValid());
        QTRY_COMPARE_WITH_TIMEOUT(read("mediaAvailable"), QVariant(false), 1000);
        QCOMPARE(read("mediaTitle"), QVariant(QString()));
        QCOMPARE(read("mediaArtist"), QVariant(QString()));
    }

    void delayedHistoryRespectsDismissAndClear() {
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.registerVirtualObject("/org/conjunction/Notifications", &history));
        QVERIFY(bus.registerService("org.conjunction.Notifications"));
        auto open = request("toggleNotificationCenter");
        QTRY_VERIFY_WITH_TIMEOUT(open.isFinished() && history.pending.size() == 1, 1000);
        QVERIFY(open.isValid());
        QCOMPARE(read("notificationCenterVisible"), QVariant(true));
        auto close = request("toggleNotificationCenter");
        QTRY_VERIFY_WITH_TIMEOUT(close.isFinished(), 1000);
        QVERIFY(close.isValid());
        QCOMPARE(read("notificationCenterVisible"), QVariant(false));
        QVERIFY(history.reply(0, "Saved"));
        QTRY_COMPARE_WITH_TIMEOUT(rows("notificationHistory", "summary"), QStringList{"Saved"}, 1000);
        QCOMPARE(read("notificationCenterVisible"), QVariant(false));

        auto reopen = request("toggleNotificationCenter");
        QTRY_VERIFY_WITH_TIMEOUT(reopen.isFinished() && history.pending.size() == 1, 1000);
        QVERIFY(reopen.isValid());
        auto clear = request("clearNotificationHistory");
        QTRY_VERIFY_WITH_TIMEOUT(clear.isFinished() && history.cleared, 1000);
        QVERIFY(clear.isValid());
        QVERIFY(history.reply(0, "Outdated"));
        auto dismiss = request("toggleNotificationCenter");
        QTRY_VERIFY_WITH_TIMEOUT(dismiss.isFinished(), 1000);
        QVERIFY(dismiss.isValid());
        QVERIFY(read("notificationHistory").isValid());
        QVERIFY(rows("notificationHistory", "summary").isEmpty());
    }

    void catalogRefreshAllowsDismissal() {
        // The helper only returns a new app after the panel has dismissed.
        QFile helper(home.filePath("conj-appctl"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"(#!/bin/sh
test "$1" = list && test "$2" = --json && test -z "${3+x}" || exit 2
: > "$HOME/scanning"
count=0
while [ ! -f "$HOME/ready" ] && [ "$count" -lt 100 ]; do
    /bin/sleep 0.02
    count=$((count+1))
done
test -f "$HOME/ready" || exit 1
printf '%s' '[{"id":"org.example.Refresh","name":"Refresh test","bundle_path":"/example.app"},{"id":"org.example.Hidden","bundle_path":"/hidden.app","no_display":true},{"id":"org.example.Desktop","bundle_path":"/example.desktop"}]'
)");
        helper.close();
        QVERIFY(helper.setPermissions(QFile::ReadOwner | QFile::ExeOwner | QFile::WriteOwner));
        const auto initial = rows("appCatalog", "id");
        QVERIFY(initial.contains("org.conjunction.files"));
        QVERIFY(!initial.contains("org.example.Refresh"));
        auto open = request("toggleAppLauncher");
        QTRY_VERIFY_WITH_TIMEOUT(open.isFinished(), 1000);
        QVERIFY(open.isValid());
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(home.filePath("scanning")), 1000);
        QCOMPARE(read("appLauncherVisible"), QVariant(true));
        QCOMPARE(rows("appCatalog", "id"), initial);
        auto close = request("toggleAppLauncher");
        QTRY_VERIFY_WITH_TIMEOUT(close.isFinished(), 1000);
        QVERIFY(close.isValid());
        QCOMPARE(read("appLauncherVisible"), QVariant(false));
        // The old synchronous scan discarded a valid reply after 450 ms.
        QTest::qWait(500);
        QCOMPARE(rows("appCatalog", "id"), initial);
        QFile release(home.filePath("ready"));
        QVERIFY(release.open(QIODevice::WriteOnly));
        release.close();
        QTRY_VERIFY_WITH_TIMEOUT(rows("appCatalog", "id").contains("org.example.Refresh"), 2000);
        const auto updated = rows("appCatalog", "id");
        QVERIFY(!updated.contains("org.example.Hidden"));
        QVERIFY(!updated.contains("org.example.Desktop"));
        QCOMPARE(rows("appCatalog", "bundlePath").at(updated.indexOf("org.example.Refresh")),
                 QStringLiteral("/example.app"));
        QCOMPARE(read("appLauncherVisible"), QVariant(false));
    }

    void cleanupTestCase() {
        if (shell.state() == QProcess::NotRunning) return;
        shell.terminate();
        if (!shell.waitForFinished(1500)) {
            shell.kill();
            shell.waitForFinished(1000);
        }
    }
};

QTEST_GUILESS_MAIN(PanelBusTest)
#include "test_panel_bus.moc"
