#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <functional>

class QFileDialog;

// "Sync Bluetooth Keys from Windows" card. conj-sync-bt-keys does all the work. Only device
// addresses and the kind of key are kept from its output, never a key itself.
class BtSyncBackend : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool toolAvailable READ toolAvailable NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString activity READ activity NOTIFY changed)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    Q_PROPERTY(QStringList windowsDrives READ windowsDrives NOTIFY changed)
    Q_PROPERTY(bool needsRestart READ needsRestart NOTIFY changed)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY changed)
    Q_PROPERTY(QString statusKind READ statusKind NOTIFY changed)

public:
    explicit BtSyncBackend(QObject *parent = nullptr);
    ~BtSyncBackend() override;

    bool toolAvailable() const;
    bool busy() const { return m_proc; }
    QString activity() const { return m_activity; } // "" | "scan" | "sync" | "restart"
    // {address, adapter, kind: "classic" | "ble" | "both", result: "" | "synced" | "unpaired"}
    QVariantList devices() const { return m_devices; }
    QStringList windowsDrives() const { return m_windowsDrives; } // hives to choose from
    bool needsRestart() const { return m_needsRestart; } // keys are written but not loaded yet
    QString statusMessage() const { return m_statusMessage; }
    QString statusKind() const { return m_statusKind; } // "info" | "success" | "error"

    Q_INVOKABLE void scan();
    Q_INVOKABLE void chooseFile();
    Q_INVOKABLE void scanFile(const QString &path); // a SYSTEM hive or an exported .reg file
    Q_INVOKABLE void sync();
    Q_INVOKABLE void restartBluetooth();

Q_SIGNALS:
    void changed();

private:
    using Done = std::function<void(int exitCode, const QString &out, const QString &err)>;

    void startScan(const QStringList &source);
    void finishScan(QStringList source, int code, const QString &out, const QString &err);
    void finishSync(int code, const QString &out, const QString &err);
    void run(const QString &activity, const QString &program, const QStringList &args, int timeoutMs, Done done);
    void setStatus(const QString &message, const char *kind = "info");

    QStringList m_source; // tool arguments naming what the last good scan read
    QVariantList m_devices;
    QStringList m_windowsDrives;
    bool m_needsRestart = false;
    QString m_statusMessage;
    QString m_statusKind = QStringLiteral("info");
    QString m_activity;
    QProcess *m_proc = nullptr;
    QPointer<QFileDialog> m_dialog;
};
