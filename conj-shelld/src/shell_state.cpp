#include "shell_state.h"
#include "../../conjunction-design/common/lite_mode.h"
#include <malloc.h>
#include <QSet>
#include <QStandardPaths>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QIcon>
#include <QFileInfo>
#include <QGuiApplication>
#include <QClipboard>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QLocale>
#include <QProcess>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QRegularExpression>
#include <QRegion>
#include <QStorageInfo>
#include <QTextStream>
#include <QWindow>
#include <QQuickWindow>
#include <QMutex>
#ifdef HAVE_WAYLAND_GLASS
#include "glass_client.h"
#endif
#include <QDebug>
#include <cmath>
#include <csignal>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif
#ifdef HAVE_LAYERSHELLQT
#include <LayerShellQt/Window>
#endif

#include <QSettings>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDBusArgument>

namespace {

// Safe recursive-descent arithmetic evaluator for Quick Search calculator (no shell/eval!)
class CalcParser {
public:
    explicit CalcParser(const QString &s) : m_s(s.trimmed()) {}
    bool eval(double &out) {
        skipWs();
        if (m_pos >= m_s.size()) return false;
        out = parseExpr();
        skipWs();
        return m_ok && m_hasOp && m_pos == m_s.size() && std::isfinite(out);
    }
private:
    void skipWs() { while (m_pos < m_s.size() && m_s[m_pos].isSpace()) ++m_pos; }
    double parseExpr() {
        double v = parseTerm();
        while (m_ok) {
            skipWs();
            if (m_pos < m_s.size() && (m_s[m_pos] == '+' || m_s[m_pos] == '-')) {
                QChar op = m_s[m_pos++];
                m_hasOp = true;
                double rhs = parseTerm();
                v = (op == '+') ? (v + rhs) : (v - rhs);
            } else break;
        }
        return v;
    }
    double parseTerm() {
        double v = parsePow();
        while (m_ok) {
            skipWs();
            if (m_pos < m_s.size() && (m_s[m_pos] == '*' || m_s[m_pos] == '/' || m_s[m_pos] == '%' || m_s[m_pos] == QChar(0x00D7) || m_s[m_pos] == QChar(0x00F7))) {
                QChar op = m_s[m_pos++];
                m_hasOp = true;
                double rhs = parsePow();
                if (op == '*' || op == QChar(0x00D7)) v *= rhs;
                else if (op == '/' || op == QChar(0x00F7)) { if (std::abs(rhs) < 1e-15) { m_ok = false; return 0; } v /= rhs; }
                else { if (std::abs(rhs) < 1e-15) { m_ok = false; return 0; } v = std::fmod(v, rhs); }
            } else break;
        }
        return v;
    }
    double parsePow() {
        double base = parseUnary();
        skipWs();
        if (m_ok && m_pos < m_s.size() && m_s[m_pos] == '^') {
            ++m_pos;
            m_hasOp = true;
            double exp = parsePow();
            return std::pow(base, exp);
        }
        return base;
    }
    double parseUnary() {
        skipWs();
        if (m_pos < m_s.size() && m_s[m_pos] == '-') { ++m_pos; return -parseUnary(); }
        if (m_pos < m_s.size() && m_s[m_pos] == '+') { ++m_pos; return parseUnary(); }
        return parsePrimary();
    }
    double parsePrimary() {
        skipWs();
        if (m_pos < m_s.size() && m_s[m_pos] == '(') {
            ++m_pos;
            double v = parseExpr();
            skipWs();
            if (m_pos < m_s.size() && m_s[m_pos] == ')') { ++m_pos; return v; }
            m_ok = false;
            return 0;
        }
        int start = m_pos;
        bool hasDot = false;
        while (m_pos < m_s.size() && (m_s[m_pos].isDigit() || (!hasDot && m_s[m_pos] == '.'))) {
            if (m_s[m_pos] == '.') hasDot = true;
            ++m_pos;
        }
        if (m_pos == start) { m_ok = false; return 0; }
        bool numOk = false;
        double v = m_s.mid(start, m_pos - start).toDouble(&numOk);
        if (!numOk) { m_ok = false; return 0; }
        return v;
    }
    QString m_s;
    int m_pos = 0;
    bool m_ok = true;
    bool m_hasOp = false;
};

static bool evaluateMathExpression(const QString &expr, QString &formattedOut)
{
    QString clean = expr.trimmed();
    if (clean.startsWith('=')) clean = clean.mid(1).trimmed();
    if (clean.size() < 3 || clean.size() > 80) return false;
    CalcParser p(clean);
    double val = 0.0;
    if (!p.eval(val)) return false;
    if (std::abs(val - std::round(val)) < 1e-9 && std::abs(val) < 1e15) {
        formattedOut = QLocale::c().toString(static_cast<qint64>(std::llround(val)));
    } else {
        formattedOut = QString::number(val, 'g', 10);
    }
    return true;
}

// Clean INI helper that NEVER writes Qt's broken [%General] section header!
static void writeCleanKdeGlobals(const QString &path, bool isDark, bool reducedMotion)
{
    QFile f(path);
    QStringList lines;
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString content = QString::fromUtf8(f.readAll());
        lines = content.split('\n');
        f.close();
    }

    // Parse sections cleanly (ignoring any corrupt [%General] section from older versions)
    QMap<QString, QMap<QString, QString>> sections;
    QString curSec;
    for (const QString &raw : lines) {
        QString ln = raw.trimmed();
        if (ln.isEmpty() || ln.startsWith('#') || ln.startsWith(';')) continue;
        if (ln.startsWith('[') && ln.endsWith(']')) {
            curSec = ln.mid(1, ln.size() - 2);
            if (curSec == QLatin1String("%General")) curSec.clear();
            continue;
        }
        int eq = ln.indexOf('=');
        if (eq > 0 && !curSec.isEmpty()) {
            sections[curSec][ln.left(eq).trimmed()] = ln.mid(eq + 1).trimmed();
        }
    }

    const QString scheme = isDark ? QStringLiteral("ConjunctionDark") : QStringLiteral("ConjunctionLight");
    sections["General"]["ColorScheme"] = scheme;
    sections["General"]["Name"] = isDark ? QStringLiteral("Conjunction Dark") : QStringLiteral("Conjunction Light");
    sections["General"]["AccentColor"] = QStringLiteral("0,122,255");
    sections["General"]["font"] = QStringLiteral("Inter,10,-1,5,400,0,0,0,0,0");
    sections["General"]["fixed"] = QStringLiteral("JetBrains Mono,11,-1,5,400,0,0,0,0,0");
    sections["General"]["menuFont"] = QStringLiteral("Inter,10,-1,5,400,0,0,0,0,0");
    sections["General"]["toolBarFont"] = QStringLiteral("Inter,10,-1,5,400,0,0,0,0,0");
    sections["General"]["smallestReadableFont"] = QStringLiteral("Inter,8,-1,5,400,0,0,0,0,0");

    if (isDark) {
        sections["Colors:Window"]["BackgroundNormal"] = QStringLiteral("50,50,50");
        sections["Colors:Window"]["BackgroundAlternate"] = QStringLiteral("44,44,46");
        sections["Colors:Window"]["ForegroundNormal"] = QStringLiteral("235,235,240");
        sections["Colors:Window"]["ForegroundInactive"] = QStringLiteral("152,152,157");
        sections["Colors:View"]["BackgroundNormal"] = QStringLiteral("30,30,30");
        sections["Colors:View"]["BackgroundAlternate"] = QStringLiteral("38,38,42");
        sections["Colors:View"]["ForegroundNormal"] = QStringLiteral("235,235,240");
        sections["Colors:View"]["ForegroundInactive"] = QStringLiteral("152,152,157");
        sections["Colors:View"]["DecorationFocus"] = QStringLiteral("0,122,255");
        sections["Colors:View"]["DecorationHover"] = QStringLiteral("26,169,255");
        sections["Colors:Button"]["BackgroundNormal"] = QStringLiteral("52,52,56");
        sections["Colors:Button"]["BackgroundAlternate"] = QStringLiteral("56,56,60");
        sections["Colors:Button"]["ForegroundNormal"] = QStringLiteral("235,235,240");
        sections["Colors:Header"]["BackgroundNormal"] = QStringLiteral("38,38,42");
        sections["Colors:Header"]["BackgroundAlternate"] = QStringLiteral("44,44,48");
        sections["Colors:Header"]["ForegroundNormal"] = QStringLiteral("235,235,240");
    } else {
        sections["Colors:Window"]["BackgroundNormal"] = QStringLiteral("236,236,236");
        sections["Colors:Window"]["BackgroundAlternate"] = QStringLiteral("229,229,229");
        sections["Colors:Window"]["ForegroundNormal"] = QStringLiteral("38,38,38");
        sections["Colors:Window"]["ForegroundInactive"] = QStringLiteral("127,127,127");
        sections["Colors:View"]["BackgroundNormal"] = QStringLiteral("255,255,255");
        sections["Colors:View"]["BackgroundAlternate"] = QStringLiteral("244,245,247");
        sections["Colors:View"]["ForegroundNormal"] = QStringLiteral("38,38,38");
        sections["Colors:View"]["ForegroundInactive"] = QStringLiteral("127,127,127");
        sections["Colors:View"]["DecorationFocus"] = QStringLiteral("0,122,255");
        sections["Colors:View"]["DecorationHover"] = QStringLiteral("0,136,255");
        sections["Colors:Button"]["BackgroundNormal"] = QStringLiteral("255,255,255");
        sections["Colors:Button"]["BackgroundAlternate"] = QStringLiteral("238,238,242");
        sections["Colors:Button"]["ForegroundNormal"] = QStringLiteral("38,38,38");
        sections["Colors:Header"]["BackgroundNormal"] = QStringLiteral("246,247,250");
        sections["Colors:Header"]["BackgroundAlternate"] = QStringLiteral("236,236,240");
        sections["Colors:Header"]["ForegroundNormal"] = QStringLiteral("38,38,38");
    }
    sections["Colors:Selection"]["BackgroundNormal"] = QStringLiteral("0,103,244");
    sections["Colors:Selection"]["ForegroundNormal"] = QStringLiteral("255,255,255");
    sections["Icons"]["Theme"] = isDark ? QStringLiteral("MacTahoe-dark") : QStringLiteral("MacTahoe-light");
    sections["KDE"]["widgetStyle"] = QStringLiteral("Breeze");
    sections["KDE"]["LookAndFeelPackage"] = QStringLiteral("org.conjunction.desktop");
    sections["KDE"]["AnimationDurationFactor"] = reducedMotion ? QStringLiteral("0") : QStringLiteral("1");
    sections["Mouse"]["cursorTheme"] = QStringLiteral("Bibata-Modern-Classic");
    sections["Mouse"]["cursorSize"] = QStringLiteral("24");

    QFile out(path);
    if (out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QTextStream ts(&out);
        for (auto it = sections.constBegin(); it != sections.constEnd(); ++it) {
            ts << "[" << it.key() << "]\n";
            for (auto kv = it.value().constBegin(); kv != it.value().constEnd(); ++kv) {
                ts << kv.key() << "=" << kv.value() << "\n";
            }
            ts << "\n";
        }
    }
}

} // namespace

ShellState::ShellState(WindowManager *winMgr, MenuRegistrar *menuReg, QObject *parent)
    : QObject(parent)
    , m_winMgr(winMgr)
    , m_menuReg(menuReg)
{
    m_clockTimer = new QTimer(this);
    m_clockTimer->setSingleShot(true);
    connect(m_clockTimer, &QTimer::timeout, this, &ShellState::onTimeTick);
    onTimeTick();

    m_hwDebounceTimer = new QTimer(this);
    m_hwDebounceTimer->setSingleShot(true);
    m_hwDebounceTimer->setInterval(250);
    connect(m_hwDebounceTimer, &QTimer::timeout, this, &ShellState::refreshHardwareState);

    connect(m_winMgr, &WindowManager::windowListChanged, this, &ShellState::onWindowListChanged);
    connect(m_winMgr, &WindowManager::activeWindowChanged, this, &ShellState::onActiveWindowChanged);
    connect(m_menuReg, &MenuRegistrar::menuUpdated, this, &ShellState::onMenuUpdated);

    loadSettings();
    loadQuickNote();
    reloadKnownApps();
    watchAppFolders();
    refreshMountedVolumes();
    watchTrashDirectory();
    refreshTrashState();
    loadDockConfig();
    updateDockItems();
    probeOtherSystems();
    probeWindowsDualBoot();
    subscribeHardwareEvents();
    QTimer::singleShot(300, this, &ShellState::refreshHardwareState);
    QTimer::singleShot(0, this, &ShellState::applyLiteMode);
    // Starting up needs far more memory than running. Give the rest back to the system.
    QTimer::singleShot(20000, this, [] { malloc_trim(0); });
}

ShellState::~ShellState() = default;

QString ShellState::activeAppName() const { return m_activeAppName; }
QString ShellState::activeAppId() const { return m_activeAppId; }
QString ShellState::activeWindowId() const { return m_activeWindowId; }
bool ShellState::isFullscreen() const { return m_isFullscreen; }
QVariantList ShellState::globalMenus() const { return m_globalMenus; }
QVariantList ShellState::dockItems() const { return m_dockItems; }
QString ShellState::systemTime() const { return m_systemTime; }
bool ShellState::isDark() const { return m_isDark; }

void ShellState::setIsDark(bool dark)
{
    if (m_isDark != dark) {
        m_isDark = dark;
        saveSetting("appearance.mode", dark ? "dark" : "light");
        syncPortalAppearance();
        Q_EMIT themeChanged();
    }
}

void ShellState::toggleTheme()
{
    setIsDark(!m_isDark);
}

bool ShellState::spotlightVisible() const { return m_spotlightVisible; }
void ShellState::setSpotlightVisible(bool visible)
{
    if (m_spotlightVisible != visible) {
        m_spotlightVisible = visible;
        if (visible) {
            setControlCenterVisible(false);
            setNotificationCenterVisible(false);
            performSearch(m_searchQuery);
        }
        Q_EMIT spotlightVisibleChanged();
    }
}
QString ShellState::searchQuery() const { return m_searchQuery; }
void ShellState::setSearchQuery(const QString &query)
{
    if (m_searchQuery != query) {
        m_searchQuery = query;
        performSearch(query);
        Q_EMIT searchQueryChanged();
    }
}
QVariantList ShellState::searchResults() const { return m_searchResults; }

bool ShellState::controlCenterVisible() const { return m_controlCenterVisible; }
void ShellState::setControlCenterVisible(bool visible)
{
    if (m_controlCenterVisible != visible) {
        m_controlCenterVisible = visible;
        if (visible) {
            setSpotlightVisible(false);
            setNotificationCenterVisible(false);
            setAppLauncherVisible(false);
            setForceQuitVisible(false);
            refreshHardwareState();
        }
        Q_EMIT controlCenterVisibleChanged();
    }
}
int ShellState::volume() const { return m_volume; }
void ShellState::setVolume(int vol)
{
    vol = qBound(0, vol, 100);
    if (m_volume != vol) {
        m_volume = vol;
        saveSetting("sound.volume", vol);
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@"),
             QString::number(vol / 100.0, 'f', 2)});
        if (vol > 0 && m_muted) {
            setMuted(false);
        }
        Q_EMIT volumeChanged();
    }
}
bool ShellState::muted() const { return m_muted; }
void ShellState::setMuted(bool m)
{
    if (m_muted != m) {
        m_muted = m;
        saveSetting("sound.muted", m);
        QProcess::startDetached(QStringLiteral("wpctl"),
            {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), m ? QStringLiteral("1") : QStringLiteral("0")});
        Q_EMIT volumeChanged();
    }
}
void ShellState::toggleMute() { setMuted(!m_muted); }
void ShellState::adjustVolume(int delta) { setVolume(m_volume + delta); }

int ShellState::brightness() const { return m_brightness; }
bool ShellState::brightnessAvailable() const { return m_brightnessAvailable; }
void ShellState::setBrightness(int bri)
{
    bri = qBound(5, bri, 100);
    if (m_brightness != bri) {
        m_brightness = bri;
        if (m_brightnessAvailable && !m_backlightDir.isEmpty()) {
            QFile maxF(m_backlightDir + QStringLiteral("/max_brightness"));
            if (maxF.open(QIODevice::ReadOnly)) {
                int maxV = maxF.readAll().trimmed().toInt();
                if (maxV > 0) {
                    int target = qMax(1, (maxV * bri) / 100);
                    QProcess::startDetached(QStringLiteral("brightnessctl"),
                        {QStringLiteral("set"), QString::number(target)});
                }
            }
        }
        Q_EMIT brightnessChanged();
    }
}
bool ShellState::wifiEnabled() const { return m_wifiEnabled; }
bool ShellState::wifiAvailable() const { return m_wifiAvailable; }
void ShellState::setWifiEnabled(bool enabled)
{
    if (m_wifiEnabled != enabled) {
        m_wifiEnabled = enabled;
        saveSetting("network.wifi.enabled", enabled);
        if (m_wifiAvailable) {
            QProcess::startDetached(QStringLiteral("nmcli"),
                {QStringLiteral("radio"), QStringLiteral("wifi"), enabled ? QStringLiteral("on") : QStringLiteral("off")});
        }
        Q_EMIT wifiChanged();
    }
}
QString ShellState::wifiSsid() const
{
    if (!m_wifiAvailable) return m_networkLabel;
    return m_wifiEnabled ? (m_wifiSsid.isEmpty() ? QStringLiteral("Not Connected") : m_wifiSsid) : QStringLiteral("Off");
}
QString ShellState::networkType() const { return m_networkType; }
QString ShellState::networkLabel() const { return m_networkLabel; }

bool ShellState::bluetoothEnabled() const { return m_bluetoothEnabled; }
bool ShellState::bluetoothAvailable() const { return m_bluetoothAvailable; }
void ShellState::setBluetoothEnabled(bool enabled)
{
    if (m_bluetoothEnabled != enabled) {
        m_bluetoothEnabled = enabled;
        saveSetting("bluetooth.enabled", enabled);
        if (m_bluetoothAvailable) {
            QProcess::startDetached(QStringLiteral("bluetoothctl"),
                {QStringLiteral("power"), enabled ? QStringLiteral("on") : QStringLiteral("off")});
        }
        Q_EMIT bluetoothChanged();
    }
}
bool ShellState::hasBattery() const { return m_hasBattery; }
int ShellState::batteryPercent() const { return m_batteryPercent; }
bool ShellState::batteryCharging() const { return m_batteryCharging; }
bool ShellState::mediaAvailable() const { return m_mediaAvailable; }
bool ShellState::mediaPlaying() const { return m_mediaPlaying; }
QString ShellState::mediaTitle() const { return m_mediaTitle; }
QString ShellState::mediaArtist() const { return m_mediaArtist; }

bool ShellState::doNotDisturb() const { return m_doNotDisturb; }
void ShellState::setDoNotDisturb(bool dnd)
{
    if (m_doNotDisturb != dnd) {
        m_doNotDisturb = dnd;
        saveSetting("sound.doNotDisturb", dnd);
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.conjunction.Notifications"),
            QStringLiteral("/org/conjunction/Notifications"),
            QStringLiteral("org.conjunction.Notifications"),
            QStringLiteral("SetDoNotDisturb"));
        msg << dnd;
        QDBusConnection::sessionBus().asyncCall(msg);
        Q_EMIT doNotDisturbChanged();
    }
}

bool ShellState::dockMagnification() const { return m_dockMagnification; }
void ShellState::setDockMagnification(bool enabled)
{
    if (m_dockMagnification != enabled) {
        m_dockMagnification = enabled;
        saveSetting("dock.magnification", enabled);
        Q_EMIT dockMagnificationChanged();
    }
}
qreal ShellState::dockScaleMax() const { return m_dockScaleMax; }
void ShellState::setDockScaleMax(qreal maxScale)
{
    if (!qFuzzyCompare(m_dockScaleMax, maxScale)) {
        m_dockScaleMax = maxScale;
        saveSetting("dock.magnificationScale", maxScale);
        Q_EMIT dockScaleMaxChanged();
    }
}

bool ShellState::overviewActive() const { return m_overviewActive; }
void ShellState::setOverviewActive(bool active)
{
    if (m_overviewActive != active) {
        m_overviewActive = active;
        Q_EMIT overviewActiveChanged();
    }
}

void ShellState::toggleSpotlight()
{
    if (!m_spotlightVisible) setSearchQuery(QString()); // start fresh, not with last time's text
    setSpotlightVisible(!m_spotlightVisible);
}

void ShellState::toggleControlCenter()
{
    setControlCenterVisible(!m_controlCenterVisible);
}

void ShellState::toggleWifi()
{
    setWifiEnabled(!m_wifiEnabled);
}

void ShellState::toggleBluetooth()
{
    setBluetoothEnabled(!m_bluetoothEnabled);
}

void ShellState::toggleDoNotDisturb()
{
    setDoNotDisturb(!m_doNotDisturb);
}

void ShellState::toggleOverview()
{
    // Prefer KWin 6's native hardware-accelerated Overview (Mission Control + Spaces bar);
    // keep QML OverviewOverlay fallback only in composite test mode.
    if (m_layerShellMode) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.kglobalaccel"),
            QStringLiteral("/component/kwin"),
            QStringLiteral("org.kde.kglobalaccel.Component"),
            QStringLiteral("invokeShortcut"));
        msg << QStringLiteral("Overview");
        QDBusConnection::sessionBus().asyncCall(msg);
    } else {
        setOverviewActive(!m_overviewActive);
    }
}

void ShellState::aboutCurrentApp()
{
    QVariantMap info;
    RegisteredAppInfo app = m_knownApps.value(m_activeAppId);
    info["name"] = !m_activeAppName.isEmpty() ? m_activeAppName : QStringLiteral("Conjunction OS");
    info["id"] = !m_activeAppId.isEmpty() ? m_activeAppId : QStringLiteral("org.conjunction.os");
    info["icon"] = !app.icon.isEmpty() ? app.icon : QStringLiteral("applications");
    info["path"] = !app.bundlePath.isEmpty() ? app.bundlePath : app.executablePath;
    info["isWindows"] = app.isWindows;
    info["version"] = QStringLiteral("Conjunction OS 45");
    m_aboutAppInfo = info;
    m_aboutAppVisible = true;
    Q_EMIT aboutAppChanged();
}

void ShellState::closeActiveWindow()
{
    if (!m_activeWindowId.isEmpty()) {
        closeWindow(m_activeWindowId);
    }
}

void ShellState::hideCurrentApp()
{
    if (!m_activeWindowId.isEmpty()) {
        m_winMgr->minimizeWindow(m_activeWindowId);
    }
}

void ShellState::hideOthers()
{
    for (const auto &win : m_winMgr->windows()) {
        if (win.internalId != m_activeWindowId) {
            m_winMgr->minimizeWindow(win.internalId);
        }
    }
}

void ShellState::showAll()
{
    for (const auto &win : m_winMgr->windows()) {
        m_winMgr->unminimizeWindow(win.internalId);
    }
}

void ShellState::quitCurrentApp()
{
    if (!m_activeWindowId.isEmpty()) {
        closeWindow(m_activeWindowId);
    }
}

void ShellState::scheduleClockTick()
{
    if (!m_clockTimer) return;
    const QDateTime now = QDateTime::currentDateTime();
    const int ms = now.time().msec();
    int delayMs = 0;
    if (m_showClockSeconds) {
        delayMs = qMax(50, 1000 - ms + 10);
    } else {
        const int sec = now.time().second();
        delayMs = qMax(100, (60 - sec) * 1000 - ms + 50);
    }
    m_clockTimer->start(delayMs);
}

void ShellState::onTimeTick()
{
    const QString fmt = m_showClockSeconds
                            ? QStringLiteral("ddd MMM d  h:mm:ss AP")
                            : QStringLiteral("ddd MMM d  h:mm AP");
    QString newTime = QLocale::c().toString(QDateTime::currentDateTime(), fmt);
    if (m_systemTime != newTime) {
        m_systemTime = newTime;
        Q_EMIT systemTimeChanged();
    }
    scheduleClockTick();
}

void ShellState::onPrepareForSleep(bool goingToSleep)
{
    if (!goingToSleep) {
        onTimeTick();
        scheduleHardwareRefresh();
    }
}

void ShellState::scheduleHardwareRefresh()
{
    if (m_hwDebounceTimer && !m_hwDebounceTimer->isActive()) {
        m_hwDebounceTimer->start();
    }
}

void ShellState::onHardwareEvent()
{
    scheduleHardwareRefresh();
}

void ShellState::onDBusNameOwnerChanged(const QString &name, const QString &, const QString &)
{
    if (name.startsWith(QLatin1String("org.mpris.MediaPlayer2."))
        || name == QLatin1String("org.freedesktop.NetworkManager")
        || name == QLatin1String("org.freedesktop.UPower")
        || name == QLatin1String("org.bluez")
        || name == QLatin1String("org.pipewire.PipeWire")
        || name == QLatin1String("org.pulseaudio.Server")) {
        scheduleHardwareRefresh();
    }
}

void ShellState::onMprisPropertiesChanged(const QString &iface, const QVariantMap &, const QStringList &)
{
    if (iface == QLatin1String("org.mpris.MediaPlayer2.Player")) {
        pollMprisMedia();
    }
}

void ShellState::watchTrashDirectory()
{
    if (!m_trashWatcher) {
        m_trashWatcher = new QFileSystemWatcher(this);
        connect(m_trashWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
            watchTrashDirectory();
            refreshTrashState();
        });
    }
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString trashDir = dataDir + QStringLiteral("/Trash");
    const QString trashFiles = trashDir + QStringLiteral("/files");
    const QString target = QDir(trashFiles).exists() ? trashFiles
                           : QDir(trashDir).exists() ? trashDir
                                                     : dataDir;
    const QStringList current = m_trashWatcher->directories();
    if (!current.contains(target)) {
        if (!current.isEmpty()) m_trashWatcher->removePaths(current);
        if (QDir(target).exists()) m_trashWatcher->addPath(target);
    }
}

void ShellState::subscribeHardwareEvents()
{
    if (m_hwEventsSubscribed) return;
    QDBusConnection session = QDBusConnection::sessionBus();
    QDBusConnection system = QDBusConnection::systemBus();
    if (session.isConnected()) {
        session.connect(QStringLiteral("org.freedesktop.DBus"),
                        QStringLiteral("/org/freedesktop/DBus"),
                        QStringLiteral("org.freedesktop.DBus"),
                        QStringLiteral("NameOwnerChanged"),
                        this, SLOT(onDBusNameOwnerChanged(QString,QString,QString)));
        session.connect(QString(),
                        QStringLiteral("/org/mpris/MediaPlayer2"),
                        QStringLiteral("org.freedesktop.DBus.Properties"),
                        QStringLiteral("PropertiesChanged"),
                        this, SLOT(onMprisPropertiesChanged(QString,QVariantMap,QStringList)));
    }
    if (system.isConnected()) {
        system.connect(QStringLiteral("org.freedesktop.login1"),
                       QStringLiteral("/org/freedesktop/login1"),
                       QStringLiteral("org.freedesktop.login1.Manager"),
                       QStringLiteral("PrepareForSleep"),
                       this, SLOT(onPrepareForSleep(bool)));
        system.connect(QStringLiteral("org.freedesktop.NetworkManager"),
                       QStringLiteral("/org/freedesktop/NetworkManager"),
                       QStringLiteral("org.freedesktop.NetworkManager"),
                       QStringLiteral("StateChanged"),
                       this, SLOT(onHardwareEvent()));
        system.connect(QStringLiteral("org.freedesktop.NetworkManager"),
                       QStringLiteral("/org/freedesktop/NetworkManager"),
                       QStringLiteral("org.freedesktop.DBus.Properties"),
                       QStringLiteral("PropertiesChanged"),
                       this, SLOT(onHardwareEvent()));
        system.connect(QStringLiteral("org.freedesktop.NetworkManager"),
                       QStringLiteral("/org/freedesktop/NetworkManager"),
                       QStringLiteral("org.freedesktop.NetworkManager"),
                       QStringLiteral("DeviceAdded"),
                       this, SLOT(onHardwareEvent()));
        system.connect(QStringLiteral("org.freedesktop.NetworkManager"),
                       QStringLiteral("/org/freedesktop/NetworkManager"),
                       QStringLiteral("org.freedesktop.NetworkManager"),
                       QStringLiteral("DeviceRemoved"),
                       this, SLOT(onHardwareEvent()));
        system.connect(QStringLiteral("org.freedesktop.UPower"),
                       QStringLiteral("/org/freedesktop/UPower"),
                       QStringLiteral("org.freedesktop.UPower"),
                       QStringLiteral("DeviceAdded"),
                       this, SLOT(onHardwareEvent()));
        system.connect(QStringLiteral("org.freedesktop.UPower"),
                       QStringLiteral("/org/freedesktop/UPower"),
                       QStringLiteral("org.freedesktop.UPower"),
                       QStringLiteral("DeviceRemoved"),
                       this, SLOT(onHardwareEvent()));
        system.connect(QStringLiteral("org.freedesktop.UPower"),
                       QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
                       QStringLiteral("org.freedesktop.DBus.Properties"),
                       QStringLiteral("PropertiesChanged"),
                       this, SLOT(onHardwareEvent()));
        system.connect(QStringLiteral("org.bluez"),
                       QString(),
                       QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                       QStringLiteral("InterfacesAdded"),
                       this, SLOT(onHardwareEvent()));
        system.connect(QStringLiteral("org.bluez"),
                       QString(),
                       QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                       QStringLiteral("InterfacesRemoved"),
                       this, SLOT(onHardwareEvent()));
        system.connect(QStringLiteral("org.bluez"),
                       QString(),
                       QStringLiteral("org.freedesktop.DBus.Properties"),
                       QStringLiteral("PropertiesChanged"),
                       this, SLOT(onHardwareEvent()));
    }
    m_hwEventsSubscribed = true;
}

static QString settingsFilePath()
{
    QString configDir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return configDir + "/conjunction/settings.ini";
}

bool ShellState::initDBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qWarning() << "[ShellState] Session D-Bus not connected";
        return false;
    }

    if (!bus.registerService("org.conjunction.Settings")) {
        qWarning() << "[ShellState] Failed to register service org.conjunction.Settings:" << bus.lastError().message();
    }

    if (!bus.registerObject("/org/conjunction/Settings", this, QDBusConnection::ExportAllContents)) {
        qWarning() << "[ShellState] Failed to register object /org/conjunction/Settings:" << bus.lastError().message();
        return false;
    }
    bus.registerObject("/org/conjunction/Shell", this, QDBusConnection::ExportAllContents);

    qInfo() << "[ShellState] Successfully registered org.conjunction.Settings on session bus";
    initNotificationService();
    syncPortalAppearance();
    return true;
}

void ShellState::loadSettings()
{
    QString path = settingsFilePath();
    QSettings s(path, QSettings::IniFormat);

    QString mode = s.value("Appearance/mode", "dark").toString();
    m_isDark = (mode == "dark");
    m_accentColor = s.value("Appearance/accent", "blue").toString();
    m_desktopWallpaper = s.value("Desktop/wallpaper", "cosmic-dark").toString();
    m_showClockSeconds = s.value("TopBar/showSeconds", false).toBool();
    m_notchBar = s.value("TopBar/notch", false).toBool();
    m_windowsBootMenuEnabled = s.value("System/windowsBootMenu", true).toBool();

    if (s.contains("Dock/magnification")) {
        m_dockMagnification = s.value("Dock/magnification", true).toBool();
    }
    if (s.contains("Dock/magnification_scale")) {
        m_dockScaleMax = s.value("Dock/magnification_scale", 1.45).toReal();
    }
    if (s.contains("Dock/size")) {
        m_dockTileSize = qBound(16, s.value("Dock/size", 54).toInt(), 128);
    }
    if (s.contains("Dock/autoHide")) {
        m_dockAutoHide = s.value("Dock/autoHide", false).toBool();
    }
    if (s.contains("Dock/minimizeEffect")) {
        m_minimizeEffect = s.value("Dock/minimizeEffect", "genie").toString();
    }
    if (s.contains("Sound/volume")) {
        m_volume = s.value("Sound/volume", 75).toInt();
    }
    if (s.contains("Network/wifi_enabled")) {
        m_wifiEnabled = s.value("Network/wifi_enabled", true).toBool();
    }
    if (s.contains("Bluetooth/enabled")) {
        m_bluetoothEnabled = s.value("Bluetooth/enabled", true).toBool();
    }
    if (s.contains("Sound/doNotDisturb")) {
        m_doNotDisturb = s.value("Sound/doNotDisturb", false).toBool();
    }
    if (s.contains("Accessibility/reducedMotion")) {
        m_reducedMotion = s.value("Accessibility/reducedMotion", false).toBool();
    }
    if (s.contains("Accessibility/reduceTransparency")) {
        m_reduceTransparency = s.value("Accessibility/reduceTransparency", false).toBool();
    }
    if (s.contains("Accessibility/increaseContrast")) {
        m_increaseContrast = s.value("Accessibility/increaseContrast", false).toBool();
    }
    m_liteMode = LiteMode::load(s);
}

void ShellState::saveSetting(const QString &key, const QVariant &val)
{
    QString path = settingsFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSettings s(path, QSettings::IniFormat);

    if (key == "appearance.mode" || key == "Appearance/mode") {
        s.setValue("Appearance/mode", val.toString());
    } else if (key == "appearance.accent" || key == "Appearance/accent") {
        s.setValue("Appearance/accent", val.toString());
    } else if (key == "desktop.wallpaper" || key == "Desktop/wallpaper") {
        s.setValue("Desktop/wallpaper", val.toString());
    } else if (key == "topbar.notch" || key == "TopBar/notch") {
        s.setValue("TopBar/notch", val.toBool());
    } else if (key == "system.windowsBootMenu" || key == "System/windowsBootMenu") {
        s.setValue("System/windowsBootMenu", val.toBool());
    } else if (key == "dock.size" || key == "Dock/size") {
        s.setValue("Dock/size", val.toInt());
    } else if (key == "dock.magnification") {
        s.setValue("Dock/magnification", val.toBool());
    } else if (key == "dock.magnificationScale") {
        s.setValue("Dock/magnification_scale", val.toReal());
    } else if (key == "dock.autoHide" || key == "Dock/autoHide") {
        s.setValue("Dock/autoHide", val.toBool());
    } else if (key == "dock.minimizeEffect" || key == "Dock/minimizeEffect") {
        s.setValue("Dock/minimizeEffect", val.toString());
    } else if (key == "sound.doNotDisturb") {
        s.setValue("Sound/doNotDisturb", val.toBool());
    } else if (key == "accessibility.reducedMotion" || key == "Accessibility/reducedMotion") {
        s.setValue("Accessibility/reducedMotion", val.toBool());
    } else if (key == "accessibility.reduceTransparency" || key == "Accessibility/reduceTransparency") {
        s.setValue("Accessibility/reduceTransparency", val.toBool());
    } else if (key == "accessibility.increaseContrast" || key == "Accessibility/increaseContrast") {
        s.setValue("Accessibility/increaseContrast", val.toBool());
    } else if (key == "performance.liteMode") {
        s.setValue("Performance/liteMode", val.toBool());
    } else if (key == "sound.volume") {
        s.setValue("Sound/volume", val.toInt());
    } else if (key == "network.wifi.enabled") {
        s.setValue("Network/wifi_enabled", val.toBool());
    } else if (key == "bluetooth.enabled") {
        s.setValue("Bluetooth/enabled", val.toBool());
    } else {
        s.setValue(key, val);
    }
    s.sync();
    Q_EMIT SettingChanged(key, QDBusVariant(val));
}

QDBusVariant ShellState::GetSetting(const QString &key) const
{
    if (key == "appearance.mode" || key == "Appearance/mode") return QDBusVariant(m_isDark ? "dark" : "light");
    if (key == "appearance.accent" || key == "Appearance/accent") return QDBusVariant(m_accentColor);
    if (key == "desktop.wallpaper" || key == "Desktop/wallpaper") return QDBusVariant(m_desktopWallpaper);
    if (key == "topbar.notch" || key == "TopBar/notch") return QDBusVariant(m_notchBar);
    if (key == "system.windowsBootMenu" || key == "System/windowsBootMenu") return QDBusVariant(m_windowsBootMenuEnabled);
    if (key == "dock.size" || key == "Dock/size") return QDBusVariant(m_dockTileSize);
    if (key == "dock.magnification") return QDBusVariant(m_dockMagnification);
    if (key == "dock.magnificationScale") return QDBusVariant(m_dockScaleMax);
    if (key == "dock.autoHide" || key == "Dock/autoHide") return QDBusVariant(m_dockAutoHide);
    if (key == "dock.minimizeEffect" || key == "Dock/minimizeEffect") return QDBusVariant(m_minimizeEffect);
    if (key == "sound.volume") return QDBusVariant(m_volume);
    if (key == "network.wifi.enabled") return QDBusVariant(m_wifiEnabled);
    if (key == "bluetooth.enabled") return QDBusVariant(m_bluetoothEnabled);
    if (key == "displays.scale") return QDBusVariant(1.0);
    if (key == "sound.doNotDisturb") return QDBusVariant(m_doNotDisturb);
    if (key == "accessibility.reducedMotion" || key == "Accessibility/reducedMotion") return QDBusVariant(m_reducedMotion);
    if (key == "accessibility.reduceTransparency" || key == "Accessibility/reduceTransparency") return QDBusVariant(m_reduceTransparency);
    if (key == "accessibility.increaseContrast" || key == "Accessibility/increaseContrast") return QDBusVariant(m_increaseContrast);
    if (key == "performance.liteMode") return QDBusVariant(m_liteMode);

    QString path = settingsFilePath();
    QSettings s(path, QSettings::IniFormat);
    return QDBusVariant(s.value(key));
}

bool ShellState::SetSetting(const QString &key, const QDBusVariant &dbusValue)
{
    QVariant value = dbusValue.variant();
    if (key == "appearance.mode" || key == "Appearance/mode") {
        QString mode = value.toString().toLower();
        if (mode != "dark" && mode != "light") return false;
        setIsDark(mode == "dark");
        return true;
    }
    if (key == "appearance.accent" || key == "Appearance/accent") {
        setAccentColor(value.toString().toLower());
        return true;
    }
    if (key == "desktop.wallpaper" || key == "Desktop/wallpaper") {
        setDesktopWallpaper(value.toString());
        return true;
    }
    if (key == "topbar.notch" || key == "TopBar/notch") {
        setNotchBar(value.toBool());
        return true;
    }
    if (key == "system.windowsBootMenu" || key == "System/windowsBootMenu") {
        const bool enabled = value.toBool();
        if (m_windowsBootMenuEnabled != enabled) {
            m_windowsBootMenuEnabled = enabled;
            saveSetting("system.windowsBootMenu", enabled);
            Q_EMIT otherSystemsChanged();
            Q_EMIT windowsDualBootChanged();
        }
        return true;
    }
    if (key == "dock.size" || key == "Dock/size") {
        bool ok = false;
        int sz = value.toInt(&ok);
        if (!ok || sz < 16 || sz > 128) return false;
        setDockTileSize(sz);
        return true;
    }
    if (key == "dock.magnification") {
        if (!value.canConvert<bool>()) return false;
        setDockMagnification(value.toBool());
        return true;
    }
    if (key == "dock.magnificationScale") {
        bool ok = false;
        qreal scale = value.toReal(&ok);
        if (!ok || scale < 1.1 || scale > 2.0) return false;
        setDockScaleMax(scale);
        return true;
    }
    if (key == "dock.autoHide" || key == "Dock/autoHide") {
        setDockAutoHide(value.toBool());
        return true;
    }
    if (key == "dock.minimizeEffect" || key == "Dock/minimizeEffect") {
        setMinimizeEffect(value.toString().toLower());
        return true;
    }
    if (key == "sound.volume") {
        bool ok = false;
        int vol = value.toInt(&ok);
        if (!ok || vol < 0 || vol > 100) return false;
        setVolume(vol);
        return true;
    }
    if (key == "network.wifi.enabled") {
        if (!value.canConvert<bool>()) return false;
        setWifiEnabled(value.toBool());
        return true;
    }
    if (key == "bluetooth.enabled") {
        if (!value.canConvert<bool>()) return false;
        setBluetoothEnabled(value.toBool());
        return true;
    }
    if (key == "sound.doNotDisturb") {
        if (!value.canConvert<bool>()) return false;
        setDoNotDisturb(value.toBool());
        return true;
    }
    if (key == "accessibility.reducedMotion" || key == "Accessibility/reducedMotion") {
        if (!value.canConvert<bool>()) return false;
        setReducedMotion(value.toBool());
        return true;
    }
    if (key == "accessibility.reduceTransparency" || key == "Accessibility/reduceTransparency") {
        if (!value.canConvert<bool>()) return false;
        setReduceTransparency(value.toBool());
        return true;
    }
    if (key == "accessibility.increaseContrast" || key == "Accessibility/increaseContrast") {
        if (!value.canConvert<bool>()) return false;
        setIncreaseContrast(value.toBool());
        return true;
    }
    if (key == "performance.liteMode") {
        if (!value.canConvert<bool>()) return false;
        setLiteMode(value.toBool());
        return true;
    }

    saveSetting(key, value);
    return true;
}

QVariantMap ShellState::GetAllSettings() const
{
    QVariantMap map;
    map["appearance.mode"] = m_isDark ? "dark" : "light";
    map["appearance.accent"] = m_accentColor;
    map["desktop.wallpaper"] = m_desktopWallpaper;
    map["topbar.notch"] = m_notchBar;
    map["system.windowsBootMenu"] = m_windowsBootMenuEnabled;
    map["dock.size"] = m_dockTileSize;
    map["dock.magnification"] = m_dockMagnification;
    map["dock.magnificationScale"] = m_dockScaleMax;
    map["dock.autoHide"] = m_dockAutoHide;
    map["dock.minimizeEffect"] = m_minimizeEffect;
    map["sound.volume"] = m_volume;
    map["network.wifi.enabled"] = m_wifiEnabled;
    map["bluetooth.enabled"] = m_bluetoothEnabled;
    map["displays.scale"] = 1.0;
    map["sound.doNotDisturb"] = m_doNotDisturb;
    map["accessibility.reducedMotion"] = m_reducedMotion;
    map["accessibility.reduceTransparency"] = m_reduceTransparency;
    map["accessibility.increaseContrast"] = m_increaseContrast;
    map["performance.liteMode"] = m_liteMode;
    return map;
}

void ShellState::OpenSetting(const QString &target)
{
    QString url = target;
    if (!url.startsWith("settings://")) {
        url = "settings://" + target;
    }
    QProcess::startDetached("conjunction-settings", QStringList() << "--url" << url);
}

static QString dockConfigPath()
{
    QString configDir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return configDir + "/conjunction/dock.json";
}

void ShellState::loadDockConfig()
{
    QString path = dockConfigPath();
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (doc.isObject()) {
            QJsonArray arr = doc.object().value("pinned_apps").toArray();
            m_pinnedApps.clear();
            for (const auto &val : arr) {
                QString id = canonicalAppId(val.toString());
                // Earlier versions pinned KDE's store; ours replaces it.
                if (id == QLatin1String("org.kde.discover")) id = QStringLiteral("org.conjunction.software");
                if (!id.isEmpty() && !m_pinnedApps.contains(id)) {
                    m_pinnedApps.append(id);
                }
            }
            m_recentApps.clear();
            for (const auto &val : doc.object().value("recent_apps").toArray()) {
                const QString id = canonicalAppId(val.toString());
                if (!id.isEmpty() && !m_pinnedApps.contains(id) && !m_recentApps.contains(id)) {
                    m_recentApps.append(id);
                }
            }
        }
    }

    if (m_pinnedApps.isEmpty()) {
        // Everyday apps, not the design gallery / reference demos that used to ship here.
        m_pinnedApps = {
            "org.conjunction.files",
            "org.mozilla.firefox",
            "org.conjunction.terminal",
            "org.conjunction.software",
            "org.conjunction.settings"
        };
    }
}

void ShellState::saveDockConfig()
{
    QString path = dockConfigPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QJsonObject root;
        QJsonArray arr;
        for (const auto &id : m_pinnedApps) {
            arr.append(id);
        }
        root["pinned_apps"] = arr;
        QJsonArray recents;
        for (const auto &id : m_recentApps) {
            recents.append(id);
        }
        root["recent_apps"] = recents;
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    }
}

QString ShellState::canonicalAppId(const QString &raw) const
{
    QString clean = raw.trimmed();
    if (clean.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
        clean.chop(8);
    }
    const QString low = clean.toLower();
    if (m_appAliases.contains(low)) {
        return m_appAliases.value(low);
    }
    if (low.startsWith(QLatin1String("conj-"))) {
        const QString stripped = low.mid(5);
        if (m_appAliases.contains(stripped)) {
            return m_appAliases.value(stripped);
        }
    }
    if (m_knownApps.contains(clean)) {
        return clean;
    }
    for (auto it = m_knownApps.constBegin(); it != m_knownApps.constEnd(); ++it) {
        if (it.key().compare(clean, Qt::CaseInsensitive) == 0) {
            return it.key();
        }
    }
    return clean;
}

namespace {
// A scan only writes to its own snapshot. The GUI can keep using the previous
// catalog and app aliases until the complete replacement is available.
struct AppCatalog {
    AppCatalog();
    void scanDesktopDir(const QString &dirPath, bool recursive, bool isWineDir);
    QMap<QString, RegisteredAppInfo> apps;
    QHash<QString, QString> aliases;
    QVariantList rows;
};

void AppCatalog::scanDesktopDir(const QString &dirPath, bool recursive, bool isWineDir)
{
    QDir d(dirPath);
    if (!d.exists()) return;
    QDirIterator it(dirPath, QStringList() << QStringLiteral("*.desktop"),
                    QDir::Files, recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        const QFileInfo fi(it.next());
        const QString base = fi.completeBaseName();
        if (base == QLatin1String("conjunction-files-helper") || base == QLatin1String("conjunction-windows")) {
            continue;
        }
        QFile df(fi.absoluteFilePath());
        if (!df.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        const QString txt = QString::fromUtf8(df.readAll());
        if (txt.contains(QStringLiteral("NoDisplay=true")) || txt.contains(QStringLiteral("Hidden=true"))) continue;

        auto getField = [&](const QString &k) -> QString {
            QRegularExpression rx(QStringLiteral("^%1=(.+)$").arg(k), QRegularExpression::MultilineOption);
            auto m = rx.match(txt);
            return m.hasMatch() ? m.captured(1).trimmed() : QString();
        };

        QString execRaw = getField(QStringLiteral("Exec"));
        QString execBin = execRaw.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts).value(0);
        execBin.remove('"');
        QString execBase = QFileInfo(execBin).fileName().toLower();
        // These start many different apps, so they say nothing about which app this is.
        static const QSet<QString> launchers = {
            QStringLiteral("flatpak"), QStringLiteral("conj-open"), QStringLiteral("wine"), QStringLiteral("steam"),
            QStringLiteral("env"), QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("python3"),
            QStringLiteral("java"), QStringLiteral("waydroid"), QStringLiteral("pkexec"), QStringLiteral("gapplication")};
        if (launchers.contains(execBase)) execBase.clear();
        const QString wmClass = getField(QStringLiteral("StartupWMClass"));

        // Deduplicate against built-in Conjunction apps / already aliased desktop files
        QString canon = base;
        // conj-appd writes "conj-<id>.desktop" for .app bundles, which are already in the catalog
        // under their real id. Launching the prefixed id fails.
        const QString bundleId = getField(QStringLiteral("X-Conjunction-AppId"));
        if (!bundleId.isEmpty() && apps.contains(bundleId)) {
            canon = bundleId;
        } else if (aliases.contains(base.toLower())) {
            canon = aliases.value(base.toLower());
        } else if (!execBase.isEmpty() && aliases.contains(execBase)) {
            canon = aliases.value(execBase);
        }

        if (!wmClass.isEmpty()) {
            aliases.insert(wmClass.toLower(), canon);
        }
        aliases.insert(base.toLower(), canon);
        if (!execBase.isEmpty() && !aliases.contains(execBase)) {
            aliases.insert(execBase, canon);
        }

        if (apps.contains(canon)) {
            continue;
        }

        RegisteredAppInfo app;
        app.id = canon;
        app.name = getField(QStringLiteral("Name"));
        if (app.name.isEmpty()) app.name = canon;
        app.icon = getField(QStringLiteral("Icon"));
        if (app.icon.isEmpty()) app.icon = QStringLiteral("applications");
        app.executablePath = execBin;
        app.wmClass = wmClass;
        app.isWindows = isWineDir || execRaw.contains(QStringLiteral("wine"), Qt::CaseInsensitive)
                        || execRaw.contains(QStringLiteral("conj-open"), Qt::CaseInsensitive);
        const QString cats = getField(QStringLiteral("Categories"));
        if (app.isWindows) app.category = QStringLiteral("Windows Apps");
        else if (cats.contains(QLatin1String("Network"))) app.category = QStringLiteral("Internet");
        else if (cats.contains(QLatin1String("Development"))) app.category = QStringLiteral("Development");
        else if (cats.contains(QLatin1String("Game"))) app.category = QStringLiteral("Games");
        else if (cats.contains(QLatin1String("Graphics")) || cats.contains(QLatin1String("AudioVideo"))) app.category = QStringLiteral("Creative");
        else if (cats.contains(QLatin1String("System")) || cats.contains(QLatin1String("Settings"))) app.category = QStringLiteral("System");
        else app.category = QStringLiteral("Utilities");
        apps.insert(canon, app);
    }
}

AppCatalog::AppCatalog()
{
    auto regBuiltin = [&](const QString &id, const QString &name, const QString &icon,
                          const QString &exec, const QString &cat, const QStringList &otherNames) {
        RegisteredAppInfo info;
        info.id = id;
        info.name = name;
        info.icon = icon;
        info.executablePath = exec;
        info.category = cat;
        apps.insert(id, info);
        aliases.insert(id.toLower(), id);
        for (const QString &a : otherNames) {
            aliases.insert(a.toLower(), id);
        }
    };

    regBuiltin("org.conjunction.files", "Files", "folder", "/usr/bin/conjunction-files", "Utilities",
               {"conjunction-files", "files"});
    regBuiltin("org.conjunction.terminal", "Terminal", "terminal", "/usr/bin/conjunction-terminal", "Development",
               {"conjunction-terminal", "terminal"});
    regBuiltin("org.conjunction.settings", "System Settings", "settings", "/usr/bin/conjunction-settings", "System",
               {"conjunction-settings", "settings"});
    regBuiltin("org.conjunction.software", "Software", "conjunction-software", "/usr/bin/conjunction-software", "System",
               {"conjunction-software", "software"});

    // Canonical aliases for common system apps so pinned Dock items never duplicate in Recents
    aliases.insert(QStringLiteral("firefox"), QStringLiteral("org.mozilla.firefox"));
    aliases.insert(QStringLiteral("mozilla-firefox"), QStringLiteral("org.mozilla.firefox"));
    aliases.insert(QStringLiteral("firefox-esr"), QStringLiteral("org.mozilla.firefox"));
    aliases.insert(QStringLiteral("plasma-discover"), QStringLiteral("org.kde.discover"));
    aliases.insert(QStringLiteral("discover"), QStringLiteral("org.kde.discover"));
    aliases.insert(QStringLiteral("plasma-systemmonitor"), QStringLiteral("org.kde.plasma-systemmonitor"));

    // Scan .app bundles directly across /Applications, /var/Applications, ~/Applications
    const QStringList bundleRoots = {
        QStringLiteral("/Applications"),
        QStringLiteral("/var/Applications"),
        QDir::homePath() + QStringLiteral("/Applications")
    };
    auto parseTomlString = [](const QString &text, const QString &key) -> QString {
        QRegularExpression rx(QStringLiteral("^\\s*%1\\s*=\\s*\"([^\"]*)\"").arg(QRegularExpression::escape(key)),
                              QRegularExpression::MultilineOption);
        auto m = rx.match(text);
        return m.hasMatch() ? m.captured(1).trimmed() : QString();
    };

    for (const QString &rootPath : bundleRoots) {
        QDir root(rootPath);
        if (!root.exists()) continue;
        const QFileInfoList entries = root.entryInfoList(QStringList() << "*.app", QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo &fi : entries) {
            const QString infoPath = fi.absoluteFilePath() + QStringLiteral("/Contents/Info.toml");
            QFile tf(infoPath);
            QString content;
            if (tf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                content = QString::fromUtf8(tf.readAll());
            }
            RegisteredAppInfo app;
            app.isBundle = true;
            app.bundlePath = fi.absoluteFilePath();
            app.id = parseTomlString(content, "id");
            if (app.id.isEmpty()) app.id = fi.completeBaseName();
            app.name = parseTomlString(content, "name");
            if (app.name.isEmpty()) app.name = fi.completeBaseName();
            app.icon = parseTomlString(content, "icon");
            if (app.icon.isEmpty()) {
                app.icon = QStringLiteral("applications");
            } else if (!app.icon.startsWith('/') && QFile::exists(fi.absoluteFilePath() + "/" + app.icon)) {
                app.icon = fi.absoluteFilePath() + "/" + app.icon; // "Contents/Resources/icon.png", as documented
            } else if (!app.icon.startsWith('/') && QFile::exists(fi.absoluteFilePath() + "/Contents/Resources/" + app.icon)) {
                app.icon = fi.absoluteFilePath() + "/Contents/Resources/" + app.icon;
            }
            app.executablePath = parseTomlString(content, "executable");
            if (app.executablePath.isEmpty()) app.executablePath = fi.absoluteFilePath();
            const QString runtime = parseTomlString(content, "runtime");
            app.isWindows = (runtime.compare(QLatin1String("windows"), Qt::CaseInsensitive) == 0)
                            || app.executablePath.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive);
            app.category = parseTomlString(content, "category");
            if (app.category.isEmpty()) {
                app.category = app.isWindows ? QStringLiteral("Windows Apps") : QStringLiteral("Utilities");
            }
            apps.insert(app.id, app);
            aliases.insert(app.id.toLower(), app.id);
            // Its windows report the app's own class, not our id. Without this the Dock would
            // show the running app as an unknown one.
            QStringList classes = {parseTomlString(content, "window_class").toLower()};
            if (app.id.startsWith(QLatin1String("appimage."))) classes << app.id.mid(9).toLower() << app.name.toLower();
            for (const QString &windowClass : std::as_const(classes)) {
                if (!windowClass.isEmpty() && !aliases.contains(windowClass)) aliases.insert(windowClass, app.id);
            }
        }
    }

    // Scan XDG .desktop entries including Flatpak & Wine Start Menu entries
    scanDesktopDir(QDir::homePath() + QStringLiteral("/.local/share/conjunction/xdg/applications"), false, false);
    scanDesktopDir(QDir::homePath() + QStringLiteral("/.local/share/applications/wine"), true, true);
    scanDesktopDir(QDir::homePath() + QStringLiteral("/.local/share/applications"), false, false);
    scanDesktopDir(QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"), false, false);
    scanDesktopDir(QStringLiteral("/var/lib/flatpak/exports/share/applications"), false, false);
    scanDesktopDir(QStringLiteral("/usr/share/applications"), false, false);

    // Merge registered bundles from conj-appctl list --json if daemon/registry exists.
    // This runs on a worker thread, so a slow registry only delays the refresh.
    QProcess proc;
    proc.start("conj-appctl", QStringList() << "list" << "--json");
    if (proc.waitForFinished(5000) && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
        const QByteArray raw = proc.readAllStandardOutput();
        QJsonDocument jdoc = QJsonDocument::fromJson(raw);
        if (jdoc.isArray()) {
            for (const auto &v : jdoc.array()) {
                const QJsonObject o = v.toObject();
                const QString id = o.value("id").toString();
                const QString bundlePath = o.value("bundle_path").toString();
                // Desktop entries are already scanned above; hidden apps stay out of the catalog.
                if (id.isEmpty() || o.value("no_display").toBool()
                    || !bundlePath.endsWith(QLatin1String(".app"))) continue;
                RegisteredAppInfo app = apps.value(id);
                app.id = id;
                if (!o.value("name").toString().isEmpty()) app.name = o.value("name").toString();
                if (app.name.isEmpty()) app.name = id;
                app.bundlePath = bundlePath;
                app.isBundle = true;
                if (app.icon.isEmpty()) app.icon = QStringLiteral("applications");
                if (app.category.isEmpty()) app.category = QStringLiteral("Utilities");
                apps.insert(id, app);
            }
        }
    } else if (proc.state() != QProcess::NotRunning) {
        proc.kill();
        proc.waitForFinished(200);
    }

    for (auto it = apps.constBegin(); it != apps.constEnd(); ++it) {
        const auto &a = it.value();
        QVariantMap row;
        row["id"] = a.id;
        row["name"] = a.name;
        row["icon"] = a.icon;
        row["category"] = a.category;
        row["isBundle"] = a.isBundle;
        row["isWindows"] = a.isWindows;
        row["bundlePath"] = a.bundlePath;
        row["executable"] = a.executablePath;
        rows.append(row);
    }
}

} // namespace

// An app that was just added or removed shows up in search, All Apps and the Dock straight away.
void ShellState::watchAppFolders()
{
    if (!m_appWatcher) {
        m_appRescan = new QTimer(this);
        m_appRescan->setSingleShot(true);
        m_appRescan->setInterval(700); // an app arrives as a burst of file changes
        connect(m_appRescan, &QTimer::timeout, this, [this] {
            watchAppFolders();
            // A scan already running may have started before the last change.
            if (m_appScanPending) m_appRescan->start();
            else reloadKnownApps();
        });
        m_appWatcher = new QFileSystemWatcher(this);
        connect(m_appWatcher, &QFileSystemWatcher::directoryChanged, m_appRescan, qOverload<>(&QTimer::start));
    }
    const QString home = QDir::homePath();
    QDir().mkpath(home + QStringLiteral("/Applications"));
    QStringList folders = {
        QStringLiteral("/Applications"),
        QStringLiteral("/var/Applications"),
        home + QStringLiteral("/Applications"),
        home + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
    };
    folders += QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    folders.removeDuplicates();
    const QStringList watched = m_appWatcher->directories();
    for (const QString &folder : std::as_const(folders)) {
        if (!watched.contains(folder) && QDir(folder).exists()) m_appWatcher->addPath(folder);
    }
}

void ShellState::reloadKnownApps()
{
    auto apply = [this](AppCatalog catalog) {
        m_knownApps = std::move(catalog.apps);
        m_appAliases = std::move(catalog.aliases);
        if (m_appCatalog == catalog.rows) return;
        m_appCatalog = std::move(catalog.rows);
        Q_EMIT appCatalogChanged();
    };
    // The initial Dock configuration needs canonical app IDs before QML loads.
    if (m_appCatalog.isEmpty()) {
        apply(AppCatalog());
        return;
    }
    if (m_appScanPending) return;
    m_appScanPending = true;
    auto *scan = new QFutureWatcher<AppCatalog>(this);
    connect(scan, &QFutureWatcher<AppCatalog>::finished, this, [this, scan, apply] {
        scan->deleteLater();
        m_appScanPending = false;
        apply(scan->future().takeResult());
    });
    scan->setFuture(QtConcurrent::run([] { return AppCatalog(); }));
}

RegisteredAppInfo ShellState::resolveApp(const ShellWindowEntry &win)
{
    const QString canon = canonicalAppId(win.appId);
    if (!canon.isEmpty() && m_knownApps.contains(canon)) {
        return m_knownApps.value(canon);
    }

    // Match by executable basename / Wine .exe process name
    if (canon.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)) {
        RegisteredAppInfo winApp;
        winApp.id = canon;
        QString title = win.title.trimmed();
        winApp.name = !title.isEmpty() ? title : canon;
        winApp.icon = QStringLiteral("application-x-ms-dos-executable");
        winApp.isWindows = true;
        winApp.category = QStringLiteral("Windows Apps");
        return winApp;
    }

    // Fallback by window title or appId
    RegisteredAppInfo fallback;
    fallback.id = !canon.isEmpty() ? canon : QString("unknown.%1").arg(win.pid);
    fallback.name = !win.title.trimmed().isEmpty() ? win.title.trimmed() : (!canon.isEmpty() ? canon : "Application");
    fallback.icon = "application-x-executable";
    return fallback;
}

void ShellState::updateDockItems()
{
    QList<ShellWindowEntry> allWindows = m_winMgr->windows();
    QMap<QString, QList<ShellWindowEntry>> appWindows;

    for (const auto &win : allWindows) {
        // A question box belongs to whatever asked it; it is not an app of its own.
        if (win.appId.contains(QLatin1String("kdialog"), Qt::CaseInsensitive)) continue;
        RegisteredAppInfo app = resolveApp(win);
        appWindows[app.id].append(win);
    }

    QVariantList newItems;
    QSet<QString> processedApps;

    // 1. Pinned apps in exact order
    for (const QString &pinnedId : m_pinnedApps) {
        processedApps.insert(pinnedId);
        QVariantMap item;
        item["id"] = pinnedId;
        item["pinned"] = true;
        item["section"] = QStringLiteral("pinned");

        RegisteredAppInfo app = m_knownApps.value(pinnedId);
        item["name"] = !app.name.isEmpty() ? app.name : pinnedId;
        item["icon"] = !app.icon.isEmpty() ? app.icon : "application-x-executable";

        QList<ShellWindowEntry> wins = appWindows.value(pinnedId);
        item["running"] = !wins.isEmpty();
        item["windowCount"] = wins.size();

        bool active = false;
        QStringList winIds;
        for (const auto &w : wins) {
            winIds.append(w.internalId);
            if (w.active) active = true;
        }
        item["active"] = active;
        item["windowIds"] = winIds;

        newItems.append(item);
    }

    // 2. Recent section (macOS "recent apps"): every running app that is not pinned,
    //    plus the most recently used unpinned apps that have since quit, up to
    //    kMaxRecentApps; older ones drop off. Ordered most recent first.
    auto makeItem = [&](const QString &appId, const QList<ShellWindowEntry> &wins) {
        RegisteredAppInfo app = m_knownApps.contains(appId) ? m_knownApps.value(appId)
                                                            : (wins.isEmpty() ? RegisteredAppInfo() : resolveApp(wins.first()));
        QVariantMap item;
        item["id"] = appId;
        item["name"] = !app.name.isEmpty() ? app.name : appId;
        item["icon"] = !app.icon.isEmpty() ? app.icon : QStringLiteral("application-x-executable");
        item["pinned"] = false;
        item["section"] = QStringLiteral("recent");
        item["running"] = !wins.isEmpty();
        item["windowCount"] = wins.size();
        bool active = false;
        QStringList winIds;
        for (const auto &w : wins) {
            winIds.append(w.internalId);
            if (w.active) active = true;
        }
        item["active"] = active;
        item["windowIds"] = winIds;
        return item;
    };

    QStringList recentOrder;
    for (const QString &id : m_recentApps) {
        if (!processedApps.contains(id)) recentOrder.append(id);
    }
    for (auto it = appWindows.constBegin(); it != appWindows.constEnd(); ++it) {
        if (!it.value().isEmpty() && !processedApps.contains(it.key()) && !recentOrder.contains(it.key()))
            recentOrder.append(it.key());
    }
    int shownQuit = 0;
    int runningRecent = 0;
    for (const QString &id : recentOrder) {
        if (!appWindows.value(id).isEmpty()) ++runningRecent;
    }
    for (const QString &id : recentOrder) {
        const QList<ShellWindowEntry> wins = appWindows.value(id);
        if (wins.isEmpty()) {
            // Quit apps only fill the section up to kMaxRecentApps total.
            if (runningRecent + shownQuit >= kMaxRecentApps || !m_knownApps.contains(id)) continue;
            ++shownQuit;
        }
        processedApps.insert(id);
        newItems.append(makeItem(id, wins));
    }

    m_minimizedWindows.clear();
    QVariantList mins;
    for (const auto &w : allWindows) {
        if (w.minimized) {
            RegisteredAppInfo app = resolveApp(w);
            QVariantMap mw;
            mw["internalId"] = w.internalId;
            mw["title"] = w.title;
            mw["appId"] = app.id;
            mw["appName"] = app.name;
            mw["icon"] = app.icon;
            mins.append(mw);
        }
    }
    m_minimizedWindows = mins;
    m_dockItems = newItems;
    Q_EMIT dockItemsChanged();
}

void ShellState::updateActiveApp()
{
    ShellWindowEntry activeWin = m_winMgr->activeWindow();
    if (!activeWin.internalId.isEmpty()) {
        RegisteredAppInfo app = resolveApp(activeWin);
        m_activeAppName = app.name;
        m_activeAppId = app.id;
        m_activeWindowId = activeWin.internalId;
        m_isFullscreen = activeWin.isFullscreen;
        m_activeMenuService = activeWin.menuService;
        m_activeMenuPath = activeWin.menuObjectPath;

        // Prefer Wayland KWin-forwarded DBusMenu service/path; fall back to X11 windowId registrar
        if (!m_activeMenuService.isEmpty() && !m_activeMenuPath.isEmpty()) {
            m_globalMenus = m_menuReg->fetchLayout(m_activeMenuService, m_activeMenuPath);
        } else {
            uint winId = activeWin.internalId.toUInt();
            if (winId > 0 && m_menuReg->hasMenuForWindow(winId)) {
                m_globalMenus = m_menuReg->fetchLayoutForWindow(winId);
            } else {
                m_globalMenus.clear();
            }
        }
    } else {
        m_activeAppName = "Files";
        m_activeAppId = "org.conjunction.files";
        m_activeWindowId.clear();
        m_activeMenuService.clear();
        m_activeMenuPath.clear();
        m_isFullscreen = false;
        m_globalMenus.clear();
    }

    Q_EMIT activeAppChanged();
    Q_EMIT fullscreenChanged();
    Q_EMIT globalMenusChanged();
}

void ShellState::onWindowListChanged()
{
    updateDockItems();
    updateActiveApp();
}

void ShellState::onActiveWindowChanged(const QString &winId)
{
    const ShellWindowEntry win = m_winMgr->getWindow(winId);
    if (!win.internalId.isEmpty()) {
        const QString appId = resolveApp(win).id;
        if (!appId.isEmpty() && !m_pinnedApps.contains(appId) && m_recentApps.value(0) != appId) {
            m_recentApps.removeAll(appId);
            m_recentApps.prepend(appId);
            while (m_recentApps.size() > 12) m_recentApps.removeLast();
            saveDockConfig();
        }
    }
    updateDockItems();
    updateActiveApp();
}

void ShellState::onMenuUpdated(uint windowId)
{
    if (m_activeWindowId.toUInt() == windowId) {
        updateActiveApp();
    }
}

void ShellState::launchApp(const QString &appId)
{
    qInfo() << "[ShellState] Launching application:" << appId;
    if (m_knownApps.contains(appId)) {
        const auto &info = m_knownApps[appId];
        if (info.isBundle && !info.bundlePath.isEmpty()) {
            launchBundle(info.bundlePath);
            return;
        }
        if (!info.executablePath.isEmpty() && QFile::exists(info.executablePath)) {
            QProcess::startDetached(info.executablePath, QStringList());
            return;
        }
    }
    if (!QProcess::startDetached("conj-open", QStringList() << appId)) {
        QProcess::startDetached(appId, QStringList());
    }
}

void ShellState::focusApp(const QString &appId)
{
    const QString canon = canonicalAppId(appId);
    for (const auto &val : m_dockItems) {
        QVariantMap item = val.toMap();
        if (item["id"].toString() == canon || item["id"].toString() == appId) {
            QStringList winIds = item["windowIds"].toStringList();
            if (!winIds.isEmpty()) {
                int idx = 0;
                if (winIds.size() > 1 && winIds.contains(m_activeWindowId)) {
                    idx = (winIds.indexOf(m_activeWindowId) + 1) % winIds.size();
                } else if (winIds.size() > 1) {
                    idx = m_appCycleIndex.value(canon, 0) % winIds.size();
                }
                m_appCycleIndex[canon] = idx;
                const QString targetId = winIds.at(idx);
                const ShellWindowEntry w = m_winMgr->getWindow(targetId);
                if (w.minimized) {
                    m_winMgr->unminimizeWindow(targetId);
                }
                activateWindow(targetId);
            } else {
                launchApp(canon);
            }
            return;
        }
    }
    launchApp(canon);
}

void ShellState::activateWindow(const QString &windowId)
{
    m_winMgr->activateWindow(windowId);
}

void ShellState::closeWindow(const QString &windowId)
{
    m_winMgr->closeWindow(windowId);
}

void ShellState::triggerMenuAction(int actionId)
{
    if (!m_activeMenuService.isEmpty() && !m_activeMenuPath.isEmpty()) {
        m_menuReg->triggerAction(m_activeMenuService, m_activeMenuPath, actionId);
        return;
    }
    uint winId = m_activeWindowId.toUInt();
    if (winId > 0) {
        m_menuReg->triggerAction(winId, actionId);
    }
}

void ShellState::pinApp(const QString &appId)
{
    if (!m_pinnedApps.contains(appId)) {
        m_pinnedApps.append(appId);
        saveDockConfig();
        updateDockItems();
    }
}

QString ShellState::appIconName(const QString &appId, const QString &icon) const
{
    static const QString dockAssetDir = QStringLiteral("/usr/share/conjunction/assets/icons/dock/");
    auto bundledIcon = [&](const QString &file) -> QString {
        const QString full = dockAssetDir + file;
        return QFile::exists(full) ? full : QString();
    };

    if (appId == QLatin1String("conjunction.launcher")) {
        const QString p = bundledIcon(QStringLiteral("conjunction-launcher.png"));
        if (!p.isEmpty()) return p;
    }
    if (appId == QLatin1String("org.conjunction.files") || appId == QLatin1String("conjunction-files")) {
        const QString p = bundledIcon(QStringLiteral("conjunction-files.png"));
        if (!p.isEmpty()) return p;
        return QString();
    }
    if (appId == QLatin1String("org.kde.plasma-systemmonitor") || appId == QLatin1String("plasma-systemmonitor")
        || icon == QLatin1String("utilities-system-monitor")) {
        const QString p = bundledIcon(QStringLiteral("conjunction-sysmon.png"));
        if (!p.isEmpty()) return p;
    }

    const QString lowerId = appId.toLower();
    const QString lowerIcon = icon.toLower();
    if (lowerId.contains(QStringLiteral("wine")) || lowerId.endsWith(QStringLiteral(".exe"))
        || lowerIcon == QLatin1String("application-x-ms-dos-executable")
        || lowerIcon == QLatin1String("wine") || lowerIcon == QLatin1String("winecfg")) {
        // Keep extracted custom PE icons (absolute PNG paths); replace generic Wine paper icon with studio glass icon.
        if (!icon.startsWith(QLatin1Char('/')) || !QFile::exists(icon)) {
            const QString p = bundledIcon(QStringLiteral("conjunction-windows.png"));
            if (!p.isEmpty()) return p;
        }
    }

    QStringList candidates;
    if (appId == QLatin1String("org.conjunction.terminal"))
        candidates << QStringLiteral("utilities-terminal") << QStringLiteral("org.kde.konsole");
    else if (appId == QLatin1String("org.conjunction.settings"))
        candidates << QStringLiteral("preferences-system") << QStringLiteral("systemsettings");
    else if (appId == QLatin1String("trash"))
        candidates << QStringLiteral("user-trash");
    else if (appId == QLatin1String("trash-full"))
        candidates << QStringLiteral("user-trash-full") << QStringLiteral("user-trash");
    if (!icon.isEmpty()) candidates << icon;
    if (!appId.isEmpty()) candidates << appId;
    for (const QString &c : std::as_const(candidates)) {
        if (c.startsWith(QLatin1Char('/')) ? QFile::exists(c) : QIcon::hasThemeIcon(c))
            return c;
    }
    return QString();
}

void ShellState::moveDockItem(const QString &appId, int toPinnedIndex)
{
    if (appId.isEmpty()) return;
    const int from = m_pinnedApps.indexOf(appId);
    if (from >= 0) m_pinnedApps.removeAt(from);
    m_pinnedApps.insert(qBound(0, toPinnedIndex, int(m_pinnedApps.size())), appId);
    m_recentApps.removeAll(appId);
    saveDockConfig();
    updateDockItems();
}

void ShellState::unpinApp(const QString &appId)
{
    if (m_pinnedApps.removeAll(appId) > 0) {
        // An app taken out of the pinned section drops into Recents, like macOS.
        m_recentApps.removeAll(appId);
        m_recentApps.prepend(appId);
        saveDockConfig();
        updateDockItems();
    }
}

void ShellState::quitApp(const QString &appId)
{
    const QString canon = canonicalAppId(appId);
    for (const auto &val : m_dockItems) {
        QVariantMap item = val.toMap();
        if (item["id"].toString() == canon || item["id"].toString() == appId) {
            QStringList winIds = item["windowIds"].toStringList();
            for (const auto &wId : winIds) {
                closeWindow(wId);
            }
            return;
        }
    }
}

void ShellState::hideApp(const QString &appId)
{
    const QString canon = canonicalAppId(appId);
    for (const auto &val : m_dockItems) {
        QVariantMap item = val.toMap();
        if (item["id"].toString() == canon || item["id"].toString() == appId) {
            QStringList winIds = item["windowIds"].toStringList();
            for (const auto &wId : winIds) {
                minimizeWindow(wId);
            }
            return;
        }
    }
}


void ShellState::simulateWindow(const QString &winId, const QString &title, const QString &appId, bool active)
{
    if (active) {
        m_winMgr->WindowActivated(winId, title, appId, QStringLiteral("1234"), false);
    } else {
        m_winMgr->WindowAdded(winId, title, appId, QStringLiteral("1234"), false);
    }
}

void ShellState::simulateGlobalMenu(const QVariantList &menus)
{
    m_globalMenus = menus;
    Q_EMIT globalMenusChanged();
}

void ShellState::simulateNotification(uint id, const QString &appName, const QString &summary, const QString &body)
{
    QJsonObject obj;
    obj["id"] = (int)id;
    obj["appName"] = appName;
    obj["summary"] = summary;
    obj["body"] = body;
    obj["icon"] = "dialog-information";
    obj["urgency"] = 1;
    obj["actions"] = QJsonArray();
    QJsonDocument doc(obj);
    onNotificationUpdated(id, QString::fromUtf8(doc.toJson(QJsonDocument::Compact)));
}

void ShellState::performSearch(const QString &query)
{
    QString q = query.trimmed().toLower();
    QVariantList results;

    if (q.isEmpty()) {
        QStringList defaultAppIds = {
            "org.conjunction.files",
            "org.mozilla.firefox",
            "org.conjunction.terminal",
            "org.conjunction.settings",
            "org.conjunction.software"
        };
        for (const auto &appId : defaultAppIds) {
            if (m_knownApps.contains(appId)) {
                RegisteredAppInfo app = m_knownApps[appId];
                QVariantMap item;
                item["id"] = app.id;
                item["title"] = app.name;
                item["subtitle"] = "Application • " + app.id;
                item["category"] = "Top Hits";
                item["icon"] = app.icon;
                item["actionData"] = "app:" + app.id;
                results.append(item);
            }
        }
        m_searchResults = results;
        Q_EMIT searchResultsChanged();
        return;
    }

    // 0. Live Calculator Top Hit
    QString calcOut;
    if (evaluateMathExpression(query, calcOut)) {
        QVariantMap calcItem;
        calcItem["id"] = QStringLiteral("calc.result");
        calcItem["title"] = calcOut;
        calcItem["subtitle"] = query.trimmed() + QStringLiteral(" = ") + calcOut + QStringLiteral("  •  Press Enter to copy");
        calcItem["category"] = QStringLiteral("Calculator");
        calcItem["icon"] = QStringLiteral("accessories-calculator");
        calcItem["actionData"] = QStringLiteral("copy:") + calcOut;
        results.append(calcItem);
    }

    // 1. Search Applications (.app bundles + XDG + built-ins)
    for (auto it = m_knownApps.constBegin(); it != m_knownApps.constEnd(); ++it) {
        const auto &app = it.value();
        if (app.name.toLower().contains(q) || app.id.toLower().contains(q)
            || app.packageName.toLower().contains(q) || app.bundlePath.toLower().contains(q)) {
            QVariantMap item;
            item["id"] = app.id;
            item["title"] = app.name;
            item["subtitle"] = app.isWindows ? QStringLiteral("Windows app") : QStringLiteral("App");
            item["category"] = "Apps";
            item["icon"] = app.icon;
            // Paths and identifiers mean nothing to most people; Get Info in Files has them.
            item["previewDetail"] = app.bundlePath.startsWith(QDir::homePath())
                ? QStringLiteral("In your Applications folder") : QString();
            item["actionData"] = app.isBundle ? ("bundle:" + app.bundlePath) : ("app:" + app.id);
            results.append(item);
        }
    }

    // 2. Search Settings & Actions from Canonical Registry
    struct SettingDef { const char *id; const char *title; const char *sub; const char *icon; const char *act; const char *kw; };
    static const SettingDef settingsList[] = {
        {"appearance.mode", "Appearance Mode", "Theme • Switch between Light and Dark desktop themes", "preferences-desktop-theme", "settings://appearance?setting=appearance.mode", "dark light theme mode night color"},
        {"appearance.accent", "Accent Color", "Theme • System highlight and focus tint color", "preferences-desktop-theme", "settings://appearance?setting=appearance.accent", "accent tint highlight color blue"},
        {"dock.magnification", "Dock Magnification", "Dock • Magnify Dock icons on pointer hover", "preferences-desktop", "settings://dock?setting=dock.magnification", "dock magnification zoom hover scale"},
        {"dock.size", "Dock Size", "Dock • Base height and icon scale of the desktop Dock", "preferences-desktop", "settings://dock?setting=dock.size", "dock size icons height bar"},
        {"dock.magnificationScale", "Magnification Scale", "Dock • Maximum scale multiplier for hovered Dock icons", "preferences-desktop", "settings://dock?setting=dock.magnificationScale", "dock zoom scale max magnification"},
        {"displays.scale", "Display Scale", "Scale & Resolution • User interface scaling factor for displays", "video-display", "settings://displays?setting=displays.scale", "screen scale monitor resolution hidpi zoom"},
        {"sound.volume", "Output Volume", "Output • Main speaker and headphone output volume", "audio-volume-high", "settings://sound?setting=sound.volume", "sound volume speaker audio loudness"},
        {"sound.muted", "Mute Sound", "Output • Mute all audio output", "audio-volume-muted", "settings://sound?setting=sound.muted", "mute sound silence audio"},
        {"network.wifi.enabled", "Wi-Fi", "Wi-Fi • Enable or disable wireless networking", "network-wireless", "settings://network?setting=network.wifi.enabled", "wifi wireless network internet ssid hotspot"},
        {"bluetooth.enabled", "Bluetooth", "Bluetooth Adapter • Enable or disable Bluetooth wireless adapter", "bluetooth", "settings://bluetooth?setting=bluetooth.enabled", "bluetooth wireless pair devices mouse keyboard"},
        {"desktop.wallpaper", "Desktop Background", "Wallpaper • Wallpaper image and desktop style", "preferences-desktop-wallpaper", "settings://dock?setting=desktop.wallpaper", "wallpaper background desktop picture"},
        {"general.about", "About Conjunction", "System • OS, kernel, specs, and memory", "help-about", "settings://about", "about system kernel cpu ram specs info version"},
        {"settings.appearance", "Appearance & Theme", "Appearance • Dark mode, light mode, and accent colors", "preferences-desktop-theme", "settings://appearance", "theme dark light appearance"},
        {"settings.dock", "Desktop & Dock", "Dock • Dock size, magnification, and auto-hide", "preferences-desktop", "settings://dock", "dock desktop magnification autohide"},
        {"settings.display", "Displays & Brightness", "Displays • Resolution, refresh rate, scaling", "video-display", "settings://displays", "screen monitor resolution brightness displays"},
        {"settings.sound", "Sound & Audio", "Sound • Output volume, audio devices", "audio-volume-high", "settings://sound", "audio volume speakers sound"},
        {"settings.network", "Wi-Fi & Network", "Network • Wireless connections, Ethernet", "network-wireless", "settings://network", "wifi wireless network internet"},
        {"settings.bluetooth", "Bluetooth", "Bluetooth • Connected devices and wireless pairing", "bluetooth", "settings://bluetooth", "bluetooth wireless pair devices"},
        {"settings.windows", "Windows Apps & Compatibility", "Windows • Wine, DXVK, VKD3D-Proton, NTSYNC, Prefixes", "application-x-ms-dos-executable", "settings://windows", "windows exe msi wine dxvk vkd3d proton ntsync gaming compatibility"},
        {"action.forcequit", "Force Quit Applications", "End unresponsive apps (⌘⌥⎋)", "process-stop", "action:forcequit", "force quit kill end process task manager"},
        {"action.screenshot", "Take Screenshot", "Capture screen to ~/Pictures/Screenshots", "spectacle", "action:screenshot", "screenshot capture screen snap"},
        {"action.lock", "Lock Screen", "Lock session (Ctrl+Alt+L)", "system-lock-screen", "action:lock", "lock screen session"},
        {"action.logout", "Log Out", "Log out current user", "system-log-out", "action:logout", "logout exit sign out"},
        {"action.restart", "Restart Computer", "Reboot system", "system-reboot", "action:restart", "restart reboot"},
        {"action.shutdown", "Shut Down", "Power off system", "system-shutdown", "action:shutdown", "shutdown power off"},
        {"action.overview", "Mission Control / Overview", "Show all open windows", "view-paged", "action:overview", "overview mission control expose windows"}
    };

    for (const auto &s : settingsList) {
        QString titleStr = QString::fromUtf8(s.title);
        QString kwStr = QString::fromUtf8(s.kw);
        if (titleStr.toLower().contains(q) || kwStr.contains(q)) {
            QVariantMap item;
            item["id"] = QString::fromUtf8(s.id);
            item["title"] = titleStr;
            item["subtitle"] = QString::fromUtf8(s.sub);
            item["category"] = "Settings & Actions";
            item["icon"] = QString::fromUtf8(s.icon);
            item["actionData"] = QString::fromUtf8(s.act);
            results.append(item);
        }
    }

    // 3. Search Bounded Files in Home
    QString home = QDir::homePath();
    QStringList searchDirs = { home + "/Documents", home + "/Downloads", home + "/Desktop" };
    int fileCount = 0;
    for (const auto &dirPath : searchDirs) {
        if (fileCount >= 5) break;
        QDir dir(dirPath);
        if (dir.exists()) {
            QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
            for (const auto &fi : entries) {
                if (fileCount >= 5) break;
                if (fi.fileName().toLower().contains(q)) {
                    QVariantMap item;
                    item["id"] = fi.absoluteFilePath();
                    item["title"] = fi.fileName();
                    item["subtitle"] = fi.absolutePath();
                    item["category"] = "Files";
                    item["icon"] = "text-x-generic";
                    item["actionData"] = "file:" + fi.absoluteFilePath();
                    results.append(item);
                    fileCount++;
                }
            }
        }
    }

    // 4. Always offer searching the unified Software Store for non-empty queries
    {
        QVariantMap swItem;
        swItem["id"] = QStringLiteral("software.search");
        swItem["title"] = QStringLiteral("Find \"%1\" in Software").arg(query.trimmed());
        swItem["subtitle"] = QStringLiteral("Look for apps and games to install");
        swItem["category"] = QStringLiteral("Software");
        swItem["icon"] = QStringLiteral("conjunction-software");
        swItem["actionData"] = QStringLiteral("software:") + query.trimmed();
        results.append(swItem);
    }

    m_searchResults = results;
    Q_EMIT searchResultsChanged();
}

void ShellState::activateSearchResult(int index)
{
    if (index < 0 || index >= m_searchResults.size()) return;
    QVariantMap item = m_searchResults[index].toMap();
    QString actionData = item["actionData"].toString();
    setSpotlightVisible(false);

    if (actionData.startsWith("copy:")) {
        if (QClipboard *cb = QGuiApplication::clipboard()) {
            cb->setText(actionData.mid(5));
        }
    } else if (actionData.startsWith("bundle:")) {
        launchBundle(actionData.mid(7));
    } else if (actionData.startsWith("app:")) {
        QString appId = actionData.mid(4);
        focusApp(appId);
    } else if (actionData.startsWith("settings://") || actionData.startsWith("settings:")) {
        QString url = actionData;
        if (url.startsWith("settings:") && !url.startsWith("settings://")) {
            url = "settings://" + url.mid(9);
        }
        QProcess::startDetached("conjunction-settings", QStringList() << "--url" << url);
    } else if (actionData.startsWith("action:")) {
        QString act = actionData.mid(7);
        if (act == "overview") {
            toggleOverview();
        } else if (act == "forcequit") {
            toggleForceQuit();
        } else if (act == "screenshot") {
            captureScreenshot(QStringLiteral("fullscreen"));
        } else {
            requestSystemAction(act);
        }
    } else if (actionData.startsWith("software:")) {
        QProcess::startDetached(QStringLiteral("conjunction-software"),
                                QStringList{QStringLiteral("--search"), actionData.mid(9)});
    } else if (actionData.startsWith("file:")) {
        QString path = actionData.mid(5);
        openPath(path);
    }
}

// ==================== Phase 7A Additions ====================

bool ShellState::notificationCenterVisible() const { return m_notificationCenterVisible; }
void ShellState::setNotificationCenterVisible(bool visible)
{
    if (m_notificationCenterVisible != visible) {
        m_notificationCenterVisible = visible;
        if (visible) {
            setControlCenterVisible(false);
            setSpotlightVisible(false);
            onNotificationHistoryChanged();
        }
        Q_EMIT notificationCenterVisibleChanged();
    }
}

QVariantList ShellState::activeBanners() const { return m_activeBanners; }
QVariantList ShellState::notificationHistory() const { return m_notificationHistory; }

bool ShellState::reducedMotion() const { return m_reducedMotion; }
void ShellState::setReducedMotion(bool rm)
{
    if (m_reducedMotion != rm) {
        m_reducedMotion = rm;
        saveSetting("accessibility.reducedMotion", rm);
        syncPortalAppearance();
        Q_EMIT reducedMotionChanged();
    }
}

void ShellState::toggleNotificationCenter()
{
    setNotificationCenterVisible(!m_notificationCenterVisible);
}

void ShellState::dismissNotification(uint id)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("/org/conjunction/Notifications"),
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("Dismiss")
    );
    msg << id;
    QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);

    onNotificationRemoved(id);
}

void ShellState::invokeNotificationAction(uint id, const QString &actionKey)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("/org/conjunction/Notifications"),
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("TriggerAction")
    );
    msg << id << actionKey;
    QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);

    onNotificationRemoved(id);
}

void ShellState::clearNotificationHistory()
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("/org/conjunction/Notifications"),
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("ClearAll")
    );
    QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);

    ++m_historyRequest;
    m_activeBanners.clear();
    m_notificationHistory.clear();
    Q_EMIT activeBannersChanged();
    Q_EMIT notificationHistoryChanged();
}

void ShellState::lockScreen()
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.ScreenSaver"),
        QStringLiteral("/ScreenSaver"),
        QStringLiteral("org.freedesktop.ScreenSaver"),
        QStringLiteral("Lock")
    );
    QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
    Q_EMIT systemActionTriggered("lock");
}

void ShellState::suspendSession()
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"),
        QStringLiteral("Suspend")
    );
    call << true;
    QDBusConnection::systemBus().call(call, QDBus::NoBlock);
    Q_EMIT systemActionTriggered("suspend");
}

void ShellState::restartSystem()
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"),
        QStringLiteral("Reboot")
    );
    call << true;
    QDBusConnection::systemBus().call(call, QDBus::NoBlock);
    Q_EMIT systemActionTriggered("restart");
}

void ShellState::shutdownSystem()
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"),
        QStringLiteral("PowerOff")
    );
    call << true;
    QDBusConnection::systemBus().call(call, QDBus::NoBlock);
    Q_EMIT systemActionTriggered("shutdown");
}

void ShellState::logoutSession()
{
    Q_EMIT systemActionTriggered("logout");

    // Inside a Plasma session ksmserver owns logout. The Conjunction session has no
    // ksmserver: conjunction-session-init keeps KWin alive for exactly as long as
    // conjunction-session.target is active, so stopping the target logs out.
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (bus && bus->isServiceRegistered(QStringLiteral("org.kde.ksmserver"))) {
        QDBusMessage call = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.ksmserver"),
            QStringLiteral("/KSMServer"),
            QStringLiteral("org.kde.KSMServerInterface"),
            QStringLiteral("logout")
        );
        call << 0 << 0 << 0;
        QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
        return;
    }
    QProcess::startDetached(QStringLiteral("systemctl"),
                            {QStringLiteral("--user"), QStringLiteral("stop"),
                             QStringLiteral("conjunction-session.target")});
}

void ShellState::requestSystemAction(const QString &action)
{
    if (action == "lock") lockScreen();
    else if (action == "suspend" || action == "sleep") suspendSession();
    else if (action == "restart" || action == "reboot") restartSystem();
    else if (action.startsWith("restartInto:")) restartInto(action.section(QLatin1Char(':'), 1));
    else if (action == "shutdown" || action == "poweroff") shutdownSystem();
    else if (action == "logout") logoutSession();
}

bool ShellState::canSuspend() const
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"),
        QStringLiteral("CanSuspend")
    );
    QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 500);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        return reply.arguments().at(0).toString() == QStringLiteral("yes");
    }
    return true;
}

bool ShellState::canReboot() const
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"),
        QStringLiteral("CanReboot")
    );
    QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 500);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        return reply.arguments().at(0).toString() == QStringLiteral("yes");
    }
    return true;
}

bool ShellState::canPowerOff() const
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"),
        QStringLiteral("CanPowerOff")
    );
    QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 500);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        return reply.arguments().at(0).toString() == QStringLiteral("yes");
    }
    return true;
}

QVariantList ShellState::checkInhibitors() const
{
    QVariantList list;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"),
        QStringLiteral("ListInhibitors")
    );
    QDBusMessage reply = QDBusConnection::systemBus().call(msg, QDBus::Block, 500);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        const QDBusArgument arg = reply.arguments().at(0).value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            arg.beginStructure();
            QString what, who, why, mode;
            uint uid, pid;
            arg >> what >> who >> why >> mode >> uid >> pid;
            arg.endStructure();
            QVariantMap item;
            item["what"] = what;
            item["who"] = who;
            item["why"] = why;
            item["mode"] = mode;
            item["uid"] = uid;
            item["pid"] = pid;
            list.append(item);
        }
        arg.endArray();
    }
    return list;
}

void ShellState::initNotificationService()
{
    QDBusConnection session = QDBusConnection::sessionBus();
    session.connect(
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("/org/conjunction/Notifications"),
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("NotificationAdded"),
        this,
        SLOT(onNotificationUpdated(uint,QString))
    );
    session.connect(
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("/org/conjunction/Notifications"),
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("NotificationUpdated"),
        this,
        SLOT(onNotificationUpdated(uint,QString))
    );
    session.connect(
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("/org/conjunction/Notifications"),
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("NotificationRemoved"),
        this,
        SLOT(onNotificationRemoved(uint))
    );
    session.connect(
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("/org/conjunction/Notifications"),
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("HistoryChanged"),
        this,
        SLOT(onNotificationHistoryChanged())
    );

    fetchNotifications();
}

void ShellState::fetchNotifications()
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("/org/conjunction/Notifications"),
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("GetActiveBannersJson")
    );
    QDBusMessage reply = QDBusConnection::sessionBus().call(msg, QDBus::Block, 500);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        QString json = reply.arguments().at(0).toString();
        QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
        if (doc.isArray()) {
            QVariantList list;
            for (const auto &val : doc.array()) {
                list.append(val.toObject().toVariantMap());
            }
            m_activeBanners = list;
            Q_EMIT activeBannersChanged();
        }
    }

    onNotificationHistoryChanged();
}

void ShellState::onNotificationUpdated(uint id, const QString &json)
{
    const auto doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject()) return;
    const auto item = doc.object().toVariantMap();
    // A replacement can change urgency or arrive after Do Not Disturb changes.
    if (!item.value("bannerVisible", true).toBool()) {
        onNotificationRemoved(id);
        return;
    }
    for (auto &banner : m_activeBanners) {
        if (banner.toMap().value("id").toUInt() == id) {
            banner = item;
            Q_EMIT activeBannersChanged();
            return;
        }
    }
    m_activeBanners.append(item);
    Q_EMIT activeBannersChanged();
    // The daemon emits HistoryChanged separately for additions and updates.
}

void ShellState::onNotificationRemoved(uint id)
{
    for (int i = 0; i < m_activeBanners.size(); ++i) {
        if (m_activeBanners[i].toMap().value("id").toUInt() == id) {
            m_activeBanners.removeAt(i);
            Q_EMIT activeBannersChanged();
            break;
        }
    }
}

void ShellState::onNotificationHistoryChanged()
{
    // Refresh the cache without delaying the slide or reintroducing cleared rows.
    const auto request = ++m_historyRequest;
    const auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("/org/conjunction/Notifications"),
        QStringLiteral("org.conjunction.Notifications"),
        QStringLiteral("GetHistoryJson")
    );
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 1500), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, request](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        if (request != m_historyRequest) return;
        const QDBusPendingReply<QString> reply = *call;
        if (reply.isError()) return;
        const auto doc = QJsonDocument::fromJson(reply.value().toUtf8());
        if (!doc.isArray()) return;
        const auto list = doc.array().toVariantList();
        if (m_notificationHistory == list) return;
        m_notificationHistory = list;
        Q_EMIT notificationHistoryChanged();
    });
}

void ShellState::syncPortalAppearance()
{
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    QDir().mkpath(configDir);

    // 1. Write clean ~/.config/kdeglobals WITHOUT Qt's broken [%General] section
    writeCleanKdeGlobals(configDir + QStringLiteral("/kdeglobals"), m_isDark, m_reducedMotion);

    // 2. Sync GTK 3 & GTK 4 settings.ini + gtk.css (MacTahoe theme + macOS traffic lights + Bibata cursor)
    const bool hasMacTahoe = QDir(QStringLiteral("/usr/share/themes/MacTahoe-Dark")).exists();
    const QString gtkTheme = hasMacTahoe
        ? (m_isDark ? QStringLiteral("MacTahoe-Dark") : QStringLiteral("MacTahoe-Light"))
        : (m_isDark ? QStringLiteral("Adwaita-dark") : QStringLiteral("Adwaita"));
    const QString iconTheme = m_isDark ? QStringLiteral("MacTahoe-dark") : QStringLiteral("MacTahoe-light");
    const QString gtkIni = QStringLiteral(
        "[Settings]\n"
        "gtk-application-prefer-dark-theme=%1\n"
        "gtk-theme-name=%2\n"
        "gtk-icon-theme-name=%3\n"
        "gtk-font-name=Inter 10\n"
        "gtk-cursor-theme-name=Bibata-Modern-Classic\n"
        "gtk-cursor-theme-size=24\n"
        "gtk-decoration-layout=close,minimize,maximize:\n"
        "gtk-enable-animations=%4\n"
        "gtk-overlay-scrolling=1\n"
    ).arg(m_isDark ? QStringLiteral("1") : QStringLiteral("0"),
          gtkTheme,
          iconTheme,
          m_reducedMotion ? QStringLiteral("0") : QStringLiteral("1"));

    for (const QString &ver : {QStringLiteral("gtk-3.0"), QStringLiteral("gtk-4.0")}) {
        const QString dir = configDir + QLatin1Char('/') + ver;
        QDir().mkpath(dir);
        QFile f(dir + QStringLiteral("/settings.ini"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            f.write(gtkIni.toUtf8());
        }
        const QString sysCss = QStringLiteral("/etc/") + ver + QStringLiteral("/gtk.css");
        const QString userCss = dir + QStringLiteral("/gtk.css");
        if (QFile::exists(sysCss)) {
            QFile uf(userCss);
            if (uf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                uf.write(QStringLiteral("@import url(\"file://%1\");\n").arg(sysCss).toUtf8());
            }
        }
    }

    // 3. Sync gsettings for XDG Desktop Portal / Firefox / GTK4 live theme switching
    const QString colorScheme = m_isDark ? QStringLiteral("prefer-dark") : QStringLiteral("prefer-light");
    QProcess::startDetached(QStringLiteral("gsettings"), {QStringLiteral("set"), QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("color-scheme"), colorScheme});
    QProcess::startDetached(QStringLiteral("gsettings"), {QStringLiteral("set"), QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("gtk-theme"), gtkTheme});
    QProcess::startDetached(QStringLiteral("gsettings"), {QStringLiteral("set"), QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("icon-theme"), iconTheme});
    QProcess::startDetached(QStringLiteral("gsettings"), {QStringLiteral("set"), QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("cursor-theme"), QStringLiteral("Bibata-Modern-Classic")});
    QProcess::startDetached(QStringLiteral("gsettings"), {QStringLiteral("set"), QStringLiteral("org.gnome.desktop.wm.preferences"), QStringLiteral("button-layout"), QStringLiteral("close,minimize,maximize:")});

    // 4. Sync KWin motion settings
    const QString kwinrcPath = configDir + QStringLiteral("/kwinrc");
    QSettings kwin(kwinrcPath, QSettings::IniFormat);
    kwin.beginGroup("Windows");
    kwin.setValue("AnimationSpeed", m_reducedMotion ? 0 : 3);
    kwin.endGroup();
    kwin.beginGroup("Effect-conjunctionmotion");
    kwin.setValue("MinimizeEffect", m_minimizeEffect);
    kwin.setValue("ReduceMotion", m_reducedMotion);
    kwin.endGroup();
    kwin.sync();

    // 5. Notify KDE/Qt6 apps (System Monitor, Discover, Dolphin) + KWin immediately via D-Bus
    QDBusMessage paletteSig = QDBusMessage::createSignal(
        QStringLiteral("/KGlobalSettings"),
        QStringLiteral("org.kde.KGlobalSettings"),
        QStringLiteral("notifyChange"));
    paletteSig << 0 << 0; // PaletteChanged
    QDBusConnection::sessionBus().send(paletteSig);

    QDBusMessage iconSig = QDBusMessage::createSignal(
        QStringLiteral("/KGlobalSettings"),
        QStringLiteral("org.kde.KGlobalSettings"),
        QStringLiteral("notifyChange"));
    iconSig << 4 << 0; // IconChanged
    QDBusConnection::sessionBus().send(iconSig);

    // 6. Sync Wine AppsUseLightTheme asynchronously (never blocks shell!)
    syncWineThemeAsync();
}

void ShellState::syncWineThemeAsync()
{
    const QString mode = m_isDark ? QStringLiteral("dark") : QStringLiteral("light");
    const QString wineDir = QDir::homePath() + QStringLiteral("/.local/share/conjunction/wine/default");
    if (QDir(wineDir).exists()) {
        QProcess::startDetached(QStringLiteral("conj-open"), {QStringLiteral("--sync-theme"), mode});
    }
}

QVariantList ShellState::minimizedWindows() const { return m_minimizedWindows; }
QVariantList ShellState::mountedVolumes() const { return m_mountedVolumes; }
QVariantList ShellState::appCatalog() const { return m_appCatalog; }

QString ShellState::accentColor() const { return m_accentColor; }
void ShellState::setAccentColor(const QString &accent)
{
    if (m_accentColor != accent && !accent.isEmpty()) {
        m_accentColor = accent;
        saveSetting("appearance.accent", accent);
        Q_EMIT accentColorChanged();
    }
}

QString ShellState::desktopWallpaper() const { return m_desktopWallpaper; }
void ShellState::setDesktopWallpaper(const QString &wallpaper)
{
    if (m_desktopWallpaper != wallpaper && !wallpaper.isEmpty()) {
        m_desktopWallpaper = wallpaper;
        saveSetting("desktop.wallpaper", wallpaper);
        Q_EMIT desktopWallpaperChanged();
    }
}

bool ShellState::notchBar() const { return m_notchBar; }
void ShellState::setNotchBar(bool notch)
{
    if (m_notchBar != notch) {
        m_notchBar = notch;
        saveSetting("topbar.notch", notch);
        Q_EMIT notchBarChanged();
    }
}

QVariantList ShellState::otherSystems() const
{
    QVariantList list;
    if (!m_windowsBootMenuEnabled) return list;
    for (const QVariant &os : m_otherSystems) {
        // "Restart into Windows" already covers this one; don't list it twice.
        if (os.toMap().value(QStringLiteral("entry")).toString() != m_windowsBootEntry) list.append(os);
    }
    return list;
}

bool ShellState::windowsDualBootAvailable() const
{
    return m_windowsBootMenuEnabled && !m_windowsBootEntry.isEmpty();
}

// Runs in the background; the menu item stays hidden until (and unless) Windows is found.
void ShellState::probeWindowsDualBoot()
{
    if (!QDir(QStringLiteral("/sys/firmware/efi")).exists()) return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        if (status != QProcess::NormalExit || code != 0) return;
        m_windowsBootEntry = QJsonDocument::fromJson(p->readAllStandardOutput())
                                 .object().value(QLatin1String("windows_entry")).toString();
        if (m_windowsBootEntry.isEmpty()) return;
        Q_EMIT windowsDualBootChanged();
        Q_EMIT otherSystemsChanged();
    });
    connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
    p->start(QStringLiteral("/usr/bin/conj-dualboot"), {QStringLiteral("status")});
}

void ShellState::restartIntoWindows()
{
    if (!windowsDualBootAvailable()) return;
    // The helper asks for confirmation, sets a one-time BootNext and restarts.
    QProcess::startDetached(QStringLiteral("/usr/bin/conj-reboot-windows"), {QStringLiteral("--confirm")});
    Q_EMIT systemActionTriggered("restartIntoWindows");
}

// Windows, another Linux, macOS...: whatever the firmware can start besides Conjunction.
void ShellState::probeOtherSystems()
{
    if (!QDir(QStringLiteral("/sys/firmware/efi")).exists()) return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        p->deleteLater();
        if (code != 0) return;
        m_otherSystems = QJsonDocument::fromJson(p->readAllStandardOutput()).array().toVariantList();
        Q_EMIT otherSystemsChanged();
    });
    connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
    p->start(QStringLiteral("/usr/bin/conj-dualboot"), {QStringLiteral("others")});
}

void ShellState::restartInto(const QString &entry)
{
    QProcess::startDetached(QStringLiteral("pkexec"), {QStringLiteral("/usr/bin/conj-reboot-to"), entry});
    Q_EMIT systemActionTriggered("restartInto");
}

bool ShellState::quickLookVisible() const { return m_quickLookVisible; }
void ShellState::setQuickLookVisible(bool visible)
{
    if (m_quickLookVisible != visible) {
        m_quickLookVisible = visible;
        Q_EMIT quickLookChanged();
    }
}
QString ShellState::quickLookTitle() const { return m_quickLookTitle; }
QString ShellState::quickLookSubtitle() const { return m_quickLookSubtitle; }
QString ShellState::quickLookBody() const { return m_quickLookBody; }
QString ShellState::quickLookIcon() const { return m_quickLookIcon; }

void ShellState::openQuickLook(int index)
{
    if (index < 0 || index >= m_searchResults.size()) return;
    QVariantMap item = m_searchResults[index].toMap();
    m_quickLookTitle = item.value("title").toString();
    m_quickLookSubtitle = item.value("subtitle").toString();
    m_quickLookIcon = item.value("icon").toString();
    QString detail = item.value("previewDetail").toString();
    if (detail.isEmpty() && item.value("actionData").toString().startsWith("file:")) {
        QString fp = item.value("actionData").toString().mid(5);
        QFileInfo fi(fp);
        detail = QStringLiteral("Path: %1\nSize: %2 bytes\nModified: %3")
                     .arg(fp)
                     .arg(fi.size())
                     .arg(fi.lastModified().toString(Qt::ISODate));
        if (fi.size() > 0 && fi.size() < 65536) {
            QFile f(fp);
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                detail += QStringLiteral("\n\n") + QString::fromUtf8(f.read(600));
            }
        }
    }
    m_quickLookBody = detail.isEmpty() ? m_quickLookSubtitle : detail;
    m_quickLookVisible = true;
    Q_EMIT quickLookChanged();
}

void ShellState::closeQuickLook()
{
    setQuickLookVisible(false);
}

bool ShellState::appLauncherVisible() const { return m_appLauncherVisible; }
void ShellState::setAppLauncherVisible(bool visible)
{
    if (m_appLauncherVisible != visible) {
        m_appLauncherVisible = visible;
        if (visible) {
            setControlCenterVisible(false);
            setNotificationCenterVisible(false);
            setSpotlightVisible(false);
            reloadKnownApps();
        }
        Q_EMIT appLauncherVisibleChanged();
    }
}
void ShellState::toggleAppLauncher()
{
    setAppLauncherVisible(!m_appLauncherVisible);
}

bool ShellState::quickNoteVisible() const { return m_quickNoteVisible; }
void ShellState::setQuickNoteVisible(bool visible)
{
    if (m_quickNoteVisible != visible) {
        m_quickNoteVisible = visible;
        Q_EMIT quickNoteVisibleChanged();
    }
}
void ShellState::toggleQuickNote() { setQuickNoteVisible(!m_quickNoteVisible); }
void ShellState::triggerQuickNote() { setQuickNoteVisible(true); }

QString ShellState::quickNoteText() const { return m_quickNoteText; }
void ShellState::setQuickNoteText(const QString &text)
{
    if (m_quickNoteText != text) {
        m_quickNoteText = text;
        saveQuickNote();
        Q_EMIT quickNoteTextChanged();
    }
}

void ShellState::loadQuickNote()
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                         + QStringLiteral("/conjunction/quicknote.md");
    QFile f(path);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_quickNoteText = QString::fromUtf8(f.readAll());
    } else {
        m_quickNoteText = QStringLiteral("Quick Note\n- Press Bottom-Right hot corner to toggle\n");
    }
}

void ShellState::saveQuickNote()
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                         + QStringLiteral("/conjunction/quicknote.md");
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        f.write(m_quickNoteText.toUtf8());
    }
}

bool ShellState::appSwitcherVisible() const { return m_appSwitcherVisible; }
void ShellState::setAppSwitcherVisible(bool visible)
{
    if (m_appSwitcherVisible != visible) {
        m_appSwitcherVisible = visible;
        Q_EMIT appSwitcherChanged();
    }
}
int ShellState::appSwitcherIndex() const { return m_appSwitcherIndex; }
void ShellState::setAppSwitcherIndex(int idx)
{
    if (m_appSwitcherIndex != idx) {
        m_appSwitcherIndex = idx;
        Q_EMIT appSwitcherChanged();
    }
}
void ShellState::showAppSwitcher(bool reverse)
{
    const int count = qMax(1, int(m_dockItems.size()));
    if (!m_appSwitcherVisible) {
        m_appSwitcherIndex = (count > 1) ? 1 : 0;
        m_appSwitcherVisible = true;
    } else {
        m_appSwitcherIndex = (m_appSwitcherIndex + (reverse ? -1 : 1) + count) % count;
    }
    Q_EMIT appSwitcherChanged();
}
void ShellState::commitAppSwitcher()
{
    if (m_appSwitcherIndex >= 0 && m_appSwitcherIndex < m_dockItems.size()) {
        QString id = m_dockItems[m_appSwitcherIndex].toMap().value("id").toString();
        focusApp(id);
    }
    setAppSwitcherVisible(false);
}
void ShellState::dismissAppSwitcher() { setAppSwitcherVisible(false); }

bool ShellState::nearbyShareEnabled() const { return m_nearbyShareEnabled; }
void ShellState::setNearbyShareEnabled(bool enabled)
{
    if (m_nearbyShareEnabled != enabled) {
        m_nearbyShareEnabled = enabled;
        Q_EMIT nearbyShareChanged();
    }
}
void ShellState::toggleNearbyShare() { setNearbyShareEnabled(!m_nearbyShareEnabled); }

bool ShellState::stageManagerEnabled() const { return m_stageManagerEnabled; }
void ShellState::setStageManagerEnabled(bool enabled)
{
    if (m_stageManagerEnabled != enabled) {
        m_stageManagerEnabled = enabled;
        Q_EMIT stageManagerChanged();
    }
}
void ShellState::toggleStageManager() { setStageManagerEnabled(!m_stageManagerEnabled); }

bool ShellState::nightShiftEnabled() const { return m_nightShiftEnabled; }
void ShellState::setNightShiftEnabled(bool enabled)
{
    if (m_nightShiftEnabled != enabled) {
        m_nightShiftEnabled = enabled;
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin.NightLight"),
            QStringLiteral("/org/kde/KWin/NightLight"),
            QStringLiteral("org.kde.KWin.NightLight"),
            QStringLiteral("preview"));
        msg << static_cast<uint>(enabled ? 3800 : 6500);
        QDBusConnection::sessionBus().asyncCall(msg);
        Q_EMIT nightShiftChanged();
    }
}
void ShellState::toggleNightShift() { setNightShiftEnabled(!m_nightShiftEnabled); }

int ShellState::dockTileSize() const { return m_dockTileSize; }
void ShellState::setDockTileSize(int size)
{
    size = qBound(16, size, 128);
    if (m_dockTileSize != size) {
        m_dockTileSize = size;
        saveSetting("dock.size", size);
        Q_EMIT dockTileSizeChanged();
    }
}

bool ShellState::dockAutoHide() const { return m_dockAutoHide; }
void ShellState::setDockAutoHide(bool autoHide)
{
    if (m_dockAutoHide != autoHide) {
        m_dockAutoHide = autoHide;
        saveSetting("dock.autoHide", autoHide);
        Q_EMIT dockAutoHideChanged();
    }
}

QString ShellState::minimizeEffect() const { return m_minimizeEffect; }
void ShellState::setMinimizeEffect(const QString &effect)
{
    QString clean = (effect == "scale") ? QStringLiteral("scale") : QStringLiteral("genie");
    if (m_minimizeEffect != clean) {
        m_minimizeEffect = clean;
        saveSetting("dock.minimizeEffect", clean);
        syncPortalAppearance();
        Q_EMIT minimizeEffectChanged();
    }
}

bool ShellState::isDraggingDockItem() const { return m_isDraggingDockItem; }
QString ShellState::draggingItemType() const { return m_draggingItemType; }
QString ShellState::draggingItemId() const { return m_draggingItemId; }
void ShellState::setDraggingDockItem(bool dragging, const QString &type, const QString &id)
{
    m_isDraggingDockItem = dragging;
    m_draggingItemType = type;
    m_draggingItemId = id;
    Q_EMIT draggingDockItemChanged();
}

bool ShellState::reduceTransparency() const { return m_reduceTransparency; }
void ShellState::setReduceTransparency(bool rt)
{
    if (m_reduceTransparency != rt) {
        m_reduceTransparency = rt;
        saveSetting("accessibility.reduceTransparency", rt);
        Q_EMIT reduceTransparencyChanged();
    }
}

bool ShellState::increaseContrast() const { return m_increaseContrast; }
void ShellState::setIncreaseContrast(bool ic)
{
    if (m_increaseContrast != ic) {
        m_increaseContrast = ic;
        saveSetting("accessibility.increaseContrast", ic);
        Q_EMIT increaseContrastChanged();
    }
}

bool ShellState::liteMode() const { return m_liteMode; }
void ShellState::setLiteMode(bool on)
{
    if (m_liteMode == on) return;
    m_liteMode = on;
    saveSetting("performance.liteMode", on);
    applyLiteMode();
    Q_EMIT liteModeChanged();
}

// The window manager's glass effect works on every frame. Without it the panels are drawn solid.
void ShellState::applyLiteMode()
{
    QSettings kwin(QDir::homePath() + QStringLiteral("/.config/kwinrc"), QSettings::IniFormat);
    const QString key = QStringLiteral("Plugins/conjunctionglassEnabled");
    if (kwin.value(key, true).toBool() == !m_liteMode) return;
    kwin.setValue(key, !m_liteMode);
    kwin.sync();
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"),
        QStringLiteral("org.kde.kwin.Effects"), m_liteMode ? QStringLiteral("unloadEffect") : QStringLiteral("loadEffect"));
    call << QStringLiteral("conjunctionglass");
    QDBusConnection::sessionBus().asyncCall(call);
}

bool ShellState::layerShellMode() const { return m_layerShellMode; }
void ShellState::setLayerShellMode(bool enabled)
{
    if (m_layerShellMode != enabled) {
        m_layerShellMode = enabled;
        Q_EMIT layerShellModeChanged();
    }
}

// Region changes and snapshots run on the GUI thread or while it is blocked
// for synchronization. A swap on the render thread can race a GUI unmap, so
// cancellation and submission of the legacy D-Bus message share one lock.
struct ShellGlassFrame {
    QMap<QString, ShellGlassRect> regions;
    bool dirty = true;
    bool native = false;
    QMutex mutex;
    QDBusMessage pending;
    QDBusMessage message(const QString &tag) const;
};

std::shared_ptr<ShellGlassFrame> ShellState::glassFrame(const QString &tag)
{
    auto &frame = m_glassFrames[tag];
    if (!frame) frame = std::make_shared<ShellGlassFrame>();
    return frame;
}

void ShellState::bindLayerShell(QObject *windowObj, const QString &role, int exclusiveZone)
{
#ifdef HAVE_LAYERSHELLQT
    auto *w = qobject_cast<QWindow *>(windowObj);
    if (!w || !m_layerShellMode) return;
    auto *ls = LayerShellQt::Window::get(w);
    if (!ls) return;
    if (auto *window = qobject_cast<QQuickWindow *>(w); window && role != QLatin1String("background")) {
        auto frame = glassFrame(role);
        connect(window, &QWindow::visibleChanged, this, [frame] { frame->dirty = true; });
#ifdef HAVE_WAYLAND_GLASS
        auto *client = new GlassClient(window);
        connect(client, &GlassClient::activeChanged, window, [window, frame] {
            frame->dirty = true;
            window->update();
        });
#endif
        // All GlassSurface items have reported afterAnimating by this point.
        // Queue their geometry on the same display before Qt commits the buffer.
        connect(window, &QQuickWindow::beforeSynchronizing, window, [=] {
            if (!frame->dirty) return;
            frame->dirty = false;
            QMutexLocker lock(&frame->mutex);
#ifdef HAVE_WAYLAND_GLASS
            frame->native = client->submit(frame->regions);
#endif
            frame->pending = frame->native ? QDBusMessage() : frame->message(role);
        }, Qt::DirectConnection);
        connect(window, &QQuickWindow::frameSwapped, window, [frame] {
            QMutexLocker lock(&frame->mutex);
            if (frame->pending.type() != QDBusMessage::InvalidMessage) {
                QDBusConnection::sessionBus().send(frame->pending);
                frame->pending = QDBusMessage();
            }
        }, Qt::DirectConnection);
    }
    if (role == QStringLiteral("topbar")) {
        ls->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight));
        ls->setLayer(LayerShellQt::Window::LayerTop);
        ls->setExclusiveZone(exclusiveZone > 0 ? exclusiveZone : (m_notchBar ? 39 : 28));
        // Like the macOS menu bar, clicking it must not steal focus from the frontmost
        // app; with OnDemand the app went inactive (grey traffic lights) and the menu
        // bar lost track of which app it belongs to.
        ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        // KWin maps the Wayland layer scope to a window type. It does not
        // expose the QWindow title on these surfaces.
        ls->setScope(QStringLiteral("dock"));
    } else if (role == QStringLiteral("background")) {
        ls->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorBottom | LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight));
        ls->setLayer(LayerShellQt::Window::LayerBackground);
        ls->setExclusiveZone(-1);
        ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        ls->setScope(QStringLiteral("desktop"));
    } else if (role == QStringLiteral("dock")) {
        ls->setAnchors(LayerShellQt::Window::AnchorBottom);
        ls->setLayer(LayerShellQt::Window::LayerTop);
        ls->setExclusiveZone(exclusiveZone);
        ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        ls->setScope(QStringLiteral("dock"));
    } else {
        ls->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorBottom | LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight));
        ls->setLayer(LayerShellQt::Window::LayerOverlay);
        ls->setExclusiveZone(-1);
        ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
        ls->setScope(QStringLiteral("conjunction-overlay"));
    }
#else
    Q_UNUSED(windowObj)
    Q_UNUSED(role)
    Q_UNUSED(exclusiveZone)
#endif
}

void ShellState::launchBundle(const QString &bundlePath)
{
    qInfo() << "[ShellState] Launching bundle via conj-open:" << bundlePath;
    if (!QProcess::startDetached("conj-open", QStringList() << bundlePath)) {
        openPath(bundlePath);
    }
}

void ShellState::minimizeWindow(const QString &windowId)
{
    m_winMgr->minimizeWindow(windowId);
}

void ShellState::unminimizeWindow(const QString &windowId)
{
    m_winMgr->unminimizeWindow(windowId);
}

void ShellState::refreshMountedVolumes()
{
    QVariantList vols;
    for (const QStorageInfo &st : QStorageInfo::mountedVolumes()) {
        if (!st.isValid() || !st.isReady()) continue;
        const QString mp = st.rootPath();
        if (mp.startsWith("/run/media") || mp.startsWith("/media") || mp.startsWith("/mnt/conj-cdmg")) {
            QVariantMap v;
            v["name"] = !st.name().isEmpty() ? st.name() : QFileInfo(mp).fileName();
            v["mountPoint"] = mp;
            v["device"] = QString::fromUtf8(st.device());
            vols.append(v);
        }
    }
    m_mountedVolumes = vols;
    Q_EMIT mountedVolumesChanged();
}

void ShellState::ejectVolume(const QString &mountPoint)
{
    if (!QProcess::startDetached("conj-open", QStringList() << "--eject" << mountPoint)) {
        QProcess::startDetached("umount", QStringList() << mountPoint);
    }
    for (int i = 0; i < m_mountedVolumes.size(); ++i) {
        if (m_mountedVolumes[i].toMap().value("mountPoint").toString() == mountPoint) {
            m_mountedVolumes.removeAt(i);
            Q_EMIT mountedVolumesChanged();
            break;
        }
    }
}

void ShellState::openPath(const QString &path)
{
    if (!QProcess::startDetached("conj-open", QStringList() << path)) {
        QProcess::startDetached("conjunction-files", QStringList() << path);
    }
}

void ShellState::simulateMinimizedWindow(const QString &winId, const QString &title, const QString &appId)
{
    m_winMgr->WindowMinimizedChanged(winId, title, appId, true);
}

void ShellState::simulateMountedVolume(const QString &name, const QString &mountPoint)
{
    QVariantMap v;
    v["name"] = name;
    v["mountPoint"] = mountPoint;
    v["device"] = QStringLiteral("/dev/loop0");
    m_mountedVolumes.append(v);
    Q_EMIT mountedVolumesChanged();
}

// ==================== Trash, Compositor Glass & Motion Bridges ====================

bool ShellState::trashFull() const { return m_trashFull; }

void ShellState::refreshTrashState()
{
    const QString trashFiles = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                               + QStringLiteral("/Trash/files");
    QDir d(trashFiles);
    const bool full = d.exists() && !d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty();
    if (m_trashFull != full) {
        m_trashFull = full;
        Q_EMIT trashFullChanged();
    }
}

void ShellState::openTrash()
{
    const QString trashFiles = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                               + QStringLiteral("/Trash/files");
    QDir().mkpath(trashFiles);
    QProcess::startDetached(QStringLiteral("conjunction-files"), {trashFiles});
}

void ShellState::emptyTrash()
{
    const QString trashBase = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                              + QStringLiteral("/Trash");
    for (const QString &sub : {QStringLiteral("files"), QStringLiteral("info")}) {
        QDir d(trashBase + QLatin1Char('/') + sub);
        if (!d.exists()) continue;
        for (const QFileInfo &fi : d.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
            if (fi.isDir() && !fi.isSymLink()) {
                QDir(fi.absoluteFilePath()).removeRecursively();
            } else {
                QFile::remove(fi.absoluteFilePath());
            }
        }
    }
    refreshTrashState();
}

void ShellState::setLayerInputRects(QObject *windowObj, const QVariantList &rects)
{
    auto *w = qobject_cast<QWindow *>(windowObj);
    if (!w || !m_layerShellMode) return;
    const QRect bounds(QPoint(), w->size());
    QRegion mask;
    for (const auto &rect : rects)
        mask += rect.toRectF().toAlignedRect().intersected(bounds);
    // An empty QRegion resets the Wayland input region to the entire window.
    // A nonempty region just outside the window accepts no pointer events.
    if (mask.isEmpty()) {
        mask = QRegion(-1, -1, 1, 1);
    } else if (mask == QRegion(bounds)) {
        mask = QRegion();
    }
    if (mask != w->mask()) w->setMask(mask);
}

void ShellState::setLayerKeyboardExclusive(QObject *windowObj, bool exclusive, bool interactive)
{
#ifdef HAVE_LAYERSHELLQT
    auto *w = qobject_cast<QWindow *>(windowObj);
    if (!w || !m_layerShellMode) return;
    auto *ls = LayerShellQt::Window::get(w);
    if (!ls) return;
    auto mode = LayerShellQt::Window::KeyboardInteractivityNone;
    if (interactive) {
        mode = exclusive ? LayerShellQt::Window::KeyboardInteractivityExclusive
                         : LayerShellQt::Window::KeyboardInteractivityOnDemand;
    }
    ls->setKeyboardInteractivity(mode);
#else
    Q_UNUSED(windowObj)
    Q_UNUSED(exclusive)
    Q_UNUSED(interactive)
#endif
}

void ShellState::registerGlassRegion(const QString &windowTag, const QString &regionId,
                                     double x, double y, double w, double h,
                                     double radius, bool isClear, int cornerMode,
                                     const QString &tint, double opacity)
{
    if (windowTag.isEmpty() || regionId.isEmpty()) return;
    if (w < 2.0 || h < 2.0 || opacity <= 0.0) {
        unregisterGlassRegion(windowTag, regionId);
        return;
    }
    ShellGlassRect r;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    r.radius = radius;
    r.opacity = qBound(0.0, opacity, 1.0);
    r.isClear = isClear;
    r.cornerMode = cornerMode;
    r.tint = tint;
    auto frame = glassFrame(windowTag);
    frame->regions[regionId] = r;
    frame->dirty = true;
}

void ShellState::unregisterGlassRegion(const QString &windowTag, const QString &regionId)
{
    auto frame = m_glassFrames.value(windowTag);
    if (frame && frame->regions.remove(regionId)) frame->dirty = true;
}

void ShellState::clearGlassRegions(const QString &windowTag)
{
    auto frame = m_glassFrames.value(windowTag);
    if (!frame) return;
    frame->regions.clear();
    frame->dirty = true;
    QMutexLocker lock(&frame->mutex);
    frame->pending = QDBusMessage();
    if (m_layerShellMode && !frame->native) QDBusConnection::sessionBus().send(frame->message(windowTag));
}

QDBusMessage ShellGlassFrame::message(const QString &tag) const
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/org/conjunction/KWin/LiquidGlass"),
        QStringLiteral("org.conjunction.KWin.LiquidGlass"),
        regions.isEmpty() ? QStringLiteral("ClearRegions") : QStringLiteral("SetRegions"));
    msg << tag;
    if (regions.isEmpty()) return msg;
    QJsonArray arr;
    for (auto it = regions.constBegin(); it != regions.constEnd(); ++it) {
        const ShellGlassRect &r = it.value();
        QJsonObject o;
        o["x"] = r.x;
        o["y"] = r.y;
        o["w"] = r.w;
        o["h"] = r.h;
        o["radius"] = r.radius;
        o["opacity"] = r.opacity;
        o["clear"] = r.isClear;
        o["isClear"] = r.isClear;
        o["cornerMode"] = r.cornerMode;
        if (!r.tint.isEmpty()) o["tint"] = r.tint;
        arr.append(o);
    }
    msg << QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    return msg;
}

void ShellState::reportWindowDockRect(const QString &windowId, double x, double y, double w, double h)
{
    if (!m_layerShellMode || windowId.isEmpty() || w <= 0 || h <= 0) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/org/conjunction/KWin/Motion"),
        QStringLiteral("org.conjunction.KWin.Motion"),
        QStringLiteral("SetWindowDockRect"));
    msg << windowId << x << y << w << h;
    QDBusConnection::sessionBus().asyncCall(msg);
}

// ==================== Force Quit, About App & Screenshots ====================

bool ShellState::forceQuitVisible() const { return m_forceQuitVisible; }
void ShellState::setForceQuitVisible(bool visible)
{
    if (m_forceQuitVisible != visible) {
        m_forceQuitVisible = visible;
        if (visible) {
            setSpotlightVisible(false);
            setControlCenterVisible(false);
            setNotificationCenterVisible(false);
            setAppLauncherVisible(false);
            QVariantList procs;
            QSet<int> seenPids;
            for (const auto &w : m_winMgr->windows()) {
                if (w.pid <= 0 || seenPids.contains(w.pid)) continue;
                seenPids.insert(w.pid);
                RegisteredAppInfo app = resolveApp(w);
                QVariantMap row;
                row["pid"] = w.pid;
                row["appId"] = app.id;
                row["name"] = app.name;
                row["title"] = w.title;
                row["icon"] = app.icon;
                procs.append(row);
            }
            m_runningProcesses = procs;
        }
        Q_EMIT forceQuitChanged();
    }
}
QVariantList ShellState::runningProcesses() const { return m_runningProcesses; }
void ShellState::toggleForceQuit() { setForceQuitVisible(!m_forceQuitVisible); }

void ShellState::forceQuitApp(int pid)
{
    if (pid <= 1) return;
#ifdef Q_OS_UNIX
    ::kill(static_cast<pid_t>(pid), SIGTERM);
    QTimer::singleShot(350, this, [pid]() {
        if (::kill(static_cast<pid_t>(pid), 0) == 0) {
            ::kill(static_cast<pid_t>(pid), SIGKILL);
        }
    });
#endif
    QVariantList updated;
    for (const auto &v : m_runningProcesses) {
        if (v.toMap().value("pid").toInt() != pid) {
            updated.append(v);
        }
    }
    m_runningProcesses = updated;
    Q_EMIT forceQuitChanged();
}

bool ShellState::aboutAppVisible() const { return m_aboutAppVisible; }
void ShellState::setAboutAppVisible(bool visible)
{
    if (m_aboutAppVisible != visible) {
        m_aboutAppVisible = visible;
        Q_EMIT aboutAppChanged();
    }
}
QVariantMap ShellState::aboutAppInfo() const { return m_aboutAppInfo; }

void ShellState::captureScreenshot(const QString &mode)
{
    const QString outDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
                           + QStringLiteral("/Screenshots");
    QDir().mkpath(outDir);
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-hhmmss"));
    const QString outFile = outDir + QStringLiteral("/Screenshot-%1.png").arg(stamp);
    QStringList args = {QStringLiteral("-b"), QStringLiteral("-n"), QStringLiteral("-o"), outFile};
    if (mode == QLatin1String("region") || mode == QLatin1String("area")) {
        args.prepend(QStringLiteral("-r"));
    } else if (mode == QLatin1String("window")) {
        args.prepend(QStringLiteral("-a"));
    } else {
        args.prepend(QStringLiteral("-f"));
    }
    QProcess::startDetached(QStringLiteral("spectacle"), args);
}

// ==================== Hardware & MPRIS2 Live Polling ====================

void ShellState::mediaPlayPause()
{
    if (m_mprisService.isEmpty()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        m_mprisService, QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"), QStringLiteral("PlayPause"));
    QDBusConnection::sessionBus().asyncCall(msg);
    QTimer::singleShot(150, this, &ShellState::pollMprisMedia);
}

void ShellState::mediaNext()
{
    if (m_mprisService.isEmpty()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        m_mprisService, QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"), QStringLiteral("Next"));
    QDBusConnection::sessionBus().asyncCall(msg);
    QTimer::singleShot(150, this, &ShellState::pollMprisMedia);
}

void ShellState::mediaPrevious()
{
    if (m_mprisService.isEmpty()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        m_mprisService, QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"), QStringLiteral("Previous"));
    QDBusConnection::sessionBus().asyncCall(msg);
    QTimer::singleShot(150, this, &ShellState::pollMprisMedia);
}

void ShellState::pollMprisMedia()
{
    // Opening Control Center, the hardware timer and playback actions can overlap.
    // Neither bus discovery nor introspecting a slow player may block a frame.
    const auto poll = ++m_mediaPoll;
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    const auto list = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ListNames"));
    auto *names = new QDBusPendingCallWatcher(bus.asyncCall(list, 1500), this);
    connect(names, &QDBusPendingCallWatcher::finished, this, [this, poll, bus](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        const QDBusPendingReply<QStringList> reply = *call;
        if (poll != m_mediaPoll || reply.isError()) return;
        const auto services = reply.value();
        for (const auto &service : services) {
            if (!service.startsWith(QLatin1String("org.mpris.MediaPlayer2."))) continue;
            auto get = QDBusMessage::createMethodCall(
                service, QStringLiteral("/org/mpris/MediaPlayer2"),
                QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
            get << QStringLiteral("org.mpris.MediaPlayer2.Player");
            auto *properties = new QDBusPendingCallWatcher(bus.asyncCall(get, 1500), this);
            connect(properties, &QDBusPendingCallWatcher::finished, this,
                    [this, poll, service](QDBusPendingCallWatcher *result) {
                result->deleteLater();
                if (poll != m_mediaPoll) return;
                const QDBusPendingReply<QVariantMap> data = *result;
                if (data.isValid()) applyMediaState(service, data.value());
                else if (service != m_mprisService) applyMediaState({}, {});
            });
            return;
        }
        applyMediaState({}, {});
    });
}

void ShellState::applyMediaState(const QString &service, const QVariantMap &properties)
{
    const bool playing = properties.value(QStringLiteral("PlaybackStatus")).toString()
                             .compare(QLatin1String("Playing"), Qt::CaseInsensitive) == 0;
    const auto metadata = qdbus_cast<QVariantMap>(properties.value(QStringLiteral("Metadata")));
    QString title = metadata.value(QStringLiteral("xesam:title")).toString();
    if (title.isEmpty() && !service.isEmpty()) title = service.mid(QStringLiteral("org.mpris.MediaPlayer2.").size());
    const QVariant artistValue = metadata.value(QStringLiteral("xesam:artist"));
    const auto artists = artistValue.toStringList();
    const QString artist = artists.isEmpty() ? artistValue.toString() : artists.join(QStringLiteral(", "));
    m_mprisService = service;
    const bool available = !service.isEmpty();
    if (m_mediaAvailable == available && m_mediaPlaying == playing && m_mediaTitle == title && m_mediaArtist == artist)
        return;
    m_mediaAvailable = available;
    m_mediaPlaying = playing;
    m_mediaTitle = title;
    m_mediaArtist = artist;
    Q_EMIT mediaChanged();
}

void ShellState::pollBattery()
{
    QDir psDir(QStringLiteral("/sys/class/power_supply"));
    bool found = false;
    int pct = 100;
    bool charging = false;
    if (psDir.exists()) {
        for (const QString &name : psDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QFile typeF(psDir.filePath(name + QStringLiteral("/type")));
            if (typeF.open(QIODevice::ReadOnly) && typeF.readAll().trimmed() == "Battery") {
                found = true;
                QFile capF(psDir.filePath(name + QStringLiteral("/capacity")));
                if (capF.open(QIODevice::ReadOnly)) pct = qBound(0, capF.readAll().trimmed().toInt(), 100);
                QFile stF(psDir.filePath(name + QStringLiteral("/status")));
                if (stF.open(QIODevice::ReadOnly)) {
                    const QString st = QString::fromUtf8(stF.readAll()).trimmed();
                    charging = (st == QLatin1String("Charging") || st == QLatin1String("Full"));
                }
                break;
            }
        }
    }
    if (m_hasBattery != found || m_batteryPercent != pct || m_batteryCharging != charging) {
        m_hasBattery = found;
        m_batteryPercent = pct;
        m_batteryCharging = charging;
        Q_EMIT batteryChanged();
    }
}

void ShellState::pollBacklight()
{
    QDir blDir(QStringLiteral("/sys/class/backlight"));
    bool avail = false;
    int pct = 100;
    QString foundDir;
    if (blDir.exists()) {
        const QStringList entries = blDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        if (!entries.isEmpty()) {
            foundDir = blDir.filePath(entries.first());
            QFile curF(foundDir + QStringLiteral("/brightness"));
            QFile maxF(foundDir + QStringLiteral("/max_brightness"));
            if (curF.open(QIODevice::ReadOnly) && maxF.open(QIODevice::ReadOnly)) {
                const int cur = curF.readAll().trimmed().toInt();
                const int mx = maxF.readAll().trimmed().toInt();
                if (mx > 0) {
                    avail = true;
                    pct = qBound(5, (cur * 100) / mx, 100);
                }
            }
        }
    }
    if (m_brightnessAvailable != avail || m_brightness != pct || m_backlightDir != foundDir) {
        m_brightnessAvailable = avail;
        m_brightness = pct;
        m_backlightDir = foundDir;
        Q_EMIT brightnessChanged();
    }
}

void ShellState::refreshHardwareState()
{
    refreshTrashState();
    pollBattery();
    pollBacklight();
    pollMprisMedia();

    // Missing tools emit FailedToStart without the finished signal.
    auto startProbe = [this] {
        auto *probe = new QProcess(this);
        connect(probe, &QProcess::errorOccurred, probe, [probe](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) probe->deleteLater();
        });
        return probe;
    };
    auto *volProc = startProbe();
    connect(volProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, volProc](int code, QProcess::ExitStatus) {
                if (code == 0) {
                    const QString out = QString::fromUtf8(volProc->readAllStandardOutput()).trimmed();
                    // Example: "Volume: 0.75" or "Volume: 0.75 [MUTED]"
                    QRegularExpression rx(QStringLiteral("Volume:\\s*([0-9]+\\.?[0-9]*)"));
                    auto m = rx.match(out);
                    if (m.hasMatch()) {
                        int v = qBound(0, static_cast<int>(std::lround(m.captured(1).toDouble() * 100.0)), 100);
                        bool muted = out.contains(QLatin1String("MUTED"), Qt::CaseInsensitive);
                        if (m_volume != v || m_muted != muted) {
                            m_volume = v;
                            m_muted = muted;
                            Q_EMIT volumeChanged();
                        }
                    }
                }
                volProc->deleteLater();
            });
    volProc->start(QStringLiteral("wpctl"), {QStringLiteral("get-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@")});

    // Real NetworkManager device state via nmcli
    auto *nmProc = startProbe();
    connect(nmProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, nmProc](int code, QProcess::ExitStatus) {
                if (code == 0) {
                    const QStringList lines = QString::fromUtf8(nmProc->readAllStandardOutput())
                                                  .split('\n', Qt::SkipEmptyParts);
                    bool hasWifi = false;
                    bool wifiConnected = false;
                    bool ethConnected = false;
                    QString ssid;
                    QString ethName;
                    for (const QString &ln : lines) {
                        const QStringList cols = ln.split(':');
                        if (cols.size() < 4) continue;
                        const QString type = cols[1];
                        const QString state = cols[2];
                        const QString conn = cols[3];
                        if (type == QLatin1String("wifi")) {
                            hasWifi = true;
                            if (state == QLatin1String("connected")) {
                                wifiConnected = true;
                                ssid = conn;
                            }
                        } else if (type == QLatin1String("ethernet") && state == QLatin1String("connected")) {
                            ethConnected = true;
                            ethName = conn;
                        }
                    }
                    QString netType = QStringLiteral("offline");
                    QString netLabel = QStringLiteral("Offline");
                    if (wifiConnected) {
                        netType = QStringLiteral("wifi");
                        netLabel = ssid.isEmpty() ? QStringLiteral("Wi-Fi") : ssid;
                    } else if (ethConnected) {
                        netType = QStringLiteral("ethernet");
                        netLabel = QStringLiteral("Ethernet");
                    } else if (hasWifi) {
                        netType = QStringLiteral("wifi");
                        netLabel = QStringLiteral("Not Connected");
                    }
                    if (m_wifiAvailable != hasWifi || m_wifiSsid != ssid
                        || m_networkType != netType || m_networkLabel != netLabel) {
                        m_wifiAvailable = hasWifi;
                        m_wifiSsid = ssid;
                        m_networkType = netType;
                        m_networkLabel = netLabel;
                        Q_EMIT wifiChanged();
                    }
                }
                nmProc->deleteLater();
            });
    nmProc->start(QStringLiteral("nmcli"), {QStringLiteral("-t"), QStringLiteral("-f"),
                                            QStringLiteral("DEVICE,TYPE,STATE,CONNECTION"), QStringLiteral("device")});

    // Real Bluetooth adapter check via sysfs
    QDir btDir(QStringLiteral("/sys/class/bluetooth"));
    const bool btAvail = btDir.exists() && !btDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
    if (m_bluetoothAvailable != btAvail) {
        m_bluetoothAvailable = btAvail;
        if (!btAvail) m_bluetoothEnabled = false;
        Q_EMIT bluetoothChanged();
    }
}
