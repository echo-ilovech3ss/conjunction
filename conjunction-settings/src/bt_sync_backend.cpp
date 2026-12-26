#include "bt_sync_backend.h"

#include <QDir>
#include <QFileDialog>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

static constexpr int kScanTimeoutMs = 60000; // an old hard disk may have to spin up first
static constexpr int kFailedToStart = -2;    // other negative codes: crashed or timed out

static const QString kNoDrive = QStringLiteral(
    "Mount your Windows drive read-only in Files first, then scan again. If BitLocker protects it, unlock it too.");
static const QString kSynced = QStringLiteral(
    "Bluetooth keys synced — turn your keyboard off and on to reconnect.");

static QString findTool()
{
    return QStandardPaths::findExecutable(QStringLiteral("conj-sync-bt-keys"));
}

// "<adapter> / <device> -> ['LinkKey', …] (<path>)", one line per device.
static QVariantList parseDevices(const QString &out)
{
    static const QRegularExpression line(
        QStringLiteral("^([0-9A-F:]{17}) / ([0-9A-F:]{17}) -> \\[([^\\]]*)\\]"),
        QRegularExpression::MultilineOption);
    QVariantList devices;
    for (auto it = line.globalMatch(out); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        const QString sections = m.captured(3);
        const bool classic = sections.contains(QLatin1String("'LinkKey'"));
        const bool ble = sections.contains(QLatin1String("'LongTermKey'"))
                         || sections.contains(QLatin1String("'IdentityResolvingKey'"));
        devices.append(QVariantMap{
            {QStringLiteral("adapter"), m.captured(1)},
            {QStringLiteral("address"), m.captured(2)},
            {QStringLiteral("kind"), classic && ble ? QStringLiteral("both")
                                     : classic      ? QStringLiteral("classic")
                                                    : QStringLiteral("ble")},
            {QStringLiteral("result"), QString()},
        });
    }
    return devices;
}

BtSyncBackend::BtSyncBackend(QObject *parent)
    : QObject(parent)
{
}

BtSyncBackend::~BtSyncBackend()
{
    if (m_proc) m_proc->disconnect(this);
}

bool BtSyncBackend::toolAvailable() const
{
    return !findTool().isEmpty();
}

void BtSyncBackend::setStatus(const QString &message, const char *kind)
{
    m_statusMessage = message;
    m_statusKind = QString::fromLatin1(kind);
    Q_EMIT changed();
}

void BtSyncBackend::run(const QString &activity, const QString &program, const QStringList &args,
                        int timeoutMs, Done done)
{
    auto *p = new QProcess(this);
    m_proc = p;
    m_activity = activity;
    auto finish = [this, p, done = std::move(done)](int code) {
        if (m_proc != p) return;
        m_proc = nullptr;
        m_activity.clear();
        p->deleteLater();
        done(code, QString::fromUtf8(p->readAllStandardOutput()), QString::fromUtf8(p->readAllStandardError()));
    };
    connect(p, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit ? code : -1);
    });
    connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(kFailedToStart);
    });
    if (timeoutMs > 0) QTimer::singleShot(timeoutMs, p, &QProcess::kill);
    p->setStandardInputFile(QProcess::nullDevice());
    Q_EMIT changed();
    p->start(program, args);
}

// --------------------------------------------------------------------------- scan

void BtSyncBackend::scan()
{
    startScan({QStringLiteral("--auto-find")});
}

void BtSyncBackend::scanFile(const QString &path)
{
    if (!QDir::isAbsolutePath(path)) return;
    const bool exported = path.endsWith(QLatin1String(".reg"), Qt::CaseInsensitive);
    startScan({exported ? QStringLiteral("--reg") : QStringLiteral("--hive"), path});
}

void BtSyncBackend::chooseFile()
{
    if (busy() || m_dialog) return;
    auto *dialog = new QFileDialog(nullptr, QStringLiteral("Choose Windows/System32/config/SYSTEM or a .reg file"));
    m_dialog = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(QFileDialog::ExistingFile);
    dialog->setNameFilters({QStringLiteral("Windows registry (SYSTEM system *.reg)"), QStringLiteral("All files (*)")});
    const QString media = QStringLiteral("/run/media/") + QDir::home().dirName();
    dialog->setDirectory(QDir(media).exists() ? media : QDir::homePath());
    connect(dialog, &QFileDialog::fileSelected, this, &BtSyncBackend::scanFile);
    dialog->open();
}

void BtSyncBackend::startScan(const QStringList &source)
{
    if (busy()) return;
    m_source.clear();
    m_devices.clear();
    m_windowsDrives.clear();
    m_needsRestart = false;
    const QString tool = findTool();
    if (tool.isEmpty()) {
        setStatus(QStringLiteral("This version of Conjunction can't copy Bluetooth keys yet."), "error");
        return;
    }
    setStatus(QStringLiteral("Looking for Bluetooth devices in Windows…"));
    run(QStringLiteral("scan"), tool, source + QStringList{QStringLiteral("--dry-run")}, kScanTimeoutMs,
        [this, source](int code, const QString &out, const QString &err) { finishScan(source, code, out, err); });
}

void BtSyncBackend::finishScan(QStringList source, int code, const QString &out, const QString &err)
{
    if (code != 0) {
        if (err.contains(QLatin1String("No Windows drive found"))) {
            setStatus(kNoDrive, "error");
        } else if (err.contains(QLatin1String("more than one Windows installation"))) {
            static const QRegularExpression hive(QStringLiteral("^  (/.+)$"), QRegularExpression::MultilineOption);
            for (auto it = hive.globalMatch(err); it.hasNext();) m_windowsDrives << it.next().captured(1);
            setStatus(QStringLiteral("More than one Windows drive was found. Choose the one to use."));
        } else if (err.contains(QLatin1String("No Bluetooth keys found"))) {
            setStatus(QStringLiteral("Windows has no paired Bluetooth devices. Pair your keyboard or mouse there first."),
                      "error");
        } else if (code == -1) {
            setStatus(QStringLiteral("The Windows drive took too long to answer. Please scan again."), "error");
        } else {
            setStatus(QStringLiteral("The Windows registry couldn't be read. Check that the drive is mounted and "
                                     "unlocked, or choose another file."), "error");
        }
        return;
    }

    m_devices = parseDevices(out);
    if (m_devices.isEmpty()) {
        setStatus(QStringLiteral("Windows has no Bluetooth keys that can be copied."), "error");
        return;
    }
    // Sync exactly the drive shown here: --auto-find as root can see other drives than this user.
    static const QRegularExpression found(QStringLiteral("^Windows registry: (/.+) \\([^()]*, read-only\\)$"),
                                          QRegularExpression::MultilineOption);
    const QRegularExpressionMatch m = found.match(out);
    if (m.hasMatch()) source = {QStringLiteral("--hive"), m.captured(1)};
    m_source = source;

    QString message = m_devices.size() == 1 ? QStringLiteral("Found 1 Bluetooth device in Windows.")
                                            : QStringLiteral("Found %1 Bluetooth devices in Windows.").arg(m_devices.size());
    if (err.contains(QLatin1String("has not finished saving"))) {
        message += QStringLiteral(" Windows wasn't fully shut down, so recent pairings may be missing.");
    }
    setStatus(message);
}

// --------------------------------------------------------------------------- sync

void BtSyncBackend::sync()
{
    if (busy() || m_source.isEmpty()) return;
    const QString tool = findTool();
    if (tool.isEmpty()) return;
    m_needsRestart = false;
    setStatus(QStringLiteral("Copying the Bluetooth keys…"));
    // No timeout: the password prompt may stay open for as long as it takes.
    run(QStringLiteral("sync"), QStringLiteral("pkexec"),
        QStringList{tool} + m_source + QStringList{QStringLiteral("--apply")}, 0,
        [this](int code, const QString &out, const QString &err) { finishSync(code, out, err); });
}

void BtSyncBackend::finishSync(int code, const QString &out, const QString &err)
{
    if (code == 126) { // pkexec: the password prompt was dismissed
        setStatus(QStringLiteral("Cancelled. Nothing was changed."), "error");
        return;
    }
    if (code == 127 || code == kFailedToStart) {
        setStatus(QStringLiteral("Administrator permission wasn't given. Nothing was changed."), "error");
        return;
    }
    if (code != 0) {
        setStatus(QStringLiteral("The keys couldn't be copied. Check that the Windows drive is still mounted, then try again."),
                  "error");
        return;
    }

    // The tool also succeeds when it skipped devices that were never paired in Conjunction.
    QVariantList devices = parseDevices(out);
    int synced = 0;
    for (QVariant &v : devices) {
        QVariantMap device = v.toMap();
        const QString pairing = QStringLiteral("/%1/%2/info exists")
            .arg(device.value(QStringLiteral("adapter")).toString(), device.value(QStringLiteral("address")).toString());
        const bool skipped = err.contains(pairing);
        device[QStringLiteral("result")] = skipped ? QStringLiteral("unpaired") : QStringLiteral("synced");
        synced += skipped ? 0 : 1;
        v = device;
    }
    m_devices = devices;
    if (synced == 0) {
        setStatus(QStringLiteral("Nothing was copied. Pair your keyboard or mouse in Conjunction once, then sync again."),
                  "error");
        return;
    }
    // BlueZ reads the keys only when it starts, and the tool says so.
    m_needsRestart = out.contains(QLatin1String("systemctl restart bluetooth"));
    QString message = m_needsRestart
        ? QStringLiteral("Bluetooth keys synced. Restart Bluetooth to start using them.") : kSynced;
    if (synced < m_devices.size()) {
        message += QStringLiteral(" Devices marked “Not paired here” were skipped.");
    }
    setStatus(message, "success");
}

void BtSyncBackend::restartBluetooth()
{
    if (busy() || !m_needsRestart) return;
    setStatus(QStringLiteral("Restarting Bluetooth…"));
    // systemd asks for permission itself.
    run(QStringLiteral("restart"), QStringLiteral("systemctl"),
        {QStringLiteral("restart"), QStringLiteral("bluetooth.service")}, 0,
        [this](int code, const QString &, const QString &) {
            if (code == 0) {
                m_needsRestart = false;
                setStatus(kSynced, "success");
            } else {
                setStatus(QStringLiteral("Bluetooth wasn't restarted. Your keys are saved and will be used the next "
                                         "time you start this computer."), "error");
            }
        });
}
