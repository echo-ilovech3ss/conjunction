#include "startup_disk_backend.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

static const QString kDualBoot = QStringLiteral("/usr/bin/conj-dualboot");
static const QString kRebootWindows = QStringLiteral("/usr/bin/conj-reboot-windows");
static constexpr int kStatusTimeoutMs = 10000;

static QString osName(const QString &os)
{
    return os == QLatin1String("windows") ? QStringLiteral("Windows") : QStringLiteral("Conjunction OS");
}

// Third line of /etc/adjtime, as read_adjtime_mode() in conj_dualboot.py. No file means UTC.
static QString readRtcMode()
{
    QFile f(QStringLiteral("/etc/adjtime"));
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("utc");
    const QList<QByteArray> lines = f.readAll().split('\n');
    return lines.size() >= 3 && lines.at(2).trimmed().toUpper() == "LOCAL"
        ? QStringLiteral("local") : QStringLiteral("utc");
}

// The page asks for the status when it opens, so starting Settings costs nothing extra.
StartupDiskBackend::StartupDiskBackend(QObject *parent)
    : QObject(parent)
{
}

StartupDiskBackend::~StartupDiskBackend()
{
    for (QProcess *p : {m_query, m_action}) {
        if (p) p->disconnect(this);
    }
}

bool StartupDiskBackend::orderMatches(const QStringList &order, const QString &defaultOs,
                                      const QString &windows, const QString &conjunction)
{
    QStringList head = defaultOs == QLatin1String("windows")
        ? QStringList{windows, conjunction} : QStringList{conjunction, windows};
    head.removeAll(QString());
    return !head.isEmpty() && order.mid(0, head.size()) == head;
}

void StartupDiskBackend::setMessage(const QString &message, bool isError)
{
    if (m_statusMessage == message && m_statusIsError == isError) return;
    m_statusMessage = message;
    m_statusIsError = isError;
    Q_EMIT statusMessageChanged();
}

void StartupDiskBackend::refresh()
{
    if (busy()) return;
    setMessage(QString());
    queryStatus();
}

void StartupDiskBackend::queryStatus()
{
    if (m_query) return;
    auto *p = new QProcess(this);
    m_query = p;
    auto done = [this, p](bool ok) {
        if (m_query != p) return;
        m_query = nullptr;
        p->deleteLater();
        applyStatus(ok, ok ? p->readAllStandardOutput() : QByteArray());
        Q_EMIT busyChanged();
    };
    connect(p, &QProcess::finished, this, [done](int code, QProcess::ExitStatus status) {
        done(status == QProcess::NormalExit && code == 0);
    });
    connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) done(false);
    });
    // A disk that stopped answering must not leave the page checking forever.
    QTimer::singleShot(kStatusTimeoutMs, p, &QProcess::kill);
    Q_EMIT busyChanged();
    p->start(kDualBoot, {QStringLiteral("status")}); // always prints JSON
}

void StartupDiskBackend::applyStatus(bool ok, const QByteArray &json)
{
    // conj-dualboot fails on PCs without UEFI: one system, nothing to choose between.
    const QJsonObject st = ok ? QJsonDocument::fromJson(json).object() : QJsonObject();
    const QJsonObject config = st.value(QLatin1String("config")).toObject();

    m_windowsEntryId = st.value(QLatin1String("windows_entry")).toString();
    m_conjunctionEntryId = st.value(QLatin1String("conjunction_entry")).toString();
    m_windowsLabel = st.value(QLatin1String("entries")).toObject()
                         .value(m_windowsEntryId).toObject()
                         .value(QLatin1String("label")).toString();
    m_defaultOs = config.value(QLatin1String("DEFAULT_OS")).toString() == QLatin1String("windows")
        ? QStringLiteral("windows") : QStringLiteral("conjunction");

    QStringList order;
    const QJsonArray orderJson = st.value(QLatin1String("boot_order")).toArray();
    for (const QJsonValue &v : orderJson) order << v.toString();
    m_bootOrderMatches = orderMatches(order, m_defaultOs, m_windowsEntryId, m_conjunctionEntryId);
    m_rtcMode = readRtcMode();
    m_checked = true;

    // Keep the result of an action on screen; only explain a missing Windows otherwise.
    if (m_statusMessage.isEmpty() && !windowsAvailable()) {
        if (st.isEmpty()) {
            setMessage(QStringLiteral("Startup disks can't be read on this computer, so there's nothing to change here."));
        } else if (!st.value(QLatin1String("windows_detected")).toArray().isEmpty()) {
            setMessage(QStringLiteral("There's a Windows disk in this computer, but no startup entry for it, so it can't be started from here."));
        } else {
            setMessage(QStringLiteral("Windows wasn't found on this computer. Conjunction OS is the only startup disk."));
        }
    }
    Q_EMIT statusChanged();
}

void StartupDiskBackend::setDefaultOs(const QString &os)
{
    if (busy() || (os != QLatin1String("windows") && os != QLatin1String("conjunction"))) return;
    // Without both entries conj-dualboot would just put the one it knows first.
    if (!windowsAvailable() || m_conjunctionEntryId.isEmpty()) {
        setMessage(QStringLiteral("Both systems need a startup entry before you can choose a default."), true);
        return;
    }
    // One privileged command, so one password prompt. --save also stores the choice in
    // /etc/conjunction/dual-boot.conf, which conj-boot-order.service applies again at every
    // start, but only after the firmware has accepted the new order.
    setMessage(QStringLiteral("Updating the startup disk…"));
    runElevated({kDualBoot, QStringLiteral("boot-order"), QStringLiteral("--default"), os,
                 QStringLiteral("--apply"), QStringLiteral("--save")}, [this, os](int code) {
        if (code == 0) {
            setMessage(QStringLiteral("%1 now starts by default.").arg(osName(os)));
        } else if (code == 126) { // pkexec: the password prompt was dismissed
            setMessage(QStringLiteral("Cancelled. Nothing was changed."), true);
        } else {
            setMessage(QStringLiteral("The startup disk couldn't be changed. Please try again."), true);
        }
        queryStatus();
    });
}

void StartupDiskBackend::runElevated(const QStringList &command, std::function<void(int)> done)
{
    auto *p = new QProcess(this);
    m_action = p;
    auto finish = [this, p, done = std::move(done)](int code) {
        if (m_action != p) return;
        m_action = nullptr;
        p->deleteLater();
        done(code);
        Q_EMIT busyChanged();
    };
    connect(p, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit ? code : -1);
    });
    connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(-1);
    });
    Q_EMIT busyChanged();
    p->start(QStringLiteral("pkexec"), command);
    p->closeWriteChannel();
}

void StartupDiskBackend::restartIntoWindows()
{
    if (busy() || !windowsAvailable()) return;
    // Asks for confirmation itself, then sets a one-time BootNext and restarts.
    if (!QProcess::startDetached(kRebootWindows, {QStringLiteral("--confirm")})) {
        setMessage(QStringLiteral("Couldn't start the restart. Please try again."), true);
    }
}
