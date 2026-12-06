#include "windows_backend.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>

static QString winConfigPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
           + QStringLiteral("/conjunction/windows.ini");
}

WindowsBackend::WindowsBackend(QObject *parent)
    : QObject(parent)
{
    m_prefixPath = QDir::homePath() + QStringLiteral("/.local/share/conjunction/wine/default");
    loadConfig();
    refresh();
}

void WindowsBackend::loadConfig()
{
    QSettings s(winConfigPath(), QSettings::IniFormat);
    m_windowsVersion = s.value(QStringLiteral("Default/windowsVersion"), QStringLiteral("win11")).toString();
    m_waylandDriver = s.value(QStringLiteral("Default/waylandDriver"), false).toBool();
}

void WindowsBackend::saveConfig()
{
    const QString path = winConfigPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSettings s(path, QSettings::IniFormat);
    s.setValue(QStringLiteral("Default/windowsVersion"), m_windowsVersion);
    s.setValue(QStringLiteral("Default/waylandDriver"), m_waylandDriver);
    s.sync();
}

void WindowsBackend::setWindowsVersion(const QString &ver)
{
    if (m_windowsVersion != ver && !ver.isEmpty()) {
        m_windowsVersion = ver;
        saveConfig();
        Q_EMIT configChanged();
    }
}

void WindowsBackend::setWaylandDriver(bool enabled)
{
    if (m_waylandDriver != enabled) {
        m_waylandDriver = enabled;
        saveConfig();
        Q_EMIT configChanged();
    }
}

void WindowsBackend::refresh()
{
    m_ntsyncAvailable = QFile::exists(QStringLiteral("/dev/ntsync"));
    m_dxvkAvailable = QFile::exists(QStringLiteral("/usr/lib64/wine-wow64/wine/x86_64-windows/dxvk-d3d11.dll"))
                      || QFile::exists(QStringLiteral("/usr/lib64/wine/x86_64-windows/dxvk-d3d11.dll"))
                      || QDir(QStringLiteral("/usr/share/wine/dxvk")).exists()
                      || QFile::exists(QStringLiteral("/usr/lib64/wine/dxvk/x86_64-windows/d3d11.dll"))
                      || QFile::exists(QStringLiteral("/usr/share/dxvk/x64/d3d11.dll"));
    m_vkd3dAvailable = QDir(QStringLiteral("/usr/share/conjunction/vkd3d-proton")).exists()
                       || QFile::exists(QStringLiteral("/usr/lib64/libvkd3d.so.1"));
    m_gamemodeAvailable = !QStandardPaths::findExecutable(QStringLiteral("gamemoderun")).isEmpty();
    m_mangohudAvailable = !QStandardPaths::findExecutable(QStringLiteral("mangohud")).isEmpty();
    m_gamescopeAvailable = !QStandardPaths::findExecutable(QStringLiteral("gamescope")).isEmpty();
    m_prefixProvisioned = QFile::exists(m_prefixPath + QStringLiteral("/.conjunction-provisioned-v2"))
                          || QFile::exists(m_prefixPath + QStringLiteral("/system.reg"));

    // Detect non-llvmpipe Vulkan ICDs cleanly without blocking
    QDir icdDir(QStringLiteral("/usr/share/vulkan/icd.d"));
    m_vulkanHardware = false;
    if (icdDir.exists() && QDir(QStringLiteral("/dev/dri")).exists()) {
        for (const QString &f : icdDir.entryList(QStringList() << QStringLiteral("*.json"), QDir::Files)) {
            if (!f.contains(QLatin1String("lvp"), Qt::CaseInsensitive)
                && !f.contains(QLatin1String("swrast"), Qt::CaseInsensitive)) {
                m_vulkanHardware = true;
                break;
            }
        }
    }

    QProcess p;
    p.start(QStringLiteral("wine"), {QStringLiteral("--version")});
    if (p.waitForFinished(800) && p.exitCode() == 0) {
        m_wineVersion = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    } else {
        m_wineVersion = QStringLiteral("Wine not installed");
    }
    Q_EMIT statusChanged();
}

void WindowsBackend::openDriveC()
{
    const QString driveC = m_prefixPath + QStringLiteral("/drive_c");
    QDir().mkpath(driveC);
    QProcess::startDetached(QStringLiteral("conjunction-files"), {driveC});
}

void WindowsBackend::openWineCfg()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("WINEPREFIX"), m_prefixPath);
    if (m_ntsyncAvailable) env.insert(QStringLiteral("WINE_NTSYNC"), QStringLiteral("1"));
    QProcess *p = new QProcess(this);
    p->setProcessEnvironment(env);
    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), p, &QObject::deleteLater);
    p->start(QStringLiteral("winecfg"), {});
    m_statusMessage = QStringLiteral("Opened Wine Configuration for default prefix");
    Q_EMIT statusMessageChanged();
}

void WindowsBackend::installRuntime(const QString &runtimeId)
{
    QProcess::startDetached(QStringLiteral("conj-open"), {QStringLiteral("--install-runtime"), runtimeId});
    m_statusMessage = QStringLiteral("Started installing Windows runtime: %1").arg(runtimeId);
    Q_EMIT statusMessageChanged();
}

void WindowsBackend::provisionDefaultPrefix()
{
    QProcess::startDetached(QStringLiteral("conj-open"), {QStringLiteral("--provision-prefix")});
    m_statusMessage = QStringLiteral("Provisioning default Windows prefix (DXVK, fonts, ClearType, theme)...");
    Q_EMIT statusMessageChanged();
}
