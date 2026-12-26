#include <QApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QCommandLineParser>
#include <QIcon>
#include <QQuickImageProvider>
#include <QPainter>
#include <QStandardPaths>
#include <QTimer>
#include <QDir>
#include <QDebug>
#include <functional>
#include <memory>
#include "../../conjunction-design/common/overflow_audit.h"

#include "settings_manager.h"
#include "system_info.h"
#include "network_backend.h"
#include "bluetooth_backend.h"
#include "display_backend.h"
#include "audio_backend.h"
#include "windows_backend.h"
#include "updates_backend.h"
#include "startup_disk_backend.h"
#include "bt_sync_backend.h"
#include "boot_health_backend.h"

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

class IconImageProvider : public QQuickImageProvider {
public:
    IconImageProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override {
        int width = requestedSize.width() > 0 ? requestedSize.width() : 64;
        int height = requestedSize.height() > 0 ? requestedSize.height() : 64;
        if (size) *size = QSize(width, height);

        QIcon icon = QIcon::fromTheme(id);
        if (!icon.isNull()) {
            QPixmap pix = icon.pixmap(width, height);
            if (!pix.isNull()) return pix;
        }

        // Draw graceful fallback icon
        QPixmap pix(width, height);
        pix.fill(Qt::transparent);
        QPainter painter(&pix);
        painter.setRenderHint(QPainter::Antialiasing);

        QColor baseColor(52, 120, 246);
        if (id.contains("theme") || id.contains("appearance")) baseColor = QColor(142, 68, 173);
        else if (id.contains("desktop") || id.contains("dock")) baseColor = QColor(41, 128, 185);
        else if (id.contains("display") || id.contains("screen")) baseColor = QColor(39, 174, 96);
        else if (id.contains("sound") || id.contains("audio")) baseColor = QColor(230, 126, 34);
        else if (id.contains("network") || id.contains("wireless")) baseColor = QColor(22, 160, 133);
        else if (id.contains("bluetooth")) baseColor = QColor(41, 128, 185);
        else if (id.contains("about") || id.contains("help")) baseColor = QColor(127, 140, 141);

        qreal radius = qMax(4.0, width * 0.22);
        painter.setBrush(baseColor);
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(1, 1, width - 2, height - 2, radius, radius);

        painter.setPen(Qt::white);
        QFont f = painter.font();
        f.setBold(true);
        f.setPixelSize(qMax(8, (int)(height * 0.45)));
        painter.setFont(f);
        painter.drawText(QRect(0, 0, width, height), Qt::AlignCenter, id.left(2).toUpper());

        return pix;
    }
};

int main(int argc, char *argv[])
{
    QApplication::setApplicationName("conjunction-settings");
    QApplication::setApplicationDisplayName("System Settings");
    QApplication::setOrganizationName("Conjunction");
    QApplication::setDesktopFileName("org.conjunction.settings");

    if (QIcon::themeName().isEmpty() || QIcon::themeName() == "hicolor") {
        QIcon::setThemeName("breeze-dark");
    }

    for (int i = 1; i < argc; ++i) {
        if (QString(argv[i]) == "--scale" && i + 1 < argc) {
            qputenv("QT_SCALE_FACTOR", argv[i + 1]);
        }
    }

    QApplication app(argc, argv);

    QCommandLineParser parser;
    parser.setApplicationDescription("Conjunction System Settings");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption pageOption("page", "Navigate directly to setting page", "id");
    QCommandLineOption settingOption("setting", "Navigate directly to individual setting ID", "id");
    QCommandLineOption urlOption("url", "Settings URI (settings://<page>?setting=<id>)", "uri");
    QCommandLineOption searchOption("search", "Pre-fill search query", "query");
    QCommandLineOption darkOption("dark", "Force dark theme");
    QCommandLineOption lightOption("light", "Force light theme");
    QCommandLineOption scaleOption("scale", "UI scale factor", "factor");
    QCommandLineOption screenshotOption("screenshot", "Capture window to PNG file and exit", "file");
    QCommandLineOption timeoutOption("timeout", "Exit after ms", "ms");
    QCommandLineOption rtlOption("rtl", "Force right-to-left layout");
    QCommandLineOption fontScaleOption("font-scale", "UI typography scale factor", "scale", "1.0");
    QCommandLineOption widthOption("width", "Override initial window width", "px", "0");
    QCommandLineOption heightOption("height", "Override initial window height", "px", "0");
    QCommandLineOption stressModeOption("stress-mode", "Inject long stress labels and search query");
    QCommandLineOption auditOverflowOption("audit-overflow", "Walk settings page(s) and fail if any element or Text overflows");

    parser.addOption(pageOption);
    parser.addOption(settingOption);
    parser.addOption(urlOption);
    parser.addOption(searchOption);
    parser.addOption(darkOption);
    parser.addOption(lightOption);
    parser.addOption(scaleOption);
    parser.addOption(screenshotOption);
    parser.addOption(timeoutOption);
    parser.addOption(rtlOption);
    parser.addOption(fontScaleOption);
    parser.addOption(widthOption);
    parser.addOption(heightOption);
    parser.addOption(stressModeOption);
    parser.addOption(auditOverflowOption);
    parser.process(app);

    const bool reqRtl = parser.isSet(rtlOption) || qEnvironmentVariable("LANGUAGE").startsWith("ar") || app.isRightToLeft();
    if (reqRtl) {
        app.setLayoutDirection(Qt::RightToLeft);
    }

    auto *settingsMgr = new SettingsManager(&app);
    auto *systemInfo = new SystemInfo(&app);
    auto *networkBackend = new NetworkBackend(&app);
    auto *bluetoothBackend = new BluetoothBackend(&app);
    auto *displayBackend = new DisplayBackend(&app);
    auto *audioBackend = new AudioBackend(&app);
    auto *windowsBackend = new WindowsBackend(&app);
    auto *updatesBackend = new UpdatesBackend(&app);
    auto *startupDiskBackend = new StartupDiskBackend(&app);
    auto *btSyncBackend = new BtSyncBackend(&app);
    auto *bootHealthBackend = new BootHealthBackend(&app);

    if (parser.isSet(darkOption)) {
        settingsMgr->setAppearanceMode("dark");
    } else if (parser.isSet(lightOption)) {
        settingsMgr->setAppearanceMode("light");
    }

    // Handle deep links and search
    if (parser.isSet(searchOption)) {
        settingsMgr->setSearchQuery(parser.value(searchOption));
    } else if (parser.isSet(urlOption)) {
        settingsMgr->handleUrl(parser.value(urlOption));
    } else if (parser.isSet(pageOption) || parser.isSet(settingOption)) {
        QString page = parser.value(pageOption);
        QString setting = parser.value(settingOption);
        if (page.isEmpty() && !setting.isEmpty()) {
            if (setting.startsWith("appearance.")) page = "appearance";
            else if (setting.startsWith("dock.") || setting.startsWith("desktop.")) page = "dock";
            else if (setting.startsWith("displays.")) page = "displays";
            else if (setting.startsWith("sound.")) page = "sound";
            else if (setting.startsWith("network.")) page = "network";
            else if (setting.startsWith("bluetooth.")) page = "bluetooth";
            else if (setting.startsWith("startup-disk.")) page = "startup-disk";
            else page = "about";
        }
        settingsMgr->navigateTo(!page.isEmpty() ? page : "about", setting);
    }

    QQmlApplicationEngine engine;
    engine.addImageProvider("icon", new IconImageProvider());
    engine.addImageProvider("avatar", new AvatarImageProvider());

    QString appDir = QCoreApplication::applicationDirPath();
    engine.addImportPath("/usr/lib/qt6/qml");
    engine.addImportPath("/usr/lib64/qt6/qml");
    engine.addImportPath("/work/conjunction-design/qml");
    engine.addImportPath(appDir + "/../../conjunction-design/qml");
    auto addCompiledImportPath = [&](const QString &p) {
        if (QFile::exists(p + "/Conjunction/Design/shaders/liquid_glass.frag.qsb")) {
            engine.addImportPath(p);
        }
    };
    addCompiledImportPath("/tmp/build-design/qml");
    addCompiledImportPath("/usr/share/conjunction/qml");
    addCompiledImportPath(appDir + "/../share/conjunction/qml");

    engine.rootContext()->setContextProperty("SettingsManager", settingsMgr);
    engine.rootContext()->setContextProperty("SystemInfo", systemInfo);
    engine.rootContext()->setContextProperty("NetworkBackend", networkBackend);
    engine.rootContext()->setContextProperty("BluetoothBackend", bluetoothBackend);
    engine.rootContext()->setContextProperty("DisplayBackend", displayBackend);
    engine.rootContext()->setContextProperty("AudioBackend", audioBackend);
    engine.rootContext()->setContextProperty("WindowsBackend", windowsBackend);
    engine.rootContext()->setContextProperty("UpdatesBackend", updatesBackend);
    engine.rootContext()->setContextProperty("StartupDiskBackend", startupDiskBackend);
    engine.rootContext()->setContextProperty("BtSyncBackend", btSyncBackend);
    engine.rootContext()->setContextProperty("BootHealthBackend", bootHealthBackend);
    engine.rootContext()->setContextProperty("initialRtl", reqRtl);
    engine.rootContext()->setContextProperty("initialFontScale", parser.value(fontScaleOption).toDouble());
    engine.rootContext()->setContextProperty("initialStressMode", parser.isSet(stressModeOption));
    engine.rootContext()->setContextProperty("initialWidth", parser.value(widthOption).toInt());
    engine.rootContext()->setContextProperty("initialHeight", parser.value(heightOption).toInt());

    QString qmlFile = appDir + "/../share/conjunction/settings/SettingsWindow.qml";
    if (!QFile::exists(qmlFile)) qmlFile = "/usr/share/conjunction/settings/SettingsWindow.qml";
    if (!QFile::exists(qmlFile)) qmlFile = appDir + "/../qml/SettingsWindow.qml";
    if (!QFile::exists(qmlFile)) qmlFile = QDir::currentPath() + "/conjunction-settings/qml/SettingsWindow.qml";
    if (!QFile::exists(qmlFile)) qmlFile = "/work/conjunction-settings/qml/SettingsWindow.qml";

    qInfo() << "[conjunction-settings] Loading Settings QML:" << qmlFile;
    engine.load(QUrl::fromLocalFile(qmlFile));

    if (engine.rootObjects().isEmpty()) {
        qCritical() << "[conjunction-settings] Failed to load QML root object from" << qmlFile;
        return 1;
    }

    auto *window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());

    if (parser.isSet(auditOverflowOption)) {
        const QString reqPage = parser.value(pageOption);
        QStringList pages = (reqPage.isEmpty() || reqPage == QLatin1String("all"))
            ? QStringList{"about", "updates", "startup-disk", "appearance", "dock", "displays", "sound", "network", "bluetooth", "windows", "shortcuts", "default-apps", "search"}
            : QStringList{reqPage};
        auto failures = std::make_shared<int>(0);
        auto runNext = std::make_shared<std::function<void(int)>>();
        const bool isStress = parser.isSet(stressModeOption);
        const QString outPath = parser.value(screenshotOption);
        *runNext = [window, settingsMgr, pages, failures, runNext, isStress, outPath](int idx) {
            if (idx >= pages.size()) {
                if (!outPath.isEmpty() && window) {
                    QImage img = window->grabWindow();
                    QDir().mkpath(QFileInfo(outPath).absolutePath());
                    img.save(outPath);
                }
                fprintf(stderr, "SETTINGS_OVERFLOW_AUDIT pages=%d failures=%d\n",
                        static_cast<int>(pages.size()), *failures);
                QCoreApplication::exit(*failures == 0 ? 0 : 2);
                return;
            }
            const QString pg = pages.at(idx);
            if (pg == QLatin1String("search")) {
                settingsMgr->setSearchQuery(isStress
                    ? QStringLiteral("Donaudampfschifffahrtsgesellschaftskapitän_NotFound_UltraLongQuery")
                    : QStringLiteral("dock"));
            } else {
                settingsMgr->setSearchQuery(QString());
                settingsMgr->navigateTo(pg, QString());
            }
            QTimer::singleShot(180, [window, pg, idx, pages, failures, runNext]() {
                if (window) {
                    const auto findings = Conjunction::OverflowAudit::auditWindow(window);
                    if (findings.isEmpty()) {
                        fprintf(stderr, "[OVERFLOW PASS] settingsPage=%s\n", qPrintable(pg));
                    } else {
                        (*failures) += findings.size();
                        fprintf(stderr, "[OVERFLOW FAIL] settingsPage=%s findings=%d\n", qPrintable(pg), static_cast<int>(findings.size()));
                        for (const auto &f : findings) {
                            fprintf(stderr, "  - %s | %s | %s\n", qPrintable(f.kind), qPrintable(f.itemDesc), qPrintable(f.detail));
                        }
                    }
                }
                (*runNext)(idx + 1);
            });
        };
        QTimer::singleShot(300, [runNext]() { (*runNext)(0); });
    } else if (parser.isSet(screenshotOption)) {
        QString outPath = parser.value(screenshotOption);
        int delay = parser.isSet(timeoutOption) ? parser.value(timeoutOption).toInt() : 1200;

        QTimer::singleShot(delay, [window, outPath]() {
            if (window) {
                QImage img = window->grabWindow();
                QDir().mkpath(QFileInfo(outPath).absolutePath());
                if (img.save(outPath)) {
                    qInfo() << "[conjunction-settings] Screenshot saved to:" << outPath;
                } else {
                    qWarning() << "[conjunction-settings] Failed to save screenshot to:" << outPath;
                }
            }
            QCoreApplication::exit(0);
        });
    } else if (parser.isSet(timeoutOption)) {
        int timeoutMs = parser.value(timeoutOption).toInt();
        QTimer::singleShot(timeoutMs, []() {
            QCoreApplication::exit(0);
        });
    }

    return app.exec();
}
