#include "setup_backend.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QFont>
#include <QRegularExpression>
#include <QTimer>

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

QString progressPath()
{
    return conjunctionConfigDir() + QStringLiteral("/setup-progress");
}

qreal textFactor(const QString &size)
{
    return size == QLatin1String("largest") ? 1.5 : size == QLatin1String("larger") ? 1.25 : 1.0;
}

QString detectOtherSystems()
{
    QProcess p;
    p.start(QStringLiteral("/usr/bin/conj-dualboot"), {QStringLiteral("others")});
    if (!p.waitForFinished(1500) || p.exitCode() != 0) return {};
    QStringList names;
    const QJsonArray systems = QJsonDocument::fromJson(p.readAllStandardOutput()).array();
    for (const QJsonValue &os : systems) names << os.toObject().value(QStringLiteral("name")).toString();
    return names.join(QStringLiteral(", "));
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
    m_originalName = m_displayName;

    m_isFirstRun = !QFile::exists(conjunctionConfigDir() + QStringLiteral("/setup-complete"));
    m_otherSystems = detectOtherSystems();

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
        const QString size = obj.value(QStringLiteral("textSize")).toString();
        if (size == QLatin1String("larger") || size == QLatin1String("largest")) m_textSize = size;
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
    // Colons, commas and control characters aren't allowed in account names.
    static const QRegularExpression bad(QStringLiteral("[:,\\x00-\\x1f\\x7f]"));
    const QString trimmed = QString(name).remove(bad).trimmed().left(80);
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
    const int bounded = qBound(0, idx, int(m_steps.size()) - 1);
    if (m_stepIndex != bounded) {
        // Colour pictures contain the first letter of the name; keep them in step.
        if (currentStep() == QLatin1String("you")) {
            bool isPreset = false;
            const int preset = m_selectedPresetAvatar.toInt(&isPreset);
            if (isPreset && m_hasAvatar) renderPresetAvatar(preset);
        }
        m_stepIndex = bounded;
        setStatus(QString());
        saveDraft();
        Q_EMIT stepIndexChanged();
    }
}

void SetupBackend::goToStep(const QString &idOrIndex)
{
    bool isNumber = false;
    const int n = idOrIndex.toInt(&isNumber);
    const int idx = isNumber ? n : m_steps.indexOf(idOrIndex);
    if (idx >= 0) setStepIndex(idx);
}

void SetupBackend::resumeStep()
{
    if (!m_isFirstRun) return;
    QFile f(progressPath());
    if (f.open(QIODevice::ReadOnly)) {
        const QString step = QString::fromLatin1(f.readAll()).trimmed();
        // The graphics step appears later, once the check has finished.
        goToStep(step == QLatin1String("graphics") ? QStringLiteral("look") : step);
    }
}

void SetupBackend::setGraphicsStepVisible(bool visible)
{
    const QString id = QStringLiteral("graphics");
    if (visible == m_steps.contains(id)) return;
    const QString current = currentStep();
    if (visible) m_steps.insert(m_steps.indexOf(QStringLiteral("look")) + 1, id);
    else m_steps.removeAll(id);
    m_stepIndex = qMax(0, m_steps.indexOf(current));
    Q_EMIT stepsChanged();
    Q_EMIT stepIndexChanged();
}

void SetupBackend::probeScreens()
{
    auto *p = new QProcess(this);
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) p->deleteLater();
    });
    QTimer::singleShot(10000, p, [p] { p->kill(); });
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        m_screens.clear();
        const QJsonArray outputs = QJsonDocument::fromJson(p->readAllStandardOutput())
                                       .object().value(QStringLiteral("outputs")).toArray();
        for (const auto &v : outputs) {
            const QJsonObject o = v.toObject();
            if (!o.value(QStringLiteral("enabled")).toBool()) continue;
            Screen s;
            s.name = o.value(QStringLiteral("name")).toString();
            s.baseScale = qMax(0.5, o.value(QStringLiteral("scale")).toDouble(1.0)) / textFactor(m_textSize);
            const QString mode = o.value(QStringLiteral("currentModeId")).toString();
            const QJsonArray modes = o.value(QStringLiteral("modes")).toArray();
            for (const auto &mv : modes) {
                const QJsonObject m = mv.toObject();
                if (m.value(QStringLiteral("id")).toString() != mode) continue;
                const QJsonObject size = m.value(QStringLiteral("size")).toObject();
                s.width = size.value(QStringLiteral("width")).toInt();
                s.height = size.value(QStringLiteral("height")).toInt();
            }
            const int rotation = o.value(QStringLiteral("rotation")).toInt(1);
            if (rotation == 2 || rotation == 8) std::swap(s.width, s.height);
            if (!s.name.isEmpty() && s.width > 0 && s.height > 0) m_screens << s;
        }
        // Only offer sizes that still leave room for ordinary windows.
        m_textSizes.clear();
        for (const char *name : {"normal", "larger", "largest"}) {
            const QString size = QLatin1String(name);
            bool fits = !m_screens.isEmpty();
            for (const auto &s : std::as_const(m_screens)) {
                const qreal scale = s.baseScale * textFactor(size);
                if (qMax(s.width, s.height) / scale < 1000 || qMin(s.width, s.height) / scale < 600) fits = false;
            }
            if (fits || (size == m_textSize && !m_screens.isEmpty())) m_textSizes << size;
        }
        Q_EMIT textSizeChanged();
    });
    p->start(QStringLiteral("kscreen-doctor"), {QStringLiteral("-j")});
}

void SetupBackend::setTextSize(const QString &size)
{
    if (size == m_textSize || !m_textSizes.contains(size)) return;
    m_textSize = size;
    QStringList args;
    for (const auto &s : std::as_const(m_screens)) {
        args << QStringLiteral("output.%1.scale.%2").arg(s.name).arg(s.baseScale * textFactor(size), 0, 'f', 2);
    }
    QProcess::startDetached(QStringLiteral("kscreen-doctor"), args);
    syncDBusSetting(QStringLiteral("displays.scale"), m_screens.first().baseScale * textFactor(size));
    Q_EMIT textSizeChanged();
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
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.conjunction.Settings"),
        QStringLiteral("/org/conjunction/Settings"),
        QStringLiteral("org.conjunction.Settings"),
        QStringLiteral("SetSetting"));
    msg << key << QVariant::fromValue(QDBusVariant(value));
    msg.setAutoStartService(false);
    QDBusConnection::sessionBus().asyncCall(msg);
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
        setStatus(QStringLiteral("Your picture couldn't be saved. You can try again later in System Settings."));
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

// The login screen and other accounts read the name and picture from AccountsService.
static void callAccounts(QObject *owner, const QString &user, const QString &method, const QString &arg)
{
    const QString service = QStringLiteral("org.freedesktop.Accounts");
    QDBusMessage find = QDBusMessage::createMethodCall(service, QStringLiteral("/org/freedesktop/Accounts"),
                                                       service, QStringLiteral("FindUserByName"));
    find << user;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(find, 5000), owner);
    QObject::connect(w, &QDBusPendingCallWatcher::finished, owner, [service, method, arg](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QString path = w->reply().arguments().value(0).value<QDBusObjectPath>().path();
        if (path.isEmpty()) return;
        QDBusMessage set = QDBusMessage::createMethodCall(service, path,
                                                          QStringLiteral("org.freedesktop.Accounts.User"), method);
        set << arg;
        QDBusConnection::systemBus().asyncCall(set);
    });
}

void SetupBackend::notifyAccountsServiceAvatar(const QString &filePath)
{
    callAccounts(this, m_userName, QStringLiteral("SetIconFile"), filePath);
}

void SetupBackend::applyRealName()
{
    if (m_displayName.isEmpty() || m_displayName == m_originalName) return;
    callAccounts(this, m_userName, QStringLiteral("SetRealName"), m_displayName);
    m_originalName = m_displayName;
}

bool SetupBackend::pickAvatarFile()
{
    const QString startDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString picked = QFileDialog::getOpenFileName(
        nullptr,
        QStringLiteral("Choose a photo of you"),
        startDir.isEmpty() ? QDir::homePath() : startDir,
        QStringLiteral("Pictures (*.png *.jpg *.jpeg *.webp *.bmp)"));
    if (picked.isEmpty()) return false;

    QImage img(picked);
    if (img.isNull()) {
        setStatus(QStringLiteral("That file couldn't be opened as a picture. Please pick another one."));
        return false;
    }

    m_selectedPresetAvatar = QStringLiteral("custom");
    if (saveAvatarImage(img)) {
        setStatus(QStringLiteral("Your photo has been added"));
        return true;
    }
    return false;
}

bool SetupBackend::selectPresetAvatar(int presetIndex)
{
    if (!renderPresetAvatar(presetIndex)) return false;
    setStatus(QString());
    return true;
}

bool SetupBackend::renderPresetAvatar(int presetIndex)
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
    return saveAvatarImage(canvas);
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
    setStatus(QString());
}

bool SetupBackend::pickCustomWallpaper()
{
    const QString startDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString picked = QFileDialog::getOpenFileName(
        nullptr,
        QStringLiteral("Choose a background picture"),
        startDir.isEmpty() ? QDir::homePath() : startDir,
        QStringLiteral("Pictures (*.png *.jpg *.jpeg *.webp)"));
    if (picked.isEmpty()) return false;

    QImage img(picked);
    if (img.isNull()) {
        setStatus(QStringLiteral("That file couldn't be opened as a picture. Please pick another one."));
        return false;
    }

    const QString dest = customWallpaperStorePath();
    QDir().mkpath(QFileInfo(dest).absolutePath());
    if (!img.save(dest, "JPEG", 94)) {
        setStatus(QStringLiteral("That picture couldn't be saved. Please pick another one."));
        return false;
    }

    m_customWallpaperPath = dest;
    m_wallpaperPreset = QStringLiteral("custom");
    syncDBusSetting(QStringLiteral("desktop.wallpaper"), dest);
    Q_EMIT preferencesChanged();
    setStatus(QStringLiteral("Background picture changed"));
    return true;
}

bool SetupBackend::persistAllSettings()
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

    applyRealName();
    saveProfile(true);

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
        marker.close();
    }
    const bool saved = QFile::exists(marker.fileName());
    QFile::remove(progressPath());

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
    return saved;
}

void SetupBackend::saveProfile(bool completed)
{
    QDir().mkpath(conjunctionConfigDir());
    QJsonObject prof;
    prof.insert(QStringLiteral("displayName"), m_displayName);
    prof.insert(QStringLiteral("experienceLevel"), m_experienceLevel);
    prof.insert(QStringLiteral("windowsCompatDepth"), m_windowsCompatDepth);
    prof.insert(QStringLiteral("presetAvatar"), m_selectedPresetAvatar);
    prof.insert(QStringLiteral("textSize"), m_textSize);
    prof.insert(QStringLiteral("dualBootWindowsHelper"), m_dualBootWindowsHelper);
    prof.insert(QStringLiteral("creator"), QStringLiteral("Shreyas (@echo-ilovech3ss)"));
    if (completed) {
        prof.insert(QStringLiteral("completedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    }
    QFile profFile(conjunctionConfigDir() + QStringLiteral("/setup-profile.json"));
    if (profFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        profFile.write(QJsonDocument(prof).toJson(QJsonDocument::Indented));
    }
}

void SetupBackend::saveDraft()
{
    if (!m_isFirstRun) return;
    saveProfile(false);
    QFile f(progressPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(currentStep().toLatin1());
    }
}

void SetupBackend::applyAndFinish()
{
    m_applying = true;
    Q_EMIT applyingChanged();
    const bool saved = persistAllSettings();
    m_applying = false;
    Q_EMIT applyingChanged();
    if (!saved) {
        // Still let them in; setup is simply offered again at the next login.
        qWarning("conjunction-setup: could not write the setup-complete marker");
    }
    Q_EMIT setupFinished();
}

void SetupBackend::finishLater()
{
    applyRealName();
    saveDraft();
    Q_EMIT setupFinished();
}

void SetupBackend::restartComputer()
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Reboot"));
    msg << true;
    QDBusConnection::systemBus().asyncCall(msg);
}
