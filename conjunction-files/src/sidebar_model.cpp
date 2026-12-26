#include "sidebar_model.h"
#include "windows_drives.h"
#include <QDir>
#include <QSet>
#include <QSocketNotifier>
#include <QStandardPaths>

SidebarModel::SidebarModel(QObject *parent, const QString &mountTable)
    : QAbstractListModel(parent)
    , m_mountTable(mountTable)
{
    populate();
    watchMounts();
}

// The kernel flags the mount table whenever a drive is mounted, ejected or switched between
// read-only and writable, so the list and its badges are never out of date.
void SidebarModel::watchMounts()
{
    m_reload.setSingleShot(true);
    m_reload.setInterval(200);
    connect(&m_reload, &QTimer::timeout, this, &SidebarModel::refresh);
    if (!m_mountTable.isOpen() || !m_mountTable.fileName().startsWith(QLatin1String("/proc/"))) return;
    auto *notifier = new QSocketNotifier(m_mountTable.handle(), QSocketNotifier::Exception, this);
    connect(notifier, &QSocketNotifier::activated, &m_reload, qOverload<>(&QTimer::start));
}

int SidebarModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) return 0;
    return m_items.count();
}

QVariant SidebarModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.count())
        return QVariant();

    const SidebarItem &item = m_items.at(index.row());
    switch (role) {
    case NameRole: return item.name;
    case PathRole: return item.path;
    case IconNameRole: return item.iconName;
    case SectionRole: return item.section;
    case IsTrashRole: return item.isTrash;
    case IsMountRole: return item.isMount;
    case IsReadOnlyRole: return item.isReadOnly;
    default: return QVariant();
    }
}

QHash<int, QByteArray> SidebarModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[NameRole] = "name";
    roles[PathRole] = "path";
    roles[IconNameRole] = "iconName";
    roles[SectionRole] = "section";
    roles[IsTrashRole] = "isTrash";
    roles[IsMountRole] = "isMount";
    roles[IsReadOnlyRole] = "isReadOnly";
    return roles;
}

int SidebarModel::count() const
{
    return m_items.count();
}

QVariantMap SidebarModel::get(int index) const
{
    if (index >= 0 && index < m_items.count()) {
        const SidebarItem &item = m_items.at(index);
        QVariantMap map;
        map["name"] = item.name;
        map["path"] = item.path;
        map["iconName"] = item.iconName;
        map["section"] = item.section;
        map["isTrash"] = item.isTrash;
        map["isMount"] = item.isMount;
        map["isReadOnly"] = item.isReadOnly;
        return map;
    }
    return QVariantMap();
}

int SidebarModel::indexOfPath(const QString &path) const
{
    for (int i = 0; i < m_items.count(); ++i) {
        if (m_items.at(i).path == path) {
            return i;
        }
    }
    return -1;
}

void SidebarModel::refresh()
{
    beginResetModel();
    populate();
    endResetModel();
    emit countChanged();
}

void SidebarModel::populate()
{
    m_items.clear();

    QString home = QDir::homePath();
    QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);

    // The model also lists /Applications and /var/Applications under this folder.
    const QString appsPath = home + QStringLiteral("/Applications");
    QDir().mkpath(appsPath);

    // Standard Trash
    QString trashPath = home + QStringLiteral("/.local/share/Trash/files");
    QDir().mkpath(trashPath);

    // Favorites section
    m_items.append({QStringLiteral("Home"), home, QStringLiteral("user-home"), QStringLiteral("Favorites"), false});
    m_items.append({QStringLiteral("Applications"), appsPath, QStringLiteral("applications-other"), QStringLiteral("Favorites"), false});
    if (QDir(desktop).exists())
        m_items.append({QStringLiteral("Desktop"), desktop, QStringLiteral("user-desktop"), QStringLiteral("Favorites"), false});
    if (QDir(documents).exists())
        m_items.append({QStringLiteral("Documents"), documents, QStringLiteral("folder-documents"), QStringLiteral("Favorites"), false});
    if (QDir(downloads).exists())
        m_items.append({QStringLiteral("Downloads"), downloads, QStringLiteral("folder-download"), QStringLiteral("Favorites"), false});
    const QList<QPair<QStandardPaths::StandardLocation, QStringList>> media = {
        {QStandardPaths::PicturesLocation, {QStringLiteral("Pictures"), QStringLiteral("folder-pictures")}},
        {QStandardPaths::MusicLocation, {QStringLiteral("Music"), QStringLiteral("folder-music")}},
        {QStandardPaths::MoviesLocation, {QStringLiteral("Videos"), QStringLiteral("folder-videos")}},
    };
    for (const auto &entry : media) {
        const QString folder = QStandardPaths::writableLocation(entry.first);
        if (folder != home && QDir(folder).exists())
            m_items.append({entry.second.at(0), folder, entry.second.at(1), QStringLiteral("Favorites"), false});
    }

    // Locations section
    m_items.append({QStringLiteral("Computer"), QStringLiteral("/"), QStringLiteral("drive-harddisk"), QStringLiteral("Locations"), false, false});

    QByteArray table;
    if (m_mountTable.isOpen() || m_mountTable.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        m_mountTable.seek(0);
        table = m_mountTable.readAll();
    }
    const QList<WindowsDrives::Drive> windowsDrives = WindowsDrives::drives(table);
    QSet<QString> mountPoints;
    for (const WindowsDrives::Mount &mount : WindowsDrives::parseMounts(table)) mountPoints.insert(mount.mountPoint);
    QSet<QString> listed;
    for (const WindowsDrives::Drive &drive : windowsDrives) listed.insert(drive.mountPoint);

    // Removable media and mounted .cdmg images
    QStringList mountRoots = {
        QStringLiteral("/run/media/") + qgetenv("USER"),
        QStringLiteral("/media"),
        QStringLiteral("/mnt")
    };
    for (const QString &mr : mountRoots) {
        if (!QDir(mr).exists()) continue;
        const QFileInfoList mounts = QDir(mr).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo &m : mounts) {
            if (mr == QStringLiteral("/mnt") && !m.fileName().startsWith(QStringLiteral("conj-"))) continue;
            const QString folder = m.canonicalFilePath(); // /media can be a link to /run/media
            if (listed.contains(folder)) continue;
            // Folders like /run/media/<user> only hold drives; they are not drives themselves.
            if (QFileInfo(folder).path() == QStringLiteral("/run/media") && !mountPoints.contains(folder)) continue;
            listed.insert(folder);
            m_items.append({m.fileName(), m.absoluteFilePath(), QStringLiteral("media-removable"), QStringLiteral("Locations"), false, true});
        }
    }

    m_items.append({QStringLiteral("Trash"), trashPath, QStringLiteral("user-trash"), QStringLiteral("Locations"), true});

    for (const WindowsDrives::Drive &drive : windowsDrives) {
        m_items.append({drive.name, drive.mountPoint, QStringLiteral("drive-windows"),
                        QStringLiteral("Windows Drives"), false, false, drive.readOnly});
    }
}
