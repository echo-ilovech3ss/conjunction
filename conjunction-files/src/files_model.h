#pragma once

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include "file_item.h"
#include "navigation_history.h"

class FilesModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString currentPath READ currentPath WRITE setPath NOTIFY currentPathChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    Q_PROPERTY(QVariantList pathComponents READ pathComponents NOTIFY currentPathChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(QString searchFilter READ searchFilter WRITE setSearchFilter NOTIFY searchFilterChanged)
    Q_PROPERTY(QString sortRole READ sortRole WRITE setSortRole NOTIFY sortChanged)
    Q_PROPERTY(int sortOrder READ sortOrder WRITE setSortOrder NOTIFY sortChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // What is selected, by path, so it stays right when files come and go.
    Q_PROPERTY(QStringList selectedPaths READ selectedPaths NOTIFY selectionChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    // The selected item that was clicked last, or an empty map.
    Q_PROPERTY(QVariantMap currentItem READ currentItem NOTIFY selectionChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole,
        SizeRole,
        SizeBytesRole,
        ModifiedRole,
        ModifiedTimestampRole,
        IsDirRole,
        IsAppBundleRole,
        IsSymlinkRole,
        IsHiddenRole,
        BundleIdRole,
        BundleNameRole,
        BundleIconRole,
        MimeTypeRole,
        IconNameRole,
        KindRole,
        CanShowPackageContentsRole,
        SelectedRole
    };

    // Everything a tab has to remember about the folder it shows.
    struct State {
        NavigationHistory history;
        QString searchFilter;
    };

    explicit FilesModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString currentPath() const;
    Q_INVOKABLE void setPath(const QString &path);

    bool canGoBack() const;
    bool canGoForward() const;
    QVariantList pathComponents() const;
    static QVariantList componentsFor(const QString &path);
    static QString titleFor(const QString &path);

    State state() const;
    // Shows a remembered folder. If it is gone (a drive was ejected), its nearest parent.
    void restore(const State &state);

    bool showHidden() const;
    void setShowHidden(bool show);

    QString searchFilter() const;
    void setSearchFilter(const QString &filter);

    QString sortRole() const;
    void setSortRole(const QString &role);

    int sortOrder() const;
    void setSortOrder(int order);

    int count() const;

    QStringList selectedPaths() const;
    int selectedCount() const;
    QVariantMap currentItem() const;

    // Ctrl adds or removes one item, Shift selects up to it, a plain click selects only it.
    Q_INVOKABLE void click(int row, int modifiers = Qt::NoModifier);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectPaths(const QStringList &paths);

    Q_INVOKABLE void cdUp();
    Q_INVOKABLE void cdInto(const QString &name);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QVariantMap get(int index) const;
    Q_INVOKABLE int indexOfPath(const QString &path) const;
    Q_INVOKABLE void setSort(const QString &role, int order);

signals:
    void currentPathChanged();
    void historyChanged();
    void showHiddenChanged();
    void searchFilterChanged();
    void sortChanged();
    void countChanged();
    void selectionChanged();

private:
    void loadDirectory(const QString &path);
    void applyFilterAndSort();
    void showCurrent();
    void setSelection(const QSet<QString> &paths, const QString &current);

    QFileSystemWatcher m_watcher;
    QTimer m_reload;

    QString m_currentPath;
    NavigationHistory m_history;

    QList<FileItem> m_allItems;
    QList<FileItem> m_filteredItems;

    QSet<QString> m_selected;
    QString m_current; // clicked last
    QString m_anchor;  // where a Shift selection starts

    bool m_showHidden = false;
    QString m_searchFilter;
    QString m_sortRole = QStringLiteral("name");
    int m_sortOrder = Qt::AscendingOrder;
};
