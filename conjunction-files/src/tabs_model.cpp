#include "tabs_model.h"
#include "column_model.h"

#include <QDir>
#include <QFileInfo>

TabsModel::TabsModel(FilesModel *files, ColumnBrowserModel *columns, QObject *parent)
    : QAbstractListModel(parent)
    , m_files(files)
    , m_columns(columns)
{
    m_tabs.append(Tab{files->currentPath(), {}, {}});
    connect(files, &FilesModel::currentPathChanged, this, &TabsModel::onPathChanged);
}

int TabsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_tabs.size();
}

QVariant TabsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tabs.size()) return QVariant();
    const QString &path = m_tabs.at(index.row()).path;
    if (role == TitleRole) return FilesModel::titleFor(path);
    if (role == PathRole) return path;
    return QVariant();
}

QHash<int, QByteArray> TabsModel::roleNames() const
{
    return {{TitleRole, "title"}, {PathRole, "path"}};
}

int TabsModel::count() const
{
    return m_tabs.size();
}

int TabsModel::currentIndex() const
{
    return m_current;
}

int TabsModel::openTab(const QString &path, bool switchToIt)
{
    const QString folder = QDir::cleanPath(path.isEmpty() ? QDir::homePath() : path);
    if (!QFileInfo(folder).isDir()) return -1;

    Tab tab;
    tab.path = folder;
    tab.state.history.visit(folder);
    const int position = m_tabs.size();
    beginInsertRows(QModelIndex(), position, position);
    m_tabs.append(tab);
    endInsertRows();
    emit countChanged();
    if (switchToIt) activate(position);
    return position;
}

bool TabsModel::closeTab(int index)
{
    if (index < 0 || index >= m_tabs.size() || m_tabs.size() == 1) return false;
    const bool wasCurrent = index == m_current;
    beginRemoveRows(QModelIndex(), index, index);
    m_tabs.removeAt(index);
    endRemoveRows();
    if (index < m_current || m_current == m_tabs.size()) --m_current;
    // The tab that moves into its place is shown, or the last one.
    if (wasCurrent) show(m_current);
    emit countChanged();
    emit currentIndexChanged();
    return true;
}

void TabsModel::activate(int index)
{
    if (index < 0 || index >= m_tabs.size() || index == m_current) return;
    m_tabs[m_current].state = m_files->state();
    m_tabs[m_current].columns = m_columns->columnPaths();
    show(index);
    emit currentIndexChanged();
}

void TabsModel::activateNext()
{
    activate((m_current + 1) % m_tabs.size());
}

void TabsModel::activatePrevious()
{
    activate((m_current + m_tabs.size() - 1) % m_tabs.size());
}

void TabsModel::show(int index)
{
    m_current = index;
    const Tab tab = m_tabs.at(index);
    m_files->restore(tab.state);
    m_columns->resetToPath(m_files->currentPath());
    // Only if the folder is still there; otherwise the columns would show another place.
    if (m_files->currentPath() == tab.path) m_columns->restoreColumns(tab.columns);
}

void TabsModel::onPathChanged()
{
    m_tabs[m_current].path = m_files->currentPath();
    const QModelIndex changed = index(m_current);
    emit dataChanged(changed, changed);
    // Back, Forward and Up change the folder without telling the column view.
    m_columns->resetToPath(m_files->currentPath());
}
