#pragma once

#include <QObject>
#include <QString>

class SystemInfo : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString osName READ osName CONSTANT)
    Q_PROPERTY(QString osKernel READ osKernel CONSTANT)
    Q_PROPERTY(QString cpuModel READ cpuModel CONSTANT)
    Q_PROPERTY(QString memoryTotal READ memoryTotal CONSTANT)
    Q_PROPERTY(QString graphicsDevice READ graphicsDevice CONSTANT)
    Q_PROPERTY(QString desktopSession READ desktopSession CONSTANT)
    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(QString userDisplayName READ userDisplayName CONSTANT)
    Q_PROPERTY(QString creatorCredit READ creatorCredit CONSTANT)
    Q_PROPERTY(QString avatarSource READ avatarSource NOTIFY avatarChanged)
    Q_PROPERTY(bool hasAvatar READ hasAvatar NOTIFY avatarChanged)
    Q_PROPERTY(QString uptime READ uptime NOTIFY uptimeChanged)

public:
    explicit SystemInfo(QObject *parent = nullptr);
    ~SystemInfo() override;

    QString osName() const;
    QString osKernel() const;
    QString cpuModel() const;
    QString memoryTotal() const;
    QString graphicsDevice() const;
    QString desktopSession() const;
    QString userName() const;
    QString userDisplayName() const;
    QString creatorCredit() const;
    QString avatarSource() const;
    bool hasAvatar() const;
    QString uptime() const;

    Q_INVOKABLE bool pickAvatar();
    Q_INVOKABLE void openSetupAssistant();

Q_SIGNALS:
    void uptimeChanged();
    void avatarChanged();

private:
    void probeSystem();

    QString m_osName = "Conjunction OS 45";
    QString m_osKernel = "Linux";
    QString m_cpuModel = "x86_64 Processor";
    QString m_memoryTotal = "16.0 GB";
    QString m_graphicsDevice = "Generic DRM / KMS Controller";
    QString m_desktopSession = "Conjunction (KWin Wayland)";
    QString m_userName = "user";
    QString m_userDisplayName = "User";
    QString m_creatorCredit = "Shreyas (@echo-ilovech3ss)";
    bool m_hasAvatar = false;
    int m_avatarRevision = 1;
};
