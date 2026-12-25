#include "settings_manager.h"
#include "../../conjunction-design/common/lite_mode.h"
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QUrl>
#include <QUrlQuery>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusVariant>
#include <QProcess>
#include <QSet>
#include <QDebug>

static QString settingsFilePath()
{
    QString configDir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return configDir + "/conjunction/settings.ini";
}

SettingsManager::SettingsManager(QObject *parent)
    : QObject(parent)
{
    loadSettings();

    // Listen for live setting changes broadcast over D-Bus from Shell or Control Center
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.connect(
            "org.conjunction.Settings",
            "/org/conjunction/Settings",
            "org.conjunction.Settings",
            "SettingChanged",
            this,
            SLOT(onDBusSettingChanged(QString, QDBusVariant))
        );
        QDBusInterface shell(
            QStringLiteral("org.conjunction.Settings"),
            QStringLiteral("/org/conjunction/Settings"),
            QStringLiteral("org.conjunction.Settings"),
            bus);
        if (shell.isValid()) {
            QDBusReply<QDBusVariant> mode = shell.call(QStringLiteral("GetSetting"), QStringLiteral("appearance.mode"));
            if (mode.isValid() && !mode.value().variant().toString().isEmpty()) {
                m_appearanceMode = mode.value().variant().toString();
            }
            QDBusReply<QDBusVariant> accent = shell.call(QStringLiteral("GetSetting"), QStringLiteral("appearance.accent"));
            if (accent.isValid() && !accent.value().variant().toString().isEmpty()) {
                m_appearanceAccent = accent.value().variant().toString();
            }
        }
    }
}

SettingsManager::~SettingsManager() = default;

void SettingsManager::loadSettings()
{
    QString path = settingsFilePath();
    QSettings s(path, QSettings::IniFormat);

    m_appearanceMode = s.value("Appearance/mode", "dark").toString();
    m_appearanceAccent = s.value("Appearance/accent", "blue").toString();
    m_reducedMotion = s.value("Accessibility/reducedMotion", s.value("Accessibility/reduced_motion", false)).toBool();
    m_reduceTransparency = s.value("Accessibility/reduceTransparency", false).toBool();
    m_increaseContrast = s.value("Accessibility/increaseContrast", false).toBool();
    m_liteMode = LiteMode::load(s);

    m_dockSize = qBound(16, s.value("Dock/size", 54).toInt(), 128);
    m_dockMagnification = s.value("Dock/magnification", true).toBool();
    m_dockMagnificationScale = s.value("Dock/magnification_scale", 1.45).toReal();
    m_dockMinimizeEffect = s.value("Dock/minimizeEffect", "genie").toString();
    m_dockDisplayPolicy = s.value("Dock/display_policy", "primary").toString();
    m_hotCornerBottomRight = s.value("HotCorners/bottomRight", 14).toInt();

    m_displayScale = s.value("Displays/scale", 1.0).toReal();
    m_soundVolume = s.value("Sound/volume", 75).toInt();
    m_soundMuted = s.value("Sound/muted", false).toBool();
    m_wifiEnabled = s.value("Network/wifi_enabled", true).toBool();
    m_bluetoothEnabled = s.value("Bluetooth/enabled", true).toBool();
    m_desktopWallpaper = s.value("Desktop/wallpaper", "conjunction-light.svg").toString();

    loadShortcuts();
}

void SettingsManager::writeSetting(const QString &key, const QVariant &value)
{
    // 1. Authoritative local file persistence
    QString path = settingsFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSettings s(path, QSettings::IniFormat);

    if (key == "appearance.mode") s.setValue("Appearance/mode", value.toString());
    else if (key == "appearance.accent") s.setValue("Appearance/accent", value.toString());
    else if (key == "dock.size") s.setValue("Dock/size", value.toInt());
    else if (key == "dock.magnification") s.setValue("Dock/magnification", value.toBool());
    else if (key == "dock.magnificationScale") s.setValue("Dock/magnification_scale", value.toReal());
    else if (key == "dock.minimizeEffect") s.setValue("Dock/minimizeEffect", value.toString());
    else if (key == "dock.displayPolicy") s.setValue("Dock/display_policy", value.toString());
    else if (key == "hotCorners.bottomRight") s.setValue("HotCorners/bottomRight", value.toInt());
    else if (key == "displays.scale") s.setValue("Displays/scale", value.toReal());
    else if (key == "sound.volume") s.setValue("Sound/volume", value.toInt());
    else if (key == "sound.muted") s.setValue("Sound/muted", value.toBool());
    else if (key == "network.wifi.enabled") s.setValue("Network/wifi_enabled", value.toBool());
    else if (key == "bluetooth.enabled") s.setValue("Bluetooth/enabled", value.toBool());
    else if (key == "accessibility.reducedMotion") s.setValue("Accessibility/reducedMotion", value.toBool());
    else if (key == "accessibility.reduceTransparency") s.setValue("Accessibility/reduceTransparency", value.toBool());
    else if (key == "accessibility.increaseContrast") s.setValue("Accessibility/increaseContrast", value.toBool());
    else if (key == "performance.liteMode") s.setValue("Performance/liteMode", value.toBool());
    else if (key == "desktop.wallpaper") s.setValue("Desktop/wallpaper", value.toString());
    s.sync();

    // 2. Synchronize via D-Bus to conj-shelld if available
    QDBusInterface shellSettings(
        "org.conjunction.Settings",
        "/org/conjunction/Settings",
        "org.conjunction.Settings",
        QDBusConnection::sessionBus()
    );
    if (shellSettings.isValid()) {
        shellSettings.call(QStringLiteral("SetSetting"), key, QVariant::fromValue(QDBusVariant(value)));
    }
}

void SettingsManager::onDBusSettingChanged(const QString &key, const QDBusVariant &dbusValue)
{
    const QVariant value = dbusValue.variant();
    if (key == "appearance.mode") {
        QString m = value.toString();
        if (m_appearanceMode != m) {
            m_appearanceMode = m;
            Q_EMIT appearanceModeChanged();
        }
    } else if (key == "appearance.accent") {
        QString a = value.toString();
        if (m_appearanceAccent != a) {
            m_appearanceAccent = a;
            Q_EMIT appearanceAccentChanged();
        }
    } else if (key == "dock.size") {
        int sz = value.toInt();
        if (m_dockSize != sz) {
            m_dockSize = sz;
            Q_EMIT dockSizeChanged();
        }
    } else if (key == "dock.magnification") {
        bool b = value.toBool();
        if (m_dockMagnification != b) {
            m_dockMagnification = b;
            Q_EMIT dockMagnificationChanged();
        }
    } else if (key == "dock.magnificationScale") {
        qreal sc = value.toReal();
        if (!qFuzzyCompare(m_dockMagnificationScale, sc)) {
            m_dockMagnificationScale = sc;
            Q_EMIT dockMagnificationScaleChanged();
        }
    } else if (key == "dock.displayPolicy") {
        QString p = value.toString();
        if (m_dockDisplayPolicy != p) {
            m_dockDisplayPolicy = p;
            Q_EMIT dockDisplayPolicyChanged();
        }
    } else if (key == "displays.scale") {
        qreal sc = value.toReal();
        if (!qFuzzyCompare(m_displayScale, sc)) {
            m_displayScale = sc;
            Q_EMIT displayScaleChanged();
        }
    } else if (key == "sound.volume") {
        int v = value.toInt();
        if (m_soundVolume != v) {
            m_soundVolume = v;
            Q_EMIT soundVolumeChanged();
        }
    } else if (key == "sound.muted") {
        bool m = value.toBool();
        if (m_soundMuted != m) {
            m_soundMuted = m;
            Q_EMIT soundMutedChanged();
        }
    } else if (key == "network.wifi.enabled") {
        bool b = value.toBool();
        if (m_wifiEnabled != b) {
            m_wifiEnabled = b;
            Q_EMIT wifiEnabledChanged();
        }
    } else if (key == "bluetooth.enabled") {
        bool b = value.toBool();
        if (m_bluetoothEnabled != b) {
            m_bluetoothEnabled = b;
            Q_EMIT bluetoothEnabledChanged();
        }
    } else if (key == "accessibility.reducedMotion") {
        bool b = value.toBool();
        if (m_reducedMotion != b) {
            m_reducedMotion = b;
            Q_EMIT reducedMotionChanged();
        }
    } else if (key == "accessibility.reduceTransparency") {
        bool b = value.toBool();
        if (m_reduceTransparency != b) {
            m_reduceTransparency = b;
            Q_EMIT reduceTransparencyChanged();
        }
    } else if (key == "performance.liteMode") {
        bool b = value.toBool();
        if (m_liteMode != b) {
            m_liteMode = b;
            Q_EMIT liteModeChanged();
        }
    } else if (key == "accessibility.increaseContrast") {
        bool b = value.toBool();
        if (m_increaseContrast != b) {
            m_increaseContrast = b;
            Q_EMIT increaseContrastChanged();
        }
    } else if (key == "dock.minimizeEffect") {
        QString e = value.toString();
        if (m_dockMinimizeEffect != e) {
            m_dockMinimizeEffect = e;
            Q_EMIT dockMinimizeEffectChanged();
        }
    } else if (key == "hotCorners.bottomRight") {
        int code = value.toInt();
        if (m_hotCornerBottomRight != code) {
            m_hotCornerBottomRight = code;
            Q_EMIT hotCornerBottomRightChanged();
        }
    } else if (key == "desktop.wallpaper") {
        QString wp = value.toString();
        if (m_desktopWallpaper != wp) {
            m_desktopWallpaper = wp;
            Q_EMIT desktopWallpaperChanged();
        }
    }
}

QString SettingsManager::appearanceMode() const { return m_appearanceMode; }
void SettingsManager::setAppearanceMode(const QString &mode)
{
    QString m = mode.toLower();
    if (m != "dark" && m != "light") return;
    if (m_appearanceMode != m) {
        m_appearanceMode = m;
        writeSetting("appearance.mode", m);
        Q_EMIT appearanceModeChanged();
    }
}

QString SettingsManager::appearanceAccent() const { return m_appearanceAccent; }
void SettingsManager::setAppearanceAccent(const QString &accent)
{
    if (m_appearanceAccent != accent) {
        m_appearanceAccent = accent;
        writeSetting("appearance.accent", accent);
        Q_EMIT appearanceAccentChanged();
    }
}

bool SettingsManager::reducedMotion() const { return m_reducedMotion; }
void SettingsManager::setReducedMotion(bool enabled)
{
    if (m_reducedMotion != enabled) {
        m_reducedMotion = enabled;
        writeSetting("accessibility.reducedMotion", enabled);
        Q_EMIT reducedMotionChanged();
    }
}

bool SettingsManager::reduceTransparency() const { return m_reduceTransparency; }
void SettingsManager::setReduceTransparency(bool enabled)
{
    if (m_reduceTransparency != enabled) {
        m_reduceTransparency = enabled;
        writeSetting("accessibility.reduceTransparency", enabled);
        Q_EMIT reduceTransparencyChanged();
    }
}

bool SettingsManager::liteMode() const { return m_liteMode; }
void SettingsManager::setLiteMode(bool enabled)
{
    if (m_liteMode != enabled) {
        m_liteMode = enabled;
        writeSetting("performance.liteMode", enabled);
        Q_EMIT liteModeChanged();
    }
}

bool SettingsManager::increaseContrast() const { return m_increaseContrast; }
void SettingsManager::setIncreaseContrast(bool enabled)
{
    if (m_increaseContrast != enabled) {
        m_increaseContrast = enabled;
        writeSetting("accessibility.increaseContrast", enabled);
        Q_EMIT increaseContrastChanged();
    }
}

QString SettingsManager::dockMinimizeEffect() const { return m_dockMinimizeEffect; }
void SettingsManager::setDockMinimizeEffect(const QString &effect)
{
    QString e = (effect == "scale") ? QStringLiteral("scale") : QStringLiteral("genie");
    if (m_dockMinimizeEffect != e) {
        m_dockMinimizeEffect = e;
        writeSetting("dock.minimizeEffect", e);
        Q_EMIT dockMinimizeEffectChanged();
    }
}

int SettingsManager::hotCornerBottomRight() const { return m_hotCornerBottomRight; }
void SettingsManager::setHotCornerBottomRight(int actionCode)
{
    if (m_hotCornerBottomRight != actionCode) {
        m_hotCornerBottomRight = actionCode;
        writeSetting("hotCorners.bottomRight", actionCode);
        Q_EMIT hotCornerBottomRightChanged();
    }
}

int SettingsManager::dockSize() const { return m_dockSize; }
void SettingsManager::setDockSize(int size)
{
    size = qBound(16, size, 128);
    if (m_dockSize != size) {
        m_dockSize = size;
        writeSetting("dock.size", size);
        Q_EMIT dockSizeChanged();
    }
}

bool SettingsManager::dockMagnification() const { return m_dockMagnification; }
void SettingsManager::setDockMagnification(bool enabled)
{
    if (m_dockMagnification != enabled) {
        m_dockMagnification = enabled;
        writeSetting("dock.magnification", enabled);
        Q_EMIT dockMagnificationChanged();
    }
}

qreal SettingsManager::dockMagnificationScale() const { return m_dockMagnificationScale; }
void SettingsManager::setDockMagnificationScale(qreal scale)
{
    scale = qBound(1.1, scale, 2.0);
    if (!qFuzzyCompare(m_dockMagnificationScale, scale)) {
        m_dockMagnificationScale = scale;
        writeSetting("dock.magnificationScale", scale);
        Q_EMIT dockMagnificationScaleChanged();
    }
}

QString SettingsManager::dockDisplayPolicy() const { return m_dockDisplayPolicy; }
void SettingsManager::setDockDisplayPolicy(const QString &policy)
{
    if (m_dockDisplayPolicy != policy) {
        m_dockDisplayPolicy = policy;
        writeSetting("dock.displayPolicy", policy);
        Q_EMIT dockDisplayPolicyChanged();
    }
}

qreal SettingsManager::displayScale() const { return m_displayScale; }
void SettingsManager::setDisplayScale(qreal scale)
{
    scale = qBound(1.0, scale, 2.5);
    if (!qFuzzyCompare(m_displayScale, scale)) {
        m_displayScale = scale;
        writeSetting("displays.scale", scale);
        Q_EMIT displayScaleChanged();
    }
}

int SettingsManager::soundVolume() const { return m_soundVolume; }
void SettingsManager::setSoundVolume(int vol)
{
    vol = qBound(0, vol, 100);
    if (m_soundVolume != vol) {
        m_soundVolume = vol;
        writeSetting("sound.volume", vol);
        Q_EMIT soundVolumeChanged();
    }
}

bool SettingsManager::soundMuted() const { return m_soundMuted; }
void SettingsManager::setSoundMuted(bool muted)
{
    if (m_soundMuted != muted) {
        m_soundMuted = muted;
        writeSetting("sound.muted", muted);
        Q_EMIT soundMutedChanged();
    }
}

bool SettingsManager::wifiEnabled() const { return m_wifiEnabled; }
void SettingsManager::setWifiEnabled(bool enabled)
{
    if (m_wifiEnabled != enabled) {
        m_wifiEnabled = enabled;
        writeSetting("network.wifi.enabled", enabled);
        Q_EMIT wifiEnabledChanged();
    }
}

bool SettingsManager::bluetoothEnabled() const { return m_bluetoothEnabled; }
void SettingsManager::setBluetoothEnabled(bool enabled)
{
    if (m_bluetoothEnabled != enabled) {
        m_bluetoothEnabled = enabled;
        writeSetting("bluetooth.enabled", enabled);
        Q_EMIT bluetoothEnabledChanged();
    }
}

QString SettingsManager::desktopWallpaper() const { return m_desktopWallpaper; }
void SettingsManager::setDesktopWallpaper(const QString &wallpaper)
{
    if (m_desktopWallpaper != wallpaper) {
        m_desktopWallpaper = wallpaper;
        writeSetting("desktop.wallpaper", wallpaper);
        Q_EMIT desktopWallpaperChanged();
    }
}

QString SettingsManager::activePage() const { return m_activePage; }
void SettingsManager::setActivePage(const QString &page)
{
    if (m_activePage != page) {
        m_activePage = page;
        if (m_pageHistoryIdx < m_pageHistory.size() - 1) {
            m_pageHistory = m_pageHistory.mid(0, m_pageHistoryIdx + 1);
        }
        m_pageHistory.append(page);
        m_pageHistoryIdx = m_pageHistory.size() - 1;
        Q_EMIT activePageChanged();
        Q_EMIT navigationHistoryChanged();
    }
}

bool SettingsManager::canGoBack() const { return m_pageHistoryIdx > 0; }
bool SettingsManager::canGoForward() const { return m_pageHistoryIdx + 1 < m_pageHistory.size(); }

void SettingsManager::goBack()
{
    if (!canGoBack()) return;
    m_pageHistoryIdx--;
    m_activePage = m_pageHistory.at(m_pageHistoryIdx);
    Q_EMIT activePageChanged();
    Q_EMIT navigationHistoryChanged();
}

void SettingsManager::goForward()
{
    if (!canGoForward()) return;
    m_pageHistoryIdx++;
    m_activePage = m_pageHistory.at(m_pageHistoryIdx);
    Q_EMIT activePageChanged();
    Q_EMIT navigationHistoryChanged();
}

QString SettingsManager::highlightedSetting() const { return m_highlightedSetting; }
void SettingsManager::setHighlightedSetting(const QString &settingId)
{
    if (m_highlightedSetting != settingId) {
        m_highlightedSetting = settingId;
        Q_EMIT highlightedSettingChanged();
    }
}

QString SettingsManager::searchQuery() const { return m_searchQuery; }
void SettingsManager::setSearchQuery(const QString &query)
{
    if (m_searchQuery != query) {
        m_searchQuery = query;
        performSearch(query);
        Q_EMIT searchQueryChanged();
    }
}

QVariantList SettingsManager::searchResults() const { return m_searchResults; }

QVariantList SettingsManager::pages() const
{
    QVariantList list;
    auto addPage = [&](const QString &id, const QString &title, const QString &section, const QString &icon, const QString &kcm = QString()) {
        QVariantMap p;
        p["id"] = id;
        p["title"] = title;
        p["section"] = section;
        p["icon"] = icon;
        p["kcm"] = kcm;
        list.append(p);
    };

    addPage("about", "General", "System", "help-about");
    addPage("updates", "Updates", "System", "system-software-update");
    addPage("startup-disk", "Startup Disk", "System", "drive-harddisk");
    addPage("windows", "Windows Apps", "System", "application-x-ms-dos-executable");
    addPage("appearance", "Appearance", "Personalization", "preferences-desktop-theme");
    addPage("default-apps", "Default Apps", "Personalization", "preferences-desktop-default-applications");
    addPage("shortcuts", "Shortcuts", "Personalization", "preferences-desktop-keyboard");
    addPage("dock", "Desktop & Dock", "Personalization", "preferences-desktop");
    addPage("displays", "Displays", "Hardware", "video-display");
    addPage("sound", "Sound", "Hardware", "audio-volume-high");
    addPage("network", "Network", "Connectivity", "network-wireless");
    addPage("bluetooth", "Bluetooth", "Connectivity", "bluetooth");
    addPage("printers", "Printers", "More", "printer", "kcm_printer_manager");
    addPage("users", "Users & Password", "More", "preferences-desktop-user", "kcm_users");
    addPage("datetime", "Date & Time", "More", "preferences-system-time", "kcm_clock");
    addPage("language", "Language & Keyboard", "More", "preferences-desktop-locale", "kcm_regionandlang");

    return list;
}

void SettingsManager::navigateTo(const QString &page, const QString &settingId)
{
    setActivePage(page);
    setHighlightedSetting(settingId);
}

void SettingsManager::openSystemModule(const QString &kcmId, const QString &title)
{
    if (kcmId.isEmpty()) return;
    const QString kcmShell = QStandardPaths::findExecutable(QStringLiteral("kcmshell6"));
    if (!kcmShell.isEmpty()) {
        QProcess::startDetached(kcmShell, {kcmId});
        return;
    }
    const QString sysSet = QStandardPaths::findExecutable(QStringLiteral("systemsettings"));
    if (!sysSet.isEmpty()) {
        QProcess::startDetached(sysSet, {kcmId});
        return;
    }
    const QString kdialog = QStandardPaths::findExecutable(QStringLiteral("kdialog"));
    if (!kdialog.isEmpty()) {
        QProcess::startDetached(kdialog, {QStringLiteral("--msgbox"),
            QStringLiteral("%1 settings aren't available on this computer yet.").arg(title),
            QStringLiteral("--title"), title});
    }
}

void SettingsManager::handleUrl(const QString &url)
{
    // Parses settings://<page>?setting=<id> or settings://<page>
    QString clean = url.trimmed();
    if (clean.startsWith("settings://")) {
        clean = clean.mid(11);
    } else if (clean.startsWith("settings:")) {
        clean = clean.mid(9);
    }

    QUrl parsed("settings://" + clean);
    QString page = parsed.host().isEmpty() ? parsed.path() : parsed.host();
    if (page.startsWith("/")) page = page.mid(1);

    QUrlQuery query(parsed);
    QString settingId = query.queryItemValue("setting");

    if (page == "search") {
        QString q = query.queryItemValue("q");
        if (q.isEmpty()) q = query.queryItemValue("query");
        if (!q.isEmpty()) {
            setSearchQuery(q);
            return;
        }
    }

    if (page.isEmpty() && !settingId.isEmpty()) {
        // Infer page from settingId
        if (settingId.startsWith("appearance.")) page = "appearance";
        else if (settingId.startsWith("dock.") || settingId.startsWith("desktop.")) page = "dock";
        else if (settingId.startsWith("displays.")) page = "displays";
        else if (settingId.startsWith("sound.")) page = "sound";
        else if (settingId.startsWith("network.")) page = "network";
        else if (settingId.startsWith("bluetooth.")) page = "bluetooth";
        else if (settingId.startsWith("startup-disk.")) page = "startup-disk";
        else if (settingId.startsWith("default-apps.")) page = "default-apps";
        else if (settingId.startsWith("shortcuts.")) page = "shortcuts";
        else if (settingId.startsWith("accessibility.")) page = "appearance";
        else page = "about";
    }

    if (page.isEmpty()) page = "about";
    navigateTo(page, settingId);
}

void SettingsManager::resetSetting(const QString &key)
{
    if (key == "dock.size") setDockSize(68);
    else if (key == "dock.magnification") setDockMagnification(true);
    else if (key == "dock.magnificationScale") setDockMagnificationScale(1.35);
    else if (key == "displays.scale") setDisplayScale(1.0);
    else if (key == "sound.volume") setSoundVolume(75);
    else if (key == "sound.muted") setSoundMuted(false);
    else if (key == "appearance.mode") setAppearanceMode("dark");
    else if (key == "accessibility.reducedMotion") setReducedMotion(false);
}

void SettingsManager::loadShortcuts()
{
    QString path = settingsFilePath();
    QSettings s(path, QSettings::IniFormat);
    s.beginGroup("Shortcuts");
    const QStringList keys = s.allKeys();
    for (const QString &k : keys) {
        m_customShortcuts[k] = s.value(k).toString();
    }
    s.endGroup();
}

QVariantList SettingsManager::shortcuts() const
{
    QVariantList list;
    struct DefShortcut {
        const char *id;
        const char *title;
        const char *def;
        const char *category;
    };
    static const DefShortcut defs[] = {
        {"spotlight", "Spotlight Search", "Alt+Space", "System"},
        {"terminal", "Conjunction Terminal", "Ctrl+Alt+T", "Applications"},
        {"files", "Files", "Super+E", "Applications"},
        {"overview", "Mission Control / Overview", "Ctrl+Up", "Window Management"},
        {"notifications", "Notification Center", "Ctrl+Alt+N", "System"},
        {"lock", "Lock Screen", "Super+L", "System"}
    };

    for (const auto &d : defs) {
        QVariantMap m;
        m["id"] = QString::fromUtf8(d.id);
        m["title"] = QString::fromUtf8(d.title);
        m["defaultShortcut"] = QString::fromUtf8(d.def);
        m["category"] = QString::fromUtf8(d.category);
        m["shortcut"] = m_customShortcuts.value(m["id"].toString(), m["defaultShortcut"].toString());
        list.append(m);
    }
    return list;
}

bool SettingsManager::updateShortcut(const QString &id, const QString &keySequence)
{
    m_customShortcuts[id] = keySequence;
    QString path = settingsFilePath();
    QSettings s(path, QSettings::IniFormat);
    s.setValue("Shortcuts/" + id, keySequence);
    s.sync();
    Q_EMIT shortcutsChanged();
    return true;
}

void SettingsManager::resetShortcuts()
{
    m_customShortcuts.clear();
    QString path = settingsFilePath();
    QSettings s(path, QSettings::IniFormat);
    s.remove("Shortcuts");
    s.sync();
    Q_EMIT shortcutsChanged();
}

struct MimeCategoryDef {
    const char *id;
    const char *title;
    const char *mime;
    const char *fallbackDesktop;
    const char *icon;
};

static const MimeCategoryDef kMimeCategories[] = {
    {"browser", "Web Browser", "x-scheme-handler/http", "org.mozilla.firefox.desktop", "internet-web-browser"},
    {"email", "Email Client", "x-scheme-handler/mailto", "org.kde.kmail2.desktop", "mail-message"},
    {"files", "File Manager", "inode/directory", "conjunction-files.desktop", "system-file-manager"},
    {"terminal", "Terminal Emulator", "x-scheme-handler/terminal", "conjunction-terminal.desktop", "utilities-terminal"},
    {"editor", "Text Editor", "text/plain", "org.kde.kwrite.desktop", "accessories-text-editor"},
    {"image", "Image Viewer", "image/png", "org.kde.gwenview.desktop", "image-x-generic"},
    {"pdf", "PDF Document Viewer", "application/pdf", "org.kde.okular.desktop", "application-pdf"}
};

static QVariantMap getAppInfo(const QString &desktopId)
{
    QVariantMap info;
    info["desktopId"] = desktopId;
    info["name"] = desktopId;
    info["icon"] = "application-x-executable";

    QStringList searchDirs = {
        QDir::homePath() + "/.local/share/applications",
        "/usr/local/share/applications",
        "/usr/share/applications"
    };

    for (const QString &dir : searchDirs) {
        QString desktopPath = dir + "/" + desktopId;
        if (QFile::exists(desktopPath)) {
            QSettings s(desktopPath, QSettings::IniFormat);
            s.beginGroup("Desktop Entry");
            QString name = s.value("Name").toString();
            QString icon = s.value("Icon").toString();
            if (!name.isEmpty()) info["name"] = name;
            if (!icon.isEmpty()) info["icon"] = icon;
            return info;
        }
    }
    return info;
}

QString SettingsManager::resolveDefaultHandler(const QString &mimeType) const
{
    QString userMime = QDir::homePath() + "/.config/mimeapps.list";
    if (QFile::exists(userMime)) {
        QSettings s(userMime, QSettings::IniFormat);
        s.beginGroup("Default Applications");
        QString val = s.value(mimeType).toString();
        if (!val.isEmpty()) {
            if (val.contains(';')) val = val.split(';', Qt::SkipEmptyParts).first();
            return val.trimmed();
        }
    }
    QString sysMime = "/usr/share/applications/mimeapps.list";
    if (QFile::exists(sysMime)) {
        QSettings s(sysMime, QSettings::IniFormat);
        s.beginGroup("Default Applications");
        QString val = s.value(mimeType).toString();
        if (!val.isEmpty()) {
            if (val.contains(';')) val = val.split(';', Qt::SkipEmptyParts).first();
            return val.trimmed();
        }
    }
    for (const auto &c : kMimeCategories) {
        if (QString::fromUtf8(c.mime) == mimeType) {
            return QString::fromUtf8(c.fallbackDesktop);
        }
    }
    return QString();
}

QVariantList SettingsManager::defaultAppCategories() const
{
    QVariantList list;
    for (const auto &c : kMimeCategories) {
        QVariantMap cat;
        QString mime = QString::fromUtf8(c.mime);
        QString currentDesktop = resolveDefaultHandler(mime);
        QVariantMap appInfo = getAppInfo(currentDesktop);

        cat["id"] = QString::fromUtf8(c.id);
        cat["title"] = QString::fromUtf8(c.title);
        cat["mime"] = mime;
        cat["currentDesktopId"] = currentDesktop;
        cat["currentName"] = appInfo["name"].toString();
        cat["icon"] = appInfo["icon"].toString().isEmpty() ? QString::fromUtf8(c.icon) : appInfo["icon"].toString();
        list.append(cat);
    }
    return list;
}

QVariantList SettingsManager::getAvailableHandlers(const QString &mimeType) const
{
    QVariantList list;
    QSet<QString> seen;
    QStringList searchDirs = {
        QDir::homePath() + "/.local/share/applications",
        "/usr/share/applications"
    };

    for (const QString &dirPath : searchDirs) {
        QDir dir(dirPath);
        const QStringList entries = dir.entryList(QStringList() << "*.desktop", QDir::Files);
        for (const QString &entry : entries) {
            if (seen.contains(entry)) continue;
            QString fullPath = dir.filePath(entry);
            QSettings s(fullPath, QSettings::IniFormat);
            s.beginGroup("Desktop Entry");
            if (s.value("NoDisplay", false).toBool()) continue;

            QString mimes = s.value("MimeType").toString();
            QString cats = s.value("Categories").toString();
            QString name = s.value("Name").toString();
            QString icon = s.value("Icon").toString();

            bool matches = false;
            if (mimes.contains(mimeType)) matches = true;
            else if (mimeType.contains("http") && (cats.contains("WebBrowser") || entry.contains("firefox") || entry.contains("chromium") || entry.contains("browser"))) matches = true;
            else if (mimeType.contains("terminal") && (cats.contains("TerminalEmulator") || entry.contains("terminal") || entry.contains("konsole"))) matches = true;
            else if (mimeType == "inode/directory" && (cats.contains("FileManager") || entry.contains("file") || entry.contains("dolphin"))) matches = true;
            else if (mimeType == "text/plain" && (cats.contains("TextEditor") || entry.contains("kate") || entry.contains("kwrite") || entry.contains("text"))) matches = true;

            if (matches) {
                seen.insert(entry);
                QVariantMap item;
                item["desktopId"] = entry;
                item["name"] = name.isEmpty() ? entry : name;
                item["icon"] = icon.isEmpty() ? "application-x-executable" : icon;
                list.append(item);
            }
        }
    }

    QString current = resolveDefaultHandler(mimeType);
    if (!current.isEmpty() && !seen.contains(current)) {
        QVariantMap curInfo = getAppInfo(current);
        list.prepend(curInfo);
    }
    return list;
}

bool SettingsManager::setDefaultHandler(const QString &mimeType, const QString &desktopId)
{
    QString configDir = QDir::homePath() + "/.config";
    QDir().mkpath(configDir);
    QString mimeFile = configDir + "/mimeapps.list";

    QSettings s(mimeFile, QSettings::IniFormat);
    s.beginGroup("Default Applications");
    s.setValue(mimeType, desktopId);
    if (mimeType == "x-scheme-handler/http") {
        s.setValue("x-scheme-handler/https", desktopId);
    } else if (mimeType == "image/png") {
        s.setValue("image/jpeg", desktopId);
        s.setValue("image/webp", desktopId);
    }
    s.endGroup();
    s.sync();

    QProcess::startDetached("conj-open", QStringList() << "--set-default" << mimeType << desktopId);
    if (mimeType == "x-scheme-handler/http") {
        QProcess::startDetached("conj-open", QStringList() << "--set-default" << "x-scheme-handler/https" << desktopId);
    }

    Q_EMIT defaultAppsChanged();
    return true;
}

void SettingsManager::performSearch(const QString &query)
{
    QString q = query.trimmed().toLower();
    QVariantList results;

    if (q.isEmpty()) {
        m_searchResults = results;
        Q_EMIT searchResultsChanged();
        return;
    }

    struct SettingSearchItem {
        const char *id;
        const char *page;
        const char *section;
        const char *title;
        const char *desc;
        const char *icon;
        const char *kw;
    };

    static const SettingSearchItem catalog[] = {
        {"appearance.mode", "appearance", "Theme", "Appearance Mode", "Switch between Light and Dark desktop themes", "preferences-desktop-theme", "dark light theme mode night color"},
        {"appearance.accent", "appearance", "Theme", "Accent Color", "System highlight and focus tint color", "preferences-desktop-theme", "accent tint highlight color blue"},
        {"dock.magnification", "dock", "Dock", "Dock Magnification", "Magnify Dock icons on pointer hover", "preferences-desktop", "dock magnification zoom hover scale"},
        {"dock.size", "dock", "Dock", "Dock Size", "Base height and icon scale of the desktop Dock", "preferences-desktop", "dock size icons height bar"},
        {"dock.magnificationScale", "dock", "Dock", "Magnification Scale", "Maximum scale multiplier for hovered Dock icons", "preferences-desktop", "dock zoom scale max magnification"},
        {"dock.displayPolicy", "dock", "Dock", "Dock Display Placement", "Which connected displays show the Dock", "preferences-desktop", "dock display monitor placement"},
        {"displays.scale", "displays", "Scale & Resolution", "Display Scale", "User interface scaling factor for displays", "video-display", "screen scale monitor resolution hidpi zoom"},
        {"sound.volume", "sound", "Output", "Output Volume", "Main speaker and headphone output volume", "audio-volume-high", "sound volume speaker audio loudness"},
        {"sound.muted", "sound", "Output", "Mute Sound", "Mute all audio output", "audio-volume-muted", "mute sound silence audio"},
        {"network.wifi.enabled", "network", "Wi-Fi", "Wi-Fi", "Enable or disable wireless networking", "network-wireless", "wifi wireless network internet ssid hotspot"},
        {"bluetooth.enabled", "bluetooth", "Bluetooth Adapter", "Bluetooth", "Enable or disable Bluetooth wireless adapter", "bluetooth", "bluetooth wireless pair devices mouse keyboard"},
        {"desktop.wallpaper", "dock", "Wallpaper", "Desktop Background", "Wallpaper image and desktop style", "preferences-desktop-wallpaper", "wallpaper background desktop picture"},
        {"accessibility.reducedMotion", "appearance", "Accessibility", "Reduced Motion", "Crossfade windows instead of spring & Genie transitions", "preferences-desktop-theme", "motion animation reduce transition accessibility"},
        {"accessibility.reduceTransparency", "appearance", "Accessibility", "Reduce Transparency", "Use opaque backgrounds instead of blurred glass", "preferences-desktop-theme", "transparency glass opaque reduce accessibility"},
        {"performance.liteMode", "appearance", "Performance", "Lite Mode", "Uses less memory and graphics power on older PCs", "preferences-desktop-theme", "lite slow old pc memory ram performance speed faster glass"},
        {"accessibility.increaseContrast", "appearance", "Accessibility", "Increase Contrast", "Boost separator and hairline stroke contrast", "preferences-desktop-theme", "contrast hairline borders accessibility"},
        {"dock.minimizeEffect", "dock", "Dock", "Minimize Effect", "Choose Genie or Scale window minimize effect", "preferences-desktop", "genie scale minimize dock animation"},
        {"hotCorners.bottomRight", "dock", "Dock", "Hot Corners", "Configure screen corner triggers such as Quick Note", "preferences-desktop", "hot corner quick note overview trigger"},
        {"default-apps.browser", "default-apps", "Default Applications", "Default Web Browser", "Default application for web links and internet addresses", "preferences-desktop-default-applications", "browser web internet default url http https"},
        {"default-apps.files", "default-apps", "Default Applications", "Default File Manager", "Default application for opening folders and directories", "preferences-desktop-default-applications", "files folder file manager explorer default directory"},
        {"default-apps.terminal", "default-apps", "Default Applications", "Default Terminal", "Default terminal emulator for command-line tools", "preferences-desktop-default-applications", "terminal console shell cli default emulator"},
        {"shortcuts.spotlight", "shortcuts", "Shortcuts", "Spotlight Search Shortcut", "Global keyboard shortcut to toggle Spotlight launcher", "preferences-desktop-keyboard", "shortcut key spotlight search launcher hotkey"},
        {"shortcuts.notifications", "shortcuts", "Shortcuts", "Notification Center Shortcut", "Global keyboard shortcut to toggle Notification Center", "preferences-desktop-keyboard", "shortcut key notification center drawer hotkey"},
        {"shortcuts.lock", "shortcuts", "Shortcuts", "Lock Screen Shortcut", "Global keyboard shortcut to lock the screen", "preferences-desktop-keyboard", "shortcut key lock screen lockscreen hotkey"},
        {"general.about", "about", "System", "About Conjunction", "OS version, processor, memory, and specs", "help-about", "about system cpu ram specs info version"},
        {"system.updates", "updates", "System", "Updates & Graphics Driver", "Check for system updates, roll back, or install graphics drivers", "system-software-update", "update upgrade restart rollback previous version nvidia gpu driver graphics"},
        {"startup-disk.default", "startup-disk", "System", "Startup Disk", "Choose whether Conjunction OS or Windows starts first, or restart into Windows", "drive-harddisk", "startup disk boot order dual boot bootnext efi windows restart default os"},
        {"windows.apps", "windows", "System", "Windows Apps", "Run Windows installers and adjust compatibility settings", "application-x-ms-dos-executable", "windows exe msi wine proton apps"}
    };

    for (const auto &item : catalog) {
        QString titleStr = QString::fromUtf8(item.title);
        QString descStr = QString::fromUtf8(item.desc);
        QString kwStr = QString::fromUtf8(item.kw);
        QString pageStr = QString::fromUtf8(item.page);

        if (titleStr.toLower().contains(q) || kwStr.contains(q) || descStr.toLower().contains(q) || pageStr.contains(q)) {
            QVariantMap hit;
            hit["id"] = QString::fromUtf8(item.id);
            hit["page"] = pageStr;
            hit["section"] = QString::fromUtf8(item.section);
            hit["title"] = titleStr;
            hit["description"] = descStr;
            hit["icon"] = QString::fromUtf8(item.icon);
            results.append(hit);
        }
    }

    m_searchResults = results;
    Q_EMIT searchResultsChanged();
}
