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
#include <QRegularExpression>
#include <QStandardPaths>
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
    const QStringList roots = {
        QStringLiteral("/usr/share/pixmaps"),
        QStringLiteral("/usr/share/icons/hicolor/128x128/apps"),
        QStringLiteral("/usr/share/icons/hicolor/scalable/apps"),
        QStringLiteral("/usr/share/icons/hicolor/64x64/apps"),
        QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/128x128/apps"),
        QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/scalable/apps"),
        home + QStringLiteral("/.local/share/flatpak/exports/share/icons/hicolor/128x128/apps"),
        home + QStringLiteral("/.local/share/flatpak/exports/share/icons/hicolor/scalable/apps"),
        home + QStringLiteral("/.local/share/icons/hicolor/128x128/apps"),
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

        // Parse optional ?label=DisplayName so fallbacks show a distinct per-app monogram
        QString rawNames = id;
        QString displayLabel;
        const int qIdx = id.indexOf(QLatin1Char('?'));
        if (qIdx >= 0) {
            rawNames = id.left(qIdx);
            QUrlQuery q(id.mid(qIdx + 1));
            displayLabel = q.queryItemValue(QStringLiteral("label"), QUrl::FullyDecoded).trimmed();
        }
        const bool isAppRow = !displayLabel.isEmpty();

        // Try direct file paths, Freedesktop/MacTahoe theme icons, and pixmap/Flatpak dirs
        const QStringList candidates = rawNames.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &rawCand : candidates) {
            const QString cand = rawCand.trimmed();
            if (cand.isEmpty()) continue;
            // Never mask an individual app row with the generic App Store icon
            if (isAppRow && (cand == QLatin1String("system-software-install")
                             || cand == QLatin1String("applications-software")
                             || cand == QLatin1String("package-x-generic"))) {
                continue;
            }
            if (QPixmap direct = tryLoadDirectIconPath(cand, w, h); !direct.isNull()) {
                return direct;
            }
            QIcon icon = QIcon::fromTheme(cand);
            if (!icon.isNull()) {
                QPixmap pix = icon.pixmap(w, h);
                if (!pix.isNull()) return pix;
            }
            if (QPixmap found = tryLoadFromIconDirs(cand, w, h); !found.isNull()) {
                return found;
            }
        }

        // Distinct deterministic macOS squircle monogram per app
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
        // Subtle upper Liquid Glass sheen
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
