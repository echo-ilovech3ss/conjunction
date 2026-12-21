#include "software_backend.h"

#include <QDir>
#include <QFile>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>

class ThemeIconProvider : public QQuickImageProvider {
public:
    ThemeIconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override {
        const int w = requestedSize.width() > 0 ? requestedSize.width() : 64;
        const int h = requestedSize.height() > 0 ? requestedSize.height() : 64;
        if (size) *size = QSize(w, h);

        // Try multiple MacTahoe / Freedesktop icon names (comma-separated candidates)
        const QStringList candidates = id.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &cand : candidates) {
            QIcon icon = QIcon::fromTheme(cand.trimmed());
            if (!icon.isNull()) {
                QPixmap pix = icon.pixmap(w, h);
                if (!pix.isNull()) return pix;
            }
        }

        // Crisp macOS squircle fallback badge when a third-party app has no installed theme icon
        QPixmap pix(w, h);
        pix.fill(Qt::transparent);
        QPainter p(&pix);
        p.setRenderHint(QPainter::Antialiasing);
        const QString key = id.toLower();
        QColor c1(0, 122, 255), c2(88, 86, 214);
        if (key.contains("game") || key.contains("steam") || key.contains("lutris")) {
            c1 = QColor(255, 55, 95); c2 = QColor(191, 90, 242);
        } else if (key.contains("wine") || key.contains("notepad") || key.contains("win")) {
            c1 = QColor(10, 132, 255); c2 = QColor(48, 209, 88);
        } else if (key.contains("android") || key.contains("newpipe") || key.contains("fdroid")) {
            c1 = QColor(48, 209, 88); c2 = QColor(0, 199, 190);
        } else if (key.contains("terminal") || key.contains("brew") || key.contains("ripgrep") || key.contains("jq")) {
            c1 = QColor(58, 58, 60); c2 = QColor(28, 28, 30);
        } else if (key.contains("mac") || key.contains("xcode")) {
            c1 = QColor(0, 122, 255); c2 = QColor(100, 210, 255);
        }
        QLinearGradient grad(0, 0, w, h);
        grad.setColorAt(0.0, c1);
        grad.setColorAt(1.0, c2);
        p.setBrush(grad);
        p.setPen(QPen(QColor(255, 255, 255, 55), 1.0));
        p.drawRoundedRect(QRectF(1, 1, w - 2, h - 2), w * 0.24, h * 0.24);
        p.setPen(Qt::white);
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(qMax(10, static_cast<int>(h * 0.38)));
        p.setFont(f);
        const QString label = candidates.isEmpty() ? QStringLiteral("A") : candidates.first().left(2).toUpper();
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

    SoftwareBackend backend;
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor")) {
        QIcon::setThemeName(backend.isDark() ? QStringLiteral("MacTahoe-dark")
                                             : QStringLiteral("MacTahoe-light"));
    }

    const QStringList args = app.arguments();
    for (int i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == QLatin1String("--search")) {
            backend.setSearchQuery(args[i + 1]);
        }
    }

    QQmlApplicationEngine engine;
    engine.addImportPath(QStringLiteral("/usr/share/conjunction/qml"));
    engine.addImportPath(QStringLiteral("/usr/lib64/qt6/qml"));
    engine.addImageProvider(QStringLiteral("icon"), new ThemeIconProvider());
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
