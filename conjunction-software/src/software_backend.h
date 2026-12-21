#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class SoftwareBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchResultsChanged)
    Q_PROPERTY(int totalResults READ totalResults NOTIFY searchResultsChanged)
    Q_PROPERTY(QVariantList installedApps READ installedApps NOTIFY installedAppsChanged)
    Q_PROPERTY(QVariantList activeJobs READ activeJobs NOTIFY activeJobsChanged)
    Q_PROPERTY(QVariantMap compatReport READ compatReport NOTIFY compatReportChanged)
    Q_PROPERTY(QVariantList sources READ sources NOTIFY sourcesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY lastMessageChanged)
    Q_PROPERTY(QString activeTab READ activeTab WRITE setActiveTab NOTIFY activeTabChanged)
    Q_PROPERTY(QString activeCategory READ activeCategory WRITE setActiveCategory NOTIFY activeCategoryChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(bool isDark READ isDark NOTIFY themeChanged)

public:
    explicit SoftwareBackend(QObject *parent = nullptr);

    QVariantList searchResults() const { return m_searchResults; }
    int totalResults() const { return m_totalResults; }
    QVariantList installedApps() const { return m_installedApps; }
    QVariantList activeJobs() const { return m_activeJobs; }
    QVariantMap compatReport() const { return m_compatReport; }
    QVariantList sources() const { return m_sources; }
    bool busy() const { return m_busy; }
    QString lastError() const { return m_lastError; }
    QString lastMessage() const { return m_lastMessage; }
    QString activeTab() const { return m_activeTab; }
    QString activeCategory() const { return m_activeCategory; }
    QString searchQuery() const { return m_searchQuery; }
    bool isDark() const { return m_isDark; }

    void setActiveTab(const QString &tab);
    void setActiveCategory(const QString &cat);
    void setSearchQuery(const QString &query);

    Q_INVOKABLE void refreshCatalog();
    Q_INVOKABLE void rebuildLocalCatalog();
    Q_INVOKABLE void refreshInstalled();
    Q_INVOKABLE void refreshJobs();
    Q_INVOKABLE void refreshCompat();
    Q_INVOKABLE void installOffer(const QString &provider, const QString &upstreamId, const QString &displayName);
    Q_INVOKABLE void launchApp(const QString &appId);
    Q_INVOKABLE void removeApp(const QString &appId, const QString &mode, bool confirmed);
    Q_INVOKABLE void cancelJob(const QString &jobId);
    Q_INVOKABLE void copyCliCommand(const QString &formula);

Q_SIGNALS:
    void searchResultsChanged();
    void installedAppsChanged();
    void activeJobsChanged();
    void compatReportChanged();
    void sourcesChanged();
    void busyChanged();
    void lastErrorChanged();
    void lastMessageChanged();
    void activeTabChanged();
    void activeCategoryChanged();
    void searchQueryChanged();
    void themeChanged();

private:
    QVariantMap sendDaemonRequest(const QVariantMap &req, QString *errOut = nullptr) const;
    QString socketPath() const;
    void setBusy(bool b);
    void setError(const QString &e);
    void setMessage(const QString &m);
    void loadDefaultSources();

    QVariantList m_searchResults;
    int m_totalResults = 0;
    QVariantList m_installedApps;
    QVariantList m_activeJobs;
    QVariantMap m_compatReport;
    QVariantList m_sources;
    bool m_busy = false;
    QString m_lastError;
    QString m_lastMessage;
    QString m_activeTab = QStringLiteral("explore");
    QString m_activeCategory = QStringLiteral("all");
    QString m_searchQuery;
    bool m_isDark = true;
};
