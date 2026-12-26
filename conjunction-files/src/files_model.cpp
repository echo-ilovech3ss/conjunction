#include "files_model.h"
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <algorithm>

FilesModel::FilesModel(QObject *parent)
    : QAbstractListModel(parent)
{
    // Files that appear or disappear on their own (a finished download, a new app) show up by themselves.
    m_reload.setSingleShot(true);
    m_reload.setInterval(250);
    connect(&m_reload, &QTimer::timeout, this, &FilesModel::refresh);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_reload, qOverload<>(&QTimer::start));

    QString homePath = QDir::homePath();
    setPath(homePath);
}

int FilesModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) return 0;
    return m_filteredItems.count();
}

QVariant FilesModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_filteredItems.count())
        return QVariant();

    const FileItem &item = m_filteredItems.at(index.row());

    switch (role) {
    case NameRole: return item.name;
    case PathRole: return item.path;
    case SizeRole: return item.sizeFormatted;
    case SizeBytesRole: return item.sizeBytes;
    case ModifiedRole: return item.modifiedFormatted;
    case ModifiedTimestampRole: return item.modifiedTimestamp;
    case IsDirRole: return item.isDir;
    case IsAppBundleRole: return item.isAppBundle;
    case IsSymlinkRole: return item.isSymlink;
    case IsHiddenRole: return item.isHidden;
    case BundleIdRole: return item.bundleId;
    case BundleNameRole: return item.bundleName;
    case BundleIconRole: return item.bundleIcon;
    case MimeTypeRole: return item.mimeType;
    case IconNameRole: return item.iconName;
    case KindRole: return item.kind;
    case CanShowPackageContentsRole: return item.canShowPackageContents;
    case SelectedRole: return m_selected.contains(item.path);
    default: return QVariant();
    }
}

QHash<int, QByteArray> FilesModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[NameRole] = "name";
    roles[PathRole] = "path";
    roles[SizeRole] = "sizeFormatted";
    roles[SizeBytesRole] = "sizeBytes";
    roles[ModifiedRole] = "modifiedFormatted";
    roles[ModifiedTimestampRole] = "modifiedTimestamp";
    roles[IsDirRole] = "isDir";
    roles[IsAppBundleRole] = "isAppBundle";
    roles[IsSymlinkRole] = "isSymlink";
    roles[IsHiddenRole] = "isHidden";
    roles[BundleIdRole] = "bundleId";
    roles[BundleNameRole] = "bundleName";
    roles[BundleIconRole] = "bundleIcon";
    roles[MimeTypeRole] = "mimeType";
    roles[IconNameRole] = "iconName";
    roles[KindRole] = "kind";
    roles[CanShowPackageContentsRole] = "canShowPackageContents";
    roles[SelectedRole] = "selected";
    return roles;
}

QString FilesModel::currentPath() const
{
    return m_currentPath;
}

void FilesModel::setPath(const QString &path)
{
    QString clean = QDir::cleanPath(path);
    // /home is a link to /var/home here. Both spellings are the same Home folder to the person using it.
    const QString home = QDir::homePath();
    const QString realHome = QFileInfo(home).canonicalFilePath();
    const QString user = home.section(QLatin1Char('/'), -1);
    for (const QString &other : {realHome, QStringLiteral("/home/") + user, QStringLiteral("/var/home/") + user}) {
        if (other.isEmpty() || other == home) continue;
        if ((clean == other || clean.startsWith(other + QLatin1Char('/')))
            && QFileInfo(other).canonicalFilePath() == realHome) {
            clean = home + clean.mid(other.size());
            break;
        }
    }
    if (!QFileInfo::exists(clean)) return;

    if (m_currentPath != clean) {
        if (m_history.visit(clean)) emit historyChanged();

        // A search belongs to the folder it was typed in.
        if (!m_searchFilter.isEmpty()) {
            m_searchFilter.clear();
            emit searchFilterChanged();
        }
        showCurrent();
    }
}

void FilesModel::showCurrent()
{
    m_currentPath = m_history.current();
    m_selected.clear();
    m_current.clear();
    m_anchor.clear();
    loadDirectory(m_currentPath);
    emit selectionChanged();
    emit currentPathChanged();
}

bool FilesModel::canGoBack() const
{
    return m_history.canGoBack();
}

bool FilesModel::canGoForward() const
{
    return m_history.canGoForward();
}

void FilesModel::goBack()
{
    if (m_history.back()) {
        emit historyChanged();
        showCurrent();
    }
}

void FilesModel::goForward()
{
    if (m_history.forward()) {
        emit historyChanged();
        showCurrent();
    }
}

FilesModel::State FilesModel::state() const
{
    return {m_history, m_searchFilter};
}

void FilesModel::restore(const State &state)
{
    m_history = state.history;
    QString filter = state.searchFilter;
    QString folder = m_history.current();
    while (!folder.isEmpty() && folder != QLatin1String("/") && !QFileInfo(folder).isDir())
        folder = QFileInfo(folder).path();
    if (m_history.visit(folder.isEmpty() ? QDir::homePath() : folder)) filter.clear();
    if (m_searchFilter != filter) {
        m_searchFilter = filter;
        emit searchFilterChanged();
    }
    emit historyChanged();
    showCurrent();
}

QVariantList FilesModel::pathComponents() const
{
    return componentsFor(m_currentPath);
}

QString FilesModel::titleFor(const QString &path)
{
    const QVariantList components = componentsFor(path);
    return components.isEmpty() ? QString() : components.constLast().toMap().value(QStringLiteral("name")).toString();
}

QVariantList FilesModel::componentsFor(const QString &path)
{
    QVariantList list;
    if (path.isEmpty()) return list;

    QString home = QDir::homePath();
    if (path == home) {
        QVariantMap map;
        map["name"] = QStringLiteral("Home");
        map["path"] = home;
        list.append(map);
        return list;
    }

    // Inside the home folder the trail starts at Home, not at the technical /home/name.
    const bool inHome = path.startsWith(home + QLatin1Char('/'));
    QString accumulated = inHome ? home : QString();
    QStringList parts = path.mid(accumulated.size()).split('/', Qt::SkipEmptyParts);

    QVariantMap rootMap;
    rootMap["name"] = inHome ? QStringLiteral("Home") : QStringLiteral("Computer");
    rootMap["path"] = inHome ? home : QStringLiteral("/");
    list.append(rootMap);

    const QString trash = home + QStringLiteral("/.local/share/Trash/files");
    if (path == trash || path.startsWith(trash + QLatin1Char('/'))) {
        rootMap["name"] = QStringLiteral("Trash");
        rootMap["path"] = trash;
        list = {rootMap};
        accumulated = trash;
        parts = path.mid(trash.size()).split('/', Qt::SkipEmptyParts);
    }

    for (const QString &part : parts) {
        accumulated += "/" + part;
        QVariantMap partMap;
        partMap["name"] = part;
        partMap["path"] = accumulated;
        list.append(partMap);
    }

    return list;
}

bool FilesModel::showHidden() const
{
    return m_showHidden;
}

void FilesModel::setShowHidden(bool show)
{
    if (m_showHidden != show) {
        m_showHidden = show;
        emit showHiddenChanged();
        loadDirectory(m_currentPath);
    }
}

QString FilesModel::searchFilter() const
{
    return m_searchFilter;
}

void FilesModel::setSearchFilter(const QString &filter)
{
    if (m_searchFilter != filter) {
        m_searchFilter = filter;
        emit searchFilterChanged();
        applyFilterAndSort();
    }
}

QString FilesModel::sortRole() const
{
    return m_sortRole;
}

void FilesModel::setSortRole(const QString &role)
{
    if (m_sortRole != role) {
        m_sortRole = role;
        emit sortChanged();
        applyFilterAndSort();
    }
}

int FilesModel::sortOrder() const
{
    return m_sortOrder;
}

void FilesModel::setSortOrder(int order)
{
    if (m_sortOrder != order) {
        m_sortOrder = order;
        emit sortChanged();
        applyFilterAndSort();
    }
}

int FilesModel::count() const
{
    return m_filteredItems.count();
}

void FilesModel::cdUp()
{
    QDir dir(m_currentPath);
    if (dir.cdUp()) {
        setPath(dir.absolutePath());
    }
}

void FilesModel::cdInto(const QString &name)
{
    QDir dir(m_currentPath);
    QString newPath = dir.absoluteFilePath(name);
    if (QFileInfo(newPath).isDir()) {
        setPath(newPath);
    }
}

void FilesModel::refresh()
{
    loadDirectory(m_currentPath);
}

QVariantMap FilesModel::get(int index) const
{
    if (index >= 0 && index < m_filteredItems.count()) {
        return m_filteredItems.at(index).toMap();
    }
    return QVariantMap();
}

int FilesModel::indexOfPath(const QString &path) const
{
    for (int i = 0; i < m_filteredItems.count(); ++i) {
        if (m_filteredItems.at(i).path == path) {
            return i;
        }
    }
    return -1;
}

void FilesModel::setSort(const QString &role, int order)
{
    m_sortRole = role;
    m_sortOrder = order;
    emit sortChanged();
    applyFilterAndSort();
}

QStringList FilesModel::selectedPaths() const
{
    QStringList paths;
    paths.reserve(m_selected.size());
    // In the order they are shown, which is the order numbered names are given out in.
    for (const FileItem &item : m_filteredItems) {
        if (m_selected.contains(item.path)) paths.append(item.path);
    }
    return paths;
}

int FilesModel::selectedCount() const
{
    return m_selected.size();
}

QVariantMap FilesModel::currentItem() const
{
    return m_current.isEmpty() ? QVariantMap() : get(indexOfPath(m_current));
}

void FilesModel::setSelection(const QSet<QString> &paths, const QString &current)
{
    m_selected = paths;
    m_current = current;
    if (!m_filteredItems.isEmpty())
        emit dataChanged(index(0), index(m_filteredItems.size() - 1), {SelectedRole});
    emit selectionChanged();
}

void FilesModel::click(int row, int modifiers)
{
    if (row < 0 || row >= m_filteredItems.size()) return;
    const QString path = m_filteredItems.at(row).path;

    if (modifiers & Qt::ShiftModifier) {
        const int anchor = indexOfPath(m_anchor);
        if (anchor >= 0) {
            QSet<QString> range = (modifiers & Qt::ControlModifier) ? m_selected : QSet<QString>();
            for (int i = qMin(anchor, row); i <= qMax(anchor, row); ++i) range.insert(m_filteredItems.at(i).path);
            setSelection(range, path);
            return;
        }
    }
    m_anchor = path;
    if (modifiers & Qt::ControlModifier) {
        QSet<QString> next = m_selected;
        if (next.remove(path)) {
            const QString left = m_current == path && !next.isEmpty() ? *next.constBegin() : m_current;
            setSelection(next, next.isEmpty() ? QString() : left);
        } else {
            next.insert(path);
            setSelection(next, path);
        }
        return;
    }
    setSelection({path}, path);
}

void FilesModel::selectAll()
{
    QStringList paths;
    for (const FileItem &item : std::as_const(m_filteredItems)) paths.append(item.path);
    selectPaths(paths);
}

void FilesModel::clearSelection()
{
    m_anchor.clear();
    if (!m_selected.isEmpty()) setSelection({}, QString());
}

void FilesModel::selectPaths(const QStringList &paths)
{
    const QSet<QString> asked(paths.constBegin(), paths.constEnd());
    QSet<QString> shown;
    QString first;
    for (const FileItem &item : std::as_const(m_filteredItems)) {
        if (!asked.contains(item.path)) continue;
        if (first.isEmpty()) first = item.path;
        shown.insert(item.path);
    }
    m_anchor = first;
    setSelection(shown, first);
}

void FilesModel::loadDirectory(const QString &path)
{
    m_allItems.clear();

    // Applications is one place for the person using it, even though apps that came with the
    // system or were added for everyone live in different folders.
    QStringList folders = {path};
    if (path == QDir::homePath() + QStringLiteral("/Applications"))
        folders << QStringLiteral("/Applications") << QStringLiteral("/var/Applications");

    const QStringList watched = m_watcher.directories();
    if (!watched.isEmpty()) m_watcher.removePaths(watched);

    QDir::Filters filters = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot;
    if (m_showHidden) {
        filters |= QDir::Hidden;
    }

    QSet<QString> seen;
    for (const QString &folder : std::as_const(folders)) {
        if (!QFileInfo(folder).isDir()) continue;
        m_watcher.addPath(folder);
        const QFileInfoList entries = QDir(folder).entryInfoList(filters, QDir::NoSort);
        for (const QFileInfo &entry : entries) {
            if (seen.contains(entry.fileName())) continue;
            seen.insert(entry.fileName());
            m_allItems.append(FileItem::fromPath(entry.absoluteFilePath()));
        }
    }

    applyFilterAndSort();
}

void FilesModel::applyFilterAndSort()
{
    beginResetModel();
    m_filteredItems.clear();

    QString query = m_searchFilter.trimmed().toLower();
    for (const FileItem &item : m_allItems) {
        if (!query.isEmpty() && !item.name.toLower().contains(query)) {
            continue;
        }
        m_filteredItems.append(item);
    }

    // Sort items: folders/bundles first, then files
    std::sort(m_filteredItems.begin(), m_filteredItems.end(), [this](const FileItem &a, const FileItem &b) {
        bool aIsFolderLike = a.isDir && !a.isAppBundle;
        bool bIsFolderLike = b.isDir && !b.isAppBundle;

        if (aIsFolderLike != bIsFolderLike) {
            return aIsFolderLike; // folder first
        }

        int cmp = 0;
        if (m_sortRole == QStringLiteral("date")) {
            if (a.modifiedTimestamp < b.modifiedTimestamp) cmp = -1;
            else if (a.modifiedTimestamp > b.modifiedTimestamp) cmp = 1;
        } else if (m_sortRole == QStringLiteral("size")) {
            if (a.sizeBytes < b.sizeBytes) cmp = -1;
            else if (a.sizeBytes > b.sizeBytes) cmp = 1;
        } else if (m_sortRole == QStringLiteral("kind")) {
            cmp = a.mimeType.compare(b.mimeType, Qt::CaseInsensitive);
        } else { // "name" default
            cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        }

        if (cmp == 0) {
            cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        }

        return m_sortOrder == Qt::AscendingOrder ? (cmp < 0) : (cmp > 0);
    });

    // Only what can be seen stays selected, so an action never reaches a file nobody is looking at.
    const bool hadSelection = !m_selected.isEmpty();
    if (hadSelection) {
        QSet<QString> shown;
        for (const FileItem &item : std::as_const(m_filteredItems)) {
            if (m_selected.contains(item.path)) shown.insert(item.path);
        }
        m_selected = shown;
        if (!m_selected.contains(m_current)) m_current = m_selected.isEmpty() ? QString() : *m_selected.constBegin();
    }

    endResetModel();
    emit countChanged();
    if (hadSelection) emit selectionChanged();
}
