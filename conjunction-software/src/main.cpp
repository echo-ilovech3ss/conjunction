#include "software_backend.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrlQuery>

static QPixmap tryLoadDirectIconPath(const QString &raw, int w, int h)
{
    QString path = raw;
    if (path.startsWith(QLatin1String("file://"))) {
        path = QUrl(path).toLocalFile();
    }
    if (!path.startsWith(QLatin1Char('/')) || !QFile::exists(path)) {
        return {};
    }
    QPixmap pix(path);
    if (pix.isNull()) {
        QIcon ic(path);
        if (!ic.isNull()) pix = ic.pixmap(w, h);
    }
    if (!pix.isNull()) {
        return pix.scaled(w, h, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return {};
}

static QPixmap tryLoadFromIconDirs(const QString &name, int w, int h)
{
    if (name.isEmpty() || name.contains(QLatin1Char('/')) || name.contains(QLatin1String(".."))) {
        return {};
    }
    const QString home = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    const QString appDir = QGuiApplication::applicationDirPath();
    const QStringList roots = {
        appDir + QStringLiteral("/../share/conjunction/software/icons"),
        QStringLiteral("/usr/share/conjunction/software/icons"),
        appDir + QStringLiteral("/../qml/icons"),
        QDir::currentPath() + QStringLiteral("/conjunction-software/qml/icons"),
        QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/128x128/apps"),
        QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/scalable/apps"),
        home + QStringLiteral("/.local/share/flatpak/exports/share/icons/hicolor/128x128/apps"),
        home + QStringLiteral("/.local/share/flatpak/exports/share/icons/hicolor/scalable/apps"),
        home + QStringLiteral("/.local/share/icons/hicolor/128x128/apps"),
        QStringLiteral("/usr/share/icons/hicolor/128x128/apps"),
        QStringLiteral("/usr/share/icons/hicolor/scalable/apps"),
        QStringLiteral("/usr/share/icons/hicolor/64x64/apps"),
        QStringLiteral("/usr/share/pixmaps"),
    };
    for (const QString &root : roots) {
        for (const QString &ext : {QStringLiteral(".png"), QStringLiteral(".svg"), QStringLiteral(".xpm")}) {
            const QString p = root + QLatin1Char('/') + name + ext;
            if (QFile::exists(p)) {
                QPixmap pix = tryLoadDirectIconPath(p, w, h);
                if (!pix.isNull()) return pix;
            }
        }
    }
    return {};
}

class ThemeIconProvider : public QQuickImageProvider {
public:
    ThemeIconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override {
        const int w = requestedSize.width() > 0 ? requestedSize.width() : 64;
        const int h = requestedSize.height() > 0 ? requestedSize.height() : 64;
        if (size) *size = QSize(w, h);

        QString rawNames = id;
        QString displayLabel;
        const int qIdx = id.indexOf(QLatin1Char('?'));
        if (qIdx >= 0) {
            rawNames = id.left(qIdx);
            QUrlQuery q(id.mid(qIdx + 1));
            displayLabel = q.queryItemValue(QStringLiteral("label"), QUrl::FullyDecoded).trimmed();
        }
        const bool isAppRow = !displayLabel.isEmpty();

        const QStringList candidates = rawNames.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &rawCand : candidates) {
            const QString cand = rawCand.trimmed();
            if (cand.isEmpty()) continue;
            if (isAppRow && (cand == QLatin1String("system-software-install")
                             || cand == QLatin1String("applications-software")
                             || cand == QLatin1String("package-x-generic"))) {
                continue;
            }
            if (QPixmap direct = tryLoadDirectIconPath(cand, w, h); !direct.isNull()) {
                return direct;
            }
            if (QPixmap found = tryLoadFromIconDirs(cand, w, h); !found.isNull()) {
                return found;
            }
            QIcon icon = QIcon::fromTheme(cand);
            if (!icon.isNull()) {
                QPixmap pix = icon.pixmap(w, h);
                if (!pix.isNull()) return pix;
            }
        }

        // Distinct deterministic squircle monogram per app
        QPixmap pix(w, h);
        pix.fill(Qt::transparent);
        QPainter p(&pix);
        p.setRenderHint(QPainter::Antialiasing);
        const QString seedStr = !displayLabel.isEmpty() ? displayLabel : rawNames;
        uint hash = 2166136261u;
        for (QChar ch : seedStr.toLower()) {
            hash ^= ch.unicode();
            hash *= 16777619u;
        }
        const int hue = static_cast<int>(hash % 360u);
        QColor c1 = QColor::fromHsv(hue, 185, 232);
        QColor c2 = QColor::fromHsv((hue + 38) % 360, 210, 155);
        QLinearGradient grad(0, 0, w, h);
        grad.setColorAt(0.0, c1);
        grad.setColorAt(1.0, c2);
        p.setBrush(grad);
        p.setPen(QPen(QColor(255, 255, 255, 68), qMax(1.0, w * 0.02)));
        p.drawRoundedRect(QRectF(1, 1, w - 2, h - 2), w * 0.24, h * 0.24);
        QLinearGradient sheen(0, 1, 0, h * 0.52);
        sheen.setColorAt(0.0, QColor(255, 255, 255, 92));
        sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
        p.setBrush(sheen);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(2, 2, w - 4, h * 0.48), w * 0.22, h * 0.22);

        p.setPen(Qt::white);
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(qMax(10, static_cast<int>(h * 0.38)));
        p.setFont(f);
        QString label;
        const QString src = !displayLabel.isEmpty() ? displayLabel
                            : (candidates.isEmpty() ? QStringLiteral("A") : candidates.first());
        const QStringList words = src.split(QRegularExpression(QStringLiteral("[\\s._-]+")), Qt::SkipEmptyParts);
        if (words.size() >= 2) {
            label = (words[0].left(1) + words[1].left(1)).toUpper();
        } else {
            label = src.left(2).toUpper();
        }
        p.drawText(QRect(0, 0, w, h), Qt::AlignCenter, label);
        return pix;
    }
};

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("conjunction-software"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Software"));
    QGuiApplication::setOrganizationName(QStringLiteral("Conjunction"));
    QGuiApplication::setDesktopFileName(QStringLiteral("org.conjunction.software"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Conjunction Software"));
    parser.addHelpOption();
    QCommandLineOption tabOpt(QStringLiteral("tab"), QStringLiteral("Initial tab"), QStringLiteral("tab"));
    QCommandLineOption searchOpt(QStringLiteral("search"), QStringLiteral("Search query"), QStringLiteral("query"));
    QCommandLineOption appOpt(QStringLiteral("app"), QStringLiteral("Open details for app ID"), QStringLiteral("id"));
    QCommandLineOption advOpt(QStringLiteral("advanced"), QStringLiteral("Enable Advanced mode"));
    QCommandLineOption darkOpt(QStringLiteral("dark"), QStringLiteral("Force dark theme"));
    QCommandLineOption lightOpt(QStringLiteral("light"), QStringLiteral("Force light theme"));
    QCommandLineOption widthOpt(QStringLiteral("width"), QStringLiteral("Window width"), QStringLiteral("px"), QStringLiteral("0"));
    QCommandLineOption heightOpt(QStringLiteral("height"), QStringLiteral("Window height"), QStringLiteral("px"), QStringLiteral("0"));
    QCommandLineOption screenshotOpt(QStringLiteral("screenshot"), QStringLiteral("Save screenshot PNG and exit"), QStringLiteral("file"));
    QCommandLineOption timeoutOpt(QStringLiteral("timeout"), QStringLiteral("Exit after ms"), QStringLiteral("ms"));
    parser.addOptions({tabOpt, searchOpt, appOpt, advOpt, darkOpt, lightOpt, widthOpt, heightOpt, screenshotOpt, timeoutOpt});
    parser.process(app);

    SoftwareBackend backend;
    if (parser.isSet(darkOpt)) backend.setIsDark(true);
    else if (parser.isSet(lightOpt)) backend.setIsDark(false);

    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor")) {
        QIcon::setThemeName(backend.isDark() ? QStringLiteral("MacTahoe-dark")
                                             : QStringLiteral("MacTahoe-light"));
    }

    if (parser.isSet(advOpt)) backend.setAdvancedMode(true);
    if (parser.isSet(tabOpt)) {
        const QString t = parser.value(tabOpt);
        if (t.startsWith(QLatin1String("group:"))) {
            backend.setActiveGroup(t.mid(6));
        } else {
            backend.setActiveTab(t);
        }
    }
    if (parser.isSet(searchOpt)) backend.setSearchQuery(parser.value(searchOpt));
    if (parser.isSet(appOpt)) backend.openAppDetails(parser.value(appOpt));

    QQmlApplicationEngine engine;
    const QString appDir = QGuiApplication::applicationDirPath();
    engine.addImportPath(QStringLiteral("/usr/lib64/qt6/qml"));
    engine.addImportPath(QStringLiteral("/usr/share/conjunction/qml"));
    engine.addImportPath(appDir + QStringLiteral("/../share/conjunction/qml"));
    engine.addImageProvider(QStringLiteral("icon"), new ThemeIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("SoftwareBackend"), &backend);
    engine.rootContext()->setContextProperty(QStringLiteral("initialWidth"), parser.value(widthOpt).toInt());
    engine.rootContext()->setContextProperty(QStringLiteral("initialHeight"), parser.value(heightOpt).toInt());

    QString qmlFile = appDir + QStringLiteral("/../share/conjunction/software/SoftwareWindow.qml");
    if (!QFile::exists(qmlFile)) qmlFile = QStringLiteral("/usr/share/conjunction/software/SoftwareWindow.qml");
    if (!QFile::exists(qmlFile)) qmlFile = appDir + QStringLiteral("/../qml/SoftwareWindow.qml");
    if (!QFile::exists(qmlFile)) qmlFile = QDir::currentPath() + QStringLiteral("/conjunction-software/qml/SoftwareWindow.qml");

    engine.load(QUrl::fromLocalFile(qmlFile));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (parser.isSet(screenshotOpt)) {
        const QString outPath = parser.value(screenshotOpt);
        const int delay = parser.isSet(timeoutOpt) ? parser.value(timeoutOpt).toInt() : 900;
        QTimer::singleShot(delay, [window, outPath]() {
            if (window) {
                QImage img = window->grabWindow();
                QDir().mkpath(QFileInfo(outPath).absolutePath());
                img.save(outPath);
            }
            QCoreApplication::exit(0);
        });
    } else if (parser.isSet(timeoutOpt)) {
        QTimer::singleShot(parser.value(timeoutOpt).toInt(), []() { QCoreApplication::exit(0); });
    }
    return app.exec();
}
