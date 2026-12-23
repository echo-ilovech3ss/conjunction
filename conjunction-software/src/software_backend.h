#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class SoftwareBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList homeGroups READ homeGroups NOTIFY homeGroupsChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchResultsChanged)
    Q_PROPERTY(int totalResults READ totalResults NOTIFY searchResultsChanged)
    Q_PROPERTY(QVariantList installedApps READ installedApps NOTIFY installedAppsChanged)
    Q_PROPERTY(QVariantList updatesList READ updatesList NOTIFY updatesListChanged)
    Q_PROPERTY(QVariantMap jobByApp READ jobByApp NOTIFY activeJobsChanged)
    Q_PROPERTY(QVariantList activeJobs READ activeJobs NOTIFY activeJobsChanged)
    Q_PROPERTY(QVariantMap compatReport READ compatReport NOTIFY compatReportChanged)
    Q_PROPERTY(QVariantList sources READ sources NOTIFY sourcesChanged)
    Q_PROPERTY(QVariantMap selectedApp READ selectedApp NOTIFY selectedAppChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool refreshing READ refreshing NOTIFY refreshingChanged)
    Q_PROPERTY(bool checkingUpdates READ checkingUpdates NOTIFY checkingUpdatesChanged)
    Q_PROPERTY(bool isLive READ isLive NOTIFY isLiveChanged)
    Q_PROPERTY(bool offline READ offline NOTIFY offlineChanged)
    Q_PROPERTY(bool advancedMode READ advancedMode WRITE setAdvancedMode NOTIFY advancedModeChanged)
    Q_PROPERTY(bool daemonConnected READ daemonConnected NOTIFY daemonConnectedChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY lastMessageChanged)
    Q_PROPERTY(QString activeTab READ activeTab WRITE setActiveTab NOTIFY activeTabChanged)
    Q_PROPERTY(QString activeGroup READ activeGroup WRITE setActiveGroup NOTIFY activeGroupChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(bool isDark READ isDark WRITE setIsDark NOTIFY themeChanged)
    Q_PROPERTY(QString updatesError READ updatesError NOTIFY updatesListChanged)
    Q_PROPERTY(int updateCount READ updateCount NOTIFY updatesListChanged)

public:
    explicit SoftwareBackend(QObject *parent = nullptr);
    ~SoftwareBackend() override;

    QVariantList homeGroups() const { return m_homeGroups; }
    QVariantList searchResults() const { return m_searchResults; }
    int totalResults() const { return m_totalResults; }
    QVariantList installedApps() const { return m_installedApps; }
    QVariantList updatesList() const { return m_updatesList; }
    QVariantMap jobByApp() const { return m_jobByApp; }
    QVariantList activeJobs() const { return m_activeJobs; }
    QVariantMap compatReport() const { return m_compatReport; }
    QVariantList sources() const { return m_sources; }
    QVariantMap selectedApp() const { return m_selectedApp; }
    bool busy() const { return m_busy; }
    bool refreshing() const { return m_refreshing; }
    bool checkingUpdates() const { return m_checkingUpdates; }
    bool isLive() const { return m_isLive; }
    bool offline() const { return m_offline; }
    bool advancedMode() const { return m_advancedMode; }
    bool daemonConnected() const { return m_daemonConnected; }
    QString lastError() const { return m_lastError; }
    QString lastMessage() const { return m_lastMessage; }
    QString activeTab() const { return m_activeTab; }
    QString activeGroup() const { return m_activeGroup; }
    QString searchQuery() const { return m_searchQuery; }
    bool isDark() const { return m_isDark; }
    QString updatesError() const { return m_updatesError; }
    int updateCount() const { return m_updatesList.size(); }

    void setActiveTab(const QString &tab);
    void setActiveGroup(const QString &group);
    void setSearchQuery(const QString &query);
    void setAdvancedMode(bool enabled);
    void setIsDark(bool dark);

    Q_INVOKABLE void loadHome();
    Q_INVOKABLE void refreshCatalog();
    Q_INVOKABLE void rebuildLocalCatalog();
    Q_INVOKABLE void refreshInstalled();
    Q_INVOKABLE void checkUpdates();
    Q_INVOKABLE void refreshJobs();
    Q_INVOKABLE void refreshCompat();
    Q_INVOKABLE void openAppDetails(const QString &appId);
    Q_INVOKABLE void openAppDetailsMap(const QVariantMap &appMap);
    Q_INVOKABLE void closeAppDetails();
    Q_INVOKABLE void installOffer(const QString &provider, const QString &upstreamId, const QString &displayName);
    Q_INVOKABLE void updateApp(const QString &appId, const QString &displayName);
    Q_INVOKABLE void updateAll();
    Q_INVOKABLE void launchApp(const QString &appId);
    Q_INVOKABLE void removeApp(const QString &appId, const QString &mode, bool confirmed);
    Q_INVOKABLE void cancelJob(const QString &jobId);
    Q_INVOKABLE void copyCliCommand(const QString &formula);
    Q_INVOKABLE void clearBanner();
    Q_INVOKABLE QVariantMap jobForApp(const QString &appId) const;
    Q_INVOKABLE QString groupTitle(const QString &groupId) const;
    Q_INVOKABLE bool isAppInstalled(const QString &appId) const;

Q_SIGNALS:
    void homeGroupsChanged();
    void searchResultsChanged();
    void installedAppsChanged();
    void updatesListChanged();
    void activeJobsChanged();
    void compatReportChanged();
    void sourcesChanged();
    void selectedAppChanged();
    void busyChanged();
    void refreshingChanged();
    void checkingUpdatesChanged();
    void isLiveChanged();
    void offlineChanged();
    void advancedModeChanged();
    void daemonConnectedChanged();
    void lastErrorChanged();
    void lastMessageChanged();
    void activeTabChanged();
    void activeGroupChanged();
    void searchQueryChanged();
    void themeChanged();

private:
    QVariantMap sendDaemonRequest(const QVariantMap &req, QString *errOut = nullptr, int timeoutMs = 4000) const;
    static QVariantMap sendDaemonRequestToSocket(const QString &sockPath, const QVariantMap &req, QString *errOut, int timeoutMs);
    QString socketPath() const;
    void setBusy(bool b);
    void setRefreshing(bool r);
    void setOffline(bool o);
    void setError(const QString &e);
    void setMessage(const QString &m);
    void loadDefaultSources();
    void startJobPolling();
    void rebuildJobMap();
    void updateInstalledIdCache();
    void markInstalledInList(QVariantList &list) const;

    QVariantList m_homeGroups;
    QVariantList m_searchResults;
    int m_totalResults = 0;
    QVariantList m_installedApps;
    QVariantList m_updatesList;
    QString m_updatesError;
    QVariantList m_activeJobs;
    QVariantMap m_jobByApp;
    QMap<QString, QString> m_jobTargetMap; // job_id -> app_id
    QSet<QString> m_installedIds;
    QVariantMap m_compatReport;
    QVariantList m_sources;
    QVariantMap m_selectedApp;
    bool m_busy = false;
    bool m_refreshing = false;
    bool m_checkingUpdates = false;
    bool m_isLive = false;
    bool m_offline = false;
    bool m_advancedMode = false;
    bool m_daemonConnected = false;
    QString m_lastError;
    QString m_lastMessage;
    QString m_activeTab = QStringLiteral("discover");
    QString m_activeGroup;
    QString m_searchQuery;
    bool m_isDark = true;
    QTimer *m_jobPollTimer = nullptr;
    bool m_autoRefreshed = false;
};
