#include "updates_backend.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTimer>

UpdatesBackend::UpdatesBackend(QObject *parent)
    : QObject(parent)
{
    refreshAll();
}

UpdatesBackend::~UpdatesBackend()
{
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
        m_proc->waitForFinished(500);
    }
    if (m_statusProc) m_statusProc->disconnect(this);
}

void UpdatesBackend::refreshAll()
{
    refreshUpdateStatus();
    refreshHardwareStatus();
}

void UpdatesBackend::refreshUpdateStatus()
{
    const QString bin = QStandardPaths::findExecutable(QStringLiteral("conj-update"));
    if (bin.isEmpty()) {
        m_updateToolAvailable = false;
        m_updateState = QStringLiteral("unknown");
        m_updateMessage = QStringLiteral("System update status isn't available right now.");
        Q_EMIT updateStateChanged();
        return;
    }

    QProcess p;
    p.start(bin, {QStringLiteral("status"), QStringLiteral("--json")});
    const bool ok = p.waitForFinished(4000) && p.exitCode() == 0;
    applyUpdateStatus(ok, p.readAllStandardOutput());
}

void UpdatesBackend::refreshStatus()
{
    const QString bin = QStandardPaths::findExecutable(QStringLiteral("conj-update"));
    if (m_busy || m_statusProc || bin.isEmpty()) return;
    auto *p = new QProcess(this);
    m_statusProc = p;
    auto done = [this, p](bool ok) {
        if (m_statusProc != p) return;
        m_statusProc = nullptr;
        p->deleteLater();
        applyUpdateStatus(ok, p->readAllStandardOutput());
    };
    connect(p, &QProcess::finished, this, [done](int code, QProcess::ExitStatus status) {
        done(status == QProcess::NormalExit && code == 0);
    });
    connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) done(false);
    });
    QTimer::singleShot(10000, p, &QProcess::kill);
    p->start(bin, {QStringLiteral("status"), QStringLiteral("--json")});
}

void UpdatesBackend::applyUpdateStatus(bool ok, const QByteArray &json)
{
    if (!ok) {
        m_updateToolAvailable = true;
        m_updateState = QStringLiteral("unknown");
        m_updateMessage = QStringLiteral("Couldn't read update status right now. Try checking again.");
        Q_EMIT updateStateChanged();
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject()) {
        m_updateToolAvailable = true;
        m_updateState = QStringLiteral("unknown");
        m_updateMessage = QStringLiteral("Couldn't read update status right now.");
        Q_EMIT updateStateChanged();
        return;
    }

    const QJsonObject obj = doc.object();
    m_updateToolAvailable = true;
    m_updateState = obj.value(QStringLiteral("state")).toString(QStringLiteral("unknown"));
    m_currentVersion = obj.value(QStringLiteral("version")).toString();
    m_stagedVersion = obj.value(QStringLiteral("staged_version")).toString();
    m_canRollback = obj.value(QStringLiteral("can_rollback")).toBool(false);
    m_lastChecked = obj.value(QStringLiteral("last_checked")).toString();
    m_updateMessage = obj.value(QStringLiteral("message")).toString();
    if (m_updateState == QLatin1String("staged") && !m_rebootRequired) {
        m_rebootRequired = true;
        Q_EMIT rebootRequiredChanged();
    }
    Q_EMIT updateStateChanged();
}

void UpdatesBackend::refreshHardwareStatus()
{
    const QString bin = QStandardPaths::findExecutable(QStringLiteral("conj-hardware"));
    if (bin.isEmpty()) {
        m_hardwareToolAvailable = false;
        m_gpus.clear();
        m_nvidiaPresent = false;
        m_nvidiaSupported = false;
        m_nvidiaDriverActive = false;
        m_nvidiaReason = QStringLiteral("Your built-in graphics driver is active and ready to use.");
        Q_EMIT hardwareStateChanged();
        return;
    }

    QProcess p;
    p.start(bin, {QStringLiteral("status"), QStringLiteral("--json")});
    if (!p.waitForFinished(4000) || p.exitCode() != 0) {
        m_hardwareToolAvailable = true;
        m_gpus.clear();
        m_nvidiaPresent = false;
        m_nvidiaReason = QStringLiteral("Couldn't check graphics hardware right now.");
        Q_EMIT hardwareStateChanged();
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(p.readAllStandardOutput());
    if (!doc.isObject()) {
        m_hardwareToolAvailable = true;
        Q_EMIT hardwareStateChanged();
        return;
    }

    const QJsonObject obj = doc.object();
    m_hardwareToolAvailable = true;
    m_gpus.clear();
    const QJsonArray arr = obj.value(QStringLiteral("gpus")).toArray();
    for (const QJsonValue &v : arr) {
        const QJsonObject g = v.toObject();
        m_gpus.append(QVariantMap{
            {QStringLiteral("vendor"), g.value(QStringLiteral("vendor")).toString()},
            {QStringLiteral("name"), g.value(QStringLiteral("name")).toString()},
        });
    }
    const QJsonObject nv = obj.value(QStringLiteral("nvidia")).toObject();
    m_nvidiaPresent = nv.value(QStringLiteral("present")).toBool(false);
    m_nvidiaSupported = nv.value(QStringLiteral("supported")).toBool(false);
    m_nvidiaDriverActive = nv.value(QStringLiteral("driver_active")).toBool(false);
    m_nvidiaSecureBoot = nv.value(QStringLiteral("secure_boot")).toBool(false);
    m_nvidiaRecommended = nv.value(QStringLiteral("recommended")).toBool(false);
    m_nvidiaReason = nv.value(QStringLiteral("reason")).toString();
    if (obj.value(QStringLiteral("reboot_required")).toBool(false) && !m_rebootRequired) {
        m_rebootRequired = true;
        Q_EMIT rebootRequiredChanged();
    }
    Q_EMIT hardwareStateChanged();
}

void UpdatesBackend::runPkexecAction(
    const QString &task, const QString &tool, const QString &subcmd, const QString &startMsg)
{
    if (m_busy) return;
    if (QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty()) {
        m_lastError = QStringLiteral("Administrator permission tool isn't available right now.");
        Q_EMIT actionChanged();
        return;
    }
    if (QStandardPaths::findExecutable(tool).isEmpty()) {
        m_lastError = QStringLiteral("This feature isn't installed on this computer yet.");
        Q_EMIT actionChanged();
        return;
    }

    m_busy = true;
    m_activeTask = task;
    m_progress = -1;
    m_progressMessage = startMsg;
    m_lastError.clear();
    m_stdoutBuf.clear();
    Q_EMIT actionChanged();

    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
        if (!m_proc) return;
        m_stdoutBuf.append(m_proc->readAllStandardOutput());
        int idx;
        while ((idx = m_stdoutBuf.indexOf('\n')) >= 0) {
            const QByteArray line = m_stdoutBuf.left(idx).trimmed();
            m_stdoutBuf.remove(0, idx + 1);
            if (!line.isEmpty()) handleActionLine(line);
        }
    });
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus status) {
        if (!m_stdoutBuf.trimmed().isEmpty()) {
            handleActionLine(m_stdoutBuf.trimmed());
            m_stdoutBuf.clear();
        }
        const bool failed = (status != QProcess::NormalExit || code != 0);
        if (failed && m_lastError.isEmpty()) {
            if (code == 126 || code == 127) {
                m_lastError = QStringLiteral("Cancelled — no changes were made.");
            } else {
                m_lastError = QStringLiteral("Couldn't finish right now. Please try again.");
            }
        }
        m_busy = false;
        m_activeTask.clear();
        m_progress = -1;
        if (m_proc) {
            m_proc->deleteLater();
            m_proc = nullptr;
        }
        Q_EMIT actionChanged();
        refreshAll();
    });

    m_proc->start(QStringLiteral("pkexec"), {tool, subcmd});
}

void UpdatesBackend::handleActionLine(const QByteArray &rawLine)
{
    const QJsonDocument doc = QJsonDocument::fromJson(rawLine);
    if (!doc.isObject()) return;
    const QJsonObject obj = doc.object();

    if (obj.contains(QStringLiteral("progress"))) {
        const QJsonValue pv = obj.value(QStringLiteral("progress"));
        m_progress = pv.isNull() ? -1 : qBound(0, pv.toInt(-1), 100);
    }
    if (obj.contains(QStringLiteral("message"))) {
        const QString msg = obj.value(QStringLiteral("message")).toString();
        if (!msg.isEmpty()) m_progressMessage = msg;
    }
    if (obj.contains(QStringLiteral("done"))) {
        if (obj.value(QStringLiteral("done")).toBool()) {
            if (obj.value(QStringLiteral("reboot_required")).toBool()) {
                m_rebootRequired = true;
                Q_EMIT rebootRequiredChanged();
            }
            m_progress = 100;
        } else {
            const QString err = obj.value(QStringLiteral("error")).toString();
            m_lastError = err.isEmpty()
                ? QStringLiteral("Couldn't finish right now. Nothing was changed.")
                : err;
        }
    }
    Q_EMIT actionChanged();
}

void UpdatesBackend::checkForUpdates()
{
    runPkexecAction(QStringLiteral("check"), QStringLiteral("conj-update"),
                    QStringLiteral("check"), QStringLiteral("Checking for updates…"));
}

void UpdatesBackend::installUpdate()
{
    runPkexecAction(QStringLiteral("install"), QStringLiteral("conj-update"),
                    QStringLiteral("install"), QStringLiteral("Downloading and installing update…"));
}

void UpdatesBackend::rollbackUpdate()
{
    runPkexecAction(QStringLiteral("rollback"), QStringLiteral("conj-update"),
                    QStringLiteral("rollback"), QStringLiteral("Going back to the previous version…"));
}

void UpdatesBackend::installNvidiaDriver()
{
    runPkexecAction(QStringLiteral("nvidia"), QStringLiteral("conj-hardware"),
                    QStringLiteral("install-nvidia"), QStringLiteral("Installing NVIDIA graphics driver…"));
}

void UpdatesBackend::restartComputer()
{
    if (!QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")})) {
        m_lastError = QStringLiteral("Please restart your computer from the top-right menu to finish.");
        Q_EMIT actionChanged();
    }
}

void UpdatesBackend::clearError()
{
    if (m_lastError.isEmpty()) return;
    m_lastError.clear();
    Q_EMIT actionChanged();
}
