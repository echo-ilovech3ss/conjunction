#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>

// "System Health & Recovery" card: whether the running version starts properly and whether there is
// a previous one to go back to. Waiting updates and going back itself belong to UpdatesBackend.
class BootHealthBackend : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool checked READ checked NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(int failures READ failures NOTIFY changed)
    Q_PROPERTY(int maxFailures READ maxFailures NOTIFY changed)
    Q_PROPERTY(QString lastProblem READ lastProblem NOTIFY changed)
    Q_PROPERTY(QString rollback READ rollback NOTIFY changed)

public:
    explicit BootHealthBackend(QObject *parent = nullptr,
                               const QString &osStateFile = QStringLiteral("/var/lib/conjunction/os-state.json"));
    ~BootHealthBackend() override;

    bool checked() const { return m_checked; } // false until the first answer arrives
    bool busy() const { return m_proc; }
    bool available() const { return m_available; } // false when this isn't a bootc system
    QString status() const { return m_status; } // "healthy" | "verifying" | "rollback-queued" | "unknown"
    int failures() const { return m_failures; }
    int maxFailures() const { return m_maxFailures; }
    QString lastProblem() const { return m_lastProblem; }
    // "automatic": also happens by itself after maxFailures bad starts. "manual": only when asked.
    QString rollback() const { return m_rollback; } // "none" | "manual" | "automatic" | "queued"

    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void changed();

private:
    void apply(const QByteArray &json);

    const QString m_osStateFile;
    bool m_checked = false;
    bool m_available = false;
    QString m_status = QStringLiteral("unknown");
    int m_failures = 0;
    int m_maxFailures = 3;
    QString m_lastProblem;
    QString m_rollback = QStringLiteral("none");
    QProcess *m_proc = nullptr;
};
