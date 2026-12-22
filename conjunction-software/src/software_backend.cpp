#include "software_backend.h"

#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QPointer>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QUuid>

#include <unistd.h>

SoftwareBackend::SoftwareBackend(QObject *parent)
    : QObject(parent)
    , m_jobPollTimer(new QTimer(this))
{
    const QString cfgPath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                            + QStringLiteral("/conjunction/settings.ini");
    QSettings s(cfgPath, QSettings::IniFormat);
    m_isDark = s.value(QStringLiteral("Appearance/mode"), QStringLiteral("dark")).toString()
               == QLatin1String("dark");

    m_jobPollTimer->setInterval(450);
    connect(m_jobPollTimer, &QTimer::timeout, this, &SoftwareBackend::refreshJobs);

    loadDefaultSources();
    refreshInstalled();
    loadHome();
    refreshJobs();

    // First launch without cached Flathub metadata: fetch it automatically in the background
    if (m_daemonConnected && !m_isLive && !m_autoRefreshed) {
        m_autoRefreshed = true;
        QTimer::singleShot(150, this, &SoftwareBackend::rebuildLocalCatalog);
    }
}

SoftwareBackend::~SoftwareBackend() = default;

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

QVariantMap SoftwareBackend::sendDaemonRequestToSocket(
    const QString &sockPath, const QVariantMap &req, QString *errOut, int timeoutMs)
{
    QLocalSocket sock;
    sock.connectToServer(sockPath);
    if (!sock.waitForConnected(800)) {
        if (errOut) *errOut = QStringLiteral("The app service isn't running right now. Restart your computer or try again in a moment.");
        return {};
    }
    const QByteArray payload = QJsonDocument(QJsonObject::fromVariantMap(req)).toJson(QJsonDocument::Compact) + "\n";
    sock.write(payload);
    sock.flush();
    if (!sock.waitForReadyRead(timeoutMs)) {
        if (errOut) *errOut = QStringLiteral("This is taking longer than expected. Please check your internet connection and try again.");
        return {};
    }
    QByteArray line;
    while (sock.bytesAvailable() > 0 || sock.waitForReadyRead(300)) {
        line.append(sock.readAll());
        if (line.contains('\n')) break;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed());
    if (!doc.isObject()) {
        if (errOut) *errOut = QStringLiteral("Got an unexpected reply from the app service. Please try again.");
        return {};
    }
    const QVariantMap map = doc.object().toVariantMap();
    if (!map.value(QStringLiteral("success")).toBool() && errOut) {
        *errOut = map.value(QStringLiteral("error")).toString();
    }
    return map;
}

QVariantMap SoftwareBackend::sendDaemonRequest(const QVariantMap &req, QString *errOut, int timeoutMs) const
{
    return sendDaemonRequestToSocket(socketPath(), req, errOut, timeoutMs);
}

void SoftwareBackend::setActiveTab(const QString &tab)
{
    if (m_activeTab == tab && m_selectedApp.isEmpty()) return;
    m_activeTab = tab;
    if (!m_selectedApp.isEmpty()) {
        m_selectedApp.clear();
        Q_EMIT selectedAppChanged();
    }
    Q_EMIT activeTabChanged();
    if (tab == QLatin1String("discover")) {
        m_activeGroup.clear();
        Q_EMIT activeGroupChanged();
        if (m_searchQuery.isEmpty()) loadHome();
        else refreshCatalog();
    } else if (tab == QLatin1String("installed")) {
        refreshInstalled();
    } else if (tab == QLatin1String("updates")) {
        refreshJobs();
        checkUpdates();
    } else if (tab == QLatin1String("sources")) {
        refreshCompat();
    }
}

void SoftwareBackend::setActiveGroup(const QString &group)
{
    if (m_activeGroup == group && m_activeTab == QLatin1String("group")) return;
    m_activeGroup = group;
    m_activeTab = group.isEmpty() ? QStringLiteral("discover") : QStringLiteral("group");
    if (!m_selectedApp.isEmpty()) {
        m_selectedApp.clear();
        Q_EMIT selectedAppChanged();
    }
    Q_EMIT activeGroupChanged();
    Q_EMIT activeTabChanged();
    if (group.isEmpty()) {
        loadHome();
    } else {
        refreshCatalog();
    }
}

void SoftwareBackend::setSearchQuery(const QString &query)
{
    if (m_searchQuery == query) return;
    m_searchQuery = query;
    Q_EMIT searchQueryChanged();
    if (!query.trimmed().isEmpty()) {
        if (!m_selectedApp.isEmpty()) {
            m_selectedApp.clear();
            Q_EMIT selectedAppChanged();
        }
        if (m_activeTab != QLatin1String("search")) {
            m_activeTab = QStringLiteral("search");
            Q_EMIT activeTabChanged();
        }
        refreshCatalog();
    } else if (m_activeTab == QLatin1String("search")) {
        m_activeTab = m_activeGroup.isEmpty() ? QStringLiteral("discover") : QStringLiteral("group");
        Q_EMIT activeTabChanged();
        if (m_activeGroup.isEmpty()) loadHome();
        else refreshCatalog();
    }
}

void SoftwareBackend::setAdvancedMode(bool enabled)
{
    if (m_advancedMode == enabled) return;
    m_advancedMode = enabled;
    Q_EMIT advancedModeChanged();
    if (!enabled && m_activeTab == QLatin1String("sources")) {
        setActiveTab(QStringLiteral("discover"));
    } else if (m_activeTab == QLatin1String("search") || m_activeTab == QLatin1String("group")) {
        refreshCatalog();
    }
}

void SoftwareBackend::setIsDark(bool dark)
{
    if (m_isDark == dark) return;
    m_isDark = dark;
    Q_EMIT themeChanged();
}

void SoftwareBackend::setBusy(bool b)
{
    if (m_busy == b) return;
    m_busy = b;
    Q_EMIT busyChanged();
}

void SoftwareBackend::setRefreshing(bool r)
{
    if (m_refreshing == r) return;
    m_refreshing = r;
    Q_EMIT refreshingChanged();
}

void SoftwareBackend::setOffline(bool o)
{
    if (m_offline == o) return;
    m_offline = o;
    Q_EMIT offlineChanged();
}

void SoftwareBackend::setError(const QString &e)
{
    if (m_lastError == e) return;
    m_lastError = e;
    Q_EMIT lastErrorChanged();
}

void SoftwareBackend::setMessage(const QString &m)
{
    if (m_lastMessage == m) return;
    m_lastMessage = m;
    Q_EMIT lastMessageChanged();
}

void SoftwareBackend::clearBanner()
{
    setError({});
    setMessage({});
}

QString SoftwareBackend::groupTitle(const QString &groupId) const
{
    if (groupId == QLatin1String("web")) return QStringLiteral("Browse the web");
    if (groupId == QLatin1String("chat")) return QStringLiteral("Chat & calls");
    if (groupId == QLatin1String("media")) return QStringLiteral("Music & video");
    if (groupId == QLatin1String("work")) return QStringLiteral("Work & school");
    if (groupId == QLatin1String("games")) return QStringLiteral("Games");
    if (groupId == QLatin1String("creative")) return QStringLiteral("Photos & creativity");
    if (groupId == QLatin1String("tools")) return QStringLiteral("Everyday tools");
    return QStringLiteral("Apps");
}

void SoftwareBackend::updateInstalledIdCache()
{
    m_installedIds.clear();
    for (const QVariant &v : std::as_const(m_installedApps)) {
        QVariantMap m = v.toMap();
        if (m.contains(QStringLiteral("Active"))) {
            m = m.value(QStringLiteral("Active")).toMap();
        }
        const QString fid = m.value(QStringLiteral("flatpak_id")).toString();
        const QString id = m.value(QStringLiteral("id")).toString();
        if (!fid.isEmpty()) m_installedIds.insert(fid);
        if (!id.isEmpty()) m_installedIds.insert(id);
    }
}

bool SoftwareBackend::isAppInstalled(const QString &appId) const
{
    return m_installedIds.contains(appId);
}

void SoftwareBackend::markInstalledInList(QVariantList &list) const
{
    for (QVariant &v : list) {
        QVariantMap m = v.toMap();
        const QString id = m.value(QStringLiteral("id")).toString();
        if (m_installedIds.contains(id)) {
            m.insert(QStringLiteral("installed"), true);
        }
        v = m;
    }
}

void SoftwareBackend::loadHome()
{
    setBusy(true);
    QVariantMap req{
        {QStringLiteral("action"), QStringLiteral("CatalogSearch")},
        {QStringLiteral("query"), QString()},
        {QStringLiteral("category"), QStringLiteral("store_home")},
        {QStringLiteral("offset"), 0},
        {QStringLiteral("limit"), 40},
    };
    QString err;
    const QVariantMap resp = sendDaemonRequest(req, &err);
    const bool ok = resp.value(QStringLiteral("success")).toBool();
    if (m_daemonConnected != ok) {
        m_daemonConnected = ok;
        Q_EMIT daemonConnectedChanged();
    }
    if (ok) {
        const QVariantMap data = resp.value(QStringLiteral("data")).toMap();
        const bool live = data.value(QStringLiteral("is_live")).toBool();
        if (m_isLive != live) {
            m_isLive = live;
            Q_EMIT isLiveChanged();
        }
        QVariantList groups = data.value(QStringLiteral("groups")).toList();
        for (QVariant &gv : groups) {
            QVariantMap gm = gv.toMap();
            QVariantList apps = gm.value(QStringLiteral("apps")).toList();
            markInstalledInList(apps);
            gm.insert(QStringLiteral("apps"), apps);
            gv = gm;
        }
        m_homeGroups = groups;
        m_totalResults = data.value(QStringLiteral("total")).toInt();
        Q_EMIT homeGroupsChanged();
        Q_EMIT searchResultsChanged();
        setError({});
    } else {
        setError(err);
    }
    setBusy(false);
}

void SoftwareBackend::refreshCatalog()
{
    setBusy(true);
    const QString trimmed = m_searchQuery.trimmed();
    QString category;
    if (!trimmed.isEmpty()) {
        category = m_advancedMode ? QStringLiteral("store_advanced") : QStringLiteral("store");
    } else if (!m_activeGroup.isEmpty()) {
        category = QStringLiteral("store_group:") + m_activeGroup;
    } else {
        category = m_advancedMode ? QStringLiteral("store_advanced") : QStringLiteral("store");
    }
    QVariantMap req{
        {QStringLiteral("action"), QStringLiteral("CatalogSearch")},
        {QStringLiteral("query"), trimmed},
        {QStringLiteral("category"), category},
        {QStringLiteral("offset"), 0},
        {QStringLiteral("limit"), 60},
    };
    QString err;
    const QVariantMap resp = sendDaemonRequest(req, &err);
    const bool ok = resp.value(QStringLiteral("success")).toBool();
    if (m_daemonConnected != ok) {
        m_daemonConnected = ok;
        Q_EMIT daemonConnectedChanged();
    }
    if (ok) {
        const QVariantMap data = resp.value(QStringLiteral("data")).toMap();
        const bool live = data.value(QStringLiteral("is_live")).toBool();
        if (m_isLive != live) {
            m_isLive = live;
            Q_EMIT isLiveChanged();
        }
        QVariantList results = data.value(QStringLiteral("results")).toList();
        markInstalledInList(results);
        m_searchResults = results;
        m_totalResults = data.value(QStringLiteral("total")).toInt();
        Q_EMIT searchResultsChanged();
        setError({});
    } else {
        setError(err.isEmpty() ? QStringLiteral("Couldn't search apps right now.") : err);
    }
    setBusy(false);
}

void SoftwareBackend::rebuildLocalCatalog()
{
    if (m_refreshing) return;
    setRefreshing(true);
    setOffline(false);
    setError({});

    const QString sock = socketPath();
    QPointer<SoftwareBackend> self(this);
    QThread *t = QThread::create([self, sock]() {
        QString err;
        const QVariantMap resp = SoftwareBackend::sendDaemonRequestToSocket(
            sock,
            QVariantMap{{QStringLiteral("action"), QStringLiteral("CatalogRefresh")}},
            &err,
            90000);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, resp, err]() {
            if (!self) return;
            self->setRefreshing(false);
            if (resp.value(QStringLiteral("success")).toBool()) {
                const QVariantMap data = resp.value(QStringLiteral("data")).toMap();
                const bool live = data.value(QStringLiteral("is_live")).toBool();
                const QString refreshErr = data.value(QStringLiteral("refresh_error")).toString();
                if (self->m_isLive != live) {
                    self->m_isLive = live;
                    Q_EMIT self->isLiveChanged();
                }
                if (!refreshErr.isEmpty()) {
                    const bool looksOffline = refreshErr.contains(QLatin1String("offline"), Qt::CaseInsensitive)
                                              || refreshErr.contains(QLatin1String("internet"), Qt::CaseInsensitive);
                    self->setOffline(looksOffline);
                    self->setError(refreshErr);
                } else {
                    self->setOffline(false);
                    self->setMessage(QStringLiteral("App catalog is up to date."));
                }
                if (self->m_activeTab == QLatin1String("discover")) self->loadHome();
                else self->refreshCatalog();
            } else {
                const bool looksOffline = err.contains(QLatin1String("offline"), Qt::CaseInsensitive)
                                          || err.contains(QLatin1String("longer than expected"), Qt::CaseInsensitive);
                self->setOffline(looksOffline);
                self->setError(err.isEmpty() ? QStringLiteral("Couldn't refresh the app catalog right now.") : err);
            }
        }, Qt::QueuedConnection);
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

void SoftwareBackend::refreshInstalled()
{
    QString err;
    const QVariantMap resp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("List")}}, &err);
    if (resp.value(QStringLiteral("success")).toBool()) {
        if (!m_daemonConnected) {
            m_daemonConnected = true;
            Q_EMIT daemonConnectedChanged();
        }
        const QVariantList raw = resp.value(QStringLiteral("data")).toList();
        QVariantList filtered;
        for (const QVariant &v : raw) {
            QVariantMap m = v.toMap();
            if (m.contains(QStringLiteral("Active"))) {
                m = m.value(QStringLiteral("Active")).toMap();
            }
            const QString backend = m.value(QStringLiteral("backend")).toString();
            // Keep everyday apps clean: hide bare RPM system entries unless Advanced is enabled
            if (backend == QLatin1String("rpm") && !m_advancedMode) {
                continue;
            }
            filtered.append(m);
        }
        m_installedApps = filtered;
        updateInstalledIdCache();
        Q_EMIT installedAppsChanged();
    } else if (!err.isEmpty() && m_installedApps.isEmpty()) {
        setError(err);
    }
}

void SoftwareBackend::checkUpdates()
{
    if (m_checkingUpdates) return;
    m_checkingUpdates = true;
    m_updatesError.clear();
    Q_EMIT checkingUpdatesChanged();
    Q_EMIT updatesListChanged();

    const QString sock = socketPath();
    QPointer<SoftwareBackend> self(this);
    QThread *t = QThread::create([self, sock]() {
        QString err;
        const QVariantMap resp = SoftwareBackend::sendDaemonRequestToSocket(
            sock,
            QVariantMap{{QStringLiteral("action"), QStringLiteral("CatalogSearch")},
                        {QStringLiteral("query"), QString()},
                        {QStringLiteral("category"), QStringLiteral("store_updates")},
                        {QStringLiteral("offset"), 0},
                        {QStringLiteral("limit"), 200}},
            &err,
            30000);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, resp, err]() {
            if (!self) return;
            self->m_checkingUpdates = false;
            if (resp.value(QStringLiteral("success")).toBool()) {
                const QVariantMap data = resp.value(QStringLiteral("data")).toMap();
                self->m_updatesList = data.value(QStringLiteral("updates")).toList();
                self->m_updatesError = data.value(QStringLiteral("error")).toString();
            } else {
                self->m_updatesError = err.isEmpty()
                    ? QStringLiteral("Couldn't check for updates right now.") : err;
            }
            Q_EMIT self->checkingUpdatesChanged();
            Q_EMIT self->updatesListChanged();
        }, Qt::QueuedConnection);
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

void SoftwareBackend::rebuildJobMap()
{
    m_jobByApp.clear();
    bool anyActive = false;
    bool anyJustFinished = false;
    for (const QVariant &v : std::as_const(m_activeJobs)) {
        const QVariantMap job = v.toMap();
        const QString jobId = job.value(QStringLiteral("job_id")).toString();
        const QString phase = job.value(QStringLiteral("phase")).toString().toLower();
        const QString target = job.value(QStringLiteral("target_id")).toString();
        QString appId = m_jobTargetMap.value(jobId, target);
        if (appId.isEmpty()) {
            const QVariantMap offer = job.value(QStringLiteral("offer_key")).toMap();
            appId = offer.value(QStringLiteral("upstream_id")).toString();
        }
        const QVariantList events = job.value(QStringLiteral("events")).toList();
        int pct = 0;
        QString msg;
        QString err;
        if (!events.isEmpty()) {
            const QVariantMap last = events.last().toMap();
            const qint64 done = last.value(QStringLiteral("bytes_done")).toLongLong();
            const qint64 total = last.value(QStringLiteral("bytes_total")).toLongLong();
            if (total > 0) pct = qBound(0, static_cast<int>((done * 100) / total), 100);
            msg = last.value(QStringLiteral("message")).toString();
            err = last.value(QStringLiteral("error")).toString();
        }
        const bool running = (phase == QLatin1String("pending")
                              || phase == QLatin1String("staging")
                              || phase == QLatin1String("verifying")
                              || phase == QLatin1String("committing"));
        if (running) anyActive = true;
        if (phase == QLatin1String("committed") && !m_installedIds.contains(appId) && appId != QLatin1String("all-apps")) {
            anyJustFinished = true;
        }
        if (phase == QLatin1String("failed") && !err.isEmpty() && running == false) {
            // Surface failure on banner if user didn't already see it
            if (m_lastError != err && m_jobTargetMap.contains(jobId)) {
                setError(err);
                m_jobTargetMap.remove(jobId);
            }
        }
        if (!appId.isEmpty()) {
            m_jobByApp.insert(appId, QVariantMap{
                {QStringLiteral("job_id"), jobId},
                {QStringLiteral("phase"), phase},
                {QStringLiteral("progress"), pct},
                {QStringLiteral("message"), msg},
                {QStringLiteral("error"), err},
                {QStringLiteral("running"), running},
            });
        }
    }
    if (anyActive) {
        if (!m_jobPollTimer->isActive()) m_jobPollTimer->start();
    } else if (m_jobPollTimer->isActive()) {
        m_jobPollTimer->stop();
    }
    if (anyJustFinished) {
        refreshInstalled();
        if (m_activeTab == QLatin1String("discover")) loadHome();
        else if (m_activeTab == QLatin1String("search") || m_activeTab == QLatin1String("group")) refreshCatalog();
        if (!m_selectedApp.isEmpty()) {
            const QString id = m_selectedApp.value(QStringLiteral("id")).toString();
            if (isAppInstalled(id)) {
                m_selectedApp.insert(QStringLiteral("installed"), true);
                Q_EMIT selectedAppChanged();
            }
        }
    }
}

void SoftwareBackend::startJobPolling()
{
    if (!m_jobPollTimer->isActive()) {
        m_jobPollTimer->start();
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
        rebuildJobMap();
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

void SoftwareBackend::openAppDetails(const QString &appId)
{
    if (appId.isEmpty()) return;
    QString err;
    const QVariantMap resp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("CatalogSearch")},
                    {QStringLiteral("query"), appId},
                    {QStringLiteral("category"), QStringLiteral("store_item")},
                    {QStringLiteral("offset"), 0},
                    {QStringLiteral("limit"), 1}},
        &err);
    if (resp.value(QStringLiteral("success")).toBool()) {
        QVariantMap item = resp.value(QStringLiteral("data")).toMap().value(QStringLiteral("item")).toMap();
        if (!item.isEmpty()) {
            if (isAppInstalled(appId)) item.insert(QStringLiteral("installed"), true);
            m_selectedApp = item;
            Q_EMIT selectedAppChanged();
        }
    }
}

void SoftwareBackend::openAppDetailsMap(const QVariantMap &appMap)
{
    if (appMap.isEmpty()) return;
    QVariantMap item = appMap;
    const QString id = item.value(QStringLiteral("id")).toString();
    if (isAppInstalled(id)) item.insert(QStringLiteral("installed"), true);
    m_selectedApp = item;
    Q_EMIT selectedAppChanged();
}

void SoftwareBackend::closeAppDetails()
{
    if (m_selectedApp.isEmpty()) return;
    m_selectedApp.clear();
    Q_EMIT selectedAppChanged();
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
        setError(err.isEmpty() ? QStringLiteral("Couldn't start installing %1.").arg(displayName) : err);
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
        m_jobTargetMap.insert(jobId, upstreamId);
        m_jobByApp.insert(upstreamId, QVariantMap{
            {QStringLiteral("job_id"), jobId},
            {QStringLiteral("phase"), QStringLiteral("staging")},
            {QStringLiteral("progress"), 0},
            {QStringLiteral("message"), QStringLiteral("Getting ready…")},
            {QStringLiteral("running"), true},
        });
        Q_EMIT activeJobsChanged();
        setMessage(QStringLiteral("Installing %1…").arg(displayName));
        startJobPolling();
    } else {
        setError(err.isEmpty() ? QStringLiteral("Couldn't start installing %1.").arg(displayName) : err);
    }
}

void SoftwareBackend::updateApp(const QString &appId, const QString &displayName)
{
    installOffer(QStringLiteral("flatpak_update"), appId, displayName);
}

void SoftwareBackend::updateAll()
{
    installOffer(QStringLiteral("flatpak_update"), QStringLiteral("all-apps"), QStringLiteral("all apps"));
}

void SoftwareBackend::launchApp(const QString &appId)
{
    if (appId.isEmpty()) return;
    if (!QProcess::startDetached(QStringLiteral("conj-open"), {appId})) {
        setError(QStringLiteral("Couldn't open this app right now."));
    }
}

void SoftwareBackend::removeApp(const QString &appId, const QString &mode, bool confirmed)
{
    setError({});
    QString err;
    const QVariantMap resp = sendDaemonRequest(
        QVariantMap{{QStringLiteral("action"), QStringLiteral("Remove")},
                    {QStringLiteral("id"), appId},
                    {QStringLiteral("mode"), mode},
                    {QStringLiteral("confirmed"), confirmed}},
        &err,
        30000);
    if (resp.value(QStringLiteral("success")).toBool()) {
        setMessage(QStringLiteral("App removed. Your files and saved data were kept safe."));
        refreshInstalled();
        if (m_activeTab == QLatin1String("discover")) loadHome();
        else if (m_activeTab == QLatin1String("search") || m_activeTab == QLatin1String("group")) refreshCatalog();
        if (!m_selectedApp.isEmpty() && m_selectedApp.value(QStringLiteral("id")).toString() == appId) {
            m_selectedApp.insert(QStringLiteral("installed"), false);
            Q_EMIT selectedAppChanged();
        }
    } else {
        setError(err.isEmpty() ? QStringLiteral("Couldn't remove this app right now.") : err);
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
        setMessage(QStringLiteral("Cancelled."));
        refreshJobs();
    } else if (!err.isEmpty()) {
        setError(err);
    }
}

void SoftwareBackend::copyCliCommand(const QString &formula)
{
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(QStringLiteral("brew install --formula %1").arg(formula));
        setMessage(QStringLiteral("Copied terminal install command."));
    }
}

QVariantMap SoftwareBackend::jobForApp(const QString &appId) const
{
    return m_jobByApp.value(appId).toMap();
}
