#pragma once

#include <QAbstractListModel>
#include <QFile>
#include <QString>
#include <QTimer>
#include <QList>
#include <QVariantMap>

struct SidebarItem {
    QString name;
    QString path;
    QString iconName;
    QString section; // "Favorites", "Locations" or "Windows Drives"
    bool isTrash = false;
    bool isMount = false;
    bool isReadOnly = false;
};

class SidebarModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole,
        IconNameRole,
        SectionRole,
        IsTrashRole,
        IsMountRole,
        IsReadOnlyRole
    };

    // The mount table is a parameter so tests can bring their own.
    explicit SidebarModel(QObject *parent = nullptr, const QString &mountTable = QStringLiteral("/proc/self/mounts"));

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const;
    Q_INVOKABLE QVariantMap get(int index) const;
    Q_INVOKABLE int indexOfPath(const QString &path) const;
    Q_INVOKABLE void refresh();

signals:
    void countChanged();

private:
    void populate();
    void watchMounts();

    QList<SidebarItem> m_items;
    QFile m_mountTable;
    QTimer m_reload;
};
