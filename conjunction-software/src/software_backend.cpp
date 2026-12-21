#include "software_backend.h"

#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>

#include <unistd.h>

SoftwareBackend::SoftwareBackend(QObject *parent)
    : QObject(parent)
{
    const QString cfgPath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                            + QStringLiteral("/conjunction/settings.ini");
    QSettings s(cfgPath, QSettings::IniFormat);
    m_isDark = s.value(QStringLiteral("Appearance/mode"), QStringLiteral("dark")).toString()
               == QLatin1String("dark");

    loadDefaultSources();
    refreshCatalog();
    refreshInstalled();
    refreshCompat();
}

void SoftwareBackend::loadDefaultSources()
{
    m_sources = {
        QVariantMap{{"id", "flatpak"}, {"name", "Flathub & Flatpak"}, {"route", "Native Linux"},
                    {"policy", "AppStream metadata, sandbox permission diffs, scoped user/system install"}, {"enabled", true}},
        QVariantMap{{"id", "bundle"}, {"name", "Conjunction .app & AppImage"}, {"route", "Native Linux"},
                    {"policy", "Signed feeds, quarantine on local files, zero execution during indexing"}, {"enabled", true}},
        QVariantMap{{"id", "homebrew"}, {"name", "Homebrew on Linux"}, {"route", "Native Linux (CLI)"},
                    {"policy", "User-owned prefix only; refuses root brew & macOS-only casks"}, {"enabled", true}},
        QVariantMap{{"id", "windows"}, {"name", "Windows (Wine / Proton / DXVK)"}, {"route", "Windows via Wine"},
                    {"policy", "Private per-app prefixes, DXVK/VKD3D with Vulkan probe; ring-0 drivers blocked"}, {"enabled", true}},
        QVariantMap{{"id", "fdroid"}, {"name", "Android (F-Droid / APK)"}, {"route", "Android container"},
                    {"policy", "On-demand Waydroid session, ABI & signer checks, stops when last app closes"}, {"enabled", true}},
        QVariantMap{{"id", "mac_paired"}, {"name", "Paired Mac & Mac VM"}, {"route", "On your Mac"},
                    {"policy", "Pinned peer identity, read-only DMG open; local Apple Silicon guest is research-only"}, {"enabled", true}},
        QVariantMap{{"id", "fedora_base"}, {"name", "Fedora Base OS (bootc)"}, {"route", "OS-managed"},
                    {"policy", "Read-only deployment inventory; OS updates staged separately via bootc"}, {"enabled", true}},
    };
    Q_EMIT sourcesChanged();
}

QString SoftwareBackend::socketPath() const
{
    const QByteArray env = qgetenv("CONJUNCTION_APPD_SOCKET");
    if (!env.isEmpty()) return QString::fromLocal8Bit(env);
    const QByteArray xdg = qgetenv("XDG_RUNTIME_DIR");
    if (!xdg.isEmpty()) {
        return QString::fromLocal8Bit(xdg) + QStringLiteral("/conjunction/appd.sock");
    }
    return QStringLiteral("/tmp/conjunction-run-%1/conjunction/appd.sock").arg(getuid());
}

QVariantMap SoftwareBackend::sendDaemonRequest(const QVariantMap &req, QString *errOut) const
{
    QLocalSocket sock;
    sock.connectToServer(socketPath());
    if (!sock.waitForConnected(800)) {
        if (errOut) *errOut = QStringLiteral("conj-appd service is not running");
        return {};
    }
    const QByteArray payload = QJsonDocument(QJsonObject::fromVariantMap(req)).toJson(QJsonDocument::Compact) + "\n";
    sock.write(payload);
    sock.flush();
    if (!sock.waitForReadyRead(3000)) {
        if (errOut) *errOut = QStringLiteral("Timed out waiting for conj-appd");
        return {};
    }
    QByteArray line;
    while (sock.bytesAvailable() > 0 || sock.waitForReadyRead(200)) {
        line.append(sock.readAll());
        if (line.contains('\n')) break;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed());
    if (!doc.isObject()) {
        if (errOut) *errOut = QStringLiteral("Invalid response from conj-appd");
        return {};
    }
    const QVariantMap map = doc.object().toVariantMap();
    if (!map.value(QStringLiteral("success")).toBool() && errOut) {
        *errOut = map.value(QStringLiteral("error")).toString();
    }
    return map;
}

void SoftwareBackend::setActiveTab(const QString &tab)
{
    if (m_activeTab == tab) return;
    m_activeTab = tab;
    Q_EMIT activeTabChanged();
    if (tab == QLatin1String("installed")) refreshInstalled();
    if (tab == QLatin1String("updates")) refreshJobs();
    if (tab == QLatin1String("sources")) refreshCompat();
}

void SoftwareBackend::setActiveCategory(const QString &cat)
{
    if (m_activeCategory == cat) return;
    m_activeCategory = cat;
    Q_EMIT activeCategoryChanged();
    refreshCatalog();
}

void SoftwareBackend::setSearchQuery(const QString &query)
{
    if (m_searchQuery == query) return;
    m_searchQuery = query;
    Q_EMIT searchQueryChanged();
    refreshCatalog();
}

void SoftwareBackend::setBusy(bool b)
{
    if (m_busy == b) return;
    m_busy = b;
    Q_EMIT busyChanged();
}

void SoftwareBackend::setError(const QString &e)
{
    m_lastError = e;
    Q_EMIT lastErrorChanged();
}

void SoftwareBackend::setMessage(const QString &m)
{
    m_lastMessage = m;
    Q_EMIT lastMessageChanged();
}

void SoftwareBackend::refreshCatalog()
{
    setBusy(true);
    setError({});
    QVariantMap req{
        {QStringLiteral("action"), QStringLiteral("CatalogSearch")},
        {QStringLiteral("query"), m_searchQuery},
        {QStringLiteral("offset"), 0},
        {QStringLiteral("limit"), 40},
    };
    if (m_activeCategory != QLatin1String("all")) {
        req.insert(QStringLiteral("category"), m_activeCategory);
    }
    QString err;
    const QVariantMap resp = sendDaemonRequest(req, &err);
    if (resp.value(QStringLiteral("success")).toBool()) {
        const QVariantMap data = resp.value(QStringLiteral("data")).toMap();
        m_searchResults = data.value(QStringLiteral("results")).toList();
        m_totalResults = data.value(QStringLiteral("total")).toInt();
        Q_EMIT searchResultsChanged();
    } else {
        setError(err.isEmpty() ? QStringLiteral("Unable to query local catalog") : err);
    }
    setBusy(false);
}

void SoftwareBackend::rebuildLocalCatalog()
{
    setBusy(true);
    setError({});
    QString err;
    const QVariantMap resp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("CatalogRefresh")}}, &err);
    if (resp.value(QStringLiteral("success")).toBool()) {
        const QVariantMap data = resp.value(QStringLiteral("data")).toMap();
        setMessage(QStringLiteral("Refreshed catalog (gen %1, %2 offers)")
                       .arg(data.value(QStringLiteral("generation")).toInt())
                       .arg(data.value(QStringLiteral("item_count")).toInt()));
        refreshCatalog();
    } else {
        setError(err.isEmpty() ? QStringLiteral("Catalog refresh failed") : err);
        setBusy(false);
    }
}

void SoftwareBackend::refreshInstalled()
{
    QString err;
    const QVariantMap resp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("List")}}, &err);
    if (resp.value(QStringLiteral("success")).toBool()) {
        m_installedApps = resp.value(QStringLiteral("data")).toList();
        Q_EMIT installedAppsChanged();
    } else if (!err.isEmpty()) {
        setError(err);
    }
}

void SoftwareBackend::refreshJobs()
{
    QString err;
    const QVariantMap resp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("ListJobs")},
                    {QStringLiteral("offset"), 0},
                    {QStringLiteral("limit"), 40}},
        &err);
    if (resp.value(QStringLiteral("success")).toBool()) {
        m_activeJobs = resp.value(QStringLiteral("data")).toMap().value(QStringLiteral("jobs")).toList();
        Q_EMIT activeJobsChanged();
    }
}

void SoftwareBackend::refreshCompat()
{
    QString err;
    const QVariantMap resp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("CompatibilityProbe")}}, &err);
    if (resp.value(QStringLiteral("success")).toBool()) {
        m_compatReport = resp.value(QStringLiteral("data")).toMap();
        Q_EMIT compatReportChanged();
    }
}

void SoftwareBackend::installOffer(const QString &provider, const QString &upstreamId, const QString &displayName)
{
    setError({});
    QString err;
    const QVariantMap planResp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("Resolve")},
                    {QStringLiteral("target"), upstreamId},
                    {QStringLiteral("provider"), provider},
                    {QStringLiteral("scope"), QStringLiteral("user")}},
        &err);
    if (!planResp.value(QStringLiteral("success")).toBool()) {
        setError(err.isEmpty() ? QStringLiteral("Failed to resolve install plan") : err);
        return;
    }
    const QString planId = planResp.value(QStringLiteral("data")).toMap().value(QStringLiteral("plan_id")).toString();
    const QString token = QUuid::createUuid().toString(QUuid::Id128);
    const QVariantMap applyResp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("Apply")},
                    {QStringLiteral("plan_id"), planId},
                    {QStringLiteral("idempotency_token"), token},
                    {QStringLiteral("confirmed"), true}},
        &err);
    if (applyResp.value(QStringLiteral("success")).toBool()) {
        const QString jobId = applyResp.value(QStringLiteral("data")).toMap().value(QStringLiteral("job_id")).toString();
        setMessage(QStringLiteral("Queued %1 (%2)").arg(displayName, jobId));
        refreshJobs();
    } else {
        setError(err);
    }
}

void SoftwareBackend::launchApp(const QString &appId)
{
    QProcess::startDetached(QStringLiteral("conj-open"), {appId});
}

void SoftwareBackend::removeApp(const QString &appId, const QString &mode, bool confirmed)
{
    QString err;
    const QVariantMap resp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("Remove")},
                    {QStringLiteral("id"), appId},
                    {QStringLiteral("mode"), mode},
                    {QStringLiteral("confirmed"), confirmed}},
        &err);
    if (resp.value(QStringLiteral("success")).toBool()) {
        setMessage(QStringLiteral("Updated %1 (%2)").arg(appId, mode));
        refreshInstalled();
    } else {
        setError(err);
    }
}

void SoftwareBackend::cancelJob(const QString &jobId)
{
    QString err;
    const QVariantMap resp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("Cancel")},
                    {QStringLiteral("job_id"), jobId}},
        &err);
    if (resp.value(QStringLiteral("success")).toBool()) {
        setMessage(QStringLiteral("Cancelled %1").arg(jobId));
        refreshJobs();
    } else {
        setError(err);
    }
}

void SoftwareBackend::copyCliCommand(const QString &formula)
{
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(QStringLiteral("brew install --formula %1").arg(formula));
        setMessage(QStringLiteral("Copied brew install command"));
    }
}
