#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class UpdatesBackend : public QObject {
    Q_OBJECT

    // System updates (`conj-update`)
    Q_PROPERTY(bool updateToolAvailable READ updateToolAvailable NOTIFY updateStateChanged)
    Q_PROPERTY(QString updateState READ updateState NOTIFY updateStateChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion NOTIFY updateStateChanged)
    Q_PROPERTY(QString stagedVersion READ stagedVersion NOTIFY updateStateChanged)
    Q_PROPERTY(bool canRollback READ canRollback NOTIFY updateStateChanged)
    Q_PROPERTY(QString lastChecked READ lastChecked NOTIFY updateStateChanged)
    Q_PROPERTY(QString updateMessage READ updateMessage NOTIFY updateStateChanged)

    // Graphics driver (`conj-hardware`)
    Q_PROPERTY(bool hardwareToolAvailable READ hardwareToolAvailable NOTIFY hardwareStateChanged)
    Q_PROPERTY(QVariantList gpus READ gpus NOTIFY hardwareStateChanged)
    Q_PROPERTY(bool nvidiaPresent READ nvidiaPresent NOTIFY hardwareStateChanged)
    Q_PROPERTY(bool nvidiaSupported READ nvidiaSupported NOTIFY hardwareStateChanged)
    Q_PROPERTY(bool nvidiaDriverActive READ nvidiaDriverActive NOTIFY hardwareStateChanged)
    Q_PROPERTY(bool nvidiaSecureBoot READ nvidiaSecureBoot NOTIFY hardwareStateChanged)
    Q_PROPERTY(bool nvidiaRecommended READ nvidiaRecommended NOTIFY hardwareStateChanged)
    Q_PROPERTY(QString nvidiaReason READ nvidiaReason NOTIFY hardwareStateChanged)
    Q_PROPERTY(bool rebootRequired READ rebootRequired NOTIFY rebootRequiredChanged)

    // Running action state
    Q_PROPERTY(bool busy READ busy NOTIFY actionChanged)
    Q_PROPERTY(QString activeTask READ activeTask NOTIFY actionChanged)
    Q_PROPERTY(int progress READ progress NOTIFY actionChanged)
    Q_PROPERTY(QString progressMessage READ progressMessage NOTIFY actionChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY actionChanged)

public:
    explicit UpdatesBackend(QObject *parent = nullptr);
    ~UpdatesBackend() override;

    bool updateToolAvailable() const { return m_updateToolAvailable; }
    QString updateState() const { return m_updateState; }
    QString currentVersion() const { return m_currentVersion; }
    QString stagedVersion() const { return m_stagedVersion; }
    bool canRollback() const { return m_canRollback; }
    QString lastChecked() const { return m_lastChecked; }
    QString updateMessage() const { return m_updateMessage; }

    bool hardwareToolAvailable() const { return m_hardwareToolAvailable; }
    QVariantList gpus() const { return m_gpus; }
    bool nvidiaPresent() const { return m_nvidiaPresent; }
    bool nvidiaSupported() const { return m_nvidiaSupported; }
    bool nvidiaDriverActive() const { return m_nvidiaDriverActive; }
    bool nvidiaSecureBoot() const { return m_nvidiaSecureBoot; }
    bool nvidiaRecommended() const { return m_nvidiaRecommended; }
    QString nvidiaReason() const { return m_nvidiaReason; }
    bool rebootRequired() const { return m_rebootRequired; }

    bool busy() const { return m_busy; }
    QString activeTask() const { return m_activeTask; }
    int progress() const { return m_progress; }
    QString progressMessage() const { return m_progressMessage; }
    QString lastError() const { return m_lastError; }

    Q_INVOKABLE void refreshAll();
    Q_INVOKABLE void refreshStatus(); // update status only, without blocking the window
    Q_INVOKABLE void checkForUpdates();
    Q_INVOKABLE void installUpdate();
    Q_INVOKABLE void rollbackUpdate();
    Q_INVOKABLE void installNvidiaDriver();
    Q_INVOKABLE void restartComputer();
    Q_INVOKABLE void clearError();

Q_SIGNALS:
    void updateStateChanged();
    void hardwareStateChanged();
    void rebootRequiredChanged();
    void actionChanged();

private:
    void refreshUpdateStatus();
    void applyUpdateStatus(bool ok, const QByteArray &json);
    void refreshHardwareStatus();
    void runPkexecAction(const QString &task, const QString &tool, const QString &subcmd, const QString &startMsg);
    void handleActionLine(const QByteArray &rawLine);

    bool m_updateToolAvailable = false;
    QString m_updateState = QStringLiteral("unknown");
    QString m_currentVersion;
    QString m_stagedVersion;
    bool m_canRollback = false;
    QString m_lastChecked;
    QString m_updateMessage;

    bool m_hardwareToolAvailable = false;
    QVariantList m_gpus;
    bool m_nvidiaPresent = false;
    bool m_nvidiaSupported = false;
    bool m_nvidiaDriverActive = false;
    bool m_nvidiaSecureBoot = false;
    bool m_nvidiaRecommended = false;
    QString m_nvidiaReason;
    bool m_rebootRequired = false;

    bool m_busy = false;
    QString m_activeTask;
    int m_progress = -1;
    QString m_progressMessage;
    QString m_lastError;
    QByteArray m_stdoutBuf;
    QProcess *m_proc = nullptr;
    QProcess *m_statusProc = nullptr;
};
