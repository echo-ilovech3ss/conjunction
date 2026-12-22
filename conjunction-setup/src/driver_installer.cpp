#include "driver_installer.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

DriverInstaller::DriverInstaller(QObject *parent)
    : QObject(parent)
{
}

void DriverInstaller::probe()
{
    auto *p = new QProcess(this);
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) p->deleteLater();
    });
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        const QJsonObject root = QJsonDocument::fromJson(p->readAllStandardOutput()).object();
        const QJsonObject nv = root.value(QStringLiteral("nvidia")).toObject();
        m_recommended = nv.value(QStringLiteral("recommended")).toBool(false);
        m_secureBoot = nv.value(QStringLiteral("secure_boot")).toBool(false);
        const QJsonArray gpus = root.value(QStringLiteral("gpus")).toArray();
        for (const auto &g : gpus) {
            const QJsonObject gpu = g.toObject();
            if (gpu.value(QStringLiteral("vendor")).toString().contains(QLatin1String("nvidia"), Qt::CaseInsensitive)) {
                m_cardName = gpu.value(QStringLiteral("name")).toString();
            }
        }
        Q_EMIT changed();
    });
    QTimer::singleShot(20000, p, [p] { p->kill(); });
    p->start(QStringLiteral("conj-hardware"), {QStringLiteral("status"), QStringLiteral("--json")});
}

void DriverInstaller::install()
{
    if (m_process) return;
    m_state = QStringLiteral("installing");
    m_progress = -1;
    m_error.clear();
    m_buffer.clear();

    m_process = new QProcess(this);
    m_process->setStandardErrorFile(QProcess::nullDevice());
    connect(m_process, &QProcess::readyReadStandardOutput, this, &DriverInstaller::readLines);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) finish(false, tr("The driver installer isn't available right now."));
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        readLines();
        if (m_state != QLatin1String("installing")) return;
        if (code == 126 || code == 127) {
            finish(false, tr("Your computer password is needed to install this. Try again and type it when asked."));
        } else {
            finish(false, tr("The driver couldn't be installed."));
        }
    });
    m_process->start(QStringLiteral("pkexec"), {QStringLiteral("conj-hardware"), QStringLiteral("install-nvidia")});
    Q_EMIT changed();
}

void DriverInstaller::readLines()
{
    if (!m_process) return;
    m_buffer += m_process->readAllStandardOutput();
    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QJsonObject o = QJsonDocument::fromJson(m_buffer.left(nl)).object();
        m_buffer.remove(0, nl + 1);
        if (o.contains(QStringLiteral("done"))) {
            const bool ok = o.value(QStringLiteral("done")).toBool();
            m_rebootRequired = o.value(QStringLiteral("reboot_required")).toBool(false);
            finish(ok, ok ? QString() : tr("The driver couldn't be installed."));
            return;
        }
        if (o.contains(QStringLiteral("progress"))) {
            const QJsonValue v = o.value(QStringLiteral("progress"));
            m_progress = v.isDouble() ? qBound(0, v.toInt(), 100) : -1;
            Q_EMIT changed();
        }
    }
}

void DriverInstaller::finish(bool ok, const QString &error)
{
    if (m_state != QLatin1String("installing")) return;
    m_state = ok ? QStringLiteral("done") : QStringLiteral("failed");
    m_error = error;
    if (m_process) {
        // Let the helper exit by itself; it may still be tidying up.
        connect(m_process, &QProcess::finished, m_process, &QObject::deleteLater);
        if (m_process->state() == QProcess::NotRunning) m_process->deleteLater();
        m_process = nullptr;
    }
    Q_EMIT changed();
    Q_EMIT finished(ok);
}
