#include "window_manager.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDebug>

WindowManager::WindowManager(QObject *parent)
    : QObject(parent)
{
}

WindowManager::~WindowManager() = default;

bool WindowManager::initDBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qWarning() << "[WindowManager] Session D-Bus not connected";
        return false;
    }

    if (!bus.registerService("org.conjunction.Shell")) {
        qWarning() << "[WindowManager] Failed to register service org.conjunction.Shell:" << bus.lastError().message();
    }

    if (!bus.registerObject("/org/conjunction/Shell/WindowManager", this, QDBusConnection::ExportScriptableContents)) {
        qWarning() << "[WindowManager] Failed to register object /org/conjunction/Shell/WindowManager:" << bus.lastError().message();
        return false;
    }

    qInfo() << "[WindowManager] Successfully registered org.conjunction.Shell.WindowManager";

    // The KWin bridge script only reports the window list when it loads, so a shell
    // that (re)starts later would believe no apps are open (wrong dock, menu bar stuck
    // on "Files"). The bridge exposes a resync action as a KWin global shortcut; invoke
    // it through kglobalaccel. Asynchronous and harmless if KWin is not running.
    QDBusMessage resync = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.kglobalaccel"),
        QStringLiteral("/component/kwin"),
        QStringLiteral("org.kde.kglobalaccel.Component"),
        QStringLiteral("invokeShortcut"));
    resync << QStringLiteral("ConjunctionShellResync");
    bus.asyncCall(resync);
    return true;
}

QList<ShellWindowEntry> WindowManager::windows() const
{
    return m_windows.values();
}

ShellWindowEntry WindowManager::activeWindow() const
{
    return m_windows.value(m_activeWindowId);
}

ShellWindowEntry WindowManager::getWindow(const QString &internalId) const
{
    return m_windows.value(internalId);
}

void WindowManager::WindowAdded(const QString &internalId, const QString &title, const QString &appId, const QString &pid, bool isFullscreen)
{
    ShellWindowEntry entry;
    entry.internalId = internalId;
    entry.title = title;
    entry.appId = appId;
    entry.pid = pid.toUInt();
    entry.isFullscreen = isFullscreen;
    entry.active = false;

    m_windows.insert(internalId, entry);
    qInfo() << "[WindowManager] Window added:" << internalId << title << appId << pid;
    Q_EMIT windowListChanged();
}

void WindowManager::WindowRemoved(const QString &internalId)
{
    if (m_windows.remove(internalId) > 0) {
        if (m_activeWindowId == internalId) {
            m_activeWindowId.clear();
            if (!m_windows.isEmpty()) {
                m_activeWindowId = m_windows.firstKey();
                m_windows[m_activeWindowId].active = true;
            }
            Q_EMIT activeWindowChanged(m_activeWindowId);
        }
        qInfo() << "[WindowManager] Window removed:" << internalId;
        Q_EMIT windowListChanged();
    }
}

void WindowManager::WindowActivated(const QString &internalId, const QString &title, const QString &appId, const QString &pid, bool isFullscreen)
{
    for (auto &win : m_windows) {
        win.active = false;
    }

    if (!m_windows.contains(internalId)) {
        ShellWindowEntry entry;
        entry.internalId = internalId;
        entry.title = title;
        entry.appId = appId;
        entry.pid = pid.toUInt();
        entry.isFullscreen = isFullscreen;
        entry.active = true;
        m_windows.insert(internalId, entry);
    } else {
        m_windows[internalId].title = title;
        m_windows[internalId].appId = appId;
        m_windows[internalId].pid = pid.toUInt();
        m_windows[internalId].isFullscreen = isFullscreen;
        m_windows[internalId].active = true;
    }

    m_activeWindowId = internalId;
    qInfo() << "[WindowManager] Window activated:" << internalId << title << appId;
    Q_EMIT activeWindowChanged(internalId);
    Q_EMIT windowListChanged();
}

void WindowManager::WindowChanged(const QString &internalId, const QString &title, bool isFullscreen)
{
    if (m_windows.contains(internalId)) {
        m_windows[internalId].title = title;
        m_windows[internalId].isFullscreen = isFullscreen;
        Q_EMIT windowListChanged();
        if (m_activeWindowId == internalId) {
            Q_EMIT activeWindowChanged(internalId);
        }
    }
}

void WindowManager::WindowMinimizedChanged(const QString &internalId, const QString &title, const QString &appId, bool minimized)
{
    if (!m_windows.contains(internalId)) {
        ShellWindowEntry entry;
        entry.internalId = internalId;
        entry.title = title;
        entry.appId = appId;
        entry.minimized = minimized;
        m_windows.insert(internalId, entry);
    } else {
        m_windows[internalId].title = title;
        if (!appId.isEmpty()) m_windows[internalId].appId = appId;
        m_windows[internalId].minimized = minimized;
        if (minimized) m_windows[internalId].active = false;
    }
    Q_EMIT windowListChanged();
}

void WindowManager::WindowAppMenuChanged(const QString &internalId, const QString &serviceName, const QString &objectPath)
{
    if (!m_windows.contains(internalId)) {
        return;
    }
    auto &entry = m_windows[internalId];
    if (entry.menuService == serviceName && entry.menuObjectPath == objectPath) {
        return;
    }
    entry.menuService = serviceName;
    entry.menuObjectPath = objectPath;
    if (m_activeWindowId == internalId) {
        Q_EMIT activeWindowChanged(internalId);
    }
}

void WindowManager::activateWindow(const QString &internalId)
{
    sendBridgeCommand(QStringLiteral("activate"), internalId);

    // Also update local state optimistically
    if (m_windows.contains(internalId)) {
        for (auto &win : m_windows) {
            win.active = false;
        }
        m_windows[internalId].active = true;
        m_activeWindowId = internalId;
        Q_EMIT activeWindowChanged(internalId);
        Q_EMIT windowListChanged();
    }
}

void WindowManager::closeWindow(const QString &internalId)
{
    // The bridge reports WindowRemoved once the window is really gone; it may instead
    // ask to save changes, so it must not be dropped from the dock optimistically.
    sendBridgeCommand(QStringLiteral("close"), internalId);
}

void WindowManager::minimizeWindow(const QString &internalId)
{
    if (m_windows.contains(internalId)) {
        m_windows[internalId].minimized = true;
        m_windows[internalId].active = false;
        Q_EMIT windowListChanged();
    }
    sendBridgeCommand(QStringLiteral("minimize"), internalId);
}

void WindowManager::unminimizeWindow(const QString &internalId)
{
    if (m_windows.contains(internalId)) {
        m_windows[internalId].minimized = false;
        m_windows[internalId].active = true;
        m_activeWindowId = internalId;
        Q_EMIT activeWindowChanged(internalId);
        Q_EMIT windowListChanged();
    }
    sendBridgeCommand(QStringLiteral("unminimize"), internalId);
}

// KWin scripts cannot publish a D-Bus service, so the shell cannot call into the bridge
// directly (the old org.conjunction.KWinBridge calls went nowhere: dock clicks and the
// Window menu never reached KWin). Instead commands are queued here and the bridge is
// poked through its internal global shortcut; it then fetches them with
// TakePendingCommands() and applies them to the matching KWin windows.
void WindowManager::sendBridgeCommand(const QString &verb, const QString &internalId)
{
    if (internalId.isEmpty()) {
        return;
    }
    m_pendingCommands.append(verb + QLatin1Char(':') + internalId);
    QDBusMessage poke = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.kglobalaccel"),
        QStringLiteral("/component/kwin"),
        QStringLiteral("org.kde.kglobalaccel.Component"),
        QStringLiteral("invokeShortcut"));
    poke << QStringLiteral("ConjunctionBridgeCommand");
    QDBusConnection::sessionBus().asyncCall(poke);
}

QStringList WindowManager::TakePendingCommands()
{
    QStringList out;
    out.swap(m_pendingCommands);
    return out;
}
