#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <functional>

// Asynchronous NetworkManager client for the Wi-Fi step. Talks D-Bus directly so the
// Wi-Fi password never appears in a process argument list, a file we write, or a log.
class NetworkModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool hasWifi READ hasWifi NOTIFY changed)
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled NOTIFY changed)
    Q_PROPERTY(bool wifiBlocked READ wifiBlocked NOTIFY changed)
    Q_PROPERTY(bool online READ online NOTIFY changed)
    Q_PROPERTY(bool needsSignIn READ needsSignIn NOTIFY changed)
    Q_PROPERTY(bool wired READ wired NOTIFY changed)
    Q_PROPERTY(QString connectedName READ connectedName NOTIFY changed)
    Q_PROPERTY(QVariantList networks READ networks NOTIFY networksChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
    Q_PROPERTY(bool connecting READ connecting NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool wrongPassword READ wrongPassword NOTIFY changed)

public:
    explicit NetworkModel(QObject *parent = nullptr);

    bool ready() const { return m_ready; }
    bool available() const { return m_available; }
    bool hasWifi() const { return !m_wifiDevice.isEmpty(); }
    bool wifiEnabled() const { return m_wifiEnabled; }
    bool wifiBlocked() const { return m_wifiBlocked; }
    bool online() const { return m_online; }
    bool needsSignIn() const { return m_portal; }
    bool wired() const { return m_wired; }
    QString connectedName() const { return m_connectedName; }
    QVariantList networks() const { return m_networks; }
    bool scanning() const { return m_scanning; }
    bool connecting() const { return m_connecting; }
    QString error() const { return m_error; }
    bool wrongPassword() const { return m_wrongPassword; }

    // The Wi-Fi page is on screen: keep the list fresh.
    Q_INVOKABLE void setActive(bool active);
    Q_INVOKABLE void rescan();
    Q_INVOKABLE void turnOnWifi();
    Q_INVOKABLE void join(const QString &ssid, const QString &password, bool hidden = false);
    Q_INVOKABLE void cancelJoin();
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void openSignInPage();

Q_SIGNALS:
    void changed();
    void networksChanged();
    void joined(const QString &ssid);

private Q_SLOTS:
    void onPropertiesChanged(const QString &iface, const QVariantMap &props, const QStringList &invalidated);
    void onDeviceStateChanged(uint newState, uint oldState, uint reason);

private:
    struct AccessPoint {
        QString path;
        QByteArray ssid;
        int strength = 0;
        uint flags = 0;
        uint wpa = 0;
        uint rsn = 0;
    };
    using Reply = std::function<void(const QDBusMessage &)>;

    void call(const QString &path, const QString &iface, const QString &method,
              const QVariantList &args, Reply done, int timeoutMs = 15000);
    void getAll(const QString &path, const QString &iface, std::function<void(const QVariantMap &)> done);
    void refresh();
    void loadDevices(int gen);
    void loadAccessPoints(int gen);
    void loadSavedNetworks();
    void rebuildNetworks();
    void setWifiDevice(const QString &path);
    void startNewConnection(const QString &ssid, const QString &password, bool hidden);
    void joinFailed(const QString &message, bool wrongPassword = false);
    void joinSucceeded();
    void removeConnection(const QString &path);
    const AccessPoint *bestFor(const QByteArray &ssid) const;

    QDBusConnection m_bus;
    QTimer m_refreshTimer;   // debounce
    QTimer m_pollTimer;      // while the page is visible
    QTimer m_joinTimer;      // give up on a join attempt
    QTimer m_authTimer;      // stuck waiting for a password
    int m_generation = 0;
    int m_joinId = 0;

    bool m_ready = false;
    bool m_available = false;
    bool m_wifiEnabled = true;
    bool m_wifiBlocked = false;
    bool m_online = false;
    bool m_portal = false;
    bool m_wired = false;
    bool m_scanning = false;
    bool m_connecting = false;
    bool m_wrongPassword = false;
    bool m_canModifySystem = true;
    QString m_connectedName;
    QString m_error;
    QString m_wifiDevice;
    QString m_activeAp;
    QVariantList m_networks;
    QMap<QString, AccessPoint> m_aps;
    QMap<QByteArray, QString> m_saved;

    QString m_joinSsid;
    QString m_newConnectionPath;   // only connections created by us are ever removed
    QString m_replacedConnection;
};
