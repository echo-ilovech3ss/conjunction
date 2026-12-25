#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>

// "Startup Disk" page: which system the firmware starts, and one-shot restarts into
// Windows. All firmware work is done by conj-dualboot / conj-reboot-windows.
class StartupDiskBackend : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool checked READ checked NOTIFY statusChanged)
    Q_PROPERTY(bool windowsAvailable READ windowsAvailable NOTIFY statusChanged)
    Q_PROPERTY(QString windowsLabel READ windowsLabel NOTIFY statusChanged)
    Q_PROPERTY(QString windowsEntryId READ windowsEntryId NOTIFY statusChanged)
    Q_PROPERTY(QString conjunctionEntryId READ conjunctionEntryId NOTIFY statusChanged)
    Q_PROPERTY(QString defaultOs READ defaultOs NOTIFY statusChanged)
    Q_PROPERTY(bool bootOrderMatches READ bootOrderMatches NOTIFY statusChanged)
    Q_PROPERTY(QString rtcMode READ rtcMode NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusMessageChanged)

public:
    explicit StartupDiskBackend(QObject *parent = nullptr);
    ~StartupDiskBackend() override;

    bool checked() const { return m_checked; } // false until the first answer arrives
    bool windowsAvailable() const { return !m_windowsEntryId.isEmpty(); }
    QString windowsLabel() const { return m_windowsLabel; }
    QString windowsEntryId() const { return m_windowsEntryId; }
    QString conjunctionEntryId() const { return m_conjunctionEntryId; }
    QString defaultOs() const { return m_defaultOs; }
    bool bootOrderMatches() const { return m_bootOrderMatches; }
    QString rtcMode() const { return m_rtcMode; } // "local" | "utc", what the clock uses now
    bool busy() const { return m_query || m_action; }
    QString statusMessage() const { return m_statusMessage; }
    bool statusIsError() const { return m_statusIsError; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setDefaultOs(const QString &os);
    Q_INVOKABLE void restartIntoWindows();

    // Same rule as plan_boot_order() in conj_dualboot.py: default first, the other second.
    static bool orderMatches(const QStringList &order, const QString &defaultOs,
                             const QString &windows, const QString &conjunction);

Q_SIGNALS:
    void statusChanged();
    void busyChanged();
    void statusMessageChanged();

private:
    void queryStatus();
    void applyStatus(bool ok, const QByteArray &json);
    void runElevated(const QStringList &command, std::function<void(int exitCode)> done);
    void setMessage(const QString &message, bool isError = false);

    bool m_checked = false;
    QString m_windowsLabel;
    QString m_windowsEntryId;
    QString m_conjunctionEntryId;
    QString m_defaultOs = QStringLiteral("conjunction");
    bool m_bootOrderMatches = false;
    QString m_rtcMode = QStringLiteral("utc");
    QString m_statusMessage;
    bool m_statusIsError = false;
    QProcess *m_query = nullptr;
    QProcess *m_action = nullptr;
};
