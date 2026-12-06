#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

class WindowsBackend : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString wineVersion READ wineVersion NOTIFY statusChanged)
    Q_PROPERTY(bool ntsyncAvailable READ ntsyncAvailable NOTIFY statusChanged)
    Q_PROPERTY(bool dxvkAvailable READ dxvkAvailable NOTIFY statusChanged)
    Q_PROPERTY(bool vkd3dAvailable READ vkd3dAvailable NOTIFY statusChanged)
    Q_PROPERTY(bool vulkanHardware READ vulkanHardware NOTIFY statusChanged)
    Q_PROPERTY(bool gamemodeAvailable READ gamemodeAvailable NOTIFY statusChanged)
    Q_PROPERTY(bool mangohudAvailable READ mangohudAvailable NOTIFY statusChanged)
    Q_PROPERTY(bool gamescopeAvailable READ gamescopeAvailable NOTIFY statusChanged)
    Q_PROPERTY(QString prefixPath READ prefixPath NOTIFY statusChanged)
    Q_PROPERTY(bool prefixProvisioned READ prefixProvisioned NOTIFY statusChanged)
    Q_PROPERTY(QString windowsVersion READ windowsVersion WRITE setWindowsVersion NOTIFY configChanged)
    Q_PROPERTY(bool waylandDriver READ waylandDriver WRITE setWaylandDriver NOTIFY configChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)

public:
    explicit WindowsBackend(QObject *parent = nullptr);
    ~WindowsBackend() override = default;

    QString wineVersion() const { return m_wineVersion; }
    bool ntsyncAvailable() const { return m_ntsyncAvailable; }
    bool dxvkAvailable() const { return m_dxvkAvailable; }
    bool vkd3dAvailable() const { return m_vkd3dAvailable; }
    bool vulkanHardware() const { return m_vulkanHardware; }
    bool gamemodeAvailable() const { return m_gamemodeAvailable; }
    bool mangohudAvailable() const { return m_mangohudAvailable; }
    bool gamescopeAvailable() const { return m_gamescopeAvailable; }
    QString prefixPath() const { return m_prefixPath; }
    bool prefixProvisioned() const { return m_prefixProvisioned; }
    QString windowsVersion() const { return m_windowsVersion; }
    void setWindowsVersion(const QString &ver);
    bool waylandDriver() const { return m_waylandDriver; }
    void setWaylandDriver(bool enabled);
    QString statusMessage() const { return m_statusMessage; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void openDriveC();
    Q_INVOKABLE void openWineCfg();
    Q_INVOKABLE void installRuntime(const QString &runtimeId);
    Q_INVOKABLE void provisionDefaultPrefix();

Q_SIGNALS:
    void statusChanged();
    void configChanged();
    void statusMessageChanged();

private:
    void loadConfig();
    void saveConfig();

    QString m_wineVersion = QStringLiteral("Checking...");
    bool m_ntsyncAvailable = false;
    bool m_dxvkAvailable = false;
    bool m_vkd3dAvailable = false;
    bool m_vulkanHardware = false;
    bool m_gamemodeAvailable = false;
    bool m_mangohudAvailable = false;
    bool m_gamescopeAvailable = false;
    QString m_prefixPath;
    bool m_prefixProvisioned = false;
    QString m_windowsVersion = QStringLiteral("win11");
    bool m_waylandDriver = false;
    QString m_statusMessage;
};
