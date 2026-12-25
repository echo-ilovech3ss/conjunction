#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QTimer>
#include <QDateTime>
#include <QDBusVariant>
#include <QFileSystemWatcher>
#include <QHash>
#include <QMap>
#include <QRectF>
#include <memory>
#include "window_manager.h"
#include "menu_registrar.h"

class QWindow;
struct ShellGlassFrame;

struct RegisteredAppInfo {
    QString id;
    QString name;
    QString icon;
    QString executablePath;
    QString packageName;
    QString flatpakId;
    QString wmClass;
    QString category = "Utilities";
    QString bundlePath;
    bool isBundle = false;
    bool isWindows = false;
};

struct ShellGlassRect {
    double x = 0;
    double y = 0;
    double w = 0;
    double h = 0;
    double radius = 16;
    double opacity = 1;
    bool isClear = false;
    int cornerMode = 0;
    QString tint;
};

class ShellState : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.conjunction.Settings")

    Q_PROPERTY(QString activeAppName READ activeAppName NOTIFY activeAppChanged)
    Q_PROPERTY(QString activeAppId READ activeAppId NOTIFY activeAppChanged)
    Q_PROPERTY(QString activeWindowId READ activeWindowId NOTIFY activeAppChanged)
    Q_PROPERTY(bool isFullscreen READ isFullscreen NOTIFY fullscreenChanged)
    Q_PROPERTY(QVariantList globalMenus READ globalMenus NOTIFY globalMenusChanged)
    Q_PROPERTY(QVariantList dockItems READ dockItems NOTIFY dockItemsChanged)
    Q_PROPERTY(QVariantList minimizedWindows READ minimizedWindows NOTIFY dockItemsChanged)
    Q_PROPERTY(QVariantList mountedVolumes READ mountedVolumes NOTIFY mountedVolumesChanged)
    Q_PROPERTY(QVariantList appCatalog READ appCatalog NOTIFY appCatalogChanged)
    Q_PROPERTY(QString systemTime READ systemTime NOTIFY systemTimeChanged)
    Q_PROPERTY(bool isDark READ isDark WRITE setIsDark NOTIFY themeChanged)
    Q_PROPERTY(QString accentColor READ accentColor WRITE setAccentColor NOTIFY accentColorChanged)
    Q_PROPERTY(QString desktopWallpaper READ desktopWallpaper WRITE setDesktopWallpaper NOTIFY desktopWallpaperChanged)
    Q_PROPERTY(bool notchBar READ notchBar WRITE setNotchBar NOTIFY notchBarChanged)
    Q_PROPERTY(QVariantList otherSystems READ otherSystems NOTIFY otherSystemsChanged)
    Q_PROPERTY(bool windowsDualBootAvailable READ windowsDualBootAvailable NOTIFY windowsDualBootChanged)
    Q_PROPERTY(bool trashFull READ trashFull NOTIFY trashFullChanged)

    // Search / Quick Search + Quick Look
    Q_PROPERTY(bool spotlightVisible READ spotlightVisible WRITE setSpotlightVisible NOTIFY spotlightVisibleChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchResultsChanged)
    Q_PROPERTY(bool quickLookVisible READ quickLookVisible WRITE setQuickLookVisible NOTIFY quickLookChanged)
    Q_PROPERTY(QString quickLookTitle READ quickLookTitle NOTIFY quickLookChanged)
    Q_PROPERTY(QString quickLookSubtitle READ quickLookSubtitle NOTIFY quickLookChanged)
    Q_PROPERTY(QString quickLookBody READ quickLookBody NOTIFY quickLookChanged)
    Q_PROPERTY(QString quickLookIcon READ quickLookIcon NOTIFY quickLookChanged)

    // Overlays (App Launcher, App Switcher HUD, Quick Note, Force Quit, About App)
    Q_PROPERTY(bool appLauncherVisible READ appLauncherVisible WRITE setAppLauncherVisible NOTIFY appLauncherVisibleChanged)
    Q_PROPERTY(bool quickNoteVisible READ quickNoteVisible WRITE setQuickNoteVisible NOTIFY quickNoteVisibleChanged)
    Q_PROPERTY(QString quickNoteText READ quickNoteText WRITE setQuickNoteText NOTIFY quickNoteTextChanged)
    Q_PROPERTY(bool appSwitcherVisible READ appSwitcherVisible WRITE setAppSwitcherVisible NOTIFY appSwitcherChanged)
    Q_PROPERTY(int appSwitcherIndex READ appSwitcherIndex WRITE setAppSwitcherIndex NOTIFY appSwitcherChanged)
    Q_PROPERTY(bool forceQuitVisible READ forceQuitVisible WRITE setForceQuitVisible NOTIFY forceQuitChanged)
    Q_PROPERTY(QVariantList runningProcesses READ runningProcesses NOTIFY forceQuitChanged)
    Q_PROPERTY(bool aboutAppVisible READ aboutAppVisible WRITE setAboutAppVisible NOTIFY aboutAppChanged)
    Q_PROPERTY(QVariantMap aboutAppInfo READ aboutAppInfo NOTIFY aboutAppChanged)

    // Control Center & Hardware Status
    Q_PROPERTY(bool controlCenterVisible READ controlCenterVisible WRITE setControlCenterVisible NOTIFY controlCenterVisibleChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY volumeChanged)
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY brightnessChanged)
    Q_PROPERTY(bool brightnessAvailable READ brightnessAvailable NOTIFY brightnessChanged)
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled WRITE setWifiEnabled NOTIFY wifiChanged)
    Q_PROPERTY(bool wifiAvailable READ wifiAvailable NOTIFY wifiChanged)
    Q_PROPERTY(QString wifiSsid READ wifiSsid NOTIFY wifiChanged)
    Q_PROPERTY(QString networkType READ networkType NOTIFY wifiChanged)
    Q_PROPERTY(QString networkLabel READ networkLabel NOTIFY wifiChanged)
    Q_PROPERTY(bool bluetoothEnabled READ bluetoothEnabled WRITE setBluetoothEnabled NOTIFY bluetoothChanged)
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY bluetoothChanged)
    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY batteryChanged)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY batteryChanged)
    Q_PROPERTY(bool batteryCharging READ batteryCharging NOTIFY batteryChanged)
    Q_PROPERTY(bool mediaAvailable READ mediaAvailable NOTIFY mediaChanged)
    Q_PROPERTY(bool mediaPlaying READ mediaPlaying NOTIFY mediaChanged)
    Q_PROPERTY(QString mediaTitle READ mediaTitle NOTIFY mediaChanged)
    Q_PROPERTY(QString mediaArtist READ mediaArtist NOTIFY mediaChanged)
    Q_PROPERTY(bool doNotDisturb READ doNotDisturb WRITE setDoNotDisturb NOTIFY doNotDisturbChanged)
    Q_PROPERTY(bool nearbyShareEnabled READ nearbyShareEnabled WRITE setNearbyShareEnabled NOTIFY nearbyShareChanged)
    Q_PROPERTY(bool stageManagerEnabled READ stageManagerEnabled WRITE setStageManagerEnabled NOTIFY stageManagerChanged)
    Q_PROPERTY(bool nightShiftEnabled READ nightShiftEnabled WRITE setNightShiftEnabled NOTIFY nightShiftChanged)

    // Dock & Window Behavior
    Q_PROPERTY(bool dockMagnification READ dockMagnification WRITE setDockMagnification NOTIFY dockMagnificationChanged)
    Q_PROPERTY(qreal dockScaleMax READ dockScaleMax WRITE setDockScaleMax NOTIFY dockScaleMaxChanged)
    Q_PROPERTY(int dockTileSize READ dockTileSize WRITE setDockTileSize NOTIFY dockTileSizeChanged)
    Q_PROPERTY(bool dockAutoHide READ dockAutoHide WRITE setDockAutoHide NOTIFY dockAutoHideChanged)
    Q_PROPERTY(QString minimizeEffect READ minimizeEffect WRITE setMinimizeEffect NOTIFY minimizeEffectChanged)
    Q_PROPERTY(bool isDraggingDockItem READ isDraggingDockItem NOTIFY draggingDockItemChanged)
    Q_PROPERTY(QString draggingItemType READ draggingItemType NOTIFY draggingDockItemChanged)
    Q_PROPERTY(QString draggingItemId READ draggingItemId NOTIFY draggingDockItemChanged)

    Q_PROPERTY(bool overviewActive READ overviewActive WRITE setOverviewActive NOTIFY overviewActiveChanged)

    // Notifications & Accessibility
    Q_PROPERTY(bool notificationCenterVisible READ notificationCenterVisible WRITE setNotificationCenterVisible NOTIFY notificationCenterVisibleChanged)
    Q_PROPERTY(QVariantList activeBanners READ activeBanners NOTIFY activeBannersChanged)
    Q_PROPERTY(QVariantList notificationHistory READ notificationHistory NOTIFY notificationHistoryChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(bool reduceTransparency READ reduceTransparency WRITE setReduceTransparency NOTIFY reduceTransparencyChanged)
    Q_PROPERTY(bool increaseContrast READ increaseContrast WRITE setIncreaseContrast NOTIFY increaseContrastChanged)
    Q_PROPERTY(bool liteMode READ liteMode WRITE setLiteMode NOTIFY liteModeChanged)
    Q_PROPERTY(bool layerShellMode READ layerShellMode WRITE setLayerShellMode NOTIFY layerShellModeChanged)

public:
    explicit ShellState(WindowManager *winMgr, MenuRegistrar *menuReg, QObject *parent = nullptr);
    ~ShellState() override;

    QString activeAppName() const;
    QString activeAppId() const;
    QString activeWindowId() const;
    bool isFullscreen() const;
    QVariantList globalMenus() const;
    QVariantList dockItems() const;
    QVariantList minimizedWindows() const;
    QVariantList mountedVolumes() const;
    QVariantList appCatalog() const;
    QString systemTime() const;
    bool isDark() const;
    void setIsDark(bool dark);
    QString accentColor() const;
    void setAccentColor(const QString &accent);
    QString desktopWallpaper() const;
    void setDesktopWallpaper(const QString &wallpaper);
    bool notchBar() const;
    void setNotchBar(bool notch);
    QVariantList otherSystems() const;
    Q_INVOKABLE void restartInto(const QString &entry);
    bool windowsDualBootAvailable() const;
    Q_INVOKABLE void restartIntoWindows();
    bool trashFull() const;

    bool spotlightVisible() const;
    void setSpotlightVisible(bool visible);
    QString searchQuery() const;
    void setSearchQuery(const QString &query);
    QVariantList searchResults() const;

    bool quickLookVisible() const;
    void setQuickLookVisible(bool visible);
    QString quickLookTitle() const;
    QString quickLookSubtitle() const;
    QString quickLookBody() const;
    QString quickLookIcon() const;

    bool appLauncherVisible() const;
    void setAppLauncherVisible(bool visible);
    bool quickNoteVisible() const;
    void setQuickNoteVisible(bool visible);
    QString quickNoteText() const;
    void setQuickNoteText(const QString &text);
    bool appSwitcherVisible() const;
    void setAppSwitcherVisible(bool visible);
    int appSwitcherIndex() const;
    void setAppSwitcherIndex(int idx);
    bool forceQuitVisible() const;
    void setForceQuitVisible(bool visible);
    QVariantList runningProcesses() const;
    bool aboutAppVisible() const;
    void setAboutAppVisible(bool visible);
    QVariantMap aboutAppInfo() const;

    bool controlCenterVisible() const;
    void setControlCenterVisible(bool visible);
    int volume() const;
    void setVolume(int vol);
    bool muted() const;
    void setMuted(bool m);
    int brightness() const;
    void setBrightness(int bri);
    bool brightnessAvailable() const;
    bool wifiEnabled() const;
    void setWifiEnabled(bool enabled);
    bool wifiAvailable() const;
    QString wifiSsid() const;
    QString networkType() const;
    QString networkLabel() const;
    bool bluetoothEnabled() const;
    void setBluetoothEnabled(bool enabled);
    bool bluetoothAvailable() const;
    bool hasBattery() const;
    int batteryPercent() const;
    bool batteryCharging() const;
    bool mediaAvailable() const;
    bool mediaPlaying() const;
    QString mediaTitle() const;
    QString mediaArtist() const;
    bool doNotDisturb() const;
    void setDoNotDisturb(bool dnd);
    bool nearbyShareEnabled() const;
    void setNearbyShareEnabled(bool enabled);
    bool stageManagerEnabled() const;
    void setStageManagerEnabled(bool enabled);
    bool nightShiftEnabled() const;
    void setNightShiftEnabled(bool enabled);

    bool dockMagnification() const;
    void setDockMagnification(bool enabled);
    qreal dockScaleMax() const;
    void setDockScaleMax(qreal maxScale);
    int dockTileSize() const;
    void setDockTileSize(int size);
    bool dockAutoHide() const;
    void setDockAutoHide(bool autoHide);
    QString minimizeEffect() const;
    void setMinimizeEffect(const QString &effect);
    bool isDraggingDockItem() const;
    QString draggingItemType() const;
    QString draggingItemId() const;

    bool overviewActive() const;
    void setOverviewActive(bool active);

    bool notificationCenterVisible() const;
    void setNotificationCenterVisible(bool visible);
    QVariantList activeBanners() const;
    QVariantList notificationHistory() const;
    bool reducedMotion() const;
    void setReducedMotion(bool rm);
    bool reduceTransparency() const;
    void setReduceTransparency(bool rt);
    bool increaseContrast() const;
    bool liteMode() const;
    void setLiteMode(bool on);
    void setIncreaseContrast(bool ic);
    bool layerShellMode() const;
    void setLayerShellMode(bool enabled);

    bool initDBus();
    void loadSettings();
    void saveSetting(const QString &key, const QVariant &val);
    void loadDockConfig();
    void saveDockConfig();
    void reloadKnownApps();
    void watchAppFolders();
    void refreshMountedVolumes();
    void refreshTrashState();

public Q_SLOTS:
    // D-Bus Scriptable Settings & Shell Methods
    Q_SCRIPTABLE QDBusVariant GetSetting(const QString &key) const;
    Q_SCRIPTABLE bool SetSetting(const QString &key, const QDBusVariant &value);
    Q_SCRIPTABLE QVariantMap GetAllSettings() const;
    Q_SCRIPTABLE void OpenSetting(const QString &target);

    Q_INVOKABLE void launchApp(const QString &appId);
    Q_INVOKABLE void launchBundle(const QString &bundlePath);
    Q_INVOKABLE void focusApp(const QString &appId);
    Q_INVOKABLE void activateWindow(const QString &windowId);
    Q_INVOKABLE void minimizeWindow(const QString &windowId);
    Q_INVOKABLE void unminimizeWindow(const QString &windowId);
    Q_INVOKABLE void closeWindow(const QString &windowId);
    Q_SCRIPTABLE Q_INVOKABLE void closeActiveWindow();
    Q_INVOKABLE void triggerMenuAction(int actionId);
    Q_INVOKABLE void pinApp(const QString &appId);
    Q_INVOKABLE void unpinApp(const QString &appId);
    Q_INVOKABLE void moveDockItem(const QString &appId, int toPinnedIndex);
    Q_INVOKABLE QString appIconName(const QString &appId, const QString &icon) const;
    Q_INVOKABLE void quitApp(const QString &appId);
    Q_INVOKABLE void hideApp(const QString &appId);
    Q_INVOKABLE void ejectVolume(const QString &mountPoint);
    Q_INVOKABLE void openPath(const QString &path);
    Q_INVOKABLE void openTrash();
    Q_INVOKABLE void emptyTrash();
    Q_INVOKABLE void toggleTheme();
    Q_SCRIPTABLE Q_INVOKABLE void requestSystemAction(const QString &action);
    Q_INVOKABLE void setDraggingDockItem(bool dragging, const QString &type = QString(), const QString &id = QString());
    Q_INVOKABLE void bindLayerShell(QObject *windowObj, const QString &role, int exclusiveZone = 0);
    Q_INVOKABLE void setLayerKeyboardExclusive(QObject *windowObj, bool exclusive, bool interactive = true);
    Q_INVOKABLE void setLayerInputRects(QObject *windowObj, const QVariantList &rects);

    // Compositor Liquid Glass & Motion bridge helpers
    Q_INVOKABLE void registerGlassRegion(const QString &windowTag, const QString &regionId,
                                         double x, double y, double w, double h,
                                         double radius, bool isClear, int cornerMode = 0,
                                         const QString &tint = QString(), double opacity = 1.0);
    Q_INVOKABLE void unregisterGlassRegion(const QString &windowTag, const QString &regionId);
    Q_INVOKABLE void clearGlassRegions(const QString &windowTag);
    Q_INVOKABLE void reportWindowDockRect(const QString &windowId, double x, double y, double w, double h);

    // Search & Quick Look
    Q_SCRIPTABLE Q_INVOKABLE void toggleSpotlight();
    Q_INVOKABLE void activateSearchResult(int index);
    Q_INVOKABLE void openQuickLook(int index);
    Q_INVOKABLE void closeQuickLook();

    // App Launcher, Quick Note, App Switcher, Force Quit, Screenshots
    Q_SCRIPTABLE Q_INVOKABLE void toggleAppLauncher();
    Q_SCRIPTABLE Q_INVOKABLE void toggleQuickNote();
    Q_SCRIPTABLE Q_INVOKABLE void triggerQuickNote();
    Q_SCRIPTABLE Q_INVOKABLE void showAppSwitcher(bool reverse = false);
    Q_INVOKABLE void commitAppSwitcher();
    Q_INVOKABLE void dismissAppSwitcher();
    Q_SCRIPTABLE Q_INVOKABLE void toggleForceQuit();
    Q_INVOKABLE void forceQuitApp(int pid);
    Q_SCRIPTABLE Q_INVOKABLE void captureScreenshot(const QString &mode = QStringLiteral("fullscreen"));

    // Control Center & Media
    Q_SCRIPTABLE Q_INVOKABLE void toggleControlCenter();
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void adjustVolume(int delta);
    Q_INVOKABLE void toggleWifi();
    Q_INVOKABLE void toggleBluetooth();
    Q_INVOKABLE void toggleDoNotDisturb();
    Q_INVOKABLE void toggleNearbyShare();
    Q_INVOKABLE void toggleStageManager();
    Q_INVOKABLE void toggleNightShift();
    Q_INVOKABLE void mediaPlayPause();
    Q_INVOKABLE void mediaNext();
    Q_INVOKABLE void mediaPrevious();
    Q_INVOKABLE void refreshHardwareState();

    // App Menu standard actions
    Q_INVOKABLE void aboutCurrentApp();
    Q_SCRIPTABLE Q_INVOKABLE void hideCurrentApp();
    Q_INVOKABLE void hideOthers();
    Q_INVOKABLE void showAll();
    Q_SCRIPTABLE Q_INVOKABLE void quitCurrentApp();

    // Mission Control / Overview
    Q_SCRIPTABLE Q_INVOKABLE void toggleOverview();

    // Notifications
    Q_SCRIPTABLE Q_INVOKABLE void toggleNotificationCenter();
    Q_INVOKABLE void dismissNotification(uint id);
    Q_INVOKABLE void invokeNotificationAction(uint id, const QString &actionKey);
    Q_INVOKABLE void clearNotificationHistory();

    // Power & Session Management
    Q_SCRIPTABLE Q_INVOKABLE void lockScreen();
    Q_SCRIPTABLE Q_INVOKABLE void suspendSession();
    Q_SCRIPTABLE Q_INVOKABLE void restartSystem();
    Q_SCRIPTABLE Q_INVOKABLE void shutdownSystem();
    Q_SCRIPTABLE Q_INVOKABLE void logoutSession();
    Q_INVOKABLE QVariantList checkInhibitors() const;
    Q_INVOKABLE bool canSuspend() const;
    Q_INVOKABLE bool canReboot() const;
    Q_INVOKABLE bool canPowerOff() const;

    // Testing helpers
    Q_INVOKABLE void simulateWindow(const QString &winId, const QString &title, const QString &appId, bool active);
    Q_INVOKABLE void simulateMinimizedWindow(const QString &winId, const QString &title, const QString &appId);
    Q_INVOKABLE void simulateMountedVolume(const QString &name, const QString &mountPoint);
    Q_INVOKABLE void simulateGlobalMenu(const QVariantList &menus);
    Q_INVOKABLE void simulateNotification(uint id, const QString &appName, const QString &summary, const QString &body);

Q_SIGNALS:
    void SettingChanged(const QString &key, const QDBusVariant &value);

    void activeAppChanged();
    void fullscreenChanged();
    void globalMenusChanged();
    void dockItemsChanged();
    void mountedVolumesChanged();
    void appCatalogChanged();
    void systemTimeChanged();
    void themeChanged();
    void accentColorChanged();
    void desktopWallpaperChanged();
    void notchBarChanged();
    void otherSystemsChanged();
    void windowsDualBootChanged();
    void trashFullChanged();
    void systemActionTriggered(const QString &action);

    void spotlightVisibleChanged();
    void searchQueryChanged();
    void searchResultsChanged();
    void quickLookChanged();

    void appLauncherVisibleChanged();
    void quickNoteVisibleChanged();
    void quickNoteTextChanged();
    void appSwitcherChanged();
    void forceQuitChanged();
    void aboutAppChanged();

    void controlCenterVisibleChanged();
    void volumeChanged();
    void brightnessChanged();
    void wifiChanged();
    void bluetoothChanged();
    void batteryChanged();
    void mediaChanged();
    void doNotDisturbChanged();
    void nearbyShareChanged();
    void stageManagerChanged();
    void nightShiftChanged();

    void dockMagnificationChanged();
    void dockScaleMaxChanged();
    void dockTileSizeChanged();
    void dockAutoHideChanged();
    void minimizeEffectChanged();
    void draggingDockItemChanged();
    void overviewActiveChanged();

    void notificationCenterVisibleChanged();
    void activeBannersChanged();
    void notificationHistoryChanged();
    void reducedMotionChanged();
    void reduceTransparencyChanged();
    void increaseContrastChanged();
    void liteModeChanged();
    void layerShellModeChanged();

private Q_SLOTS:
    void onWindowListChanged();
    void onActiveWindowChanged(const QString &winId);
    void onMenuUpdated(uint windowId);
    void onTimeTick();
    void onHardwareEvent();
    void onPrepareForSleep(bool goingToSleep);
    void onDBusNameOwnerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);
    void onMprisPropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &invalidated);

    void onNotificationUpdated(uint id, const QString &json);
    void onNotificationRemoved(uint id);
    void onNotificationHistoryChanged();

private:
    std::shared_ptr<ShellGlassFrame> glassFrame(const QString &tag);
    void updateDockItems();
    void updateActiveApp();
    QString canonicalAppId(const QString &raw) const;
    RegisteredAppInfo resolveApp(const ShellWindowEntry &win);
    void initNotificationService();
    void fetchNotifications();
    void syncPortalAppearance();
    void syncWineThemeAsync();
    void loadQuickNote();
    void saveQuickNote();
    void probeOtherSystems();
    void probeWindowsDualBoot();
    void subscribeHardwareEvents();
    void watchTrashDirectory();
    void scheduleClockTick();
    void scheduleHardwareRefresh();
    void pollMprisMedia();
    void applyMediaState(const QString &service, const QVariantMap &properties);
    void pollBattery();
    void pollBacklight();

    WindowManager *m_winMgr;
    MenuRegistrar *m_menuReg;
    QTimer *m_clockTimer;
    QTimer *m_hwDebounceTimer = nullptr;
    QFileSystemWatcher *m_trashWatcher = nullptr;
    QFileSystemWatcher *m_appWatcher = nullptr;
    QTimer *m_appRescan = nullptr;
    bool m_hwEventsSubscribed = false;
    bool m_showClockSeconds = false;

    QHash<QString, std::shared_ptr<ShellGlassFrame>> m_glassFrames;
    QMap<QString, int> m_appCycleIndex;

    QStringList m_pinnedApps;
    QStringList m_recentApps;
    static constexpr int kMaxRecentApps = 3;
    QMap<QString, RegisteredAppInfo> m_knownApps;
    QHash<QString, QString> m_appAliases;

    QString m_activeAppName = "Files";
    QString m_activeAppId = "org.conjunction.files";
    QString m_activeWindowId;
    QString m_activeMenuService;
    QString m_activeMenuPath;
    bool m_isFullscreen = false;
    QVariantList m_globalMenus;
    QVariantList m_dockItems;
    QVariantList m_minimizedWindows;
    QVariantList m_mountedVolumes;
    QVariantList m_appCatalog;
    bool m_appScanPending = false;
    QString m_systemTime;
    bool m_isDark = true;
    QString m_accentColor = "blue";
    QString m_desktopWallpaper = "cosmic-dark";
    bool m_notchBar = false;
    QVariantList m_otherSystems;
    QString m_windowsBootEntry; // firmware entry conj-reboot-windows starts; empty = no Windows
    bool m_windowsBootMenuEnabled = true;
    bool m_trashFull = false;

    bool m_spotlightVisible = false;
    QString m_searchQuery;
    QVariantList m_searchResults;
    bool m_quickLookVisible = false;
    QString m_quickLookTitle;
    QString m_quickLookSubtitle;
    QString m_quickLookBody;
    QString m_quickLookIcon;

    bool m_appLauncherVisible = false;
    bool m_quickNoteVisible = false;
    QString m_quickNoteText;
    bool m_appSwitcherVisible = false;
    int m_appSwitcherIndex = 0;
    bool m_forceQuitVisible = false;
    QVariantList m_runningProcesses;
    bool m_aboutAppVisible = false;
    QVariantMap m_aboutAppInfo;

    bool m_controlCenterVisible = false;
    int m_volume = 75;
    bool m_muted = false;
    int m_brightness = 100;
    bool m_brightnessAvailable = false;
    QString m_backlightDir;
    bool m_wifiEnabled = true;
    bool m_wifiAvailable = false;
    QString m_wifiSsid;
    QString m_networkType = QStringLiteral("ethernet");
    QString m_networkLabel = QStringLiteral("Connected");
    bool m_bluetoothEnabled = false;
    bool m_bluetoothAvailable = false;
    bool m_hasBattery = false;
    int m_batteryPercent = 100;
    bool m_batteryCharging = false;
    bool m_mediaAvailable = false;
    bool m_mediaPlaying = false;
    QString m_mediaTitle;
    QString m_mediaArtist;
    QString m_mprisService;
    quint64 m_mediaPoll = 0;
    bool m_doNotDisturb = false;
    bool m_nearbyShareEnabled = true;
    bool m_stageManagerEnabled = false;
    bool m_nightShiftEnabled = false;

    bool m_dockMagnification = true;
    qreal m_dockScaleMax = 1.45;
    int m_dockTileSize = 54;
    bool m_dockAutoHide = false;
    QString m_minimizeEffect = "genie";
    bool m_isDraggingDockItem = false;
    QString m_draggingItemType;
    QString m_draggingItemId;

    bool m_overviewActive = false;

    bool m_notificationCenterVisible = false;
    quint64 m_historyRequest = 0;
    QVariantList m_activeBanners;
    QVariantList m_notificationHistory;
    bool m_reducedMotion = false;
    bool m_reduceTransparency = false;
    bool m_increaseContrast = false;
    bool m_liteMode = false;
    void applyLiteMode();
    bool m_layerShellMode = false;

    void performSearch(const QString &query);
};
