#include "boot_health_backend.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTimer>

static constexpr int kTimeoutMs = 15000;

BootHealthBackend::BootHealthBackend(QObject *parent, const QString &osStateFile)
    : QObject(parent), m_osStateFile(osStateFile)
{
}

BootHealthBackend::~BootHealthBackend()
{
    if (m_proc) m_proc->disconnect(this);
}

void BootHealthBackend::refresh()
{
    if (m_proc) return;
    const QString tool = QStandardPaths::findExecutable(QStringLiteral("conj-health-check"));
    if (tool.isEmpty()) {
        apply(QByteArray());
        return;
    }
    auto *p = new QProcess(this);
    m_proc = p;
    auto done = [this, p](bool ok) {
        if (m_proc != p) return;
        m_proc = nullptr;
        p->deleteLater();
        apply(ok ? p->readAllStandardOutput() : QByteArray());
    };
    connect(p, &QProcess::finished, this, [done](int code, QProcess::ExitStatus status) {
        done(status == QProcess::NormalExit && code == 0);
    });
    connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) done(false);
    });
    QTimer::singleShot(kTimeoutMs, p, &QProcess::kill);
    p->setStandardInputFile(QProcess::nullDevice());
    Q_EMIT changed();
    p->start(tool, {QStringLiteral("--status"), QStringLiteral("--json")});
}

void BootHealthBackend::apply(const QByteArray &json)
{
    const QJsonObject health = QJsonDocument::fromJson(json).object();
    const QJsonObject records = health.value(QLatin1String("deployments")).toObject();
    QString booted = health.value(QLatin1String("digest")).toString();
    bool hasPrevious = health.value(QLatin1String("rollback_available")).toBool();
    bool queued = health.value(QLatin1String("rollback_queued")).toBool();

    // `bootc status` needs root, so without it the tool can't tell which version is running. The
    // summary that conj-update leaves for normal users can.
    QJsonObject os;
    if (QFile f(m_osStateFile); f.open(QIODevice::ReadOnly)) os = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonObject previous = os.value(QLatin1String("rollback")).toObject();
    if (booted.isEmpty()) {
        booted = os.value(QLatin1String("booted")).toObject().value(QLatin1String("digest")).toString();
        hasPrevious = !previous.isEmpty();
        queued = os.value(QLatin1String("rollback_queued")).toBool();
    }

    const QJsonObject record = records.value(booted).toObject();
    const bool healthy = record.value(QLatin1String("healthy")).toBool();
    m_available = !booted.isEmpty();
    m_maxFailures = qMax(1, health.value(QLatin1String("max_failures")).toInt(3));
    m_failures = qBound(0, record.value(QLatin1String("failures")).toInt(), m_maxFailures);
    m_lastProblem = record.value(QLatin1String("problems")).toArray().first().toString();

    if (m_available && queued) m_status = QStringLiteral("rollback-queued");
    else if (!m_available || health.isEmpty()) m_status = QStringLiteral("unknown");
    else m_status = healthy ? QStringLiteral("healthy") : QStringLiteral("verifying");

    // Same rules as why_not_roll_back() in conj-health-check.
    const QString previousDigest = previous.value(QLatin1String("digest")).toString();
    const QJsonObject previousRecord = records.value(previousDigest).toObject();
    const bool previousBroken = previousRecord.value(QLatin1String("failures")).toInt() >= m_maxFailures
                                && !previousRecord.value(QLatin1String("healthy")).toBool();
    if (queued) m_rollback = QStringLiteral("queued");
    else if (!hasPrevious) m_rollback = QStringLiteral("none");
    else if (m_status != QLatin1String("verifying") || previousBroken || previousDigest == booted)
        m_rollback = QStringLiteral("manual");
    else m_rollback = QStringLiteral("automatic");

    m_checked = true;
    Q_EMIT changed();
}
