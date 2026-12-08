#include "setup_backend.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QFont>

#ifdef Q_OS_UNIX
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

QString conjunctionConfigDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/conjunction");
}

QString settingsIniPath()
{
    return conjunctionConfigDir() + QStringLiteral("/settings.ini");
}

QString avatarConfigPath()
{
    return conjunctionConfigDir() + QStringLiteral("/avatar.png");
}

QString faceIconPath()
{
    return QDir::homePath() + QStringLiteral("/.face.icon");
}

QString customWallpaperStorePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
           + QStringLiteral("/conjunction/wallpaper-custom.jpg");
}

bool detectWindowsDualBoot()
{
    QProcess p;
    p.start(QStringLiteral("efibootmgr"), {});
    if (p.waitForFinished(700) && p.exitCode() == 0) {
        const QString out = QString::fromUtf8(p.readAllStandardOutput());
        if (out.contains(QLatin1String("Windows Boot Manager"), Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

} // namespace

SetupBackend::SetupBackend(QObject *parent)
    : QObject(parent)
{
    probeUserAndSystem();
    loadExistingState();
}

void SetupBackend::probeUserAndSystem()
{
    m_userName = qEnvironmentVariable("USER");
#ifdef Q_OS_UNIX
    if (struct passwd *pw = getpwuid(getuid())) {
        if (m_userName.isEmpty() && pw->pw_name) {
            m_userName = QString::fromLocal8Bit(pw->pw_name);
        }
        if (pw->pw_gecos) {
            const QString gecos = QString::fromLocal8Bit(pw->pw_gecos).split(',').value(0).trimmed();
            if (!gecos.isEmpty()) {
                m_displayName = gecos;
            }
        }
    }
#endif
    if (m_userName.isEmpty()) m_userName = QStringLiteral("user");
    if (m_displayName.isEmpty()) {
        m_displayName = m_userName;
        m_displayName[0] = m_displayName[0].toUpper();
    }

    m_isFirstRun = !QFile::exists(conjunctionConfigDir() + QStringLiteral("/setup-complete"));
    m_windowsDualBootDetected = detectWindowsDualBoot();

    if (QFile::exists(faceIconPath())) {
        m_avatarFilePath = faceIconPath();
        m_hasAvatar = true;
    } else if (QFile::exists(avatarConfigPath())) {
        m_avatarFilePath = avatarConfigPath();
        m_hasAvatar = true;
    }
}

void SetupBackend::loadExistingState()
{
    QSettings s(settingsIniPath(), QSettings::IniFormat);
    m_appearanceMode = s.value(QStringLiteral("Appearance/mode"), QStringLiteral("dark")).toString();
    m_accentColor = s.value(QStringLiteral("Appearance/accent"), QStringLiteral("blue")).toString();
    m_dockSize = qBound(24, s.value(QStringLiteral("Dock/size"), 54).toInt(), 96);
    m_dockMagnification = s.value(QStringLiteral("Dock/magnification"), true).toBool();
    m_dockAutoHide = s.value(QStringLiteral("Dock/autoHide"), false).toBool();
    m_reduceTransparency = s.value(QStringLiteral("Accessibility/reduceTransparency"), false).toBool();
    m_notchBar = s.value(QStringLiteral("TopBar/notch"), false).toBool();

    const QString wp = s.value(QStringLiteral("Desktop/wallpaper"), QStringLiteral("cosmic-dark")).toString();
    if (wp == QLatin1String("cosmic-light") || wp == QLatin1String("cosmic-dark")
        || wp == QLatin1String("warm-dunes") || wp == QLatin1String("obsidian-dunes")) {
        m_wallpaperPreset = wp;
    } else if (QFile::exists(wp)) {
        m_wallpaperPreset = QStringLiteral("custom");
        m_customWallpaperPath = wp;
    }

    QFile profFile(conjunctionConfigDir() + QStringLiteral("/setup-profile.json"));
    if (profFile.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(profFile.readAll()).object();
        if (!obj.value(QStringLiteral("displayName")).toString().isEmpty()) {
            m_displayName = obj.value(QStringLiteral("displayName")).toString();
        }
        if (!obj.value(QStringLiteral("experienceLevel")).toString().isEmpty()) {
            m_experienceLevel = obj.value(QStringLiteral("experienceLevel")).toString();
        }
        if (!obj.value(QStringLiteral("windowsCompatDepth")).toString().isEmpty()) {
            m_windowsCompatDepth = obj.value(QStringLiteral("windowsCompatDepth")).toString();
        }
        if (!obj.value(QStringLiteral("presetAvatar")).toString().isEmpty()) {
            m_selectedPresetAvatar = obj.value(QStringLiteral("presetAvatar")).toString();
        }
        if (obj.contains(QStringLiteral("dualBootWindowsHelper"))) {
            m_dualBootWindowsHelper = obj.value(QStringLiteral("dualBootWindowsHelper")).toBool(true);
        }
    }
}

QString SetupBackend::avatarSource() const
{
    if (!m_hasAvatar) return QString();
    return QStringLiteral("image://avatar/current?v=%1").arg(m_avatarRevision);
}

void SetupBackend::setDisplayName(const QString &name)
{
    const QString trimmed = name.trimmed();
    if (!trimmed.isEmpty() && m_displayName != trimmed) {
        m_displayName = trimmed;
        Q_EMIT profileChanged();
    }
}

void SetupBackend::setExperienceLevel(const QString &level)
{
    const QString norm = (level == QLatin1String("advanced")) ? QStringLiteral("advanced") : QStringLiteral("simple");
    if (m_experienceLevel != norm) {
        m_experienceLevel = norm;
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setWindowsCompatDepth(const QString &depth)
{
    static const QStringList valid = {
        QStringLiteral("minimal"),
        QStringLiteral("essential"),
        QStringLiteral("gaming"),
        QStringLiteral("workstation")
    };
    if (valid.contains(depth) && m_windowsCompatDepth != depth) {
        m_windowsCompatDepth = depth;
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setAppearanceMode(const QString &mode)
{
    const QString norm = (mode.toLower() == QLatin1String("light")) ? QStringLiteral("light") : QStringLiteral("dark");
    if (m_appearanceMode != norm) {
        m_appearanceMode = norm;
        syncDBusSetting(QStringLiteral("appearance.mode"), norm);
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setWallpaperPreset(const QString &preset)
{
    if (m_wallpaperPreset != preset) {
        m_wallpaperPreset = preset;
        QString target = preset;
        if (preset == QLatin1String("custom") && !m_customWallpaperPath.isEmpty()) {
            target = m_customWallpaperPath;
        }
        syncDBusSetting(QStringLiteral("desktop.wallpaper"), target);
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setAccentColor(const QString &accent)
{
    if (!accent.isEmpty() && m_accentColor != accent) {
        m_accentColor = accent;
        syncDBusSetting(QStringLiteral("appearance.accent"), accent);
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setDockSize(int size)
{
    const int bounded = qBound(24, size, 96);
    if (m_dockSize != bounded) {
        m_dockSize = bounded;
        syncDBusSetting(QStringLiteral("dock.size"), bounded);
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setDockMagnification(bool enabled)
{
    if (m_dockMagnification != enabled) {
        m_dockMagnification = enabled;
        syncDBusSetting(QStringLiteral("dock.magnification"), enabled);
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setDockAutoHide(bool enabled)
{
    if (m_dockAutoHide != enabled) {
        m_dockAutoHide = enabled;
        syncDBusSetting(QStringLiteral("dock.autoHide"), enabled);
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setReduceTransparency(bool enabled)
{
    if (m_reduceTransparency != enabled) {
        m_reduceTransparency = enabled;
        syncDBusSetting(QStringLiteral("accessibility.reduceTransparency"), enabled);
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setNotchBar(bool enabled)
{
    if (m_notchBar != enabled) {
        m_notchBar = enabled;
        syncDBusSetting(QStringLiteral("topbar.notch"), enabled);
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setDualBootWindowsHelper(bool enabled)
{
    if (m_dualBootWindowsHelper != enabled) {
        m_dualBootWindowsHelper = enabled;
        syncDBusSetting(QStringLiteral("system.windowsBootMenu"), enabled);
        Q_EMIT preferencesChanged();
    }
}

void SetupBackend::setStepIndex(int idx)
{
    const int bounded = qBound(0, idx, 5);
    if (m_stepIndex != bounded) {
        m_stepIndex = bounded;
        Q_EMIT stepIndexChanged();
    }
}

void SetupBackend::setStatus(const QString &msg)
{
    if (m_statusMessage != msg) {
        m_statusMessage = msg;
        Q_EMIT statusMessageChanged();
    }
}

void SetupBackend::syncDBusSetting(const QString &key, const QVariant &value)
{
    QDBusInterface shellSettings(
        QStringLiteral("org.conjunction.Settings"),
        QStringLiteral("/org/conjunction/Settings"),
        QStringLiteral("org.conjunction.Settings"),
        QDBusConnection::sessionBus());
    if (shellSettings.isValid()) {
        shellSettings.call(QDBus::NoBlock, QStringLiteral("SetSetting"), key, QVariant::fromValue(QDBusVariant(value)));
    }
}

bool SetupBackend::saveAvatarImage(const QImage &src)
{
    if (src.isNull()) return false;

    const int side = qMin(src.width(), src.height());
    const int xOff = (src.width() - side) / 2;
    const int yOff = (src.height() - side) / 2;
    const QImage cropped = src.copy(xOff, yOff, side, side)
                               .scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    QDir().mkpath(conjunctionConfigDir());
    const QString cfgPath = avatarConfigPath();
    const QString facePath = faceIconPath();

    const bool okCfg = cropped.save(cfgPath, "PNG");
    const bool okFace = cropped.save(facePath, "PNG");
    if (!okCfg && !okFace) {
        setStatus(QStringLiteral("Unable to save profile picture"));
        return false;
    }

#ifdef Q_OS_UNIX
    ::chmod(cfgPath.toLocal8Bit().constData(), 0644);
    ::chmod(facePath.toLocal8Bit().constData(), 0644);
#endif
    notifyAccountsServiceAvatar(facePath);

    m_avatarFilePath = facePath;
    m_hasAvatar = true;
    ++m_avatarRevision;
    Q_EMIT avatarChanged();
    return true;
}

void SetupBackend::notifyAccountsServiceAvatar(const QString &filePath)
{
    QDBusInterface accts(
        QStringLiteral("org.freedesktop.Accounts"),
        QStringLiteral("/org/freedesktop/Accounts"),
        QStringLiteral("org.freedesktop.Accounts"),
        QDBusConnection::systemBus());
    if (!accts.isValid()) return;

    QDBusReply<QDBusObjectPath> userPathReply = accts.call(QStringLiteral("FindUserByName"), m_userName);
    if (!userPathReply.isValid()) return;

    QDBusInterface userObj(
        QStringLiteral("org.freedesktop.Accounts"),
        userPathReply.value().path(),
        QStringLiteral("org.freedesktop.Accounts.User"),
        QDBusConnection::systemBus());
    if (userObj.isValid()) {
        userObj.call(QDBus::NoBlock, QStringLiteral("SetIconFile"), filePath);
    }
}

bool SetupBackend::pickAvatarFile()
{
    const QString startDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString picked = QFileDialog::getOpenFileName(
        nullptr,
        QStringLiteral("Choose Profile Picture"),
        startDir.isEmpty() ? QDir::homePath() : startDir,
        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
    if (picked.isEmpty()) return false;

    QImage img(picked);
    if (img.isNull()) {
        setStatus(QStringLiteral("Could not decode selected image"));
        return false;
    }

    m_selectedPresetAvatar = QStringLiteral("custom");
    if (saveAvatarImage(img)) {
        setStatus(QStringLiteral("Custom profile picture updated"));
        return true;
    }
    return false;
}

bool SetupBackend::selectPresetAvatar(int presetIndex)
{
    struct Palette {
        const char *name;
        const char *top;
        const char *bottom;
        const char *accent;
        const char *ring;
    };
    static const Palette presets[] = {
        {"Cosmic Nebula",   "#132B57", "#090F1E", "#E0F2FE", "#38BDF8"},
        {"Horizon Sky",     "#5EAEEB", "#234982", "#FFFFFF", "#BAE6FD"},
        {"Violet Orbit",    "#6D28D9", "#240C47", "#F3E8FF", "#C084FC"},
        {"Graphite Studio", "#3A3D42", "#16181B", "#F2F3F5", "#A0A6AF"},
        {"Emerald Nebula",  "#0D9488", "#0F292E", "#CCFBF1", "#2DD4BF"},
        {"Crimson Nova",    "#9D174D", "#3B071E", "#FCE7F3", "#F472B6"},
    };
    if (presetIndex < 0 || presetIndex >= 6) return false;
    const auto &p = presets[presetIndex];

    QImage canvas(512, 512, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    QLinearGradient bg(0, 0, 512, 512);
    bg.setColorAt(0.0, QColor(p.top));
    bg.setColorAt(1.0, QColor(p.bottom));
    painter.fillRect(0, 0, 512, 512, bg);

    // Subtle studio radial highlight + thin architectural halo
    QRadialGradient glow(180, 140, 360);
    glow.setColorAt(0.0, QColor(255, 255, 255, 42));
    glow.setColorAt(1.0, QColor(255, 255, 255, 0));
    painter.fillRect(0, 0, 512, 512, glow);

    QPen haloPen(QColor(p.ring));
    haloPen.setWidthF(4.0);
    painter.setPen(haloPen);
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QRectF(44, 44, 424, 424));

    const QString initial = m_displayName.isEmpty()
        ? QStringLiteral("S")
        : m_displayName.left(1).toUpper();

    QFont f(QStringLiteral("Inter"));
    f.setPixelSize(216);
    f.setWeight(QFont::DemiBold);
    painter.setFont(f);
    painter.setPen(QColor(p.accent));
    painter.drawText(QRect(0, 0, 512, 512), Qt::AlignCenter, initial);
    painter.end();

    m_selectedPresetAvatar = QString::number(presetIndex);
    if (saveAvatarImage(canvas)) {
        setStatus(QString::fromLatin1(p.name) + QStringLiteral(" selected"));
        return true;
    }
    return false;
}

void SetupBackend::clearAvatar()
{
    QFile::remove(faceIconPath());
    QFile::remove(avatarConfigPath());
    m_avatarFilePath.clear();
    m_hasAvatar = false;
    m_selectedPresetAvatar.clear();
    ++m_avatarRevision;
    Q_EMIT avatarChanged();
    setStatus(QStringLiteral("Using initial monogram avatar"));
}

bool SetupBackend::pickCustomWallpaper()
{
    const QString startDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString picked = QFileDialog::getOpenFileName(
        nullptr,
        QStringLiteral("Choose Wallpaper Image"),
        startDir.isEmpty() ? QDir::homePath() : startDir,
        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp)"));
    if (picked.isEmpty()) return false;

    QImage img(picked);
    if (img.isNull()) {
        setStatus(QStringLiteral("Could not load selected wallpaper"));
        return false;
    }

    const QString dest = customWallpaperStorePath();
    QDir().mkpath(QFileInfo(dest).absolutePath());
    if (!img.save(dest, "JPEG", 94)) {
        setStatus(QStringLiteral("Unable to save custom wallpaper"));
        return false;
    }

    m_customWallpaperPath = dest;
    m_wallpaperPreset = QStringLiteral("custom");
    syncDBusSetting(QStringLiteral("desktop.wallpaper"), dest);
    Q_EMIT preferencesChanged();
    setStatus(QStringLiteral("Custom wallpaper applied"));
    return true;
}

void SetupBackend::persistAllSettings()
{
    QDir().mkpath(conjunctionConfigDir());

    QSettings s(settingsIniPath(), QSettings::IniFormat);
    s.setValue(QStringLiteral("Appearance/mode"), m_appearanceMode);
    s.setValue(QStringLiteral("Appearance/accent"), m_accentColor);
    s.setValue(QStringLiteral("Dock/size"), m_dockSize);
    s.setValue(QStringLiteral("Dock/magnification"), m_dockMagnification);
    s.setValue(QStringLiteral("Dock/autoHide"), m_dockAutoHide);
    s.setValue(QStringLiteral("Accessibility/reduceTransparency"), m_reduceTransparency);
    s.setValue(QStringLiteral("TopBar/notch"), m_notchBar);
    s.setValue(QStringLiteral("System/windowsBootMenu"), m_dualBootWindowsHelper);

    const QString wpValue = (m_wallpaperPreset == QLatin1String("custom") && !m_customWallpaperPath.isEmpty())
        ? m_customWallpaperPath
        : m_wallpaperPreset;
    s.setValue(QStringLiteral("Desktop/wallpaper"), wpValue);
    s.sync();

    // Update Unix GECOS display name silently if changed
    if (!m_displayName.isEmpty()) {
        QProcess::startDetached(QStringLiteral("chfn"), {QStringLiteral("-f"), m_displayName, m_userName});
    }

    // Write Setup Assistant profile manifest
    QJsonObject prof;
    prof.insert(QStringLiteral("displayName"), m_displayName);
    prof.insert(QStringLiteral("experienceLevel"), m_experienceLevel);
    prof.insert(QStringLiteral("windowsCompatDepth"), m_windowsCompatDepth);
    prof.insert(QStringLiteral("presetAvatar"), m_selectedPresetAvatar);
    prof.insert(QStringLiteral("dualBootWindowsHelper"), m_dualBootWindowsHelper);
    prof.insert(QStringLiteral("creator"), QStringLiteral("Shreyas (@echo-ilovech3ss)"));
    prof.insert(QStringLiteral("completedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QFile profFile(conjunctionConfigDir() + QStringLiteral("/setup-profile.json"));
    if (profFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        profFile.write(QJsonDocument(prof).toJson(QJsonDocument::Indented));
    }

    // Write Windows Compatibility Layer profile defaults according to chosen depth
    const bool enableDirectX = (m_windowsCompatDepth == QLatin1String("gaming")
                                || m_windowsCompatDepth == QLatin1String("workstation"));
    const bool enableAutoPrefix = (m_windowsCompatDepth != QLatin1String("minimal"));

    QSettings winIni(conjunctionConfigDir() + QStringLiteral("/windows.ini"), QSettings::IniFormat);
    winIni.setValue(QStringLiteral("Default/compatDepth"), m_windowsCompatDepth);
    winIni.setValue(QStringLiteral("Default/windowsVersion"), QStringLiteral("win11"));
    winIni.setValue(QStringLiteral("Default/waylandDriver"), false);
    winIni.setValue(QStringLiteral("Default/dxvkEnabled"), enableDirectX);
    winIni.setValue(QStringLiteral("Default/vkd3dEnabled"), enableDirectX);
    winIni.setValue(QStringLiteral("Default/ntsyncEnabled"), true);
    winIni.setValue(QStringLiteral("Default/gamemodeEnabled"), m_windowsCompatDepth == QLatin1String("gaming"));
    winIni.setValue(QStringLiteral("Default/autoProvision"), enableAutoPrefix);
    winIni.sync();

    QFile marker(conjunctionConfigDir() + QStringLiteral("/setup-complete"));
    if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        marker.write("ok\n");
    }

    // Push live settings to shell daemon
    syncDBusSetting(QStringLiteral("appearance.mode"), m_appearanceMode);
    syncDBusSetting(QStringLiteral("appearance.accent"), m_accentColor);
    syncDBusSetting(QStringLiteral("dock.size"), m_dockSize);
    syncDBusSetting(QStringLiteral("dock.magnification"), m_dockMagnification);
    syncDBusSetting(QStringLiteral("dock.autoHide"), m_dockAutoHide);
    syncDBusSetting(QStringLiteral("accessibility.reduceTransparency"), m_reduceTransparency);
    syncDBusSetting(QStringLiteral("topbar.notch"), m_notchBar);
    syncDBusSetting(QStringLiteral("system.windowsBootMenu"), m_dualBootWindowsHelper);
    syncDBusSetting(QStringLiteral("desktop.wallpaper"), wpValue);

    if (enableAutoPrefix && QFile::exists(QStringLiteral("/usr/bin/conj-open"))) {
        QProcess::startDetached(QStringLiteral("/usr/bin/conj-open"), {QStringLiteral("--provision-prefix")});
    }
}

void SetupBackend::applyAndFinish()
{
    m_applying = true;
    Q_EMIT applyingChanged();

    persistAllSettings();

    m_applying = false;
    Q_EMIT applyingChanged();
    Q_EMIT setupFinished();
}

void SetupBackend::skipSetup()
{
    QDir().mkpath(conjunctionConfigDir());
    QFile marker(conjunctionConfigDir() + QStringLiteral("/setup-complete"));
    if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        marker.write("skipped\n");
    }
    Q_EMIT setupFinished();
}
