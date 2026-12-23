#include "network_model.h"

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDesktopServices>
#include <QUrl>
#include <algorithm>

using NMSettings = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(NMSettings)

namespace {
const QString kService = QStringLiteral("org.freedesktop.NetworkManager");
const QString kRoot = QStringLiteral("/org/freedesktop/NetworkManager");
const QString kSettingsPath = QStringLiteral("/org/freedesktop/NetworkManager/Settings");
const QString kDevice = QStringLiteral("org.freedesktop.NetworkManager.Device");
const QString kWireless = QStringLiteral("org.freedesktop.NetworkManager.Device.Wireless");
const QString kAp = QStringLiteral("org.freedesktop.NetworkManager.AccessPoint");
const QString kSettings = QStringLiteral("org.freedesktop.NetworkManager.Settings");
const QString kConnection = QStringLiteral("org.freedesktop.NetworkManager.Settings.Connection");
const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");

// NetworkManager enum values used below
constexpr uint kDeviceTypeWifi = 2;
constexpr uint kStateConnectedGlobal = 70;
constexpr uint kConnectivityPortal = 2;
constexpr uint kConnectivityFull = 4;
constexpr uint kDevNeedAuth = 60;
constexpr uint kDevActivated = 100;
constexpr uint kDevFailed = 120;
constexpr uint kKeyPsk = 0x100;
constexpr uint kKey8021x = 0x200;
constexpr uint kKeySae = 0x400;
constexpr uint kKeyOwe = 0x800;
constexpr uint kKeyOweTm = 0x1000;

enum Security { Open, Owe, Wep, Psk, Sae, Enterprise };

Security securityOf(uint flags, uint wpa, uint rsn)
{
    const uint keys = wpa | rsn;
    if (keys & kKeyPsk) return Psk;
    if (keys & kKeySae) return Sae;
    if (keys & kKey8021x) return Enterprise;
    if (keys & kKeyOwe) return Owe;
    if (keys & ~kKeyOweTm) return Enterprise;
    if (flags & 0x1) return Wep;
    return Open;
}

QStringList pathList(const QVariant &v)
{
    QStringList out;
    const auto list = v.canConvert<QDBusArgument>()
        ? qdbus_cast<QList<QDBusObjectPath>>(v.value<QDBusArgument>())
        : v.value<QList<QDBusObjectPath>>();
    for (const auto &p : list) out << p.path();
    return out;
}
} // namespace

NetworkModel::NetworkModel(QObject *parent)
    : QObject(parent)
    , m_bus(QDBusConnection::systemBus())
{
    qDBusRegisterMetaType<NMSettings>();

    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(250);
    connect(&m_refreshTimer, &QTimer::timeout, this, &NetworkModel::refresh);

    m_pollTimer.setInterval(12000);
    connect(&m_pollTimer, &QTimer::timeout, this, [this] { if (!m_connecting) rescan(); });

    m_joinTimer.setSingleShot(true);
    m_joinTimer.setInterval(45000);
    connect(&m_joinTimer, &QTimer::timeout, this, [this] {
        joinFailed(tr("That took too long. Move closer to your Wi-Fi box and try again."));
    });
    m_authTimer.setSingleShot(true);
    m_authTimer.setInterval(10000);
    connect(&m_authTimer, &QTimer::timeout, this, [this] {
        joinFailed(tr("That password didn't work. Check it and try again."), true);
    });

    // An empty path listens to every NetworkManager object.
    m_bus.connect(kService, QString(), kProps, QStringLiteral("PropertiesChanged"), this,
                  SLOT(onPropertiesChanged(QString,QVariantMap,QStringList)));

    call(kRoot, kService, QStringLiteral("GetPermissions"), {}, [this](const QDBusMessage &r) {
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
        const auto perms = qdbus_cast<QMap<QString, QString>>(r.arguments().first().value<QDBusArgument>());
        m_canModifySystem = perms.value(QStringLiteral("org.freedesktop.NetworkManager.settings.modify.system"))
                            == QLatin1String("yes");
    });
    refresh();
}

void NetworkModel::call(const QString &path, const QString &iface, const QString &method,
                        const QVariantList &args, Reply done, int timeoutMs)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(kService, path, iface, method);
    msg.setArguments(args);
    msg.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(msg, timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (done) done(w->reply());
    });
}

void NetworkModel::getAll(const QString &path, const QString &iface,
                          std::function<void(const QVariantMap &)> done)
{
    call(path, kProps, QStringLiteral("GetAll"), {iface}, [done](const QDBusMessage &r) {
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) {
            done({});
            return;
        }
        done(qdbus_cast<QVariantMap>(r.arguments().first().value<QDBusArgument>()));
    });
}

void NetworkModel::onPropertiesChanged(const QString &iface, const QVariantMap &, const QStringList &)
{
    // Signal strength changes constantly; the poll timer picks those up.
    if (iface == kService || iface == kDevice || iface == kWireless) {
        if (!m_refreshTimer.isActive()) m_refreshTimer.start();
    }
}

void NetworkModel::refresh()
{
    const int gen = ++m_generation;
    getAll(kRoot, kService, [this, gen](const QVariantMap &p) {
        if (gen != m_generation) return;
        m_available = !p.isEmpty();
        if (!m_available) {
            m_ready = true;
            m_online = false;
            m_portal = false;
            setWifiDevice(QString());
            Q_EMIT changed();
            return;
        }
        const uint state = p.value(QStringLiteral("State")).toUInt();
        const uint connectivity = p.value(QStringLiteral("Connectivity")).toUInt();
        m_wifiBlocked = !p.value(QStringLiteral("WirelessHardwareEnabled"), true).toBool();
        m_wifiEnabled = p.value(QStringLiteral("WirelessEnabled"), true).toBool();
        m_portal = connectivity == kConnectivityPortal;
        m_online = !m_portal && (state >= kStateConnectedGlobal || connectivity == kConnectivityFull);
        m_wired = p.value(QStringLiteral("PrimaryConnectionType")).toString() == QLatin1String("802-3-ethernet");
        loadDevices(gen);
    });
}

void NetworkModel::loadDevices(int gen)
{
    call(kRoot, kService, QStringLiteral("GetDevices"), {}, [this, gen](const QDBusMessage &r) {
        if (gen != m_generation) return;
        const QStringList paths = r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()
            ? pathList(r.arguments().first()) : QStringList();
        if (paths.isEmpty()) {
            setWifiDevice(QString());
            m_ready = true;
            Q_EMIT changed();
            return;
        }
        auto left = std::make_shared<int>(paths.size());
        auto wifi = std::make_shared<QString>();
        for (const QString &path : paths) {
            getAll(path, kDevice, [this, gen, left, wifi, path](const QVariantMap &p) {
                if (gen != m_generation) return;
                if (p.value(QStringLiteral("DeviceType")).toUInt() == kDeviceTypeWifi
                    && p.value(QStringLiteral("Managed"), true).toBool()
                    && (wifi->isEmpty() || path == m_wifiDevice)) {
                    *wifi = path;
                }
                if (--*left == 0) {
                    setWifiDevice(*wifi);
                    loadAccessPoints(gen);
                }
            });
        }
    });
}

void NetworkModel::setWifiDevice(const QString &path)
{
    if (path == m_wifiDevice) return;
    if (!m_wifiDevice.isEmpty()) {
        m_bus.disconnect(kService, m_wifiDevice, kDevice, QStringLiteral("StateChanged"), this,
                         SLOT(onDeviceStateChanged(uint,uint,uint)));
    }
    m_wifiDevice = path;
    m_aps.clear();
    m_activeAp.clear();
    if (!path.isEmpty()) {
        m_bus.connect(kService, path, kDevice, QStringLiteral("StateChanged"), this,
                      SLOT(onDeviceStateChanged(uint,uint,uint)));
        loadSavedNetworks();
    }
    rebuildNetworks();
}

void NetworkModel::loadAccessPoints(int gen)
{
    if (m_wifiDevice.isEmpty()) {
        m_connectedName.clear();
        m_ready = true;
        Q_EMIT changed();
        return;
    }
    getAll(m_wifiDevice, kWireless, [this, gen](const QVariantMap &p) {
        if (gen != m_generation) return;
        m_activeAp = p.value(QStringLiteral("ActiveAccessPoint")).value<QDBusObjectPath>().path();
        const QStringList paths = pathList(p.value(QStringLiteral("AccessPoints")));
        auto found = std::make_shared<QMap<QString, AccessPoint>>();
        auto left = std::make_shared<int>(paths.size());
        auto finish = [this, found] {
            m_aps = *found;
            rebuildNetworks();
            m_ready = true;
            Q_EMIT changed();
        };
        if (paths.isEmpty()) {
            finish();
            return;
        }
        for (const QString &path : paths) {
            getAll(path, kAp, [this, gen, found, left, path, finish](const QVariantMap &a) {
                if (gen != m_generation) return;
                AccessPoint ap;
                ap.path = path;
                ap.ssid = a.value(QStringLiteral("Ssid")).toByteArray();
                ap.strength = a.value(QStringLiteral("Strength")).toInt();
                ap.flags = a.value(QStringLiteral("Flags")).toUInt();
                ap.wpa = a.value(QStringLiteral("WpaFlags")).toUInt();
                ap.rsn = a.value(QStringLiteral("RsnFlags")).toUInt();
                if (!ap.ssid.isEmpty()) found->insert(path, ap);
                if (--*left == 0) finish();
            });
        }
    });
}

void NetworkModel::loadSavedNetworks()
{
    call(kSettingsPath, kSettings, QStringLiteral("ListConnections"), {}, [this](const QDBusMessage &r) {
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
        m_saved.clear();
        for (const QString &path : pathList(r.arguments().first())) {
            call(path, kConnection, QStringLiteral("GetSettings"), {}, [this, path](const QDBusMessage &s) {
                if (s.type() != QDBusMessage::ReplyMessage || s.arguments().isEmpty()) return;
                const auto map = qdbus_cast<NMSettings>(s.arguments().first().value<QDBusArgument>());
                const QByteArray ssid = map.value(QStringLiteral("802-11-wireless"))
                                            .value(QStringLiteral("ssid")).toByteArray();
                if (ssid.isEmpty()) return;
                m_saved.insert(ssid, path);
                rebuildNetworks();
            });
        }
    });
}

const NetworkModel::AccessPoint *NetworkModel::bestFor(const QByteArray &ssid) const
{
    const AccessPoint *best = nullptr;
    for (const auto &ap : m_aps) {
        if (ap.ssid == ssid && (!best || ap.strength > best->strength)) best = &ap;
    }
    return best;
}

void NetworkModel::rebuildNetworks()
{
    QMap<QByteArray, AccessPoint> best;
    for (const auto &ap : std::as_const(m_aps)) {
        auto it = best.find(ap.ssid);
        if (it == best.end() || ap.strength > it->strength) best.insert(ap.ssid, ap);
    }
    const QByteArray current = m_aps.value(m_activeAp).ssid;
    m_connectedName = QString::fromUtf8(current);

    QList<AccessPoint> sorted = best.values();
    std::sort(sorted.begin(), sorted.end(), [&](const AccessPoint &a, const AccessPoint &b) {
        if ((a.ssid == current) != (b.ssid == current)) return a.ssid == current;
        // Coarse buckets so rows don't jump around under the pointer.
        const int sa = a.strength / 25, sb = b.strength / 25;
        return sa != sb ? sa > sb : QString::fromUtf8(a.ssid).localeAwareCompare(QString::fromUtf8(b.ssid)) < 0;
    });

    QVariantList out;
    for (const auto &ap : std::as_const(sorted)) {
        const Security sec = securityOf(ap.flags, ap.wpa, ap.rsn);
        out << QVariantMap{
            {QStringLiteral("name"), QString::fromUtf8(ap.ssid)},
            {QStringLiteral("strength"), ap.strength},
            {QStringLiteral("signal"), ap.strength >= 60 ? tr("Strong signal")
                                     : ap.strength >= 30 ? tr("Okay signal") : tr("Weak signal")},
            {QStringLiteral("locked"), sec != Open && sec != Owe},
            {QStringLiteral("work"), sec == Enterprise},
            {QStringLiteral("saved"), m_saved.contains(ap.ssid)},
            {QStringLiteral("connected"), ap.ssid == current},
        };
    }
    if (out != m_networks) {
        m_networks = out;
        Q_EMIT networksChanged();
    }
}

void NetworkModel::setActive(bool active)
{
    if (active) {
        m_pollTimer.start();
        rescan();
    } else {
        m_pollTimer.stop();
    }
}

void NetworkModel::rescan()
{
    if (m_wifiDevice.isEmpty() || !m_wifiEnabled) {
        refresh();
        return;
    }
    m_scanning = true;
    Q_EMIT changed();
    // NetworkManager refuses scans that come too soon after another; the list is still valid then.
    call(m_wifiDevice, kWireless, QStringLiteral("RequestScan"), {QVariantMap()}, [this](const QDBusMessage &) {
        QTimer::singleShot(2500, this, [this] {
            m_scanning = false;
            refresh();
        });
    });
}

void NetworkModel::turnOnWifi()
{
    call(kRoot, kProps, QStringLiteral("Set"),
         {kService, QStringLiteral("WirelessEnabled"), QVariant::fromValue(QDBusVariant(true))},
         [this](const QDBusMessage &r) {
             if (r.type() == QDBusMessage::ErrorMessage) {
                 m_error = tr("Wi-Fi couldn't be turned on. You can skip this and try again later.");
                 Q_EMIT changed();
             }
             QTimer::singleShot(1500, this, &NetworkModel::rescan);
         });
}

void NetworkModel::clearError()
{
    if (m_error.isEmpty() && !m_wrongPassword) return;
    m_error.clear();
    m_wrongPassword = false;
    Q_EMIT changed();
}

void NetworkModel::join(const QString &ssid, const QString &password, bool hidden)
{
    if (m_connecting || m_wifiDevice.isEmpty() || ssid.isEmpty()) return;
    m_error.clear();
    m_wrongPassword = false;

    const QByteArray raw = ssid.toUtf8();
    const AccessPoint *ap = bestFor(raw);
    const Security sec = ap ? securityOf(ap->flags, ap->wpa, ap->rsn) : (password.isEmpty() ? Open : Psk);
    const QString saved = m_saved.value(raw);
    const bool useSaved = password.isEmpty() && !saved.isEmpty();

    if (!useSaved && sec == Enterprise) {
        m_error = tr("This is a work or school network that needs extra details. You can set it up later in System Settings.");
        Q_EMIT changed();
        return;
    }
    if (!useSaved && (sec == Psk || sec == Sae) && password.size() < (sec == Psk ? 8 : 1)) {
        m_error = password.isEmpty() ? tr("Type the Wi-Fi password first.")
                                     : tr("Wi-Fi passwords have at least 8 characters. Check it and try again.");
        m_wrongPassword = true;
        Q_EMIT changed();
        return;
    }

    ++m_joinId;
    m_connecting = true;
    m_joinSsid = ssid;
    m_newConnectionPath.clear();
    m_replacedConnection = useSaved ? QString() : saved;
    m_joinTimer.start();
    Q_EMIT changed();

    if (!useSaved) {
        startNewConnection(ssid, password, hidden);
        return;
    }
    const int id = m_joinId;
    call(kRoot, kService, QStringLiteral("ActivateConnection"),
         {QVariant::fromValue(QDBusObjectPath(saved)), QVariant::fromValue(QDBusObjectPath(m_wifiDevice)),
          QVariant::fromValue(QDBusObjectPath(QStringLiteral("/")))},
         [this, id](const QDBusMessage &r) {
             if (id == m_joinId && m_connecting && r.type() == QDBusMessage::ErrorMessage) {
                 joinFailed(tr("We couldn't connect. Type the password and try again."), true);
             }
         });
}

void NetworkModel::startNewConnection(const QString &ssid, const QString &password, bool hidden)
{
    const QByteArray raw = ssid.toUtf8();
    const AccessPoint *ap = bestFor(raw);
    const Security sec = ap ? securityOf(ap->flags, ap->wpa, ap->rsn) : (password.isEmpty() ? Open : Psk);

    NMSettings s;
    s[QStringLiteral("connection")] = {{QStringLiteral("id"), ssid},
                                       {QStringLiteral("type"), QStringLiteral("802-11-wireless")}};
    if (!m_canModifySystem) {
        // Standard accounts may only save networks for themselves.
        s[QStringLiteral("connection")].insert(QStringLiteral("permissions"),
            QStringList{QStringLiteral("user:%1:").arg(qEnvironmentVariable("USER"))});
    }
    QVariantMap wireless{{QStringLiteral("ssid"), raw}, {QStringLiteral("mode"), QStringLiteral("infrastructure")}};
    if (hidden) wireless.insert(QStringLiteral("hidden"), true);
    s[QStringLiteral("802-11-wireless")] = wireless;

    const QString secKey = QStringLiteral("802-11-wireless-security");
    const QString keyMgmt = QStringLiteral("key-mgmt");
    switch (sec) {
    case Psk: s[secKey] = {{keyMgmt, QStringLiteral("wpa-psk")}, {QStringLiteral("psk"), password}}; break;
    case Sae: s[secKey] = {{keyMgmt, QStringLiteral("sae")}, {QStringLiteral("psk"), password}}; break;
    case Owe: s[secKey] = {{keyMgmt, QStringLiteral("owe")}}; break;
    case Wep: s[secKey] = {{keyMgmt, QStringLiteral("none")}, {QStringLiteral("wep-key0"), password}}; break;
    default: break;
    }

    const int id = m_joinId;
    call(kRoot, kService, QStringLiteral("AddAndActivateConnection"),
         {QVariant::fromValue(s), QVariant::fromValue(QDBusObjectPath(m_wifiDevice)),
          QVariant::fromValue(QDBusObjectPath(ap ? ap->path : QStringLiteral("/")))},
         [this, id](const QDBusMessage &r) {
             const bool current = id == m_joinId && m_connecting;
             if (r.type() == QDBusMessage::ErrorMessage) {
                 if (!current) return;
                 const QString name = r.errorName();
                 if (name.contains(QLatin1String("PermissionDenied")) || name.contains(QLatin1String("NotAuthorized"))) {
                     joinFailed(tr("This account isn't allowed to change Wi-Fi. Ask the person who set up this computer."));
                 } else if (name.contains(QLatin1String("InvalidProperty"))) {
                     joinFailed(tr("That password didn't work. Check it and try again."), true);
                 } else {
                     joinFailed(tr("We couldn't connect to this network. Try again, or pick another one."));
                 }
                 return;
             }
             const QString path = r.arguments().value(0).value<QDBusObjectPath>().path();
             if (current) m_newConnectionPath = path;
             else if (id != m_joinId || m_connectedName != m_joinSsid) removeConnection(path); // cancelled or already failed
         }, 30000);
}

void NetworkModel::onDeviceStateChanged(uint newState, uint, uint reason)
{
    if (!m_connecting) return;
    m_authTimer.stop();
    if (newState == kDevActivated) {
        joinSucceeded();
    } else if (newState == kDevNeedAuth) {
        // A normal join passes through here once with no reason while the saved password is
        // fetched. Coming back with a reason means the Wi-Fi box rejected it.
        if (reason != 0) joinFailed(tr("That password didn't work. Check it and try again."), true);
        else m_authTimer.start();
    } else if (newState == kDevFailed) {
        switch (reason) {
        case 7: case 8: case 9: case 10:
            joinFailed(tr("That password didn't work. Check it and try again."), true);
            break;
        case 5: case 15: case 16: case 17:
            joinFailed(tr("Your Wi-Fi box didn't answer properly. Try turning it off and on, then try again."));
            break;
        case 53:
            joinFailed(tr("We can't find that network any more. Check the name, or move closer to your Wi-Fi box."));
            break;
        default:
            joinFailed(tr("We couldn't connect to this network. Try again, or pick another one."));
        }
    }
}

void NetworkModel::joinSucceeded()
{
    m_joinTimer.stop();
    m_authTimer.stop();
    m_connecting = false;
    if (!m_replacedConnection.isEmpty()) removeConnection(m_replacedConnection);
    m_replacedConnection.clear();
    m_newConnectionPath.clear();
    m_connectedName = m_joinSsid;
    Q_EMIT changed();
    Q_EMIT joined(m_joinSsid);
    loadSavedNetworks();
    refresh();
}

void NetworkModel::joinFailed(const QString &message, bool wrongPassword)
{
    if (!m_connecting) return;
    m_joinTimer.stop();
    m_authTimer.stop();
    m_connecting = false;
    m_error = message;
    m_wrongPassword = wrongPassword;
    if (!m_newConnectionPath.isEmpty()) removeConnection(m_newConnectionPath);
    m_newConnectionPath.clear();
    m_replacedConnection.clear();
    Q_EMIT changed();
    refresh();
}

void NetworkModel::cancelJoin()
{
    if (m_connecting) joinFailed(QString());
}

void NetworkModel::removeConnection(const QString &path)
{
    if (!path.isEmpty() && path != QLatin1String("/")) {
        call(path, kConnection, QStringLiteral("Delete"), {}, nullptr);
    }
}

void NetworkModel::openSignInPage()
{
    // Any plain http page makes the network show its own sign-in page.
    QDesktopServices::openUrl(QUrl(QStringLiteral("http://fedoraproject.org/static/hotspot.txt")));
}
